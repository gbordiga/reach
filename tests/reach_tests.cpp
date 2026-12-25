#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "connection.h"
#include "keyring.h"
#include "theme.h"
#include "translator.h"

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

} // namespace

class ReachTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void jsonRoundTripOmitsSecrets() {
        QTemporaryDir dir;
        const QString path = dir.filePath("connections.json");
        FakeKeyring keyring;
        Backend backend(path, nullptr, &keyring);

        const QString id = backend.addConnection({
            {"name", "erp-box"},
            {"protocol", "rdp"},
            {"group", "Office"},
            {"host", "10.0.0.5"},
            {"port", 3389},
            {"username", "alice"},
            {"domain", "CORP"},
            {"favorite", true},
            {"notes", "Main ERP host"},
        }, QStringLiteral("SuperSecretValue!"));

        QVERIFY(!id.isEmpty());
        QCOMPARE(keyring.secrets.value(id), QString("SuperSecretValue!"));

        // Confirm JSON saved on disk never contains the plaintext secret.
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray raw = file.readAll();
        QVERIFY(!raw.contains("SuperSecretValue!"));

        Backend reloaded(path, nullptr, &keyring);
        QCOMPARE(reloaded.totalCount(), 1);
        QCOMPARE(reloaded.selectedConnection().value("name").toString(), QString("erp-box"));
        QCOMPARE(reloaded.selectedConnection().value("hasKeyringPassword").toBool(), true);
        QCOMPARE(reloaded.selectedConnection().value("domain").toString(), QString("CORP"));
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
        QCOMPARE(imported[0].name, QString("app-01"));
        QCOMPARE(imported[0].port, 3390);
        QCOMPARE(imported[1].name, QString("vCenter"));
        QVERIFY(imported[2].ignoreCert);
        QCOMPARE(imported[3].protocol, QString("ssh"));
        QCOMPARE(imported[3].port, 2222);

        const QString jsonOut = dir.filePath("out.json");
        QVERIFY(saveConnectionsJson(jsonOut, imported, &err));
        QFile f(jsonOut);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray saved = f.readAll();
        QVERIFY(!saved.contains("ENCRYPTEDBLOB1"));
        QVERIFY(!saved.contains("INLINEBLOB"));
        QVERIFY(!saved.contains("PlainNameSecret"));
        QVERIFY(!saved.contains("AutoFillSecret"));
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
        Connection ssh;
        ssh.name = "bastion";
        ssh.protocol = "ssh";
        ssh.host = "10.0.0.1";
        ssh.port = 2222;
        ssh.username = "ops";
        ssh.keyFile = "/home/user/.ssh/id_ed25519";
        ssh.extraArgs = "-J jump.example";
        const LaunchCommand sshCmd = buildLaunchCommand(ssh, false, fakeTools({"ssh", "omarchy-launch-tui"}));
        QVERIFY(sshCmd.isValid());
        QCOMPARE(sshCmd.program, QString("/usr/bin/omarchy-launch-tui"));
        QVERIFY(sshCmd.args.contains("-p"));
        QVERIFY(sshCmd.args.contains("2222"));
        QVERIFY(sshCmd.args.contains("-J"));
        QVERIFY(sshCmd.args.contains("ops@10.0.0.1"));

        Connection rdp;
        rdp.name = "erp";
        rdp.protocol = "rdp";
        rdp.host = "10.0.0.5";
        rdp.port = 3390;
        rdp.username = "admin";
        rdp.domain = "CORP";
        rdp.audio = true;
        rdp.fullscreen = true;
        rdp.ignoreCert = false;
        const LaunchCommand rdpCmd = buildLaunchCommand(rdp, true, fakeTools({"sdl-freerdp3"}));
        QVERIFY(rdpCmd.isValid());
        QVERIFY(rdpCmd.needsStdinPassword);
        QCOMPARE(rdpCmd.program, QString("/usr/bin/sdl-freerdp3"));
        QVERIFY(rdpCmd.args.contains("/v:10.0.0.5:3390"));
        QVERIFY(rdpCmd.args.contains("/u:admin"));
        QVERIFY(rdpCmd.args.contains("/d:CORP"));
        QVERIFY(rdpCmd.args.contains("/cert:tofu"));
        QVERIFY(rdpCmd.args.contains("/from-stdin:force"));
        QVERIFY(rdpCmd.args.contains("/sound"));
        QVERIFY(rdpCmd.args.contains("/f"));

        Connection vnc;
        vnc.protocol = "vnc";
        vnc.host = "10.0.0.9";
        vnc.port = 5901;
        const LaunchCommand vncMissing = buildLaunchCommand(vnc, false, fakeTools({}));
        QVERIFY(!vncMissing.isValid());
        QVERIFY(!vncMissing.error.isEmpty());
        const LaunchCommand vncRemmina = buildLaunchCommand(vnc, false, fakeTools({"remmina"}));
        QVERIFY(vncRemmina.isValid());
        QCOMPARE(vncRemmina.args, (QStringList{"-c", "vnc://10.0.0.9:5901"}));

        Connection vm;
        vm.protocol = "vmware";
        vm.host = "10.0.0.201";
        vm.useTls = true;
        const LaunchCommand vmCmd = buildLaunchCommand(vm, false, fakeTools({"omarchy-launch-webapp"}));
        QVERIFY(vmCmd.isValid());
        QCOMPARE(vmCmd.args, QStringList{"https://10.0.0.201/ui/"});
    }

    void launchSendsPasswordOverStdinAndUndoWorks() {
        QTemporaryDir dir;
        const QString path = dir.filePath("connections.json");
        FakeKeyring keyring;
        Backend backend(path, nullptr, &keyring);
        backend.setToolFinder(fakeTools({"sdl-freerdp3"}));

        QByteArray capturedStdin;
        LaunchCommand capturedCmd;
        backend.setLaunchRunner([&](const LaunchCommand &cmd, const QByteArray &stdinData, QString *) {
            capturedCmd = cmd;
            capturedStdin = stdinData;
            return true;
        });

        const QString id = backend.addConnection({
            {"name", "win-box"},
            {"protocol", "rdp"},
            {"host", "10.0.0.2"},
            {"username", "bob"},
        }, QStringLiteral("PipeSecret!"));

        backend.connectById(id);
        QVERIFY(capturedCmd.needsStdinPassword);
        QCOMPARE(capturedStdin, QByteArray("PipeSecret!\n"));
        QVERIFY(!capturedCmd.args.join(' ').contains("PipeSecret!"));

        backend.deleteConnection(id);
        QCOMPARE(backend.totalCount(), 0);
        QVERIFY(backend.canUndo());
        backend.undo();
        QCOMPARE(backend.totalCount(), 1);
        QVERIFY(backend.canRedo());
        backend.redo();
        QCOMPARE(backend.totalCount(), 0);
    }

    void tcpProbeDetectsLocalServer() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));

        QTemporaryDir dir;
        Backend backend(dir.filePath("connections.json"));
        backend.setProbeTimeoutMs(500);
        const QString id = backend.addConnection({
            {"name", "local-svc"},
            {"protocol", "ssh"},
            {"host", "127.0.0.1"},
            {"port", static_cast<int>(server.serverPort())},
        });

        backend.probeSelected();
        QTRY_COMPARE(backend.selectedConnection().value("probeState").toString(), QString("online"));
        QVERIFY(backend.selectedConnection().value("latencyMs").toInt() >= 0);
        QCOMPARE(backend.selectedConnection().value("id").toString(), id);
    }

    void cliWorkflowWorksHeadless() {
        QTemporaryDir dir;
        const QString cfg = dir.filePath("cli.json");
        const QString bin = QCoreApplication::applicationDirPath() + "/reach";
        QVERIFY(QFile::exists(bin));

        auto run = [&](const QStringList &args) -> QPair<int, QByteArray> {
            QProcess proc;
            proc.start(bin, args);
            proc.waitForFinished(5000);
            return {proc.exitCode(), proc.readAllStandardOutput()};
        };

        auto [helpCode, helpOut] = run({"--help"});
        QCOMPARE(helpCode, 0);
        QVERIFY(helpOut.contains("reach list"));

        auto [addCode, addOut] = run({"add", "--config", cfg, "--name", "cli-host", "--protocol", "ssh",
                                      "--host", "127.0.0.1", "--port", "22", "--user", "admin", "--json"});
        QCOMPARE(addCode, 0);
        const QJsonObject added = QJsonDocument::fromJson(addOut).object();
        const QString addedId = added.value("id").toString();
        QVERIFY(!addedId.isEmpty());

        auto [listCode, listOut] = run({"list", "--config", cfg, "--json"});
        QCOMPARE(listCode, 0);
        QCOMPARE(QJsonDocument::fromJson(listOut).array().size(), 1);

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        auto [add2Code, add2Out] = run({"add", "--config", cfg, "--name", "up-host", "--protocol", "ssh",
                                        "--host", "127.0.0.1", "--port", QString::number(server.serverPort()), "--json"});
        QCOMPARE(add2Code, 0);
        const QString upId = QJsonDocument::fromJson(add2Out).object().value("id").toString();

        auto [checkCode, checkOut] = run({"check", upId, "--config", cfg, "--json"});
        QCOMPARE(checkCode, 0);
        QVERIFY(QJsonDocument::fromJson(checkOut).array().first().toObject().value("online").toBool());

        auto [rmCode, _rmOut] = run({"remove", addedId, "--config", cfg, "--json"});
        QCOMPARE(rmCode, 0);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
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
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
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
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.path() + "/connections.json", nullptr, nullptr, &translator);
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

        auto *connectBtn = item(window->contentItem(), "connectButton");
        QVERIFY(connectBtn);
        QCOMPARE(connectBtn->property("contentItem").value<QQuickItem *>()->property("color").value<QColor>(),
                 theme.accentForeground());

        // Space launches selected connection.
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(launched, 1);

        // Help overlay opens and closes with Escape.
        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        // New connection dialog opens with N and closes with Escape.
        auto *dialog = window->findChild<QObject *>("connectionDialog");
        QTest::keyClick(window, 'n');
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());

        // Protocol filter key '2' filters to SSH only.
        QTest::keyClick(window, '2');
        QCOMPARE(backend.protocolFilter(), QString("ssh"));
        QCOMPARE(backend.filteredCount(), 2);
        QTest::keyClick(window, '1');
        QCOMPARE(backend.protocolFilter(), QString("all"));

        // Favorite toggle and undo.
        const bool wasFav = backend.selectedConnection().value("favorite").toBool();
        QTest::keyClick(window, 'f');
        QCOMPARE(backend.selectedConnection().value("favorite").toBool(), !wasFav);
        QTest::keyClick(window, 'z', Qt::ControlModifier);
        QCOMPARE(backend.selectedConnection().value("favorite").toBool(), wasFav);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(ReachTests)
#include "reach_tests.moc"
