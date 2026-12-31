#include "test_helpers.h"
#include "cli.h"

class WorkspaceCliTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QCoreApplication::setApplicationVersion(QStringLiteral(UPLINK_VERSION));
        QQuickStyle::setStyle("Material");
    }

    void workspaceV2RoundTripAndCredentialInheritance() {
        QTemporaryDir dir;
        const QString path = dir.filePath("homelab.json");
        FakeKeyring keyring;
        Backend backend(path, nullptr, &keyring);

        const QString credWs = backend.addCredential({
            {"name", "WS Default"},
            {"kind", "ssh-key"},
            {"username", "ubuntu"},
            {"keyFile", "~/.ssh/id_ws"},
        });
        const QString credGrp = backend.addCredential({
            {"name", "Corp Admin"},
            {"kind", "password"},
            {"username", "admin"},
            {"domain", "CORP"},
        }, QStringLiteral("GroupSecret!"));
        QVERIFY(!credWs.isEmpty());
        QVERIFY(!credGrp.isEmpty());
        QCOMPARE(keyring.secrets.value(credGrp), QString("GroupSecret!"));

        backend.updateWorkspace(backend.activeWorkspaceId(), QStringLiteral("Homelab"), QStringLiteral("green"), credWs);
        backend.setGroupDefaultCredential(QStringLiteral("Office"), credGrp);

        // Nested child group inherits from parent group "Office".
        const QString rdpId = backend.addConnection({
            {"name", "erp-win"},
            {"protocol", "rdp"},
            {"group", "Office / Servers"},
            {"host", "10.0.0.5"},
            {"credentialMode", "inherit"},
        });
        // Host in unconfigured group inherits workspace default.
        const QString sshId = backend.addConnection({
            {"name", "node-01"},
            {"protocol", "ssh"},
            {"group", "Lab"},
            {"host", "10.0.0.9"},
            {"credentialMode", "inherit"},
        });

        backend.setSelectedId(rdpId);
        const QVariantMap rdpRes = backend.selectedConnection().value("resolvedCredential").toMap();
        QCOMPARE(rdpRes.value("sourceKind").toString(), QString("group"));
        QCOMPARE(rdpRes.value("sourceLabel").toString(), QString("Office"));
        QCOMPARE(rdpRes.value("username").toString(), QString("admin"));
        QCOMPARE(rdpRes.value("domain").toString(), QString("CORP"));
        QCOMPARE(rdpRes.value("keyringId").toString(), credGrp);
        QVERIFY(rdpRes.value("hasKeyringPassword").toBool());

        backend.setSelectedId(sshId);
        const QVariantMap sshRes = backend.selectedConnection().value("resolvedCredential").toMap();
        QCOMPARE(sshRes.value("sourceKind").toString(), QString("workspace"));
        QCOMPARE(sshRes.value("username").toString(), QString("ubuntu"));
        QCOMPARE(sshRes.value("keyFile").toString(), QString("~/.ssh/id_ws"));

        // Verify v2 schema and zero secrets written to JSON.
        QByteArray raw;
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            raw = file.readAll();
        }
        QVERIFY(!raw.contains("GroupSecret!"));
        const QJsonObject root = QJsonDocument::fromJson(raw).object();
        QCOMPARE(root.value("schema").toString(), QString("uplink.workspace/v2"));
        QCOMPARE(root.value("credentials").toArray().size(), 2);
        QCOMPARE(root.value("hosts").toArray().size(), 2);

        // Reload and verify launch receives inherited keyring password via stdin.
        Backend reloaded(path, nullptr, &keyring);
        reloaded.setPrecheckEnabled(false);
        reloaded.setToolFinder(fakeTools({"sdl-freerdp3"}));
        QByteArray capturedStdin;
        LaunchCommand capturedCmd;
        reloaded.setLaunchRunner([&](const LaunchCommand &cmd, const QByteArray &stdinData, QString *) {
            capturedCmd = cmd;
            capturedStdin = stdinData;
            return true;
        });
        reloaded.connectById(rdpId);
        QVERIFY(capturedCmd.needsStdinPassword);
        QCOMPARE(capturedStdin, QByteArray("GroupSecret!\n"));
        QVERIFY(capturedCmd.args.contains("/u:admin"));
        QVERIFY(capturedCmd.args.contains("/d:CORP"));

        // Deleting credential cleans group default and supports undo.
        QVERIFY(reloaded.deleteCredential(credGrp));
        QCOMPARE(reloaded.credentialCount(), 1);
        reloaded.undo();
        QCOMPARE(reloaded.credentialCount(), 2);

        // Web connections never resolve or bind workspace/group/linked credentials.
        const QString webId = reloaded.addConnection({
            {"name", "proxmox-ui"},
            {"protocol", "web"},
            {"group", "Lab / Servers"},
            {"host", "https://10.0.0.200:8006"},
            {"credentialMode", "linked"},
            {"credentialId", credGrp},
        });
        QVERIFY(!webId.isEmpty());
        QCOMPARE(reloaded.selectedConnection().value("resolvedCredential").toMap().value("sourceKind").toString(), QString("none"));
    }

    void workspaceCrudAndLegacyV1Migration() {
        QTemporaryDir dir;
        const QString v1Path = dir.filePath("legacy.json");
        const QByteArray legacy = R"({"version":1,"connections":[{"id":"old-1","name":"old-box","protocol":"ssh","host":"10.1.1.1","username":"root"}]})";
        QVERIFY(write(v1Path, legacy));

        WorkspaceData migrated;
        QString err;
        QVERIFY2(loadWorkspaceFile(v1Path, &migrated, &err), qPrintable(err));
        QCOMPARE(migrated.hosts.size(), 1);
        QCOMPARE(migrated.hosts.first().name, QString("old-box"));
        QCOMPARE(migrated.hosts.first().credentialMode, QString("custom"));

        Backend backend(dir.filePath("ws1.json"));
        const QString ws2Id = backend.createWorkspace(QStringLiteral("Client B"), QStringLiteral("orange"));
        QVERIFY(!ws2Id.isEmpty());
        QCOMPARE(backend.workspaces().size(), 2);
        QCOMPARE(backend.activeWorkspace().value("name").toString(), QString("Client B"));
        QVERIFY(backend.deleteWorkspace(ws2Id));
        QCOMPARE(backend.workspaces().size(), 1);
        QVERIFY(!backend.deleteWorkspace(backend.activeWorkspaceId()));
    }

    void sshConfigImportAndExportRoundTrip() {
        QTemporaryDir dir;
        const QString sshPath = dir.filePath("config");
        const QByteArray cfg = R"(# Sample OpenSSH config
Host *
    ServerAliveInterval 60

Host bastion
    HostName 203.0.113.10
    User ops
    Port 2222
    IdentityFile ~/.ssh/id_ed25519

Host app-internal
    HostName 10.0.1.50
    User deploy
    ProxyJump bastion
)";
        QVERIFY(write(sshPath, cfg));

        QList<Connection> imported;
        ImportStats stats;
        QString err;
        QVERIFY2(importSshConfigFile(sshPath, &imported, &stats, &err), qPrintable(err));
        QCOMPARE(imported.size(), 2);
        QCOMPARE(imported[0].name, QString("bastion"));
        QCOMPARE(imported[0].port, 2222);
        QCOMPARE(imported[0].username, QString("ops"));
        QCOMPARE(imported[0].keyFile, QString("~/.ssh/id_ed25519"));
        QCOMPARE(imported[1].extraArgs, QString("-J bastion"));

        WorkspaceData ws;
        ws.meta.name = QStringLiteral("Cloud");
        ws.hosts = imported;
        const QString exportedPath = dir.filePath("exported_config");
        QVERIFY2(exportSshConfigFile(exportedPath, ws, &err), qPrintable(err));
        QFile f(exportedPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray out = f.readAll();
        QVERIFY(out.contains("Host bastion"));
        QVERIFY(out.contains("Port 2222"));
        QVERIFY(out.contains("IdentityFile ~/.ssh/id_ed25519"));
    }

    void rtszImportStripsAllSecrets() {
        QTemporaryDir dir;
        const QString rtsz = dir.filePath("sample.rtsz");
        const QByteArray xml = R"(<?xml version="1.0" encoding="utf-8"?>
<RTSZDocument>
  <RoyalDocument><ID>doc-1</ID><Name>Demo</Name></RoyalDocument>
  <RoyalTrash><ID>trash-1</ID><ParentID>doc-1</ParentID><Name>Trashcan</Name></RoyalTrash>
  <RoyalFolder><ID>f-root</ID><ParentID>doc-1</ParentID><Name>Lab</Name></RoyalFolder>
  <RoyalFolder><ID>f-sub</ID><ParentID>f-root</ParentID><Name>Servers</Name></RoyalFolder>
  <RoyalCredential><ID>c-1</ID><ParentID>doc-1</ParentID><Name>Admin</Name><UserName>admin</UserName><Password>ENCRYPTEDBLOB1</Password></RoyalCredential>
  <RoyalRDSConnection>
    <ID>r-1</ID><ParentID>f-sub</ParentID><Name>app-01  </Name><URI>10.1.2.3</URI><RDPPort>3390</RDPPort>
    <CredentialPassword>INLINEBLOB</CredentialPassword>
  </RoyalRDSConnection>
  <RoyalWebConnection>
    <ID>w-1</ID><ParentID>f-sub</ParentID><Name>vCenter admin@example.local | PlainNameSecret</Name>
    <URI>https://vcenter.example.local/ui/</URI>
    <AutoFillMappingX>{"Mode":"ReplaceValue","Name":"pw","Selector":"#pw","ReplacementValue":"AutoFillSecret","Result":0}</AutoFillMappingX>
  </RoyalWebConnection>
  <RoyalVMwareConnection>
    <ID>v-1</ID><ParentID>f-sub</ParentID><Name>esxi-01</Name><URI>10.1.2.20</URI>
    <ServicePort>443</ServicePort><UseHttps>True</UseHttps><IgnoreCertificateErrors>True</IgnoreCertificateErrors>
  </RoyalVMwareConnection>
  <RoyalSSHConnection>
    <ID>s-1</ID><ParentID>f-root</ParentID><Name>edge-gw</Name><URI>10.1.2.1</URI><Port>2222</Port>
  </RoyalSSHConnection>
  <RoyalSSHConnection>
    <ID>s-trash</ID><ParentID>trash-1</ParentID><Name>deleted-box</Name><URI>10.1.2.99</URI>
  </RoyalSSHConnection>
</RTSZDocument>)";
        QVERIFY(write(rtsz, xml));

        QList<Connection> imported;
        ImportStats stats;
        QString err;
        QVERIFY2(importRtszFile(rtsz, &imported, &stats, &err), qPrintable(err));
        QCOMPARE(imported.size(), 4);
        QCOMPARE(stats.skippedCredentials, 1);
        QCOMPARE(stats.skippedInlineSecrets, 1);
        QCOMPARE(stats.skippedAutofillSecrets, 1);
        QCOMPARE(stats.skippedNameSecrets, 1);
        QCOMPARE(stats.skippedTrash, 1);
        QCOMPARE(imported[0].group, QString("Lab / Servers"));
        QCOMPARE(imported[1].name, QString("vCenter"));
        QCOMPARE(imported[2].protocol, QString("web"));
        QCOMPARE(imported[2].targetUrl(), QString("https://10.1.2.20/ui/"));
        QCOMPARE(imported[2].ignoreCert, true);

        // Legacy workspace v2 JSON with protocol "vmware" also migrates cleanly to "web" (/ui/).
        const Connection migratedVm = Connection::fromJson(QJsonObject{
            {"id", "legacy-vm"},
            {"name", "esxi-old"},
            {"protocol", "vmware"},
            {"host", "10.9.8.7"},
            {"useTls", true},
        });
        QCOMPARE(migratedVm.protocol, QString("web"));
        QCOMPARE(migratedVm.targetUrl(), QString("https://10.9.8.7/ui/"));
    }

    void encryptedRtszIsRejectedCleanly() {
        QTemporaryDir dir;
        const QString zipRtsz = dir.filePath("locked.rtsz");
        QVERIFY(write(zipRtsz, QByteArray("PK\x03\x04\x14\x00dummy")));
        QList<Connection> out;
        QString err;
        QVERIFY(!importRtszFile(zipRtsz, &out, nullptr, &err));
        QVERIFY(err.contains("encrypted", Qt::CaseInsensitive) || err.contains("zipped", Qt::CaseInsensitive));
    }

    void commandBuildersCoverAllProtocols() {
        ResolvedCredential sshCred;
        sshCred.username = QStringLiteral("ops");
        sshCred.keyFile = QStringLiteral("/home/user/.ssh/id_ed25519");
        Connection ssh;
        ssh.name = "bastion";
        ssh.protocol = "ssh";
        ssh.host = "10.0.0.1";
        ssh.port = 2222;
        ssh.extraArgs = "-J jump.example";
        const LaunchCommand sshCmd = buildLaunchCommand(ssh, sshCred, false, fakeTools({"ssh", "omarchy-launch-tui"}));
        QVERIFY(sshCmd.isValid());
        QVERIFY(sshCmd.args.contains("ops@10.0.0.1"));
        QVERIFY(sshCmd.args.contains("-J"));

        // Safe -o options remain allowed; command-executing/config-loading flags are blocked.
        ssh.extraArgs = "-o StrictHostKeyChecking=no";
        QVERIFY(buildLaunchCommand(ssh, sshCred, false, fakeTools({"ssh", "omarchy-launch-tui"})).isValid());
        for (const QString &unsafe : {
                 QStringLiteral("-o ProxyCommand=id"),
                 QStringLiteral("-oProxyCommand=id"),
                 QStringLiteral("-o LocalCommand=id"),
                 QStringLiteral("-o PermitLocalCommand=yes"),
                 QStringLiteral("-o KnownHostsCommand=id"),
                 QStringLiteral("-o RemoteCommand=id"),
                 QStringLiteral("-o Include=/tmp/x"),
                 QStringLiteral("-o Match=all"),
                 QStringLiteral("-F /tmp/ssh_config"),
             }) {
            ssh.extraArgs = unsafe;
            const LaunchCommand blocked = buildLaunchCommand(ssh, sshCred, false, fakeTools({"ssh", "omarchy-launch-tui"}));
            QVERIFY2(!blocked.isValid(), qPrintable(QString("Expected blocked: %1").arg(unsafe)));
            QVERIFY2(!blocked.error.isEmpty(), qPrintable(QString("Expected error for: %1").arg(unsafe)));
        }
        ssh.extraArgs = "-J jump.example";

        ResolvedCredential rdpCred;
        rdpCred.username = QStringLiteral("admin");
        rdpCred.domain = QStringLiteral("CORP");
        Connection rdp;
        rdp.name = "erp";
        rdp.protocol = "rdp";
        rdp.host = "10.0.0.5";
        rdp.port = 3390;
        rdp.audio = true;
        rdp.fullscreen = true;
        const LaunchCommand rdpCmd = buildLaunchCommand(rdp, rdpCred, true, fakeTools({}));
        QVERIFY(rdpCmd.isValid());
        QCOMPARE(rdpCmd.program, QStringLiteral("uplink-internal-rdp"));
        QCOMPARE(rdpCmd.args.first(), QStringLiteral("10.0.0.5:3390"));
        QVERIFY(rdpCmd.needsStdinPassword);
        QVERIFY(rdpCmd.args.contains("/u:admin"));
        QVERIFY(rdpCmd.args.contains("/d:CORP"));
        QVERIFY(rdpCmd.args.contains("/f"));
        QVERIFY(rdpCmd.args.contains("/sound"));
        QVERIFY(rdpCmd.args.contains("+dynamic-resolution"));

        Connection vnc;
        vnc.protocol = "vnc";
        vnc.host = "10.0.0.9";
        vnc.port = 5901;
        const LaunchCommand vncCmd = buildLaunchCommand(vnc, {}, false, fakeTools({}));
        QVERIFY(vncCmd.isValid());
        QCOMPARE(vncCmd.program, QStringLiteral("uplink-internal-vnc"));
        QCOMPARE(vncCmd.args, (QStringList{"10.0.0.9:5901"}));

        Connection web;
        web.protocol = "web";
        web.host = "10.0.0.201/ui/";
        web.useTls = true;
#ifdef Q_OS_WIN
        const LaunchCommand winWeb = buildLaunchCommand(web, {}, false, fakeTools({"rundll32"}));
        QVERIFY(winWeb.isValid());
        QCOMPARE(winWeb.args, (QStringList{"url.dll,FileProtocolHandler", "https://10.0.0.201/ui/"}));
#else
        QCOMPARE(buildLaunchCommand(web, {}, false, fakeTools({"omarchy-launch-webapp"})).args,
                 QStringList{"https://10.0.0.201/ui/"});

        web.ignoreCert = true;
        const LaunchCommand insecureWeb = buildLaunchCommand(web, {}, false, fakeTools({"omarchy-launch-webapp"}));
        QVERIFY(insecureWeb.args.contains("--ignore-certificate-errors"));
        QVERIFY(insecureWeb.args.contains("--test-type"));
        QVERIFY(std::any_of(insecureWeb.args.cbegin(), insecureWeb.args.cend(),
                            [](const QString &a) { return a.startsWith("--user-data-dir="); }));
#endif
    }

    void tcpProbeDetectsLocalServer() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));

        QTemporaryDir dir;
        Backend backend(dir.filePath("ws.json"));
        backend.setProbeTimeoutMs(500);
        const QString id = backend.addConnection({
            {"name", "local-svc"},
            {"protocol", "ssh"},
            {"host", "127.0.0.1"},
            {"port", static_cast<int>(server.serverPort())},
        });
        backend.probeSelected();
        QTRY_COMPARE(backend.selectedConnection().value("probeState").toString(), QString("online"));
        QCOMPARE(backend.selectedConnection().value("id").toString(), id);
    }

    void webPrecheckBlocksUnreachableAndAllowsForce() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        const int port = server.serverPort();
        server.close();

        QTemporaryDir dir;
        Backend backend(dir.filePath("web.json"));
        backend.setProbeTimeoutMs(400);
        backend.setToolFinder(fakeTools({"omarchy-launch-webapp"}));

        int launches = 0;
        backend.setLaunchRunner([&](const LaunchCommand &, const QByteArray &, QString *) {
            ++launches;
            return true;
        });

        QString unreachableId;
        connect(&backend, &Backend::launchUnreachable, this,
                [&](const QString &id, const QString &, const QString &, const QString &, const QString &) {
                    unreachableId = id;
                });

        const QString webId = backend.addConnection({
            {"name", "internal-web"},
            {"protocol", "web"},
            {"host", "127.0.0.1"},
            {"port", port},
            {"useTls", true},
        });
        backend.connectById(webId);
        QTRY_COMPARE(unreachableId, webId);
        QCOMPARE(launches, 0);
        QCOMPARE(backend.selectedConnection().value("probeState").toString(), QString("offline"));

        // "Open anyway" bypasses the TCP precheck.
        backend.connectById(webId, true);
        QCOMPARE(launches, 1);

        // Once the service responds, normal Connect launches immediately.
        QVERIFY(server.listen(QHostAddress::LocalHost, port));
        backend.connectById(webId);
        QTRY_COMPARE(launches, 2);
        QCOMPARE(backend.selectedConnection().value("probeState").toString(), QString("online"));

        // VNC also honors reachability pre-check when the host is unavailable.
        server.close();
        unreachableId.clear();
        const QString vncId = backend.addConnection({
            {"name", "rack-kvm"},
            {"protocol", "vnc"},
            {"host", "127.0.0.1"},
            {"port", port},
        });
        backend.connectById(vncId);
        QTRY_COMPARE(unreachableId, vncId);
        QCOMPARE(launches, 2);
        QCOMPARE(backend.selectedConnection().value("probeState").toString(), QString("offline"));

        // "Open anyway" bypasses the pre-check for VNC too.
        backend.connectById(vncId, true);
        QCOMPARE(launches, 3);

        // Once listening, VNC passes pre-check and launches normally.
        QVERIFY(server.listen(QHostAddress::LocalHost, port));
        backend.connectById(vncId);
        QTRY_COMPARE(launches, 4);
        QCOMPARE(backend.selectedConnection().value("probeState").toString(), QString("online"));

        // Missing client binary emits launchFailed so the UI shows a visible dialog (never silent).
        QString failedProto;
        QString failedReason;
        connect(&backend, &Backend::launchFailed, this, [&](const QString &, const QString &, const QString &proto, const QString &reason) {
            failedProto = proto;
            failedReason = reason;
        });
        backend.setToolFinder(fakeTools({}));
        QCOMPARE(backend.availableTools().value("vnc").toBool(), true);
        QCOMPARE(backend.availableTools().value("rdp").toBool(), true);
        QCOMPARE(backend.availableTools().value("ssh").toBool(), false);
        const QString sshMissingId = backend.addConnection({
            {"name", "edge-gw"},
            {"protocol", "ssh"},
            {"host", "127.0.0.1"},
            {"port", port},
        });
        backend.connectById(sshMissingId);
        QTRY_COMPARE(failedProto, QString("ssh"));
        QVERIFY(failedReason.contains("SSH", Qt::CaseInsensitive));

        // Direct package installer integration: VNC & RDP are built in, SSH/Web map to Arch/Omarchy packages.
        QCOMPARE(backend.installPackageForProtocol("vnc"), QString());
        QCOMPARE(backend.installPackageForProtocol("rdp"), QString());
        QCOMPARE(backend.installPackageForProtocol("ssh"), QString("openssh"));
        QCOMPARE(backend.installPackageForProtocol("web"), QString("chromium"));

        LaunchCommand installCmd;
        backend.setLaunchRunner([&](const LaunchCommand &cmd, const QByteArray &, QString *) {
            installCmd = cmd;
            return true;
        });
        int toolsSignalCount = 0;
        connect(&backend, &Backend::toolsChanged, this, [&]() { ++toolsSignalCount; });
        backend.setToolFinder(fakeTools({"omarchy-launch-floating-terminal-with-presentation", "omarchy-pkg-add"}));
        QVERIFY(toolsSignalCount == 0);
        backend.installClientForProtocol("ssh");
        QCOMPARE(installCmd.program, QString("/usr/bin/omarchy-launch-floating-terminal-with-presentation"));
        QCOMPARE(installCmd.args, (QStringList{"/usr/bin/omarchy-pkg-add", "openssh"}));

        backend.setToolFinder(fakeTools({"ssh"}));
        QCOMPARE(backend.availableTools().value("ssh").toBool(), true);
        QVERIFY(toolsSignalCount >= 1);
    }

    void groupHierarchyCrudAndEmptyFolders() {
        QTemporaryDir dir;
        const QString path = dir.filePath("groups.json");
        Backend backend(path);

        // Create empty folder + nested subfolder and verify persistence to disk.
        const QString cloudPath = backend.createGroup(QString(), QStringLiteral("Cloud"));
        QCOMPARE(cloudPath, QString("Cloud"));
        const QString prodPath = backend.createGroup(cloudPath, QStringLiteral("Production"));
        QCOMPARE(prodPath, QString("Cloud / Production"));
        QCOMPARE(backend.groups().size(), 2);

        const QString hId = backend.addConnection({
            {"name", "api-01"},
            {"protocol", "ssh"},
            {"host", "10.0.0.10"},
            {"group", prodPath},
        });
        QVERIFY(!hId.isEmpty());

        // Rename parent updates subfolders and host paths cleanly.
        QVERIFY(backend.renameGroup(QStringLiteral("Cloud"), QStringLiteral("Infra")));
        QCOMPARE(backend.selectedConnection().value("group").toString(), QString("Infra / Production"));

        // Create another folder and move subfolder + host into it cleanly.
        const QString archivePath = backend.createGroup(QString(), QStringLiteral("Archive"));
        QCOMPARE(archivePath, QString("Archive"));
        QVERIFY(!backend.moveGroup(QStringLiteral("Infra"), QStringLiteral("Infra / Production")));
        QVERIFY(backend.moveGroup(QStringLiteral("Infra / Production"), archivePath));
        QCOMPARE(backend.selectedConnection().value("group").toString(), QString("Archive / Production"));

        // Move host explicitly, and verify Undo restores previous folder.
        QVERIFY(backend.moveConnectionToGroup(hId, QString()));
        QCOMPARE(backend.selectedConnection().value("group").toString(), QString(""));
        backend.undo();
        QCOMPARE(backend.selectedConnection().value("group").toString(), QString("Archive / Production"));

        // Delete folder moves contained hosts up to parent rather than deleting them.
        QVERIFY(backend.deleteGroup(QStringLiteral("Archive / Production")));
        QCOMPARE(backend.selectedConnection().value("group").toString(), QString("Archive"));

        // Reload from disk and verify empty folder "Infra" survived without hosts/credentials.
        Backend reloaded(path);
        QStringList reloadedPaths;
        for (const QVariant &v : reloaded.groups())
            reloadedPaths << v.toMap().value(QStringLiteral("path")).toString();
        QVERIFY(reloadedPaths.contains(QString("Infra")));
        QVERIFY(reloadedPaths.contains(QString("Archive")));
    }

    void rdpPromptFlowAndKeyringSave() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));

        QTemporaryDir dir;
        FakeKeyring keyring;
        Backend backend(dir.filePath("rdp.json"), nullptr, &keyring);
        backend.setProbeTimeoutMs(500);
        backend.setToolFinder(fakeTools({"sdl-freerdp3"}));

        int launches = 0;
        LaunchCommand lastCmd;
        QByteArray lastStdin;
        backend.setLaunchRunner([&](const LaunchCommand &cmd, const QByteArray &stdinData, QString *) {
            ++launches;
            lastCmd = cmd;
            lastStdin = stdinData;
            return true;
        });

        QVariantMap promptPayload;
        connect(&backend, &Backend::rdpLoginRequested, this, [&](const QString &, const QVariantMap &info) {
            promptPayload = info;
        });

        const QString rdpId = backend.addConnection({
            {"name", "win-box"},
            {"protocol", "rdp"},
            {"host", "127.0.0.1"},
            {"port", static_cast<int>(server.serverPort())},
            {"credentialMode", "none"},
        });

        // Precheck passes -> opens native Uplink RDP login dialog instead of launching bare sdl-freerdp3.
        backend.connectById(rdpId);
        QTRY_COMPARE(promptPayload.value("id").toString(), rdpId);
        QCOMPARE(launches, 0);

        // Submitting dialog credentials saves them to keyring and routes to internal RDP launcher.
        backend.submitRdpCredentials(rdpId, QStringLiteral("alice"), QStringLiteral("CORP"),
                                     QStringLiteral("Secret123!"), true);
        QCOMPARE(launches, 1);
        QCOMPARE(lastStdin, QByteArray("Secret123!\n"));
        QCOMPARE(lastCmd.program, QStringLiteral("uplink-internal-rdp"));
        QVERIFY(lastCmd.args.contains("/u:alice"));
        QVERIFY(lastCmd.args.contains("/d:CORP"));
        QVERIFY(lastCmd.args.contains("+dynamic-resolution"));
        QCOMPARE(keyring.secrets.value(rdpId), QString("Secret123!"));

        // Subsequent connects reuse saved keyring credentials directly; Connect as... re-prompts.
        promptPayload.clear();
        backend.connectById(rdpId);
        QTRY_COMPARE(launches, 2);
        QVERIFY(promptPayload.isEmpty());

        backend.connectRdpPrompted(rdpId);
        QTRY_COMPARE(promptPayload.value("id").toString(), rdpId);
        QCOMPARE(launches, 2);

        // Regression test for detached launch piping stdin cleanly.
#ifdef Q_OS_UNIX
        {
            QTemporaryDir pipeDir;
            const QString outFile = pipeDir.filePath(QStringLiteral("stdin.txt"));
            QString launchErr;
            QVERIFY2(launchDetachedWithStdin(
                         QStringLiteral("/bin/sh"),
                         {QStringLiteral("-c"), QStringLiteral("cat > \"$1\""), QStringLiteral("_"), outFile},
                         QByteArrayLiteral("secret-line\n"), &launchErr),
                     qPrintable(launchErr));
            QTRY_VERIFY(QFileInfo::exists(outFile) && QFileInfo(outFile).size() >= 12);
            QFile f(outFile);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), QByteArrayLiteral("secret-line\n"));
        }
#endif
    }

    void cliWorkflowWorksHeadless() {
        QTemporaryDir dir;
        const QString cfg = dir.filePath("cli.json");
        const QString bin = uplinkCliBinary();
        QVERIFY(QFile::exists(bin));

        auto run = [&](const QStringList &args) -> QPair<int, QByteArray> {
            QProcess proc;
            proc.start(bin, args);
            proc.waitForFinished(5000);
            return {proc.exitCode(), proc.readAllStandardOutput()};
        };

        auto [verCode, verOut] = run({"--version"});
        QCOMPARE(verCode, 0);
        QVERIFY(verOut.contains(UPLINK_VERSION));

        auto [credCode, credOut] = run({"credentials", "add", "--config", cfg, "--name", "Ops Key",
                                        "--kind", "ssh-key", "--user", "ops", "--key", "~/.ssh/id_ed25519", "--json"});
        QCOMPARE(credCode, 0);
        const QString credId = QJsonDocument::fromJson(credOut).object().value("id").toString();
        QVERIFY(!credId.isEmpty());

        auto [addCode, addOut] = run({"add", "--config", cfg, "--name", "cli-host", "--protocol", "ssh",
                                      "--host", "127.0.0.1", "--credential", credId, "--json"});
        QCOMPARE(addCode, 0);
        const QString hostId = QJsonDocument::fromJson(addOut).object().value("id").toString();
        QVERIFY(!hostId.isEmpty());

        auto [listCode, listOut] = run({"list", "--config", cfg, "--json"});
        QCOMPARE(listCode, 0);
        QCOMPARE(QJsonDocument::fromJson(listOut).array().size(), 1);

        const QString sshOut = dir.filePath("ssh_config");
        auto [expCode, _expOut] = run({"export", sshOut, "--format", "ssh", "--config", cfg, "--json"});
        QCOMPARE(expCode, 0);
        QFile sf(sshOut);
        QVERIFY(sf.open(QIODevice::ReadOnly));
        const QByteArray sData = sf.readAll();
        QVERIFY(sData.contains("User ops"));
        QVERIFY(sData.contains("IdentityFile ~/.ssh/id_ed25519"));

        // --all-workspaces --favorites returns only favorited hosts across workspaces with workspace metadata.
        QTemporaryDir xdgDir;
        const QString wsDir = xdgDir.filePath("uplink/workspaces");
        QDir().mkpath(wsDir);
        WorkspaceData wsA;
        wsA.meta.id = QStringLiteral("ws-a");
        wsA.meta.name = QStringLiteral("Alpha");
        wsA.meta.color = QStringLiteral("green");
        Connection favA;
        favA.id = QStringLiteral("fav-a");
        favA.name = QStringLiteral("alpha-ssh");
        favA.protocol = QStringLiteral("ssh");
        favA.host = QStringLiteral("10.0.0.1");
        favA.port = 22;
        favA.favorite = true;
        Connection nonFavA = favA;
        nonFavA.id = QStringLiteral("nonfav-a");
        nonFavA.name = QStringLiteral("alpha-hidden");
        nonFavA.favorite = false;
        wsA.hosts = {favA, nonFavA};
        QVERIFY(saveWorkspaceFile(wsDir + "/alpha.json", wsA, nullptr));

        WorkspaceData wsB;
        wsB.meta.id = QStringLiteral("ws-b");
        wsB.meta.name = QStringLiteral("Beta");
        wsB.meta.color = QStringLiteral("orange");
        Connection favB;
        favB.id = QStringLiteral("fav-b");
        favB.name = QStringLiteral("beta-rdp");
        favB.protocol = QStringLiteral("rdp");
        favB.host = QStringLiteral("10.0.0.2");
        favB.port = 3389;
        favB.favorite = true;
        wsB.hosts = {favB};
        QVERIFY(saveWorkspaceFile(wsDir + "/beta.json", wsB, nullptr));

        QProcess favProc;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("XDG_CONFIG_HOME"), xdgDir.path());
        env.insert(QStringLiteral("UPLINK_CONFIG_DIR"), xdgDir.filePath("uplink"));
        favProc.setProcessEnvironment(env);
        favProc.start(bin, {"list", "--all-workspaces", "--favorites", "--json"});
        QVERIFY(favProc.waitForFinished(5000));
        QCOMPARE(favProc.exitCode(), 0);
        const QJsonArray favArr = QJsonDocument::fromJson(favProc.readAllStandardOutput()).array();
        QCOMPARE(favArr.size(), 2);
        QCOMPARE(favArr[0].toObject().value("workspaceName").toString(), QStringLiteral("Alpha"));
        QCOMPARE(favArr[0].toObject().value("workspaceSlug").toString(), QStringLiteral("alpha"));
        QCOMPARE(favArr[0].toObject().value("workspaceColor").toString(), QStringLiteral("green"));
        QCOMPARE(favArr[0].toObject().value("id").toString(), QStringLiteral("fav-a"));
        QCOMPARE(favArr[1].toObject().value("workspaceName").toString(), QStringLiteral("Beta"));
        QCOMPARE(favArr[1].toObject().value("id").toString(), QStringLiteral("fav-b"));
        QVERIFY(!favArr[0].toObject().contains("password"));

        // `uplink check --all-workspaces --favorites --json` probes favorites in parallel and returns online/offline + reason.
        QTcpServer probeServer;
        QVERIFY(probeServer.listen(QHostAddress::LocalHost, 0));
        WorkspaceData wsCheck;
        wsCheck.meta.id = QStringLiteral("ws-chk");
        wsCheck.meta.name = QStringLiteral("CheckWS");
        wsCheck.meta.color = QStringLiteral("cyan");
        Connection onlineFav;
        onlineFav.id = QStringLiteral("chk-online");
        onlineFav.name = QStringLiteral("online-host");
        onlineFav.protocol = QStringLiteral("rdp");
        onlineFav.host = QStringLiteral("127.0.0.1");
        onlineFav.port = probeServer.serverPort();
        onlineFav.favorite = true;
        Connection offlineFav = onlineFav;
        offlineFav.id = QStringLiteral("chk-offline");
        offlineFav.name = QStringLiteral("offline-host");
        offlineFav.port = 1; // closed port on localhost
        wsCheck.hosts = {onlineFav, offlineFav};
        QTemporaryDir chkXdg;
        QDir().mkpath(chkXdg.filePath("uplink/workspaces"));
        QVERIFY(saveWorkspaceFile(chkXdg.filePath("uplink/workspaces/checkws.json"), wsCheck, nullptr));

        QProcess chkProc;
        QProcessEnvironment chkEnv = QProcessEnvironment::systemEnvironment();
        chkEnv.insert(QStringLiteral("XDG_CONFIG_HOME"), chkXdg.path());
        chkEnv.insert(QStringLiteral("UPLINK_CONFIG_DIR"), chkXdg.filePath("uplink"));
        chkProc.setProcessEnvironment(chkEnv);
        chkProc.start(bin, {"check", "--all-workspaces", "--favorites", "--timeout", "1000", "--json"});
        QVERIFY(chkProc.waitForFinished(5000));
        QCOMPARE(chkProc.exitCode(), 1); // exit 1 because one favorite is offline
        const QJsonArray chkArr = QJsonDocument::fromJson(chkProc.readAllStandardOutput()).array();
        QCOMPARE(chkArr.size(), 2);
        QCOMPARE(chkArr[0].toObject().value("online").toBool(), true);
        QCOMPARE(chkArr[0].toObject().value("workspaceSlug").toString(), QStringLiteral("checkws"));
        QCOMPARE(chkArr[1].toObject().value("online").toBool(), false);
        QVERIFY(!chkArr[1].toObject().value("reason").toString().isEmpty());
    }

    void connectionDefaultsPersistAndApplyToNewHosts() {
        QTemporaryDir xdgDir;
        QVERIFY(xdgDir.isValid());
        const QByteArray prevXdg = qgetenv("XDG_CONFIG_HOME");
        const QByteArray prevOverride = qgetenv("UPLINK_CONFIG_DIR");
        qputenv("XDG_CONFIG_HOME", xdgDir.path().toUtf8());
        qputenv("UPLINK_CONFIG_DIR", xdgDir.filePath("uplink").toUtf8());
        auto restoreXdg = qScopeGuard([&]() {
            if (prevXdg.isEmpty())
                qunsetenv("XDG_CONFIG_HOME");
            else
                qputenv("XDG_CONFIG_HOME", prevXdg);
            if (prevOverride.isEmpty())
                qunsetenv("UPLINK_CONFIG_DIR");
            else
                qputenv("UPLINK_CONFIG_DIR", prevOverride);
        });

        {
            Backend backend;
            backend.updateConnectionDefaults({
                {QStringLiteral("defaultProtocol"), QStringLiteral("rdp")},
                {QStringLiteral("rdpPort"), 3391},
                {QStringLiteral("rdpFullscreen"), true},
                {QStringLiteral("rdpAudio"), true},
                {QStringLiteral("rdpDynamicRes"), false},
                {QStringLiteral("rdpIgnoreCert"), true},
                {QStringLiteral("rdpCredentialMode"), QStringLiteral("none")},
                {QStringLiteral("sshExtraArgs"), QStringLiteral("-o ServerAliveInterval=30")},
                {QStringLiteral("precheckEnabled"), false},
                {QStringLiteral("probeTimeoutMs"), 2400},
            });
            const QString id = backend.addConnection({
                {QStringLiteral("name"), QStringLiteral("default-rdp")},
                {QStringLiteral("protocol"), QStringLiteral("rdp")},
                {QStringLiteral("host"), QStringLiteral("10.1.2.3")},
            });
            QVERIFY(!id.isEmpty());
            const QVariantMap conn = backend.selectedConnection();
            QCOMPARE(conn.value("port").toInt(), 3391);
            QCOMPARE(conn.value("fullscreen").toBool(), true);
            QCOMPARE(conn.value("audio").toBool(), true);
            QCOMPARE(conn.value("dynamicRes").toBool(), false);
            QCOMPARE(conn.value("ignoreCert").toBool(), true);
            QCOMPARE(conn.value("credentialMode").toString(), QString("none"));
        }

        // Reload fresh Backend against the same XDG_CONFIG_HOME and verify state.json persistence.
        Backend reloaded;
        const QVariantMap d = reloaded.connectionDefaults();
        QCOMPARE(d.value("defaultProtocol").toString(), QString("rdp"));
        QCOMPARE(d.value("rdpPort").toInt(), 3391);
        QCOMPARE(d.value("rdpFullscreen").toBool(), true);
        QCOMPARE(d.value("rdpAudio").toBool(), true);
        QCOMPARE(d.value("rdpDynamicRes").toBool(), false);
        QCOMPARE(d.value("rdpIgnoreCert").toBool(), true);
        QCOMPARE(d.value("sshExtraArgs").toString(), QString("-o ServerAliveInterval=30"));
        QCOMPARE(d.value("precheckEnabled").toBool(), false);
        QCOMPARE(d.value("probeTimeoutMs").toInt(), 2400);
        QCOMPARE(reloaded.defaultPortFor(QStringLiteral("rdp")), 3391);
    }

    void cliFixesAndDataIntegrity() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString bin = uplinkCliBinary();
        QVERIFY(QFile::exists(bin));

        auto run = [&](const QStringList &args) -> QPair<int, QByteArray> {
            QProcess proc;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("XDG_CONFIG_HOME"), dir.path());
            env.insert(QStringLiteral("UPLINK_CONFIG_DIR"), dir.filePath("uplink"));
            proc.setProcessEnvironment(env);
            proc.start(bin, args);
            proc.waitForFinished(5000);
            return {proc.exitCode(), proc.readAllStandardOutput()};
        };

        // 1) `workspaces create --color green MyLab` parses --color before name.
        auto [wsCode, wsOut] = run({"workspaces", "create", "--color", "green", "MyLab", "--json"});
        QCOMPARE(wsCode, 0);
        const QJsonObject wsObj = QJsonDocument::fromJson(wsOut).object();
        QCOMPARE(wsObj.value("name").toString(), QString("MyLab"));
        QCOMPARE(wsObj.value("color").toString(), QString("green"));

        // 2) Duplicate workspace slug is rejected instead of silently overwriting.
        auto [dupCode, dupOut] = run({"workspaces", "create", "MyLab", "--json"});
        Q_UNUSED(dupOut);
        QVERIFY(dupCode != 0);

        // 3) `add` supports --favorite, --key, --extra-args, --ignore-cert, --no-tls, --notes, and validates --credential.
        auto [badCredCode, badCredOut] = run({
            "add", "--workspace", "mylab", "--name", "bad", "--protocol", "ssh",
            "--host", "10.0.0.1", "--credential", "nonexistent", "--json"
        });
        Q_UNUSED(badCredOut);
        QVERIFY(badCredCode != 0);

        auto [credCode, credOut] = run({
            "credentials", "add", "--workspace", "mylab", "--name", "Ops Key",
            "--kind", "ssh-key", "--user", "ops", "--key", "~/.ssh/id_ed25519", "--json"
        });
        QCOMPARE(credCode, 0);
        const QString credId = QJsonDocument::fromJson(credOut).object().value("id").toString();
        QVERIFY(!credId.isEmpty());

        auto [addCode, addOut] = run({
            "add", "--workspace", "mylab", "--name", "app-01", "--protocol", "ssh",
            "--host", "10.0.0.10", "--group", "Cloud / Prod",
            "--credential", credId.left(8), "--extra-args", "-J bastion.example",
            "--notes", "primary", "--favorite", "--json"
        });
        QCOMPARE(addCode, 0);
        const QJsonObject hostObj = QJsonDocument::fromJson(addOut).object();
        QCOMPARE(hostObj.value("favorite").toBool(), true);
        QCOMPARE(hostObj.value("credentialId").toString(), credId);
        QCOMPARE(hostObj.value("extraArgs").toString(), QString("-J bastion.example"));
        QCOMPARE(hostObj.value("notes").toString(), QString("primary"));

        auto [webCode, webOut] = run({
            "add", "--workspace", "mylab", "--name", "http-dev", "--protocol", "web",
            "--host", "dev.local", "--no-tls", "--ignore-cert", "--json"
        });
        QCOMPARE(webCode, 0);
        const QJsonObject webObj = QJsonDocument::fromJson(webOut).object();
        QCOMPARE(webObj.value("useTls").toBool(), false);
        QCOMPARE(webObj.value("ignoreCert").toBool(), true);
        QCOMPARE(webObj.value("port").toInt(), 80);

        // 4) `credentials remove` clears dangling workspace/group defaultCredentialId refs.
        const QString wsPath = wsObj.value("path").toString();
        WorkspaceData ws;
        QVERIFY(loadWorkspaceFile(wsPath, &ws, nullptr));
        ws.meta.defaultCredentialId = credId;
        ws.setGroupDefaultCredentialId(QStringLiteral("Cloud / Prod"), credId);
        QVERIFY(saveWorkspaceFile(wsPath, ws, nullptr));

        auto [rmCredCode, rmCredOut] = run({"credentials", "remove", "--workspace", "mylab", credId.left(8), "--json"});
        Q_UNUSED(rmCredOut);
        QCOMPARE(rmCredCode, 0);
        WorkspaceData afterRm;
        QVERIFY(loadWorkspaceFile(wsPath, &afterRm, nullptr));
        QVERIFY(afterRm.meta.defaultCredentialId.isEmpty());
        QVERIFY(afterRm.groupDefaultCredentialId(QStringLiteral("Cloud / Prod")).isEmpty());

        // 5) `import` deduplicates groups by normalized path.
        const QString importFile = dir.filePath("dup-groups.json");
        WorkspaceData extra;
        extra.meta.id = QStringLiteral("ws-extra");
        extra.meta.name = QStringLiteral("Extra");
        extra.groups = {
            {QStringLiteral("Cloud / Prod"), QStringLiteral("c1"), {}},
            {QStringLiteral("Cloud / Staging"), QStringLiteral("c2"), {}},
        };
        extra.credentials = {
            {QStringLiteral("c1"), QStringLiteral("Cred 1"), QStringLiteral("user"), QStringLiteral("u1"), {}, {}, false, {}},
            {QStringLiteral("c2"), QStringLiteral("Cred 2"), QStringLiteral("user"), QStringLiteral("u2"), {}, {}, false, {}},
        };
        QVERIFY(saveWorkspaceFile(importFile, extra, nullptr));
        QVERIFY(saveWorkspaceFile(wsPath, afterRm, nullptr));
        // Seed one existing group without cred and import twice.
        afterRm.groups = {{QStringLiteral("Cloud/Prod"), {}, {}}};
        QVERIFY(saveWorkspaceFile(wsPath, afterRm, nullptr));
        auto [impCode1, impOut1] = run({"import", "--workspace", "mylab", importFile, "--json"});
        Q_UNUSED(impOut1);
        QCOMPARE(impCode1, 0);
        auto [impCode2, impOut2] = run({"import", "--workspace", "mylab", importFile, "--json"});
        Q_UNUSED(impOut2);
        QCOMPARE(impCode2, 0);
        WorkspaceData afterImp;
        QVERIFY(loadWorkspaceFile(wsPath, &afterImp, nullptr));
        int prodCount = 0;
        for (const GroupConfig &g : afterImp.groups) {
            if (g.path == QStringLiteral("Cloud / Prod"))
                ++prodCount;
        }
        QCOMPARE(prodCount, 1);

        // 6) ProxyJump round-trips through exportSshConfigFile and copyText keeps extraArgs.
        const QString sshExport = dir.filePath("exported_ssh_config");
        QVERIFY(exportSshConfigFile(sshExport, afterImp, nullptr));
        QFile sshFile(sshExport);
        QVERIFY(sshFile.open(QIODevice::ReadOnly));
        const QString sshText = QString::fromUtf8(sshFile.readAll());
        QVERIFY(sshText.contains(QStringLiteral("ProxyJump bastion.example")));

        Connection sshConn = Connection::fromJson(hostObj);
        QVERIFY(sshConn.copyText().contains(QStringLiteral("-J bastion.example")));

        // 7) Web ignoreCert falls back to Chromium with isolated profile when omarchy-launch-webapp is missing.
        Connection webConn = Connection::fromJson(webObj);
        const LaunchCommand webCmd = buildLaunchCommand(webConn, {}, false, [](const QString &name) {
#ifdef Q_OS_WIN
            return name == QStringLiteral("chrome") ? QStringLiteral("C:/Program Files/Google/Chrome/Application/chrome.exe") : QString();
#else
            return name == QStringLiteral("chromium") ? QStringLiteral("/usr/bin/chromium") : QString();
#endif
        });
        QVERIFY(webCmd.isValid());
#ifdef Q_OS_WIN
        QCOMPARE(webCmd.program, QStringLiteral("C:/Program Files/Google/Chrome/Application/chrome.exe"));
#else
        QCOMPARE(webCmd.program, QStringLiteral("/usr/bin/chromium"));
#endif
        QVERIFY(webCmd.args.contains(QStringLiteral("--ignore-certificate-errors")));
    }

    void undoPreservesKeyringSecretAndWorkspaceDeleteCleansUp() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        const QByteArray oldOverride = qgetenv("UPLINK_CONFIG_DIR");
        qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
        qputenv("UPLINK_CONFIG_DIR", dir.filePath("uplink").toUtf8());
        const auto restoreXdg = qScopeGuard([&] {
            if (oldXdg.isEmpty())
                qunsetenv("XDG_CONFIG_HOME");
            else
                qputenv("XDG_CONFIG_HOME", oldXdg);
            if (oldOverride.isEmpty())
                qunsetenv("UPLINK_CONFIG_DIR");
            else
                qputenv("UPLINK_CONFIG_DIR", oldOverride);
        });

        FakeKeyring keyring;
        {
            Backend backend({}, nullptr, &keyring);
            // Deleting a host with keyring password defers removal so undo restores it cleanly.
            const QString hostId = backend.addConnection({
                {QStringLiteral("name"), QStringLiteral("win-undo")},
                {QStringLiteral("protocol"), QStringLiteral("rdp")},
                {QStringLiteral("host"), QStringLiteral("10.0.0.5")},
                {QStringLiteral("credentialMode"), QStringLiteral("custom")},
                {QStringLiteral("username"), QStringLiteral("admin")},
            }, QStringLiteral("rdp-secret"));
            QVERIFY(keyring.secrets.contains(hostId));

            QVERIFY(backend.deleteConnection(hostId));
            QVERIFY(keyring.secrets.contains(hostId)); // Still preserved while undoable!

            backend.undo();
            QCOMPARE(backend.totalCount(), 1);
            QVERIFY(keyring.secrets.contains(hostId));

            // Deleting a credential also preserves its secret across undo.
            const QString credId = backend.addCredential({
                {QStringLiteral("name"), QStringLiteral("corp-undo")},
                {QStringLiteral("kind"), QStringLiteral("password")},
                {QStringLiteral("username"), QStringLiteral("alice")},
            }, QStringLiteral("cred-secret"));
            QVERIFY(keyring.secrets.contains(credId));
            QVERIFY(backend.deleteCredential(credId));
            QVERIFY(keyring.secrets.contains(credId));
            backend.undo();
            QCOMPARE(backend.credentialCount(), 1);
            QVERIFY(keyring.secrets.contains(credId));

            // selectWorkspaceTarget switches by slug / name.
            const QString firstWsId = backend.activeWorkspaceId();
            const QString secondWsId = backend.createWorkspace(QStringLiteral("TempWS"), QStringLiteral("orange"));
            QCOMPARE(backend.activeWorkspaceId(), secondWsId);
            QVERIFY(backend.selectWorkspaceTarget(QStringLiteral("personal"))
                    || backend.selectWorkspaceTarget(firstWsId));
            QCOMPARE(backend.activeWorkspaceId(), firstWsId);

            // deleteWorkspace removes secrets belonging to deleted workspace.
            QVERIFY(backend.selectWorkspaceTarget(QStringLiteral("tempws")));
            const QString doomedCred = backend.addCredential({
                {QStringLiteral("name"), QStringLiteral("doomed")},
                {QStringLiteral("kind"), QStringLiteral("password")},
            }, QStringLiteral("doomed-secret"));
            QVERIFY(keyring.secrets.contains(doomedCred));
            QVERIFY(backend.deleteWorkspace(secondWsId));
            QVERIFY(!keyring.secrets.contains(doomedCred));

            // Pending deletion is flushed when switching workspace / destroying backend.
            QVERIFY(backend.deleteConnection(hostId));
            QVERIFY(keyring.secrets.contains(hostId));
        }
        // Backend destructor flushed unreferenced pending keyring removal.
        QVERIFY(keyring.secrets.values().count(QStringLiteral("rdp-secret")) == 0);
    }

    void safeDeviceTypeInferenceAndOverride() {
        auto make = [](const QString &name, const QString &proto, const QString &host,
                       int port = 0, const QString &notes = {}, const QString &explicitType = {}) {
            Connection c;
            c.id = Connection::newId();
            c.name = name;
            c.protocol = proto;
            c.host = host;
            c.port = port;
            c.notes = notes;
            c.deviceType = explicitType;
            return c;
        };

        // High-confidence positives.
        QCOMPARE(make("pve-01", "web", "https://pve.lab.example:8006", 8006).effectiveDeviceType(), QString("hypervisor"));
        QCOMPARE(make("Host 01", "web", "https://192.168.1.201/ui/", 443).effectiveDeviceType(), QString("hypervisor"));
        QCOMPARE(make("sw-core-01", "ssh", "10.0.0.2").effectiveDeviceType(), QString("switch"));
        QCOMPARE(make("fw-edge", "ssh", "10.0.0.1").effectiveDeviceType(), QString("firewall"));
        QCOMPARE(make("Core Switch", "ssh", "10.0.0.3").effectiveDeviceType(), QString("switch"));
        QCOMPARE(make("Office", "ssh", "mikrotik.lan").effectiveDeviceType(), QString("router"));
        QCOMPARE(make("ap-lobby-01", "ssh", "10.0.0.4").effectiveDeviceType(), QString("ap"));
        QCOMPARE(make("UniFi Controller", "web", "https://unifi.lan:8443", 8443).effectiveDeviceType(), QString("network"));
        QCOMPARE(make("Portainer", "web", "https://docker.internal.example:9443", 9443).effectiveDeviceType(), QString("container"));
        QCOMPARE(make("db-prod-01", "ssh", "10.0.0.8").effectiveDeviceType(), QString("database"));
        QCOMPARE(make("nas-01", "web", "http://nas-01.lan", 80).effectiveDeviceType(), QString("storage"));
        QCOMPARE(make("Backup Box", "web", "https://synology.home", 443).effectiveDeviceType(), QString("storage"));
        QCOMPARE(make("hp-laserjet", "web", "http://10.0.0.9", 80).effectiveDeviceType(), QString("printer"));
        QCOMPARE(make("Office CUPS", "web", "http://10.0.0.10:631", 631).effectiveDeviceType(), QString("printer"));
        QCOMPARE(make("nvr-01", "web", "http://10.0.0.11", 80).effectiveDeviceType(), QString("camera"));
        QCOMPARE(make("rack-ups", "web", "http://10.0.0.12", 80).effectiveDeviceType(), QString("ups"));
        QCOMPARE(make("plc-linea1", "vnc", "10.0.0.13").effectiveDeviceType(), QString("industrial"));
        QCOMPARE(make("HMI Panel", "vnc", "10.0.0.14").effectiveDeviceType(), QString("industrial"));
        QCOMPARE(make("scada-01", "rdp", "10.0.0.15").effectiveDeviceType(), QString("industrial"));
        QCOMPARE(make("pc-alice", "rdp", "10.0.0.50").effectiveDeviceType(), QString("pc"));
        QCOMPARE(make("macbook-pro", "vnc", "10.0.0.51").effectiveDeviceType(), QString("laptop"));
        QCOMPARE(make("workstation-02", "rdp", "10.0.0.52").effectiveDeviceType(), QString("pc"));
        QCOMPARE(make("srv-web-01", "ssh", "10.0.0.60").effectiveDeviceType(), QString("server"));
        QCOMPARE(make("App Server", "ssh", "10.0.0.61").effectiveDeviceType(), QString("server"));

        // Uncertain / trap names must stay unidentified (empty string).
        QCOMPARE(make("prod-app-01", "ssh", "10.10.20.11").effectiveDeviceType(), QString());
        QCOMPARE(make("win-erp-01", "rdp", "erp.internal.example").effectiveDeviceType(), QString());
        QCOMPARE(make("win-build-02", "rdp", "192.168.10.42").effectiveDeviceType(), QString());
        QCOMPARE(make("aws-api-01", "ssh", "10.0.0.70").effectiveDeviceType(), QString());
        QCOMPARE(make("swift-worker", "ssh", "10.0.0.71").effectiveDeviceType(), QString());
        QCOMPARE(make("nautilus", "ssh", "10.0.0.72").effectiveDeviceType(), QString());
        QCOMPARE(make("10.0.0.5", "ssh", "10.0.0.5").effectiveDeviceType(), QString());
        QCOMPARE(make("backups-01", "ssh", "10.0.0.75").effectiveDeviceType(), QString());
        QCOMPARE(make("groups-01", "ssh", "10.0.0.76").effectiveDeviceType(), QString());
        QCOMPARE(make("app-01", "ssh", "10.0.0.80", 22, "behind firewall").effectiveDeviceType(), QString());

        // Group default icon inheritance, override precedence, and JSON omission.
        WorkspaceData ws;
        ws.setGroupDefaultDeviceType(QStringLiteral("Network"), QStringLiteral("switch"));
        ws.setGroupDefaultDeviceType(QStringLiteral("Network / Edge"), QStringLiteral("firewall"));
        QCOMPARE(ws.effectiveGroupDeviceType(QStringLiteral("Network / Access")), QString("switch"));
        QCOMPARE(ws.effectiveGroupDeviceType(QStringLiteral("Network / Edge")), QString("firewall"));
        Connection inheritedHost = make("node-01", "ssh", "10.0.0.20");
        inheritedHost.group = QStringLiteral("Network / Access");
        bool inferred = true;
        QString sourceKind;
        QString sourceLabel;
        QCOMPARE(ws.resolveDeviceType(inheritedHost, &inferred, &sourceKind, &sourceLabel), QString("switch"));
        QVERIFY(!inferred);
        QCOMPARE(sourceKind, QString("group"));
        QCOMPARE(sourceLabel, QString("Network"));

        // Explicit host override beats group default.
        inheritedHost.deviceType = QStringLiteral("router");
        QCOMPARE(ws.resolveDeviceType(inheritedHost, &inferred, &sourceKind, &sourceLabel), QString("router"));
        QCOMPARE(sourceKind, QString("host"));

        // Removing a group's default credential preserves its defaultDeviceType.
        ws.setGroupDefaultCredentialId(QStringLiteral("Network"), QStringLiteral("cred-1"));
        removeCredentialReferences(ws, QStringLiteral("cred-1"));
        QCOMPARE(ws.groupDefaultCredentialId(QStringLiteral("Network")), QString());
        QCOMPARE(ws.groupDefaultDeviceType(QStringLiteral("Network")), QString("switch"));

        // mergeGroups preserves defaultDeviceType.
        QList<GroupConfig> dstGroups{{QStringLiteral("Cloud"), QString(), QString()}};
        const QList<GroupConfig> srcGroups{{QStringLiteral("Cloud"), QStringLiteral("c1"), QStringLiteral("cloud")}};
        mergeGroups(dstGroups, srcGroups);
        QCOMPARE(dstGroups.first().defaultDeviceType, QString("cloud"));
        const GroupConfig plainGroup{QStringLiteral("Plain"), QString(), QString()};
        QVERIFY(!plainGroup.toJson().contains("defaultDeviceType"));
        const GroupConfig swGroup{QStringLiteral("SW"), QString(), QStringLiteral("switch")};
        QCOMPARE(GroupConfig::fromJson(swGroup.toJson()).defaultDeviceType, QString("switch"));

        // Manual override wins even against heuristic, and empty deviceType is omitted from JSON.
        const Connection overrideConn = make("sw-lab", "ssh", "10.0.0.99", 22, {}, "pc");
        QCOMPARE(overrideConn.effectiveDeviceType(), QString("pc"));
        const QJsonObject overrideJson = overrideConn.toJson();
        QCOMPARE(overrideJson.value("deviceType").toString(), QString("pc"));
        QCOMPARE(Connection::fromJson(overrideJson).deviceType, QString("pc"));

        const Connection autoConn = make("prod-app-01", "ssh", "10.10.20.11");
        QVERIFY(!autoConn.toJson().contains("deviceType"));

        // CLI supports --type on add and list, and rejects invalid values on add.
        QTemporaryDir dir;
        const QString bin = uplinkCliBinary();
        auto run = [&](const QStringList &args) -> QPair<int, QByteArray> {
            QProcess proc;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("XDG_CONFIG_HOME"), dir.path());
            env.insert(QStringLiteral("UPLINK_CONFIG_DIR"), dir.filePath("uplink"));
            proc.setProcessEnvironment(env);
            proc.start(bin, args);
            proc.waitForFinished(5000);
            return {proc.exitCode(), proc.readAllStandardOutput()};
        };
        auto [okCode, okOut] = run({"add", "--name", "box-01", "--protocol", "ssh", "--host", "10.0.0.2", "--type", "network", "--json"});
        QCOMPARE(okCode, 0);
        QCOMPARE(QJsonDocument::fromJson(okOut).object().value("deviceType").toString(), QString("network"));
        auto [badCode, badOut] = run({"add", "--name", "box-02", "--protocol", "ssh", "--host", "10.0.0.3", "--type", "toaster", "--json"});
        Q_UNUSED(badOut);
        QVERIFY(badCode != 0);
        auto [pcCode, pcOut] = run({"add", "--name", "pc-01", "--protocol", "rdp", "--host", "10.0.0.4", "--json"});
        Q_UNUSED(pcOut);
        QCOMPARE(pcCode, 0);
        auto [listCode, listOut] = run({"list", "--type", "network", "--json"});
        QCOMPARE(listCode, 0);
        const QJsonArray listArr = QJsonDocument::fromJson(listOut).array();
        QCOMPARE(listArr.size(), 1);
        QCOMPARE(listArr.at(0).toObject().value("name").toString(), QString("box-01"));

        // Backend deviceTypeFilter combines with protocolFilter, group defaults apply to hosts, and clearFilters() resets.
        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        const QByteArray oldOverride = qgetenv("UPLINK_CONFIG_DIR");
        qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
        qputenv("UPLINK_CONFIG_DIR", dir.filePath("uplink").toUtf8());
        const auto restoreXdg = qScopeGuard([&] {
            if (oldXdg.isEmpty())
                qunsetenv("XDG_CONFIG_HOME");
            else
                qputenv("XDG_CONFIG_HOME", oldXdg);
            if (oldOverride.isEmpty())
                qunsetenv("UPLINK_CONFIG_DIR");
            else
                qputenv("UPLINK_CONFIG_DIR", oldOverride);
        });
        Backend backend;
        QCOMPARE(backend.totalCount(), 2);
        backend.setDeviceTypeFilter(QStringLiteral("pc"));
        QCOMPARE(backend.filteredCount(), 1);
        backend.setProtocolFilter(QStringLiteral("ssh"));
        QCOMPARE(backend.filteredCount(), 0);
        backend.clearFilters();
        QCOMPARE(backend.deviceTypeFilter(), QStringLiteral("all"));
        QCOMPARE(backend.protocolFilter(), QStringLiteral("all"));
        QCOMPARE(backend.filteredCount(), 2);

        // Creating a group with a default icon causes Auto hosts inside it to inherit that icon and match filters.
        const QString grpPath = backend.createGroup({}, QStringLiteral("Switches"), {}, QStringLiteral("switch"));
        QCOMPARE(grpPath, QStringLiteral("Switches"));
        backend.addConnection(QVariantMap{
            {QStringLiteral("name"), QStringLiteral("edge-99")},
            {QStringLiteral("protocol"), QStringLiteral("ssh")},
            {QStringLiteral("host"), QStringLiteral("10.0.0.99")},
            {QStringLiteral("group"), grpPath},
        });
        backend.setDeviceTypeFilter(QStringLiteral("switch"));
        QCOMPARE(backend.filteredCount(), 1);
        backend.setGroupDefaultDeviceType(grpPath, QStringLiteral("firewall"));
        QCOMPARE(backend.filteredCount(), 0);
        backend.setDeviceTypeFilter(QStringLiteral("firewall"));
        QCOMPARE(backend.filteredCount(), 1);
        backend.clearFilters();
    }

    void moveWorkspacePreservesNewerSource() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString path = workspaceSlugPath(defaultWorkspacesDir(), "local");
        const QString destination = config.directory.filePath("shared.json");
        WorkspaceData workspace = workspaceWithHost("local", "node");
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));
        QVERIFY(write(destination, "{}"));

        DeferredFilePicker picker;
        Backend backend({}, &picker);
        backend.openMoveWorkspaceToSharedPicker();
        workspace.hosts[0].name = "Edited on disk";
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));

        picker.choose(destination);
        QVERIFY(backend.statusIsError());
        QVERIFY(QFileInfo::exists(path));
        QFile originalDestination(destination);
        QVERIFY(originalDestination.open(QIODevice::ReadOnly));
        QCOMPARE(originalDestination.readAll(), QByteArray("{}"));
        originalDestination.close();

        backend.reloadActiveWorkspace();
        backend.openMoveWorkspaceToSharedPicker();
        const QString otherId = backend.createWorkspace("Second", "green");
        QVERIFY(!otherId.isEmpty());
        picker.choose(destination);
        QVERIFY2(!backend.statusIsError(), qPrintable(backend.statusMessage()));
        QCOMPARE(backend.activeWorkspaceId(), otherId);
        QVERIFY(!QFileInfo::exists(path));
        WorkspaceData moved;
        QVERIFY(loadWorkspaceFile(destination, &moved, nullptr));
        QCOMPARE(moved.meta.id, workspace.meta.id);
        QCOMPARE(moved.hosts[0].name, QString("Edited on disk"));
    }

    void switchingReloadsWorkspaceAndFailedEditsRollBack() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString first = workspaceSlugPath(defaultWorkspacesDir(), "alpha");
        const QString path = workspaceSlugPath(defaultWorkspacesDir(), "beta");
        QVERIFY(saveWorkspaceFile(first, workspaceWithHost("alpha", "other"), nullptr));
        WorkspaceData workspace = workspaceWithHost("beta", "node");
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));
        FakeKeyring keyring;
        Backend backend({}, nullptr, &keyring);
        QCOMPARE(backend.activeWorkspaceId(), QString("alpha"));

        workspace.hosts[0].name = "New name on disk";
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));
        backend.switchWorkspace(workspace.meta.id);
        backend.setSelectedId("node");
        QCOMPARE(backend.selectedConnection().value("name").toString(), workspace.hosts[0].name);

        workspace.hosts[0].name = "Concurrent modification";
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));
        const QString failedId = backend.addConnection({
            {"name", "Pending"}, {"host", "localhost"}, {"protocol", "rdp"},
            {"credentialMode", "custom"}, {"username", "alice"},
        }, "test-password");
        QVERIFY(failedId.isEmpty());
        QVERIFY(backend.statusIsError());
        QVERIFY(backend.workspaceConflict());
        QCOMPARE(backend.totalCount(), 1);
        QCOMPARE(backend.selectedId(), QString("node"));
        QVERIFY(!backend.canUndo());
        QVERIFY(keyring.secrets.isEmpty());

        backend.reloadActiveWorkspace();
        QCOMPARE(backend.selectedConnection().value("name").toString(), workspace.hosts[0].name);
        const QString added = backend.addConnection({{"name", "Retry"}, {"host", "localhost"}});
        QVERIFY2(!added.isEmpty(), qPrintable(backend.statusMessage()));
        WorkspaceData saved;
        QVERIFY(loadWorkspaceFile(path, &saved, nullptr));
        QCOMPARE(saved.hosts.size(), 2);
        QCOMPARE(saved.hosts[0].name, workspace.hosts[0].name);
    }

    void concurrentWorkspaceStateWritesPreserveOtherChanges() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString alphaPath = workspaceSlugPath(defaultWorkspacesDir(), "alpha");
        const QString betaPath = workspaceSlugPath(defaultWorkspacesDir(), "beta");
        QVERIFY(saveWorkspaceFile(alphaPath, workspaceWithHost("alpha", "alpha-host"), nullptr));
        QVERIFY(saveWorkspaceFile(betaPath, workspaceWithHost("beta", "beta-host"), nullptr));

        Backend first({}, nullptr);
        Backend second({}, nullptr);
        second.switchWorkspace("beta");
        Backend third({}, nullptr);
        QCOMPARE(third.activeWorkspaceId(), QString("beta"));
        second.toggleFavorite("beta-host");
        first.setColumnWidths(256, 400);
        third.setColumnWidths(300, 410);
        third.updateConnectionDefaults({{"sshPort", 2222}});
        first.toggleFavorite("alpha-host");

        AppState state;
        QVERIFY(loadAppState(defaultStatePath(), &state));
        QVERIFY(state.workspaceStates.value("beta").favorites.contains("beta-host"));
        QVERIFY(state.workspaceStates.value("alpha").favorites.contains("alpha-host"));
        QCOMPARE(state.workspaceStates.value("beta").sidebarWidth, 300);
        QCOMPARE(state.workspaceStates.value("alpha").sidebarWidth, 256);
        QCOMPARE(state.connectionDefaults.sshPort, 2222);
        QCOMPARE(state.activeWorkspaceId, QString("beta"));

        first.switchWorkspace("beta");
        QCOMPARE(first.favoriteCount(), 1);
        first.toggleFavorite("beta-host");
        QVERIFY(loadAppState(defaultStatePath(), &state));
        QVERIFY(!state.workspaceStates.value("beta").favorites.contains("beta-host"));
    }

    void workspaceWatcherRecoversAfterInvalidJson() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("watched.json");
        WorkspaceData workspace = workspaceWithHost("watched", "node");
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));
        const QString originalHash = fileContentHash(path);
        Backend backend(path);
        backend.setSelectedId("node");

        for (const bool changed : {false, true}) {
            QSaveFile broken(path);
            QVERIFY(broken.open(QIODevice::WriteOnly));
            QCOMPARE(broken.write("{"), 1);
            QVERIFY(broken.commit());
            QTRY_VERIFY(backend.workspaceConflict());
            QCOMPARE(backend.totalCount(), 1);

            if (changed)
                workspace.hosts[0].name = "Repaired";
            QVERIFY(saveWorkspaceFile(path, workspace, nullptr));
            if (!changed)
                QCOMPARE(fileContentHash(path), originalHash);
            QTRY_VERIFY(!backend.workspaceConflict());
            QCOMPARE(backend.selectedConnection().value("name").toString(), workspace.hosts[0].name);
        }
    }

    void cliParsesOptionValuesAndPositionalDelimiter() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString path = config.directory.filePath("standalone.json");
        const auto add = runUplink({"add", "--config=" + path, "--protocol=ssh",
                                    "--host", "localhost", "--notes", "--json"});
        QCOMPARE(add.code, 0);
        QVERIFY(add.output.startsWith("Added "));
        const auto list = runUplink({"list", "--config", path, "--json"});
        QCOMPARE(list.code, 0);
        const auto results = QJsonDocument::fromJson(list.output).array();
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().toObject().value("notes").toString(), QString("--json"));

        WorkspaceData workspace;
        QVERIFY(loadWorkspaceFile(path, &workspace, nullptr));
        workspace.hosts[0].id = "--flag";
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));
        const auto removed = runUplink({"remove", "--json", "--config", path, "--", "--flag"});
        QCOMPARE(removed.code, 0);
        QCOMPARE(QJsonDocument::fromJson(removed.output).object().value("removed").toString(), QString("--flag"));
    }

    void cliRejectsInvalidArgumentsBeforeTouchingWorkspace() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString path = config.directory.filePath("workspace.json");
        QVERIFY(saveWorkspaceFile(path, workspaceWithHost("test", "node"), nullptr));
        const QString hash = fileContentHash(path);
        for (const QStringList &arguments : QList<QStringList>{
                 {"remove", "node", "--config", path, "--jsno"},
                 {"remove", "node", "--config", path, "extra"},
                 {"remove", "node", "--config", path, "--workspace", "other"},
                 {"remove", "node", "--config"},
                 {"remove", "node", "--config", path, "--config", path},
                 {"add", "--config", path, "--host", "localhost", "--protocol", "ssh", "--port", "65536"},
                 {"credentials", "add", "--config", path, "--name", "User", "--kind", "invalid"},
                 {"import", path, "--config", path, "--format", "invalid"},
                 {"check", "--config", path, "--timeout", "0"},
                 {"list", "--all-workspaces", "--config", path}}) {
            const auto result = runUplink(arguments);
            QCOMPARE(result.code, 1);
            QVERIFY(!result.error.isEmpty());
            QVERIFY(result.output.isEmpty());
            QCOMPARE(fileContentHash(path), hash);
        }
    }

    void cliUsesActiveWorkspaceAndRejectsUnknownNames() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString alphaPath = workspaceSlugPath(defaultWorkspacesDir(), "alpha");
        const QString betaPath = workspaceSlugPath(defaultWorkspacesDir(), "beta");
        QVERIFY(saveWorkspaceFile(alphaPath, workspaceWithHost("id-alpha", "host-a"), nullptr));
        QVERIFY(saveWorkspaceFile(betaPath, workspaceWithHost("id-beta", "host-b"), nullptr));
        QVERIFY(updateAppState(defaultStatePath(), [](AppState &state) { state.activeWorkspaceId = "id-beta"; }));

        const auto listed = runUplink({"list", "--json"});
        QCOMPARE(listed.code, 0);
        const auto rows = QJsonDocument::fromJson(listed.output).array();
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toObject().value("id").toString(), QString("host-b"));
        const auto added = runUplink({"add", "--host", "localhost", "--protocol", "ssh", "--name", "New"});
        QCOMPARE(added.code, 0);
        WorkspaceData beta;
        QVERIFY(loadWorkspaceFile(betaPath, &beta, nullptr));
        QCOMPARE(beta.hosts.size(), 2);

        const auto typo = runUplink({"add", "--workspace", "btea", "--host", "localhost", "--protocol", "ssh"});
        QCOMPARE(typo.code, 1);
        QVERIFY(typo.error.contains("Workspace not found"));
        QVERIFY(!QFileInfo::exists(workspaceSlugPath(defaultWorkspacesDir(), "btea")));
        const auto removed = runUplink({"workspaces", "remove", "id-alpha", "--json"});
        QCOMPARE(removed.code, 0);
        QVERIFY(!QFileInfo::exists(alphaPath));
        QVERIFY(QFileInfo::exists(betaPath));
    }

    void cliUnlinkRejectsAmbiguousNamesAndPrefersExactId() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString firstPath = config.directory.filePath("one/inventory.json");
        const QString secondPath = config.directory.filePath("two/inventory.json");
        auto first = workspaceWithHost("first-id", "first-host");
        first.meta.name = "second-id";
        QVERIFY(saveWorkspaceFile(firstPath, first, nullptr));
        QVERIFY(saveWorkspaceFile(secondPath, workspaceWithHost("second-id", "second-host"), nullptr));
        QCOMPARE(runUplink({"workspaces", "link", firstPath}).code, 0);
        QCOMPARE(runUplink({"workspaces", "link", secondPath}).code, 0);

        const auto ambiguous = runUplink({"workspaces", "unlink", "inventory", "--json"});
        QCOMPARE(ambiguous.code, 1);
        QVERIFY(ambiguous.error.contains("Ambiguous workspace"));
        const auto exact = runUplink({"workspaces", "unlink", "second-id", "--json"});
        QCOMPARE(exact.code, 0);
        QCOMPARE(QJsonDocument::fromJson(exact.output).object().value("unlinked").toString(), secondPath);
        QVERIFY(QFileInfo::exists(secondPath));

        QVERIFY(QFile::remove(firstPath));
        const auto missing = runUplink({"list", "--workspace", firstPath, "--json"});
        QCOMPARE(missing.code, 1);
        QVERIFY(missing.error.contains("missing or unreadable"));
        QCOMPARE(runUplink({"workspaces", "unlink", firstPath}).code, 0);
    }

    void cliExportProtectsSourceAndReportsSshHostCount() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString source = config.directory.filePath("inventory.json");
        const QString target = config.directory.filePath("ssh_config");
        WorkspaceData workspace = workspaceWithHost("inventory", "ssh-host");
        Connection web = workspace.hosts[0];
        web.id = "web-host";
        web.protocol = "web";
        workspace.hosts.append(web);
        QVERIFY(saveWorkspaceFile(source, workspace, nullptr));
        const QString hash = fileContentHash(source);
        for (const QString &format : {QString("ssh"), QString("json")}) {
            const auto result = runUplink({"export", source, "--config", source, "--format", format, "--json"});
            QCOMPARE(result.code, 1);
            QVERIFY(result.error.contains("source workspace"));
            QCOMPARE(fileContentHash(source), hash);
        }
        const auto invalid = runUplink({"export", target, "--config", source, "--format", "invalid", "--json"});
        QCOMPARE(invalid.code, 1);
        QVERIFY(!QFileInfo::exists(target));
        const auto ssh = runUplink({"export", target, "--config", source, "--format", "ssh", "--json"});
        QCOMPARE(ssh.code, 0);
        const auto result = QJsonDocument::fromJson(ssh.output).object();
        QCOMPARE(result.value("format").toString(), QString("ssh"));
        QCOMPARE(result.value("exported").toInt(), 1);
        QVERIFY(QFileInfo::exists(target));
    }

    void cliDeletionPrefersExactIdsAndRejectsAmbiguousPrefixes() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString path = config.directory.filePath("inventory.json");
        WorkspaceData workspace = workspaceWithHost("inventory", "abc-long");
        Connection exactHost = workspace.hosts.first();
        exactHost.id = "abc";
        workspace.hosts.append(exactHost);
        Credential longerCredential;
        longerCredential.id = "cred-long";
        longerCredential.name = "Long";
        Credential exactCredential = longerCredential;
        exactCredential.id = "cred";
        workspace.credentials = {longerCredential, exactCredential};
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));

        const CliResult ambiguousHost = runUplink({"remove", "ab", "--config", path, "--json"});
        QCOMPARE(ambiguousHost.code, 1);
        QVERIFY(ambiguousHost.error.contains("Ambiguous"));
        const CliResult ambiguousCredential = runUplink({"credentials", "remove", "cr", "--config", path, "--json"});
        QCOMPARE(ambiguousCredential.code, 1);
        QVERIFY(ambiguousCredential.error.contains("Ambiguous"));

        const CliResult removeHost = runUplink({"remove", "abc", "--config", path, "--json"});
        QCOMPARE(removeHost.code, 0);
        QCOMPARE(QJsonDocument::fromJson(removeHost.output).object().value("removed").toString(), QString("abc"));
        const CliResult removeCredential = runUplink({"credentials", "remove", "cred", "--config", path, "--json"});
        QCOMPARE(removeCredential.code, 0);
        QCOMPARE(QJsonDocument::fromJson(removeCredential.output).object().value("removed").toString(), QString("cred"));

        WorkspaceData saved;
        QVERIFY(loadWorkspaceFile(path, &saved, nullptr));
        QCOMPARE(saved.hosts.size(), 1);
        QCOMPARE(saved.hosts.first().id, QString("abc-long"));
        QCOMPARE(saved.credentials.size(), 1);
        QCOMPARE(saved.credentials.first().id, QString("cred-long"));
        QCOMPARE(runUplink({"remove", "abc-l", "--config", path, "--json"}).code, 0);
    }

    void tcpProbeCompletesAsynchronouslyAndSupportsCancellation() {
        QTcpServer listener;
        QVERIFY(listener.listen(QHostAddress::LocalHost));
        QObject owner;
        QList<TcpProbeResult> results;
        auto complete = [&](const TcpProbeResult &result) { results.append(result); };

        startTcpProbe(&owner, "127.0.0.1", listener.serverPort(), 500, complete);
        delete startTcpProbe(&owner, "127.0.0.1", listener.serverPort(), 500, complete);
        startTcpProbe(&owner, "127.0.0.1", 65536, 500, complete);
        QVERIFY(results.isEmpty());
        QTRY_COMPARE(results.size(), 2);
        QCOMPARE(std::count_if(results.cbegin(), results.cend(), [](const TcpProbeResult &result) {
            return result.online() && result.latencyMs >= 0;
        }), 1);
        QCOMPARE(std::count_if(results.cbegin(), results.cend(), [](const TcpProbeResult &result) {
            return result.outcome == TcpProbeResult::Outcome::InvalidEndpoint;
        }), 1);
    }

    void switchingWorkspaceCancelsBatchAndLaunchForSharedHostId() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        QTcpServer listener;
        QVERIFY(listener.listen(QHostAddress::LocalHost));
        WorkspaceData first = workspaceWithHost("alpha", "shared");
        first.hosts[0].protocol = "web";
        first.hosts[0].host = "127.0.0.1";
        first.hosts[0].port = listener.serverPort();
        WorkspaceData second = first;
        second.meta.id = "beta";
        second.meta.name = "Beta";
        for (int i = 0; i < kMaxConcurrentTcpProbes + 2; ++i) {
            Connection host = first.hosts[0];
            host.id = QString::number(i);
            first.hosts.append(host);
        }
        QVERIFY(saveWorkspaceFile(workspaceSlugPath(defaultWorkspacesDir(), "alpha"), first, nullptr));
        QVERIFY(saveWorkspaceFile(workspaceSlugPath(defaultWorkspacesDir(), "beta"), second, nullptr));

        Backend backend({}, nullptr);
        backend.setToolFinder(fakeTools({"xdg-open"}));
        int launches = 0;
        backend.setLaunchRunner([&](const LaunchCommand &, const QByteArray &, QString *) {
            ++launches;
            return true;
        });
        backend.probeVisible();
        backend.connectById("shared");
        QVERIFY(backend.probing());
        QVERIFY(backend.launching());
        backend.switchWorkspace("beta");
        QVERIFY(!backend.probing());
        QVERIFY(!backend.launching());
        backend.setSelectedId("shared");
        QCOMPARE(backend.selectedConnection().value("probeState").toString(), QString("unknown"));
        backend.connectById("shared");
        backend.probeVisible();
        QTRY_COMPARE(launches, 1);
        QTRY_VERIFY(!backend.probing() && !backend.launching());
        QCOMPARE(backend.selectedConnection().value("probeState").toString(), QString("online"));
    }

    void deletingConnectionCancelsPrecheckAndForceSupersedesIt() {
        QTemporaryDir directory;
        QTcpServer listener;
        QVERIFY(listener.listen(QHostAddress::LocalHost));
        Backend backend(directory.filePath("workspace.json"));
        backend.setToolFinder(fakeTools({"xdg-open"}));
        int launches = 0;
        backend.setLaunchRunner([&](const LaunchCommand &, const QByteArray &, QString *) {
            ++launches;
            return true;
        });
        QSignalSpy unreachable(&backend, &Backend::launchUnreachable);
        const QVariantMap data {
            {"host", "127.0.0.1"}, {"protocol", "web"}, {"port", static_cast<int>(listener.serverPort())},
        };
        const QString deleted = backend.addConnection(data);
        QVERIFY(!deleted.isEmpty());
        backend.connectById(deleted);
        QVERIFY(backend.deleteConnection(deleted));
        QVERIFY(!backend.launching());

        const QString forced = backend.addConnection(data);
        backend.connectById(forced);
        backend.connectById(forced, true);
        QCOMPARE(launches, 1);
        QCoreApplication::processEvents();
        QCOMPARE(launches, 1);
        QCOMPARE(unreachable.size(), 0);
        QVERIFY(!backend.launching());
    }

    void delayedKeyringLookupCannotLaunchAfterSwitchingAwayAndBack() {
        class DelayedKeyring : public FakeKeyring {
        public:
            LookupCallback pending;
            void lookup(const QString &, LookupCallback callback) override { pending = std::move(callback); }
        } keyring;

        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        Backend backend({}, nullptr, &keyring);
        backend.setPrecheckEnabled(false);
        backend.setToolFinder(fakeTools({"sdl-freerdp3"}));
        int launches = 0;
        backend.setLaunchRunner([&](const LaunchCommand &, const QByteArray &, QString *) {
            ++launches;
            return true;
        });
        const QString first = backend.activeWorkspaceId();
        const QString id = backend.addConnection({
            {"name", "RDP"}, {"host", "localhost"}, {"protocol", "rdp"},
            {"credentialMode", "custom"}, {"username", "user"},
        }, "test-password");
        const QString other = backend.createWorkspace("Second", "green");
        backend.switchWorkspace(first);
        backend.connectById(id);
        QVERIFY(keyring.pending);
        backend.switchWorkspace(other);
        backend.switchWorkspace(first);
        auto stale = std::exchange(keyring.pending, {});
        stale(true, "test-password", {});
        QCOMPARE(launches, 0);
        backend.connectById(id);
        QVERIFY(keyring.pending);
        auto current = std::exchange(keyring.pending, {});
        current(true, "test-password", {});
        QCOMPARE(launches, 1);
    }

    void failedRdpLaunchDoesNotRememberCredentials() {
        QTemporaryDir directory;
        FakeKeyring keyring;
        Backend backend(directory.filePath("rdp.json"), nullptr, &keyring);
        backend.setLaunchRunner([](const LaunchCommand &, const QByteArray &, QString *) { return false; });
        const QString id = backend.addConnection({
            {"name", "RDP"}, {"host", "localhost"}, {"protocol", "rdp"}, {"credentialMode", "none"},
        });
        QSignalSpy failure(&backend, &Backend::launchFailed);
        backend.submitRdpCredentials(id, "user", {}, "test-password", true);
        QCOMPARE(failure.size(), 1);
        QVERIFY(!failure.first().at(3).toString().isEmpty());
        QVERIFY(keyring.secrets.isEmpty());
        QCOMPARE(backend.recentCount(), 0);
        QCOMPARE(backend.selectedConnection().value("credentialMode").toString(), QString("none"));
    }

    void cliCheckPrefersExactIdAndCompletesQueuedTargets() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        QTcpServer listener;
        QVERIFY(listener.listen(QHostAddress::LocalHost));
        listener.setMaxPendingConnections(64);
        WorkspaceData workspace = workspaceWithHost("test", "node-long");
        workspace.hosts[0].host.clear();
        workspace.hosts[0].favorite = true;
        Connection online;
        online.id = "node";
        online.name = "Node";
        online.protocol = "ssh";
        online.host = "127.0.0.1";
        online.port = listener.serverPort();
        workspace.hosts.append(online);
        for (int i = 0; i < kMaxConcurrentTcpProbes + 2; ++i) {
            Connection missing = workspace.hosts[0];
            missing.id = QString("missing-%1").arg(i);
            workspace.hosts.append(missing);
        }
        const QString path = config.directory.filePath("test.json");
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));

        const auto exact = runUplink({"check", "node", "--config", path, "--json", "--timeout", "500"});
        QCOMPARE(exact.code, 0);
        const auto matches = QJsonDocument::fromJson(exact.output).array();
        QCOMPARE(matches.size(), 1);
        QVERIFY(matches.first().toObject().value("online").toBool());

        const auto favorite = runUplink({"check", "node", "--favorites", "--config", path, "--json"});
        QCOMPARE(favorite.code, 1);
        QVERIFY(favorite.output.isEmpty());

        const auto all = runUplink({"check", "--config", path, "--json", "--timeout", "500"});
        QCOMPARE(all.code, 1);
        const auto rows = QJsonDocument::fromJson(all.output).array();
        QCOMPARE(rows.size(), workspace.hosts.size());
        QCOMPARE(rows.first().toObject().value("reason").toString(), QString("Invalid host or port"));
        QCOMPARE(rows.last().toObject().value("id").toString(), workspace.hosts.last().id);
    }

    void webPrechecksUseTheBrowserEndpoint() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString path = config.directory.filePath("web.json");
        QTcpServer listener;
        QVERIFY(listener.listen(QHostAddress::LocalHost, 0));
        const int port = listener.serverPort();
        const QString url = QStringLiteral("http://127.0.0.1:%1/console").arg(port);
        const CliResult added = runUplink({"add", "--protocol", "web", "--host", url, "--config", path, "--json"});
        QCOMPARE(added.code, 0);
        const QJsonObject entry = QJsonDocument::fromJson(added.output).object();
        QCOMPARE(entry.value("port").toInt(), port);
        const QString id = entry.value("id").toString();
        const CliResult checked = runUplink({"check", id, "--config", path, "--json"});
        QCOMPARE(checked.code, 0);
        const QJsonObject result = QJsonDocument::fromJson(checked.output).array().first().toObject();
        QCOMPARE(result.value("port").toInt(), port);
        QVERIFY(result.value("online").toBool());

        Backend backend(path);
        backend.setToolFinder(fakeTools({"xdg-open"}));
        QString launched;
        backend.setLaunchRunner([&](const LaunchCommand &command, const QByteArray &, QString *) {
            launched = command.args.constLast();
            return true;
        });
        backend.connectById(id);
        QTRY_COMPARE(launched, url);

        Connection connection;
        connection.protocol = "web";
        connection.host = "http://localhost/console";
        connection.port = 443;
        QCOMPARE(connection.effectivePort(), 80);
        connection.host = "127.0.0.1/console";
        connection.useTls = false;
        connection.port = port;
        QCOMPARE(connection.targetUrl(), url);
    }

    void importKeepsInheritedWorkspaceCredential() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString sourcePath = config.directory.filePath("source.json");
        const QString cliPath = config.directory.filePath("cli.json");
        const QString guiPath = config.directory.filePath("gui.json");
        WorkspaceData source = workspaceWithHost("source", "imported-node");
        source.hosts[0].credentialMode = "inherit";
        Credential inherited;
        inherited.id = "source-default";
        inherited.name = "Source default";
        inherited.username = "ops";
        source.credentials.append(inherited);
        source.meta.defaultCredentialId = inherited.id;
        QVERIFY(saveWorkspaceFile(sourcePath, source, nullptr));

        WorkspaceData destination;
        destination.meta.id = "destination";
        destination.meta.name = "Destination";
        Credential existing = inherited;
        existing.id = "target-default";
        existing.username = "deploy";
        destination.credentials.append(existing);
        destination.meta.defaultCredentialId = existing.id;
        QVERIFY(saveWorkspaceFile(cliPath, destination, nullptr));
        QVERIFY(saveWorkspaceFile(guiPath, destination, nullptr));

        QCOMPARE(runUplink({"import", sourcePath, "--config", cliPath, "--json"}).code, 0);
        Backend backend(guiPath);
        QVERIFY(backend.importFromPath(sourcePath));
        for (const QString &path : {cliPath, guiPath}) {
            WorkspaceData merged;
            QVERIFY(loadWorkspaceFile(path, &merged, nullptr));
            QCOMPARE(merged.hosts.size(), 1);
            QCOMPARE(merged.meta.defaultCredentialId, existing.id);
            QCOMPARE(merged.resolveCredential(merged.hosts.first()).username, inherited.username);
        }
    }

    void missingJsonImportFailsWithoutCreatingDestination() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString missing = config.directory.filePath("missing.json");
        const QString destination = config.directory.filePath("new.json");
        const CliResult result = runUplink({"import", missing, "--config", destination, "--json"});
        QCOMPARE(result.code, 1);
        QVERIFY(result.error.contains("missing.json"));
        QVERIFY(!QFileInfo::exists(destination));

        Backend backend(destination);
        QVERIFY(!backend.importFromPath(missing));
        QVERIFY(backend.statusIsError());
        QVERIFY(!QFileInfo::exists(destination));
    }

    void readOnlyWorkspaceDoesNotRememberChangedLogin() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString path = config.directory.filePath("shared.json");
        WorkspaceData workspace = workspaceWithHost("shared", "rdp");
        workspace.hosts[0].protocol = "rdp";
        workspace.hosts[0].credentialMode = "custom";
        workspace.hosts[0].username = "existing";
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr, {true, true}));
        FakeKeyring keyring;
        Backend backend({}, nullptr, &keyring);
        QVERIFY(backend.linkWorkspace(path, true));
        backend.setSelectedId("rdp");

        QStringList launchedArgs;
        backend.setLaunchRunner([&](const LaunchCommand &command, const QByteArray &, QString *) {
            launchedArgs = command.args;
            return true;
        });
        const QString hash = fileContentHash(path);
        backend.submitRdpCredentials("rdp", "different", {}, "test-secret", true);
        QVERIFY(launchedArgs.contains("/u:different"));
        QVERIFY(backend.statusIsError());
        QVERIFY(keyring.secrets.isEmpty());
        QCOMPARE(backend.selectedConnection().value("username").toString(), QString("existing"));
        QCOMPARE(fileContentHash(path), hash);

        backend.submitRdpCredentials("rdp", "existing", {}, "test-secret", true);
        QCOMPARE(keyring.secrets.value("rdp"), QString("test-secret"));
        QCOMPARE(fileContentHash(path), hash);
        Backend reloaded({}, nullptr, &keyring);
        reloaded.setSelectedId("rdp");
        QVERIFY(reloaded.selectedConnection().value("hasKeyringPassword").toBool());
    }

    void panelUsesWorkspaceIdsForGroupingAndLaunch() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString firstPath = config.directory.filePath("first/inventory.json");
        const QString secondPath = config.directory.filePath("second/inventory.json");
        WorkspaceData first = workspaceWithHost("ws-first", "first-host");
        first.meta.name = "ws-second";
        WorkspaceData second = workspaceWithHost("ws-second", "second-host");
        second.meta.name = "Z Second";
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        second.hosts[0].port = server.serverPort();
        QVERIFY(saveWorkspaceFile(firstPath, first, nullptr));
        QVERIFY(saveWorkspaceFile(secondPath, second, nullptr));
        QCOMPARE(runUplink({"workspaces", "link", firstPath}).code, 0);
        QCOMPARE(runUplink({"workspaces", "link", secondPath}).code, 0);
        const CliResult results = runUplink({"list", "--all-workspaces", "--json"});
        QCOMPARE(results.code, 0);
        const QJsonArray rows = QJsonDocument::fromJson(results.output).array();
        QCOMPARE(rows.size(), 2);

        QFile model(QFINDTESTDATA("../share/omarchy-plugin/io.github.gbordiga.uplink-panel/Model.js"));
        QVERIFY(model.open(QIODevice::ReadOnly));
        QCOMPARE(model.readLine().trimmed(), QByteArray(".pragma library"));
        QJSEngine js;
        const QJSValue script = js.evaluate(QString::fromUtf8(model.readAll()), model.fileName());
        QVERIFY2(!script.isError(), qPrintable(script.toString()));
        const QJSValue json = js.globalObject().property("JSON");
        const QJSValue panelRows = json.property("parse").call({QString::fromUtf8(results.output)});
        const QJSValue favorites = js.globalObject().property("sanitizeFavorites").call({panelRows});
        QVERIFY2(!favorites.isError(), qPrintable(favorites.toString()));
        const QJSValue groups = js.globalObject().property("collectWorkspaces").call({favorites});
        QCOMPARE(groups.property("length").toInt(), 2);
        QCOMPARE(groups.property(1).property("key").toString(), QString("ws-second"));
        const QJSValue selected = favorites.property(1);
        const QJSValue arguments = js.globalObject().property("workspaceArgs").call({selected});
        QCOMPARE(arguments.property("length").toInt(), 1);
        const QStringList selector{arguments.property(0).toString()};
        QCOMPARE(selector, QStringList{"--workspace=ws-second"});
        const QString probeKey = js.globalObject().property("probeKey").call({selected}).toString();
        const CliResult probe = runUplink(QStringList{"check"} + selector + QStringList{"second-host", "--json"});
        QCOMPARE(probe.code, 0);
        const QJsonObject target = QJsonDocument::fromJson(probe.output).array().first().toObject();
        QCOMPARE(target.value("id").toString(), QString("second-host"));
        QCOMPARE(target.value("port").toInt(), static_cast<int>(server.serverPort()));
        const CliResult allProbes = runUplink({"check", "second-host", "--all-workspaces", "--json"});
        QCOMPARE(allProbes.code, 0);
        const QJSValue checked = json.property("parse").call({QString::fromUtf8(allProbes.output)}).property(0);
        QCOMPARE(checked.property("workspaceId").toString(), QString("ws-second"));
        QCOMPARE(js.globalObject().property("probeKey").call({checked}).toString(), probeKey);

        Backend backend({}, nullptr);
        backend.setToolFinder(fakeTools({"ssh", "xdg-terminal-exec"}));
        backend.setLaunchRunner([](const LaunchCommand &, const QByteArray &, QString *) { return true; });
        QVERIFY(backend.openConnectionTarget(selected.property("workspaceId").toString(), "second-host"));
        QCOMPARE(backend.activeWorkspaceId(), QString("ws-second"));
    }

    void managedWorkspaceWriteReportsCommittedFileSeparately() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString path = workspaceSlugPath(defaultWorkspacesDir(), "alpha");
        WorkspaceData workspace = workspaceWithHost("alpha", "node");
        workspace.hosts[0].favorite = true;
        CliResult competing;
        const auto initial = writeWorkspace(workspace, path, false, [&] {
            competing = runUplink({"add", "--config", path, "--protocol", "ssh",
                                   "--host", "localhost", "--name", "Concurrent writer"});
            return false;
        });
        QVERIFY(initial.status == WorkspaceWriteStatus::StateError);
        QVERIFY(initial.fileCommitted());
        QCOMPARE(workspace.contentHash, fileContentHash(path));
        QCOMPARE(competing.code, 1);
        QVERIFY(competing.error.contains("Could not write"));

        WorkspaceData stale = workspace;
        WorkspaceData saved;
        QVERIFY(loadWorkspaceFile(path, &saved, nullptr));
        QCOMPARE(saved.hosts.size(), 1);
        QVERIFY(!saved.hosts[0].favorite);

        workspace.hosts[0].name = "Updated";
        bool stateCalled = false;
        const auto standalone = writeWorkspace(workspace, path, true, [&] {
            stateCalled = true;
            return false;
        });
        QVERIFY(standalone.status == WorkspaceWriteStatus::Committed);
        QVERIFY(!stateCalled);

        const auto conflicting = writeWorkspace(stale, path, false, [&] {
            stateCalled = true;
            return true;
        });
        QVERIFY(conflicting.status == WorkspaceWriteStatus::Changed);
        QVERIFY(!stateCalled);
        QVERIFY(loadWorkspaceFile(path, &saved, nullptr));
        QCOMPARE(saved.hosts[0].name, QString("Updated"));
        QVERIFY(saved.hosts[0].favorite);
    }

    void stateFailurePreservesFileAndGuiCanRetryPersonalChanges() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString workspacePath = workspaceSlugPath(defaultWorkspacesDir(), "alpha");
        const QString statePath = defaultStatePath();
        QVERIFY(saveWorkspaceFile(workspacePath, workspaceWithHost("alpha", "node"), nullptr));
        const QByteArray invalidState("{broken");
        QVERIFY(write(statePath, invalidState));
        AppState state;
        QVERIFY(!loadAppState(statePath, &state));

        Backend backend({}, nullptr);
        const QString id = backend.addConnection({
            {"name", "Kept"}, {"host", "localhost"}, {"protocol", "ssh"}, {"favorite", true},
        });
        QVERIFY(!id.isEmpty());
        QVERIFY(backend.statusIsError());
        QVERIFY(backend.statusMessage().contains("Local workspace state could not be saved"));
        QVERIFY(backend.canUndo());
        QCOMPARE(backend.favoriteCount(), 1);
        WorkspaceData committed;
        QVERIFY(loadWorkspaceFile(workspacePath, &committed, nullptr));
        QCOMPARE(committed.hosts.size(), 2);

        const auto cli = runUplink({"add", "--workspace", "alpha", "--protocol", "ssh",
                                    "--host", "localhost", "--name", "Via CLI", "--json"});
        QCOMPARE(cli.code, 1);
        QVERIFY(cli.error.contains("Workspace file saved"));
        QFile corrupt(statePath);
        QVERIFY(corrupt.open(QIODevice::ReadOnly));
        QCOMPARE(corrupt.readAll(), invalidState);
        corrupt.close();
        QVERIFY(loadWorkspaceFile(workspacePath, &committed, nullptr));
        QCOMPARE(committed.hosts.size(), 3);

        QVERIFY(QFile::remove(statePath));
        backend.reloadActiveWorkspace();
        QCOMPARE(backend.favoriteCount(), 1);
        backend.setColumnWidths(256, 400);
        QVERIFY(!backend.statusIsError());
        QVERIFY(loadAppState(statePath, &state));
        QVERIFY(state.workspaceStates.value("alpha").favorites.contains(id));
        QCOMPARE(state.workspaceStates.value("alpha").sidebarWidth, 256);
#ifndef Q_OS_WIN
        QCOMPARE(QFileInfo(statePath).permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther),
                 QFileDevice::Permissions{});
#endif
    }

    void moveKeepsExistingDestinationWhenStateCannotBeSaved() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString sourcePath = workspaceSlugPath(defaultWorkspacesDir(), "local");
        const QString destinationPath = config.directory.filePath("shared.json");
        QVERIFY(saveWorkspaceFile(sourcePath, workspaceWithHost("local", "node"), nullptr));
        const QByteArray priorDestination("{}");
        QVERIFY(write(destinationPath, priorDestination));
        const QString priorHash = fileContentHash(destinationPath);
        const QString sourceHash = fileContentHash(sourcePath);
        QVERIFY(QDir().mkpath(defaultStatePath()));

        Backend backend({}, nullptr);
        QVERIFY(!backend.moveWorkspaceToSharedFile("local", destinationPath, true));
        QVERIFY(backend.statusIsError());
        QCOMPARE(fileContentHash(sourcePath), sourceHash);
        QCOMPARE(fileContentHash(destinationPath), priorHash);
        QVERIFY(!backend.activeWorkspaceLinked());

        QVERIFY(QDir().rmdir(defaultStatePath()));
        QVERIFY2(backend.moveWorkspaceToSharedFile("local", destinationPath, true), qPrintable(backend.statusMessage()));
        QVERIFY(!QFileInfo::exists(sourcePath));
        QVERIFY(backend.activeWorkspaceLinked());
        AppState state;
        QVERIFY(loadAppState(defaultStatePath(), &state));
        QCOMPARE(state.linkedWorkspaces.size(), 1);
        QCOMPARE(state.linkedWorkspaces.first().path, destinationPath);
    }

    void moveRefusesDestinationLinkedByAnotherInstance() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString sourcePath = workspaceSlugPath(defaultWorkspacesDir(), "local");
        const QString destinationPath = config.directory.filePath("linked.json");
        QVERIFY(saveWorkspaceFile(sourcePath, workspaceWithHost("local", "node"), nullptr));
        QVERIFY(saveWorkspaceFile(destinationPath, workspaceWithHost("other", "other-node"), nullptr));
        const QString destinationHash = fileContentHash(destinationPath);

        Backend first({}, nullptr);
        Backend second({}, nullptr);
        QVERIFY(second.linkWorkspace(destinationPath, true));
        QVERIFY(!first.moveWorkspaceToSharedFile("local", destinationPath, true));
        QVERIFY(first.statusIsError());
        QVERIFY(QFileInfo::exists(sourcePath));
        QCOMPARE(fileContentHash(destinationPath), destinationHash);
        AppState state;
        QVERIFY(loadAppState(defaultStatePath(), &state));
        QCOMPARE(state.linkedWorkspaces.size(), 1);
        QVERIFY(state.linkedWorkspaces.first().readOnly);
    }

    void staleWorkspaceDeletionKeepsFileAndKeyring() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString firstPath = workspaceSlugPath(defaultWorkspacesDir(), "alpha");
        const QString otherPath = workspaceSlugPath(defaultWorkspacesDir(), "other");
        WorkspaceData first = workspaceWithHost("alpha", "node");
        first.hosts[0].hasKeyringPassword = true;
        QVERIFY(saveWorkspaceFile(firstPath, first, nullptr));
        QVERIFY(saveWorkspaceFile(otherPath, workspaceWithHost("other", "other-node"), nullptr));
        FakeKeyring keyring;
        keyring.secrets.insert("node", "test-secret");
        Backend backend({}, nullptr, &keyring);
        QCOMPARE(backend.activeWorkspaceId(), QString("alpha"));

        first.hosts[0].name = "Externally edited";
        QVERIFY(saveWorkspaceFile(firstPath, first, nullptr));
        const QString changed = fileContentHash(firstPath);
        QVERIFY(!backend.deleteWorkspace("alpha"));
        QVERIFY(backend.workspaceConflict());
        QCOMPARE(backend.workspaces().size(), 2);
        QCOMPARE(fileContentHash(firstPath), changed);
        QVERIFY(keyring.secrets.contains("node"));

        backend.reloadActiveWorkspace();
        QVERIFY(backend.deleteWorkspace("alpha"));
        QVERIFY(!QFileInfo::exists(firstPath));
        QVERIFY(!keyring.secrets.contains("node"));
        QCOMPARE(backend.activeWorkspaceId(), QString("other"));
    }

    void legacyMigrationKeepsStateAndAllowsImmediateEdits() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        QVERIFY(QDir().mkpath(defaultConfigDir()));
        const QByteArray legacy = R"({"version":1,"connections":[{"id":"old","name":"Old","protocol":"ssh","host":"localhost","favorite":true}]})";
        QVERIFY(write(defaultConfigPath(), legacy));

        Backend backend({}, nullptr);
        QCOMPARE(backend.favoriteCount(), 1);
        Backend reopened({}, nullptr);
        QCOMPARE(reopened.activeWorkspaceId(), backend.activeWorkspaceId());
        QCOMPARE(reopened.favoriteCount(), 1);
        const QString id = backend.addConnection({{"name", "New"}, {"protocol", "ssh"}, {"host", "localhost"}});
        QVERIFY2(!id.isEmpty(), qPrintable(backend.statusMessage()));
        QVERIFY(!backend.workspaceConflict());
        QCOMPARE(backend.totalCount(), 2);
        QFile original(defaultConfigPath());
        QVERIFY(original.open(QIODevice::ReadOnly));
        QCOMPARE(original.readAll(), legacy);
    }

    void emptyLocalStateOverridesOldPersonalFields() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        const QString path = workspaceSlugPath(defaultWorkspacesDir(), "alpha");
        WorkspaceData workspace = workspaceWithHost("alpha", "node");
        workspace.hosts[0].favorite = true;
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));

        Backend first({}, nullptr);
        QCOMPARE(first.favoriteCount(), 1);
        first.toggleFavorite("node");
        QCOMPARE(first.favoriteCount(), 0);

        AppState state;
        QVERIFY(loadAppState(defaultStatePath(), &state));
        QVERIFY(state.workspaceStates.contains("alpha"));
        QVERIFY(state.workspaceStates.value("alpha").favorites.isEmpty());
        Backend reopened({}, nullptr);
        QCOMPARE(reopened.favoriteCount(), 0);
    }

    void securityAndIpv6AuditRegressions() {
        // Bracketed IPv6 literals strip brackets and optional port.
        Connection ipv6;
        ipv6.protocol = QStringLiteral("ssh");
        ipv6.host = QStringLiteral("[::1]:2222");
        QCOMPARE(ipv6.probeHost(), QStringLiteral("::1"));
        ipv6.host = QStringLiteral("[2001:db8::1]");
        QCOMPARE(ipv6.probeHost(), QStringLiteral("2001:db8::1"));

        // SSH extraArgs blocklist catches bundled short options, tab delimiters, and "--".
        auto fakeFinder = [](const QString &name) {
            return (name == QStringLiteral("ssh") || name == QStringLiteral("omarchy-launch-tui"))
                ? QStringLiteral("/bin/true")
                : QString();
        };
        const QStringList blockedArgs{
            QStringLiteral("-4oProxyCommand=id"),
            QStringLiteral("-vF /tmp/evil.cfg"),
            QStringLiteral("-to ProxyCommand=id"),
            QStringLiteral("-o \"ProxyCommand\tid\""),
            QStringLiteral("-o '\"ProxyCommand\"=id'"),
            QStringLiteral("-I /tmp/evil.so"),
            QStringLiteral("-o PKCS11Provider=/tmp/evil.so"),
            QStringLiteral("-o SecurityKeyProvider=/tmp/evil.so"),
            QStringLiteral("other.example"),
            QStringLiteral("--"),
        };
        for (const QString &bad : blockedArgs) {
            Connection c;
            c.protocol = QStringLiteral("ssh");
            c.host = QStringLiteral("example.com");
            c.extraArgs = bad;
            const LaunchCommand cmd = buildLaunchCommand(c, {}, false, fakeFinder);
            QVERIFY2(!cmd.error.isEmpty(), qPrintable(QStringLiteral("Expected block for: %1").arg(bad)));
        }
        // Safe extraArgs still pass cleanly.
        {
            Connection c;
            c.protocol = QStringLiteral("ssh");
            c.host = QStringLiteral("example.com");
            c.extraArgs = QStringLiteral("-4 -J bastion -o StrictHostKeyChecking=accept-new");
            const LaunchCommand cmd = buildLaunchCommand(c, {}, false, fakeFinder);
            QVERIFY2(cmd.error.isEmpty(), qPrintable(cmd.error));
        }

        // IPv6 host:port bracketing in displayTarget, copyText, and RDP/VNC launch args.
        {
            Connection rdp6;
            rdp6.protocol = QStringLiteral("rdp");
            rdp6.host = QStringLiteral("2001:db8::1");
            rdp6.port = 3390;
            QCOMPARE(rdp6.displayTarget(), QStringLiteral("[2001:db8::1]:3390"));
            QCOMPARE(rdp6.copyText(), QStringLiteral("[2001:db8::1]:3390"));
            const LaunchCommand rdpCmd = buildLaunchCommand(rdp6, {}, false, fakeFinder);
            QCOMPARE(rdpCmd.args.value(0), QStringLiteral("[2001:db8::1]:3390"));

            Connection vnc6;
            vnc6.protocol = QStringLiteral("vnc");
            vnc6.host = QStringLiteral("2001:db8::1");
            vnc6.port = 5901;
            const LaunchCommand vncCmd = buildLaunchCommand(vnc6, {}, false, fakeFinder);
            QCOMPARE(vncCmd.args.value(0), QStringLiteral("[2001:db8::1]:5901"));
        }

        // extractProxyJumpFromExtraArgs skips flag values and reads bundled -vJ / -o ProxyJump.
        QCOMPARE(extractProxyJumpFromExtraArgs(QStringLiteral("-i -Jfoo")), QString());
        QCOMPARE(extractProxyJumpFromExtraArgs(QStringLiteral("-vJ bastion")), QStringLiteral("bastion"));
        QCOMPARE(extractProxyJumpFromExtraArgs(QStringLiteral("-o ProxyJump=jump.example")), QStringLiteral("jump.example"));

        // mergeImportedWorkspace preserves imported group default when destination conflicts.
        {
            WorkspaceData dst;
            dst.meta.id = QStringLiteral("ws-dst");
            Credential dstCred;
            dstCred.id = QStringLiteral("c-dst");
            dstCred.name = QStringLiteral("Dst");
            dst.credentials.append(dstCred);
            dst.groups.append(GroupConfig{QStringLiteral("Lab"), dstCred.id, {}});

            WorkspaceData imp;
            imp.meta.id = QStringLiteral("ws-imp");
            Credential impCred;
            impCred.id = QStringLiteral("c-imp");
            impCred.name = QStringLiteral("Imp");
            imp.credentials.append(impCred);
            imp.groups.append(GroupConfig{QStringLiteral("Lab"), impCred.id, {}});
            Connection ih;
            ih.id = QStringLiteral("h-imp");
            ih.name = QStringLiteral("node");
            ih.protocol = QStringLiteral("ssh");
            ih.host = QStringLiteral("10.0.0.9");
            ih.group = QStringLiteral("Lab");
            ih.credentialMode = QStringLiteral("inherit");
            imp.hosts.append(ih);

            mergeImportedWorkspace(dst, imp);
            QCOMPARE(dst.hosts.first().credentialMode, QStringLiteral("linked"));
            QCOMPARE(dst.hosts.first().credentialId, QStringLiteral("c-imp"));
        }

        // exportSshConfigFile strips CR/LF to prevent directive injection.
        QTemporaryDir dir;
        WorkspaceData ws;
        ws.meta.name = QStringLiteral("Team\nProxyCommand id");
        Connection h;
        h.id = QStringLiteral("h1");
        h.name = QStringLiteral("box");
        h.protocol = QStringLiteral("ssh");
        h.host = QStringLiteral("10.0.0.1\nLocalCommand evil");
        h.credentialMode = QStringLiteral("custom");
        h.username = QStringLiteral("alice\nMatch all");
        ws.hosts.append(h);
        const QString outPath = dir.filePath(QStringLiteral("ssh_config"));
        QString err;
        QVERIFY2(exportSshConfigFile(outPath, ws, &err), qPrintable(err));
        QFile f(outPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString content = QString::fromUtf8(f.readAll());
        QVERIFY(!content.contains(QStringLiteral("\nProxyCommand")));
        QVERIFY(!content.contains(QStringLiteral("\nLocalCommand")));
        QVERIFY(!content.contains(QStringLiteral("\nMatch ")));

        // Deferred keyring removal on edit survives Undo, and Undo preserves personal favorite state.
        {
            FakeKeyring keyring;
            const QString wsPath = dir.filePath(QStringLiteral("undo-keyring.json"));
            Backend b(wsPath, nullptr, &keyring);
            const QString hId = b.addConnection({
                {QStringLiteral("name"), QStringLiteral("win")},
                {QStringLiteral("protocol"), QStringLiteral("rdp")},
                {QStringLiteral("host"), QStringLiteral("10.0.0.2")},
                {QStringLiteral("credentialMode"), QStringLiteral("custom")},
                {QStringLiteral("username"), QStringLiteral("admin")},
            }, QStringLiteral("secret1"));
            QVERIFY(keyring.secrets.contains(hId));
            QVERIFY(b.updateConnection(hId, {{QStringLiteral("name"), QStringLiteral("win-2")}}, {}, true));
            QVERIFY(keyring.secrets.contains(hId));
            b.undo();
            QCOMPARE(b.selectedConnection().value(QStringLiteral("hasKeyringPassword")).toBool(), true);
            QVERIFY(keyring.secrets.contains(hId));

            // In single-file mode, favorite toggles are undoable; verify deferred keyring undo works too.
            QVERIFY(b.updateConnection(hId, {{QStringLiteral("notes"), QStringLiteral("edited")}}, {}, false));
            b.toggleFavorite(hId);
            QVERIFY(b.selectedConnection().value(QStringLiteral("favorite")).toBool());
            b.undo();
            QVERIFY(!b.selectedConnection().value(QStringLiteral("favorite")).toBool());
        }

        // Empty --credential value fails instead of silently inheriting.
        {
            const QString cliPath = dir.filePath(QStringLiteral("cli-cred.json"));
            QCOMPARE(runCli({QStringLiteral("uplink"), QStringLiteral("add"),
                             QStringLiteral("--config"), cliPath,
                             QStringLiteral("--protocol"), QStringLiteral("ssh"),
                             QStringLiteral("--host"), QStringLiteral("10.0.0.3"),
                             QStringLiteral("--credential"), QString()}), 1);
        }
    }

};

QTEST_MAIN(WorkspaceCliTests)
#include "workspace_cli_tests.moc"
