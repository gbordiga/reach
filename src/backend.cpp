#include "backend.h"
#include "discovery_service.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QPointer>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <utility>

#include "filepicker.h"
#include "keyring.h"
#include "platform/platform.h"
#include "translator.h"
#include "workspace_storage.h"
#include "tcp_probe.h"
#include "rdpviewer.h"
#include "vncviewer.h"

namespace {

constexpr int kMaxUndoSnapshots = 50;

QString probeStateString(int state) {
    switch (state) {
    case 1: return QStringLiteral("checking");
    case 2: return QStringLiteral("online");
    case 3: return QStringLiteral("offline");
    default: return QStringLiteral("unknown");
    }
}

bool defaultRunLaunch(const LaunchCommand &cmd, const QByteArray &stdinData, QString *error) {
    if (cmd.needsStdinPassword)
        return launchDetachedWithStdin(cmd.program, cmd.args, stdinData, error);
    const bool ok = QProcess::startDetached(cmd.program, cmd.args);
    if (!ok && error)
        *error = QCoreApplication::translate("Backend", "Could not start %1.").arg(cmd.program);
    return ok;
}

bool sameEndpoint(const Connection &a, const Connection &b) {
    return a.protocol == b.protocol && a.probeHost() == b.probeHost()
        && a.effectivePort() == b.effectivePort();
}

bool isReservedGroupFilter(const QString &path) {
    return path == QStringLiteral("__all__")
        || path == QStringLiteral("__favorites__")
        || path == QStringLiteral("__recent__")
        || path == QStringLiteral("__ungrouped__");
}

bool protocolUsesKeyringPassword(const QString &protocol) {
    return protocol == QStringLiteral("rdp") || protocol == QStringLiteral("vnc");
}


void setLinkedEntry(AppState &state, const QString &path, bool readOnly) {
    const QString canon = canonicalWorkspacePath(path);
    for (LinkedWorkspaceEntry &entry : state.linkedWorkspaces) {
        if (canonicalWorkspacePath(entry.path) == canon) {
            entry = {path, readOnly};
            return;
        }
    }
    state.linkedWorkspaces.append({path, readOnly});
}

void removeLinkedEntry(AppState &state, const QString &path) {
    const QString canon = canonicalWorkspacePath(path);
    state.linkedWorkspaces.removeIf([&](const LinkedWorkspaceEntry &entry) {
        return canonicalWorkspacePath(entry.path) == canon;
    });
}

} // namespace

Backend::Backend(const QString &configPath, FilePicker *picker, Keyring *keyring,
                 Translator *translator, QObject *parent)
    : QObject(parent),
      m_picker(picker),
      m_keyring(keyring),
      m_translator(translator),
      m_toolFinder(defaultToolFinder()),
      m_launchRunner(defaultRunLaunch) {
    if (!configPath.isEmpty()) {
        // Explicit single-file mode (used by tests, standalone callers, and --demo).
        m_singleFileMode = true;
        m_singleFilePath = configPath;
        WorkspaceData ws;
        if (!configPath.startsWith(QStringLiteral(":/"))) {
            QString loadError;
            if (!loadWorkspaceFile(configPath, &ws, &loadError))
                setRawError(loadError);
        }
        m_workspaces = {ws};
        m_activeWorkspaceIndex = 0;
    } else {
        m_workspacesDir = defaultWorkspacesDir();
        m_statePath = defaultStatePath();
        loadMultiWorkspaceStore();
    }

    m_fileWatcher = new QFileSystemWatcher(this);
    connect(m_fileWatcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &) {
        handleWatchedFileChanged();
    });
    connect(m_fileWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &) {
        handleWatchedFileChanged();
    });

    if (m_picker) {
        connect(m_picker, &FilePicker::importSelected, this, [this](const QUrl &url, const QString &format) {
            if (!url.isLocalFile())
                return;
            if (format == QStringLiteral("link-workspace"))
                linkWorkspace(url.toLocalFile(), false);
            else
                importFromPath(url.toLocalFile(), format);
        });
        connect(m_picker, &FilePicker::exportSelected, this, [this](const QUrl &url, const QString &format) {
            if (!url.isLocalFile())
                return;
            if (format == QStringLiteral("pick-new-shared"))
                emit newWorkspaceFilePicked(url.toLocalFile());
            else if (format == QStringLiteral("move-shared"))
                moveWorkspaceToSharedFile(std::exchange(m_moveWorkspaceId, {}), url.toLocalFile(), true);
            else if (format == QStringLiteral("create-shared"))
                createSharedWorkspace(url.toLocalFile());
            else if (format == QStringLiteral("copy"))
                saveWorkspaceCopy(url.toLocalFile());
            else
                exportToPath(url.toLocalFile(), format);
        });
        connect(m_picker, &FilePicker::failed, this, [this](const QString &msg) {
            setRawError(msg);
        });
    }

    if (m_translator) {
        connect(m_translator, &Translator::changed, this, &Backend::refreshStatusText);
        connect(m_translator, &Translator::changed, this, &Backend::rebuildView);
    }

    m_probeNotifyTimer.setSingleShot(true);
    m_probeNotifyTimer.setInterval(60);
    connect(&m_probeNotifyTimer, &QTimer::timeout, this, [this]() {
        scheduleProbeNotify(true);
    });

    m_discovery = new DiscoveryService(this);
    connect(m_discovery, &DiscoveryService::settingsChanged, this, &Backend::persistDiscoverySettings);

    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    syncDiscoveryWorkspace();
    syncFileWatcher();
    m_cachedTools = availableTools();
}

Backend::~Backend() {
    flushPendingKeyringRemovals(true, true);
}

void Backend::loadMultiWorkspaceStore() {
    QDir().mkpath(m_workspacesDir);
    AppState state;
    loadAppState(m_statePath, &state);
    m_defaults = state.connectionDefaults;
    m_precheckEnabled = m_defaults.precheckEnabled;
    m_probeTimeoutMs = m_defaults.probeTimeoutMs;
    m_workspaceStates = state.workspaceStates;
    m_discoverySettings = state.discoverySettings;

    m_workspaces.clear();
    const QList<DiscoveredWorkspace> discovered = loadAllWorkspaces(m_workspacesDir, state, &m_workspaceStates);
    for (const DiscoveredWorkspace &entry : discovered)
        m_workspaces.append(entry.ws);

    // Auto-migrate legacy v1 connections.json on first v2 launch.
    if (m_workspaces.isEmpty()) {
        const QString legacyPath = defaultConfigPath();
        WorkspaceData ws;
        QString error;
        if (QFile::exists(legacyPath) && loadWorkspaceFile(legacyPath, &ws, &error) && !ws.contentHash.isEmpty()) {
            ws.filePath = workspaceSlugPath(m_workspacesDir, ws.meta.name);
            ws.contentHash.clear();
            ws.readOnly = false;
            auto &baseline = m_workspaceStates[ws.meta.id];
            const auto result = writeWorkspace(ws, ws.filePath, false, [&] {
                return updateWorkspaceState(m_statePath, ws, baseline, [&](AppState &disk) {
                    if (disk.activeWorkspaceId.isEmpty())
                        disk.activeWorkspaceId = ws.meta.id;
                });
            });
            if (result.status == WorkspaceWriteStatus::StateError)
                m_pendingWorkspaceStates.insert(ws.meta.id);
            else if (!result.fileCommitted())
                error = result.error.isEmpty()
                    ? tr("Workspace file changed on disk. Reload or save a copy first.")
                    : result.error;
        } else {
            ws.meta.id = Connection::newId();
            ws.meta.name = QStringLiteral("Personal");
            ws.meta.color = QStringLiteral("blue");
            ws.filePath = workspaceSlugPath(m_workspacesDir, ws.meta.name);
        }
        m_workspaces.append(ws);
        if (!error.isEmpty())
            setRawError(error);
        else if (m_pendingWorkspaceStates.contains(ws.meta.id))
            refreshStatusText();
    }

    m_activeWorkspaceIndex = 0;
    if (!state.activeWorkspaceId.isEmpty()) {
        const int idx = workspaceIndexById(state.activeWorkspaceId);
        if (idx >= 0)
            m_activeWorkspaceIndex = idx;
    }
    m_workspaceConflict = false;
}

bool Backend::saveState(const std::function<void(AppState &)> &update) {
    if (m_demoMode || m_singleFileMode || m_statePath.isEmpty())
        return true;
    const WorkspaceData &ws = currentWorkspace();
    auto &baseline = m_workspaceStates[ws.meta.id];
    const bool saved = updateWorkspaceState(m_statePath, ws, baseline, [&](AppState &state) {
        if (state.activeWorkspaceId.isEmpty())
            state.activeWorkspaceId = ws.meta.id;
        if (update)
            update(state);
    });
    if (saved && !ws.missing && m_pendingWorkspaceStates.remove(ws.meta.id))
        refreshStatusText();
    return saved;
}

bool Backend::hasPendingWorkspaceState() const {
    return !m_workspaces.isEmpty() && m_pendingWorkspaceStates.contains(activeWorkspaceId());
}

void Backend::syncFileWatcher() {
    if (!m_fileWatcher)
        return;
    const QStringList oldFiles = m_fileWatcher->files();
    if (!oldFiles.isEmpty())
        m_fileWatcher->removePaths(oldFiles);
    const QStringList oldDirs = m_fileWatcher->directories();
    if (!oldDirs.isEmpty())
        m_fileWatcher->removePaths(oldDirs);

    if (m_demoMode || m_workspaces.isEmpty())
        return;
    const WorkspaceData &ws = currentWorkspace();
    const QString path = m_singleFileMode ? m_singleFilePath : ws.filePath;
    if (path.isEmpty() || path.startsWith(QStringLiteral(":/")))
        return;
    const QFileInfo fi(path);
    if (fi.exists())
        m_fileWatcher->addPath(fi.absoluteFilePath());
    const QString parentDir = fi.absolutePath();
    if (QDir(parentDir).exists())
        m_fileWatcher->addPath(parentDir);
}

void Backend::handleWatchedFileChanged() {
    if (m_demoMode || m_workspaces.isEmpty())
        return;
    WorkspaceData &ws = currentWorkspace();
    const QString path = m_singleFileMode ? m_singleFilePath : ws.filePath;
    if (path.isEmpty() || path.startsWith(QStringLiteral(":/")))
        return;

    const QFileInfo fi(path);
    if (!fi.exists()) {
        if (ws.linked && !ws.missing) {
            ws.missing = true;
            ws.readOnly = true;
            rebuildWorkspacesList();
        }
        return;
    }

    const QString diskHash = fileContentHash(path);
    if (diskHash.isEmpty())
        return;
    if (!ws.missing && !m_workspaceReloadFailed && diskHash == ws.contentHash) {
        syncFileWatcher();
        return;
    }
    if (m_workspaceConflict) {
        syncFileWatcher();
        return;
    }

    reloadActiveWorkspaceFromDisk(true);
}

bool Backend::reloadActiveWorkspaceFromDisk(bool fromWatcher) {
    WorkspaceData &ws = currentWorkspace();
    const QString path = m_singleFileMode ? m_singleFilePath : ws.filePath;
    if (path.isEmpty() || !QFile::exists(path)) {
        ws.missing = true;
        ws.readOnly = true;
        rebuildWorkspacesList();
        if (!fromWatcher)
            setRawError(tr("Workspace file is unavailable: %1").arg(path));
        return false;
    }

    WorkspaceData reloaded;
    QString err;
    if (!loadWorkspaceFile(path, &reloaded, &err) || reloaded.contentHash.isEmpty()) {
        m_workspaceReloadFailed = true;
        rebuildWorkspacesList();
        setRawError(err.isEmpty() ? tr("Workspace file is unavailable: %1").arg(path) : err);
        syncFileWatcher();
        return false;
    }

    for (int i = 0; i < m_workspaces.size(); ++i) {
        if (i == m_activeWorkspaceIndex || m_workspaces[i].missing)
            continue;
        if (m_workspaces[i].meta.id == reloaded.meta.id) {
            m_workspaceReloadFailed = true;
            setRawError(tr("A workspace with the same ID already exists (%1).").arg(m_workspaces[i].meta.name));
            return false;
        }
    }
    const QString prevSelected = m_selectedId;
    const QString prevCred = m_selectedCredentialId;
    reloaded.linked = ws.linked;
    reloaded.configuredReadOnly = ws.configuredReadOnly;
    reloaded.readOnly = ws.configuredReadOnly || isPathReadOnly(path);
    reloaded.missing = false;
    if (!m_singleFileMode) {
        AppState state;
        loadAppState(m_statePath, &state);
        const auto local = state.workspaceStates.constFind(reloaded.meta.id);
        if (reloaded.meta.id == ws.meta.id && m_pendingWorkspaceStates.contains(ws.meta.id)) {
            LocalWorkspaceState pending;
            captureLocalWorkspaceState(ws, pending);
            if (local != state.workspaceStates.constEnd()) {
                LocalWorkspaceState merged = local.value();
                mergeLocalWorkspaceState(merged, m_workspaceStates.value(ws.meta.id), pending);
                pending = std::move(merged);
                m_workspaceStates.insert(ws.meta.id, local.value());
            }
            applyLocalWorkspaceState(reloaded, pending, true, !reloaded.linked);
        } else {
            if (local != state.workspaceStates.constEnd())
                m_workspaceStates.insert(reloaded.meta.id, local.value());
            const bool hasSaved = m_workspaceStates.contains(reloaded.meta.id);
            applyLocalWorkspaceState(reloaded, m_workspaceStates.value(reloaded.meta.id), hasSaved, !reloaded.linked);
        }
    }
    cancelReachability();
    ws = reloaded;
    m_workspaceConflict = false;
    m_workspaceReloadFailed = false;
    m_undoStack.clear();
    m_redoStack.clear();
    if (fromWatcher) {
        m_selectedId = prevSelected;
        m_selectedCredentialId = prevCred;
    }
    emit historyChanged();
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    syncDiscoveryWorkspace();
    emit columnWidthsChanged();
    syncFileWatcher();
    setStatus(StatusKind::WorkspaceReloaded, false, {ws.meta.name});
    return true;
}

void Backend::activateWorkspace(const std::function<void(AppState &)> &update) {
    m_workspaceConflict = false;
    m_workspaceReloadFailed = false;
    cancelReachability();
    m_undoStack.clear();
    m_redoStack.clear();
    flushPendingKeyringRemovals(true);
    m_groupFilter = QStringLiteral("__all__");
    m_protocolFilter = QStringLiteral("all");
    m_deviceTypeFilter = QStringLiteral("all");
    m_searchQuery.clear();
    m_credentialSearchQuery.clear();
    m_selectedId.clear();
    m_selectedCredentialId.clear();
    m_collapsedGroups.clear();
    m_collapsedSections.clear();
    if (!saveState([&](AppState &state) {
        state.activeWorkspaceId = currentWorkspace().meta.id;
        if (update)
            update(state);
    }))
        m_pendingWorkspaceStates.insert(currentWorkspace().meta.id);
    emit historyChanged();
    emit filterChanged();
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    syncDiscoveryWorkspace();
    emit columnWidthsChanged();
    syncFileWatcher();
}

bool Backend::ensureWritable() {
    const WorkspaceData &ws = currentWorkspace();
    if (ws.missing) {
        setRawError(tr("Workspace file is unavailable: %1").arg(ws.filePath));
        return false;
    }
    if (ws.readOnly) {
        setRawError(tr("Workspace \"%1\" is read-only.").arg(ws.meta.name));
        return false;
    }
    if (workspaceConflict()) {
        setRawError(tr("Workspace file changed on disk. Reload or save a copy first."));
        return false;
    }
    return true;
}

WorkspaceData &Backend::currentWorkspace() {
    return m_workspaces[qBound(0, m_activeWorkspaceIndex, m_workspaces.size() - 1)];
}

const WorkspaceData &Backend::currentWorkspace() const {
    return m_workspaces[qBound(0, m_activeWorkspaceIndex, m_workspaces.size() - 1)];
}

int Backend::workspaceIndexById(const QString &id) const {
    for (int i = 0; i < m_workspaces.size(); ++i) {
        if (m_workspaces[i].meta.id == id)
            return i;
    }
    return -1;
}

int Backend::hostIndexById(const QString &id) const {
    const auto &hosts = currentWorkspace().hosts;
    for (int i = 0; i < hosts.size(); ++i) {
        if (hosts[i].id == id)
            return i;
    }
    return -1;
}

int Backend::credIndexById(const QString &id) const {
    const auto &creds = currentWorkspace().credentials;
    for (int i = 0; i < creds.size(); ++i) {
        if (creds[i].id == id)
            return i;
    }
    return -1;
}

void Backend::setToolFinder(ToolFinder finder) {
    m_toolFinder = finder ? std::move(finder) : defaultToolFinder();
    refreshTools();
}

void Backend::setLaunchRunner(LaunchRunner runner) {
    m_hasCustomLaunchRunner = static_cast<bool>(runner);
    m_launchRunner = runner ? std::move(runner) : defaultRunLaunch;
}

void Backend::setProbeTimeoutMs(int timeoutMs) {
    m_probeTimeoutMs = qBound(100, timeoutMs, 15000);
    m_defaults.probeTimeoutMs = qMax(200, m_probeTimeoutMs);
}

void Backend::setPrecheckEnabled(bool enabled) {
    m_precheckEnabled = enabled;
    m_defaults.precheckEnabled = enabled;
}

void Backend::loadDemoData() {
    m_demoMode = true;
    m_workspaces = demoWorkspaces();
    m_activeWorkspaceIndex = 0;
    const QList<int> fakeLatencies{12, 18, 6, -1, 4, 9, 24, -1, 3};
    const auto &hosts = currentWorkspace().hosts;
    m_probes.clear();
    for (int i = 0; i < hosts.size() && i < fakeLatencies.size(); ++i) {
        ProbeInfo info;
        if (fakeLatencies[i] >= 0) {
            info.state = ProbeState::Online;
            info.latencyMs = fakeLatencies[i];
        } else {
            info.state = (i == 3) ? ProbeState::Offline : ProbeState::Unknown;
        }
        m_probes.insert(hosts[i].id, info);
    }
    m_selectedId.clear();
    m_selectedCredentialId.clear();
    m_undoStack.clear();
    m_redoStack.clear();
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    emit columnWidthsChanged();
}

int Backend::sidebarWidth() const {
    return currentWorkspace().meta.sidebarWidth;
}

int Backend::inspectorWidth() const {
    return currentWorkspace().meta.inspectorWidth;
}

void Backend::setColumnWidths(int sidebarWidth, int inspectorWidth) {
    WorkspaceMeta &meta = currentWorkspace().meta;
    const int sw = WorkspaceMeta::clampSidebarWidth(sidebarWidth);
    const int iw = WorkspaceMeta::clampInspectorWidth(inspectorWidth);
    if (meta.sidebarWidth == sw && meta.inspectorWidth == iw)
        return;
    const int oldSidebar = meta.sidebarWidth;
    const int oldInspector = meta.inspectorWidth;
    meta.sidebarWidth = sw;
    meta.inspectorWidth = iw;
    if (!(m_singleFileMode ? save() : saveState())) {
        meta.sidebarWidth = oldSidebar;
        meta.inspectorWidth = oldInspector;
        if (!m_singleFileMode)
            setRawError(tr("Could not save workspace state."));
    }
    emit columnWidthsChanged();
}

static QString shortenedParentFolder(const QString &filePath) {
    if (filePath.isEmpty())
        return {};
    QString dir = QDir::fromNativeSeparators(QFileInfo(filePath).absolutePath());
    const QString home = QDir::fromNativeSeparators(QDir::homePath());
    if (!home.isEmpty() && (dir == home || dir.startsWith(home + QLatin1Char('/'))))
        dir = QStringLiteral("~") + dir.mid(home.size());
    return dir;
}

QVariantMap Backend::activeWorkspace() const {
    const WorkspaceData &ws = currentWorkspace();
    QVariantMap m = ws.meta.toVariantMap();
    m.insert(QStringLiteral("hostCount"), ws.hosts.size());
    m.insert(QStringLiteral("credentialCount"), ws.credentials.size());
    m.insert(QStringLiteral("filePath"), ws.filePath);
    m.insert(QStringLiteral("parentFolder"), ws.linked ? shortenedParentFolder(ws.filePath) : QString());
    m.insert(QStringLiteral("linked"), ws.linked);
    m.insert(QStringLiteral("readOnly"), ws.readOnly);
    m.insert(QStringLiteral("configuredReadOnly"), ws.configuredReadOnly);
    m.insert(QStringLiteral("missing"), ws.missing);
    m.insert(QStringLiteral("conflict"), workspaceConflict());
    return m;
}

QString Backend::activeWorkspaceId() const {
    return currentWorkspace().meta.id;
}

bool Backend::activeWorkspaceReadOnly() const {
    return currentWorkspace().readOnly;
}

bool Backend::activeWorkspaceLinked() const {
    return currentWorkspace().linked;
}

bool Backend::activeWorkspaceMissing() const {
    return currentWorkspace().missing;
}

int Backend::totalCount() const {
    return currentWorkspace().hosts.size();
}

int Backend::credentialCount() const {
    return currentWorkspace().credentials.size();
}

int Backend::favoriteCount() const {
    int count = 0;
    for (const Connection &c : currentWorkspace().hosts) {
        if (c.favorite)
            ++count;
    }
    return count;
}

int Backend::recentCount() const {
    int count = 0;
    for (const Connection &c : currentWorkspace().hosts) {
        if (!c.lastConnected.isEmpty())
            ++count;
    }
    return count;
}

QVariantMap Backend::hostToUiMap(const Connection &c) const {
    const WorkspaceData &ws = currentWorkspace();
    const ResolvedCredential resolved = ws.resolveCredential(c);
    const ProbeInfo probe = m_probes.value(c.id);
    QVariantMap map = c.toVariantMap();
    bool typeInferred = false;
    QString typeSourceKind;
    QString typeSourceLabel;
    const QString effType = ws.resolveDeviceType(c, &typeInferred, &typeSourceKind, &typeSourceLabel);
    map.insert(QStringLiteral("effectiveDeviceType"), effType);
    map.insert(QStringLiteral("deviceTypeInferred"), typeInferred);
    map.insert(QStringLiteral("deviceTypeSourceKind"), typeSourceKind);
    map.insert(QStringLiteral("deviceTypeSourceLabel"), typeSourceLabel);
    map.insert(QStringLiteral("resolvedCredential"), resolved.toVariantMap());
    map.insert(QStringLiteral("displayTarget"), c.displayTarget(resolved.username, resolved.domain));
    map.insert(QStringLiteral("copyText"), c.copyText(resolved.username, resolved.keyFile));
    map.insert(QStringLiteral("effectiveUsername"), resolved.username);
    map.insert(QStringLiteral("effectiveDomain"), resolved.domain);
    map.insert(QStringLiteral("effectiveKeyFile"), resolved.keyFile);
    map.insert(QStringLiteral("keyFileMissing"), isKeyFileMissingLocal(resolved.keyFile));
    map.insert(QStringLiteral("effectiveHasKeyringPassword"), resolved.hasKeyringPassword);
    map.insert(QStringLiteral("probeState"), probeStateString(static_cast<int>(probe.state)));
    map.insert(QStringLiteral("latencyMs"), probe.latencyMs);
    return map;
}

QVariantMap Backend::credToUiMap(const Credential &c) const {
    const WorkspaceData &ws = currentWorkspace();
    int resolvedHosts = 0;
    for (const Connection &h : ws.hosts) {
        if (ws.resolveCredential(h).credentialId == c.id)
            ++resolvedHosts;
    }
    QVariantMap map = c.toVariantMap();
    map.insert(QStringLiteral("usageCount"), ws.credentialUsageCount(c.id));
    map.insert(QStringLiteral("resolvedHostCount"), resolvedHosts);
    map.insert(QStringLiteral("isWorkspaceDefault"), ws.meta.defaultCredentialId == c.id);
    return map;
}

QVariantMap Backend::selectedConnection() const {
    const int idx = hostIndexById(m_selectedId);
    if (idx < 0)
        return {};
    return hostToUiMap(currentWorkspace().hosts[idx]);
}

QVariantMap Backend::selectedCredential() const {
    const int idx = credIndexById(m_selectedCredentialId);
    if (idx < 0)
        return {};
    QVariantMap map = credToUiMap(currentWorkspace().credentials[idx]);
    map.insert(QStringLiteral("usage"), credentialUsage(m_selectedCredentialId));
    return map;
}

QVariantMap Backend::availableTools() const {
    const bool hasFreeRdp = true; // Built-in libfreerdp3 viewer is compiled directly into uplink.
    const bool hasSsh = !m_toolFinder(QStringLiteral("ssh")).isEmpty();
    const bool hasVnc = true; // Built-in libvncclient viewer is compiled directly into uplink.
    const bool hasWeb = platform::canLaunchWeb(m_toolFinder);
    const bool hasKeyring = m_keyring && m_keyring->isAvailable();
    return {
        {QStringLiteral("ssh"), hasSsh},
        {QStringLiteral("rdp"), hasFreeRdp},
        {QStringLiteral("vnc"), hasVnc},
        {QStringLiteral("web"), hasWeb},
        {QStringLiteral("keyring"), hasKeyring},
    };
}

QString Backend::installPackageForProtocol(const QString &protocol) const {
    const QString p = protocol.toLower();
    if (p == QStringLiteral("ssh"))
        return QStringLiteral("openssh");
    if (p == QStringLiteral("web"))
        return QStringLiteral("chromium");
    if (p == QStringLiteral("keyring"))
        return QStringLiteral("libsecret");
    return {};
}

void Backend::installClientForProtocol(const QString &protocol) {
    const QString pkg = installPackageForProtocol(protocol);
    if (pkg.isEmpty())
        return;

    LaunchCommand cmd;
    const QString floater = m_toolFinder(QStringLiteral("omarchy-launch-floating-terminal-with-presentation"));
    const QString pkgAdd = m_toolFinder(QStringLiteral("omarchy-pkg-add"));
    const QString installBrowser = m_toolFinder(QStringLiteral("omarchy-install-browser"));

    if (!floater.isEmpty() && protocol.toLower() == QStringLiteral("web") && !installBrowser.isEmpty()) {
        cmd.program = floater;
        cmd.args = {installBrowser, QStringLiteral("chromium")};
    } else if (!floater.isEmpty() && !pkgAdd.isEmpty()) {
        cmd.program = floater;
        cmd.args = {pkgAdd, pkg};
    } else {
        const QString script = !pkgAdd.isEmpty()
            ? QStringLiteral("\"$1\" \"$2\"; code=$?; if [ \"$code\" -ne 0 ]; then printf '\\n[uplink] installer exited with status %s — press Enter to close ' \"$code\"; IFS= read -r _ || true; fi; exit \"$code\"")
            : QStringLiteral("sudo pacman -S --needed \"$1\"; code=$?; if [ \"$code\" -ne 0 ]; then printf '\\n[uplink] pacman exited with status %s — press Enter to close ' \"$code\"; IFS= read -r _ || true; fi; exit \"$code\"");
        const QStringList innerArgs = !pkgAdd.isEmpty()
            ? QStringList{QStringLiteral("sh"), QStringLiteral("-c"), script, QStringLiteral("_"), pkgAdd, pkg}
            : QStringList{QStringLiteral("sh"), QStringLiteral("-c"), script, QStringLiteral("_"), pkg};

        if (const QString tui = m_toolFinder(QStringLiteral("omarchy-launch-tui")); !tui.isEmpty()) {
            cmd.program = tui;
            cmd.args = {QStringLiteral("--app-id=org.omarchy.uplink.install"), QStringLiteral("--title=Install %1").arg(pkg)};
            cmd.args.append(innerArgs);
        } else if (const QString term = m_toolFinder(QStringLiteral("xdg-terminal-exec")); !term.isEmpty()) {
            cmd.program = term;
            cmd.args = {QStringLiteral("-e")};
            cmd.args.append(innerArgs);
        } else if (const QString foot = m_toolFinder(QStringLiteral("foot")); !foot.isEmpty()) {
            cmd.program = foot;
            cmd.args = {QStringLiteral("--app-id=org.omarchy.uplink.install"), QStringLiteral("-T"), QStringLiteral("Install %1").arg(pkg)};
            cmd.args.append(innerArgs);
        } else {
            const QString msg = tr("No terminal launcher found — run: omarchy install terminal foot.");
            setRawError(msg);
            emit launchFailed(QString(), pkg, protocol, msg);
            return;
        }
    }

    QString err;
    if (!m_launchRunner(cmd, {}, &err)) {
        setRawError(err);
        emit launchFailed(QString(), pkg, protocol, err);
        return;
    }
    setStatus(StatusKind::InstallingPackage, false, {pkg});
}

void Backend::refreshTools() {
    const QVariantMap current = availableTools();
    if (m_cachedTools != current) {
        m_cachedTools = current;
        emit toolsChanged();
    }
}

bool Backend::commitEdit(WorkspaceData before) {
    if (!save()) {
        currentWorkspace() = std::move(before);
        return false;
    }
    m_undoStack.append(std::move(before));
    if (m_undoStack.size() > kMaxUndoSnapshots)
        m_undoStack.removeFirst();
    m_redoStack.clear();
    flushPendingKeyringRemovals(false);
    emit historyChanged();
    return true;
}

bool Backend::isKeyringIdReferenced(const QString &id) const {
    auto inWorkspace = [&id](const WorkspaceData &ws) {
        for (const Credential &c : ws.credentials) {
            if (c.id == id && c.hasKeyringPassword)
                return true;
        }
        for (const Connection &h : ws.hosts) {
            if (h.id == id && h.hasKeyringPassword)
                return true;
        }
        return false;
    };
    if (inWorkspace(currentWorkspace()))
        return true;
    for (const WorkspaceData &ws : m_undoStack) {
        if (inWorkspace(ws))
            return true;
    }
    for (const WorkspaceData &ws : m_redoStack) {
        if (inWorkspace(ws))
            return true;
    }
    return false;
}

bool Backend::isKeyringIdInAnyWorkspace(const QString &id) const {
    bool hasMissingLinked = false;
    for (const WorkspaceData &ws : m_workspaces) {
        if (ws.missing) {
            hasMissingLinked = true;
            continue;
        }
        for (const Credential &c : ws.credentials) {
            if (c.id == id && c.hasKeyringPassword)
                return true;
        }
        for (const Connection &h : ws.hosts) {
            if (h.id == id && h.hasKeyringPassword)
                return true;
        }
    }
    if (hasMissingLinked) {
        // Keep secrets referenced by temporarily unmounted linked workspaces.
        for (auto it = m_workspaceStates.constBegin(); it != m_workspaceStates.constEnd(); ++it) {
            if (it.value().localKeyringIds.contains(id))
                return true;
        }
    }
    return false;
}

void Backend::flushPendingKeyringRemovals(bool forceAll, bool sync) {
    if (m_pendingKeyringRemovals.isEmpty())
        return;
    const QSet<QString> snapshot = m_pendingKeyringRemovals;
    for (const QString &id : snapshot) {
        if (forceAll) {
            if (isKeyringIdInAnyWorkspace(id)) {
                m_pendingKeyringRemovals.remove(id);
                continue;
            }
        } else if (isKeyringIdReferenced(id)) {
            continue;
        }
        m_pendingKeyringRemovals.remove(id);
        if (m_keyring && !m_demoMode) {
            if (sync)
                m_keyring->removeSync(id);
            else
                m_keyring->remove(id, [](bool, const QString &) {});
        }
    }
}

bool Backend::persistWorkspaceAfterKeyring(WorkspaceData &ws, bool isActive) {
    if (m_demoMode)
        return true;
    if (m_singleFileMode)
        return isActive ? save(false) : saveWorkspace(ws, false);
    if (ws.linked || !isActive) {
        auto &baseline = m_workspaceStates[ws.meta.id];
        const bool saved = updateWorkspaceState(m_statePath, ws, baseline, [&](AppState &state) {
            if (state.activeWorkspaceId.isEmpty())
                state.activeWorkspaceId = activeWorkspaceId();
        });
        if (!saved && !ws.missing)
            m_pendingWorkspaceStates.insert(ws.meta.id);
        else if (saved && !ws.missing)
            m_pendingWorkspaceStates.remove(ws.meta.id);
        return saved;
    }
    return save(false);
}

bool Backend::isDestinationOverwritingLoadedWorkspace(const QString &destPath) const {
    const QString canon = canonicalWorkspacePath(destPath);
    for (const WorkspaceData &ws : std::as_const(m_workspaces)) {
        if (!ws.filePath.isEmpty() && canonicalWorkspacePath(ws.filePath) == canon)
            return true;
    }
    return false;
}

bool Backend::save(bool reportError) {
    if (!saveWorkspace(currentWorkspace(), reportError, [this] { return saveState(); }))
        return false;
    syncFileWatcher();
    return true;
}

bool Backend::saveWorkspace(WorkspaceData &ws, bool reportError, const std::function<bool()> &writeState) {
    if (m_demoMode)
        return true;
    const QString path = m_singleFileMode ? m_singleFilePath : ws.filePath;
    const auto result = writeWorkspace(ws, path, m_singleFileMode, writeState);
    if (result.status == WorkspaceWriteStatus::StateError) {
        m_pendingWorkspaceStates.insert(ws.meta.id);
        refreshStatusText();
    } else if (!result.fileCommitted()) {
        reportWorkspaceWriteFailure(result, ws, reportError);
    }
    return result.fileCommitted();
}

void Backend::reportWorkspaceWriteFailure(const WorkspaceWriteResult &result, const WorkspaceData &ws,
                                         bool reportError) {
    if (result.status == WorkspaceWriteStatus::Changed && &ws == &currentWorkspace()) {
        m_workspaceConflict = true;
        emit workspacesChanged();
    }
    if (!reportError)
        return;
    switch (result.status) {
    case WorkspaceWriteStatus::Missing:
        setRawError(tr("Workspace file is unavailable: %1").arg(m_singleFileMode ? m_singleFilePath : ws.filePath));
        break;
    case WorkspaceWriteStatus::ReadOnly:
        setRawError(tr("Workspace \"%1\" is read-only.").arg(ws.meta.name));
        break;
    case WorkspaceWriteStatus::Changed:
        setRawError(tr("Workspace file changed on disk. Reload or save a copy first."));
        break;
    case WorkspaceWriteStatus::FileError:
        setRawError(result.error);
        break;
    case WorkspaceWriteStatus::Committed:
    case WorkspaceWriteStatus::StateError:
        break;
    }
}

void Backend::rebuildWorkspacesList() {
    m_workspaceList.clear();
    for (const WorkspaceData &ws : m_workspaces) {
        QVariantMap m = ws.meta.toVariantMap();
        m.insert(QStringLiteral("hostCount"), ws.hosts.size());
        m.insert(QStringLiteral("credentialCount"), ws.credentials.size());
        m.insert(QStringLiteral("filePath"), ws.filePath);
        m.insert(QStringLiteral("parentFolder"), ws.linked ? shortenedParentFolder(ws.filePath) : QString());
        m.insert(QStringLiteral("linked"), ws.linked);
        m.insert(QStringLiteral("readOnly"), ws.readOnly);
        m.insert(QStringLiteral("configuredReadOnly"), ws.configuredReadOnly);
        m.insert(QStringLiteral("missing"), ws.missing);
        m.insert(QStringLiteral("isActive"), ws.meta.id == currentWorkspace().meta.id);
        m_workspaceList.append(m);
    }
    emit workspacesChanged();
}

void Backend::rebuildCredentialsView() {
    const WorkspaceData &ws = currentWorkspace();
    m_allCredentials.clear();
    m_filteredCredentials.clear();

    QList<Credential> sorted = ws.credentials;
    std::sort(sorted.begin(), sorted.end(), [](const Credential &a, const Credential &b) {
        const int cmp = a.name.compare(b.name, Qt::CaseInsensitive);
        return cmp != 0 ? cmp < 0 : a.id < b.id;
    });

    bool selectedVisible = false;
    for (const Credential &c : sorted) {
        const QVariantMap m = credToUiMap(c);
        m_allCredentials.append(m);
        if (c.matchesSearch(m_credentialSearchQuery)) {
            m_filteredCredentials.append(m);
            if (c.id == m_selectedCredentialId)
                selectedVisible = true;
        }
    }

    const QString prev = m_selectedCredentialId;
    if (!selectedVisible) {
        m_selectedCredentialId = m_filteredCredentials.isEmpty()
            ? QString()
            : m_filteredCredentials.first().toMap().value(QStringLiteral("id")).toString();
    }

    emit credentialsChanged();
    if (prev != m_selectedCredentialId || selectedVisible)
        emit credentialSelectionChanged();
}

// --- Workspace CRUD ---

QString Backend::createWorkspace(const QString &name, const QString &color, const QString &notes) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        setRawError(tr("Workspace name cannot be empty."));
        return {};
    }
    WorkspaceData &prev = currentWorkspace();
    if (!m_demoMode && !m_singleFileMode && !prev.linked && !prev.filePath.isEmpty() && !QFile::exists(prev.filePath))
        save(false);
    WorkspaceData ws;
    ws.meta.id = Connection::newId();
    ws.meta.name = trimmed;
    ws.meta.color = WorkspaceMeta::colors().contains(color) ? color : QStringLiteral("blue");
    ws.meta.notes = notes;
    if (!m_singleFileMode) {
        QString candidate = workspaceSlugPath(m_workspacesDir, trimmed);
        int n = 2;
        while (QFile::exists(candidate)) {
            candidate = workspaceSlugPath(m_workspacesDir, QStringLiteral("%1-%2").arg(trimmed).arg(n++));
        }
        ws.filePath = candidate;
        if (!saveWorkspace(ws, true))
            return {};
    }

    m_workspaces.append(ws);
    m_activeWorkspaceIndex = m_workspaces.size() - 1;
    activateWorkspace();
    setStatus(StatusKind::WorkspaceCreated, false, {trimmed});
    return ws.meta.id;
}

bool Backend::updateWorkspace(const QString &id, const QString &name, const QString &color,
                              const QString &defaultCredentialId, const QString &notes) {
    const int idx = workspaceIndexById(id);
    if (idx < 0)
        return false;
    if (m_workspaces[idx].missing) {
        setRawError(tr("Workspace file is unavailable: %1").arg(m_workspaces[idx].filePath));
        return false;
    }
    if (m_workspaces[idx].readOnly) {
        setRawError(tr("Workspace \"%1\" is read-only.").arg(m_workspaces[idx].meta.name));
        return false;
    }
    if (idx == m_activeWorkspaceIndex && workspaceConflict()) {
        setRawError(tr("Workspace file changed on disk. Reload or save a copy first."));
        return false;
    }
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        setRawError(tr("Workspace name cannot be empty."));
        return false;
    }
    WorkspaceData &ws = m_workspaces[idx];
    const WorkspaceMeta previous = ws.meta;
    ws.meta.name = trimmed;
    if (WorkspaceMeta::colors().contains(color))
        ws.meta.color = color;
    ws.meta.defaultCredentialId = defaultCredentialId;
    ws.meta.notes = notes;
    const bool active = idx == m_activeWorkspaceIndex;
    const bool saved = active ? save() : (m_singleFileMode || saveWorkspace(ws, true));
    if (!saved) {
        ws.meta = previous;
        if (active)
            rebuildWorkspacesList();
        return false;
    }
    rebuildWorkspacesList();
    if (active) {
        rebuildCredentialsView();
        rebuildView();
    }
    setStatus(StatusKind::WorkspaceUpdated, false, {trimmed});
    return true;
}

bool Backend::deleteWorkspace(const QString &id) {
    if (m_workspaces.size() <= 1) {
        setRawError(tr("At least one workspace must remain."));
        return false;
    }
    const int idx = workspaceIndexById(id);
    if (idx < 0)
        return false;
    if (m_workspaces[idx].linked) {
        setRawError(tr("Linked workspaces must be unlinked, not deleted."));
        return false;
    }
    const WorkspaceData &workspace = idx == m_activeWorkspaceIndex ? currentWorkspace() : m_workspaces.at(idx);
    if (!m_demoMode && !m_singleFileMode) {
        const auto result = removeWorkspaceFile(workspace, workspace.filePath);
        if (!result.fileCommitted()) {
            reportWorkspaceWriteFailure(result, workspace, true);
            return false;
        }
    }
    const WorkspaceData removed = m_workspaces.takeAt(idx);
    m_workspaceStates.remove(removed.meta.id);
    m_pendingWorkspaceStates.remove(removed.meta.id);
    if (idx < m_activeWorkspaceIndex)
        --m_activeWorkspaceIndex;
    if (m_activeWorkspaceIndex >= m_workspaces.size())
        m_activeWorkspaceIndex = m_workspaces.size() - 1;
    if (m_keyring && !m_demoMode) {
        for (const Credential &c : removed.credentials) {
            if (c.hasKeyringPassword && !isKeyringIdInAnyWorkspace(c.id))
                m_keyring->remove(c.id, [](bool, const QString &) {});
        }
        for (const Connection &h : removed.hosts) {
            if (h.hasKeyringPassword && !isKeyringIdInAnyWorkspace(h.id))
                m_keyring->remove(h.id, [](bool, const QString &) {});
        }
    }
    activateWorkspace([&](AppState &state) { state.workspaceStates.remove(removed.meta.id); });
    setStatus(StatusKind::WorkspaceDeleted, false, {removed.meta.name});
    return true;
}

namespace {
FileFilter jsonFileFilter() {
    return {QCoreApplication::translate("PortalFilePicker", "Uplink Workspace JSON"), {QStringLiteral("*.json")}};
}

FileFilter sshConfigFileFilter() {
    return {QCoreApplication::translate("PortalFilePicker", "OpenSSH Config"),
            {QStringLiteral("config"), QStringLiteral("*.conf"), QStringLiteral("*")}};
}

FileFilter rtszFileFilter() {
    return {QCoreApplication::translate("PortalFilePicker", "Royal TS XML"), {QStringLiteral("*.rtsz")}};
}

FileFilter allFilesFilter() {
    return {QCoreApplication::translate("PortalFilePicker", "All files"), {QStringLiteral("*")}};
}

QString defaultDocumentsFolder() {
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QDir(docs).exists() ? docs : QDir::homePath();
}
} // namespace

void Backend::openLinkWorkspacePicker() {
    if (!m_picker)
        return;
    m_picker->showDialog({
        FileDialogRequest::Mode::Open,
        QCoreApplication::translate("PortalFilePicker", "Open Workspace"),
        QCoreApplication::translate("PortalFilePicker", "Open"),
        defaultDocumentsFolder(),
        {},
        QStringLiteral("link-workspace"),
        {jsonFileFilter(), allFilesFilter()},
    });
}

void Backend::openCreateSharedWorkspacePicker() {
    if (!m_picker)
        return;
    m_picker->showDialog({
        FileDialogRequest::Mode::Save,
        QCoreApplication::translate("PortalFilePicker", "Create Workspace File"),
        QCoreApplication::translate("PortalFilePicker", "Create"),
        defaultDocumentsFolder(),
        QStringLiteral("shared-workspace.uplink.json"),
        QStringLiteral("create-shared"),
        {jsonFileFilter(), allFilesFilter()},
    });
}

void Backend::openPickNewWorkspaceFile(const QString &suggestedName) {
    if (!m_picker)
        return;
    const QString slug = WorkspaceMeta::sanitizeSlug(suggestedName.isEmpty() ? QStringLiteral("workspace") : suggestedName);
    m_picker->showDialog({
        FileDialogRequest::Mode::Save,
        QCoreApplication::translate("PortalFilePicker", "Choose Workspace File"),
        QCoreApplication::translate("PortalFilePicker", "Select"),
        defaultDocumentsFolder(),
        slug + QStringLiteral(".uplink.json"),
        QStringLiteral("pick-new-shared"),
        {jsonFileFilter(), allFilesFilter()},
    });
}

void Backend::openMoveWorkspaceToSharedPicker() {
    if (!m_picker)
        return;
    const WorkspaceData &ws = currentWorkspace();
    if (ws.linked || ws.missing || m_singleFileMode)
        return;
    const QString slug = WorkspaceMeta::sanitizeSlug(ws.meta.name);
    m_moveWorkspaceId = ws.meta.id;
    m_picker->showDialog({
        FileDialogRequest::Mode::Save,
        QCoreApplication::translate("PortalFilePicker", "Move Workspace to File"),
        QCoreApplication::translate("PortalFilePicker", "Move"),
        defaultDocumentsFolder(),
        slug + QStringLiteral(".uplink.json"),
        QStringLiteral("move-shared"),
        {jsonFileFilter(), allFilesFilter()},
    });
}

void Backend::copyFilePath(const QString &path) {
    if (path.isEmpty())
        return;
    if (QClipboard *cb = QGuiApplication::clipboard())
        cb->setText(path);
    setStatus(StatusKind::Copied, false, {path});
}

bool Backend::saveNewExternalWorkspace(WorkspaceData &destination, const WorkspaceData *source) {
    const QString &path = destination.filePath;
    const bool managed = !m_demoMode && !m_singleFileMode;
    const bool hadBaseline = m_workspaceStates.contains(destination.meta.id);
    const LocalWorkspaceState previousBaseline = hadBaseline
        ? m_workspaceStates.value(destination.meta.id)
        : LocalWorkspaceState{};
    const bool destExistedBefore = QFile::exists(path);
    if (managed) {
        const QString canon = canonicalWorkspacePath(path);
        AppState existingState;
        loadAppState(m_statePath, &existingState);
        const bool existsAlready = std::any_of(existingState.linkedWorkspaces.cbegin(), existingState.linkedWorkspaces.cend(),
            [&](const LinkedWorkspaceEntry &entry) { return canonicalWorkspacePath(entry.path) == canon; });
        if (existsAlready) {
            setRawError(tr("Destination file is already used by another workspace (%1).").arg(path));
            return false;
        }
        bool alreadyLinked = false;
        auto &baseline = m_workspaceStates[destination.meta.id];
        if (!updateWorkspaceState(m_statePath, destination, baseline, [&](AppState &state) {
            alreadyLinked = std::any_of(state.linkedWorkspaces.cbegin(), state.linkedWorkspaces.cend(),
                [&](const LinkedWorkspaceEntry &entry) { return canonicalWorkspacePath(entry.path) == canon; });
            if (!alreadyLinked) {
                state.linkedWorkspaces.append({path, false});
                if (state.activeWorkspaceId.isEmpty())
                    state.activeWorkspaceId = activeWorkspaceId();
            }
        })) {
            if (hadBaseline)
                m_workspaceStates.insert(destination.meta.id, previousBaseline);
            else
                m_workspaceStates.remove(destination.meta.id);
            setRawError(tr("Could not save workspace state."));
            return false;
        }
        if (alreadyLinked) {
            if (hadBaseline)
                m_workspaceStates.insert(destination.meta.id, previousBaseline);
            else
                m_workspaceStates.remove(destination.meta.id);
            setRawError(tr("Destination file is already used by another workspace (%1).").arg(path));
            return false;
        }
    }

    const auto cancelRegistration = [&] {
        if (managed) {
            if (hadBaseline)
                m_workspaceStates.insert(destination.meta.id, previousBaseline);
            else
                m_workspaceStates.remove(destination.meta.id);
            if (!updateAppState(m_statePath, [&](AppState &state) {
                removeLinkedEntry(state, path);
                if (!source)
                    state.workspaceStates.remove(destination.meta.id);
            })) {
                setRawError(m_statusMessage + QLatin1Char('\n')
                            + tr("Could not undo workspace registration for %1.").arg(path));
            }
        }
    };
    if (source && workspaceFileChanged(*source, source->filePath)) {
        reportWorkspaceWriteFailure({WorkspaceWriteStatus::Changed, {}}, *source, true);
        cancelRegistration();
        return false;
    }
    const auto written = writeWorkspace(destination, path, false);
    if (!written.fileCommitted()) {
        reportWorkspaceWriteFailure(written, destination, true);
        cancelRegistration();
        return false;
    }

    if (source) {
        const auto removed = removeWorkspaceFile(*source, source->filePath);
        if (!removed.fileCommitted()) {
            if (!destExistedBefore)
                removeWorkspaceFile(destination, path);
            setRawError(tr("Workspace copied to %1, but the original file could not be removed.").arg(path));
            cancelRegistration();
            return false;
        }
    }
    m_pendingWorkspaceStates.remove(destination.meta.id);
    return true;
}

bool Backend::moveWorkspaceToSharedFile(const QString &id, const QString &destPath, bool overwrite) {
    if (m_demoMode || m_singleFileMode)
        return false;
    const int idx = workspaceIndexById(id);
    if (idx < 0)
        return false;
    WorkspaceData &ws = m_workspaces[idx];
    if (ws.linked) {
        setRawError(tr("Workspace is already an external file."));
        return false;
    }
    if (ws.missing) {
        setRawError(tr("Workspace file is unavailable: %1").arg(ws.filePath));
        return false;
    }
    if (workspaceFileChanged(ws, ws.filePath)) {
        setRawError(tr("Workspace file changed on disk. Reload or save a copy first."));
        return false;
    }

    QString expanded = expandUserPath(destPath);
    if (expanded.isEmpty()) {
        setRawError(tr("Workspace file path cannot be empty."));
        return false;
    }
    if (!expanded.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
        expanded.append(QStringLiteral(".json"));

    const QString canon = canonicalWorkspacePath(expanded);
    if (!m_workspacesDir.isEmpty()) {
        const QString wsDirCanon = canonicalWorkspacePath(m_workspacesDir);
        if (canon.startsWith(wsDirCanon + QLatin1Char('/'))) {
            setRawError(tr("Choose a location outside the local workspaces folder."));
            return false;
        }
    }
    if (QFile::exists(expanded)) {
        if (!overwrite) {
            setRawError(tr("Destination file already exists. Choose a new file name."));
            return false;
        }
        // Refuse to clobber a file actively linked to a different workspace.
        for (const WorkspaceData &other : std::as_const(m_workspaces)) {
            if (other.meta.id != ws.meta.id && !other.missing
                && canonicalWorkspacePath(other.filePath) == canon) {
                setRawError(tr("Destination file is already used by another workspace (%1).").arg(other.meta.name));
                return false;
            }
        }
    }

    WorkspaceData destination = ws;
    destination.filePath = QFileInfo(expanded).absoluteFilePath();
    destination.linked = true;
    destination.configuredReadOnly = false;
    destination.readOnly = isPathReadOnly(destination.filePath);
    destination.contentHash = overwrite ? fileContentHash(destination.filePath) : QString();
    if (!saveNewExternalWorkspace(destination, &ws))
        return false;
    ws = std::move(destination);

    if (idx == m_activeWorkspaceIndex) {
        m_undoStack.clear();
        m_redoStack.clear();
        emit historyChanged();
    }
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    if (idx == m_activeWorkspaceIndex)
        syncFileWatcher();
    setStatus(StatusKind::WorkspaceMovedShared, false, {ws.meta.name});
    return true;
}

QString Backend::createSharedWorkspace(const QString &path, const QString &name,
                                       const QString &color, const QString &notes) {
    if (m_demoMode || m_singleFileMode)
        return {};
    QString expanded = expandUserPath(path);
    if (expanded.isEmpty()) {
        setRawError(tr("Workspace file path cannot be empty."));
        return {};
    }
    if (!expanded.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
        expanded.append(QStringLiteral(".json"));

    const QString canon = canonicalWorkspacePath(expanded);
    if (!m_workspacesDir.isEmpty()) {
        const QString wsDirCanon = canonicalWorkspacePath(m_workspacesDir);
        if (canon.startsWith(wsDirCanon + QLatin1Char('/'))) {
            setRawError(tr("Choose a location outside the local workspaces folder."));
            return {};
        }
    }
    if (QFile::exists(expanded)) {
        // Existing file selected in Save dialog — link it safely instead of overwriting data.
        return linkWorkspace(expanded, false) ? currentWorkspace().meta.id : QString();
    }

    QString derivedName = name.trimmed();
    if (derivedName.isEmpty()) {
        derivedName = QFileInfo(expanded).completeBaseName();
        if (derivedName.endsWith(QStringLiteral(".uplink"), Qt::CaseInsensitive))
            derivedName.chop(7);
        derivedName.replace(QLatin1Char('-'), QLatin1Char(' '));
        derivedName.replace(QLatin1Char('_'), QLatin1Char(' '));
        derivedName = derivedName.trimmed();
        if (derivedName.isEmpty())
            derivedName = tr("Shared workspace");
    }

    WorkspaceData &prev = currentWorkspace();
    if (!m_demoMode && !m_singleFileMode && !prev.linked && !prev.filePath.isEmpty() && !QFile::exists(prev.filePath))
        save(false);

    WorkspaceData ws;
    ws.meta.id = Connection::newId();
    ws.meta.name = derivedName;
    ws.meta.color = WorkspaceMeta::colors().contains(color) ? color : QStringLiteral("green");
    ws.meta.notes = notes;
    ws.filePath = QFileInfo(expanded).absoluteFilePath();
    ws.linked = true;
    ws.configuredReadOnly = false;
    ws.readOnly = false;

    if (!saveNewExternalWorkspace(ws))
        return {};
    m_workspaces.append(ws);
    m_activeWorkspaceIndex = m_workspaces.size() - 1;
    activateWorkspace();
    setStatus(StatusKind::WorkspaceCreated, false, {ws.meta.name});
    return ws.meta.id;
}

bool Backend::linkWorkspace(const QString &path, bool readOnly) {
    if (m_demoMode || m_singleFileMode)
        return false;
    const QString expanded = expandUserPath(path);
    const QFileInfo fi(expanded);
    if (!fi.exists() || !fi.isFile()) {
        setRawError(tr("Workspace file not found: %1").arg(expanded));
        return false;
    }
    const QString canon = canonicalWorkspacePath(expanded);
    if (!m_workspacesDir.isEmpty()) {
        const QString wsDirCanon = canonicalWorkspacePath(m_workspacesDir);
        if (canon.startsWith(wsDirCanon + QLatin1Char('/'))) {
            setRawError(tr("File is already inside the local workspaces folder."));
            return false;
        }
    }
    for (const WorkspaceData &existing : std::as_const(m_workspaces)) {
        if (canonicalWorkspacePath(existing.filePath) == canon) {
            switchWorkspace(existing.meta.id);
            return true;
        }
    }
    WorkspaceData ws;
    QString err;
    if (!loadWorkspaceFile(expanded, &ws, &err)) {
        setRawError(err);
        return false;
    }
    for (const WorkspaceData &existing : std::as_const(m_workspaces)) {
        if (!existing.missing && existing.meta.id == ws.meta.id) {
            setRawError(tr("A workspace with the same ID already exists (%1).").arg(existing.meta.name));
            return false;
        }
    }
    ws.linked = true;
    ws.configuredReadOnly = readOnly;
    ws.readOnly = readOnly || isPathReadOnly(expanded);
    AppState state;
    loadAppState(m_statePath, &state);
    const bool hasSaved = state.workspaceStates.contains(ws.meta.id);
    applyLocalWorkspaceState(ws, state.workspaceStates.value(ws.meta.id), hasSaved, false);

    if (!saveState([&](AppState &state) { setLinkedEntry(state, fi.absoluteFilePath(), readOnly); })) {
        setRawError(tr("Could not save workspace state."));
        return false;
    }
    if (hasSaved)
        m_workspaceStates.insert(ws.meta.id, state.workspaceStates.value(ws.meta.id));
    m_workspaces.append(ws);
    m_activeWorkspaceIndex = m_workspaces.size() - 1;
    activateWorkspace();
    setStatus(StatusKind::WorkspaceLinked, false, {ws.meta.name});
    return true;
}

bool Backend::unlinkWorkspace(const QString &id) {
    if (m_workspaces.size() <= 1) {
        setRawError(tr("At least one workspace must remain."));
        return false;
    }
    const int idx = workspaceIndexById(id);
    if (idx < 0 || !m_workspaces[idx].linked)
        return false;
    const QString path = m_workspaces[idx].filePath;
    if (!saveState([&](AppState &state) { removeLinkedEntry(state, path); })) {
        setRawError(tr("Could not save workspace state."));
        return false;
    }
    const WorkspaceData removed = m_workspaces.takeAt(idx);
    if (idx < m_activeWorkspaceIndex)
        --m_activeWorkspaceIndex;
    if (m_activeWorkspaceIndex >= m_workspaces.size())
        m_activeWorkspaceIndex = m_workspaces.size() - 1;
    activateWorkspace();
    setStatus(StatusKind::WorkspaceUnlinked, false, {removed.meta.name});
    return true;
}

bool Backend::setWorkspaceReadOnly(const QString &id, bool readOnly) {
    const int idx = workspaceIndexById(id);
    if (idx < 0 || !m_workspaces[idx].linked)
        return false;
    WorkspaceData &ws = m_workspaces[idx];
    if (!saveState([&](AppState &state) { setLinkedEntry(state, ws.filePath, readOnly); })) {
        setRawError(tr("Could not save workspace state."));
        return false;
    }
    ws.configuredReadOnly = readOnly;
    ws.readOnly = ws.missing || readOnly || isPathReadOnly(ws.filePath);
    rebuildWorkspacesList();
    return true;
}

void Backend::reloadActiveWorkspace() {
    reloadActiveWorkspaceFromDisk(false);
}

void Backend::openSaveCopyPicker() {
    if (!m_picker)
        return;
    const QString slug = WorkspaceMeta::sanitizeSlug(currentWorkspace().meta.name);
    m_picker->showDialog({
        FileDialogRequest::Mode::Save,
        QCoreApplication::translate("PortalFilePicker", "Save Workspace Copy"),
        QCoreApplication::translate("PortalFilePicker", "Save copy"),
        m_workspacesDir.isEmpty() ? defaultWorkspacesDir() : m_workspacesDir,
        slug + QStringLiteral("-copy.json"),
        QStringLiteral("copy"),
        {jsonFileFilter(), allFilesFilter()},
    });
}

bool Backend::saveWorkspaceCopy(const QString &destPath) {
    const QString expanded = expandUserPath(destPath);
    if (isDestinationOverwritingLoadedWorkspace(expanded)) {
        setRawError(tr("Destination file is already used by an open workspace."));
        return false;
    }
    QString err;
    WorkspaceData copy = currentWorkspace();
    copy.meta.id = Connection::newId();
    SaveWorkspaceOptions opts;
    opts.omitKeyringFlags = true;
    opts.omitLocalFields = true;
    if (!saveWorkspaceFile(expanded, copy, &err, opts)) {
        setRawError(err);
        return false;
    }
    setStatus(StatusKind::Exported, false, {QFileInfo(expanded).fileName()}, copy.hosts.size());
    return true;
}

void Backend::switchWorkspace(const QString &id) {
    const int idx = workspaceIndexById(id);
    if (idx < 0 || idx == m_activeWorkspaceIndex)
        return;
    m_activeWorkspaceIndex = idx;
    if (!m_singleFileMode && !m_demoMode && !m_pendingWorkspaceStates.contains(id)) {
        AppState state;
        loadAppState(m_statePath, &state);
        const auto local = state.workspaceStates.constFind(id);
        if (local != state.workspaceStates.constEnd()) {
            WorkspaceData &ws = currentWorkspace();
            m_workspaceStates.insert(id, local.value());
            applyLocalWorkspaceState(ws, local.value(), true, !ws.linked);
        }
    }
    activateWorkspace();
    setStatus(StatusKind::WorkspaceSwitched, false, {currentWorkspace().meta.name});
    if (!m_singleFileMode)
        handleWatchedFileChanged();
}

bool Backend::selectWorkspaceTarget(const QString &workspaceRef) {
    const QString ref = workspaceRef.trimmed();
    int matchedWs = workspaceIndexById(workspaceRef);
    if (matchedWs < 0 && ref != workspaceRef && !ref.isEmpty())
        matchedWs = workspaceIndexById(ref);
    if (matchedWs >= 0) {
        switchWorkspace(m_workspaces[matchedWs].meta.id);
        return true;
    }
    if (ref.isEmpty())
        return false;
    for (int i = 0; i < m_workspaces.size(); ++i) {
        const WorkspaceData &ws = m_workspaces[i];
        const QString slug = QFileInfo(ws.filePath).completeBaseName();
        if (slug.compare(ref, Qt::CaseInsensitive) == 0
            || ws.meta.name.compare(ref, Qt::CaseInsensitive) == 0) {
            matchedWs = i;
            break;
        }
    }
    if (matchedWs < 0)
        return false;
    if (matchedWs != m_activeWorkspaceIndex)
        switchWorkspace(m_workspaces[matchedWs].meta.id);
    return true;
}

bool Backend::openConnectionTarget(const QString &workspaceRef, const QString &hostId) {
    const QString wantedId = hostId.trimmed();
    if (wantedId.isEmpty())
        return false;

    if (!workspaceRef.isEmpty() && !selectWorkspaceTarget(workspaceRef))
        return false;

    int hostIdx = hostIndexById(wantedId);
    if (hostIdx < 0 && workspaceRef.isEmpty()) {
        for (int i = 0; i < m_workspaces.size(); ++i) {
            for (int j = 0; j < m_workspaces[i].hosts.size(); ++j) {
                if (m_workspaces[i].hosts[j].id == wantedId) {
                    if (i != m_activeWorkspaceIndex)
                        switchWorkspace(m_workspaces[i].meta.id);
                    hostIdx = j;
                    break;
                }
            }
            if (hostIdx >= 0)
                break;
        }
    }
    if (hostIdx < 0)
        return false;

    jumpToHost(wantedId);
    connectById(wantedId);
    return true;
}

// --- Navigation & filters ---

void Backend::setViewMode(const QString &mode) {
    const QString norm = (mode == QStringLiteral("credentials")) ? QStringLiteral("credentials") : QStringLiteral("hosts");
    if (m_viewMode == norm)
        return;
    m_viewMode = norm;
    emit viewModeChanged();
}

void Backend::setSelectedId(const QString &id) {
    if (m_selectedId == id)
        return;
    m_selectedId = id;
    emit selectionChanged();
}

void Backend::setSelectedCredentialId(const QString &id) {
    if (m_selectedCredentialId == id)
        return;
    m_selectedCredentialId = id;
    emit credentialSelectionChanged();
}

void Backend::selectRelative(int delta) {
    if (m_viewMode == QStringLiteral("credentials")) {
        if (m_filteredCredentials.isEmpty())
            return;
        int current = 0;
        for (int i = 0; i < m_filteredCredentials.size(); ++i) {
            if (m_filteredCredentials[i].toMap().value(QStringLiteral("id")).toString() == m_selectedCredentialId) {
                current = i;
                break;
            }
        }
        const int next = qBound(0, current + delta, static_cast<int>(m_filteredCredentials.size()) - 1);
        setSelectedCredentialId(m_filteredCredentials[next].toMap().value(QStringLiteral("id")).toString());
        return;
    }

    QStringList visibleIds;
    visibleIds.reserve(m_hostRows.size());
    for (const QVariant &row : m_hostRows) {
        const QVariantMap m = row.toMap();
        if (m.value(QStringLiteral("rowType")).toString() == QStringLiteral("host"))
            visibleIds.append(m.value(QStringLiteral("id")).toString());
    }
    if (visibleIds.isEmpty())
        return;
    qsizetype current = visibleIds.indexOf(m_selectedId);
    const qsizetype next = current < 0
        ? (delta < 0 ? visibleIds.size() - 1 : 0)
        : qBound(qsizetype(0), current + delta, visibleIds.size() - 1);
    setSelectedId(visibleIds.at(next));
}

void Backend::setSearchQuery(const QString &query) {
    if (m_searchQuery == query)
        return;
    m_searchQuery = query;
    emit filterChanged();
    rebuildView();
}

void Backend::setCredentialSearchQuery(const QString &query) {
    if (m_credentialSearchQuery == query)
        return;
    m_credentialSearchQuery = query;
    emit filterChanged();
    rebuildCredentialsView();
}

void Backend::setProtocolFilter(const QString &protocol) {
    const QString normalized = protocol.isEmpty() ? QStringLiteral("all") : protocol.toLower();
    if (m_protocolFilter == normalized)
        return;
    m_protocolFilter = normalized;
    emit filterChanged();
    rebuildView();
}

void Backend::setDeviceTypeFilter(const QString &deviceType) {
    const QString raw = deviceType.trimmed().toLower();
    const QString normalized = (raw.isEmpty() || raw == QStringLiteral("all") || !Connection::deviceTypes().contains(raw))
        ? QStringLiteral("all")
        : raw;
    if (m_deviceTypeFilter == normalized)
        return;
    m_deviceTypeFilter = normalized;
    emit filterChanged();
    rebuildView();
}

void Backend::setGroupFilter(const QString &group) {
    const QString normalized = group.isEmpty() ? QStringLiteral("__all__") : group;
    if (m_groupFilter != normalized) {
        m_groupFilter = normalized;
        emit filterChanged();
        rebuildView();
    }
    setViewMode(QStringLiteral("hosts"));
}

void Backend::toggleGroupExpanded(const QString &groupPath) {
    if (m_collapsedGroups.contains(groupPath))
        m_collapsedGroups.remove(groupPath);
    else
        m_collapsedGroups.insert(groupPath);
    rebuildView();
}

void Backend::toggleSectionExpanded(const QString &sectionKey) {
    if (m_collapsedSections.contains(sectionKey))
        m_collapsedSections.remove(sectionKey);
    else
        m_collapsedSections.insert(sectionKey);
    rebuildView();
}

void Backend::setGroupDefaultCredential(const QString &groupPath, const QString &credentialId) {
    if (groupPath.isEmpty() || isReservedGroupFilter(groupPath) || !ensureWritable())
        return;
    WorkspaceData before = currentWorkspace();
    currentWorkspace().setGroupDefaultCredentialId(groupPath, credentialId);
    if (!commitEdit(std::move(before)))
        return;
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::GroupCredUpdated, false, {groupPath});
}

void Backend::setGroupDefaultDeviceType(const QString &groupPath, const QString &deviceType) {
    if (groupPath.isEmpty() || isReservedGroupFilter(groupPath) || !ensureWritable())
        return;
    WorkspaceData before = currentWorkspace();
    currentWorkspace().setGroupDefaultDeviceType(groupPath, deviceType);
    if (!commitEdit(std::move(before)))
        return;
    rebuildView();
    setStatus(StatusKind::GroupTypeUpdated, false, {groupPath});
}

QString Backend::createGroup(const QString &parentPath, const QString &name,
                             const QString &defaultCredentialId,
                             const QString &defaultDeviceType) {
    if (!ensureWritable())
        return {};
    QString cleanName = name.trimmed();
    cleanName.replace(QLatin1Char('/'), QLatin1Char('-'));
    if (cleanName.isEmpty()) {
        setRawError(tr("Folder name cannot be empty."));
        return {};
    }
    const QString cleanParent = (parentPath.isEmpty() || isReservedGroupFilter(parentPath))
        ? QString()
        : parentPath.trimmed();
    const QString fullPath = cleanParent.isEmpty()
        ? cleanName
        : QStringLiteral("%1 / %2").arg(cleanParent, cleanName);
    if (isReservedGroupFilter(fullPath)) {
        setRawError(tr("Folder name \"%1\" is reserved.").arg(fullPath));
        return {};
    }

    WorkspaceData &ws = currentWorkspace();
    for (const QString &existing : ws.allGroupPaths()) {
        if (existing.compare(fullPath, Qt::CaseInsensitive) == 0) {
            setRawError(tr("Folder \"%1\" already exists.").arg(fullPath));
            return {};
        }
    }

    const QString rawType = defaultDeviceType.trimmed().toLower();
    const QString cleanType = (rawType == QStringLiteral("auto") || !Connection::deviceTypes().contains(rawType))
        ? QString()
        : rawType;

    WorkspaceData before = currentWorkspace();
    ws.groups.append(GroupConfig{fullPath, defaultCredentialId.trimmed(), cleanType});
    if (!commitEdit(std::move(before)))
        return {};
    if (!cleanParent.isEmpty())
        m_collapsedGroups.remove(cleanParent);
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::GroupCreated, false, {fullPath});
    return fullPath;
}

bool Backend::renameGroup(const QString &oldPath, const QString &newName) {
    if (oldPath.isEmpty() || isReservedGroupFilter(oldPath) || !ensureWritable())
        return false;
    QString cleanLeaf = newName.trimmed();
    cleanLeaf.replace(QLatin1Char('/'), QLatin1Char('-'));
    if (cleanLeaf.isEmpty()) {
        setRawError(tr("Folder name cannot be empty."));
        return false;
    }

    const qsizetype lastSep = oldPath.lastIndexOf(QStringLiteral(" / "));
    const QString parent = lastSep < 0 ? QString() : oldPath.left(lastSep);
    const QString newPath = parent.isEmpty() ? cleanLeaf : QStringLiteral("%1 / %2").arg(parent, cleanLeaf);
    if (newPath == oldPath)
        return true;

    WorkspaceData &ws = currentWorkspace();
    const QStringList existing = ws.allGroupPaths();
    for (const QString &p : existing) {
        if (p.compare(newPath, Qt::CaseInsensitive) == 0) {
            setRawError(tr("Folder \"%1\" already exists.").arg(newPath));
            return false;
        }
    }

    WorkspaceData before = currentWorkspace();
    const QString oldPrefix = oldPath + QStringLiteral(" / ");
    const QString newPrefix = newPath + QStringLiteral(" / ");

    for (GroupConfig &g : ws.groups) {
        if (g.path == oldPath)
            g.path = newPath;
        else if (g.path.startsWith(oldPrefix))
            g.path = newPrefix + g.path.mid(oldPrefix.size());
    }
    for (Connection &h : ws.hosts) {
        if (h.group == oldPath)
            h.group = newPath;
        else if (h.group.startsWith(oldPrefix))
            h.group = newPrefix + h.group.mid(oldPrefix.size());
    }
    if (!commitEdit(std::move(before)))
        return false;
    if (m_groupFilter == oldPath)
        m_groupFilter = newPath;
    else if (m_groupFilter.startsWith(oldPrefix))
        m_groupFilter = newPrefix + m_groupFilter.mid(oldPrefix.size());

    QSet<QString> updatedCollapsed;
    for (const QString &c : std::as_const(m_collapsedGroups)) {
        if (c == oldPath)
            updatedCollapsed.insert(newPath);
        else if (c.startsWith(oldPrefix))
            updatedCollapsed.insert(newPrefix + c.mid(oldPrefix.size()));
        else
            updatedCollapsed.insert(c);
    }
    m_collapsedGroups = updatedCollapsed;

    emit filterChanged();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::GroupRenamed, false, {newPath});
    return true;
}

bool Backend::moveGroup(const QString &sourcePath, const QString &targetParentPath) {
    if (sourcePath.isEmpty() || isReservedGroupFilter(sourcePath) || !ensureWritable())
        return false;
    const QString cleanTarget = (targetParentPath.isEmpty() || isReservedGroupFilter(targetParentPath))
        ? QString()
        : targetParentPath.trimmed();

    if (cleanTarget == sourcePath || cleanTarget.startsWith(sourcePath + QStringLiteral(" / "))) {
        setRawError(tr("Cannot move a folder inside itself."));
        return false;
    }

    const qsizetype lastSep = sourcePath.lastIndexOf(QStringLiteral(" / "));
    const QString leaf = lastSep < 0 ? sourcePath : sourcePath.mid(lastSep + 3);
    const QString destPath = cleanTarget.isEmpty() ? leaf : QStringLiteral("%1 / %2").arg(cleanTarget, leaf);
    if (destPath == sourcePath)
        return true;

    WorkspaceData &ws = currentWorkspace();
    for (const QString &p : ws.allGroupPaths()) {
        if (p.compare(destPath, Qt::CaseInsensitive) == 0) {
            setRawError(tr("Folder \"%1\" already exists.").arg(destPath));
            return false;
        }
    }

    WorkspaceData before = currentWorkspace();
    const QString oldPrefix = sourcePath + QStringLiteral(" / ");
    const QString newPrefix = destPath + QStringLiteral(" / ");

    for (GroupConfig &g : ws.groups) {
        if (g.path == sourcePath)
            g.path = destPath;
        else if (g.path.startsWith(oldPrefix))
            g.path = newPrefix + g.path.mid(oldPrefix.size());
    }
    for (Connection &h : ws.hosts) {
        if (h.group == sourcePath)
            h.group = destPath;
        else if (h.group.startsWith(oldPrefix))
            h.group = newPrefix + h.group.mid(oldPrefix.size());
    }
    if (!commitEdit(std::move(before)))
        return false;
    if (m_groupFilter == sourcePath)
        m_groupFilter = destPath;
    else if (m_groupFilter.startsWith(oldPrefix))
        m_groupFilter = newPrefix + m_groupFilter.mid(oldPrefix.size());
    if (!cleanTarget.isEmpty())
        m_collapsedGroups.remove(cleanTarget);

    emit filterChanged();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::GroupMoved, false, {destPath});
    return true;
}

bool Backend::deleteGroup(const QString &groupPath) {
    if (groupPath.isEmpty() || isReservedGroupFilter(groupPath) || !ensureWritable())
        return false;
    WorkspaceData &ws = currentWorkspace();
    if (!ws.allGroupPaths().contains(groupPath))
        return false;

    const qsizetype lastSep = groupPath.lastIndexOf(QStringLiteral(" / "));
    const QString parentPath = lastSep < 0 ? QString() : groupPath.left(lastSep);
    const QString prefix = groupPath + QStringLiteral(" / ");

    WorkspaceData before = currentWorkspace();
    for (int i = ws.groups.size() - 1; i >= 0; --i) {
        if (ws.groups[i].path == groupPath || ws.groups[i].path.startsWith(prefix))
            ws.groups.removeAt(i);
    }
    for (Connection &h : ws.hosts) {
        if (h.group == groupPath || h.group.startsWith(prefix))
            h.group = parentPath;
    }
    if (!commitEdit(std::move(before)))
        return false;
    if (m_groupFilter == groupPath || m_groupFilter.startsWith(prefix))
        m_groupFilter = parentPath.isEmpty() ? QStringLiteral("__all__") : parentPath;
    m_collapsedGroups.remove(groupPath);

    emit filterChanged();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::GroupDeleted, false, {groupPath});
    return true;
}

bool Backend::moveConnectionToGroup(const QString &hostId, const QString &targetGroupPath) {
    if (!ensureWritable())
        return false;
    const int idx = hostIndexById(hostId);
    if (idx < 0)
        return false;
    const QString cleanGroup = (targetGroupPath.isEmpty() || isReservedGroupFilter(targetGroupPath))
        ? QString()
        : targetGroupPath.trimmed();
    if (currentWorkspace().hosts[idx].group == cleanGroup)
        return true;

    WorkspaceData before = currentWorkspace();
    currentWorkspace().hosts[idx].group = cleanGroup;
    if (!commitEdit(std::move(before)))
        return false;
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::HostMoved, false, {
        currentWorkspace().hosts[idx].name,
        cleanGroup.isEmpty() ? tr("Ungrouped") : cleanGroup,
    });
    return true;
}

int Backend::moveConnectionsToGroup(const QStringList &hostIds, const QString &targetGroupPath) {
    if (hostIds.isEmpty() || !ensureWritable())
        return 0;
    const QString cleanGroup = (targetGroupPath.isEmpty() || isReservedGroupFilter(targetGroupPath))
        ? QString()
        : targetGroupPath.trimmed();
    WorkspaceData &ws = currentWorkspace();
    WorkspaceData before = ws;
    int moved = 0;
    for (const QString &id : hostIds) {
        const int idx = hostIndexById(id);
        if (idx < 0)
            continue;
        if (ws.hosts[idx].group != cleanGroup) {
            ws.hosts[idx].group = cleanGroup;
            ++moved;
        }
    }
    if (moved == 0)
        return 0;
    if (!commitEdit(std::move(before)))
        return 0;
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::HostMoved, false, {
        tr("%Ln hosts", "", moved),
        cleanGroup.isEmpty() ? tr("Ungrouped") : cleanGroup,
    });
    return moved;
}

int Backend::setConnectionsDeviceType(const QStringList &hostIds, const QString &deviceType) {
    if (hostIds.isEmpty() || !ensureWritable())
        return 0;
    const QString clean = deviceType.trimmed().toLower();
    const QString normalized = (clean == QStringLiteral("auto") || !Connection::deviceTypes().contains(clean))
        ? QString()
        : clean;
    const QSet<QString> idSet(hostIds.begin(), hostIds.end());
    WorkspaceData &ws = currentWorkspace();
    WorkspaceData before = ws;
    int updated = 0;
    for (Connection &h : ws.hosts) {
        if (idSet.contains(h.id) && h.deviceType != normalized) {
            h.deviceType = normalized;
            ++updated;
        }
    }
    if (updated == 0)
        return 0;
    if (!commitEdit(std::move(before)))
        return 0;
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Updated, false, {tr("%Ln hosts", "", updated)});
    return updated;
}

int Backend::deleteConnections(const QStringList &hostIds) {
    if (hostIds.isEmpty() || !ensureWritable())
        return 0;
    const QSet<QString> idSet(hostIds.begin(), hostIds.end());
    WorkspaceData &ws = currentWorkspace();
    WorkspaceData before = ws;
    QStringList removedIds;
    QStringList removedKeyringIds;
    for (qsizetype i = ws.hosts.size() - 1; i >= 0; --i) {
        const Connection &h = ws.hosts[i];
        if (!idSet.contains(h.id))
            continue;
        removedIds.append(h.id);
        if (h.hasKeyringPassword)
            removedKeyringIds.append(h.id);
        ws.hosts.removeAt(i);
    }
    if (removedIds.isEmpty())
        return 0;
    if (!commitEdit(std::move(before)))
        return 0;
    for (const QString &id : std::as_const(removedIds))
        invalidateHostProbe(id);
    if (m_keyring && !m_demoMode) {
        for (const QString &id : std::as_const(removedKeyringIds))
            m_pendingKeyringRemovals.insert(id);
    }
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Deleted, false, {tr("%Ln hosts", "", static_cast<int>(removedIds.size()))});
    return static_cast<int>(removedIds.size());
}

void Backend::probeConnections(const QStringList &hostIds) {
    for (const QString &id : hostIds) {
        if (hostIndexById(id) >= 0 && !m_runningProbes.contains(id) && !m_probeQueue.contains(id))
            m_probeQueue.append(id);
    }
    startNextProbes(true);
}

QStringList Backend::probeHostsForIds(const QStringList &hostIds) const {
    QStringList hosts;
    QSet<QString> seen;
    for (const QString &id : hostIds) {
        const int idx = hostIndexById(id);
        if (idx < 0)
            continue;
        const QString h = currentWorkspace().hosts[idx].probeHost().trimmed();
        const QString key = h.toLower();
        if (!h.isEmpty() && !seen.contains(key)) {
            seen.insert(key);
            hosts.append(h);
        }
    }
    return hosts;
}

void Backend::setSortMode(const QString &mode) {
    if (m_sortMode == mode)
        return;
    m_sortMode = mode;
    emit filterChanged();
    rebuildView();
}

void Backend::clearFilters() {
    m_searchQuery.clear();
    m_protocolFilter = QStringLiteral("all");
    m_deviceTypeFilter = QStringLiteral("all");
    m_groupFilter = QStringLiteral("__all__");
    emit filterChanged();
    rebuildView();
}

// --- Host CRUD ---

QString Backend::addConnection(const QVariantMap &data, const QString &password) {
    if (!ensureWritable())
        return {};
    QVariantMap effective = data;
    const QString proto = effective.value(QStringLiteral("protocol"), m_defaults.defaultProtocol)
                              .toString()
                              .trimmed()
                              .toLower();
    if (!effective.contains(QStringLiteral("protocol")))
        effective.insert(QStringLiteral("protocol"), proto);
    if (!effective.contains(QStringLiteral("credentialMode"))) {
        if (proto == QStringLiteral("ssh"))
            effective.insert(QStringLiteral("credentialMode"), m_defaults.sshCredentialMode);
        else if (proto == QStringLiteral("rdp"))
            effective.insert(QStringLiteral("credentialMode"), m_defaults.rdpCredentialMode);
        else if (proto == QStringLiteral("vnc"))
            effective.insert(QStringLiteral("credentialMode"), m_defaults.vncCredentialMode);
    }
    if (proto == QStringLiteral("ssh") && !effective.contains(QStringLiteral("extraArgs")))
        effective.insert(QStringLiteral("extraArgs"), m_defaults.sshExtraArgs);
    if (proto == QStringLiteral("rdp")) {
        if (!effective.contains(QStringLiteral("fullscreen")))
            effective.insert(QStringLiteral("fullscreen"), m_defaults.rdpFullscreen);
        if (!effective.contains(QStringLiteral("dynamicRes")))
            effective.insert(QStringLiteral("dynamicRes"), m_defaults.rdpDynamicRes);
        if (!effective.contains(QStringLiteral("audio")))
            effective.insert(QStringLiteral("audio"), m_defaults.rdpAudio);
        if (!effective.contains(QStringLiteral("ignoreCert")))
            effective.insert(QStringLiteral("ignoreCert"), m_defaults.rdpIgnoreCert);
    } else if (proto == QStringLiteral("vnc")) {
        if (!effective.contains(QStringLiteral("ignoreCert")))
            effective.insert(QStringLiteral("ignoreCert"), m_defaults.vncIgnoreCert);
    } else if (proto == QStringLiteral("web")) {
        if (!effective.contains(QStringLiteral("useTls")))
            effective.insert(QStringLiteral("useTls"), m_defaults.webUseTls);
        if (!effective.contains(QStringLiteral("ignoreCert")))
            effective.insert(QStringLiteral("ignoreCert"), m_defaults.webIgnoreCert);
    }
    if (!effective.contains(QStringLiteral("port")) || effective.value(QStringLiteral("port")).toInt() <= 0) {
        const bool tls = effective.value(QStringLiteral("useTls"), true).toBool();
        const int configuredDefault = m_defaults.defaultPort(proto, tls);
        if (configuredDefault != Connection::defaultPort(proto, tls))
            effective.insert(QStringLiteral("port"), configuredDefault);
    }

    Connection c = Connection::fromVariantMap(effective);
    if (c.probeHost().isEmpty()) {
        setRawError(tr("Host cannot be empty."));
        return {};
    }
    c.id = Connection::newId();
    c.hasKeyringPassword = false;

    WorkspaceData before = currentWorkspace();
    currentWorkspace().hosts.append(c);
    if (!commitEdit(std::move(before)))
        return {};
    m_selectedId = c.id;
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Added, false, {c.name});

    if (!password.isEmpty() && c.credentialMode == QStringLiteral("custom")
        && protocolUsesKeyringPassword(c.protocol) && m_keyring && !m_demoMode) {
        const QString id = c.id;
        const QString wsId = currentWorkspace().meta.id;
        const QPointer<Backend> self(this);
        m_keyring->store(id, c.name, password, [self, id, wsId](bool ok, const QString &err) {
            if (!self)
                return;
            if (!ok) {
                self->setRawError(err);
                return;
            }
            const int wsIdx = self->workspaceIndexById(wsId);
            if (wsIdx < 0) {
                if (self->m_keyring && !self->m_demoMode)
                    self->m_keyring->remove(id, [](bool, const QString &) {});
                return;
            }
            WorkspaceData &ws = self->m_workspaces[wsIdx];
            auto it = std::find_if(ws.hosts.begin(), ws.hosts.end(),
                                   [&](const Connection &h) { return h.id == id; });
            if (it == ws.hosts.end() || it->credentialMode != QStringLiteral("custom")
                || !protocolUsesKeyringPassword(it->protocol)) {
                if (self->m_keyring && !self->m_demoMode)
                    self->m_keyring->remove(id, [](bool, const QString &) {});
                return;
            }
            it->hasKeyringPassword = true;
            const bool isActive = (wsIdx == self->m_activeWorkspaceIndex);
            self->persistWorkspaceAfterKeyring(ws, isActive);
            if (isActive) {
                self->rebuildView();
                self->setStatus(StatusKind::KeyringSaved, false, {it->name});
            }
        });
    }
    return c.id;
}

QObject *Backend::discovery() const {
    return m_discovery;
}

static QList<ExistingHostRef> buildExistingHostRefs(const WorkspaceData &ws) {
    QList<ExistingHostRef> refs;
    refs.reserve(ws.hosts.size());
    for (const Connection &h : ws.hosts) {
        refs.append(ExistingHostRef{
            h.id,
            h.name,
            h.probeHost(),
            h.protocol,
            h.effectivePort(),
            h.group,
            h.deviceType,
            ws.resolveDeviceType(h),
            h.notes,
        });
    }
    return refs;
}

void Backend::syncDiscoveryWorkspace() {
    if (!m_discovery || m_workspaces.isEmpty())
        return;
    const WorkspaceData &ws = currentWorkspace();
    m_syncingDiscovery = true;
    m_discovery->setWorkspaceContext(buildExistingHostRefs(ws), m_discoverySettings.value(ws.meta.id));
    m_syncingDiscovery = false;
}

void Backend::syncDiscoveryHosts() {
    if (!m_discovery || m_workspaces.isEmpty())
        return;
    m_discovery->setExistingHosts(buildExistingHostRefs(currentWorkspace()));
}

void Backend::persistDiscoverySettings() {
    if (m_syncingDiscovery || !m_discovery || m_workspaces.isEmpty())
        return;
    const QString wsId = currentWorkspace().meta.id;
    const DiscoverySettings ds = m_discovery->currentSettings();
    m_discoverySettings.insert(wsId, ds);
    if (!m_singleFileMode && !m_demoMode && !m_statePath.isEmpty()) {
        saveState([wsId, ds](AppState &state) {
            if (!ds.extendedPorts && ds.customPorts.isEmpty() && ds.ignoredHosts.isEmpty())
                state.discoverySettings.remove(wsId);
            else
                state.discoverySettings.insert(wsId, ds);
        });
    }
}

int Backend::importDiscoveredHosts(const QVariantList &entries, const QString &groupPath) {
    if (entries.isEmpty() || !ensureWritable())
        return 0;

    const QString cleanGroup = groupPath.startsWith(QStringLiteral("__")) ? QString() : groupPath.trimmed();
    WorkspaceData &ws = currentWorkspace();
    WorkspaceData before = ws;

    int imported = 0;
    QString firstNewId;
    for (const QVariant &v : entries) {
        const QVariantMap map = v.toMap();
        const QString ip = map.value(QStringLiteral("ip")).toString().trimmed();
        const QString proto = map.value(QStringLiteral("protocol")).toString().trimmed().toLower();
        if (ip.isEmpty() || !Connection::isValidProtocol(proto))
            continue;
        const bool useTls = map.value(QStringLiteral("useTls"), proto == QStringLiteral("web")).toBool();
        int port = map.value(QStringLiteral("port")).toInt(0);
        if (port < 1 || port > 65535)
            port = Connection::defaultPort(proto, useTls);

        // Skip duplicates already present in the workspace.
        bool exists = false;
        for (const Connection &h : std::as_const(ws.hosts)) {
            if (h.probeHost().compare(ip, Qt::CaseInsensitive) == 0
                && h.protocol == proto && h.effectivePort() == port) {
                exists = true;
                break;
            }
        }
        if (exists)
            continue;

        Connection c;
        c.id = Connection::newId();
        c.protocol = proto;
        c.host = (proto == QStringLiteral("web"))
            ? QStringLiteral("%1://%2%3")
                  .arg(useTls ? QStringLiteral("https") : QStringLiteral("http"), ip,
                       ((useTls && port == 443) || (!useTls && port == 80))
                           ? QString()
                           : QStringLiteral(":%1").arg(port))
            : ip;
        c.port = (proto == QStringLiteral("web")) ? 0 : port;
        c.useTls = useTls;
        const QString rawName = map.value(QStringLiteral("name")).toString().trimmed();
        c.name = rawName.isEmpty() ? ip : rawName;
        const QString entryGroup = map.contains(QStringLiteral("group"))
            ? map.value(QStringLiteral("group")).toString().trimmed()
            : cleanGroup;
        c.group = entryGroup.startsWith(QStringLiteral("__")) ? QString() : entryGroup;
        const QString dt = map.value(QStringLiteral("deviceType")).toString().trimmed().toLower();
        if (Connection::isValidDeviceType(dt))
            c.deviceType = dt;
        if (proto == QStringLiteral("ssh")) {
            c.credentialMode = m_defaults.sshCredentialMode;
            c.extraArgs = m_defaults.sshExtraArgs;
        } else if (proto == QStringLiteral("rdp")) {
            c.credentialMode = m_defaults.rdpCredentialMode;
            c.fullscreen = m_defaults.rdpFullscreen;
            c.dynamicRes = m_defaults.rdpDynamicRes;
            c.audio = m_defaults.rdpAudio;
            c.ignoreCert = m_defaults.rdpIgnoreCert;
        } else if (proto == QStringLiteral("vnc")) {
            c.credentialMode = m_defaults.vncCredentialMode;
            c.ignoreCert = m_defaults.vncIgnoreCert;
        } else if (proto == QStringLiteral("web")) {
            c.ignoreCert = m_defaults.webIgnoreCert;
        }

        ws.hosts.append(c);
        if (firstNewId.isEmpty())
            firstNewId = c.id;
        ++imported;
    }

    if (imported == 0)
        return 0;
    if (!commitEdit(std::move(before)))
        return 0;
    if (!firstNewId.isEmpty())
        m_selectedId = firstNewId;
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Imported, false, {}, imported);
    return imported;
}

int Backend::enrichDiscoveredHosts(const QVariantList &entries) {
    if (entries.isEmpty() || !ensureWritable())
        return 0;

    WorkspaceData &ws = currentWorkspace();
    WorkspaceData before = ws;
    int enriched = 0;
    QString firstId;

    for (const QVariant &v : entries) {
        const QVariantMap map = v.toMap();
        const QString id = map.value(QStringLiteral("id")).toString().trimmed();
        if (id.isEmpty())
            continue;
        auto it = std::find_if(ws.hosts.begin(), ws.hosts.end(),
                               [&](const Connection &h) { return h.id == id; });
        if (it == ws.hosts.end())
            continue;

        bool changed = false;
        const QString newType = map.value(QStringLiteral("deviceType")).toString().trimmed().toLower();
        if (!newType.isEmpty() && Connection::isValidDeviceType(newType) && it->deviceType.isEmpty()) {
            it->deviceType = newType;
            changed = true;
        }
        const QString newName = map.value(QStringLiteral("name")).toString().trimmed();
        if (!newName.isEmpty()) {
            const QString curName = it->name.trimmed();
            const QString curHost = it->probeHost();
            if (curName.isEmpty() || curName.compare(curHost, Qt::CaseInsensitive) == 0) {
                it->name = newName;
                changed = true;
            }
        }
        const QStringList noteLines = map.value(QStringLiteral("appendNotes")).toStringList();
        if (!noteLines.isEmpty()) {
            QStringList toAppend;
            const QString existingLower = it->notes.toLower();
            for (const QString &line : noteLines) {
                const QString clean = line.trimmed();
                const int colon = clean.indexOf(QLatin1Char(':'));
                const QString val = (colon >= 0 ? clean.mid(colon + 1) : clean).trimmed().toLower();
                if (!val.isEmpty() && !existingLower.contains(val))
                    toAppend.append(clean);
            }
            if (!toAppend.isEmpty()) {
                if (!it->notes.trimmed().isEmpty() && !it->notes.endsWith(QLatin1Char('\n')))
                    it->notes.append(QLatin1Char('\n'));
                it->notes.append(toAppend.join(QLatin1Char('\n')));
                changed = true;
            }
        }

        if (changed) {
            if (firstId.isEmpty())
                firstId = it->id;
            ++enriched;
        }
    }

    if (enriched == 0)
        return 0;
    if (!commitEdit(std::move(before)))
        return 0;
    if (!firstId.isEmpty())
        m_selectedId = firstId;
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Enriched, false, {}, enriched);
    return enriched;
}

bool Backend::updateConnection(const QString &id, const QVariantMap &data,
                               const QString &password, bool removePassword) {
    if (!ensureWritable())
        return false;
    const int idx = hostIndexById(id);
    if (idx < 0)
        return false;

    Connection updated = Connection::fromVariantMap(data, currentWorkspace().hosts[idx]);
    if (updated.probeHost().isEmpty()) {
        setRawError(tr("Host cannot be empty."));
        return false;
    }

    const bool hadKeyring = currentWorkspace().hosts[idx].hasKeyringPassword;
    const bool dropKeyring = removePassword
        || (hadKeyring && (updated.credentialMode != QStringLiteral("custom")
                           || !protocolUsesKeyringPassword(updated.protocol)));
    if (dropKeyring)
        updated.hasKeyringPassword = false;

    WorkspaceData before = currentWorkspace();
    const bool hostChanged = !sameEndpoint(updated, currentWorkspace().hosts[idx]);
    currentWorkspace().hosts[idx] = updated;
    if (!commitEdit(std::move(before)))
        return false;
    if (hostChanged)
        invalidateHostProbe(id);
    else if (m_launchingId == id)
        cancelPendingLaunch();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Updated, false, {updated.name});

    if (m_keyring && !m_demoMode) {
        const QString wsId = currentWorkspace().meta.id;
        const QPointer<Backend> self(this);
        if (dropKeyring && hadKeyring) {
            // Defer removal so Undo can still restore the host and its keyring secret.
            m_pendingKeyringRemovals.insert(id);
            setStatus(StatusKind::KeyringRemoved, false, {updated.name});
        } else if (!password.isEmpty() && updated.credentialMode == QStringLiteral("custom")
                   && protocolUsesKeyringPassword(updated.protocol)) {
            m_pendingKeyringRemovals.remove(id);
            m_keyring->store(id, updated.name, password, [self, id, wsId](bool ok, const QString &err) {
                if (!self)
                    return;
                if (!ok) {
                    self->setRawError(err);
                    return;
                }
                const int wsIdx = self->workspaceIndexById(wsId);
                if (wsIdx < 0) {
                    if (self->m_keyring && !self->m_demoMode)
                        self->m_keyring->remove(id, [](bool, const QString &) {});
                    return;
                }
                WorkspaceData &ws = self->m_workspaces[wsIdx];
                auto it = std::find_if(ws.hosts.begin(), ws.hosts.end(),
                                       [&](const Connection &h) { return h.id == id; });
                if (it == ws.hosts.end() || it->credentialMode != QStringLiteral("custom")
                    || !protocolUsesKeyringPassword(it->protocol)) {
                    if (self->m_keyring && !self->m_demoMode)
                        self->m_keyring->remove(id, [](bool, const QString &) {});
                    return;
                }
                it->hasKeyringPassword = true;
                const bool isActive = (wsIdx == self->m_activeWorkspaceIndex);
                self->persistWorkspaceAfterKeyring(ws, isActive);
                if (isActive) {
                    self->rebuildView();
                    self->setStatus(StatusKind::KeyringSaved, false, {it->name});
                }
            });
        }
    }
    return true;
}

bool Backend::deleteConnection(const QString &id) {
    if (!ensureWritable())
        return false;
    const int idx = hostIndexById(id);
    if (idx < 0)
        return false;

    const QString name = currentWorkspace().hosts[idx].name;
    const bool hadPassword = currentWorkspace().hosts[idx].hasKeyringPassword;
    WorkspaceData before = currentWorkspace();
    currentWorkspace().hosts.removeAt(idx);
    if (!commitEdit(std::move(before)))
        return false;
    invalidateHostProbe(id);
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Deleted, false, {name});

    if (hadPassword && m_keyring && !m_demoMode)
        m_pendingKeyringRemovals.insert(id);
    return true;
}

QString Backend::duplicateConnection(const QString &id) {
    if (!ensureWritable())
        return {};
    const int idx = hostIndexById(id);
    if (idx < 0)
        return {};

    Connection copy = currentWorkspace().hosts[idx];
    copy.id = Connection::newId();
    copy.name = tr("%1 (copy)").arg(copy.name);
    copy.hasKeyringPassword = false;
    copy.lastConnected.clear();

    WorkspaceData before = currentWorkspace();
    currentWorkspace().hosts.append(copy);
    if (!commitEdit(std::move(before)))
        return {};
    m_selectedId = copy.id;
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Duplicated, false, {copy.name});
    return copy.id;
}

void Backend::toggleFavorite(const QString &id) {
    const int idx = hostIndexById(id);
    if (idx < 0)
        return;
    if (currentWorkspace().missing) {
        ensureWritable();
        return;
    }
    if (!m_singleFileMode) {
        // Favorites are personal (stored in state.json), allowed even on read-only linked workspaces.
        bool &favorite = currentWorkspace().hosts[idx].favorite;
        favorite = !favorite;
        if (!saveState()) {
            favorite = !favorite;
            setRawError(tr("Could not save workspace state."));
            return;
        }
        rebuildView();
        return;
    }
    WorkspaceData before = currentWorkspace();
    currentWorkspace().hosts[idx].favorite = !currentWorkspace().hosts[idx].favorite;
    if (!commitEdit(std::move(before)))
        return;
    rebuildView();
}

// --- Centralized Credential CRUD ---

QString Backend::addCredential(const QVariantMap &data, const QString &secret) {
    if (!ensureWritable())
        return {};
    Credential c = Credential::fromVariantMap(data);
    if (c.name.isEmpty()) {
        setRawError(tr("Credential name cannot be empty."));
        return {};
    }
    c.id = Credential::newId();
    c.hasKeyringPassword = false;

    WorkspaceData before = currentWorkspace();
    currentWorkspace().credentials.append(c);
    if (!commitEdit(std::move(before)))
        return {};
    m_selectedCredentialId = c.id;
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::CredAdded, false, {c.name});

    if (!secret.isEmpty() && c.kind == QStringLiteral("password") && m_keyring && !m_demoMode) {
        const QString id = c.id;
        const QString wsId = currentWorkspace().meta.id;
        const QPointer<Backend> self(this);
        m_keyring->store(id, c.name, secret, [self, id, wsId](bool ok, const QString &err) {
            if (!self)
                return;
            if (!ok) {
                self->setRawError(err);
                return;
            }
            const int wsIdx = self->workspaceIndexById(wsId);
            if (wsIdx < 0) {
                if (self->m_keyring && !self->m_demoMode)
                    self->m_keyring->remove(id, [](bool, const QString &) {});
                return;
            }
            WorkspaceData &ws = self->m_workspaces[wsIdx];
            auto it = std::find_if(ws.credentials.begin(), ws.credentials.end(),
                                   [&](const Credential &cred) { return cred.id == id; });
            if (it == ws.credentials.end() || it->kind != QStringLiteral("password")) {
                if (self->m_keyring && !self->m_demoMode)
                    self->m_keyring->remove(id, [](bool, const QString &) {});
                return;
            }
            it->hasKeyringPassword = true;
            const bool isActive = (wsIdx == self->m_activeWorkspaceIndex);
            self->persistWorkspaceAfterKeyring(ws, isActive);
            if (isActive) {
                self->rebuildCredentialsView();
                self->rebuildView();
                self->setStatus(StatusKind::KeyringSaved, false, {it->name});
            }
        });
    }
    return c.id;
}

bool Backend::updateCredential(const QString &id, const QVariantMap &data,
                               const QString &secret, bool removeSecret) {
    if (!ensureWritable())
        return false;
    const int idx = credIndexById(id);
    if (idx < 0)
        return false;

    Credential updated = Credential::fromVariantMap(data, currentWorkspace().credentials[idx]);
    const bool hadKeyring = currentWorkspace().credentials[idx].hasKeyringPassword;
    const bool dropKeyring = removeSecret || (hadKeyring && updated.kind != QStringLiteral("password"));
    if (dropKeyring)
        updated.hasKeyringPassword = false;

    WorkspaceData before = currentWorkspace();
    currentWorkspace().credentials[idx] = updated;
    if (!commitEdit(std::move(before)))
        return false;
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::CredUpdated, false, {updated.name});

    if (m_keyring && !m_demoMode) {
        const QString wsId = currentWorkspace().meta.id;
        const QPointer<Backend> self(this);
        if (dropKeyring && hadKeyring) {
            // Defer removal so Undo can still restore the credential and its secret.
            m_pendingKeyringRemovals.insert(id);
            setStatus(StatusKind::KeyringRemoved, false, {updated.name});
        } else if (!secret.isEmpty() && updated.kind == QStringLiteral("password")) {
            m_pendingKeyringRemovals.remove(id);
            m_keyring->store(id, updated.name, secret, [self, id, wsId](bool ok, const QString &err) {
                if (!self)
                    return;
                if (!ok) {
                    self->setRawError(err);
                    return;
                }
                const int wsIdx = self->workspaceIndexById(wsId);
                if (wsIdx < 0) {
                    if (self->m_keyring && !self->m_demoMode)
                        self->m_keyring->remove(id, [](bool, const QString &) {});
                    return;
                }
                WorkspaceData &ws = self->m_workspaces[wsIdx];
                auto it = std::find_if(ws.credentials.begin(), ws.credentials.end(),
                                       [&](const Credential &cred) { return cred.id == id; });
                if (it == ws.credentials.end() || it->kind != QStringLiteral("password")) {
                    if (self->m_keyring && !self->m_demoMode)
                        self->m_keyring->remove(id, [](bool, const QString &) {});
                    return;
                }
                it->hasKeyringPassword = true;
                const bool isActive = (wsIdx == self->m_activeWorkspaceIndex);
                self->persistWorkspaceAfterKeyring(ws, isActive);
                if (isActive) {
                    self->rebuildCredentialsView();
                    self->rebuildView();
                    self->setStatus(StatusKind::KeyringSaved, false, {it->name});
                }
            });
        }
    }
    return true;
}

bool Backend::deleteCredential(const QString &id) {
    if (!ensureWritable())
        return false;
    const int idx = credIndexById(id);
    if (idx < 0)
        return false;

    const QString name = currentWorkspace().credentials[idx].name;
    const bool hadSecret = currentWorkspace().credentials[idx].hasKeyringPassword;
    WorkspaceData before = currentWorkspace();
    currentWorkspace().credentials.removeAt(idx);
    // Clean workspace/group defaults that referenced this credential.
    removeCredentialReferences(currentWorkspace(), id);
    if (!commitEdit(std::move(before)))
        return false;
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::CredDeleted, false, {name});

    if (hadSecret && m_keyring && !m_demoMode)
        m_pendingKeyringRemovals.insert(id);
    return true;
}

QString Backend::duplicateCredential(const QString &id) {
    if (!ensureWritable())
        return {};
    const int idx = credIndexById(id);
    if (idx < 0)
        return {};
    Credential copy = currentWorkspace().credentials[idx];
    copy.id = Credential::newId();
    copy.name = tr("%1 (copy)").arg(copy.name);
    copy.hasKeyringPassword = false;

    WorkspaceData before = currentWorkspace();
    currentWorkspace().credentials.append(copy);
    if (!commitEdit(std::move(before)))
        return {};
    m_selectedCredentialId = copy.id;
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::CredDuplicated, false, {copy.name});
    return copy.id;
}

QVariantMap Backend::credentialUsage(const QString &id) const {
    const WorkspaceData &ws = currentWorkspace();
    QVariantList hosts;
    QStringList groups;
    const bool isWorkspaceDefault = (ws.meta.defaultCredentialId == id);
    for (const GroupConfig &g : ws.groups) {
        if (g.defaultCredentialId == id)
            groups.append(g.path);
    }
    for (const Connection &h : ws.hosts) {
        const ResolvedCredential r = ws.resolveCredential(h);
        if (r.credentialId == id) {
            hosts.append(QVariantMap{
                {QStringLiteral("id"), h.id},
                {QStringLiteral("name"), h.name},
                {QStringLiteral("protocol"), h.protocol},
                {QStringLiteral("sourceKind"), r.sourceKind},
            });
        }
    }
    return {
        {QStringLiteral("isWorkspaceDefault"), isWorkspaceDefault},
        {QStringLiteral("groups"), groups},
        {QStringLiteral("hosts"), hosts},
        {QStringLiteral("directCount"), ws.credentialUsageCount(id)},
    };
}

void Backend::jumpToCredential(const QString &id) {
    if (id.isEmpty() || credIndexById(id) < 0)
        return;
    setSelectedCredentialId(id);
    setViewMode(QStringLiteral("credentials"));
}

void Backend::jumpToHost(const QString &id) {
    const int idx = hostIndexById(id);
    if (idx < 0)
        return;
    const Connection &c = currentWorkspace().hosts[idx];
    m_collapsedSections.remove(hostSectionKey(c, true));
    m_collapsedSections.remove(hostSectionKey(c, false));
    clearFilters();
    setSelectedId(id);
    setViewMode(QStringLiteral("hosts"));
}

// --- Undo / Redo ---

static void restoreWorkspaceSnapshot(WorkspaceData &dst, WorkspaceData snapshot, bool preservePersonalFields) {
    const QString liveFilePath = dst.filePath;
    const WorkspaceMeta liveMeta = dst.meta;
    const QString liveHash = dst.contentHash;
    const QDateTime liveMtime = dst.lastModified;
    const bool liveLinked = dst.linked;
    const bool liveReadOnly = dst.readOnly;
    const bool liveCfgRo = dst.configuredReadOnly;
    const bool liveMissing = dst.missing;

    // Preserve out-of-undo personal (in multi-workspace mode) and async keyring state.
    QHash<QString, std::pair<bool, QString>> liveHostState;
    if (preservePersonalFields) {
        for (const Connection &h : std::as_const(dst.hosts))
            liveHostState.insert(h.id, {h.favorite, h.lastConnected});
    }
    QHash<QString, bool> liveHostKeyring;
    for (const Connection &h : std::as_const(dst.hosts))
        liveHostKeyring.insert(h.id, h.hasKeyringPassword);
    QHash<QString, bool> liveCredKeyring;
    for (const Credential &c : std::as_const(dst.credentials))
        liveCredKeyring.insert(c.id, c.hasKeyringPassword);

    dst = std::move(snapshot);
    dst.filePath = liveFilePath;
    dst.meta = liveMeta;
    dst.contentHash = liveHash;
    dst.lastModified = liveMtime;
    dst.linked = liveLinked;
    dst.readOnly = liveReadOnly;
    dst.configuredReadOnly = liveCfgRo;
    dst.missing = liveMissing;

    for (Connection &h : dst.hosts) {
        if (preservePersonalFields) {
            if (auto it = liveHostState.constFind(h.id); it != liveHostState.constEnd()) {
                h.favorite = it.value().first;
                h.lastConnected = it.value().second;
            }
        }
        if (liveHostKeyring.value(h.id, false))
            h.hasKeyringPassword = true;
    }
    for (Credential &c : dst.credentials) {
        if (liveCredKeyring.value(c.id, false))
            c.hasKeyringPassword = true;
    }
}

void Backend::undo() {
    if (m_undoStack.isEmpty() || !ensureWritable())
        return;
    WorkspaceData before = currentWorkspace();
    restoreWorkspaceSnapshot(currentWorkspace(), m_undoStack.last(), !m_singleFileMode);
    if (!save()) {
        currentWorkspace() = std::move(before);
        return;
    }
    m_undoStack.removeLast();
    invalidateRestoredProbes(before);
    m_redoStack.append(std::move(before));
    flushPendingKeyringRemovals(false);
    emit historyChanged();
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Undone);
}

void Backend::redo() {
    if (m_redoStack.isEmpty() || !ensureWritable())
        return;
    WorkspaceData before = currentWorkspace();
    restoreWorkspaceSnapshot(currentWorkspace(), m_redoStack.last(), !m_singleFileMode);
    if (!save()) {
        currentWorkspace() = std::move(before);
        return;
    }
    m_redoStack.removeLast();
    invalidateRestoredProbes(before);
    m_undoStack.append(std::move(before));
    flushPendingKeyringRemovals(false);
    emit historyChanged();
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Redone);
}

// --- Connect & Probe ---

void Backend::connectSelected(bool force) {
    if (!m_selectedId.isEmpty())
        connectById(m_selectedId, force);
}

void Backend::connectById(const QString &id, bool force) {
    startConnectFlow(id, force, false);
}

void Backend::connectRdpPrompted(const QString &id, bool force) {
    startConnectFlow(id, force, true);
}

QVariantMap Backend::buildRdpPromptInfo(const Connection &conn, const ResolvedCredential &resolved,
                                        const QString &errorMessage) const {
    const ProbeInfo probe = m_probes.value(conn.id);
    const bool hasKeyringTool = availableTools().value(QStringLiteral("keyring")).toBool();
    return {
        {QStringLiteral("id"), conn.id},
        {QStringLiteral("name"), conn.name},
        {QStringLiteral("displayTarget"), conn.displayTarget(resolved.username, resolved.domain)},
        {QStringLiteral("host"), conn.probeHost()},
        {QStringLiteral("port"), conn.effectivePort()},
        {QStringLiteral("probeState"), probeStateString(static_cast<int>(probe.state))},
        {QStringLiteral("latencyMs"), probe.latencyMs},
        {QStringLiteral("username"), resolved.username},
        {QStringLiteral("domain"), resolved.domain},
        {QStringLiteral("sourceKind"), resolved.sourceKind},
        {QStringLiteral("sourceLabel"), resolved.sourceLabel},
        {QStringLiteral("credentialId"), resolved.credentialId},
        {QStringLiteral("credentialName"), resolved.credentialName},
        {QStringLiteral("hasKeyringPassword"), resolved.hasKeyringPassword},
        {QStringLiteral("canSaveKeyring"), !m_demoMode && hasKeyringTool},
        {QStringLiteral("errorMessage"), errorMessage},
    };
}

QString Backend::missingToolMessage(const QString &protocol, const QString &fallback) const {
    if (protocol == QStringLiteral("vnc"))
        return tr("No VNC client installed — run: omarchy pkg add tigervnc (or remmina / krdc).");
    if (protocol == QStringLiteral("ssh"))
        return tr("SSH client not installed — run: omarchy pkg add openssh.");
    if (protocol == QStringLiteral("web"))
        return tr("No browser launcher found — run: omarchy install browser chromium.");
    return fallback;
}

void Backend::cancelPendingLaunch() {
    ++m_launchGeneration;
    delete std::exchange(m_launchProbe, nullptr);
    if (!m_launchingId.isEmpty()) {
        const QString id = std::exchange(m_launchingId, {});
        if (!m_runningProbes.contains(id) && m_probes.value(id).state == ProbeState::Checking)
            m_probes.remove(id);
        emit launchingChanged();
    }
}

void Backend::startConnectFlow(const QString &id, bool force, bool forcePrompt) {
    const int idx = hostIndexById(id);
    if (idx < 0 || (m_launchingId == id && !force && !forcePrompt))
        return;

    cancelPendingLaunch();
    const Connection conn = currentWorkspace().hosts[idx];
    const ResolvedCredential resolved = currentWorkspace().resolveCredential(conn);
    const LaunchCommand checkCmd = buildLaunchCommand(conn, resolved, false, m_toolFinder);
    if (!checkCmd.isValid()) {
        const QString reason = missingToolMessage(conn.protocol, checkCmd.error);
        rebuildView();
        setRawError(reason);
        emit launchFailed(conn.id, conn.name, conn.protocol, reason);
        return;
    }

    m_launchingId = id;
    emit launchingChanged();
    // SSH handles ProxyJump and interactive diagnostics in its terminal.
    if (!m_precheckEnabled || force || conn.protocol == QStringLiteral("ssh")) {
        rebuildView();
        proceedAfterPrecheck(id, forcePrompt);
        return;
    }

    const QString host = conn.probeHost();
    const int port = conn.effectivePort();
    const quint64 gen = m_launchGeneration;
    const QPointer<Backend> self(this);
    m_probes.insert(id, {ProbeState::Checking, -1});
    m_launchProbe = startTcpProbe(this, host, port, m_probeTimeoutMs,
        [self, gen, conn, host, port, forcePrompt](const TcpProbeResult &result) {
            if (!self || self->m_launchGeneration != gen)
                return;
            self->m_launchProbe = nullptr;
            self->m_probes.insert(conn.id, {result.online() ? ProbeState::Online : ProbeState::Offline, result.latencyMs});
            self->rebuildView();
            if (self->m_launchGeneration != gen)
                return;
            if (result.online()) {
                self->proceedAfterPrecheck(conn.id, forcePrompt);
                return;
            }

            using Outcome = TcpProbeResult::Outcome;
            QString reason = result.detail;
            switch (result.outcome) {
            case Outcome::InvalidEndpoint: reason = tr("Host cannot be empty."); break;
            case Outcome::HostNotFound: reason = tr("Could not resolve host \"%1\".").arg(host); break;
            case Outcome::Refused: reason = tr("Connection refused on port %1.").arg(port); break;
            case Outcome::TimedOut:
                reason = tr("Timed out reaching %1:%2 — verify your network or VPN connection.").arg(host).arg(port);
                break;
            case Outcome::Online:
            case Outcome::SocketError:
                break;
            }
            self->cancelPendingLaunch();
            const QString display = conn.protocol == QStringLiteral("web")
                ? conn.targetUrl() : QStringLiteral("%1:%2").arg(host).arg(port);
            self->setRawError(tr("%1 is unreachable: %2").arg(conn.name, reason));
            emit self->launchUnreachable(conn.id, conn.name, conn.protocol, display, reason);
        });
    rebuildView();
    setStatus(StatusKind::Prechecking, false, {conn.name});
}

void Backend::proceedAfterPrecheck(const QString &id, bool forcePrompt) {
    const int idx = hostIndexById(id);
    if (idx < 0) {
        cancelPendingLaunch();
        return;
    }

    const Connection conn = currentWorkspace().hosts[idx];
    const ResolvedCredential resolved = currentWorkspace().resolveCredential(conn);
    const bool rdp = conn.protocol == QStringLiteral("rdp");
    const bool vnc = conn.protocol == QStringLiteral("vnc");
    const bool useKeyring = !forcePrompt && (vnc || (rdp && !resolved.username.isEmpty()))
        && resolved.hasKeyringPassword && !resolved.keyringId.isEmpty() && m_keyring && !m_demoMode;
    if (useKeyring) {
        const quint64 generation = m_launchGeneration;
        m_keyring->lookup(resolved.keyringId,
            [self = QPointer<Backend>(this), generation, id, resolved, rdp](bool ok, const QString &secret, const QString &error) {
                if (!self || self->m_launchGeneration != generation)
                    return;
                const int liveIndex = self->hostIndexById(id);
                self->cancelPendingLaunch();
                if (liveIndex < 0)
                    return;
                const Connection live = self->currentWorkspace().hosts[liveIndex];
                const ResolvedCredential current = self->currentWorkspace().resolveCredential(live);
                if (current.toVariantMap() != resolved.toVariantMap())
                    return;
                if (rdp && !ok && self->m_hasCustomLaunchRunner) {
                    emit self->rdpLoginRequested(id, self->buildRdpPromptInfo(
                        live, current, error.isEmpty() ? tr("No password found in keyring.") : error));
                } else {
                    self->launchWithPassword(live, current, ok ? secret : QString());
                }
            });
        return;
    }

    cancelPendingLaunch();
    if (rdp && (forcePrompt || m_hasCustomLaunchRunner))
        emit rdpLoginRequested(id, buildRdpPromptInfo(conn, resolved));
    else
        launchWithPassword(conn, resolved, {});
}

void Backend::storeSecretForHostOrCredential(const QString &hostId, const QString &username,
                                             const QString &domain, const QString &password,
                                             bool saveToKeyring,
                                             const QString &targetWorkspaceId) {
    if (!saveToKeyring || !m_keyring || m_demoMode || password.isEmpty())
        return;
    const int wsIdx = targetWorkspaceId.isEmpty() ? m_activeWorkspaceIndex : workspaceIndexById(targetWorkspaceId);
    if (wsIdx < 0)
        return;
    WorkspaceData &targetWs = m_workspaces[wsIdx];
    const bool isActive = (wsIdx == m_activeWorkspaceIndex);
    auto findHostIdx = [&]() -> int {
        for (int i = 0; i < targetWs.hosts.size(); ++i) {
            if (targetWs.hosts[i].id == hostId)
                return i;
        }
        return -1;
    };
    const int idx = findHostIdx();
    if (idx < 0)
        return;

    if (targetWs.missing || (m_singleFileMode && targetWs.readOnly)) {
        if (isActive)
            ensureWritable();
        return;
    }

    Connection conn = targetWs.hosts[idx];
    const ResolvedCredential resolved = targetWs.resolveCredential(conn);
    const QString cleanUser = username.trimmed();
    const QString cleanDomain = domain.trimmed();
    const QString wsId = targetWs.meta.id;

    auto findCredIdxIn = [](const WorkspaceData &ws, const QString &cid) -> int {
        for (int i = 0; i < ws.credentials.size(); ++i) {
            if (ws.credentials[i].id == cid)
                return i;
        }
        return -1;
    };

    if (!resolved.credentialId.isEmpty()
        && resolved.sourceKind != QStringLiteral("missing")
        && findCredIdxIn(targetWs, resolved.credentialId) >= 0
        && cleanUser == resolved.username
        && cleanDomain == resolved.domain) {
        const QString credId = resolved.credentialId;
        const QString credName = resolved.credentialName.isEmpty() ? conn.name : resolved.credentialName;
        const QPointer<Backend> self(this);
        m_keyring->store(credId, credName, password, [self, credId, wsId](bool ok, const QString &err) {
            if (!self)
                return;
            if (!ok) {
                self->setRawError(err);
                return;
            }
            const int targetIdx = self->workspaceIndexById(wsId);
            if (targetIdx < 0) {
                if (self->m_keyring && !self->m_demoMode)
                    self->m_keyring->remove(credId, [](bool, const QString &) {});
                return;
            }
            WorkspaceData &ws = self->m_workspaces[targetIdx];
            auto it = std::find_if(ws.credentials.begin(), ws.credentials.end(),
                                   [&](const Credential &c) { return c.id == credId; });
            if (it == ws.credentials.end()) {
                if (self->m_keyring && !self->m_demoMode)
                    self->m_keyring->remove(credId, [](bool, const QString &) {});
                return;
            }
            it->hasKeyringPassword = true;
            const bool activeNow = (targetIdx == self->m_activeWorkspaceIndex);
            self->persistWorkspaceAfterKeyring(ws, activeNow);
            if (activeNow) {
                self->rebuildCredentialsView();
                self->rebuildView();
            }
        });
        return;
    }

    if (cleanUser != resolved.username
        || cleanDomain != resolved.domain
        || !resolved.credentialId.isEmpty()
        || targetWs.hosts[idx].credentialMode != QStringLiteral("custom")) {
        if (targetWs.readOnly) {
            if (isActive)
                ensureWritable();
            return;
        }
        WorkspaceData before = targetWs;
        targetWs.hosts[idx].credentialMode = QStringLiteral("custom");
        targetWs.hosts[idx].credentialId.clear();
        targetWs.hosts[idx].username = cleanUser;
        targetWs.hosts[idx].domain = cleanDomain;
        targetWs.hosts[idx].keyFile.clear();
        if (isActive) {
            if (!commitEdit(std::move(before)))
                return;
            conn = targetWs.hosts[idx];
            rebuildCredentialsView();
            rebuildView();
        } else {
            if (!saveWorkspace(targetWs, false)) {
                targetWs = std::move(before);
                return;
            }
            conn = targetWs.hosts[idx];
        }
    }

    const QPointer<Backend> self(this);
    m_keyring->store(conn.id, conn.name, password, [self, hostId = conn.id, wsId](bool ok, const QString &err) {
        if (!self)
            return;
        if (!ok) {
            self->setRawError(err);
            return;
        }
        const int targetIdx = self->workspaceIndexById(wsId);
        if (targetIdx < 0) {
            if (self->m_keyring && !self->m_demoMode)
                self->m_keyring->remove(hostId, [](bool, const QString &) {});
            return;
        }
        WorkspaceData &ws = self->m_workspaces[targetIdx];
        auto it = std::find_if(ws.hosts.begin(), ws.hosts.end(),
                               [&](const Connection &h) { return h.id == hostId; });
        if (it == ws.hosts.end()) {
            if (self->m_keyring && !self->m_demoMode)
                self->m_keyring->remove(hostId, [](bool, const QString &) {});
            return;
        }
        it->hasKeyringPassword = true;
        const bool activeNow = (targetIdx == self->m_activeWorkspaceIndex);
        self->persistWorkspaceAfterKeyring(ws, activeNow);
        if (activeNow)
            self->rebuildView();
    });
}

void Backend::submitRdpCredentials(const QString &id, const QString &username,
                                   const QString &domain, const QString &password,
                                   bool saveToKeyring) {
    const int idx = hostIndexById(id);
    if (idx < 0 || currentWorkspace().hosts[idx].protocol != QStringLiteral("rdp"))
        return;
    const QString cleanUser = username.trimmed();
    const QString cleanDomain = domain.trimmed();
    if (cleanUser.isEmpty()) {
        setRawError(tr("Username is required."));
        return;
    }

    const Connection conn = currentWorkspace().hosts[idx];
    ResolvedCredential effective = currentWorkspace().resolveCredential(conn);
    effective.username = cleanUser;
    effective.domain = cleanDomain;

    if (launchWithPassword(conn, effective, password, true))
        storeSecretForHostOrCredential(id, cleanUser, cleanDomain, password, saveToKeyring);
}

void Backend::openRdpSession(const Connection &conn, const ResolvedCredential &resolved,
                             const QString &password) {
    const bool canSave = !m_demoMode && m_keyring && m_keyring->isAvailable();
    auto *session = new RdpSession(
        conn.id,
        conn.name.isEmpty() ? conn.probeHost() : conn.name,
        conn.probeHost(),
        conn.effectivePort(),
        resolved.username,
        resolved.domain,
        password,
        conn.ignoreCert,
        conn.fullscreen,
        conn.audio,
        conn.dynamicRes,
        canSave,
        this);
    const QString wsId = currentWorkspace().meta.id;
    connect(session, &RdpSession::saveCredentialsRequested, this,
            [this, wsId](const QString &hostId, const QString &user, const QString &domain,
                   const QString &pwd, bool saveFlag) {
                storeSecretForHostOrCredential(hostId, user, domain, pwd, saveFlag, wsId);
            });
    connect(session, &RdpSession::windowClosed, session, &QObject::deleteLater);
    connect(session, &RdpSession::stateChanged, this, [this, session, conn, wsId]() {
        updateViewerState(wsId, conn, session->state());
    });
    // RdpViewerWindow starts the session once window/fullscreen geometry settles.
    emit rdpSessionRequested(session);
}

void Backend::openVncSession(const Connection &conn, const ResolvedCredential &resolved,
                             const QString &password) {
    const bool canSave = !m_demoMode && m_keyring && m_keyring->isAvailable();
    auto *session = new VncSession(
        conn.id,
        conn.name.isEmpty() ? conn.probeHost() : conn.name,
        conn.probeHost(),
        conn.effectivePort(),
        resolved.username,
        password,
        conn.ignoreCert,
        canSave,
        this);
    const QString wsId = currentWorkspace().meta.id;
    connect(session, &VncSession::saveCredentialsRequested, this,
            [this, wsId](const QString &hostId, const QString &user, const QString &pwd, bool saveFlag) {
                storeSecretForHostOrCredential(hostId, user, {}, pwd, saveFlag, wsId);
            });
    connect(session, &VncSession::windowClosed, session, &QObject::deleteLater);
    connect(session, &VncSession::stateChanged, this, [this, session, conn, wsId]() {
        updateViewerState(wsId, conn, session->state());
    });
    // VncViewerWindow starts the session once the window is created cleanly.
    emit vncSessionRequested(session);
}

bool Backend::launchWithPassword(const Connection &conn, const ResolvedCredential &resolved,
                                 const QString &password, bool forceStdin) {
    const bool useStdin = (forceStdin || !password.isEmpty()) && conn.protocol == QStringLiteral("rdp");
    const LaunchCommand cmd = buildLaunchCommand(conn, resolved, useStdin, m_toolFinder);
    if (!cmd.isValid()) {
        const QString reason = missingToolMessage(conn.protocol, cmd.error);
        setRawError(reason);
        emit launchFailed(conn.id, conn.name, conn.protocol, reason);
        return false;
    }

    if (!m_hasCustomLaunchRunner && conn.protocol == QStringLiteral("vnc")) {
        openVncSession(conn, resolved, password);
        return true;
    }
    if (!m_hasCustomLaunchRunner && conn.protocol == QStringLiteral("rdp")) {
        openRdpSession(conn, resolved, password);
        return true;
    }

    QString error;
    const QByteArray payload = useStdin ? (password.toUtf8() + '\n') : QByteArray();
    const QString workspaceId = currentWorkspace().meta.id;
    if (!m_launchRunner(cmd, payload, &error)) {
        const QString reason = error.isEmpty() ? tr("Could not start %1.").arg(cmd.program) : error;
        setRawError(reason);
        emit launchFailed(conn.id, conn.name, conn.protocol, reason);
        return false;
    }

    recordConnected(workspaceId, conn);
    setStatus(StatusKind::Connected, false, {conn.name});
    emit launchSucceeded(conn.id, conn.protocol);
    return true;
}

void Backend::updateViewerState(const QString &workspaceId, const Connection &conn, const QString &state) {
    // Authentication and viewer errors do not establish TCP reachability.
    if (state != QStringLiteral("connected"))
        return;
    const int idx = hostIndexById(conn.id);
    if (currentWorkspace().meta.id == workspaceId && idx >= 0
        && sameEndpoint(currentWorkspace().hosts[idx], conn)) {
        m_probes.insert(conn.id, {ProbeState::Online, m_probes.value(conn.id).latencyMs});
        setStatus(StatusKind::Connected, false, {conn.name});
    }
    recordConnected(workspaceId, conn);
}

void Backend::recordConnected(const QString &workspaceId, const Connection &conn) {
    const int index = workspaceIndexById(workspaceId);
    if (index < 0)
        return;
    WorkspaceData &ws = m_workspaces[index];
    auto host = std::find_if(ws.hosts.begin(), ws.hosts.end(), [&](const Connection &candidate) {
        return candidate.id == conn.id && sameEndpoint(candidate, conn);
    });
    if (host == ws.hosts.end())
        return;

    host->lastConnected = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    if (index == m_activeWorkspaceIndex) {
        if (m_singleFileMode)
            save(false);
        else
            saveState();
        rebuildView();
    } else if (!m_singleFileMode && !m_demoMode) {
        updateWorkspaceState(m_statePath, ws, m_workspaceStates[workspaceId]);
    }
}

void Backend::cancelReachability(bool clearResults) {
    cancelPendingLaunch();
    m_probeNotifyTimer.stop();
    m_probeSelectionDirty = false;
    qDeleteAll(m_runningProbes);
    m_runningProbes.clear();
    m_probeQueue.clear();
    if (clearResults)
        m_probes.clear();
    else
        m_probes.removeIf([](QHash<QString, ProbeInfo>::iterator probe) {
            return probe.value().state == ProbeState::Checking;
        });
    m_batchCompleted = 0;
    m_batchOnline = 0;
    ++m_probeRevision;
    emit probeChanged();
}

void Backend::invalidateRestoredProbes(const WorkspaceData &before) {
    cancelReachability(false);
    for (const Connection &host : before.hosts) {
        if (!m_probes.contains(host.id))
            continue;
        const int index = hostIndexById(host.id);
        if (index < 0 || !sameEndpoint(host, currentWorkspace().hosts[index]))
            m_probes.remove(host.id);
    }
}

void Backend::invalidateHostProbe(const QString &id) {
    if (m_launchingId == id)
        cancelPendingLaunch();
    delete m_runningProbes.take(id);
    m_probeQueue.removeAll(id);
    const ProbeInfo prev = m_probes.take(id);
    applyProbeStateToView(id, prev.state, ProbeState::Unknown, -1);
    startNextProbes(false);
    if (m_runningProbes.isEmpty() && m_probeQueue.isEmpty()) {
        m_batchCompleted = 0;
        m_batchOnline = 0;
    }
    scheduleProbeNotify(true);
}

QString Backend::probeStateFor(const QString &id) const {
    return probeStateString(static_cast<int>(m_probes.value(id).state));
}

int Backend::probeLatencyFor(const QString &id) const {
    return m_probes.value(id).latencyMs;
}

int Backend::sectionOnlineCount(const QString &sectionKey) const {
    return m_sectionOnlineCounts.value(sectionKey);
}

void Backend::applyProbeStateToView(const QString &id, ProbeState prevState, ProbeState newState, int latencyMs) {
    if (id.isEmpty())
        return;
    const QString stateStr = probeStateString(static_cast<int>(newState));

    if (prevState != newState && (prevState == ProbeState::Online || newState == ProbeState::Online)) {
        const bool byProtocol = m_sortMode == QStringLiteral("protocol");
        if (byProtocol || m_sortMode == QStringLiteral("group")) {
            const int idx = hostIndexById(id);
            if (idx >= 0) {
                const QString key = hostSectionKey(currentWorkspace().hosts[idx], byProtocol);
                if (m_sectionOnlineCounts.contains(key)) {
                    const int delta = (newState == ProbeState::Online) ? 1 : -1;
                    const int nextCount = qMax(0, m_sectionOnlineCounts.value(key) + delta);
                    m_sectionOnlineCounts.insert(key, nextCount);
                    for (QVariant &rowVar : m_hostRows) {
                        QVariantMap row = rowVar.toMap();
                        if (row.value(QStringLiteral("rowType")).toString() == QStringLiteral("section")
                            && row.value(QStringLiteral("sectionKey")).toString() == key) {
                            row.insert(QStringLiteral("onlineCount"), nextCount);
                            rowVar = row;
                            break;
                        }
                    }
                }
            }
        }
    }

    for (QVariant &entryVar : m_filteredHosts) {
        QVariantMap map = entryVar.toMap();
        if (map.value(QStringLiteral("id")).toString() == id) {
            map.insert(QStringLiteral("probeState"), stateStr);
            map.insert(QStringLiteral("latencyMs"), latencyMs);
            entryVar = map;
            break;
        }
    }
    for (QVariant &rowVar : m_hostRows) {
        QVariantMap map = rowVar.toMap();
        if (map.value(QStringLiteral("rowType")).toString() == QStringLiteral("host")
            && map.value(QStringLiteral("id")).toString() == id) {
            map.insert(QStringLiteral("probeState"), stateStr);
            map.insert(QStringLiteral("latencyMs"), latencyMs);
            rowVar = map;
            break;
        }
    }
    if (id == m_selectedId)
        m_probeSelectionDirty = true;
}

void Backend::scheduleProbeNotify(bool immediate) {
    if (!immediate) {
        if (!m_probeNotifyTimer.isActive())
            m_probeNotifyTimer.start();
        return;
    }
    m_probeNotifyTimer.stop();
    ++m_probeRevision;
    emit probeChanged();
    if (m_probeSelectionDirty) {
        m_probeSelectionDirty = false;
        emit selectionChanged();
    }
}

void Backend::probeSelected() {
    if (hostIndexById(m_selectedId) >= 0 && !m_runningProbes.contains(m_selectedId)
        && !m_probeQueue.contains(m_selectedId))
        m_probeQueue.append(m_selectedId);
    startNextProbes(true);
}

void Backend::probeVisible() {
    for (const QVariant &v : m_filteredHosts) {
        const QString id = v.toMap().value(QStringLiteral("id")).toString();
        if (!id.isEmpty() && !m_runningProbes.contains(id) && !m_probeQueue.contains(id))
            m_probeQueue.append(id);
    }
    startNextProbes(true);
}

void Backend::startNextProbes(bool notify) {
    bool started = false;
    while (m_runningProbes.size() < kMaxConcurrentTcpProbes && !m_probeQueue.isEmpty()) {
        const QString id = m_probeQueue.takeFirst();
        const int idx = hostIndexById(id);
        if (idx < 0)
            continue;
        const Connection conn = currentWorkspace().hosts[idx];
        const ProbeState prevState = m_probes.value(id).state;
        m_probes.insert(id, {ProbeState::Checking, -1});
        applyProbeStateToView(id, prevState, ProbeState::Checking, -1);
        auto *probe = startTcpProbe(this, conn.probeHost(), conn.effectivePort(), m_probeTimeoutMs,
            [this, id, name = conn.name](const TcpProbeResult &result) {
                m_runningProbes.remove(id);
                const ProbeState prev = m_probes.value(id).state;
                const ProbeState next = result.online() ? ProbeState::Online : ProbeState::Offline;
                m_probes.insert(id, {next, result.latencyMs});
                applyProbeStateToView(id, prev, next, result.latencyMs);
                ++m_batchCompleted;
                if (result.online())
                    ++m_batchOnline;
                if (!m_probeQueue.isEmpty())
                    startNextProbes(false);
                if (!m_runningProbes.isEmpty() || !m_probeQueue.isEmpty()) {
                    scheduleProbeNotify(false);
                    return;
                }

                scheduleProbeNotify(true);
                const int completed = std::exchange(m_batchCompleted, 0);
                const int online = std::exchange(m_batchOnline, 0);
                if (completed == 1)
                    setStatus(StatusKind::ProbeDone, !result.online(), {name, QString::number(result.latencyMs)});
                else
                    setStatus(StatusKind::ProbeBatchDone, false, {}, online, completed);
            });
        m_runningProbes.insert(id, probe);
        started = true;
    }
    if (started && notify)
        scheduleProbeNotify(true);
}

void Backend::copyTarget(const QString &id) {
    const int idx = hostIndexById(id);
    if (idx < 0)
        return;
    const Connection &c = currentWorkspace().hosts[idx];
    const ResolvedCredential r = currentWorkspace().resolveCredential(c);
    const QString text = c.copyText(r.username, r.keyFile);
    if (auto *clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
    setStatus(StatusKind::Copied, false, {text});
}

// --- Import / Export ---

void Backend::openImportPicker(const QString &formatHint) {
    if (!m_picker) {
        setRawError(tr("File picker is not available."));
        return;
    }
    QString folder = defaultDocumentsFolder();
    if (formatHint == QStringLiteral("ssh")) {
        const QString sshDir = QDir::home().filePath(QStringLiteral(".ssh"));
        if (QDir(sshDir).exists())
            folder = sshDir;
    }
    QString title = QCoreApplication::translate("PortalFilePicker", "Import Workspace");
    QList<FileFilter> filters{jsonFileFilter(), rtszFileFilter(), sshConfigFileFilter(), allFilesFilter()};
    if (formatHint == QStringLiteral("rtsz")) {
        title = QCoreApplication::translate("PortalFilePicker", "Import Royal TS XML");
        filters = {rtszFileFilter(), allFilesFilter()};
    } else if (formatHint == QStringLiteral("ssh")) {
        title = QCoreApplication::translate("PortalFilePicker", "Import OpenSSH Config");
        filters = {sshConfigFileFilter(), allFilesFilter()};
    }
    m_picker->showDialog({
        FileDialogRequest::Mode::Open,
        title,
        QCoreApplication::translate("PortalFilePicker", "Import"),
        folder,
        {},
        formatHint,
        filters,
    });
}

void Backend::openExportPicker(const QString &format) {
    if (!m_picker) {
        setRawError(tr("File picker is not available."));
        return;
    }
    const QString slug = WorkspaceMeta::sanitizeSlug(currentWorkspace().meta.name);
    const bool isSsh = (format == QStringLiteral("ssh"));
    const QString fileName = isSsh
        ? QStringLiteral("%1-ssh-config").arg(slug)
        : QStringLiteral("%1.uplink.json").arg(slug);
    m_picker->showDialog({
        FileDialogRequest::Mode::Save,
        isSsh ? QCoreApplication::translate("PortalFilePicker", "Export OpenSSH Config")
              : QCoreApplication::translate("PortalFilePicker", "Export Workspace"),
        QCoreApplication::translate("PortalFilePicker", "Export"),
        QDir::homePath(),
        fileName,
        format,
        {isSsh ? sshConfigFileFilter() : jsonFileFilter(), allFilesFilter()},
    });
}

bool Backend::importFromPath(const QString &path, const QString &formatHint) {
    if (!ensureWritable())
        return false;
    WorkspaceData imported;
    ImportStats stats;
    QString err;
    if (!importWorkspaceOrConnections(path, formatHint, &imported, &stats, &err)) {
        setRawError(err);
        return false;
    }
    if (imported.hosts.isEmpty() && imported.credentials.isEmpty()) {
        setRawError(tr("No connections found in %1.").arg(path));
        return false;
    }

    WorkspaceData before = currentWorkspace();
    const QString firstHostId = imported.hosts.isEmpty() ? QString() : imported.hosts.first().id;
    mergeImportedWorkspace(currentWorkspace(), std::move(imported));
    if (!commitEdit(std::move(before)))
        return false;
    if (!firstHostId.isEmpty())
        m_selectedId = firstHostId;
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    if (stats.totalSkippedSecrets() > 0)
        setStatus(StatusKind::ImportedWithSkipped, false, {}, stats.imported, stats.totalSkippedSecrets());
    else if (stats.importedCredentials > 0)
        setStatus(StatusKind::ImportedWorkspace, false, {}, stats.imported, stats.importedCredentials);
    else
        setStatus(StatusKind::Imported, false, {}, stats.imported);
    return true;
}

bool Backend::exportToPath(const QString &path, const QString &format) {
    QString err;
    if (format == QStringLiteral("ssh")) {
        if (!exportSshConfigFile(path, currentWorkspace(), &err)) {
            setRawError(err);
            return false;
        }
        int sshCount = 0;
        for (const Connection &h : currentWorkspace().hosts) {
            if (h.protocol == QStringLiteral("ssh"))
                ++sshCount;
        }
        setStatus(StatusKind::ExportedSsh, false, {QFileInfo(path).fileName()}, sshCount);
        return true;
    }
    if (isDestinationOverwritingLoadedWorkspace(path)) {
        setRawError(tr("Destination file is already used by an open workspace."));
        return false;
    }
    WorkspaceData copy = currentWorkspace();
    copy.meta.id = Connection::newId();
    SaveWorkspaceOptions exportOpts;
    exportOpts.omitKeyringFlags = true;
    exportOpts.omitLocalFields = true;
    if (!saveWorkspaceFile(path, copy, &err, exportOpts)) {
        setRawError(err);
        return false;
    }
    setStatus(StatusKind::Exported, false, {QFileInfo(path).fileName()}, copy.hosts.size());
    return true;
}

void Backend::clearStatus() {
    m_statusKind = StatusKind::None;
    m_statusIsError = false;
    m_statusArgs.clear();
    m_statusCount = 0;
    m_statusCount2 = 0;
    refreshStatusText();
}

int Backend::defaultPortFor(const QString &protocol, bool useTls) const {
    return m_defaults.defaultPort(protocol, useTls);
}

void Backend::updateConnectionDefaults(const QVariantMap &defaults) {
    const auto updated = ConnectionDefaults::fromVariantMap(defaults, m_defaults);
    if (!saveState([&](AppState &state) { state.connectionDefaults = updated; })) {
        setRawError(tr("Could not save workspace state."));
        return;
    }
    m_defaults = updated;
    m_precheckEnabled = m_defaults.precheckEnabled;
    m_probeTimeoutMs = m_defaults.probeTimeoutMs;
    emit connectionDefaultsChanged();
    setStatus(StatusKind::DefaultsSaved, false);
}

void Backend::resetConnectionDefaults() {
    const ConnectionDefaults defaults;
    if (!saveState([&](AppState &state) { state.connectionDefaults = defaults; })) {
        setRawError(tr("Could not save workspace state."));
        return;
    }
    m_defaults = defaults;
    m_precheckEnabled = m_defaults.precheckEnabled;
    m_probeTimeoutMs = m_defaults.probeTimeoutMs;
    emit connectionDefaultsChanged();
    setStatus(StatusKind::DefaultsReset, false);
}

void Backend::setStatus(StatusKind kind, bool isError, const QStringList &args, int count, int count2) {
    m_statusKind = kind;
    m_statusIsError = isError;
    m_statusArgs = args;
    m_statusCount = count;
    m_statusCount2 = count2;
    refreshStatusText();
}

void Backend::setRawError(const QString &message) {
    m_statusKind = StatusKind::RawError;
    m_statusIsError = true;
    m_statusArgs = {message};
    refreshStatusText();
}

void Backend::refreshStatusText() {
    switch (m_statusKind) {
    case StatusKind::None:
        m_statusMessage.clear();
        break;
    case StatusKind::WorkspaceCreated:
        m_statusMessage = tr("Created workspace %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::WorkspaceUpdated:
        m_statusMessage = tr("Updated workspace %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::WorkspaceDeleted:
        m_statusMessage = tr("Deleted workspace %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::WorkspaceLinked:
        m_statusMessage = tr("Linked workspace %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::WorkspaceUnlinked:
        m_statusMessage = tr("Unlinked workspace %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::WorkspaceMovedShared:
        m_statusMessage = tr("Moved %1 to shared file").arg(m_statusArgs.value(0));
        break;
    case StatusKind::WorkspaceReloaded:
        m_statusMessage = tr("Reloaded %1 from disk").arg(m_statusArgs.value(0));
        break;
    case StatusKind::WorkspaceSwitched:
        m_statusMessage = tr("Switched to %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Added:
        m_statusMessage = tr("Added %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Updated:
        m_statusMessage = tr("Saved %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Deleted:
        m_statusMessage = tr("Deleted %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Duplicated:
        m_statusMessage = tr("Duplicated %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::CredAdded:
        m_statusMessage = tr("Added credential %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::CredUpdated:
        m_statusMessage = tr("Saved credential %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::CredDeleted:
        m_statusMessage = tr("Deleted credential %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::CredDuplicated:
        m_statusMessage = tr("Duplicated credential %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::GroupCreated:
        m_statusMessage = tr("Created folder %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::GroupRenamed:
        m_statusMessage = tr("Renamed folder to %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::GroupMoved:
        m_statusMessage = tr("Moved folder to %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::GroupDeleted:
        m_statusMessage = tr("Deleted folder %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::HostMoved:
        m_statusMessage = tr("Moved %1 to %2").arg(m_statusArgs.value(0), m_statusArgs.value(1));
        break;
    case StatusKind::GroupCredUpdated:
        m_statusMessage = tr("Updated default credential for %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::GroupTypeUpdated:
        m_statusMessage = tr("Updated default icon for %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Undone:
        m_statusMessage = tr("Undid last change");
        break;
    case StatusKind::Redone:
        m_statusMessage = tr("Redid change");
        break;
    case StatusKind::Connected:
        m_statusMessage = tr("Launched %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Copied:
        m_statusMessage = tr("Copied %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Imported:
        m_statusMessage = tr("Imported %Ln hosts", "", m_statusCount);
        break;
    case StatusKind::Enriched:
        m_statusMessage = tr("Enriched %Ln hosts", "", m_statusCount);
        break;
    case StatusKind::ImportedWorkspace:
        m_statusMessage = tr("Imported %1 hosts and %2 credentials").arg(m_statusCount).arg(m_statusCount2);
        break;
    case StatusKind::ImportedWithSkipped:
        m_statusMessage = tr("Imported %1 hosts (skipped %2 stored secrets)")
                              .arg(m_statusCount)
                              .arg(m_statusCount2);
        break;
    case StatusKind::Exported:
        m_statusMessage = tr("Exported %Ln hosts", "", m_statusCount);
        break;
    case StatusKind::ExportedSsh:
        m_statusMessage = tr("Exported %1 SSH hosts to %2").arg(m_statusCount).arg(m_statusArgs.value(0));
        break;
    case StatusKind::KeyringSaved:
        m_statusMessage = tr("Stored password in keyring for %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::KeyringRemoved:
        m_statusMessage = tr("Removed keyring password for %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Prechecking:
        m_statusMessage = tr("Checking reachability of %1…").arg(m_statusArgs.value(0));
        break;
    case StatusKind::ProbeDone:
        m_statusMessage = m_statusIsError
            ? tr("%1 is unreachable").arg(m_statusArgs.value(0))
            : tr("%1 reachable (%2 ms)").arg(m_statusArgs.value(0), m_statusArgs.value(1));
        break;
    case StatusKind::ProbeBatchDone:
        m_statusMessage = tr("%1 of %2 hosts reachable").arg(m_statusCount).arg(m_statusCount2);
        break;
    case StatusKind::InstallingPackage:
        m_statusMessage = tr("Opening installer for %1…").arg(m_statusArgs.value(0));
        break;
    case StatusKind::DefaultsSaved:
        m_statusMessage = tr("Saved default connection settings");
        break;
    case StatusKind::DefaultsReset:
        m_statusMessage = tr("Reset default connection settings");
        break;
    case StatusKind::RawError:
        m_statusMessage = m_statusArgs.value(0);
        break;
    }
    if (hasPendingWorkspaceState()) {
        const QString warning = tr("Local workspace state could not be saved.");
        m_statusMessage = m_statusMessage.isEmpty() ? warning : warning + QLatin1Char(' ') + m_statusMessage;
    }
    emit statusChanged();
}
