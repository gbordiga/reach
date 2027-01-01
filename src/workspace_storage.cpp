#include "workspace_storage.h"
#include "fs_helpers.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>
#include <algorithm>
#include <utility>

namespace {

constexpr const char *kWorkspaceSchema = "uplink.workspace/v2";
constexpr const char *kSchemaUrl = "https://raw.githubusercontent.com/gbordiga/uplink/master/schemas/uplink-workspace.schema.json";

QString trConnArg(const char *text, const QString &arg) {
    return QCoreApplication::translate("Connection", text).arg(arg);
}

} // namespace

QString defaultConfigDir() {
    if (const QString overrideDir = qEnvironmentVariable("UPLINK_CONFIG_DIR"); !overrideDir.isEmpty())
        return overrideDir;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return QDir(dir).filePath(QStringLiteral("uplink"));
}

QString defaultWorkspacesDir() {
    return QDir(defaultConfigDir()).filePath(QStringLiteral("workspaces"));
}

QString defaultConfigPath() {
    return QDir(defaultConfigDir()).filePath(QStringLiteral("connections.json"));
}

QString defaultStatePath() {
    return QDir(defaultConfigDir()).filePath(QStringLiteral("state.json"));
}

QString workspaceSlugPath(const QString &workspacesDir, const QString &nameOrSlug) {
    return QDir(workspacesDir).filePath(WorkspaceMeta::sanitizeSlug(nameOrSlug) + QStringLiteral(".json"));
}

QString fileContentHash(const QString &path) {
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) ? QString::fromLatin1(hash.result().toHex()) : QString();
}

bool isPathReadOnly(const QString &path) {
    const QFileInfo fi(path);
    if (fi.exists())
        return !fi.isWritable() || !QFileInfo(fi.absolutePath()).isWritable();
    const QString existingDir = nearestExistingAncestor(fi.absolutePath());
    return existingDir.isEmpty() || !QFileInfo(existingDir).isWritable();
}

QString canonicalWorkspacePath(const QString &path) {
    const QString expanded = expandUserPath(path);
    const QFileInfo fi(expanded);
    const QString canon = fi.canonicalFilePath();
    return canon.isEmpty() ? fi.absoluteFilePath() : canon;
}

QString canonicalPathKey(const QString &path) {
    const QString normalized = QDir::fromNativeSeparators(canonicalWorkspacePath(path));
#ifdef Q_OS_WIN
    return normalized.toLower();
#else
    return normalized;
#endif
}

namespace {
template <typename Fn>
bool retryFileOp(Fn &&fn) {
    if (fn())
        return true;
#ifdef Q_OS_WIN
    // Retry briefly for transient sharing violations caused by sync clients or AV scanners.
    for (int delayMs : {25, 75, 150}) {
        QThread::msleep(delayMs);
        if (fn())
            return true;
    }
#endif
    return false;
}
} // namespace

bool loadAppState(const QString &statePath, AppState *out) {
    if (out)
        *out = {};
    QFile file(statePath);
    if (!QFileInfo(statePath).isFile() || !file.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (file.error() != QFileDevice::NoError || !document.isObject())
        return false;
    const QJsonObject obj = document.object();
    AppState state;
    state.activeWorkspaceId = obj.value(QStringLiteral("activeWorkspaceId")).toString();
    if (obj.contains(QStringLiteral("connectionDefaults")))
        state.connectionDefaults = ConnectionDefaults::fromJson(obj.value(QStringLiteral("connectionDefaults")).toObject());

    QSet<QString> seenPaths;
    for (const QJsonValue &val : obj.value(QStringLiteral("linkedWorkspaces")).toArray()) {
        if (!val.isObject())
            continue;
        const QJsonObject lo = val.toObject();
        const QString rawPath = lo.value(QStringLiteral("path")).toString().trimmed();
        if (rawPath.isEmpty())
            continue;
        const QString normPath = canonicalPathKey(rawPath);
        if (seenPaths.contains(normPath))
            continue;
        seenPaths.insert(normPath);
        state.linkedWorkspaces.append(LinkedWorkspaceEntry{
            expandUserPath(rawPath),
            lo.value(QStringLiteral("readOnly")).toBool(false),
        });
    }

    const QJsonObject wsStatesObj = obj.value(QStringLiteral("workspaceStates")).toObject();
    for (auto it = wsStatesObj.constBegin(); it != wsStatesObj.constEnd(); ++it) {
        if (!it.value().isObject())
            continue;
        const QJsonObject so = it.value().toObject();
        LocalWorkspaceState ls;
        ls.sidebarWidth = WorkspaceMeta::clampSidebarWidth(so.value(QStringLiteral("sidebarWidth")).toInt(0));
        ls.inspectorWidth = WorkspaceMeta::clampInspectorWidth(so.value(QStringLiteral("inspectorWidth")).toInt(0));
        const QJsonObject lastObj = so.value(QStringLiteral("lastConnected")).toObject();
        for (auto lit = lastObj.constBegin(); lit != lastObj.constEnd(); ++lit) {
            const QString ts = lit.value().toString();
            if (!ts.isEmpty())
                ls.lastConnected.insert(lit.key(), ts);
        }
        for (const QJsonValue &fv : so.value(QStringLiteral("favorites")).toArray()) {
            const QString id = fv.toString();
            if (!id.isEmpty())
                ls.favorites.insert(id);
        }
        for (const QJsonValue &kv : so.value(QStringLiteral("localKeyringIds")).toArray()) {
            const QString id = kv.toString();
            if (!id.isEmpty())
                ls.localKeyringIds.insert(id);
        }
        state.workspaceStates.insert(it.key(), ls);
    }

    const QJsonObject discObj = obj.value(QStringLiteral("discoverySettings")).toObject();
    for (auto it = discObj.constBegin(); it != discObj.constEnd(); ++it) {
        if (!it.value().isObject())
            continue;
        const QJsonObject d = it.value().toObject();
        DiscoverySettings ds;
        ds.extendedPorts = d.value(QStringLiteral("extendedPorts")).toBool(false);
        for (const QJsonValue &pv : d.value(QStringLiteral("customPorts")).toArray()) {
            const int p = pv.toInt(0);
            if (p >= 1 && p <= 65535 && !ds.customPorts.contains(p))
                ds.customPorts.append(p);
        }
        for (const QJsonValue &iv : d.value(QStringLiteral("ignoredHosts")).toArray()) {
            const QString key = iv.toString().trimmed().toLower();
            if (!key.isEmpty())
                ds.ignoredHosts.insert(key);
        }
        state.discoverySettings.insert(it.key(), ds);
    }

    if (out)
        *out = state;
    return true;
}

static bool saveAppState(const QString &statePath, const AppState &state) {
    if (statePath.isEmpty())
        return false;
    const QFileInfo info(statePath);
    QDir().mkpath(info.absolutePath());

    QJsonArray linkedArr;
    for (const LinkedWorkspaceEntry &entry : state.linkedWorkspaces) {
        if (entry.path.trimmed().isEmpty())
            continue;
        linkedArr.append(QJsonObject{
            {QStringLiteral("path"), entry.path},
            {QStringLiteral("readOnly"), entry.readOnly},
        });
    }

    QJsonObject wsStatesObj;
    for (auto it = state.workspaceStates.constBegin(); it != state.workspaceStates.constEnd(); ++it) {
        const LocalWorkspaceState &ls = it.value();
        QJsonObject so;
        if (ls.sidebarWidth > 0)
            so.insert(QStringLiteral("sidebarWidth"), WorkspaceMeta::clampSidebarWidth(ls.sidebarWidth));
        if (ls.inspectorWidth > 0)
            so.insert(QStringLiteral("inspectorWidth"), WorkspaceMeta::clampInspectorWidth(ls.inspectorWidth));
        if (!ls.lastConnected.isEmpty()) {
            QJsonObject lastObj;
            for (auto lit = ls.lastConnected.constBegin(); lit != ls.lastConnected.constEnd(); ++lit) {
                if (!lit.value().isEmpty())
                    lastObj.insert(lit.key(), lit.value());
            }
            if (!lastObj.isEmpty())
                so.insert(QStringLiteral("lastConnected"), lastObj);
        }
        if (!ls.favorites.isEmpty()) {
            QStringList favList = ls.favorites.values();
            std::sort(favList.begin(), favList.end());
            QJsonArray favArr;
            for (const QString &id : favList)
                favArr.append(id);
            so.insert(QStringLiteral("favorites"), favArr);
        }
        if (!ls.localKeyringIds.isEmpty()) {
            QStringList kList = ls.localKeyringIds.values();
            std::sort(kList.begin(), kList.end());
            QJsonArray kArr;
            for (const QString &id : kList)
                kArr.append(id);
            so.insert(QStringLiteral("localKeyringIds"), kArr);
        }
        // An empty entry still overrides personal fields from older workspace files.
        wsStatesObj.insert(it.key(), so);
    }

    QJsonObject obj{
        {QStringLiteral("activeWorkspaceId"), state.activeWorkspaceId},
        {QStringLiteral("connectionDefaults"), state.connectionDefaults.toJson()},
    };
    if (!linkedArr.isEmpty())
        obj.insert(QStringLiteral("linkedWorkspaces"), linkedArr);
    if (!wsStatesObj.isEmpty())
        obj.insert(QStringLiteral("workspaceStates"), wsStatesObj);

    if (!state.discoverySettings.isEmpty()) {
        QJsonObject discObj;
        for (auto it = state.discoverySettings.constBegin(); it != state.discoverySettings.constEnd(); ++it) {
            const DiscoverySettings &ds = it.value();
            if (!ds.extendedPorts && ds.customPorts.isEmpty() && ds.ignoredHosts.isEmpty())
                continue;
            QJsonObject d;
            if (ds.extendedPorts)
                d.insert(QStringLiteral("extendedPorts"), true);
            if (!ds.customPorts.isEmpty()) {
                QJsonArray pArr;
                for (int p : ds.customPorts)
                    pArr.append(p);
                d.insert(QStringLiteral("customPorts"), pArr);
            }
            if (!ds.ignoredHosts.isEmpty()) {
                QStringList ignored = ds.ignoredHosts.values();
                std::sort(ignored.begin(), ignored.end());
                QJsonArray iArr;
                for (const QString &k : ignored)
                    iArr.append(k);
                d.insert(QStringLiteral("ignoredHosts"), iArr);
            }
            discObj.insert(it.key(), d);
        }
        if (!discObj.isEmpty())
            obj.insert(QStringLiteral("discoverySettings"), discObj);
    }

    QSaveFile file(statePath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || !restrictFilePermissions(file))
        return false;
    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    return file.write(bytes) == bytes.size() && file.commit();
}

bool updateAppState(const QString &statePath, const std::function<void(AppState &)> &update) {
    if (statePath.isEmpty() || !QDir().mkpath(QFileInfo(statePath).absolutePath()))
        return false;
    QLockFile lock(statePath + QStringLiteral(".lock"));
    if (!lock.tryLock(1000))
        return false;
    AppState state;
    if (!loadAppState(statePath, &state) && (QFileInfo::exists(statePath) || QFileInfo(statePath).isSymLink()))
        return false;
    update(state);
    return saveAppState(statePath, state);
}

void mergeLocalWorkspaceState(LocalWorkspaceState &disk, const LocalWorkspaceState &before,
                              const LocalWorkspaceState &after) {
    if (before.sidebarWidth != after.sidebarWidth)
        disk.sidebarWidth = after.sidebarWidth;
    if (before.inspectorWidth != after.inspectorWidth)
        disk.inspectorWidth = after.inspectorWidth;
    disk.favorites.subtract(before.favorites - after.favorites);
    disk.favorites.unite(after.favorites - before.favorites);
    disk.localKeyringIds.subtract(before.localKeyringIds - after.localKeyringIds);
    disk.localKeyringIds.unite(after.localKeyringIds - before.localKeyringIds);
    for (auto it = before.lastConnected.constBegin(); it != before.lastConnected.constEnd(); ++it) {
        if (!after.lastConnected.contains(it.key()))
            disk.lastConnected.remove(it.key());
    }
    for (auto it = after.lastConnected.constBegin(); it != after.lastConnected.constEnd(); ++it) {
        if (before.lastConnected.value(it.key()) != it.value())
            disk.lastConnected.insert(it.key(), it.value());
    }
}

void applyLocalWorkspaceState(WorkspaceData &ws, const LocalWorkspaceState &local,
                              bool hasSavedState, bool trustFileKeyringFlag) {
    if (hasSavedState) {
        ws.meta.sidebarWidth = WorkspaceMeta::clampSidebarWidth(local.sidebarWidth);
        ws.meta.inspectorWidth = WorkspaceMeta::clampInspectorWidth(local.inspectorWidth);
    } else if (!trustFileKeyringFlag) {
        ws.meta.sidebarWidth = 0;
        ws.meta.inspectorWidth = 0;
    }

    for (Credential &c : ws.credentials) {
        if (trustFileKeyringFlag)
            c.hasKeyringPassword = c.hasKeyringPassword || local.localKeyringIds.contains(c.id);
        else
            c.hasKeyringPassword = local.localKeyringIds.contains(c.id);
    }

    for (Connection &h : ws.hosts) {
        if (hasSavedState) {
            h.favorite = local.favorites.contains(h.id);
            h.lastConnected = local.lastConnected.value(h.id);
        } else if (!trustFileKeyringFlag) {
            h.favorite = false;
            h.lastConnected.clear();
        }
        if (trustFileKeyringFlag)
            h.hasKeyringPassword = h.hasKeyringPassword || local.localKeyringIds.contains(h.id);
        else
            h.hasKeyringPassword = local.localKeyringIds.contains(h.id);
    }
}

void captureLocalWorkspaceState(const WorkspaceData &ws, LocalWorkspaceState &local) {
    local.sidebarWidth = WorkspaceMeta::clampSidebarWidth(ws.meta.sidebarWidth);
    local.inspectorWidth = WorkspaceMeta::clampInspectorWidth(ws.meta.inspectorWidth);
    local.favorites.clear();
    local.lastConnected.clear();
    local.localKeyringIds.clear();
    for (const Credential &c : ws.credentials) {
        if (c.hasKeyringPassword)
            local.localKeyringIds.insert(c.id);
    }
    for (const Connection &h : ws.hosts) {
        if (h.favorite)
            local.favorites.insert(h.id);
        if (!h.lastConnected.isEmpty())
            local.lastConnected.insert(h.id, h.lastConnected);
        if (h.hasKeyringPassword)
            local.localKeyringIds.insert(h.id);
    }
}

bool updateWorkspaceState(const QString &statePath, const WorkspaceData &ws, LocalWorkspaceState &baseline,
                          const std::function<void(AppState &)> &update) {
    LocalWorkspaceState snapshot;
    if (!ws.missing)
        captureLocalWorkspaceState(ws, snapshot);

    const bool saved = updateAppState(statePath, [&](AppState &state) {
        if (!ws.missing) {
            if (state.workspaceStates.contains(ws.meta.id))
                mergeLocalWorkspaceState(state.workspaceStates[ws.meta.id], baseline, snapshot);
            else
                state.workspaceStates.insert(ws.meta.id, snapshot);
        }
        if (update)
            update(state);
    });
    if (saved && !ws.missing)
        baseline = std::move(snapshot);
    return saved;
}

QList<DiscoveredWorkspace> loadAllWorkspaces(
    const QString &workspacesDir,
    const AppState &state,
    QHash<QString, LocalWorkspaceState> *migratedOut) {
    QList<DiscoveredWorkspace> loaded;
    QSet<QString> seenPaths;
    QSet<QString> seenIds;

    for (const QFileInfo &fi : QDir(workspacesDir).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        WorkspaceData ws;
        if (!loadWorkspaceFile(fi.filePath(), &ws, nullptr) || ws.contentHash.isEmpty())
            continue;
        if (seenIds.contains(ws.meta.id))
            continue;
        ws.linked = false;
        ws.configuredReadOnly = false;
        ws.readOnly = isPathReadOnly(fi.filePath());
        const bool hasSaved = state.workspaceStates.contains(ws.meta.id);
        applyLocalWorkspaceState(ws, state.workspaceStates.value(ws.meta.id), hasSaved, true);
        if (!hasSaved && migratedOut) {
            LocalWorkspaceState migrated;
            captureLocalWorkspaceState(ws, migrated);
            migratedOut->insert(ws.meta.id, migrated);
        }
        seenPaths.insert(canonicalPathKey(fi.filePath()));
        seenIds.insert(ws.meta.id);
        loaded.append(DiscoveredWorkspace{fi.completeBaseName(), ws});
    }

    for (const LinkedWorkspaceEntry &le : state.linkedWorkspaces) {
        const QString canon = canonicalWorkspacePath(le.path);
        const QString key = canonicalPathKey(le.path);
        if (seenPaths.contains(key))
            continue;
        seenPaths.insert(key);
        const QFileInfo fi(le.path);
        WorkspaceData ws;
        ws.linked = true;
        ws.configuredReadOnly = le.readOnly;
        ws.filePath = le.path;
        if (!loadWorkspaceFile(le.path, &ws, nullptr) || ws.contentHash.isEmpty()) {
            ws.missing = true;
            ws.linked = true;
            ws.configuredReadOnly = le.readOnly;
            ws.filePath = le.path;
            ws.readOnly = true;
            ws.meta.id = QStringLiteral("missing:") + canon;
            ws.meta.name = fi.completeBaseName().isEmpty() ? le.path : fi.completeBaseName();
            loaded.append(DiscoveredWorkspace{fi.completeBaseName(), ws});
            continue;
        }
        // Skip linked duplicates sharing a workspace ID with an already-loaded workspace.
        if (seenIds.contains(ws.meta.id))
            continue;
        ws.linked = true;
        ws.configuredReadOnly = le.readOnly;
        ws.readOnly = le.readOnly || isPathReadOnly(le.path);
        const bool hasSaved = state.workspaceStates.contains(ws.meta.id);
        applyLocalWorkspaceState(ws, state.workspaceStates.value(ws.meta.id), hasSaved, false);
        seenIds.insert(ws.meta.id);
        loaded.append(DiscoveredWorkspace{fi.completeBaseName(), ws});
    }

    return loaded;
}

bool loadWorkspaceFile(const QString &path, WorkspaceData *out, QString *error) {
    QFile file(path);
    const QFileInfo info(path);
    if (!info.exists() && !info.isSymLink()) {
        WorkspaceData ws;
        ws.meta.id = Connection::newId();
        ws.meta.name = info.completeBaseName();
        if (ws.meta.name.isEmpty())
            ws.meta.name = QStringLiteral("Default");
        ws.filePath = path;
        if (out)
            *out = ws;
        return true;
    }
    if (!info.isFile() || !file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = trConnArg("Could not open %1.", path);
        return false;
    }
    constexpr qint64 kMaxWorkspaceFileBytes = 32 * 1024 * 1024;
    if (file.size() > kMaxWorkspaceFileBytes) {
        if (error)
            *error = trConnArg("Workspace file is too large: %1", path);
        return false;
    }
    const QByteArray rawBytes = file.read(kMaxWorkspaceFileBytes + 1);
    if (rawBytes.size() > kMaxWorkspaceFileBytes) {
        if (error)
            *error = trConnArg("Workspace file is too large: %1", path);
        return false;
    }
    if (file.error() != QFileDevice::NoError) {
        if (error)
            *error = trConnArg("Could not open %1.", path);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(rawBytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = trConnArg("Invalid JSON in %1.", path);
        return false;
    }

    const QJsonObject root = doc.object();
    WorkspaceData ws;
    ws.filePath = path;
    ws.contentHash = QString::fromLatin1(QCryptographicHash::hash(rawBytes, QCryptographicHash::Sha256).toHex());
    ws.lastModified = QFileInfo(path).lastModified();
    ws.readOnly = isPathReadOnly(path);

    // Accepting "hosts" also loads legacy reach.workspace/v2 files transparently.
    if (root.value(QStringLiteral("schema")).toString() == QLatin1String(kWorkspaceSchema)
        || root.contains(QStringLiteral("hosts"))) {
        ws.meta = WorkspaceMeta::fromJson(root.value(QStringLiteral("workspace")).toObject());
        if (!root.contains(QStringLiteral("workspace")))
            ws.meta.name = QFileInfo(path).completeBaseName();
        for (const QJsonValue &val : root.value(QStringLiteral("credentials")).toArray()) {
            if (val.isObject())
                ws.credentials.append(Credential::fromJson(val.toObject()));
        }
        for (const QJsonValue &val : root.value(QStringLiteral("groups")).toArray()) {
            if (val.isObject()) {
                const GroupConfig gc = GroupConfig::fromJson(val.toObject());
                if (!gc.path.isEmpty())
                    ws.groups.append(gc);
            }
        }
        for (const QJsonValue &val : root.value(QStringLiteral("hosts")).toArray()) {
            if (val.isObject())
                ws.hosts.append(Connection::fromJson(val.toObject()));
        }
    } else {
        // Legacy v1 connections.json compatibility.
        ws.meta.id = Connection::newId();
        ws.meta.name = QStringLiteral("Default");
        for (const QJsonValue &val : root.value(QStringLiteral("connections")).toArray()) {
            if (val.isObject())
                ws.hosts.append(Connection::fromJson(val.toObject()));
        }
    }

    if (out)
        *out = ws;
    return true;
}

namespace {

QByteArray serializeWorkspace(const WorkspaceData &ws, const SaveWorkspaceOptions &opts) {
    QJsonArray credsArr;
    for (const Credential &c : ws.credentials)
        credsArr.append(c.toJson(opts));
    QJsonArray groupsArr;
    for (const GroupConfig &g : ws.groups) {
        if (!g.path.isEmpty())
            groupsArr.append(g.toJson());
    }
    QJsonArray hostsArr;
    for (const Connection &h : ws.hosts)
        hostsArr.append(h.toJson(opts));

    QJsonObject root;
    root.insert(QStringLiteral("$schema"), QString::fromLatin1(kSchemaUrl));
    root.insert(QStringLiteral("schema"), QString::fromLatin1(kWorkspaceSchema));
    root.insert(QStringLiteral("workspace"), ws.meta.toJson(opts));
    root.insert(QStringLiteral("credentials"), credsArr);
    root.insert(QStringLiteral("groups"), groupsArr);
    root.insert(QStringLiteral("hosts"), hostsArr);

    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

WorkspaceWriteResult commitWorkspaceBytes(const QString &path, const QByteArray &data,
                                          const WorkspaceData *expected) {
    // Save to the canonical target so symlinked workspace files are updated in place rather than replaced.
    const QString targetPath = QFileInfo(path).isSymLink() ? canonicalWorkspacePath(path) : path;
    QSaveFile file(targetPath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || !restrictFilePermissions(file))
        return {WorkspaceWriteStatus::FileError, trConnArg("Could not write %1.", path)};
    if (file.write(data) != data.size())
        return {WorkspaceWriteStatus::FileError, trConnArg("Could not save %1.", path)};
    // Recheck immediately before replacement for writers that do not use Uplink's lock.
    if (expected && workspaceFileChanged(*expected, targetPath))
        return {WorkspaceWriteStatus::Changed, {}};
    if (!retryFileOp([&file]() { return file.commit(); }))
        return {WorkspaceWriteStatus::FileError, trConnArg("Could not save %1.", path)};
    return {WorkspaceWriteStatus::Committed, {}};
}

QString workspaceLockPath(const QString &path) {
    const QFileInfo info(canonicalWorkspacePath(path));
    const QByteArray name = QCryptographicHash::hash(QFile::encodeName(info.fileName()),
                                                     QCryptographicHash::Sha256).toHex();
    return info.dir().filePath(QStringLiteral(".uplink-%1.lock").arg(QString::fromLatin1(name)));
}

} // namespace

bool workspaceFileChanged(const WorkspaceData &ws, const QString &path) {
    const QFileInfo info(path);
    if (ws.contentHash.isEmpty())
        return info.exists() || info.isSymLink();
    return fileContentHash(path) != ws.contentHash;
}

bool saveWorkspaceFile(const QString &path, const WorkspaceData &ws, QString *error,
                       const SaveWorkspaceOptions &opts) {
    const QString parent = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(parent)) {
        if (error)
            *error = trConnArg("Could not create folder %1.", parent);
        return false;
    }
    const auto result = commitWorkspaceBytes(path, serializeWorkspace(ws, opts), nullptr);
    if (error && !result.fileCommitted())
        *error = result.error;
    return result.fileCommitted();
}

WorkspaceWriteResult writeWorkspace(WorkspaceData &ws, const QString &path, bool standalone,
                                    const std::function<bool()> &writeState) {
    if (ws.missing || path.isEmpty())
        return {WorkspaceWriteStatus::Missing, {}};
    if (ws.readOnly || isPathReadOnly(path))
        return {WorkspaceWriteStatus::ReadOnly, {}};

    const QString parent = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(parent))
        return {WorkspaceWriteStatus::FileError, trConnArg("Could not create folder %1.", parent)};
    QLockFile lock(workspaceLockPath(path));
    if (!lock.tryLock(1000))
        return {WorkspaceWriteStatus::FileError, trConnArg("Could not write %1.", path)};
    if (workspaceFileChanged(ws, path))
        return {WorkspaceWriteStatus::Changed, {}};

    const QByteArray bytes = serializeWorkspace(ws, {ws.linked, !standalone});
    const auto result = commitWorkspaceBytes(path, bytes, &ws);
    if (!result.fileCommitted())
        return result;
    // Record the bytes this writer committed even if another editor replaces the file.
    ws.contentHash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    ws.lastModified = QFileInfo(path).lastModified();
    if (!standalone && writeState && !writeState())
        return {WorkspaceWriteStatus::StateError, {}};
    return result;
}

WorkspaceWriteResult removeWorkspaceFile(const WorkspaceData &ws, const QString &path) {
    if (path.isEmpty())
        return {WorkspaceWriteStatus::Missing, {}};
    if (ws.contentHash.isEmpty() && !workspaceFileChanged(ws, path))
        return {WorkspaceWriteStatus::Committed, {}};

    const QString error = trConnArg("Could not remove workspace file: %1", path);
    QLockFile lock(workspaceLockPath(path));
    if (!lock.tryLock(1000))
        return {WorkspaceWriteStatus::FileError, error};
    if (workspaceFileChanged(ws, path))
        return {WorkspaceWriteStatus::Changed, {}};
    return retryFileOp([&path]() { return QFile::remove(path); })
        ? WorkspaceWriteResult{WorkspaceWriteStatus::Committed, {}}
        : WorkspaceWriteResult{WorkspaceWriteStatus::FileError, error};
}

bool loadConnectionsJson(const QString &path, QList<Connection> *out, QString *error) {
    WorkspaceData ws;
    if (!loadWorkspaceFile(path, &ws, error))
        return false;
    if (out)
        *out = ws.hosts;
    return true;
}

bool saveConnectionsJson(const QString &path, const QList<Connection> &connections, QString *error) {
    WorkspaceData ws;
    ws.meta.id = Connection::newId();
    ws.meta.name = QFileInfo(path).completeBaseName();
    ws.hosts = connections;
    return saveWorkspaceFile(path, ws, error);
}
