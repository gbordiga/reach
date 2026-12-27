#include "cli.h"

#include <algorithm>
#include <memory>

#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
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
        "  uplink [open] [--demo] [--workspace <name>] [--connect <id>] [<file>]\n"
        "  uplink workspaces list|create|remove|link|unlink [--color <c>] [--read-only] [--json]\n"
        "  uplink credentials list|add|remove [--workspace <name>] [--config <file>] [--json]\n"
        "  uplink list [--workspace <name> | --all-workspaces] [--config <file>] [--favorites] [--protocol <ssh|rdp|vnc|web>] [--type <type>] [--group <name>] [--search <text>] [--json]\n"
        "  uplink add --name <name> --protocol <proto> --host <host> [--port <n>] [--user <user>] [--domain <d>] [--group <g>] [--credential <id>] [--type <auto|type>] [--key <file>] [--extra-args <args>] [--notes <text>] [--favorite] [--ignore-cert] [--no-tls] [--workspace <name>] [--config <file>] [--json]\n"
        "  uplink remove <id> [--workspace <name>] [--config <file>] [--json]\n"
        "  uplink import <file> [--format <auto|json|ssh|rtsz>] [--workspace <name>] [--config <file>] [--json]\n"
        "  uplink export <file> [--format <json|ssh>] [--workspace <name>] [--config <file>] [--json]\n"
        "  uplink check [<id>] [--timeout <ms>] [--workspace <name> | --all-workspaces] [--favorites] [--config <file>] [--json]\n"
        "  uplink --help | --version\n");
}

void clearKeyringSecretBestEffort(const QString &id) {
    if (id.isEmpty())
        return;
    const QString tool = QStandardPaths::findExecutable(QStringLiteral("secret-tool"));
    if (tool.isEmpty())
        return;
    QProcess proc;
    proc.start(tool, {QStringLiteral("clear"),
                      QStringLiteral("app"), QStringLiteral("uplink"),
                      QStringLiteral("id"), id});
    proc.waitForFinished(3000);
}

struct CliWorkspaceEntry {
    QString slug;
    WorkspaceData ws;
};

QList<CliWorkspaceEntry> loadAllCliWorkspaces(const QString &wsDir, const AppState &state) {
    QList<CliWorkspaceEntry> loaded;
    QSet<QString> seenPaths;

    for (const QFileInfo &fi : QDir(wsDir).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        WorkspaceData ws;
        if (!loadWorkspaceFile(fi.filePath(), &ws, nullptr))
            continue;
        ws.linked = false;
        const bool hasSaved = state.workspaceStates.contains(ws.meta.id);
        applyLocalWorkspaceState(ws, state.workspaceStates.value(ws.meta.id), hasSaved, true);
        seenPaths.insert(canonicalWorkspacePath(fi.filePath()));
        loaded.append({fi.completeBaseName(), ws});
    }

    for (const LinkedWorkspaceEntry &le : state.linkedWorkspaces) {
        const QString canon = canonicalWorkspacePath(le.path);
        if (seenPaths.contains(canon))
            continue;
        seenPaths.insert(canon);
        const QFileInfo fi(le.path);
        WorkspaceData ws;
        ws.linked = true;
        ws.configuredReadOnly = le.readOnly;
        ws.filePath = le.path;
        if (!fi.exists()) {
            ws.missing = true;
            ws.readOnly = true;
            ws.meta.id = QStringLiteral("missing:") + canon;
            ws.meta.name = fi.completeBaseName().isEmpty() ? le.path : fi.completeBaseName();
            loaded.append({fi.completeBaseName(), ws});
            continue;
        }
        if (!loadWorkspaceFile(le.path, &ws, nullptr)) {
            ws.missing = true;
            ws.readOnly = true;
            ws.meta.id = QStringLiteral("invalid:") + canon;
            ws.meta.name = fi.completeBaseName().isEmpty() ? le.path : fi.completeBaseName();
            loaded.append({fi.completeBaseName(), ws});
            continue;
        }
        ws.linked = true;
        ws.configuredReadOnly = le.readOnly;
        ws.readOnly = le.readOnly || isPathReadOnly(le.path);
        const bool hasSaved = state.workspaceStates.contains(ws.meta.id);
        applyLocalWorkspaceState(ws, state.workspaceStates.value(ws.meta.id), hasSaved, false);
        loaded.append({fi.completeBaseName(), ws});
    }

    std::sort(loaded.begin(), loaded.end(), [](const CliWorkspaceEntry &a, const CliWorkspaceEntry &b) {
        return a.ws.meta.name.compare(b.ws.meta.name, Qt::CaseInsensitive) < 0;
    });
    return loaded;
}

bool saveCliWorkspace(const QString &targetPath, const WorkspaceData &ws, bool standaloneConfig,
                      AppState &state, const QString &statePath, QString *error) {
    if (ws.missing) {
        if (error)
            *error = QStringLiteral("Workspace file is missing: %1").arg(targetPath);
        return false;
    }
    if (ws.readOnly) {
        if (error)
            *error = QStringLiteral("Workspace is read-only: %1").arg(ws.meta.name);
        return false;
    }
    if (!standaloneConfig) {
        LocalWorkspaceState ls = state.workspaceStates.value(ws.meta.id);
        captureLocalWorkspaceState(ws, ls);
        state.workspaceStates.insert(ws.meta.id, ls);
        saveAppState(statePath, state);
    }
    SaveWorkspaceOptions opts;
    opts.omitKeyringFlags = ws.linked;
    opts.omitLocalFields = !standaloneConfig;
    return saveWorkspaceFile(targetPath, ws, error, opts);
}

QString resolveTargetPath(const QString &configArg, const QString &workspaceArg,
                          const AppState &state, bool *outLinked = nullptr,
                          bool *outConfiguredReadOnly = nullptr) {
    if (outLinked) *outLinked = false;
    if (outConfiguredReadOnly) *outConfiguredReadOnly = false;
    if (!configArg.isEmpty())
        return configArg;
    const QString wsDir = defaultWorkspacesDir();
    if (!workspaceArg.isEmpty()) {
        const QString localPath = workspaceSlugPath(wsDir, workspaceArg);
        if (QFile::exists(localPath))
            return localPath;
        const QString needleCanon = canonicalWorkspacePath(workspaceArg);
        const QString needleSlug = WorkspaceMeta::sanitizeSlug(workspaceArg);
        for (const LinkedWorkspaceEntry &le : state.linkedWorkspaces) {
            const QFileInfo fi(le.path);
            if (canonicalWorkspacePath(le.path) == needleCanon
                || WorkspaceMeta::sanitizeSlug(fi.completeBaseName()) == needleSlug) {
                if (outLinked) *outLinked = true;
                if (outConfiguredReadOnly) *outConfiguredReadOnly = le.readOnly;
                return le.path;
            }
            WorkspaceData probe;
            if (fi.exists() && loadWorkspaceFile(le.path, &probe, nullptr)) {
                if (probe.meta.id == workspaceArg
                    || probe.meta.name.compare(workspaceArg, Qt::CaseInsensitive) == 0
                    || WorkspaceMeta::sanitizeSlug(probe.meta.name) == needleSlug) {
                    if (outLinked) *outLinked = true;
                    if (outConfiguredReadOnly) *outConfiguredReadOnly = le.readOnly;
                    return le.path;
                }
            }
        }
        return localPath;
    }
    const QDir dir(wsDir);
    const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    if (!files.isEmpty())
        return files.first().filePath();
    if (!state.linkedWorkspaces.isEmpty()) {
        if (outLinked) *outLinked = true;
        if (outConfiguredReadOnly) *outConfiguredReadOnly = state.linkedWorkspaces.first().readOnly;
        return state.linkedWorkspaces.first().path;
    }
    return workspaceSlugPath(wsDir, QStringLiteral("personal"));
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
        QStringLiteral("workspaces"),
        QStringLiteral("credentials"),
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
        writeOut(QStringLiteral("uplink %1").arg(QStringLiteral(UPLINK_VERSION)));
        return 0;
    }

    const bool jsonOut = takeFlag(args, QStringLiteral("--json"));
    const QString configArg = takeOption(args, QStringLiteral("--config"));
    const QString workspaceArg = takeOption(args, QStringLiteral("--workspace"));

    const QString statePath = defaultStatePath();
    AppState appState;
    loadAppState(statePath, &appState);

    if (cmd == QStringLiteral("workspaces")) {
        const QString sub = args.isEmpty() ? QStringLiteral("list") : args.takeFirst();
        const QString wsDir = defaultWorkspacesDir();
        QDir().mkpath(wsDir);

        if (sub == QStringLiteral("list")) {
            QJsonArray arr;
            QStringList lines;
            const QList<CliWorkspaceEntry> all = loadAllCliWorkspaces(wsDir, appState);
            for (const CliWorkspaceEntry &entry : all) {
                const WorkspaceData &ws = entry.ws;
                QJsonObject o = ws.meta.toJson({true, true});
                o.insert(QStringLiteral("hosts"), ws.hosts.size());
                o.insert(QStringLiteral("credentials"), ws.credentials.size());
                o.insert(QStringLiteral("path"), ws.filePath);
                o.insert(QStringLiteral("linked"), ws.linked);
                o.insert(QStringLiteral("readOnly"), ws.readOnly);
                o.insert(QStringLiteral("missing"), ws.missing);
                arr.append(o);
                QStringList tags;
                if (ws.linked) tags << QStringLiteral("linked");
                if (ws.readOnly) tags << QStringLiteral("ro");
                if (ws.missing) tags << QStringLiteral("missing");
                const QString tagStr = tags.isEmpty() ? QString() : QStringLiteral(" [%1]").arg(tags.join(QLatin1Char(',')));
                lines << QStringLiteral("%1  %2%3  (%4 hosts, %5 creds)")
                             .arg(entry.slug, ws.meta.name, tagStr)
                             .arg(ws.hosts.size())
                             .arg(ws.credentials.size());
            }
            if (jsonOut)
                writeOut(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
            else if (!lines.isEmpty())
                writeOut(lines.join(QLatin1Char('\n')));
            return 0;
        }
        if (sub == QStringLiteral("link")) {
            const bool readOnly = takeFlag(args, QStringLiteral("--read-only"));
            if (args.isEmpty()) {
                writeErr(QStringLiteral("Missing workspace file path."));
                return 1;
            }
            const QString filePath = expandUserPath(args.first());
            const QFileInfo fi(filePath);
            if (!fi.exists() || !fi.isFile()) {
                writeErr(QStringLiteral("Workspace file not found: %1").arg(filePath));
                return 1;
            }
            WorkspaceData ws;
            QString err;
            if (!loadWorkspaceFile(filePath, &ws, &err)) {
                writeErr(err);
                return 1;
            }
            const QString canon = canonicalWorkspacePath(filePath);
            const QString wsDirCanon = canonicalWorkspacePath(wsDir);
            if (canon.startsWith(wsDirCanon + QLatin1Char('/'))) {
                writeErr(QStringLiteral("File is already inside the local workspaces directory: %1").arg(filePath));
                return 1;
            }
            for (const LinkedWorkspaceEntry &le : appState.linkedWorkspaces) {
                if (canonicalWorkspacePath(le.path) == canon) {
                    writeErr(QStringLiteral("Workspace already linked: %1").arg(filePath));
                    return 1;
                }
            }
            for (const CliWorkspaceEntry &existing : loadAllCliWorkspaces(wsDir, appState)) {
                if (!existing.ws.missing && existing.ws.meta.id == ws.meta.id) {
                    writeErr(QStringLiteral("A workspace with id '%1' already exists (%2).").arg(ws.meta.id, existing.ws.meta.name));
                    return 1;
                }
            }
            const bool effRo = readOnly || isPathReadOnly(filePath);
            appState.linkedWorkspaces.append(LinkedWorkspaceEntry{fi.absoluteFilePath(), readOnly});
            saveAppState(statePath, appState);
            if (jsonOut) {
                QJsonObject o = ws.meta.toJson({true, true});
                o.insert(QStringLiteral("path"), fi.absoluteFilePath());
                o.insert(QStringLiteral("linked"), true);
                o.insert(QStringLiteral("readOnly"), effRo);
                o.insert(QStringLiteral("hosts"), ws.hosts.size());
                o.insert(QStringLiteral("credentials"), ws.credentials.size());
                writeOut(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
            } else {
                writeOut(QStringLiteral("Linked workspace %1 (%2)").arg(ws.meta.name, fi.absoluteFilePath()));
            }
            return 0;
        }
        if (sub == QStringLiteral("unlink")) {
            if (args.isEmpty()) {
                writeErr(QStringLiteral("Missing workspace name, id, or path."));
                return 1;
            }
            const QString needle = args.first();
            const QString needleCanon = canonicalWorkspacePath(needle);
            const QString needleSlug = WorkspaceMeta::sanitizeSlug(needle);
            int match = -1;
            for (int i = 0; i < appState.linkedWorkspaces.size(); ++i) {
                const QString &p = appState.linkedWorkspaces[i].path;
                const QFileInfo fi(p);
                if (canonicalWorkspacePath(p) == needleCanon
                    || WorkspaceMeta::sanitizeSlug(fi.completeBaseName()) == needleSlug) {
                    match = i;
                    break;
                }
                WorkspaceData probe;
                if (fi.exists() && loadWorkspaceFile(p, &probe, nullptr)) {
                    if (probe.meta.id == needle
                        || probe.meta.name.compare(needle, Qt::CaseInsensitive) == 0
                        || WorkspaceMeta::sanitizeSlug(probe.meta.name) == needleSlug) {
                        match = i;
                        break;
                    }
                }
            }
            if (match < 0) {
                writeErr(QStringLiteral("Linked workspace not found: %1").arg(needle));
                return 1;
            }
            const LinkedWorkspaceEntry removed = appState.linkedWorkspaces.takeAt(match);
            saveAppState(statePath, appState);
            if (jsonOut)
                writeOut(QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("unlinked"), removed.path}}).toJson(QJsonDocument::Compact)));
            else
                writeOut(QStringLiteral("Unlinked workspace %1").arg(removed.path));
            return 0;
        }
        if (sub == QStringLiteral("create")) {
            const QString color = takeOption(args, QStringLiteral("--color")).toLower();
            if (args.isEmpty()) {
                writeErr(QStringLiteral("Missing workspace name."));
                return 1;
            }
            const QString name = args.first().trimmed();
            if (name.isEmpty()) {
                writeErr(QStringLiteral("Missing workspace name."));
                return 1;
            }
            const QString path = workspaceSlugPath(wsDir, name);
            if (QFile::exists(path)) {
                writeErr(QStringLiteral("Workspace already exists: %1").arg(name));
                return 1;
            }
            WorkspaceData ws;
            ws.meta.id = Connection::newId();
            ws.meta.name = name;
            ws.meta.color = WorkspaceMeta::colors().contains(color) ? color : QStringLiteral("blue");
            QString err;
            if (!saveCliWorkspace(path, ws, false, appState, statePath, &err)) {
                writeErr(err);
                return 1;
            }
            if (jsonOut) {
                QJsonObject o = ws.meta.toJson({true, true});
                o.insert(QStringLiteral("path"), path);
                writeOut(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
            } else {
                writeOut(QStringLiteral("Created workspace %1 (%2)").arg(name, path));
            }
            return 0;
        }
        if (sub == QStringLiteral("remove")) {
            if (args.isEmpty()) {
                writeErr(QStringLiteral("Missing workspace name or slug."));
                return 1;
            }
            const QString needle = args.first();
            const QString needleCanon = canonicalWorkspacePath(needle);
            const QString needleSlug = WorkspaceMeta::sanitizeSlug(needle);
            for (const LinkedWorkspaceEntry &le : appState.linkedWorkspaces) {
                const QFileInfo fi(le.path);
                if (canonicalWorkspacePath(le.path) == needleCanon
                    || WorkspaceMeta::sanitizeSlug(fi.completeBaseName()) == needleSlug) {
                    writeErr(QStringLiteral("Workspace is linked; use 'uplink workspaces unlink %1' instead.").arg(needle));
                    return 1;
                }
                WorkspaceData probe;
                if (fi.exists() && loadWorkspaceFile(le.path, &probe, nullptr)) {
                    if (probe.meta.id == needle
                        || probe.meta.name.compare(needle, Qt::CaseInsensitive) == 0
                        || WorkspaceMeta::sanitizeSlug(probe.meta.name) == needleSlug) {
                        writeErr(QStringLiteral("Workspace is linked; use 'uplink workspaces unlink %1' instead.").arg(needle));
                        return 1;
                    }
                }
            }
            const QString path = workspaceSlugPath(wsDir, needle);
            if (!QFile::exists(path)) {
                writeErr(QStringLiteral("Workspace not found: %1").arg(needle));
                return 1;
            }
            WorkspaceData doomed;
            if (loadWorkspaceFile(path, &doomed, nullptr)) {
                for (const Credential &c : doomed.credentials) {
                    if (c.hasKeyringPassword)
                        clearKeyringSecretBestEffort(c.id);
                }
                for (const Connection &h : doomed.hosts) {
                    if (h.hasKeyringPassword)
                        clearKeyringSecretBestEffort(h.id);
                }
                appState.workspaceStates.remove(doomed.meta.id);
                saveAppState(statePath, appState);
            }
            if (!QFile::remove(path)) {
                writeErr(QStringLiteral("Could not remove workspace: %1").arg(needle));
                return 1;
            }
            if (jsonOut)
                writeOut(QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("removed"), needle}}).toJson(QJsonDocument::Compact)));
            else
                writeOut(QStringLiteral("Removed workspace %1").arg(needle));
            return 0;
        }
        writeErr(QStringLiteral("Unknown workspaces subcommand: %1").arg(sub));
        return 1;
    }

    if (cmd == QStringLiteral("list")) {
        const bool allWorkspaces = takeFlag(args, QStringLiteral("--all-workspaces"));
        const bool favoritesOnly = takeFlag(args, QStringLiteral("--favorites"));
        const QString proto = takeOption(args, QStringLiteral("--protocol")).toLower();
        const QString typeFilter = takeOption(args, QStringLiteral("--type")).trimmed().toLower();
        const QString group = takeOption(args, QStringLiteral("--group"));
        const QString search = takeOption(args, QStringLiteral("--search"));

        QJsonArray arr;
        QStringList lines;
        auto appendWorkspaceHosts = [&](const WorkspaceData &source, const QString &wsSlug) {
            for (const Connection &c : source.hosts) {
                if (favoritesOnly && !c.favorite)
                    continue;
                if (!proto.isEmpty() && c.protocol != proto)
                    continue;
                if (!typeFilter.isEmpty() && typeFilter != QStringLiteral("all")
                    && source.resolveDeviceType(c) != typeFilter)
                    continue;
                if (!group.isEmpty() && c.group != group && !c.group.startsWith(group + QStringLiteral(" / ")))
                    continue;
                const ResolvedCredential r = source.resolveCredential(c);
                if (!search.isEmpty() && !c.matchesSearch(search, r.credentialName + QLatin1Char(' ') + r.username))
                    continue;
                QJsonObject obj = c.toJson();
                const QString displayTarget = c.displayTarget(r.username, r.domain);
                if (allWorkspaces) {
                    obj.insert(QStringLiteral("displayTarget"), displayTarget);
                    obj.insert(QStringLiteral("workspaceId"), source.meta.id);
                    obj.insert(QStringLiteral("workspaceSlug"), wsSlug);
                    obj.insert(QStringLiteral("workspaceName"), source.meta.name);
                    obj.insert(QStringLiteral("workspaceColor"), source.meta.color);
                }
                arr.append(obj);
                if (allWorkspaces) {
                    lines << QStringLiteral("%1  [%2]  %3  %4  (%5)")
                                 .arg(c.id.left(8), c.protocol.toUpper(), source.meta.name, c.name, displayTarget);
                } else {
                    lines << QStringLiteral("%1  [%2]  %3  (%4)")
                                 .arg(c.id.left(8), c.protocol.toUpper(), c.name, displayTarget);
                }
            }
        };

        if (allWorkspaces && configArg.isEmpty()) {
            const QList<CliWorkspaceEntry> loaded = loadAllCliWorkspaces(defaultWorkspacesDir(), appState);
            for (const CliWorkspaceEntry &entry : loaded) {
                if (entry.ws.missing)
                    continue;
                appendWorkspaceHosts(entry.ws, entry.slug);
            }
        } else {
            bool isLinked = false;
            bool cfgRo = false;
            const QString targetPath = resolveTargetPath(configArg, workspaceArg, appState, &isLinked, &cfgRo);
            WorkspaceData singleWs;
            QString loadErr;
            if (!loadWorkspaceFile(targetPath, &singleWs, &loadErr)) {
                writeErr(loadErr);
                return 1;
            }
            singleWs.linked = isLinked;
            singleWs.configuredReadOnly = cfgRo;
            if (configArg.isEmpty()) {
                const bool hasSaved = appState.workspaceStates.contains(singleWs.meta.id);
                applyLocalWorkspaceState(singleWs, appState.workspaceStates.value(singleWs.meta.id), hasSaved, !isLinked);
            }
            appendWorkspaceHosts(singleWs, QFileInfo(targetPath).completeBaseName());
        }

        if (jsonOut)
            writeOut(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
        else if (!lines.isEmpty())
            writeOut(lines.join(QLatin1Char('\n')));
        return 0;
    }

    if (cmd == QStringLiteral("check")) {
        const bool allWorkspaces = takeFlag(args, QStringLiteral("--all-workspaces"));
        const bool favoritesOnly = takeFlag(args, QStringLiteral("--favorites"));
        const QString timeoutStr = takeOption(args, QStringLiteral("--timeout"));
        const int timeoutMs = timeoutStr.toInt() > 0 ? timeoutStr.toInt() : 1500;
        const QString filterId = args.isEmpty() ? QString() : args.first();

        struct CheckTarget {
            Connection conn;
            QString workspaceId;
            QString workspaceSlug;
            QString workspaceName;
        };
        QList<CheckTarget> targets;
        auto collect = [&](const WorkspaceData &source, const QString &wsSlug) {
            for (const Connection &c : source.hosts) {
                if (favoritesOnly && !c.favorite)
                    continue;
                if (!filterId.isEmpty() && c.id != filterId && !c.id.startsWith(filterId))
                    continue;
                targets.append({c, source.meta.id, wsSlug, source.meta.name});
            }
        };

        if (allWorkspaces && configArg.isEmpty()) {
            const QList<CliWorkspaceEntry> loaded = loadAllCliWorkspaces(defaultWorkspacesDir(), appState);
            for (const CliWorkspaceEntry &entry : loaded) {
                if (entry.ws.missing)
                    continue;
                collect(entry.ws, entry.slug);
            }
        } else {
            bool isLinked = false;
            bool cfgRo = false;
            const QString checkPath = resolveTargetPath(configArg, workspaceArg, appState, &isLinked, &cfgRo);
            WorkspaceData singleWs;
            QString loadErr;
            if (!loadWorkspaceFile(checkPath, &singleWs, &loadErr)) {
                writeErr(loadErr);
                return 1;
            }
            singleWs.linked = isLinked;
            if (configArg.isEmpty()) {
                const bool hasSaved = appState.workspaceStates.contains(singleWs.meta.id);
                applyLocalWorkspaceState(singleWs, appState.workspaceStates.value(singleWs.meta.id), hasSaved, !isLinked);
            }
            collect(singleWs, QFileInfo(checkPath).completeBaseName());
        }

        if (!filterId.isEmpty() && targets.isEmpty()) {
            writeErr(QStringLiteral("Connection not found: %1").arg(filterId));
            return 1;
        }

        struct CheckResult {
            bool online = false;
            int latencyMs = -1;
            QString reason;
        };
        QList<CheckResult> checkResults(targets.size());
        if (!targets.isEmpty()) {
            QEventLoop loop;
            auto remaining = std::make_shared<int>(targets.size());
            for (int i = 0; i < targets.size(); ++i) {
                const QString host = targets[i].conn.probeHost();
                const int port = targets[i].conn.effectivePort();
                if (host.isEmpty() || port <= 0) {
                    checkResults[i] = {false, -1, QStringLiteral("Invalid host or port")};
                    if (--(*remaining) == 0)
                        loop.quit();
                    continue;
                }
                auto *socket = new QTcpSocket(&loop);
                auto *timer = new QTimer(socket);
                auto *elapsed = new QElapsedTimer();
                auto done = std::make_shared<bool>(false);
                timer->setSingleShot(true);

                auto finish = [socket, elapsed, done, remaining, &loop, &checkResults, i](bool online, const QString &reason) {
                    if (*done)
                        return;
                    *done = true;
                    const int ms = online ? static_cast<int>(elapsed->elapsed()) : -1;
                    delete elapsed;
                    socket->abort();
                    socket->deleteLater();
                    checkResults[i] = {online, ms, reason};
                    if (--(*remaining) == 0)
                        loop.quit();
                };

                QObject::connect(socket, &QTcpSocket::connected, &loop, [finish]() { finish(true, {}); });
                QObject::connect(socket, &QTcpSocket::errorOccurred, &loop, [finish, socket, host, port](QAbstractSocket::SocketError err) {
                    QString reason;
                    if (err == QAbstractSocket::HostNotFoundError)
                        reason = QStringLiteral("Could not resolve host \"%1\"").arg(host);
                    else if (err == QAbstractSocket::ConnectionRefusedError)
                        reason = QStringLiteral("Connection refused on port %1").arg(port);
                    else
                        reason = socket->errorString();
                    finish(false, reason);
                });
                QObject::connect(timer, &QTimer::timeout, &loop, [finish, host, port]() {
                    finish(false, QStringLiteral("Timed out reaching %1:%2").arg(host).arg(port));
                });

                elapsed->start();
                timer->start(timeoutMs);
                socket->connectToHost(host, static_cast<quint16>(port));
            }
            if (*remaining > 0)
                loop.exec();
        }

        QJsonArray results;
        QStringList lines;
        bool allOnline = true;
        for (int i = 0; i < targets.size(); ++i) {
            const CheckTarget &t = targets[i];
            const CheckResult &r = checkResults[i];
            if (!r.online)
                allOnline = false;
            QJsonObject obj{
                {QStringLiteral("id"), t.conn.id},
                {QStringLiteral("name"), t.conn.name},
                {QStringLiteral("host"), t.conn.probeHost()},
                {QStringLiteral("port"), t.conn.effectivePort()},
                {QStringLiteral("online"), r.online},
                {QStringLiteral("latencyMs"), r.latencyMs},
                {QStringLiteral("reason"), r.reason},
            };
            if (allWorkspaces) {
                obj.insert(QStringLiteral("workspaceId"), t.workspaceId);
                obj.insert(QStringLiteral("workspaceSlug"), t.workspaceSlug);
                obj.insert(QStringLiteral("workspaceName"), t.workspaceName);
            }
            results.append(obj);
            lines << QStringLiteral("%1  %2:%3  %4")
                         .arg(r.online ? QStringLiteral("ONLINE ") : QStringLiteral("OFFLINE"),
                              t.conn.probeHost())
                         .arg(t.conn.effectivePort())
                         .arg(r.online ? QStringLiteral("%1 ms").arg(r.latencyMs) : r.reason);
        }

        if (jsonOut)
            writeOut(QString::fromUtf8(QJsonDocument(results).toJson(QJsonDocument::Compact)));
        else if (!lines.isEmpty())
            writeOut(lines.join(QLatin1Char('\n')));
        return allOnline ? 0 : 1;
    }

    bool targetLinked = false;
    bool targetCfgRo = false;
    const QString targetPath = resolveTargetPath(configArg, workspaceArg, appState, &targetLinked, &targetCfgRo);
    WorkspaceData ws;
    QString err;
    if (!loadWorkspaceFile(targetPath, &ws, &err)) {
        writeErr(err);
        return 1;
    }
    ws.linked = targetLinked;
    ws.configuredReadOnly = targetCfgRo;
    ws.readOnly = targetCfgRo || isPathReadOnly(targetPath);
    if (targetLinked && !QFile::exists(targetPath))
        ws.missing = true;
    const bool standaloneConfig = !configArg.isEmpty();
    if (!standaloneConfig) {
        const bool hasSaved = appState.workspaceStates.contains(ws.meta.id);
        applyLocalWorkspaceState(ws, appState.workspaceStates.value(ws.meta.id), hasSaved, !targetLinked);
    }

    if (cmd == QStringLiteral("credentials")) {
        const QString sub = args.isEmpty() ? QStringLiteral("list") : args.takeFirst();
        if (sub == QStringLiteral("list")) {
            QJsonArray arr;
            QStringList lines;
            for (const Credential &c : ws.credentials) {
                QJsonObject o = c.toJson();
                o.insert(QStringLiteral("usageCount"), ws.credentialUsageCount(c.id));
                arr.append(o);
                lines << QStringLiteral("%1  [%2]  %3  (%4)")
                             .arg(c.id.left(8), c.kind.toUpper(), c.name, c.displaySummary());
            }
            if (jsonOut)
                writeOut(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
            else if (!lines.isEmpty())
                writeOut(lines.join(QLatin1Char('\n')));
            return 0;
        }
        if (sub == QStringLiteral("add")) {
            Credential c;
            c.id = Credential::newId();
            c.name = takeOption(args, QStringLiteral("--name")).trimmed();
            const QString kind = takeOption(args, QStringLiteral("--kind")).toLower();
            c.kind = Credential::isValidKind(kind) ? kind : QStringLiteral("password");
            c.username = takeOption(args, QStringLiteral("--user")).trimmed();
            c.domain = takeOption(args, QStringLiteral("--domain")).trimmed();
            c.keyFile = takeOption(args, QStringLiteral("--key")).trimmed();
            if (c.name.isEmpty()) {
                writeErr(QStringLiteral("Credential name is required (--name)."));
                return 1;
            }
            ws.credentials.append(c);
            if (!saveCliWorkspace(targetPath, ws, standaloneConfig, appState, statePath, &err)) {
                writeErr(err);
                return 1;
            }
            if (jsonOut)
                writeOut(QString::fromUtf8(QJsonDocument(c.toJson()).toJson(QJsonDocument::Compact)));
            else
                writeOut(QStringLiteral("Added credential %1 (%2)").arg(c.name, c.id));
            return 0;
        }
        if (sub == QStringLiteral("remove")) {
            if (args.isEmpty()) {
                writeErr(QStringLiteral("Missing credential id."));
                return 1;
            }
            const QString target = args.first();
            int match = -1;
            for (int i = 0; i < ws.credentials.size(); ++i) {
                if (ws.credentials[i].id == target || ws.credentials[i].id.startsWith(target)) {
                    match = i;
                    break;
                }
            }
            if (match < 0) {
                writeErr(QStringLiteral("Credential not found: %1").arg(target));
                return 1;
            }
            const Credential removed = ws.credentials.takeAt(match);
            removeCredentialReferences(ws, removed.id);
            if (!saveCliWorkspace(targetPath, ws, standaloneConfig, appState, statePath, &err)) {
                writeErr(err);
                return 1;
            }
            if (removed.hasKeyringPassword)
                clearKeyringSecretBestEffort(removed.id);
            if (jsonOut)
                writeOut(QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("removed"), removed.id}}).toJson(QJsonDocument::Compact)));
            else
                writeOut(QStringLiteral("Removed credential %1").arg(removed.name));
            return 0;
        }
        writeErr(QStringLiteral("Unknown credentials subcommand: %1").arg(sub));
        return 1;
    }

    if (cmd == QStringLiteral("add")) {
        Connection c;
        c.id = Connection::newId();
        c.favorite = takeFlag(args, QStringLiteral("--favorite"));
        c.ignoreCert = takeFlag(args, QStringLiteral("--ignore-cert"));
        c.useTls = !takeFlag(args, QStringLiteral("--no-tls"));
        c.name = takeOption(args, QStringLiteral("--name")).trimmed();
        c.protocol = takeOption(args, QStringLiteral("--protocol")).toLower();
        const QString typeStr = takeOption(args, QStringLiteral("--type")).trimmed().toLower();
        if (!typeStr.isEmpty() && typeStr != QStringLiteral("auto")) {
            if (!Connection::deviceTypes().contains(typeStr)) {
                writeErr(QStringLiteral("Invalid device type (expected auto, %1).")
                             .arg(Connection::deviceTypes().join(QStringLiteral(", "))));
                return 1;
            }
            c.deviceType = typeStr;
        }
        c.host = takeOption(args, QStringLiteral("--host")).trimmed();
        c.group = takeOption(args, QStringLiteral("--group")).trimmed();
        c.username = takeOption(args, QStringLiteral("--user")).trimmed();
        c.domain = takeOption(args, QStringLiteral("--domain")).trimmed();
        c.keyFile = takeOption(args, QStringLiteral("--key")).trimmed();
        c.extraArgs = takeOption(args, QStringLiteral("--extra-args")).trimmed();
        c.notes = takeOption(args, QStringLiteral("--notes"));
        const QString requestedCred = takeOption(args, QStringLiteral("--credential")).trimmed();
        const QString portStr = takeOption(args, QStringLiteral("--port"));
        if (!Connection::isValidProtocol(c.protocol)) {
            writeErr(QStringLiteral("Invalid protocol (expected ssh, rdp, vnc, or web)."));
            return 1;
        }
        if (c.probeHost().isEmpty()) {
            writeErr(QStringLiteral("Host is required (--host)."));
            return 1;
        }
        if (!requestedCred.isEmpty()) {
            QString resolvedCredId;
            for (const Credential &cred : ws.credentials) {
                if (cred.id == requestedCred || cred.id.startsWith(requestedCred)) {
                    resolvedCredId = cred.id;
                    break;
                }
            }
            if (resolvedCredId.isEmpty()) {
                writeErr(QStringLiteral("Credential not found: %1").arg(requestedCred));
                return 1;
            }
            c.credentialId = resolvedCredId;
        }
        if (c.name.isEmpty())
            c.name = c.probeHost();
        const int port = portStr.toInt();
        c.port = (port > 0 && port <= 65535) ? port : Connection::defaultPort(c.protocol, c.useTls);
        if (!c.credentialId.isEmpty())
            c.credentialMode = QStringLiteral("linked");
        else if (!c.username.isEmpty() || !c.domain.isEmpty() || !c.keyFile.isEmpty())
            c.credentialMode = QStringLiteral("custom");
        else
            c.credentialMode = QStringLiteral("inherit");

        ws.hosts.append(c);
        if (!saveCliWorkspace(targetPath, ws, standaloneConfig, appState, statePath, &err)) {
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
            writeErr(QStringLiteral("Missing host id."));
            return 1;
        }
        const QString target = args.first();
        int match = -1;
        for (int i = 0; i < ws.hosts.size(); ++i) {
            if (ws.hosts[i].id == target || ws.hosts[i].id.startsWith(target)) {
                match = i;
                break;
            }
        }
        if (match < 0) {
            writeErr(QStringLiteral("Connection not found: %1").arg(target));
            return 1;
        }
        const Connection removed = ws.hosts.takeAt(match);
        if (!saveCliWorkspace(targetPath, ws, standaloneConfig, appState, statePath, &err)) {
            writeErr(err);
            return 1;
        }
        if (removed.hasKeyringPassword)
            clearKeyringSecretBestEffort(removed.id);
        if (jsonOut)
            writeOut(QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("removed"), removed.id}}).toJson(QJsonDocument::Compact)));
        else
            writeOut(QStringLiteral("Removed %1").arg(removed.name));
        return 0;
    }

    if (cmd == QStringLiteral("import")) {
        const QString formatHint = takeOption(args, QStringLiteral("--format"));
        if (args.isEmpty()) {
            writeErr(QStringLiteral("Missing file path."));
            return 1;
        }
        WorkspaceData imported;
        ImportStats stats;
        if (!importWorkspaceOrConnections(args.first(), formatHint, &imported, &stats, &err)) {
            writeErr(err);
            return 1;
        }
        ws.credentials.append(imported.credentials);
        mergeGroups(ws.groups, imported.groups);
        ws.hosts.append(imported.hosts);
        if (!saveCliWorkspace(targetPath, ws, standaloneConfig, appState, statePath, &err)) {
            writeErr(err);
            return 1;
        }
        if (jsonOut) {
            const QJsonObject obj{
                {QStringLiteral("imported"), stats.imported},
                {QStringLiteral("importedCredentials"), stats.importedCredentials},
                {QStringLiteral("skippedCredentials"), stats.skippedCredentials},
                {QStringLiteral("skippedInlineSecrets"), stats.skippedInlineSecrets},
                {QStringLiteral("skippedAutofillSecrets"), stats.skippedAutofillSecrets},
                {QStringLiteral("skippedNameSecrets"), stats.skippedNameSecrets},
                {QStringLiteral("totalSkippedSecrets"), stats.totalSkippedSecrets()},
            };
            writeOut(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
        } else {
            writeOut(QStringLiteral("Imported %1 hosts and %2 credentials (skipped %3 secrets)")
                         .arg(stats.imported)
                         .arg(stats.importedCredentials)
                         .arg(stats.totalSkippedSecrets()));
        }
        return 0;
    }

    if (cmd == QStringLiteral("export")) {
        const QString format = takeOption(args, QStringLiteral("--format")).toLower();
        if (args.isEmpty()) {
            writeErr(QStringLiteral("Missing destination path."));
            return 1;
        }
        if (format == QStringLiteral("ssh")) {
            if (!exportSshConfigFile(args.first(), ws, &err)) {
                writeErr(err);
                return 1;
            }
        } else {
            SaveWorkspaceOptions exportOpts;
            exportOpts.omitKeyringFlags = true;
            exportOpts.omitLocalFields = true;
            if (!saveWorkspaceFile(args.first(), ws, &err, exportOpts)) {
                writeErr(err);
                return 1;
            }
        }
        if (jsonOut) {
            writeOut(QString::fromUtf8(QJsonDocument(QJsonObject{
                {QStringLiteral("exported"), ws.hosts.size()},
                {QStringLiteral("format"), format.isEmpty() ? QStringLiteral("json") : format},
                {QStringLiteral("path"), args.first()},
            }).toJson(QJsonDocument::Compact)));
        } else {
            writeOut(QStringLiteral("Exported workspace %1 to %2").arg(ws.meta.name, args.first()));
        }
        return 0;
    }

    writeErr(QStringLiteral("Unknown command: %1").arg(cmd));
    return 1;
}
