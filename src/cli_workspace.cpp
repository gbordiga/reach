#include "cli_commands.h"

#include <algorithm>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

namespace cli {

QList<DiscoveredWorkspace> loadAllCliWorkspaces(const QString &wsDir, const AppState &state) {
    QList<DiscoveredWorkspace> loaded = loadAllWorkspaces(wsDir, state);
    std::sort(loaded.begin(), loaded.end(), [](const DiscoveredWorkspace &a, const DiscoveredWorkspace &b) {
        return a.ws.meta.name.compare(b.ws.meta.name, Qt::CaseInsensitive) < 0;
    });
    return loaded;
}

namespace {

const DiscoveredWorkspace *findWorkspace(const QList<DiscoveredWorkspace> &entries, const QString &reference,
                                         QString &error, bool linkedOnly = false) {
    const QString path = canonicalWorkspacePath(reference);
    const QString name = reference.trimmed();
    const DiscoveredWorkspace *match = nullptr;
    int bestRank = 0;
    bool ambiguous = false;
    for (const DiscoveredWorkspace &entry : entries) {
        const WorkspaceData &ws = entry.ws;
        if (linkedOnly && !ws.linked)
            continue;
        int rank = 0;
        if (ws.meta.id == reference)
            rank = 3;
        else if (canonicalWorkspacePath(ws.filePath) == path)
            rank = 2;
        else if (!name.isEmpty() && (entry.slug.compare(name, Qt::CaseInsensitive) == 0
                                    || ws.meta.name.compare(name, Qt::CaseInsensitive) == 0))
            rank = 1;

        if (rank > bestRank) {
            bestRank = rank;
            match = &entry;
            ambiguous = false;
        } else if (rank != 0 && rank == bestRank) {
            ambiguous = true;
        }
    }
    if (ambiguous) {
        error = QStringLiteral("Ambiguous workspace: %1. Use its ID or file path.").arg(reference);
        return nullptr;
    }
    if (!match)
        error = (linkedOnly ? QStringLiteral("Linked workspace not found: %1")
                            : QStringLiteral("Workspace not found: %1")).arg(reference);
    return match;
}

} // namespace

bool loadCliWorkspace(const Arguments &args, const Context &context, WorkspaceData &workspace, QString &error,
                      bool allowNewFile) {
    if (args.has(QStringLiteral("--config"))) {
        const QString path = expandUserPath(args.value(QStringLiteral("--config")));
        if (!loadWorkspaceFile(path, &workspace, &error))
            return false;
        if (!allowNewFile && workspace.contentHash.isEmpty()) {
            error = QStringLiteral("Workspace file is missing: %1").arg(path);
            return false;
        }
        return true;
    }

    const QString dir = defaultWorkspacesDir();
    const auto entries = loadAllWorkspaces(dir, context.appState);
    const DiscoveredWorkspace *target = nullptr;
    if (args.has(QStringLiteral("--workspace"))) {
        target = findWorkspace(entries, args.value(QStringLiteral("--workspace")), error);
        if (!target)
            return false;
    } else {
        const auto active = std::find_if(entries.cbegin(), entries.cend(), [&](const DiscoveredWorkspace &entry) {
            return entry.ws.meta.id == context.appState.activeWorkspaceId;
        });
        if (active != entries.cend())
            target = &*active;
        else if (!entries.isEmpty()) {
            const auto available = std::find_if(entries.cbegin(), entries.cend(),
                                                [](const DiscoveredWorkspace &entry) { return !entry.ws.missing; });
            target = available != entries.cend() ? &*available : &entries.first();
        }
    }
    if (!target)
        return loadWorkspaceFile(workspaceSlugPath(dir, QStringLiteral("personal")), &workspace, &error);

    workspace = target->ws;
    if (workspace.missing) {
        error = QStringLiteral("Workspace file is missing or unreadable: %1").arg(workspace.filePath);
        return false;
    }
    return true;
}

bool saveCliWorkspace(WorkspaceData &ws, const Arguments &args, const Context &context, QString &error,
                      const std::function<void()> &afterFileSaved) {
    const QString &targetPath = ws.filePath;
    LocalWorkspaceState baseline = context.appState.workspaceStates.value(ws.meta.id);
    const auto result = writeWorkspace(ws, targetPath, args.has(QStringLiteral("--config")), [&] {
        return updateWorkspaceState(context.statePath, ws, baseline);
    });
    if (result.fileCommitted() && afterFileSaved)
        afterFileSaved();

    switch (result.status) {
    case WorkspaceWriteStatus::Committed:
        return true;
    case WorkspaceWriteStatus::Missing:
        error = QStringLiteral("Workspace file is missing: %1").arg(targetPath);
        break;
    case WorkspaceWriteStatus::ReadOnly:
        error = QStringLiteral("Workspace is read-only: %1").arg(ws.meta.name);
        break;
    case WorkspaceWriteStatus::Changed:
        error = QStringLiteral("Workspace file changed on disk: %1").arg(targetPath);
        break;
    case WorkspaceWriteStatus::FileError:
        error = result.error;
        break;
    case WorkspaceWriteStatus::StateError:
        error = QStringLiteral("Workspace file saved, but could not save workspace state.");
        break;
    }
    return false;
}

namespace {

int listWorkspace(const Arguments &args, const Context &context) {
    const bool jsonOut = args.json();
    const QString wsDir = defaultWorkspacesDir();
    QJsonArray arr;
    QStringList lines;
    const QList<DiscoveredWorkspace> all = loadAllCliWorkspaces(wsDir, context.appState);
    for (const DiscoveredWorkspace &entry : all) {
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

int linkWorkspace(const Arguments &args, const Context &context) {
    const bool jsonOut = args.json();
    const QString wsDir = defaultWorkspacesDir();
    const bool readOnly = args.has(QStringLiteral("--read-only"));
    if (args.positionals.size() < 2) {
        writeErr(QStringLiteral("Missing workspace file path."));
        return 1;
    }
    const QString filePath = expandUserPath(args.positionals[1]);
    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile()) {
        writeErr(QStringLiteral("Workspace file not found: %1").arg(filePath));
        return 1;
    }
    WorkspaceData ws;
    QString err;
    if (!loadWorkspaceFile(filePath, &ws, &err) || ws.contentHash.isEmpty()) {
        writeErr(err.isEmpty() ? QStringLiteral("Workspace file not found: %1").arg(filePath) : err);
        return 1;
    }
    const QString canon = canonicalWorkspacePath(filePath);
    const QString wsDirCanon = canonicalWorkspacePath(wsDir);
    if (canon.startsWith(wsDirCanon + QLatin1Char('/'))) {
        writeErr(QStringLiteral("File is already inside the local workspaces directory: %1").arg(filePath));
        return 1;
    }
    QString registrationError;
    const bool saved = updateAppState(context.statePath, [&](AppState &state) {
        for (const LinkedWorkspaceEntry &entry : state.linkedWorkspaces) {
            if (canonicalWorkspacePath(entry.path) == canon) {
                registrationError = QStringLiteral("Workspace already linked: %1").arg(filePath);
                return;
            }
        }
        for (const DiscoveredWorkspace &existing : loadAllWorkspaces(wsDir, state)) {
            if (!existing.ws.missing && existing.ws.meta.id == ws.meta.id) {
                registrationError = QStringLiteral("A workspace with id '%1' already exists (%2).")
                    .arg(ws.meta.id, existing.ws.meta.name);
                return;
            }
        }
        state.linkedWorkspaces.append({fi.absoluteFilePath(), readOnly});
    });
    if (!saved || !registrationError.isEmpty()) {
        writeErr(registrationError.isEmpty() ? QStringLiteral("Could not save workspace state.") : registrationError);
        return 1;
    }
    const bool effRo = readOnly || isPathReadOnly(filePath);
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

int unlinkWorkspace(const Arguments &args, const Context &context) {
    const bool jsonOut = args.json();
    const QString wsDir = defaultWorkspacesDir();
    if (args.positionals.size() < 2) {
        writeErr(QStringLiteral("Missing workspace name, id, or path."));
        return 1;
    }
    const QString needle = args.positionals[1];
    const auto entries = loadAllWorkspaces(wsDir, context.appState);
    QString error;
    const auto *match = findWorkspace(entries, needle, error, true);
    if (!match) {
        writeErr(error);
        return 1;
    }
    const QString removedPath = match->ws.filePath;
    const QString canon = canonicalWorkspacePath(removedPath);
    if (!updateAppState(context.statePath, [&](AppState &state) {
        state.linkedWorkspaces.removeIf([&](const LinkedWorkspaceEntry &entry) {
            return canonicalWorkspacePath(entry.path) == canon;
        });
    })) {
        writeErr(QStringLiteral("Could not save workspace state."));
        return 1;
    }
    if (jsonOut)
        writeOut(QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("unlinked"), removedPath}}).toJson(QJsonDocument::Compact)));
    else
        writeOut(QStringLiteral("Unlinked workspace %1").arg(removedPath));
    return 0;
}

int createWorkspace(const Arguments &args, const Context &context) {
    const bool jsonOut = args.json();
    const QString wsDir = defaultWorkspacesDir();
    const QString color = args.value(QStringLiteral("--color")).toLower();
    if (args.positionals.size() < 2) {
        writeErr(QStringLiteral("Missing workspace name."));
        return 1;
    }
    const QString name = args.positionals[1].trimmed();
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
    ws.filePath = path;
    ws.meta.color = WorkspaceMeta::colors().contains(color) ? color : QStringLiteral("blue");
    QString err;
    if (!saveCliWorkspace(ws, args, context, err)) {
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

int removeWorkspace(const Arguments &args, const Context &context) {
    const bool jsonOut = args.json();
    const QString wsDir = defaultWorkspacesDir();
    if (args.positionals.size() < 2) {
        writeErr(QStringLiteral("Missing workspace name or slug."));
        return 1;
    }
    const QString needle = args.positionals[1];
    const auto entries = loadAllWorkspaces(wsDir, context.appState);
    QString error;
    const auto *match = findWorkspace(entries, needle, error);
    if (!match) {
        writeErr(error);
        return 1;
    }
    const WorkspaceData &doomed = match->ws;
    if (doomed.linked) {
        writeErr(QStringLiteral("Workspace is linked; use 'uplink workspaces unlink %1' instead.").arg(needle));
        return 1;
    }
    const QString &path = doomed.filePath;
    const auto result = removeWorkspaceFile(doomed, path);
    if (!result.fileCommitted()) {
        writeErr(result.error.isEmpty()
            ? QStringLiteral("Workspace file changed on disk: %1").arg(path) : result.error);
        return 1;
    }
    for (const Credential &c : doomed.credentials) {
        if (c.hasKeyringPassword)
            clearKeyringSecretBestEffort(c.id, context.keyring);
    }
    for (const Connection &h : doomed.hosts) {
        if (h.hasKeyringPassword)
            clearKeyringSecretBestEffort(h.id, context.keyring);
    }
    if (!updateAppState(context.statePath, [&](AppState &state) {
        state.workspaceStates.remove(doomed.meta.id);
        if (state.activeWorkspaceId == doomed.meta.id)
            state.activeWorkspaceId.clear();
    })) {
        writeErr(QStringLiteral("Workspace file removed, but could not save workspace state."));
        return 1;
    }
    if (jsonOut)
        writeOut(QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("removed"), needle}}).toJson(QJsonDocument::Compact)));
    else
        writeOut(QStringLiteral("Removed workspace %1").arg(needle));
    return 0;
}

} // namespace

int runWorkspaces(const Arguments &args, const Context &context) {
    const QString sub = args.positionals.value(0, QStringLiteral("list"));
    if (sub == QStringLiteral("list"))
        return listWorkspace(args, context);
    if (sub == QStringLiteral("link"))
        return linkWorkspace(args, context);
    if (sub == QStringLiteral("unlink"))
        return unlinkWorkspace(args, context);
    if (sub == QStringLiteral("create"))
        return createWorkspace(args, context);
    if (sub == QStringLiteral("remove"))
        return removeWorkspace(args, context);

    writeErr(QStringLiteral("Unknown workspaces subcommand: %1").arg(sub));
    return 1;
}

} // namespace cli
