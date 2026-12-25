#include "cli.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTcpSocket>
#include <QTextStream>
#include <QTimer>

#include "connection.h"

namespace {

QString takeOption(QStringList &args, const QString &name) {
    const int idx = args.indexOf(name);
    if (idx < 0 || idx + 1 >= args.size())
        return {};
    const QString value = args.at(idx + 1);
    args.removeAt(idx + 1);
    args.removeAt(idx);
    return value;
}

bool takeFlag(QStringList &args, const QString &name) {
    const int idx = args.indexOf(name);
    if (idx < 0)
        return false;
    args.removeAt(idx);
    return true;
}

void writeOut(const QString &text) {
    QTextStream out(stdout);
    out << text << '\n';
    out.flush();
}

void writeErr(const QString &text) {
    QTextStream err(stderr);
    err << text << '\n';
    err.flush();
}

QString helpText() {
    return QStringLiteral(
        "Usage:\n"
        "  reach [open] [--demo]\n"
        "  reach list [--config <file>] [--protocol <ssh|rdp|vnc|web|vmware>] [--group <name>] [--search <text>] [--json]\n"
        "  reach add --name <name> --protocol <proto> --host <host> [--port <n>] [--user <user>] [--domain <d>] [--group <g>] [--config <file>] [--json]\n"
        "  reach remove <id> [--config <file>] [--json]\n"
        "  reach import <file.rtsz|.json> [--config <file>] [--json]\n"
        "  reach export <file.json> [--config <file>] [--json]\n"
        "  reach check [<id>] [--timeout <ms>] [--config <file>] [--json]\n"
        "  reach --help | --version\n");
}

bool probeTcpBlocking(const QString &host, int port, int timeoutMs, int *latencyMs) {
    QTcpSocket socket;
    QEventLoop loop;
    QTimer timer;
    QElapsedTimer elapsed;
    bool online = false;

    timer.setSingleShot(true);
    QObject::connect(&socket, &QTcpSocket::connected, &loop, [&]() {
        online = true;
        loop.quit();
    });
    QObject::connect(&socket, &QTcpSocket::errorOccurred, &loop, [&](QAbstractSocket::SocketError) {
        loop.quit();
    });
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() { loop.quit(); });

    elapsed.start();
    timer.start(timeoutMs);
    socket.connectToHost(host, static_cast<quint16>(port));
    loop.exec();
    if (latencyMs)
        *latencyMs = online ? static_cast<int>(elapsed.elapsed()) : -1;
    socket.abort();
    return online;
}

} // namespace

bool isCliInvocation(const QStringList &args) {
    if (args.size() < 2)
        return false;
    const QString cmd = args.at(1);
    static const QSet<QString> cliCommands{
        QStringLiteral("-h"),
        QStringLiteral("--help"),
        QStringLiteral("-v"),
        QStringLiteral("--version"),
        QStringLiteral("list"),
        QStringLiteral("add"),
        QStringLiteral("remove"),
        QStringLiteral("import"),
        QStringLiteral("export"),
        QStringLiteral("check"),
    };
    return cliCommands.contains(cmd);
}

int runCli(const QStringList &rawArgs) {
    QStringList args = rawArgs.mid(1);
    if (args.isEmpty())
        return 0;

    const QString cmd = args.takeFirst();
    if (cmd == QStringLiteral("-h") || cmd == QStringLiteral("--help")) {
        writeOut(helpText().trimmed());
        return 0;
    }
    if (cmd == QStringLiteral("-v") || cmd == QStringLiteral("--version")) {
        writeOut(QStringLiteral("reach 0.1.0"));
        return 0;
    }

    const bool jsonOut = takeFlag(args, QStringLiteral("--json"));
    const QString configArg = takeOption(args, QStringLiteral("--config"));
    const QString configPath = configArg.isEmpty() ? defaultConfigPath() : configArg;

    QList<Connection> connections;
    QString err;
    if (!loadConnectionsJson(configPath, &connections, &err)) {
        writeErr(err);
        return 1;
    }

    if (cmd == QStringLiteral("list")) {
        const QString proto = takeOption(args, QStringLiteral("--protocol")).toLower();
        const QString group = takeOption(args, QStringLiteral("--group"));
        const QString search = takeOption(args, QStringLiteral("--search"));

        QJsonArray arr;
        QStringList lines;
        for (const Connection &c : connections) {
            if (!proto.isEmpty() && c.protocol != proto)
                continue;
            if (!group.isEmpty() && c.group != group)
                continue;
            if (!search.isEmpty() && !c.matchesSearch(search))
                continue;
            arr.append(c.toJson());
            lines << QStringLiteral("%1  [%2]  %3  (%4)")
                         .arg(c.id.left(8), c.protocol.toUpper(), c.name, c.displayTarget());
        }
        if (jsonOut)
            writeOut(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
        else if (!lines.isEmpty())
            writeOut(lines.join(QLatin1Char('\n')));
        return 0;
    }

    if (cmd == QStringLiteral("add")) {
        Connection c;
        c.id = Connection::newId();
        c.name = takeOption(args, QStringLiteral("--name")).trimmed();
        c.protocol = takeOption(args, QStringLiteral("--protocol")).toLower();
        c.host = takeOption(args, QStringLiteral("--host")).trimmed();
        c.group = takeOption(args, QStringLiteral("--group")).trimmed();
        c.username = takeOption(args, QStringLiteral("--user")).trimmed();
        c.domain = takeOption(args, QStringLiteral("--domain")).trimmed();
        const QString portStr = takeOption(args, QStringLiteral("--port"));
        if (!Connection::isValidProtocol(c.protocol)) {
            writeErr(QStringLiteral("Invalid protocol (expected ssh, rdp, vnc, web, or vmware)."));
            return 1;
        }
        if (c.probeHost().isEmpty()) {
            writeErr(QStringLiteral("Host is required (--host)."));
            return 1;
        }
        if (c.name.isEmpty())
            c.name = c.probeHost();
        const int port = portStr.toInt();
        c.port = (port > 0 && port <= 65535) ? port : Connection::defaultPort(c.protocol, c.useTls);

        connections.append(c);
        if (!saveConnectionsJson(configPath, connections, &err)) {
            writeErr(err);
            return 1;
        }
        if (jsonOut)
            writeOut(QString::fromUtf8(QJsonDocument(c.toJson()).toJson(QJsonDocument::Compact)));
        else
            writeOut(QStringLiteral("Added %1 (%2)").arg(c.name, c.id));
        return 0;
    }

    if (cmd == QStringLiteral("remove")) {
        if (args.isEmpty()) {
            writeErr(QStringLiteral("Missing connection id."));
            return 1;
        }
        const QString target = args.first();
        int match = -1;
        for (int i = 0; i < connections.size(); ++i) {
            if (connections[i].id == target || connections[i].id.startsWith(target)) {
                match = i;
                break;
            }
        }
        if (match < 0) {
            writeErr(QStringLiteral("Connection not found: %1").arg(target));
            return 1;
        }
        const Connection removed = connections.takeAt(match);
        if (!saveConnectionsJson(configPath, connections, &err)) {
            writeErr(err);
            return 1;
        }
        if (jsonOut)
            writeOut(QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("removed"), removed.id}}).toJson(QJsonDocument::Compact)));
        else
            writeOut(QStringLiteral("Removed %1").arg(removed.name));
        return 0;
    }

    if (cmd == QStringLiteral("import")) {
        if (args.isEmpty()) {
            writeErr(QStringLiteral("Missing file path."));
            return 1;
        }
        QList<Connection> imported;
        ImportStats stats;
        if (!importConnectionsFile(args.first(), &imported, &stats, &err)) {
            writeErr(err);
            return 1;
        }
        connections.append(imported);
        if (!saveConnectionsJson(configPath, connections, &err)) {
            writeErr(err);
            return 1;
        }
        if (jsonOut) {
            const QJsonObject obj{
                {QStringLiteral("imported"), stats.imported},
                {QStringLiteral("skippedCredentials"), stats.skippedCredentials},
                {QStringLiteral("skippedInlineSecrets"), stats.skippedInlineSecrets},
                {QStringLiteral("skippedAutofillSecrets"), stats.skippedAutofillSecrets},
                {QStringLiteral("skippedNameSecrets"), stats.skippedNameSecrets},
                {QStringLiteral("totalSkippedSecrets"), stats.totalSkippedSecrets()},
            };
            writeOut(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
        } else {
            writeOut(QStringLiteral("Imported %1 connections (skipped %2 secrets)")
                         .arg(stats.imported)
                         .arg(stats.totalSkippedSecrets()));
        }
        return 0;
    }

    if (cmd == QStringLiteral("export")) {
        if (args.isEmpty()) {
            writeErr(QStringLiteral("Missing destination path."));
            return 1;
        }
        if (!saveConnectionsJson(args.first(), connections, &err)) {
            writeErr(err);
            return 1;
        }
        if (jsonOut) {
            const QJsonObject obj{{QStringLiteral("exported"), connections.size()},
                                  {QStringLiteral("path"), args.first()}};
            writeOut(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
        } else {
            writeOut(QStringLiteral("Exported %1 connections to %2").arg(connections.size()).arg(args.first()));
        }
        return 0;
    }

    if (cmd == QStringLiteral("check")) {
        const QString timeoutStr = takeOption(args, QStringLiteral("--timeout"));
        const int timeoutMs = timeoutStr.toInt() > 0 ? timeoutStr.toInt() : 1500;
        const QString filterId = args.isEmpty() ? QString() : args.first();

        QJsonArray results;
        QStringList lines;
        bool allOnline = true;
        int checked = 0;

        for (const Connection &c : connections) {
            if (!filterId.isEmpty() && c.id != filterId && !c.id.startsWith(filterId))
                continue;
            ++checked;
            int ms = -1;
            const bool online = probeTcpBlocking(c.probeHost(), c.effectivePort(), timeoutMs, &ms);
            if (!online)
                allOnline = false;
            results.append(QJsonObject{
                {QStringLiteral("id"), c.id},
                {QStringLiteral("name"), c.name},
                {QStringLiteral("host"), c.probeHost()},
                {QStringLiteral("port"), c.effectivePort()},
                {QStringLiteral("online"), online},
                {QStringLiteral("latencyMs"), ms},
            });
            lines << QStringLiteral("%1  %2:%3  %4")
                         .arg(online ? QStringLiteral("ONLINE ") : QStringLiteral("OFFLINE"),
                              c.probeHost())
                         .arg(c.effectivePort())
                         .arg(online ? QStringLiteral("%1 ms").arg(ms) : QString());
        }

        if (!filterId.isEmpty() && checked == 0) {
            writeErr(QStringLiteral("Connection not found: %1").arg(filterId));
            return 1;
        }
        if (jsonOut)
            writeOut(QString::fromUtf8(QJsonDocument(results).toJson(QJsonDocument::Compact)));
        else if (!lines.isEmpty())
            writeOut(lines.join(QLatin1Char('\n')));
        return allOnline ? 0 : 1;
    }

    writeErr(QStringLiteral("Unknown command: %1").arg(cmd));
    return 1;
}
