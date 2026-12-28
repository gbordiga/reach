#include <QDir>
#include <QFile>
#include <QHash>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPainter>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSaveFile>
#include <QCryptographicHash>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QKeyEvent>
#include <QtTest>

#include "backend.h"
#include "connection.h"
#include "workspace_storage.h"
#include "tcp_probe.h"
#include <utility>
#include "filepicker.h"
#include "keyring.h"
#include "rdpviewer.h"
#include "theme.h"
#include "translator.h"
#include "vncviewer.h"

#include <freerdp/freerdp.h>
#include <freerdp/crypto/certificate.h>
#include <freerdp/crypto/privatekey.h>
#include <freerdp/input.h>
#include <freerdp/listener.h>
#include <freerdp/peer.h>
#include <freerdp/scancode.h>
#include <freerdp/settings.h>
#include <freerdp/update.h>
#include <winpr/ntlm.h>
#include <winpr/ssl.h>
#include <winpr/synch.h>

#ifdef Q_OS_UNIX
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>
#endif

#include <atomic>
#include <cstring>
#include <thread>
#include <rfb/rfb.h>

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

void verifyViewerToolbar(QQuickWindow *window, const QString &protocol, QObject *viewerOptions) {
    auto *options = item(window->contentItem(), protocol + "OptionsButton");
    auto *fullscreen = item(window->contentItem(), protocol + "FullscreenButton");
    auto *close = item(window->contentItem(), protocol + "DisconnectButton");
    auto *title = item(window->contentItem(), protocol + "ViewerTitle");
    auto *menu = window->findChild<QObject *>(protocol + "OptionsMenu");
    QVERIFY(options && fullscreen && close && title && menu);

    const QSize originalSize = window->size();
    const auto originalDirection = QGuiApplication::layoutDirection();
    const auto restore = qScopeGuard([&] {
        QGuiApplication::setLayoutDirection(originalDirection);
        window->resize(originalSize);
    });
    const auto fits = [window](QQuickItem *control) {
        const QRectF bounds = control->mapRectToScene(control->boundingRect());
        return control->isVisible() && bounds.left() >= 0 && bounds.right() <= window->width();
    };
    const auto click = [window](QQuickItem *control) {
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          control->mapToScene(control->boundingRect().center()).toPoint());
    };

    window->resize(window->minimumWidth(), originalSize.height());
    for (auto direction : {Qt::RightToLeft, Qt::LeftToRight}) {
        QGuiApplication::setLayoutDirection(direction);
        QTRY_VERIFY(fits(options) && fits(fullscreen) && fits(close));
        QTRY_COMPARE(close->mapToScene(QPointF()).x(),
                     direction == Qt::RightToLeft ? 10.0 : window->width() - close->width() - 10.0);
        QTRY_VERIFY(title->property("truncated").toBool());
    }

    click(options);
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *fit = menu->findChild<QQuickItem *>(protocol + "FitMenuItem");
    auto *viewOnly = menu->findChild<QQuickItem *>(protocol + "ViewOnlyMenuItem");
    auto *clipboard = menu->findChild<QQuickItem *>(protocol + "ClipboardMenuItem");
    QVERIFY(fit && viewOnly && clipboard);
    QVERIFY(fits(close));

    if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
        QDir().mkpath(auditDir);
        window->grabWindow().save(auditDir + "/" + protocol + "-viewer-narrow-menu.png");
    }

    const bool originalFit = viewerOptions->property("fitToWindow").toBool();
    click(fit);
    QTRY_COMPARE(viewerOptions->property("fitToWindow").toBool(), !originalFit);
    QTRY_VERIFY(!menu->property("visible").toBool());
    click(options);
    QTRY_VERIFY(menu->property("opened").toBool());
    QCOMPARE(fit->property("checked").toBool(), !originalFit);
    click(fit);
    QTRY_COMPARE(viewerOptions->property("fitToWindow").toBool(), originalFit);
    QTRY_VERIFY(!menu->property("visible").toBool());

    click(options);
    QTRY_VERIFY(menu->property("opened").toBool());
    QVERIFY(clipboard->isEnabled());
    click(viewOnly);
    QTRY_VERIFY(viewerOptions->property("viewOnly").toBool());
    QTRY_VERIFY(!menu->property("visible").toBool());
    click(options);
    QTRY_VERIFY(menu->property("opened").toBool());
    QVERIFY(!clipboard->isEnabled());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("visible").toBool());
    QVERIFY(viewerOptions->setProperty("viewOnly", false));

    click(fullscreen);
    QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
    QTRY_VERIFY(!options->isVisible() && !close->isVisible());
    QTest::keyClick(window, Qt::Key_F11);
    QTRY_COMPARE(window->visibility(), QWindow::Windowed);
    QTRY_VERIFY(fits(options) && fits(close));
}

void closeViewerFromToolbar(QWindow *window, const QString &protocol) {
    auto *quickWindow = qobject_cast<QQuickWindow *>(window);
    QVERIFY(quickWindow);
    window->resize(window->minimumWidth(), window->height());
    auto *options = item(quickWindow->contentItem(), protocol + "OptionsButton");
    auto *close = item(quickWindow->contentItem(), protocol + "DisconnectButton");
    auto *menu = window->findChild<QObject *>(protocol + "OptionsMenu");
    QVERIFY(options && close && menu);
    QTRY_VERIFY(close->mapRectToScene(close->boundingRect()).right() <= window->width());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      options->mapToScene(options->boundingRect().center()).toPoint());
    QTRY_VERIFY(menu->property("opened").toBool());

    const QPointer<QWindow> closing(window);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      close->mapToScene(close->boundingRect().center()).toPoint());
    QTRY_VERIFY(!closing || !closing->isVisible());
}

QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

class FakeKeyring : public Keyring {
    Q_OBJECT
public:
    using Keyring::Keyring;
    QHash<QString, QString> secrets;

    void store(const QString &connectionId, const QString &,
               const QString &secret, ResultCallback callback) override {
        secrets.insert(connectionId, secret);
        if (callback)
            callback(true, {});
    }

    void lookup(const QString &connectionId, LookupCallback callback) override {
        if (!callback)
            return;
        if (secrets.contains(connectionId))
            callback(true, secrets.value(connectionId), {});
        else
            callback(false, {}, QStringLiteral("Missing"));
    }

    void remove(const QString &connectionId, ResultCallback callback) override {
        secrets.remove(connectionId);
        if (callback)
            callback(true, {});
    }
};

ToolFinder fakeTools(const QStringList &present) {
    return [present](const QString &name) -> QString {
        return present.contains(name) ? QStringLiteral("/usr/bin/%1").arg(name) : QString();
    };
}

struct IsolatedConfig {
    QTemporaryDir directory;
    const QByteArray previous = qgetenv("XDG_CONFIG_HOME");

    IsolatedConfig() { qputenv("XDG_CONFIG_HOME", directory.path().toUtf8()); }
    ~IsolatedConfig() {
        if (previous.isNull())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", previous);
    }
};

struct CliResult {
    int code;
    QByteArray output;
    QByteArray error;
};

CliResult runUplink(const QStringList &arguments) {
    QProcess process;
    process.start(QCoreApplication::applicationDirPath() + "/uplink", arguments);
    if (!process.waitForFinished(5000) || process.exitStatus() != QProcess::NormalExit)
        return {-1, process.readAllStandardOutput(), process.readAllStandardError()};
    return {process.exitCode(), process.readAllStandardOutput(), process.readAllStandardError()};
}

WorkspaceData workspaceWithHost(const QString &workspaceId, const QString &hostId) {
    WorkspaceData workspace;
    workspace.meta.id = workspaceId;
    workspace.meta.name = workspaceId;
    Connection host;
    host.id = hostId;
    host.name = hostId;
    host.protocol = QStringLiteral("ssh");
    host.host = QStringLiteral("127.0.0.1");
    workspace.hosts.append(host);
    return workspace;
}

class DeferredFilePicker : public FilePicker {
public:
    QString format;
    void openImport(const QString &) override {}
    void saveExport(const QUrl &, const QString &requestedFormat) override { format = requestedFormat; }
    void choose(const QString &path) { emit exportSelected(QUrl::fromLocalFile(path), format); }
};

} // namespace

class UplinkTests : public QObject {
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
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray raw = file.readAll();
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
        QCOMPARE(buildLaunchCommand(web, {}, false, fakeTools({"omarchy-launch-webapp"})).args,
                 QStringList{"https://10.0.0.201/ui/"});

        web.ignoreCert = true;
        const LaunchCommand insecureWeb = buildLaunchCommand(web, {}, false, fakeTools({"omarchy-launch-webapp"}));
        QVERIFY(insecureWeb.args.contains("--ignore-certificate-errors"));
        QVERIFY(insecureWeb.args.contains("--test-type"));
        QVERIFY(std::any_of(insecureWeb.args.cbegin(), insecureWeb.args.cend(),
                            [](const QString &a) { return a.startsWith("--user-data-dir="); }));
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
        const QString bin = QCoreApplication::applicationDirPath() + "/uplink";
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

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
        QCOMPARE(theme.textDim(), theme.foreground().darker(150));
        QCOMPARE(theme.textFaint(), theme.foreground().darker(200));
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QVERIFY(theme.light());
        QCOMPARE(theme.textSize(), 12);
        QVERIFY(!theme.monoFont().isEmpty());
        // spec/tokens.md light fallback: textDim mixes 1/3 toward background, textFaint 1/2.
        QCOMPARE(theme.textDim(), QColor(105, 105, 105));
        QCOMPARE(theme.textFaint(), QColor(141, 141, 141));
        // Minimal palettes derive distinct tonal surfaces for sidebar/panel separation.
        QVERIFY(theme.colors().value("lighter_background").value<QColor>().isValid());
        QVERIFY(theme.colors().value("dark_background").value<QColor>().isValid());
        QVERIFY(theme.colors().value("lighter_background").value<QColor>() != theme.background());
        QVERIFY(theme.colors().value("dark_background").value<QColor>() != theme.background());
    }

    void themeReadsShellMetricsAndReloadsLive() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/shell.toml", "[font]\nbase-size = 13\n[spacing]\nscale = 1.0\n"));
        QVERIFY(write(dir.path() + "/shell.toml", "[font]\nbase-size = 15 # user override\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.textSize(), 15);
        QCOMPARE(theme.fontPx(12), 15);
        QCOMPARE(theme.spacePx(20), 25);

        QVERIFY(write(dir.path() + "/shell.toml", "[font]\nbase-size = 18\n[spacing]\nscale-with-font = false\n"));
        QTRY_COMPARE(theme.textSize(), 18);
        QCOMPARE(theme.fontPx(12), 18);
        QCOMPARE(theme.spacePx(20), 20);
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(250);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("configreloaded>>\n");
        hyprland->flush();
        QTRY_COMPARE(theme.radius(), 10);
    }

    void translatorFallsBackAndPicksPlurals() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
    }

    void recentSectionsAreUniqueAndSelectionFollowsVisibleRows() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("hosts.json");
        WorkspaceData workspace = workspaceWithHost("test", "first");
        auto &first = workspace.hosts[0];
        first.group = "Alpha";
        first.lastConnected = "2026-03-03T00:00:00Z";
        first.deviceType = "server";
        Connection second = first;
        second.id = "second";
        second.name = second.id;
        second.group = "Beta";
        second.protocol = "rdp";
        second.lastConnected = "2026-03-02T00:00:00Z";
        second.deviceType = "pc";
        Connection third = first;
        third.id = "third";
        third.name = third.id;
        third.lastConnected = "2026-03-01T00:00:00Z";
        workspace.hosts.append({second, third});
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));

        Backend backend(path);
        backend.setGroupFilter("__recent__");
        for (const QString &mode : {QString("protocol"), QString("group")}) {
            backend.setSortMode(mode);
            const QVariantList rows = backend.hostRows();
            QCOMPARE(rows.size(), 5);
            QCOMPARE(rows[0].toMap().value("count").toInt(), 2);
            QCOMPARE(rows[1].toMap().value("id").toString(), QString("first"));
            QCOMPARE(rows[2].toMap().value("id").toString(), QString("third"));
            QCOMPARE(rows[3].toMap().value("count").toInt(), 1);
            QCOMPARE(rows[4].toMap().value("id").toString(), QString("second"));

            backend.setSelectedId("first");
            backend.selectRelative(1);
            QCOMPARE(backend.selectedId(), QString("third"));
            const QString firstSection = rows[0].toMap().value("sectionKey").toString();
            const QString secondSection = rows[3].toMap().value("sectionKey").toString();
            backend.toggleSectionExpanded(firstSection);
            QCOMPARE(backend.selectedId(), QString("second"));
            backend.toggleSectionExpanded(secondSection);
            QVERIFY(backend.selectedId().isEmpty());
            QVERIFY(backend.selectedConnection().isEmpty());
            backend.toggleSectionExpanded(firstSection);
            backend.toggleSectionExpanded(secondSection);
        }
        backend.setDeviceTypeFilter("server");
        backend.jumpToHost("second");
        QCOMPARE(backend.deviceTypeFilter(), QString("all"));
        QCOMPARE(backend.selectedId(), QString("second"));
        const QVariantList visible = backend.hostRows();
        QVERIFY(std::any_of(visible.cbegin(), visible.cend(), [](const QVariant &row) {
            return row.toMap().value("id").toString() == QStringLiteral("second");
        }));
    }

    void groupTreeCountsDescendantsAndKeepsSectionKeysDistinct() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("hosts.json");
        WorkspaceData workspace = workspaceWithHost("test", "a");
        workspace.hosts[0].group = "Lab / Linux";
        for (const auto &entry : QList<QPair<QString, QString>>{
                 {"b", "Lab / Linux / DB"}, {"c", "lab"}, {"d", "__ungrouped__"}, {"e", ""}}) {
            Connection host = workspace.hosts[0];
            host.id = entry.first;
            host.group = entry.second;
            workspace.hosts.append(host);
        }
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));
        Backend backend(path);
        QHash<QString, QVariantMap> groups;
        for (const QVariant &value : backend.groupTree()) {
            const QVariantMap row = value.toMap();
            groups.insert(row.value("path").toString(), row);
        }
        QCOMPARE(groups.value("Lab").value("count").toInt(), 2);
        QCOMPARE(groups.value("Lab / Linux").value("count").toInt(), 2);
        QCOMPARE(groups.value("Lab / Linux / DB").value("count").toInt(), 1);
        QCOMPARE(groups.value("lab").value("count").toInt(), 1);
        backend.toggleGroupExpanded("Lab");
        QCOMPARE(backend.groupTree().size(), groups.size() - 2);

        backend.setSortMode("group");
        QString namedSection;
        QString emptySection;
        const QVariantList rows = backend.hostRows();
        for (const QVariant &value : rows) {
            const QVariantMap row = value.toMap();
            if (row.value("rowType").toString() != "section")
                continue;
            const QString group = row.value("groupPath").toString();
            if (group.isEmpty())
                emptySection = row.value("sectionKey").toString();
            if (group == "__ungrouped__")
                namedSection = row.value("sectionKey").toString();
        }
        QVERIFY(!namedSection.isEmpty());
        QVERIFY(!emptySection.isEmpty());
        QVERIFY(namedSection != emptySection);
        backend.toggleSectionExpanded(namedSection);
        backend.jumpToHost("d");
        QCOMPARE(backend.selectedId(), QString("d"));
        QCOMPARE(backend.hostRows().size(), rows.size());
    }

    void workspacePickerAndHostPaneWorkAcrossWorkspaceSwitch() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        WorkspaceData first = workspaceWithHost("alpha", "host-a");
        WorkspaceData second = workspaceWithHost("beta", "host-b");
        second.hosts[0].group = "Servers";
        QVERIFY(saveWorkspaceFile(workspaceSlugPath(defaultWorkspacesDir(), "alpha"), first, nullptr));
        QVERIFY(saveWorkspaceFile(workspaceSlugPath(defaultWorkspacesDir(), "beta"), second, nullptr));
        Backend backend({}, nullptr);
        Theme theme;
        Translator translator;
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings.append(error.toString());
        });
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *switcher = item(window->contentItem(), "workspaceSwitcher");
        auto *picker = window->findChild<QObject *>("workspacePopup");
        QVERIFY(switcher && picker);
        const auto click = [&](QQuickItem *target) {
            const auto center = QPointF(target->width() / 2, target->height() / 2);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, target->mapToScene(center).toPoint());
        };
        click(switcher);
        QTRY_VERIFY(picker->property("opened").toBool());
        auto *content = qvariant_cast<QQuickItem *>(picker->property("contentItem"));
        QVERIFY(content);
        QQuickItem *row = nullptr;
        QTRY_VERIFY((row = item(content, "workspaceRow_beta")) != nullptr);
        click(row);
        QTRY_COMPARE(backend.activeWorkspaceId(), QString("beta"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(backend.selectedId(), QString("host-b"));

        backend.setSortMode("group");
        QQuickItem *section = nullptr;
        QTRY_VERIFY((section = item(window->contentItem(), "sectionHeader_group:Servers")) != nullptr);
        click(section);
        QTRY_VERIFY(backend.selectedId().isEmpty());
        auto *inspector = item(window->contentItem(), "inspectorPane");
        QVERIFY(inspector && inspector->isVisible());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void accordionGroupingByGroupAndProtocol() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        Backend backend(dir.path() + "/ws.json", nullptr, nullptr, &translator);
        backend.loadDemoData();

        // Name mode renders flat host rows without section headers.
        backend.setSortMode("name");
        const QVariantList flatRows = backend.hostRows();
        QCOMPARE(flatRows.size(), backend.filteredCount());
        for (const QVariant &v : flatRows)
            QCOMPARE(v.toMap().value("rowType").toString(), QString("host"));

        // Add an ungrouped host so we also verify the localized "Ungrouped" section sits last.
        const QString extraId = backend.addConnection({
            {"name", "edge-temp"},
            {"protocol", "ssh"},
            {"host", "10.9.9.9"}
        });
        QVERIFY(!extraId.isEmpty());

        // Group mode generates collapsible folder accordion sections.
        backend.setSortMode("group");
        const QVariantList groupRows = backend.hostRows();
        QVERIFY(groupRows.size() > backend.filteredCount());
        QVariantMap firstSection;
        QString collapsedHostId;
        int sectionCount = 0;
        QString lastSectionKey;
        for (int i = 0; i < groupRows.size(); ++i) {
            const QVariantMap row = groupRows[i].toMap();
            if (row.value("rowType").toString() == "section") {
                ++sectionCount;
                QCOMPARE(row.value("sectionKind").toString(), QString("group"));
                QCOMPARE(row.value("expanded").toBool(), true);
                lastSectionKey = row.value("sectionKey").toString();
                if (firstSection.isEmpty() && i + 1 < groupRows.size()) {
                    firstSection = row;
                    collapsedHostId = groupRows[i + 1].toMap().value("id").toString();
                }
            }
        }
        QVERIFY(sectionCount >= 3);
        QCOMPARE(lastSectionKey, QString("group:__ungrouped__"));
        QVERIFY(!collapsedHostId.isEmpty());

        const int countBefore = backend.hostRows().size();
        const int hiddenInFirst = firstSection.value("count").toInt();
        const QString firstKey = firstSection.value("sectionKey").toString();
        backend.toggleSectionExpanded(firstKey);
        QCOMPARE(backend.hostRows().size(), countBefore - hiddenInFirst);
        for (const QVariant &v : backend.hostRows()) {
            const QVariantMap row = v.toMap();
            if (row.value("rowType").toString() == "host")
                QVERIFY(row.value("id").toString() != collapsedHostId);
        }

        // selectRelative skips collapsed sections, and jumpToHost auto-expands target section.
        backend.selectRelative(1);
        QVERIFY(backend.selectedId() != collapsedHostId);
        backend.jumpToHost(collapsedHostId);
        QCOMPARE(backend.selectedId(), collapsedHostId);
        QCOMPARE(backend.hostRows().size(), countBefore);

        // Protocol mode generates protocol accordion sections in canonical order.
        backend.setSortMode("protocol");
        const QVariantList protoRows = backend.hostRows();
        QStringList protoOrder;
        for (const QVariant &v : protoRows) {
            const QVariantMap row = v.toMap();
            if (row.value("rowType").toString() == "section") {
                QCOMPARE(row.value("sectionKind").toString(), QString("protocol"));
                protoOrder << row.value("protocol").toString();
            }
        }
        QCOMPARE(protoOrder, (QStringList{"ssh", "rdp", "vnc", "web"}));

        // Side column widths persist independently per workspace across switches and reloads.
        QTemporaryDir persistDir;
        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", persistDir.path().toUtf8());
        {
            Backend persistent(QString(), nullptr, nullptr, &translator);
            const QString ws1 = persistent.activeWorkspaceId();
            persistent.setColumnWidths(310, 415);
            QCOMPARE(persistent.sidebarWidth(), 310);
            QCOMPARE(persistent.inspectorWidth(), 415);
            const QString ws2 = persistent.createWorkspace("Remote Ops", "green");
            QVERIFY(!ws2.isEmpty());
            QCOMPARE(persistent.sidebarWidth(), 0);
            QCOMPARE(persistent.inspectorWidth(), 0);
            persistent.setColumnWidths(200, 260);
            persistent.switchWorkspace(ws1);
            QCOMPARE(persistent.sidebarWidth(), 310);
            QCOMPARE(persistent.inspectorWidth(), 415);
            persistent.switchWorkspace(ws2);
            QCOMPARE(persistent.sidebarWidth(), 200);
            QCOMPARE(persistent.inspectorWidth(), 260);

            Backend reloaded(QString(), nullptr, nullptr, &translator);
            QCOMPARE(reloaded.activeWorkspaceId(), ws2);
            QCOMPARE(reloaded.sidebarWidth(), 200);
            QCOMPARE(reloaded.inspectorWidth(), 260);
            reloaded.switchWorkspace(ws1);
            QCOMPARE(reloaded.sidebarWidth(), 310);
            QCOMPARE(reloaded.inspectorWidth(), 415);
        }
        if (oldXdg.isEmpty())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", oldXdg);
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        qmlRegisterType<VncCanvasItem>("Uplink", 1, 0, "VncCanvasItem");
        qmlRegisterUncreatableType<VncSession>("Uplink", 1, 0, "VncSession", QStringLiteral("Test"));
        qmlRegisterType<RdpCanvasItem>("Uplink", 1, 0, "RdpCanvasItem");
        qmlRegisterUncreatableType<RdpSession>("Uplink", 1, 0, "RdpSession", QStringLiteral("Test"));
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.path() + "/ws.json", nullptr, nullptr, &translator);
        backend.loadDemoData();

        int launched = 0;
        backend.setToolFinder(fakeTools({"ssh", "omarchy-launch-tui", "sdl-freerdp3", "omarchy-launch-webapp"}));
        backend.setLaunchRunner([&](const LaunchCommand &, const QByteArray &, QString *) {
            ++launched;
            return true;
        });

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Space launches selected host.
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(launched, 1);

        // V switches between Hosts and Credentials views.
        QTest::keyClick(window, 'v');
        QCOMPARE(backend.viewMode(), QString("credentials"));
        QTest::keyClick(window, 'n');
        auto *credDlg = window->findChild<QObject *>("credentialDialog");
        QTRY_VERIFY(credDlg->property("opened").toBool());
        // Ctrl+N and Ctrl+Z must not stack a dialog or undo backend while a modal is open.
        QTest::keyClick(window, 'i', Qt::ControlModifier);
        auto *impGuard = window->findChild<QObject *>("importExportPopup");
        QVERIFY(!impGuard->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!credDlg->property("visible").toBool());

        // Delete credential dialog opens and cancels cleanly.
        auto *delDlg = window->findChild<QObject *>("deleteDialog");
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(delDlg->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!delDlg->property("visible").toBool());

        QTest::keyClick(window, 'v');
        QCOMPARE(backend.viewMode(), QString("hosts"));

        // Down/Up navigation keeps selection moving smoothly.
        const QString firstId = backend.selectedId();
        QTest::keyClick(window, Qt::Key_Down);
        QVERIFY(backend.selectedId() != firstId);
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(backend.selectedId(), firstId);

        // Search clears cleanly via backend.clearFilters() and stays synced.
        backend.setSearchQuery("prod-db");
        QCOMPARE(backend.filteredCount(), 1);
        auto *sf = item(window->contentItem(), "searchField");
        QVERIFY(sf);
        QCOMPARE(sf->property("text").toString(), QString("prod-db"));
        backend.clearFilters();
        QCOMPARE(sf->property("text").toString(), QString(""));
        QCOMPARE(backend.filteredCount(), 9);

        // Import format chooser opens with I and closes with Escape.
        auto *imp = window->findChild<QObject *>("importExportPopup");
        QTest::keyClick(window, 'i');
        QTRY_VERIFY(imp->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!imp->property("visible").toBool());

        // Protocol filter & favorite undo.
        QTest::keyClick(window, '2');
        QCOMPARE(backend.protocolFilter(), QString("ssh"));
        QCOMPARE(backend.filteredCount(), 2);
        QTest::keyClick(window, '1');
        QCOMPARE(backend.protocolFilter(), QString("all"));

        const bool wasFav = backend.selectedConnection().value("favorite").toBool();
        QTest::keyClick(window, 'f');
        QCOMPARE(backend.selectedConnection().value("favorite").toBool(), !wasFav);
        QTest::keyClick(window, 'z', Qt::ControlModifier);
        QCOMPARE(backend.selectedConnection().value("favorite").toBool(), wasFav);

        // The sidebar header shows the app version.
        auto *sidebar = item(window->contentItem(), "sidebarPane");
        QVERIFY(sidebar);
        auto *verLbl = item(sidebar, "versionLabel");
        QVERIFY(verLbl);
        QCOMPARE(verLbl->property("text").toString(), QStringLiteral("v") + QStringLiteral(UPLINK_VERSION));

        // Help overlay opens with ? and closes with Escape.
        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        const QString shotDir = qEnvironmentVariable("UPLINK_TEST_SHOTS");
        auto maybeSave = [&](const QString &name) {
            if (!shotDir.isEmpty()) {
                QDir().mkpath(shotDir);
                QTest::qWait(220);
                window->grabWindow().save(shotDir + "/" + name + ".png");
            }
        };
        maybeSave("help");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        // Clicking the inspector overflow button opens a visible, right-aligned menu.
        auto *moreBtn = item(window->contentItem(), "moreButton");
        QVERIFY(moreBtn);
        const QPoint moreCenter = moreBtn->mapToScene(QPointF(moreBtn->width() / 2.0, moreBtn->height() / 2.0)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, moreCenter);
        auto *hostMoreMenu = window->findChild<QObject *>("hostMoreMenu");
        QVERIFY(hostMoreMenu);
        QTRY_VERIFY(hostMoreMenu->property("opened").toBool());
        QVERIFY(hostMoreMenu->property("width").toReal() >= 150.0);
        QVERIFY(hostMoreMenu->property("height").toReal() >= 60.0);
        const qreal menuRightInScene = moreBtn->mapToScene(QPointF(hostMoreMenu->property("x").toReal() + hostMoreMenu->property("width").toReal(), 0)).x();
        QVERIFY2(menuRightInScene <= window->width(), qPrintable(QString("menu clipped right: %1 > %2").arg(menuRightInScene).arg(window->width())));
        maybeSave("more-menu");
        // Modal guard prevents single-key shortcuts while menu is open; Escape closes it.
        QTest::keyClick(window, 'v');
        QCOMPARE(backend.viewMode(), QString("hosts"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!hostMoreMenu->property("visible").toBool());

        // Hovering and clicking the tree folder `...` button opens the folder context menu.
        auto *grpMore = item(window->contentItem(), "groupMoreButton_0");
        QVERIFY(grpMore);
        QVERIFY(grpMore->width() >= 18.0);
        const QPoint morePt = grpMore->mapToScene(QPointF(grpMore->width() / 2.0, grpMore->height() / 2.0)).toPoint();
        QTest::mouseMove(window, morePt);
        QTest::qWait(50);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, morePt);
        auto *grpMenu = window->findChild<QObject *>("groupContextMenu");
        QVERIFY(grpMenu);
        QTRY_VERIFY(grpMenu->property("opened").toBool());
        QVERIFY(grpMenu->property("width").toReal() >= 180.0);
        maybeSave("group-context-menu");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!grpMenu->property("visible").toBool());

        // Workspace switcher popup opens cleanly.
        auto *wsBtn = item(window->contentItem(), "workspaceSwitcher");
        QVERIFY(wsBtn);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          wsBtn->mapToScene(QPointF(wsBtn->width() / 2.0, wsBtn->height() / 2.0)).toPoint());
        auto *wsPopup = window->findChild<QObject *>("workspacePopup");
        QVERIFY(wsPopup);
        QTRY_VERIFY(wsPopup->property("opened").toBool());
        maybeSave("workspace-popup");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!wsPopup->property("visible").toBool());

        // Modal dialog captures (host, credential, workspace, group default, delete, import).
        auto *connDlg = window->findChild<QObject *>("connectionDialog");
        QVERIFY(connDlg);
        QMetaObject::invokeMethod(connDlg, "openEdit", Q_ARG(QVariant, QVariant::fromValue(backend.selectedConnection())));
        QTRY_VERIFY(connDlg->property("opened").toBool());
        maybeSave("dialog-connection");
        if (const QVariantMap webHost = backend.connections().value(1).toMap(); webHost.value("protocol").toString() == "web") {
            QMetaObject::invokeMethod(connDlg, "openEdit", Q_ARG(QVariant, QVariant::fromValue(webHost)));
            auto *credBox = window->findChild<QObject *>("connectionCredBox");
            QVERIFY(credBox);
            QTRY_VERIFY(!credBox->property("visible").toBool());
        }
        // Simulate adding/selecting custom credential on an RDP host and ensure modal never overflows window.
        if (const QVariantMap rdpHost = backend.connections().value(2).toMap(); !rdpHost.isEmpty()) {
            QMetaObject::invokeMethod(connDlg, "openEdit", Q_ARG(QVariant, QVariant::fromValue(rdpHost)));
            connDlg->setProperty("selectedCredMode", QString("custom"));
            QTRY_VERIFY(connDlg->property("height").toReal() <= window->height() - 8.0);
            maybeSave("dialog-connection-custom");
            window->resize(1080, 620);
            QTRY_VERIFY(connDlg->property("height").toReal() <= window->height() - 8.0);
            maybeSave("dialog-connection-short");
            window->resize(860, 520);
            QTRY_VERIFY(connDlg->property("height").toReal() <= window->height() - 8.0);
            window->resize(1180, 730);
        }
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!connDlg->property("visible").toBool());

        // Settings modal configures standard connection defaults and applies them to New host.
        auto *settingsBtn = window->findChild<QObject *>("settingsButton");
        auto *settingsDlg = window->findChild<QObject *>("settingsDialog");
        QVERIFY(settingsBtn && settingsDlg);
        QMetaObject::invokeMethod(settingsDlg, "openSettings");
        QTRY_VERIFY(settingsDlg->property("opened").toBool());
        QVERIFY(settingsDlg->property("height").toReal() <= window->height() - 8.0);
        maybeSave("dialog-settings");
        auto *rdpFsTile = settingsDlg->findChild<QObject *>("settingsRdpFullscreenTile");
        auto *rdpPortField = settingsDlg->findChild<QObject *>("settingsRdpPortField");
        auto *settingsSaveBtn = settingsDlg->findChild<QObject *>("settingsSaveButton");
        QVERIFY(rdpFsTile && rdpPortField && settingsSaveBtn);
        rdpPortField->setProperty("text", QStringLiteral("3390"));
        QMetaObject::invokeMethod(rdpFsTile, "toggled");
        settingsDlg->setProperty("defaultProtocol", QStringLiteral("rdp"));
        QMetaObject::invokeMethod(settingsDlg, "submit");
        QTRY_VERIFY(!settingsDlg->property("visible").toBool());
        QCOMPARE(backend.connectionDefaults().value("defaultProtocol").toString(), QString("rdp"));
        QCOMPARE(backend.connectionDefaults().value("rdpPort").toInt(), 3390);
        QCOMPARE(backend.connectionDefaults().value("rdpFullscreen").toBool(), true);
        QMetaObject::invokeMethod(connDlg, "openNew", Q_ARG(QVariant, QString("")));
        QTRY_VERIFY(connDlg->property("opened").toBool());
        QCOMPARE(connDlg->property("currentProtocol").toString(), QString("rdp"));
        QCOMPARE(connDlg->findChild<QObject *>("dialogPortField")->property("text").toString(), QString("3390"));
        // Regression: activating a device type must not break binding when reopening a host without one.
        auto *typeBox = connDlg->findChild<QObject *>("dialogDeviceTypeBox");
        QVERIFY(typeBox);
        typeBox->setProperty("currentIndex", 5); // "router"
        QMetaObject::invokeMethod(typeBox, "activated", Q_ARG(int, 5));
        QCOMPARE(connDlg->property("selectedDeviceType").toString(), QString("router"));
        QCOMPARE(typeBox->property("selectedType").toString(), QString("router"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!connDlg->property("visible").toBool());
        QVariantMap noTypeHost{{QStringLiteral("id"), QStringLiteral("tmp-no-type")},
                               {QStringLiteral("name"), QStringLiteral("plain-host")},
                               {QStringLiteral("protocol"), QStringLiteral("ssh")},
                               {QStringLiteral("host"), QStringLiteral("10.0.0.5")}};
        QMetaObject::invokeMethod(connDlg, "openEdit", Q_ARG(QVariant, noTypeHost));
        QTRY_VERIFY(connDlg->property("opened").toBool());
        QCOMPARE(connDlg->property("selectedDeviceType").toString(), QString());
        QCOMPARE(typeBox->property("selectedType").toString(), QString());
        QCOMPARE(typeBox->property("currentIndex").toInt(), 0);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!connDlg->property("visible").toBool());
        backend.resetConnectionDefaults();
        QCOMPARE(backend.connectionDefaults().value("defaultProtocol").toString(), QString("ssh"));
        QCOMPARE(backend.connectionDefaults().value("rdpPort").toInt(), 3389);
        QCOMPARE(backend.connectionDefaults().value("rdpFullscreen").toBool(), false);

        auto *wsDlg = window->findChild<QObject *>("workspaceDialog");
        QVERIFY(wsDlg);
        QMetaObject::invokeMethod(wsDlg, "openEdit", Q_ARG(QVariant, QVariant::fromValue(backend.activeWorkspace())));
        QTRY_VERIFY(wsDlg->property("opened").toBool());
        QVERIFY2(wsDlg->property("width").toReal() >= 400.0,
                 qPrintable(QString("workspaceDialog too narrow: %1").arg(wsDlg->property("width").toReal())));
        maybeSave("dialog-workspace");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!wsDlg->property("visible").toBool());

        auto *grpDlg = window->findChild<QObject *>("groupCredDialog");
        QVERIFY(grpDlg);
        QMetaObject::invokeMethod(grpDlg, "openFor", Q_ARG(QVariant, QString("Cloud / Production")), Q_ARG(QVariant, QString()));
        QTRY_VERIFY(grpDlg->property("opened").toBool());
        maybeSave("dialog-group-cred");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!grpDlg->property("visible").toBool());

        // Exercise and capture visual Folder creation & Folder picker dialogs.
        auto *folderDlg = window->findChild<QObject *>("groupDialog");
        QVERIFY(folderDlg);
        QMetaObject::invokeMethod(folderDlg, "openCreate", Q_ARG(QVariant, QString("Cloud")), Q_ARG(QVariant, true));
        QTRY_VERIFY(folderDlg->property("opened").toBool());
        maybeSave("dialog-group-create");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!folderDlg->property("visible").toBool());

        auto *pickerDlg = window->findChild<QObject *>("folderPickerDialog");
        QVERIFY(pickerDlg);
        QMetaObject::invokeMethod(pickerDlg, "openForHost",
                                  Q_ARG(QVariant, QString("h1")),
                                  Q_ARG(QVariant, QString("prod-app-01")),
                                  Q_ARG(QVariant, QString("Cloud / Production")));
        QTRY_VERIFY(pickerDlg->property("opened").toBool());
        maybeSave("dialog-folder-picker");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!pickerDlg->property("visible").toBool());

        QMetaObject::invokeMethod(credDlg, "openEdit", Q_ARG(QVariant, QVariant::fromValue(backend.selectedCredential())));
        QTRY_VERIFY(credDlg->property("opened").toBool());
        maybeSave("dialog-credential");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!credDlg->property("visible").toBool());

        QMetaObject::invokeMethod(delDlg, "openForHost", Q_ARG(QVariant, QVariant::fromValue(backend.selectedConnection())));
        QTRY_VERIFY(delDlg->property("opened").toBool());
        maybeSave("dialog-delete");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!delDlg->property("visible").toBool());

        // Selecting Custom override for VNC in ConnectionDialog displays Password and hides Username.
        backend.setSelectedId("h8");
        QMetaObject::invokeMethod(connDlg, "openEdit", Q_ARG(QVariant, QVariant::fromValue(backend.selectedConnection())));
        QTRY_VERIFY(connDlg->property("opened").toBool());
        connDlg->setProperty("selectedCredMode", QString("custom"));
        auto *connUser = connDlg->findChild<QObject *>("connectionUserField");
        auto *connPass = connDlg->findChild<QObject *>("connectionPasswordField");
        QVERIFY(connUser && connPass);
        QTRY_VERIFY(!connUser->property("visible").toBool());
        QTRY_VERIFY(connPass->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!connDlg->property("visible").toBool());
        backend.setSelectedId("h1");

        // Exercise and capture the native RDP login and Host unreachable dialogs.
        auto *rdpDlg = window->findChild<QObject *>("rdpLoginDialog");
        QVERIFY(rdpDlg);
        QVariantMap sampleRdp{
            {"id", "h3"},
            {"name", "win-erp-01"},
            {"displayTarget", "CORP\\admin@erp.internal.example"},
            {"username", "admin"},
            {"domain", "CORP"},
            {"credentialId", "cred-corp"},
            {"credentialName", "CORP Admin"},
            {"canSaveKeyring", true},
            {"probeState", "online"},
            {"latencyMs", 6},
        };
        QMetaObject::invokeMethod(rdpDlg, "openFor", Q_ARG(QVariant, QVariant::fromValue(sampleRdp)));
        QTRY_VERIFY(rdpDlg->property("opened").toBool());
        maybeSave("dialog-rdp-login");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!rdpDlg->property("visible").toBool());

        auto *unreachDlg = window->findChild<QObject *>("unreachableDialog");
        QVERIFY(unreachDlg);
        QMetaObject::invokeMethod(unreachDlg, "openUnreachable",
                                  Q_ARG(QVariant, QString("h9")),
                                  Q_ARG(QVariant, QString("core-switch-01")),
                                  Q_ARG(QVariant, QString("web")),
                                  Q_ARG(QVariant, QString("http://10.0.0.254")),
                                  Q_ARG(QVariant, QString("Timed out reaching 10.0.0.254:80 — verify your network or VPN connection.")));
        QTRY_VERIFY(unreachDlg->property("opened").toBool());
        maybeSave("dialog-unreachable");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!unreachDlg->property("visible").toBool());

        // Built-in VNC & RDP are always available; missing external client alert applies to SSH/Web.
        backend.setToolFinder(fakeTools({}));
        QVERIFY(backend.availableTools().value("vnc").toBool());
        QVERIFY(backend.availableTools().value("rdp").toBool());
        QVERIFY(!backend.availableTools().value("ssh").toBool());

        // Missing SSH client alert displays the one-click Install openssh CTA button.
        QMetaObject::invokeMethod(unreachDlg, "openLaunchError",
                                  Q_ARG(QVariant, QString("h1")),
                                  Q_ARG(QVariant, QString("prod-web-01")),
                                  Q_ARG(QVariant, QString("ssh")),
                                  Q_ARG(QVariant, QString("SSH client not installed — run: omarchy pkg add openssh.")));
        QTRY_VERIFY(unreachDlg->property("opened").toBool());
        auto *installBtn = window->findChild<QObject *>("installClientButton");
        QVERIFY(installBtn);
        QTRY_VERIFY(installBtn->property("visible").toBool());
        maybeSave("dialog-missing-ssh");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!unreachDlg->property("visible").toBool());

        // Select SSH host without OpenSSH installed to verify inspector missing-client card.
        backend.setSelectedId("h1");
        auto *inspBanner = item(window->contentItem(), "inspectorMissingToolBanner");
        QVERIFY(inspBanner);
        QTRY_VERIFY(inspBanner->isVisible());
        maybeSave("inspector-missing-ssh");

        // Both RDP and VNC hosts never show missing-client banner because both viewers are built in.
        backend.setSelectedId("h3");
        QTRY_VERIFY(!inspBanner->isVisible());
        backend.setSelectedId("h8");
        QTRY_VERIFY(!inspBanner->isVisible());
        backend.setToolFinder(fakeTools({"ssh", "omarchy-launch-tui", "omarchy-launch-webapp"}));
        backend.setSelectedId("h1");

        // Accordion sorting modes (Group and Protocol) render section headers and toggle cleanly.
        backend.setSortMode("group");
        auto *connList = item(window->contentItem(), "connectionsList");
        QVERIFY(connList);
        QString firstGroupKey;
        for (const QVariant &v : backend.hostRows()) {
            const QVariantMap row = v.toMap();
            if (row.value("rowType").toString() == "section") {
                firstGroupKey = row.value("sectionKey").toString();
                break;
            }
        }
        QVERIFY(!firstGroupKey.isEmpty());
        auto *secHeader = item(window->contentItem(), "sectionHeader_" + firstGroupKey);
        QVERIFY(secHeader);
        maybeSave("accordion-group");
        const int rowsExpanded = backend.hostRows().size();
        const QPoint secPt = secHeader->mapToScene(QPointF(secHeader->width() / 2.0, secHeader->height() / 2.0)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, secPt);
        QTRY_VERIFY(backend.hostRows().size() < rowsExpanded);
        QTRY_VERIFY((secHeader = item(window->contentItem(), "sectionHeader_" + firstGroupKey)) != nullptr);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          secHeader->mapToScene(QPointF(secHeader->width() / 2.0, secHeader->height() / 2.0)).toPoint());
        QTRY_COMPARE(backend.hostRows().size(), rowsExpanded);

        backend.setSortMode("protocol");
        QTRY_VERIFY(item(window->contentItem(), "sectionHeader_proto:ssh") != nullptr);
        auto *offlinePill = item(window->contentItem(), "statusPill_h4");
        QVERIFY(offlinePill);
        QVERIFY(offlinePill->isVisible());
        QVERIFY(offlinePill->width() <= 30.0);
        maybeSave("accordion-protocol");

        // Dragging side column dividers resizes panes and double-click resets to auto.
        auto *sbPane = item(window->contentItem(), "sidebarPane");
        auto *sbDiv = item(window->contentItem(), "sidebarDivider");
        QVERIFY(sbPane && sbDiv);
        const qreal sbStartW = sbPane->width();
        const QPoint sbPt = sbDiv->mapToScene(QPointF(0.5, sbDiv->height() / 2.0)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, sbPt);
        QTest::mouseMove(window, sbPt + QPoint(44, 0));
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, sbPt + QPoint(44, 0));
        QTRY_VERIFY(backend.sidebarWidth() > static_cast<int>(sbStartW) + 20);
        QTRY_COMPARE(qRound(sbPane->width()), backend.sidebarWidth());

        auto *insPane = item(window->contentItem(), "inspectorPane");
        auto *insDiv = item(window->contentItem(), "inspectorDivider");
        QVERIFY(insPane && insDiv);
        const qreal insStartW = insPane->width();
        const QPoint insPt = insDiv->mapToScene(QPointF(0.5, insDiv->height() / 2.0)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, insPt);
        QTest::mouseMove(window, insPt - QPoint(50, 0));
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, insPt - QPoint(50, 0));
        QTRY_VERIFY(backend.inspectorWidth() > static_cast<int>(insStartW) + 20);
        QTRY_COMPARE(qRound(insPane->width()), backend.inspectorWidth());

        // Double-click resets custom widths back to responsive default (0).
        QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier,
                           sbDiv->mapToScene(QPointF(0.5, sbDiv->height() / 2.0)).toPoint());
        QTRY_COMPARE(backend.sidebarWidth(), 0);
        QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier,
                           insDiv->mapToScene(QPointF(0.5, insDiv->height() / 2.0)).toPoint());
        QTRY_COMPARE(backend.inspectorWidth(), 0);

        // Responsive narrow window shrinks smoothly down to 640x480 without clipping the center pane
        // or overlapping sidebar footer buttons.
        auto verifySidebarFooter = [&]() {
            auto *sb = item(window->contentItem(), "sidebarPane");
            auto *newButton = item(sb, "newButton");
            auto *transferButton = item(sb, "transferMenuButton");
            auto *settingsButton = item(sb, "settingsButton");
            auto *shortcutsButton = item(sb, "shortcutsButton");
            QVERIFY(sb && newButton && transferButton && settingsButton && shortcutsButton);
            const QRectF sbRect(sb->mapToScene(QPointF(0, 0)), QSizeF(sb->width(), sb->height()));
            const QRectF newRect(newButton->mapToScene(QPointF(0, 0)), QSizeF(newButton->width(), newButton->height()));
            const QRectF trRect(transferButton->mapToScene(QPointF(0, 0)), QSizeF(transferButton->width(), transferButton->height()));
            const QRectF setRect(settingsButton->mapToScene(QPointF(0, 0)), QSizeF(settingsButton->width(), settingsButton->height()));
            const QRectF scRect(shortcutsButton->mapToScene(QPointF(0, 0)), QSizeF(shortcutsButton->width(), shortcutsButton->height()));
            QVERIFY2(newRect.left() >= sbRect.left() && newRect.right() <= sbRect.right(), "newButton overflows sidebar");
            QVERIFY2(newRect.bottom() <= trRect.top() + 0.5, "newButton overlaps utility row");
            QVERIFY2(trRect.right() <= setRect.left() + 0.5, "transferMenuButton overlaps settingsButton");
            QVERIFY2(setRect.right() <= scRect.left() + 0.5, "settingsButton overlaps shortcutsButton");
            QVERIFY2(trRect.left() >= sbRect.left() && scRect.right() <= sbRect.right(), "utility buttons overflow sidebar");
            QVERIFY2(qAbs(trRect.center().y() - setRect.center().y()) < 1.0 && qAbs(setRect.center().y() - scRect.center().y()) < 1.0,
                     qPrintable(QString("utility buttons misaligned vertically: tr=%1 set=%2 sc=%3")
                                    .arg(trRect.center().y()).arg(setRect.center().y()).arg(scRect.center().y())));
        };

        // Transfer menu opens above the button and closes with Escape.
        auto *transferBtnItem = item(window->contentItem(), "transferMenuButton");
        auto *transferMenu = window->findChild<QObject *>("transferMenu");
        QVERIFY(transferBtnItem && transferMenu);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          transferBtnItem->mapToScene(QPointF(transferBtnItem->width() / 2.0, transferBtnItem->height() / 2.0)).toPoint());
        QTRY_VERIFY(transferMenu->property("opened").toBool());
        maybeSave("transfer-menu");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!transferMenu->property("visible").toBool());

        backend.setSortMode("group");
        window->resize(640, 480);
        QTRY_COMPARE(window->width(), 640);
        QTRY_VERIFY(connList->width() >= 200.0);
        verifySidebarFooter();
        maybeSave("narrow-640x480");

        window->resize(820, 520);
        QTRY_COMPARE(window->width(), 820);
        QTRY_VERIFY(connList->width() >= 260.0);
        verifySidebarFooter();
        maybeSave("narrow-820x520");

        window->resize(1180, 730);
        backend.setSortMode("name");

        // Live shell.toml text scaling applies cleanly with zero QML warnings.
        QVERIFY(write(dir.path() + "/shell.toml", "[font]\nbase-size = 14\n"));
        QTRY_COMPARE(theme.textSize(), 14);
        QTRY_VERIFY(connList->width() >= 400.0);
        verifySidebarFooter();

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void builtinVncSessionConnectsRendersAndHandlesAuth() {
        qmlRegisterType<VncCanvasItem>("Uplink", 1, 0, "VncCanvasItem");
        qmlRegisterUncreatableType<VncSession>("Uplink", 1, 0, "VncSession", QStringLiteral("Test"));

        QTcpServer probePort;
        QVERIFY(probePort.listen(QHostAddress::LocalHost, 0));
        const int port = probePort.serverPort();
        probePort.close();

        char prog[] = "uplink_test_vnc";
        char *argv[] = {prog, nullptr};
        int argc = 1;
        rfbScreenInfoPtr screen = rfbGetScreen(&argc, argv, 160, 120, 8, 3, 4);
        QVERIFY(screen);
        screen->desktopName = "UplinkTestVNC";
        screen->port = port;
        screen->ipv6port = 0;
        screen->listenInterface = htonl(INADDR_LOOPBACK);
        screen->frameBuffer = static_cast<char *>(std::malloc(160 * 120 * 4));
        QVERIFY(screen->frameBuffer);
        for (int i = 0; i < 160 * 120; ++i) {
            // Little-endian xRGB for screen (serverFormat defaults to RGBX/LE).
            auto *px = reinterpret_cast<uint8_t *>(screen->frameBuffer) + i * 4;
            px[0] = 0x22;
            px[1] = 0xaa;
            px[2] = 0x44;
            px[3] = 0xff;
        }
        screen->serverFormat.redShift = 0;
        screen->serverFormat.greenShift = 8;
        screen->serverFormat.blueShift = 16;

        static const char *passwords[] = {"secret123", nullptr};
        std::atomic<bool> requirePassword{false};
        screen->authPasswdData = static_cast<void *>(passwords);
        screen->passwordCheck = [](rfbClientPtr cl, const char *response, int len) -> rfbBool {
            return rfbCheckPasswordByList(cl, response, len);
        };
        // Start with open access first, then toggle password check.
        rfbPasswordCheckProcPtr checkFn = screen->passwordCheck;
        screen->passwordCheck = nullptr;
        screen->authPasswdData = nullptr;

        rfbInitServer(screen);
        QVERIFY(screen->listenSock >= 0);

        std::atomic<bool> serverStop{false};
        std::thread serverThread([&]() {
            while (!serverStop.load())
                rfbProcessEvents(screen, 10000);
        });

        auto stopServer = qScopeGuard([&]() {
            serverStop.store(true);
            if (serverThread.joinable())
                serverThread.join();
            rfbShutdownServer(screen, TRUE);
            std::free(screen->frameBuffer);
            rfbScreenCleanup(screen);
        });

        // 1. Open VNC connection receives framebuffer and renders pixels.
        VncSession openSession("h-vnc", "rack-kvm-01", "127.0.0.1", port, {}, {}, false, false);
        openSession.start();
        QTRY_COMPARE_WITH_TIMEOUT(openSession.state(), QStringLiteral("connected"), 5000);
        QCOMPARE(openSession.remoteWidth(), 160);
        QCOMPARE(openSession.remoteHeight(), 120);

        QImage painted(160, 120, QImage::Format_RGB32);
        painted.fill(Qt::black);
        QPainter p(&painted);
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            openSession.paintTo(&p, QRectF(0, 0, 160, 120), false);
            return painted.pixelColor(80, 60) == QColor(0x22, 0xaa, 0x44);
        })(), 5000);
        p.end();
        openSession.disconnectSession();
        QCOMPARE(openSession.state(), QStringLiteral("disconnected"));

        // 2. Password-protected VNC triggers auth_required when empty or wrong, then succeeds on retry.
        requirePassword.store(true);
        screen->authPasswdData = static_cast<void *>(passwords);
        screen->passwordCheck = checkFn;

        VncSession authSession("h-vnc-auth", QString(120, QLatin1Char('W')), "127.0.0.1", port, {}, {}, false, true);
        authSession.start();
        QTRY_COMPARE_WITH_TIMEOUT(authSession.state(), QStringLiteral("auth_required"), 5000);

        authSession.retryWithCredentials({}, QStringLiteral("wrongpass"), false);
        QTRY_COMPARE_WITH_TIMEOUT(authSession.state(), QStringLiteral("auth_required"), 5000);
        QVERIFY(!authSession.errorMessage().isEmpty());

        // 3. VncViewerWindow.qml loads cleanly with zero QML warnings across auth, connected, and disconnected states.
        QTemporaryDir dir;
        Theme theme(dir.path());
        Translator translator(dir.path() + "/lang");
        QQmlApplicationEngine engine;
        QStringList warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errs) {
            for (const QQmlError &err : errs)
                warnings << err.toString();
        });
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("translator", &translator);

        QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/VncViewerWindow.qml")));
        QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));
        auto *vncWin = qobject_cast<QQuickWindow *>(comp.create());
        QVERIFY(vncWin);
        vncWin->setProperty("session", QVariant::fromValue(&authSession));
        QTRY_VERIFY(vncWin->findChild<QObject *>("vncAuthOverlay")->property("visible").toBool());
        if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
            QDir().mkpath(auditDir);
            QTest::qWait(80);
            vncWin->grabWindow().save(auditDir + "/vnc-viewer-auth.png");
        }

        authSession.retryWithCredentials({}, QStringLiteral("secret123"), false);
        QTRY_COMPARE_WITH_TIMEOUT(authSession.state(), QStringLiteral("connected"), 5000);
        verifyViewerToolbar(vncWin, QStringLiteral("vnc"), &authSession);

        if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
            QDir().mkpath(auditDir);
            QTest::qWait(80);
            vncWin->grabWindow().save(auditDir + "/vnc-viewer-connected.png");
        }

        authSession.disconnectSession();
        QTRY_COMPARE(authSession.state(), QStringLiteral("disconnected"));
        if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
            QTest::qWait(80);
            vncWin->grabWindow().save(auditDir + "/vnc-viewer-disconnected.png");
        }

        delete vncWin;

        // 4. Main.qml's onVncSessionRequested instantiates VncViewerWindow, saves keyring password from inherit mode, and reuses it.
        {
            FakeKeyring vncKeyring;
            Backend liveBackend(dir.path() + "/live_ws.json", nullptr, &vncKeyring, &translator);
            liveBackend.setToolFinder(fakeTools({"secret-tool"}));
            const QString vncHostId = liveBackend.addConnection({
                {"name", "live-kvm"},
                {"protocol", "vnc"},
                {"host", "127.0.0.1"},
                {"port", port},
                {"credentialMode", "inherit"},
            });
            liveBackend.setSelectedId(vncHostId);
            liveBackend.setPrecheckEnabled(false);

            VncSession *lastSession = nullptr;
            QObject::connect(&liveBackend, &Backend::vncSessionRequested, this, [&](VncSession *s) {
                lastSession = s;
            });

            QQmlApplicationEngine mainEngine;
            QStringList mainWarnings;
            QObject::connect(&mainEngine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errs) {
                for (const QQmlError &err : errs)
                    mainWarnings << err.toString();
            });
            mainEngine.rootContext()->setContextProperty("translator", &translator);
            mainEngine.rootContext()->setContextProperty("theme", &theme);
            mainEngine.rootContext()->setContextProperty("backend", &liveBackend);
            mainEngine.load(QUrl("qrc:/Main.qml"));
            QVERIFY(!mainEngine.rootObjects().isEmpty());

            liveBackend.connectById(vncHostId);
            QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::topLevelWindows().size() >= 2, 5000);
            mainEngine.collectGarbage();
            QCoreApplication::processEvents();
            QWindow *openedViewer = nullptr;
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                if (w->objectName() == QStringLiteral("vncViewerWindow"))
                    openedViewer = w;
            }
            QVERIFY2(openedViewer, "Main.qml did not open VncViewerWindow");
            QVERIFY(openedViewer->isVisible());
            QVERIFY(lastSession);
            QTRY_COMPARE_WITH_TIMEOUT(lastSession->state(), QStringLiteral("auth_required"), 5000);

            QCOMPARE(liveBackend.recentCount(), 0);

            // Saving from an "inherit" host switches credentialMode to "custom" so subsequent connects auto-login.
            lastSession->retryWithCredentials({}, QStringLiteral("secret123"), true);
            QTRY_COMPARE_WITH_TIMEOUT(lastSession->state(), QStringLiteral("connected"), 5000);
            QCOMPARE(liveBackend.recentCount(), 1);
            QCOMPARE(vncKeyring.secrets.value(vncHostId), QStringLiteral("secret123"));
            QCOMPARE(liveBackend.selectedConnection().value("credentialMode").toString(), QStringLiteral("custom"));
            QCOMPARE(liveBackend.selectedConnection().value("hasKeyringPassword").toBool(), true);
            closeViewerFromToolbar(openedViewer, QStringLiteral("vnc"));
            QCoreApplication::processEvents();

            lastSession = nullptr;
            liveBackend.connectById(vncHostId);
            QTRY_VERIFY_WITH_TIMEOUT(lastSession != nullptr, 5000);
            QTRY_COMPARE_WITH_TIMEOUT(lastSession->state(), QStringLiteral("connected"), 5000);
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                if (w->objectName() == QStringLiteral("vncViewerWindow"))
                    w->close();
            }
            QCoreApplication::processEvents();
            QVERIFY2(mainWarnings.isEmpty(), qPrintable(mainWarnings.join('\n')));
        }

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void builtinRdpSessionConnectsRendersAndHandlesAuth() {
        qmlRegisterType<VncCanvasItem>("Uplink", 1, 0, "VncCanvasItem");
        qmlRegisterUncreatableType<VncSession>("Uplink", 1, 0, "VncSession", QStringLiteral("Test"));
        qmlRegisterType<RdpCanvasItem>("Uplink", 1, 0, "RdpCanvasItem");
        qmlRegisterUncreatableType<RdpSession>("Uplink", 1, 0, "RdpSession", QStringLiteral("Test"));
        // 1. Unit checks for MS-RDPEDISP clamping and XKB/Qt -> RDP scancode mapping.
        QCOMPARE(RdpSession::clampRemoteDimensions(1921, 1081), QSize(1920, 1081));
        QCOMPARE(RdpSession::clampRemoteDimensions(120, 140), QSize(200, 200));
        QCOMPARE(RdpSession::clampRemoteDimensions(9999, 9999), QSize(8192, 8192));
        QCOMPARE(RdpSession::computeDesktopScaleFactor(1.0), quint32(100));
        QCOMPARE(RdpSession::computeDesktopScaleFactor(1.6), quint32(160));
        QCOMPARE(RdpSession::computeDesktopScaleFactor(2.0), quint32(200));
        QCOMPARE(RdpSession::computeDesktopScaleFactor(6.0), quint32(500));
        QCOMPARE(RdpSession::computeDesktopScaleFactor(0.0), quint32(100));
        QCOMPARE(RdpSession::computeDeviceScaleFactor(100), quint32(100));
        QCOMPARE(RdpSession::computeDeviceScaleFactor(140), quint32(140));
        QCOMPARE(RdpSession::computeDeviceScaleFactor(160), quint32(180));
        QCOMPARE(RdpSession::computeDeviceScaleFactor(200), quint32(180));
        QCOMPARE(RdpSession::x11KeycodeToRdpScancode(108), static_cast<quint32>(RDP_SCANCODE_RMENU));
        QCOMPARE(RdpSession::x11KeycodeToRdpScancode(105), static_cast<quint32>(RDP_SCANCODE_RCONTROL));
        QCOMPARE(RdpSession::x11KeycodeToRdpScancode(133), static_cast<quint32>(RDP_SCANCODE_LWIN));
        {
            QKeyEvent retEv(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QKeyEvent f11Ev(QEvent::KeyPress, Qt::Key_F11, Qt::NoModifier);
            QKeyEvent aEv(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
            QCOMPARE(RdpSession::qtKeyToRdpScancode(&retEv), static_cast<quint32>(RDP_SCANCODE_RETURN));
            QCOMPARE(RdpSession::qtKeyToRdpScancode(&f11Ev), static_cast<quint32>(RDP_SCANCODE_F11));
            QCOMPARE(RdpSession::qtKeyToRdpScancode(&aEv), static_cast<quint32>(RDP_SCANCODE_KEY_A));
        }

        // 2. Spin up a local in-process FreeRDP server with ephemeral cert + NLA SAM credentials.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString certPath = dir.filePath("server.crt");
        const QString keyPath = dir.filePath("server.key");
        QProcess openssl;
        openssl.start(QStringLiteral("openssl"), {
            QStringLiteral("req"), QStringLiteral("-x509"),
            QStringLiteral("-newkey"), QStringLiteral("rsa:2048"),
            QStringLiteral("-nodes"),
            QStringLiteral("-keyout"), keyPath,
            QStringLiteral("-out"), certPath,
            QStringLiteral("-days"), QStringLiteral("1"),
            QStringLiteral("-subj"), QStringLiteral("/CN=127.0.0.1"),
        });
        QVERIFY2(openssl.waitForFinished(10000) && openssl.exitCode() == 0,
                 qPrintable(QString::fromUtf8(openssl.readAllStandardError())));

        const QString pwdStr = QStringLiteral("secret123");
        const QByteArray utf16Pwd(reinterpret_cast<const char *>(pwdStr.utf16()),
                                  pwdStr.size() * static_cast<int>(sizeof(char16_t)));
        const QByteArray ntHash = QCryptographicHash::hash(utf16Pwd, QCryptographicHash::Md4);
        const QByteArray ntHex = ntHash.toHex();
        const QString samPath = dir.filePath("sam");
        {
            QFile samFile(samPath);
            QVERIFY(samFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
            samFile.write("alice:::");
            samFile.write(ntHex);
            samFile.write(":::\n");
        }

        struct LocalRdpServerState {
            QByteArray certPath;
            QByteArray keyPath;
            QByteArray samPath;
            std::atomic<int> negotiatedW{0};
            std::atomic<int> negotiatedH{0};
            std::atomic<int> keyEvents{0};
            std::atomic<quint32> lastKeyCode{0};
            std::atomic<int> mouseEvents{0};
            std::atomic<bool> stop{false};
        } srvState;
        srvState.certPath = certPath.toUtf8();
        srvState.keyPath = keyPath.toUtf8();
        srvState.samPath = samPath.toUtf8();

        QTcpServer probePort;
        QVERIFY(probePort.listen(QHostAddress::LocalHost, 0));
        const quint16 rdpPort = probePort.serverPort();
        probePort.close();

        freerdp_listener *listener = freerdp_listener_new();
        QVERIFY(listener);
        listener->info = &srvState;
        listener->PeerAccepted = [](freerdp_listener *inst, freerdp_peer *client) -> BOOL {
            auto *st = static_cast<LocalRdpServerState *>(inst->info);
            client->ContextExtra = st;
            client->Capabilities = [](freerdp_peer *) -> BOOL { return TRUE; };
            client->PostConnect = [](freerdp_peer *peer) -> BOOL {
                auto *s = static_cast<LocalRdpServerState *>(peer->ContextExtra);
                if (s && peer->context && peer->context->settings) {
                    s->negotiatedW.store(static_cast<int>(
                        freerdp_settings_get_uint32(peer->context->settings, FreeRDP_DesktopWidth)));
                    s->negotiatedH.store(static_cast<int>(
                        freerdp_settings_get_uint32(peer->context->settings, FreeRDP_DesktopHeight)));
                }
                return TRUE;
            };
            client->Activate = [](freerdp_peer *peer) -> BOOL {
                if (!peer || !peer->context || !peer->context->update)
                    return FALSE;
                const UINT32 bw = 64;
                const UINT32 bh = 64;
                QByteArray pixels(static_cast<int>(bw * bh * 4u), '\0');
                for (UINT32 i = 0; i < bw * bh; ++i) {
                    auto *p = reinterpret_cast<uchar *>(pixels.data()) + i * 4;
                    p[0] = 0x44; // B
                    p[1] = 0xaa; // G
                    p[2] = 0x22; // R -> RGB #22aa44
                    p[3] = 0xff;
                }
                BITMAP_DATA rect{};
                rect.destLeft = 0;
                rect.destTop = 0;
                rect.destRight = bw - 1;
                rect.destBottom = bh - 1;
                rect.width = bw;
                rect.height = bh;
                rect.bitsPerPixel = 32;
                rect.bitmapLength = static_cast<UINT32>(pixels.size());
                rect.bitmapDataStream = reinterpret_cast<BYTE *>(pixels.data());
                rect.compressed = FALSE;
                BITMAP_UPDATE upd{};
                upd.number = 1;
                upd.rectangles = &rect;
                upd.skipCompression = TRUE;
                (void)peer->context->update->BeginPaint(peer->context);
                (void)peer->context->update->BitmapUpdate(peer->context, &upd);
                (void)peer->context->update->EndPaint(peer->context);
                return TRUE;
            };
            if (!freerdp_peer_context_new(client))
                return FALSE;
            rdpSettings *s = client->context->settings;
            rdpCertificate *cert = freerdp_certificate_new_from_file(st->certPath.constData());
            rdpPrivateKey *key = freerdp_key_new_from_file(st->keyPath.constData());
            (void)freerdp_settings_set_pointer_len(s, FreeRDP_RdpServerCertificate, cert, 1);
            (void)freerdp_settings_set_pointer_len(s, FreeRDP_RdpServerRsaKey, key, 1);
            (void)freerdp_settings_set_string(s, FreeRDP_NtlmSamFile, st->samPath.constData());
            (void)freerdp_settings_set_bool(s, FreeRDP_NlaSecurity, TRUE);
            (void)freerdp_settings_set_bool(s, FreeRDP_TlsSecurity, TRUE);
            (void)freerdp_settings_set_bool(s, FreeRDP_RdpSecurity, FALSE);
            (void)freerdp_settings_set_uint32(s, FreeRDP_DesktopWidth, 800);
            (void)freerdp_settings_set_uint32(s, FreeRDP_DesktopHeight, 600);
            (void)freerdp_settings_set_uint32(s, FreeRDP_ColorDepth, 32);
            if (!client->Initialize(client)) {
                freerdp_peer_context_free(client);
                return FALSE;
            }

            if (client->context && client->context->input) {
                client->context->input->KeyboardEvent = [](rdpInput *input, UINT16 flags, UINT8 code) -> BOOL {
                    Q_UNUSED(flags);
                    auto *peer = input && input->context ? input->context->peer : nullptr;
                    auto *state = peer ? static_cast<LocalRdpServerState *>(peer->ContextExtra) : nullptr;
                    if (state) {
                        state->lastKeyCode.store(code);
                        state->keyEvents.fetch_add(1);
                    }
                    return TRUE;
                };
                client->context->input->MouseEvent = [](rdpInput *input, UINT16, UINT16, UINT16) -> BOOL {
                    auto *peer = input && input->context ? input->context->peer : nullptr;
                    auto *state = peer ? static_cast<LocalRdpServerState *>(peer->ContextExtra) : nullptr;
                    if (state)
                        state->mouseEvents.fetch_add(1);
                    return TRUE;
                };
            }

            std::thread([client, st]() {
                while (!st->stop.load()) {
                    HANDLE evs[MAXIMUM_WAIT_OBJECTS]{};
                    const DWORD n = client->GetEventHandles(client, evs, MAXIMUM_WAIT_OBJECTS);
                    if (n == 0)
                        break;
                    (void)WaitForMultipleObjects(n, evs, FALSE, 50);
                    if (!client->CheckFileDescriptor(client))
                        break;
                }
                client->Close(client);
                freerdp_peer_context_free(client);
                freerdp_peer_free(client);
            }).detach();
            return TRUE;
        };

        QVERIFY(listener->Open(listener, "127.0.0.1", rdpPort) != FALSE);
        std::thread listenerThread([listener, &srvState]() {
            while (!srvState.stop.load()) {
                HANDLE evs[MAXIMUM_WAIT_OBJECTS]{};
                const DWORD n = listener->GetEventHandles(listener, evs, MAXIMUM_WAIT_OBJECTS);
                if (n == 0)
                    break;
                const DWORD r = WaitForMultipleObjects(n, evs, FALSE, 50);
                if (r != WAIT_TIMEOUT && r != WAIT_FAILED) {
                    if (!listener->CheckFileDescriptor(listener))
                        break;
                }
            }
        });

        auto stopServer = [&]() {
            if (!listener)
                return;
            srvState.stop.store(true);
            listener->Close(listener);
            if (listenerThread.joinable())
                listenerThread.join();
            freerdp_listener_free(listener);
            listener = nullptr;
        };
        auto serverGuard = qScopeGuard([&]() { stopServer(); });

        // 3. Open RdpViewerWindow with wrong password -> auth_required overlay -> retry secret123 -> connected + render + input.
        Theme theme(dir.path() + "/theme");
        Translator translator(dir.path() + "/lang", QStringLiteral("en"));
        RdpSession session(
            QStringLiteral("r1"), QString(120, QLatin1Char('W')), QStringLiteral("127.0.0.1"),
            rdpPort, QStringLiteral("alice"), QString(), QStringLiteral("wrongpass"),
            true, false, false, true, true);

        QQmlApplicationEngine engine;
        QStringList warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errs) {
            for (const QQmlError &err : errs)
                warnings << err.toString();
        });
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("translator", &translator);

        QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/RdpViewerWindow.qml")));
        QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));
        auto *rdpWin = qobject_cast<QQuickWindow *>(comp.create());
        QVERIFY(rdpWin);
        rdpWin->setProperty("session", QVariant::fromValue(&session));
        rdpWin->show();

        QTRY_VERIFY_WITH_TIMEOUT(session.state() != QStringLiteral("connecting")
                                 && session.state() != QStringLiteral("idle"), 20000);
        QVERIFY2(session.state() == QStringLiteral("auth_required"),
                 qPrintable(session.state() + " / " + session.errorMessage() + "\n" + session.diagnosticLog()));
        auto *authOverlay = rdpWin->findChild<QObject *>("rdpAuthOverlay");
        QVERIFY(authOverlay && authOverlay->property("visible").toBool());
        if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
            QDir().mkpath(auditDir);
            QTest::qWait(240);
            rdpWin->grabWindow().save(auditDir + "/rdp-viewer-auth.png");
        }

        session.retryWithCredentials(QStringLiteral("alice"), QString(), QStringLiteral("secret123"), false);
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), QStringLiteral("connected"), 20000);
        QTRY_VERIFY_WITH_TIMEOUT(session.remoteWidth() > 0 && session.remoteHeight() > 0, 5000);
        QVERIFY2(srvState.negotiatedW.load() >= 640 && (srvState.negotiatedW.load() % 2) == 0,
                 qPrintable(QString("Expected settled width >= 640 even, got %1").arg(srvState.negotiatedW.load())));

        // Verify RdpCanvasItem paints the server's #22aa44 green framebuffer update.
        auto *canvas = rdpWin->findChild<RdpCanvasItem *>("rdpCanvas");
        QVERIFY(canvas);
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            QImage snap(200, 200, QImage::Format_RGB32);
            snap.fill(Qt::black);
            QPainter p(&snap);
            canvas->paint(&p);
            const QColor c = snap.pixelColor(8, 8);
            return qAbs(c.red() - 0x22) <= 4 && qAbs(c.green() - 0xaa) <= 4 && qAbs(c.blue() - 0x44) <= 4;
        })(), 5000);

        // Verify keyboard & mouse input roundtrip to the local RDP peer.
        canvas->forceActiveFocus();
        QCoreApplication::processEvents();
        QTest::keyClick(rdpWin, Qt::Key_A);
        QTest::mouseClick(rdpWin, Qt::LeftButton, Qt::NoModifier, canvas->mapToScene(QPointF(20, 80)).toPoint());
        QTRY_VERIFY_WITH_TIMEOUT(srvState.keyEvents.load() >= 1 && srvState.mouseEvents.load() >= 1, 5000);

        verifyViewerToolbar(rdpWin, QStringLiteral("rdp"), canvas);

        if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
            QDir().mkpath(auditDir);
            QTest::qWait(80);
            rdpWin->grabWindow().save(auditDir + "/rdp-viewer-connected.png");
        }

        session.disconnectSession();
        QTRY_COMPARE(session.state(), QStringLiteral("disconnected"));
        if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
            QDir().mkpath(auditDir);
            QTest::qWait(80);
            rdpWin->grabWindow().save(auditDir + "/rdp-viewer-disconnected.png");
        }
        delete rdpWin;

        // 4. Main.qml onRdpSessionRequested + openRdpWindows GC retention + keyring save + reuse.
        {
            FakeKeyring rdpKeyring;
            Backend liveBackend(dir.path() + "/live_rdp.json", nullptr, &rdpKeyring, &translator);
            liveBackend.setToolFinder(fakeTools({"secret-tool"}));
            const QString hostId = liveBackend.addConnection({
                {"name", "live-win"},
                {"protocol", "rdp"},
                {"host", "127.0.0.1"},
                {"port", rdpPort},
                {"credentialMode", "inherit"},
                {"ignoreCert", true},
                {"fullscreen", false},
                {"dynamicRes", true},
            });
            liveBackend.setSelectedId(hostId);
            liveBackend.setPrecheckEnabled(false);

            RdpSession *lastSession = nullptr;
            QObject::connect(&liveBackend, &Backend::rdpSessionRequested, this, [&](RdpSession *s) {
                lastSession = s;
            });

            QQmlApplicationEngine mainEngine;
            QStringList mainWarnings;
            QObject::connect(&mainEngine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errs) {
                for (const QQmlError &err : errs)
                    mainWarnings << err.toString();
            });
            mainEngine.rootContext()->setContextProperty("translator", &translator);
            mainEngine.rootContext()->setContextProperty("theme", &theme);
            mainEngine.rootContext()->setContextProperty("backend", &liveBackend);
            mainEngine.load(QUrl("qrc:/Main.qml"));
            QVERIFY(!mainEngine.rootObjects().isEmpty());

            liveBackend.connectById(hostId);
            QTRY_VERIFY_WITH_TIMEOUT(lastSession != nullptr, 5000);
            mainEngine.collectGarbage();
            QCoreApplication::processEvents();
            QWindow *openedViewer = nullptr;
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                if (w->objectName() == QStringLiteral("rdpViewerWindow"))
                    openedViewer = w;
            }
            QVERIFY2(openedViewer, "Main.qml did not open RdpViewerWindow");
            QVERIFY(openedViewer->isVisible());
            QTRY_COMPARE_WITH_TIMEOUT(lastSession->state(), QStringLiteral("auth_required"), 8000);

            // Saving from an "inherit" host switches credentialMode to "custom" so subsequent connects auto-login.
            lastSession->retryWithCredentials(QStringLiteral("alice"), {}, QStringLiteral("secret123"), true);
            QTRY_COMPARE_WITH_TIMEOUT(lastSession->state(), QStringLiteral("connected"), 8000);
            QCOMPARE(rdpKeyring.secrets.value(hostId), QStringLiteral("secret123"));
            QCOMPARE(liveBackend.selectedConnection().value("credentialMode").toString(), QStringLiteral("custom"));
            QCOMPARE(liveBackend.selectedConnection().value("hasKeyringPassword").toBool(), true);
            QCOMPARE(liveBackend.selectedConnection().value("probeState").toString(), QString("online"));

            closeViewerFromToolbar(openedViewer, QStringLiteral("rdp"));
            QCoreApplication::processEvents();

            lastSession = nullptr;
            liveBackend.connectById(hostId);
            QTRY_VERIFY_WITH_TIMEOUT(lastSession != nullptr, 5000);
            QTRY_COMPARE_WITH_TIMEOUT(lastSession->state(), QStringLiteral("connected"), 8000);
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                if (w->objectName() == QStringLiteral("rdpViewerWindow"))
                    w->close();
            }
            QCoreApplication::processEvents();
            QVERIFY2(mainWarnings.isEmpty(), qPrintable(mainWarnings.join('\n')));
        }

        stopServer();
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void connectionDefaultsPersistAndApplyToNewHosts() {
        QTemporaryDir xdgDir;
        QVERIFY(xdgDir.isValid());
        const QByteArray prevXdg = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", xdgDir.path().toUtf8());
        auto restoreXdg = qScopeGuard([&]() {
            if (prevXdg.isEmpty())
                qunsetenv("XDG_CONFIG_HOME");
            else
                qputenv("XDG_CONFIG_HOME", prevXdg);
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
        const QString bin = QCoreApplication::applicationDirPath() + "/uplink";
        QVERIFY(QFile::exists(bin));

        auto run = [&](const QStringList &args) -> QPair<int, QByteArray> {
            QProcess proc;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("XDG_CONFIG_HOME"), dir.path());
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
            return name == QStringLiteral("chromium") ? QStringLiteral("/usr/bin/chromium") : QString();
        });
        QVERIFY(webCmd.isValid());
        QCOMPARE(webCmd.program, QStringLiteral("/usr/bin/chromium"));
        QVERIFY(webCmd.args.contains(QStringLiteral("--ignore-certificate-errors")));
    }

    void undoPreservesKeyringSecretAndWorkspaceDeleteCleansUp() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
        const auto restoreXdg = qScopeGuard([&] {
            if (oldXdg.isEmpty())
                qunsetenv("XDG_CONFIG_HOME");
            else
                qputenv("XDG_CONFIG_HOME", oldXdg);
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
        const QString bin = QCoreApplication::applicationDirPath() + "/uplink";
        auto run = [&](const QStringList &args) -> QPair<int, QByteArray> {
            QProcess proc;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("XDG_CONFIG_HOME"), dir.path());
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
        qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
        const auto restoreXdg = qScopeGuard([&] {
            if (oldXdg.isEmpty())
                qunsetenv("XDG_CONFIG_HOME");
            else
                qputenv("XDG_CONFIG_HOME", oldXdg);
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
        QCOMPARE(QFileInfo(statePath).permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther),
                 QFileDevice::Permissions{});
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

    void sharedLinkedWorkspacesAndLocalState() {
        QTemporaryDir dir;
        const QString xdgDir = dir.filePath(QStringLiteral("config"));
        const QString sharedDir = dir.filePath(QStringLiteral("shared"));
        QDir().mkpath(xdgDir);
        QDir().mkpath(sharedDir);

        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", xdgDir.toUtf8());
        const auto restoreXdg = qScopeGuard([&] {
            if (oldXdg.isEmpty())
                qunsetenv("XDG_CONFIG_HOME");
            else
                qputenv("XDG_CONFIG_HOME", oldXdg);
        });

        // Create a shared file simulating another machine (includes remote hasKeyringPassword/favorite/lastConnected).
        const QString sharedPath = QDir(sharedDir).filePath(QStringLiteral("team.json"));
        WorkspaceData sharedWs;
        sharedWs.meta.id = QStringLiteral("ws-team-shared");
        sharedWs.meta.name = QStringLiteral("Team Infra");
        sharedWs.meta.color = QStringLiteral("green");
        sharedWs.meta.sidebarWidth = 340;
        Connection h;
        h.id = QStringLiteral("host-shared-1");
        h.name = QStringLiteral("edge-fw-01");
        h.protocol = QStringLiteral("ssh");
        h.host = QStringLiteral("10.20.30.1");
        h.favorite = true;
        h.hasKeyringPassword = true;
        h.credentialMode = QStringLiteral("custom");
        h.lastConnected = QStringLiteral("2026-01-01T00:00:00Z");
        h.keyFile = QStringLiteral("/nonexistent/user/id_ed25519");
        sharedWs.hosts.append(h);
        QVERIFY(saveWorkspaceFile(sharedPath, sharedWs, nullptr));

        // 1) CLI link, list, remove-refusal, read-only guard, and unlink.
        const QString bin = QCoreApplication::applicationDirPath() + "/uplink";
        auto run = [&](const QStringList &args) -> QPair<int, QByteArray> {
            QProcess proc;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("XDG_CONFIG_HOME"), xdgDir);
            proc.setProcessEnvironment(env);
            proc.start(bin, args);
            proc.waitForFinished(5000);
            return {proc.exitCode(), proc.readAllStandardOutput()};
        };
        auto [linkCode, linkOut] = run({"workspaces", "link", sharedPath, "--read-only", "--json"});
        QCOMPARE(linkCode, 0);
        QCOMPARE(QJsonDocument::fromJson(linkOut).object().value("linked").toBool(), true);
        QCOMPARE(QJsonDocument::fromJson(linkOut).object().value("readOnly").toBool(), true);

        auto [wsListCode, wsListOut] = run({"workspaces", "list", "--json"});
        QCOMPARE(wsListCode, 0);
        const QJsonArray wsArr = QJsonDocument::fromJson(wsListOut).array();
        QCOMPARE(wsArr.size(), 1);
        QCOMPARE(wsArr.at(0).toObject().value("linked").toBool(), true);
        QCOMPARE(wsArr.at(0).toObject().value("readOnly").toBool(), true);

        // Removing a linked workspace via CLI must fail and keep the file intact.
        auto [rmCode, rmOut] = run({"workspaces", "remove", "team"});
        Q_UNUSED(rmOut);
        QVERIFY(rmCode != 0);
        QVERIFY(QFile::exists(sharedPath));

        // Adding a host to a read-only linked workspace via CLI must fail.
        auto [roAddCode, roAddOut] = run({"add", "--workspace", "team", "--name", "nope", "--protocol", "ssh", "--host", "10.0.0.9"});
        Q_UNUSED(roAddOut);
        QVERIFY(roAddCode != 0);

        // 2) Backend loads linked workspace, ignores remote hasKeyringPassword/favorite/lastConnected/widths,
        //    and lets user set personal favorite + column widths in state.json even while read-only.
        FakeKeyring keyring;
        {
            Backend backend({}, nullptr, &keyring);
            // Create a local workspace so unlink can leave at least one workspace.
            backend.createWorkspace(QStringLiteral("Local"), QStringLiteral("blue"));
            QVERIFY(backend.selectWorkspaceTarget(QStringLiteral("ws-team-shared")));
            QVERIFY(backend.activeWorkspaceLinked());
            QVERIFY(backend.activeWorkspaceReadOnly());
            QCOMPARE(backend.sidebarWidth(), 0);
            QCOMPARE(backend.totalCount(), 1);
            const QVariantMap hostMap = backend.selectedConnection();
            QCOMPARE(hostMap.value("favorite").toBool(), false);
            QCOMPARE(hostMap.value("hasKeyringPassword").toBool(), false);
            QCOMPARE(hostMap.value("lastConnected").toString(), QString());
            QCOMPARE(hostMap.value("keyFileMissing").toBool(), true);

            // Personal favorite & column widths succeed on read-only linked workspace.
            backend.toggleFavorite(h.id);
            backend.setColumnWidths(280, 360);
            QCOMPARE(backend.selectedConnection().value("favorite").toBool(), true);
            QCOMPARE(backend.sidebarWidth(), 280);
            QCOMPARE(backend.inspectorWidth(), 360);

            // Shared workspace rejects deleteWorkspace() and mutations while read-only.
            QVERIFY(!backend.deleteWorkspace(sharedWs.meta.id));
            QVERIFY(QFile::exists(sharedPath));
            QVERIFY(backend.addConnection(QVariantMap{
                {QStringLiteral("name"), QStringLiteral("blocked")},
                {QStringLiteral("protocol"), QStringLiteral("ssh")},
                {QStringLiteral("host"), QStringLiteral("10.0.0.9")},
            }).isEmpty());

            // Enable editing on the linked workspace, add a host, and confirm shared JSON omits local & keyring fields.
            QVERIFY(backend.setWorkspaceReadOnly(sharedWs.meta.id, false));
            QVERIFY(!backend.activeWorkspaceReadOnly());
            const QString addedId = backend.addConnection(QVariantMap{
                {QStringLiteral("name"), QStringLiteral("shared-added")},
                {QStringLiteral("protocol"), QStringLiteral("ssh")},
                {QStringLiteral("host"), QStringLiteral("10.20.30.2")},
                {QStringLiteral("credentialMode"), QStringLiteral("custom")},
                {QStringLiteral("username"), QStringLiteral("ops")},
            }, QStringLiteral("local-secret"));
            QVERIFY(!addedId.isEmpty());

            QFile f(sharedPath);
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
            const QJsonObject wsMetaObj = root.value("workspace").toObject();
            QVERIFY(!wsMetaObj.contains("sidebarWidth"));
            QVERIFY(!wsMetaObj.contains("inspectorWidth"));
            for (const QJsonValue &hv : root.value("hosts").toArray()) {
                const QJsonObject ho = hv.toObject();
                QVERIFY(!ho.contains("hasKeyringPassword"));
                QVERIFY(!ho.contains("favorite"));
                QVERIFY(!ho.contains("lastConnected"));
            }

            // Simulate external edit on disk without firing watcher: save must detect conflict and NOT overwrite.
            WorkspaceData ext = sharedWs;
            Connection extHost;
            extHost.id = QStringLiteral("host-ext-99");
            extHost.name = QStringLiteral("external-node");
            extHost.protocol = QStringLiteral("ssh");
            extHost.host = QStringLiteral("10.99.99.99");
            ext.hosts.append(extHost);
            QVERIFY(saveWorkspaceFile(sharedPath, ext, nullptr, {true, true}));
            QVERIFY(backend.addConnection(QVariantMap{
                {QStringLiteral("name"), QStringLiteral("should-conflict")},
                {QStringLiteral("protocol"), QStringLiteral("ssh")},
                {QStringLiteral("host"), QStringLiteral("10.0.0.77")},
            }).isEmpty() == false || backend.workspaceConflict());
            QVERIFY(backend.workspaceConflict());

            // Saving a copy succeeds cleanly with a fresh workspace ID (so linking it never collides).
            const QString copyPath = dir.filePath(QStringLiteral("team-copy.json"));
            QVERIFY(backend.saveWorkspaceCopy(copyPath));
            QVERIFY(QFile::exists(copyPath));
            WorkspaceData copyLoaded;
            QVERIFY(loadWorkspaceFile(copyPath, &copyLoaded, nullptr));
            QVERIFY(copyLoaded.meta.id != sharedWs.meta.id);

            // Linking a file with a duplicate workspace ID is rejected.
            const QString dupIdPath = dir.filePath(QStringLiteral("dup-id.json"));
            QVERIFY(saveWorkspaceFile(dupIdPath, sharedWs, nullptr, {true, true}));
            QVERIFY(!backend.linkWorkspace(dupIdPath, false));

            // Creating a shared workspace directly creates a clean file outside workspaces/ and links it.
            const QString newSharedPath = QDir(sharedDir).filePath(QStringLiteral("site-b.uplink.json"));
            const QString newSharedId = backend.createSharedWorkspace(newSharedPath);
            QVERIFY(!newSharedId.isEmpty());
            QVERIFY(QFile::exists(newSharedPath));
            QVERIFY(backend.activeWorkspaceLinked());
            QCOMPARE(backend.activeWorkspace().value("name").toString(), QStringLiteral("site b"));
            QVERIFY(backend.unlinkWorkspace(newSharedId));
            QVERIFY(backend.selectWorkspaceTarget(sharedWs.meta.id));

            // Moving a local workspace to a shared file keeps its ID, personal state, and keyring secrets,
            // omits keyring/local fields from the shared JSON, and removes the old local file.
            const QString localId = backend.createWorkspace(QStringLiteral("MoveMe"), QStringLiteral("orange"));
            QCOMPARE(backend.activeWorkspace().value("parentFolder").toString(), QString());
            const QString oldLocalFile = backend.activeWorkspace().value("filePath").toString();
            const QString movedHostId = backend.addConnection(QVariantMap{
                {QStringLiteral("name"), QStringLiteral("moved-host")},
                {QStringLiteral("protocol"), QStringLiteral("ssh")},
                {QStringLiteral("host"), QStringLiteral("10.50.0.1")},
                {QStringLiteral("credentialMode"), QStringLiteral("custom")},
                {QStringLiteral("username"), QStringLiteral("admin")},
            }, QStringLiteral("move-secret"));
            backend.toggleFavorite(movedHostId);
            backend.setColumnWidths(290, 380);
            QVERIFY(QFile::exists(oldLocalFile));
            // Refuses existing destination file when overwrite=false, refuses another active workspace's file
            // even when overwrite=true, and refuses the local workspaces directory.
            QVERIFY(!backend.moveWorkspaceToSharedFile(localId, sharedPath));
            QVERIFY(!backend.moveWorkspaceToSharedFile(localId, sharedPath, true));
            QVERIFY(!backend.moveWorkspaceToSharedFile(localId, oldLocalFile));
            QVERIFY(!backend.moveWorkspaceToSharedFile(localId, oldLocalFile, true));
            // Allows overwriting an existing unlinked file when overwrite=true (e.g. confirmed in save portal).
            const QString movedDest = QDir(sharedDir).filePath(QStringLiteral("moved-ws.uplink.json"));
            QFile preExisting(movedDest);
            QVERIFY(preExisting.open(QIODevice::WriteOnly));
            preExisting.write("{}");
            preExisting.close();
            QVERIFY(!backend.moveWorkspaceToSharedFile(localId, movedDest, false));
            QVERIFY(backend.moveWorkspaceToSharedFile(localId, movedDest, true));
            QVERIFY(QFile::exists(movedDest));
            QVERIFY(!QFile::exists(oldLocalFile));
            QVERIFY(backend.activeWorkspaceLinked());
            QVERIFY(!backend.activeWorkspace().value("parentFolder").toString().isEmpty());
            const QString expectedParent = QFileInfo(movedDest).absolutePath();
            const QString home = QDir::homePath();
            const QString expectedShort = (!home.isEmpty() && expectedParent.startsWith(home + QLatin1Char('/')))
                ? QStringLiteral("~") + expectedParent.mid(home.size())
                : expectedParent;
            QCOMPARE(backend.activeWorkspace().value("parentFolder").toString(), expectedShort);
            QCOMPARE(backend.activeWorkspaceId(), localId);
            QCOMPARE(backend.sidebarWidth(), 290);
            QCOMPARE(backend.inspectorWidth(), 380);
            QCOMPARE(backend.selectedConnection().value("favorite").toBool(), true);
            QCOMPARE(backend.selectedConnection().value("hasKeyringPassword").toBool(), true);
            QVERIFY(keyring.secrets.contains(movedHostId));
            QVERIFY(!backend.moveWorkspaceToSharedFile(localId, QDir(sharedDir).filePath(QStringLiteral("again.json"))));
            QFile movedJsonFile(movedDest);
            QVERIFY(movedJsonFile.open(QIODevice::ReadOnly));
            const QJsonObject movedRoot = QJsonDocument::fromJson(movedJsonFile.readAll()).object();
            QCOMPARE(movedRoot.value("workspace").toObject().value("id").toString(), localId);
            QVERIFY(!movedRoot.value("workspace").toObject().contains("sidebarWidth"));
            const QJsonObject movedHostObj = movedRoot.value("hosts").toArray().at(0).toObject();
            QVERIFY(!movedHostObj.contains("hasKeyringPassword"));
            QVERIFY(!movedHostObj.contains("favorite"));
            QVERIFY(!movedHostObj.contains("lastConnected"));
            QVERIFY(backend.unlinkWorkspace(localId));
            QVERIFY(backend.selectWorkspaceTarget(sharedWs.meta.id));

            // Reload clears conflict and picks up external-node while preserving personal favorite on host-shared-1.
            backend.reloadActiveWorkspace();
            QVERIFY(!backend.workspaceConflict());
            QCOMPARE(backend.totalCount(), 2);
            backend.setSelectedId(h.id);
            QCOMPARE(backend.selectedConnection().value("favorite").toBool(), true);

            // Unlink removes entry from state.json without touching sharedPath or keyring.
            QVERIFY(backend.unlinkWorkspace(sharedWs.meta.id));
            QVERIFY(QFile::exists(sharedPath));
            QVERIFY(keyring.secrets.contains(addedId));
        }

        // 3) Personal favorite persists across CLI --all-workspaces --favorites and missing entry stays listed.
        auto [relinkCode, relinkOut] = run({"workspaces", "link", sharedPath, "--json"});
        Q_UNUSED(relinkOut);
        QCOMPARE(relinkCode, 0);
        auto [favCode, favOut] = run({"list", "--all-workspaces", "--favorites", "--json"});
        QCOMPARE(favCode, 0);
        const QJsonArray favArr = QJsonDocument::fromJson(favOut).array();
        QCOMPARE(favArr.size(), 1);
        QCOMPARE(favArr.at(0).toObject().value("id").toString(), h.id);

        // Temporarily remove file on disk: workspaces list must still report it with missing=true.
        QVERIFY(QFile::remove(sharedPath));
        auto [missCode, missOut] = run({"workspaces", "list", "--json"});
        QCOMPARE(missCode, 0);
        bool sawMissing = false;
        for (const QJsonValue &v : QJsonDocument::fromJson(missOut).array()) {
            if (v.toObject().value("missing").toBool())
                sawMissing = true;
        }
        QVERIFY(sawMissing);

        // keyFile existence helper check.
        const QString existingKey = dir.filePath(QStringLiteral("id_test"));
        QFile kf(existingKey);
        QVERIFY(kf.open(QIODevice::WriteOnly));
        kf.write("dummy");
        kf.close();
        QVERIFY(!isKeyFileMissingLocal(existingKey));
        QVERIFY(isKeyFileMissingLocal(dir.filePath(QStringLiteral("does_not_exist"))));
    }
};

QTEST_MAIN(UplinkTests)
#include "uplink_tests.moc"
