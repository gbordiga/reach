#include "cli_commands.h"
#include "tcp_probe.h"

#include <functional>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

namespace cli {

namespace {

struct CheckTarget {
    Connection conn;
    QString workspaceId;
    QString workspaceSlug;
    QString workspaceName;
};

QList<TcpProbeResult> probeTargets(const QList<CheckTarget> &targets, int timeoutMs) {
    QList<TcpProbeResult> results(targets.size(), {TcpProbeResult::Outcome::InvalidEndpoint, -1, {}});
    if (!targets.isEmpty()) {
        QEventLoop loop;
        int next = 0;
        int remaining = targets.size();
        const std::function<void(int)> start = [&](int i) {
            const Connection &conn = targets[i].conn;
            startTcpProbe(&loop, conn.probeHost(), conn.effectivePort(), timeoutMs,
                [&, i](const TcpProbeResult &result) {
                    results[i] = result;
                    if (--remaining == 0)
                        loop.quit();
                    else if (next < targets.size())
                        start(next++);
                });
        };
        while (next < qMin<qsizetype>(targets.size(), kMaxConcurrentTcpProbes))
            start(next++);
        loop.exec();
    }
    return results;
}

QString probeReason(const Connection &conn, const TcpProbeResult &result) {
    using Outcome = TcpProbeResult::Outcome;
    switch (result.outcome) {
    case Outcome::Online: return {};
    case Outcome::InvalidEndpoint: return QStringLiteral("Invalid host or port");
    case Outcome::TimedOut:
        return QStringLiteral("Timed out reaching %1:%2").arg(conn.probeHost()).arg(conn.effectivePort());
    case Outcome::HostNotFound:
        return QStringLiteral("Could not resolve host \"%1\"").arg(conn.probeHost());
    case Outcome::Refused:
        return QStringLiteral("Connection refused on port %1").arg(conn.effectivePort());
    case Outcome::SocketError:
        return result.detail;
    }
    return {};
}

} // namespace

int runCheck(const Arguments &args, const Context &context) {
    const bool jsonOut = args.json();
    const bool allWorkspaces = args.has(QStringLiteral("--all-workspaces"));
    const bool favoritesOnly = args.has(QStringLiteral("--favorites"));
    bool validTimeout = false;
    const int timeoutMs = args.value(QStringLiteral("--timeout"), QStringLiteral("1500")).toInt(&validTimeout);
    if (!validTimeout || timeoutMs <= 0) {
        writeErr(QStringLiteral("Invalid timeout (expected a positive number of milliseconds)."));
        return 1;
    }
    const QString filterId = args.positionals.isEmpty() ? QString() : args.positionals.first();

    QList<CheckTarget> targets;
    bool exactIdExists = false;
    auto collect = [&](const WorkspaceData &source, const QString &wsSlug) {
        for (const Connection &c : source.hosts) {
            if (!filterId.isEmpty() && c.id == filterId)
                exactIdExists = true;
            if (favoritesOnly && !c.favorite)
                continue;
            if (!filterId.isEmpty() && c.id != filterId && !c.id.startsWith(filterId))
                continue;
            targets.append({c, source.meta.id, wsSlug, source.meta.name});
        }
    };

    if (allWorkspaces) {
        for (const DiscoveredWorkspace &entry : loadAllCliWorkspaces(defaultWorkspacesDir(), context.appState)) {
            if (!entry.ws.missing)
                collect(entry.ws, entry.slug);
        }
    } else {
        WorkspaceData ws;
        QString err;
        if (!loadCliWorkspace(args, context, ws, err)) {
            writeErr(err);
            return 1;
        }
        collect(ws, QFileInfo(ws.filePath).completeBaseName());
    }

    if (exactIdExists)
        targets.removeIf([&](const CheckTarget &target) { return target.conn.id != filterId; });

    if (!filterId.isEmpty() && targets.isEmpty()) {
        writeErr(QStringLiteral("Connection not found: %1").arg(filterId));
        return 1;
    }

    const auto checkResults = probeTargets(targets, timeoutMs);
    QJsonArray results;
    QStringList lines;
    bool allOnline = true;
    for (int i = 0; i < targets.size(); ++i) {
        const CheckTarget &t = targets[i];
        const TcpProbeResult &r = checkResults[i];
        const QString reason = probeReason(t.conn, r);
        if (!r.online())
            allOnline = false;
        QJsonObject obj{
            {QStringLiteral("id"), t.conn.id},
            {QStringLiteral("name"), t.conn.name},
            {QStringLiteral("host"), t.conn.probeHost()},
            {QStringLiteral("port"), t.conn.effectivePort()},
            {QStringLiteral("online"), r.online()},
            {QStringLiteral("latencyMs"), r.latencyMs},
            {QStringLiteral("reason"), reason},
        };
        if (allWorkspaces) {
            obj.insert(QStringLiteral("workspaceId"), t.workspaceId);
            obj.insert(QStringLiteral("workspaceSlug"), t.workspaceSlug);
            obj.insert(QStringLiteral("workspaceName"), t.workspaceName);
        }
        results.append(obj);
        lines << QStringLiteral("%1  %2:%3  %4")
                     .arg(r.online() ? QStringLiteral("ONLINE ") : QStringLiteral("OFFLINE"),
                          t.conn.probeHost())
                     .arg(t.conn.effectivePort())
                     .arg(r.online() ? QStringLiteral("%1 ms").arg(r.latencyMs) : reason);
    }

    if (jsonOut)
        writeOut(QString::fromUtf8(QJsonDocument(results).toJson(QJsonDocument::Compact)));
    else if (!lines.isEmpty())
        writeOut(lines.join(QLatin1Char('\n')));
    return allOnline ? 0 : 1;
}

} // namespace cli
