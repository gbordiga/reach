#include "backend.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <memory>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

#include "filepicker.h"
#include "keyring.h"
#include "translator.h"
#include "rdpviewer.h"
#include "vncviewer.h"

namespace {

constexpr int kMaxUndoSnapshots = 50;
constexpr int kMaxConcurrentProbes = 16;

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

bool hostMatchesGroupFilter(const Connection &c, const QString &filter) {
    if (filter == QStringLiteral("__all__"))
        return true;
    if (filter == QStringLiteral("__favorites__"))
        return c.favorite;
    if (filter == QStringLiteral("__recent__"))
        return !c.lastConnected.isEmpty();
    if (c.group == filter)
        return true;
    return c.group.startsWith(filter + QStringLiteral(" / "));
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
                moveWorkspaceToSharedFile(currentWorkspace().meta.id, url.toLocalFile(), true);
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

    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    syncFileWatcher();
    m_cachedTools = availableTools();
}

Backend::~Backend() {
    flushPendingKeyringRemovals(true);
}

void Backend::loadMultiWorkspaceStore() {
    QDir().mkpath(m_workspacesDir);
    AppState state;
    loadAppState(m_statePath, &state);
    m_defaults = state.connectionDefaults;
    m_precheckEnabled = m_defaults.precheckEnabled;
    m_probeTimeoutMs = m_defaults.probeTimeoutMs;
    m_linkedWorkspaces = state.linkedWorkspaces;
    m_workspaceStates = state.workspaceStates;

    const QDir dir(m_workspacesDir);
    Q_UNUSED(dir);

    m_workspaces.clear();
    const QList<DiscoveredWorkspace> discovered = loadAllWorkspaces(m_workspacesDir, state, &m_workspaceStates);
    for (const DiscoveredWorkspace &entry : discovered)
        m_workspaces.append(entry.ws);

    // Auto-migrate legacy v1 connections.json on first v2 launch.
    if (m_workspaces.isEmpty()) {
        const QString legacyPath = defaultConfigPath();
        WorkspaceData ws;
        if (QFile::exists(legacyPath)) {
            QString err;
            loadWorkspaceFile(legacyPath, &ws, &err);
            if (ws.meta.name.isEmpty())
                ws.meta.name = QStringLiteral("Default");
            ws.filePath = workspaceSlugPath(m_workspacesDir, ws.meta.name);
            LocalWorkspaceState migrated;
            captureLocalWorkspaceState(ws, migrated);
            m_workspaceStates.insert(ws.meta.id, migrated);
            saveWorkspaceFile(ws.filePath, ws, nullptr, {false, true});
        } else {
            ws.meta.id = Connection::newId();
            ws.meta.name = QStringLiteral("Personal");
            ws.meta.color = QStringLiteral("blue");
            ws.filePath = workspaceSlugPath(m_workspacesDir, ws.meta.name);
        }
        m_workspaces.append(ws);
    }

    m_activeWorkspaceIndex = 0;
    if (!state.activeWorkspaceId.isEmpty()) {
        const int idx = workspaceIndexById(state.activeWorkspaceId);
        if (idx >= 0)
            m_activeWorkspaceIndex = idx;
    }
    m_workspaceConflict = false;
}

void Backend::saveState() {
    if (m_demoMode || m_singleFileMode || m_statePath.isEmpty())
        return;
    const WorkspaceData &ws = currentWorkspace();
    if (!ws.missing) {
        LocalWorkspaceState ls = m_workspaceStates.value(ws.meta.id);
        captureLocalWorkspaceState(ws, ls);
        m_workspaceStates.insert(ws.meta.id, ls);
    }
    // Preserve concurrent CLI updates to other workspaces' state entries when saving.
    AppState state;
    loadAppState(m_statePath, &state);
    state.activeWorkspaceId = ws.meta.id;
    state.connectionDefaults = m_defaults;
    state.linkedWorkspaces = m_linkedWorkspaces;
    for (auto it = m_workspaceStates.constBegin(); it != m_workspaceStates.constEnd(); ++it)
        state.workspaceStates.insert(it.key(), it.value());
    saveAppState(m_statePath, state);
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
    if (!ws.missing && diskHash == ws.contentHash) {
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
    if (!loadWorkspaceFile(path, &reloaded, &err)) {
        if (fromWatcher)
            m_workspaceConflict = true;
        rebuildWorkspacesList();
        setRawError(err);
        syncFileWatcher();
        return false;
    }

    const QString prevSelected = m_selectedId;
    const QString prevCred = m_selectedCredentialId;
    reloaded.linked = ws.linked;
    reloaded.configuredReadOnly = ws.configuredReadOnly;
    reloaded.readOnly = ws.configuredReadOnly || isPathReadOnly(path);
    reloaded.missing = false;
    if (!m_singleFileMode) {
        const bool hasSaved = m_workspaceStates.contains(reloaded.meta.id);
        applyLocalWorkspaceState(reloaded, m_workspaceStates.value(reloaded.meta.id), hasSaved, !reloaded.linked);
    }
    ws = reloaded;
    m_workspaceConflict = false;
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
    emit columnWidthsChanged();
    syncFileWatcher();
    setStatus(StatusKind::WorkspaceReloaded, false, {ws.meta.name});
    return true;
}

void Backend::activateWorkspace(bool saveCurrentBeforeState) {
    m_workspaceConflict = false;
    m_probeQueue.clear();
    if (!m_launchingId.isEmpty()) {
        m_launchingId.clear();
        emit launchingChanged();
    }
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
    if (saveCurrentBeforeState)
        save();
    saveState();
    emit historyChanged();
    emit filterChanged();
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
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
    if (m_workspaceConflict) {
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
    meta.sidebarWidth = sw;
    meta.inspectorWidth = iw;
    if (m_singleFileMode)
        save();
    else
        saveState();
    emit columnWidthsChanged();
}

static QString shortenedParentFolder(const QString &filePath) {
    if (filePath.isEmpty())
        return {};
    QString dir = QFileInfo(filePath).absolutePath();
    const QString home = QDir::homePath();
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
    m.insert(QStringLiteral("conflict"), m_workspaceConflict);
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
    const bool hasWeb = !m_toolFinder(QStringLiteral("omarchy-launch-webapp")).isEmpty()
        || !m_toolFinder(QStringLiteral("omarchy-launch-browser")).isEmpty()
        || !m_toolFinder(QStringLiteral("xdg-open")).isEmpty();
    const bool hasKeyring = !m_toolFinder(QStringLiteral("secret-tool")).isEmpty();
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

void Backend::pushUndoSnapshot() {
    m_undoStack.append(currentWorkspace());
    if (m_undoStack.size() > kMaxUndoSnapshots)
        m_undoStack.removeFirst();
    m_redoStack.clear();
    flushPendingKeyringRemovals(false);
    emit historyChanged();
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

void Backend::flushPendingKeyringRemovals(bool forceAll) {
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
        if (m_keyring && !m_demoMode)
            m_keyring->remove(id, [](bool, const QString &) {});
    }
}

bool Backend::save(bool reportError) {
    if (m_demoMode)
        return true;
    WorkspaceData &ws = currentWorkspace();
    const QString path = m_singleFileMode ? m_singleFilePath : ws.filePath;
    if (path.isEmpty())
        return false;
    if (ws.missing) {
        if (reportError)
            setRawError(tr("Workspace file is unavailable: %1").arg(path));
        return false;
    }
    if (ws.readOnly) {
        if (reportError)
            setRawError(tr("Workspace \"%1\" is read-only.").arg(ws.meta.name));
        return false;
    }
    // Conflict guard: never overwrite external changes silently.
    if (!ws.contentHash.isEmpty() && QFile::exists(path)) {
        const QString diskHash = fileContentHash(path);
        if (!diskHash.isEmpty() && diskHash != ws.contentHash) {
            m_workspaceConflict = true;
            emit workspacesChanged();
            if (reportError)
                setRawError(tr("Workspace file changed on disk. Reload or save a copy first."));
            return false;
        }
    }
    SaveWorkspaceOptions opts;
    opts.omitKeyringFlags = ws.linked;
    opts.omitLocalFields = !m_singleFileMode;
    QString err;
    if (!saveWorkspaceFile(path, ws, &err, opts)) {
        if (reportError)
            setRawError(err);
        return false;
    }
    ws.contentHash = fileContentHash(path);
    ws.lastModified = QFileInfo(path).lastModified();
    if (!m_singleFileMode)
        saveState();
    syncFileWatcher();
    return true;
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

void Backend::rebuildView() {
    const WorkspaceData &ws = currentWorkspace();

    // Build hierarchical group tree respecting collapsed state.
    const QStringList allPaths = ws.allGroupPaths();
    QHash<QString, int> directOrChildCounts;
    for (const QString &gp : allPaths) {
        int count = 0;
        for (const Connection &h : ws.hosts) {
            if (h.group == gp || h.group.startsWith(gp + QStringLiteral(" / ")))
                ++count;
        }
        directOrChildCounts.insert(gp, count);
    }

    QSet<QString> hasChildrenSet;
    for (const QString &gp : allPaths) {
        const qsizetype lastSep = gp.lastIndexOf(QStringLiteral(" / "));
        if (lastSep > 0)
            hasChildrenSet.insert(gp.left(lastSep));
    }

    m_groups.clear();
    m_groupTree.clear();
    for (const QString &gp : allPaths) {
        const QStringList parts = gp.split(QStringLiteral(" / "));
        const int depth = parts.size() - 1;
        // Skip rows hidden under a collapsed ancestor.
        bool hidden = false;
        for (int i = 1; i < parts.size(); ++i) {
            const QString ancestor = parts.mid(0, i).join(QStringLiteral(" / "));
            if (m_collapsedGroups.contains(ancestor)) {
                hidden = true;
                break;
            }
        }
        const QString defCredId = ws.groupDefaultCredentialId(gp);
        QString defCredName;
        if (!defCredId.isEmpty()) {
            for (const Credential &c : ws.credentials) {
                if (c.id == defCredId) {
                    defCredName = c.name;
                    break;
                }
            }
        }
        const QString defDeviceType = ws.groupDefaultDeviceType(gp);
        const QString effDeviceType = ws.effectiveGroupDeviceType(gp);
        const QVariantMap row{
            {QStringLiteral("name"), gp},
            {QStringLiteral("path"), gp},
            {QStringLiteral("label"), parts.last()},
            {QStringLiteral("depth"), depth},
            {QStringLiteral("count"), directOrChildCounts.value(gp)},
            {QStringLiteral("hasChildren"), hasChildrenSet.contains(gp)},
            {QStringLiteral("expanded"), !m_collapsedGroups.contains(gp)},
            {QStringLiteral("defaultCredentialId"), defCredId},
            {QStringLiteral("defaultCredentialName"), defCredName},
            {QStringLiteral("defaultDeviceType"), defDeviceType},
            {QStringLiteral("effectiveDeviceType"), effDeviceType},
            {QStringLiteral("deviceTypeInherited"), defDeviceType.isEmpty() && !effDeviceType.isEmpty()},
        };
        m_groups.append(row);
        if (!hidden)
            m_groupTree.append(row);
    }

    QList<Connection> filtered;
    for (const Connection &c : ws.hosts) {
        if (m_protocolFilter != QStringLiteral("all") && c.protocol != m_protocolFilter)
            continue;
        if (m_deviceTypeFilter != QStringLiteral("all") && ws.resolveDeviceType(c) != m_deviceTypeFilter)
            continue;
        if (!hostMatchesGroupFilter(c, m_groupFilter))
            continue;
        const ResolvedCredential resolved = ws.resolveCredential(c);
        const QString extra = resolved.credentialName + QLatin1Char(' ') + resolved.username + QLatin1Char(' ') + resolved.domain;
        if (!c.matchesSearch(m_searchQuery, extra))
            continue;
        filtered.append(c);
    }

    std::sort(filtered.begin(), filtered.end(), [this](const Connection &a, const Connection &b) {
        if (m_sortMode == QStringLiteral("recent") || m_groupFilter == QStringLiteral("__recent__")) {
            if (a.lastConnected != b.lastConnected)
                return a.lastConnected > b.lastConnected;
        } else if (m_sortMode == QStringLiteral("protocol")) {
            static const QStringList order = Connection::protocols();
            const qsizetype ia = order.indexOf(a.protocol);
            const qsizetype ib = order.indexOf(b.protocol);
            if (ia != ib)
                return ia < ib;
        } else if (m_sortMode == QStringLiteral("group")) {
            if (a.group.isEmpty() != b.group.isEmpty())
                return !a.group.isEmpty();
            if (a.group != b.group) {
                const QStringList pa = a.group.split(QStringLiteral(" / "));
                const QStringList pb = b.group.split(QStringLiteral(" / "));
                const qsizetype n = qMin(pa.size(), pb.size());
                for (qsizetype i = 0; i < n; ++i) {
                    const int cmp = pa[i].compare(pb[i], Qt::CaseInsensitive);
                    if (cmp != 0)
                        return cmp < 0;
                }
                if (pa.size() != pb.size())
                    return pa.size() < pb.size();
            }
        }
        if (a.favorite != b.favorite && (m_sortMode == QStringLiteral("name") || m_sortMode == QStringLiteral("group") || m_sortMode == QStringLiteral("protocol")))
            return a.favorite && !b.favorite;
        const int cmp = a.name.compare(b.name, Qt::CaseInsensitive);
        return cmp != 0 ? cmp < 0 : a.id < b.id;
    });

    m_filteredHosts.clear();
    m_filteredHosts.reserve(filtered.size());
    bool selectedVisible = false;
    for (const Connection &c : filtered) {
        m_filteredHosts.append(hostToUiMap(c));
        if (c.id == m_selectedId)
            selectedVisible = true;
    }

    // Build flat or accordion-grouped rows for the list view.
    m_hostRows.clear();
    const bool groupByProto = (m_sortMode == QStringLiteral("protocol"));
    const bool groupByFolder = (m_sortMode == QStringLiteral("group"));
    if (!groupByProto && !groupByFolder) {
        for (const QVariant &v : m_filteredHosts) {
            QVariantMap m = v.toMap();
            m.insert(QStringLiteral("rowType"), QStringLiteral("host"));
            m_hostRows.append(m);
        }
    } else {
        auto protoLabel = [](const QString &p) -> QString {
            if (p == QStringLiteral("ssh")) return QStringLiteral("SSH");
            if (p == QStringLiteral("rdp")) return QStringLiteral("RDP");
            if (p == QStringLiteral("vnc")) return QStringLiteral("VNC");
            if (p == QStringLiteral("web")) return QStringLiteral("Web");
            return p.toUpper();
        };

        QHash<QString, int> counts;
        QHash<QString, int> onlineCounts;
        for (int i = 0; i < filtered.size(); ++i) {
            const Connection &c = filtered[i];
            const QString key = groupByProto
                ? (QStringLiteral("proto:") + c.protocol)
                : (QStringLiteral("group:") + (c.group.isEmpty() ? QStringLiteral("__ungrouped__") : c.group));
            counts[key] = counts.value(key) + 1;
            if (m_probes.value(c.id).state == ProbeState::Online)
                onlineCounts[key] = onlineCounts.value(key) + 1;
        }

        QString lastKey;
        for (int i = 0; i < filtered.size(); ++i) {
            const Connection &c = filtered[i];
            const QString key = groupByProto
                ? (QStringLiteral("proto:") + c.protocol)
                : (QStringLiteral("group:") + (c.group.isEmpty() ? QStringLiteral("__ungrouped__") : c.group));
            const bool expanded = !m_collapsedSections.contains(key);

            if (key != lastKey) {
                lastKey = key;
                m_hostRows.append(QVariantMap{
                    {QStringLiteral("rowType"), QStringLiteral("section")},
                    {QStringLiteral("sectionKey"), key},
                    {QStringLiteral("sectionKind"), groupByProto ? QStringLiteral("protocol") : QStringLiteral("group")},
                    {QStringLiteral("label"), groupByProto ? protoLabel(c.protocol) : (c.group.isEmpty() ? tr("Ungrouped") : c.group)},
                    {QStringLiteral("protocol"), groupByProto ? c.protocol : QString()},
                    {QStringLiteral("groupPath"), groupByFolder ? c.group : QString()},
                    {QStringLiteral("groupDeviceType"), groupByFolder ? ws.effectiveGroupDeviceType(c.group) : QString()},
                    {QStringLiteral("count"), counts.value(key)},
                    {QStringLiteral("onlineCount"), onlineCounts.value(key)},
                    {QStringLiteral("expanded"), expanded},
                });
            }
            if (expanded) {
                QVariantMap m = m_filteredHosts[i].toMap();
                m.insert(QStringLiteral("rowType"), QStringLiteral("host"));
                m_hostRows.append(m);
            }
        }
    }

    const QString prevSelected = m_selectedId;
    if (!selectedVisible)
        m_selectedId = filtered.isEmpty() ? QString() : filtered.first().id;

    emit connectionsChanged();
    if (prevSelected != m_selectedId || selectedVisible)
        emit selectionChanged();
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
    }

    m_workspaces.append(ws);
    m_activeWorkspaceIndex = m_workspaces.size() - 1;
    activateWorkspace(true);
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
    if (idx == m_activeWorkspaceIndex && m_workspaceConflict) {
        setRawError(tr("Workspace file changed on disk. Reload or save a copy first."));
        return false;
    }
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        setRawError(tr("Workspace name cannot be empty."));
        return false;
    }
    m_workspaces[idx].meta.name = trimmed;
    if (WorkspaceMeta::colors().contains(color))
        m_workspaces[idx].meta.color = color;
    m_workspaces[idx].meta.defaultCredentialId = defaultCredentialId;
    m_workspaces[idx].meta.notes = notes;
    if (idx == m_activeWorkspaceIndex) {
        save();
        rebuildWorkspacesList();
        rebuildCredentialsView();
        rebuildView();
    } else if (!m_demoMode && !m_singleFileMode) {
        SaveWorkspaceOptions opts;
        opts.omitKeyringFlags = m_workspaces[idx].linked;
        opts.omitLocalFields = true;
        saveWorkspaceFile(m_workspaces[idx].filePath, m_workspaces[idx], nullptr, opts);
        m_workspaces[idx].contentHash = fileContentHash(m_workspaces[idx].filePath);
        rebuildWorkspacesList();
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
    const WorkspaceData removed = m_workspaces.takeAt(idx);
    m_workspaceStates.remove(removed.meta.id);
    if (!m_demoMode && !m_singleFileMode && !removed.filePath.isEmpty())
        QFile::remove(removed.filePath);
    if (m_activeWorkspaceIndex >= m_workspaces.size())
        m_activeWorkspaceIndex = m_workspaces.size() - 1;
    if (m_keyring && !m_demoMode) {
        for (const Credential &c : removed.credentials) {
            if (c.hasKeyringPassword)
                m_keyring->remove(c.id, [](bool, const QString &) {});
        }
        for (const Connection &h : removed.hosts) {
            if (h.hasKeyringPassword)
                m_keyring->remove(h.id, [](bool, const QString &) {});
        }
    }
    activateWorkspace();
    setStatus(StatusKind::WorkspaceDeleted, false, {removed.meta.name});
    return true;
}

void Backend::openLinkWorkspacePicker() {
    if (m_picker)
        m_picker->openImport(QStringLiteral("link-workspace"));
}

void Backend::openCreateSharedWorkspacePicker() {
    if (!m_picker)
        return;
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString baseDir = QDir(docs).exists() ? docs : QDir::homePath();
    const QString suggested = QDir(baseDir).filePath(QStringLiteral("shared-workspace.uplink.json"));
    m_picker->saveExport(QUrl::fromLocalFile(suggested), QStringLiteral("create-shared"));
}

void Backend::openPickNewWorkspaceFile(const QString &suggestedName) {
    if (!m_picker)
        return;
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString baseDir = QDir(docs).exists() ? docs : QDir::homePath();
    const QString slug = WorkspaceMeta::sanitizeSlug(suggestedName.isEmpty() ? QStringLiteral("workspace") : suggestedName);
    const QString suggested = QDir(baseDir).filePath(slug + QStringLiteral(".uplink.json"));
    m_picker->saveExport(QUrl::fromLocalFile(suggested), QStringLiteral("pick-new-shared"));
}

void Backend::openMoveWorkspaceToSharedPicker() {
    if (!m_picker)
        return;
    const WorkspaceData &ws = currentWorkspace();
    if (ws.linked || ws.missing || m_singleFileMode)
        return;
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString baseDir = QDir(docs).exists() ? docs : QDir::homePath();
    const QString slug = WorkspaceMeta::sanitizeSlug(ws.meta.name);
    const QString suggested = QDir(baseDir).filePath(slug + QStringLiteral(".uplink.json"));
    m_picker->saveExport(QUrl::fromLocalFile(suggested), QStringLiteral("move-shared"));
}

void Backend::copyFilePath(const QString &path) {
    if (path.isEmpty())
        return;
    if (QClipboard *cb = QGuiApplication::clipboard())
        cb->setText(path);
    setStatus(StatusKind::Copied, false, {path});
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

    // Write the clean external file keeping the same workspace ID so personal state stays intact.
    QString err;
    SaveWorkspaceOptions opts;
    opts.omitKeyringFlags = true;
    opts.omitLocalFields = true;
    if (!saveWorkspaceFile(expanded, ws, &err, opts)) {
        setRawError(err);
        return false;
    }

    const QString absDest = QFileInfo(expanded).absoluteFilePath();
    const QString oldLocalPath = ws.filePath;

    LocalWorkspaceState ls = m_workspaceStates.value(ws.meta.id);
    captureLocalWorkspaceState(ws, ls);
    m_workspaceStates.insert(ws.meta.id, ls);

    ws.filePath = absDest;
    ws.linked = true;
    ws.configuredReadOnly = false;
    ws.readOnly = isPathReadOnly(absDest);
    ws.missing = false;
    ws.contentHash = fileContentHash(absDest);
    ws.lastModified = QFileInfo(absDest).lastModified();

    bool alreadyLinked = false;
    for (LinkedWorkspaceEntry &le : m_linkedWorkspaces) {
        if (canonicalWorkspacePath(le.path) == canon) {
            le.path = absDest;
            le.readOnly = false;
            alreadyLinked = true;
            break;
        }
    }
    if (!alreadyLinked)
        m_linkedWorkspaces.append(LinkedWorkspaceEntry{absDest, false});
    saveState();

    if (!oldLocalPath.isEmpty() && canonicalWorkspacePath(oldLocalPath) != canonicalWorkspacePath(absDest))
        QFile::remove(oldLocalPath);

    m_workspaceConflict = false;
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

    QString err;
    SaveWorkspaceOptions opts;
    opts.omitKeyringFlags = true;
    opts.omitLocalFields = true;
    if (!saveWorkspaceFile(ws.filePath, ws, &err, opts)) {
        setRawError(err);
        return {};
    }
    ws.contentHash = fileContentHash(ws.filePath);
    ws.lastModified = QFileInfo(ws.filePath).lastModified();

    m_linkedWorkspaces.append(LinkedWorkspaceEntry{ws.filePath, false});
    m_workspaces.append(ws);
    m_activeWorkspaceIndex = m_workspaces.size() - 1;
    activateWorkspace();
    setStatus(StatusKind::WorkspaceCreated, false, {ws.meta.name});
    return ws.meta.id;
}

bool Backend::linkWorkspace(const QString &path, bool readOnly) {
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
    const bool hasSaved = m_workspaceStates.contains(ws.meta.id);
    applyLocalWorkspaceState(ws, m_workspaceStates.value(ws.meta.id), hasSaved, false);

    m_linkedWorkspaces.append(LinkedWorkspaceEntry{fi.absoluteFilePath(), readOnly});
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
    const WorkspaceData removed = m_workspaces.takeAt(idx);
    const QString canon = canonicalWorkspacePath(removed.filePath);
    for (int i = m_linkedWorkspaces.size() - 1; i >= 0; --i) {
        if (canonicalWorkspacePath(m_linkedWorkspaces[i].path) == canon)
            m_linkedWorkspaces.removeAt(i);
    }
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
    ws.configuredReadOnly = readOnly;
    ws.readOnly = readOnly || isPathReadOnly(ws.filePath);
    const QString canon = canonicalWorkspacePath(ws.filePath);
    for (LinkedWorkspaceEntry &le : m_linkedWorkspaces) {
        if (canonicalWorkspacePath(le.path) == canon) {
            le.readOnly = readOnly;
            break;
        }
    }
    saveState();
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
    const QString suggested = QDir(m_workspacesDir.isEmpty() ? defaultWorkspacesDir() : m_workspacesDir)
                                  .filePath(slug + QStringLiteral("-copy.json"));
    m_picker->saveExport(QUrl::fromLocalFile(suggested), QStringLiteral("copy"));
}

bool Backend::saveWorkspaceCopy(const QString &destPath) {
    QString err;
    WorkspaceData copy = currentWorkspace();
    copy.meta.id = Connection::newId();
    SaveWorkspaceOptions opts;
    opts.omitKeyringFlags = true;
    opts.omitLocalFields = true;
    if (!saveWorkspaceFile(destPath, copy, &err, opts)) {
        setRawError(err);
        return false;
    }
    setStatus(StatusKind::Exported, false, {QFileInfo(destPath).fileName()}, copy.hosts.size());
    return true;
}

void Backend::switchWorkspace(const QString &id) {
    const int idx = workspaceIndexById(id);
    if (idx < 0 || idx == m_activeWorkspaceIndex)
        return;
    m_activeWorkspaceIndex = idx;
    activateWorkspace();
    setStatus(StatusKind::WorkspaceSwitched, false, {currentWorkspace().meta.name});
}

bool Backend::selectWorkspaceTarget(const QString &workspaceRef) {
    const QString ref = workspaceRef.trimmed();
    if (ref.isEmpty())
        return false;
    int matchedWs = -1;
    for (int i = 0; i < m_workspaces.size(); ++i) {
        const WorkspaceData &ws = m_workspaces[i];
        const QString slug = QFileInfo(ws.filePath).completeBaseName();
        if (ws.meta.id == ref
            || slug.compare(ref, Qt::CaseInsensitive) == 0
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

    const QString ref = workspaceRef.trimmed();
    if (!ref.isEmpty())
        selectWorkspaceTarget(ref);

    int hostIdx = hostIndexById(wantedId);
    if (hostIdx < 0 && ref.isEmpty()) {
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

    setViewMode(QStringLiteral("hosts"));
    setGroupFilter(QStringLiteral("__all__"));
    setProtocolFilter(QStringLiteral("all"));
    setSearchQuery({});
    setSelectedId(wantedId);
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
    if (current < 0)
        current = 0;
    const qsizetype next = qBound(qsizetype(0), current + delta, visibleIds.size() - 1);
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
    if (groupPath.isEmpty() || groupPath.startsWith(QStringLiteral("__")) || !ensureWritable())
        return;
    pushUndoSnapshot();
    currentWorkspace().setGroupDefaultCredentialId(groupPath, credentialId);
    save();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::GroupCredUpdated, false, {groupPath});
}

void Backend::setGroupDefaultDeviceType(const QString &groupPath, const QString &deviceType) {
    if (groupPath.isEmpty() || groupPath.startsWith(QStringLiteral("__")) || !ensureWritable())
        return;
    pushUndoSnapshot();
    currentWorkspace().setGroupDefaultDeviceType(groupPath, deviceType);
    save();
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
    const QString cleanParent = (parentPath.isEmpty() || parentPath.startsWith(QStringLiteral("__")))
        ? QString()
        : parentPath.trimmed();
    const QString fullPath = cleanParent.isEmpty()
        ? cleanName
        : QStringLiteral("%1 / %2").arg(cleanParent, cleanName);

    WorkspaceData &ws = currentWorkspace();
    if (ws.allGroupPaths().contains(fullPath)) {
        setRawError(tr("Folder \"%1\" already exists.").arg(fullPath));
        return {};
    }

    const QString rawType = defaultDeviceType.trimmed().toLower();
    const QString cleanType = (rawType == QStringLiteral("auto") || !Connection::deviceTypes().contains(rawType))
        ? QString()
        : rawType;

    pushUndoSnapshot();
    ws.groups.append(GroupConfig{fullPath, defaultCredentialId.trimmed(), cleanType});
    if (!cleanParent.isEmpty())
        m_collapsedGroups.remove(cleanParent);
    save();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::GroupCreated, false, {fullPath});
    return fullPath;
}

bool Backend::renameGroup(const QString &oldPath, const QString &newName) {
    if (oldPath.isEmpty() || oldPath.startsWith(QStringLiteral("__")) || !ensureWritable())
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

    pushUndoSnapshot();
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

    save();
    emit filterChanged();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::GroupRenamed, false, {newPath});
    return true;
}

bool Backend::moveGroup(const QString &sourcePath, const QString &targetParentPath) {
    if (sourcePath.isEmpty() || sourcePath.startsWith(QStringLiteral("__")) || !ensureWritable())
        return false;
    const QString cleanTarget = (targetParentPath.isEmpty() || targetParentPath.startsWith(QStringLiteral("__")))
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

    pushUndoSnapshot();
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
    if (m_groupFilter == sourcePath)
        m_groupFilter = destPath;
    else if (m_groupFilter.startsWith(oldPrefix))
        m_groupFilter = newPrefix + m_groupFilter.mid(oldPrefix.size());
    if (!cleanTarget.isEmpty())
        m_collapsedGroups.remove(cleanTarget);

    save();
    emit filterChanged();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::GroupMoved, false, {destPath});
    return true;
}

bool Backend::deleteGroup(const QString &groupPath) {
    if (groupPath.isEmpty() || groupPath.startsWith(QStringLiteral("__")) || !ensureWritable())
        return false;
    WorkspaceData &ws = currentWorkspace();
    if (!ws.allGroupPaths().contains(groupPath))
        return false;

    const qsizetype lastSep = groupPath.lastIndexOf(QStringLiteral(" / "));
    const QString parentPath = lastSep < 0 ? QString() : groupPath.left(lastSep);
    const QString prefix = groupPath + QStringLiteral(" / ");

    pushUndoSnapshot();
    for (int i = ws.groups.size() - 1; i >= 0; --i) {
        if (ws.groups[i].path == groupPath || ws.groups[i].path.startsWith(prefix))
            ws.groups.removeAt(i);
    }
    for (Connection &h : ws.hosts) {
        if (h.group == groupPath || h.group.startsWith(prefix))
            h.group = parentPath;
    }
    if (m_groupFilter == groupPath || m_groupFilter.startsWith(prefix))
        m_groupFilter = parentPath.isEmpty() ? QStringLiteral("__all__") : parentPath;
    m_collapsedGroups.remove(groupPath);

    save();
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
    const QString cleanGroup = (targetGroupPath.isEmpty() || targetGroupPath.startsWith(QStringLiteral("__")))
        ? QString()
        : targetGroupPath.trimmed();
    if (currentWorkspace().hosts[idx].group == cleanGroup)
        return true;

    pushUndoSnapshot();
    currentWorkspace().hosts[idx].group = cleanGroup;
    save();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::HostMoved, false, {
        currentWorkspace().hosts[idx].name,
        cleanGroup.isEmpty() ? tr("Ungrouped") : cleanGroup,
    });
    return true;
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

    pushUndoSnapshot();
    currentWorkspace().hosts.append(c);
    m_selectedId = c.id;
    save();
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Added, false, {c.name});

    if (!password.isEmpty() && c.credentialMode == QStringLiteral("custom") && m_keyring && !m_demoMode) {
        const QString id = c.id;
        m_keyring->store(id, c.name, password, [this, id](bool ok, const QString &err) {
            if (!ok) {
                setRawError(err);
                return;
            }
            const int idx = hostIndexById(id);
            if (idx >= 0) {
                currentWorkspace().hosts[idx].hasKeyringPassword = true;
                if (currentWorkspace().linked)
                    saveState();
                else
                    save();
                rebuildView();
                setStatus(StatusKind::KeyringSaved, false, {currentWorkspace().hosts[idx].name});
            }
        });
    }
    return c.id;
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

    pushUndoSnapshot();
    const bool hostChanged = (updated.probeHost() != currentWorkspace().hosts[idx].probeHost())
        || (updated.effectivePort() != currentWorkspace().hosts[idx].effectivePort());
    currentWorkspace().hosts[idx] = updated;
    if (hostChanged)
        m_probes.remove(id);
    save();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Updated, false, {updated.name});

    if (m_keyring && !m_demoMode) {
        if (removePassword) {
            m_keyring->remove(id, [this, id](bool ok, const QString &err) {
                if (!ok) {
                    setRawError(err);
                    return;
                }
                const int i = hostIndexById(id);
                if (i >= 0) {
                    currentWorkspace().hosts[i].hasKeyringPassword = false;
                    if (currentWorkspace().linked)
                        saveState();
                    else
                        save();
                    rebuildView();
                    setStatus(StatusKind::KeyringRemoved, false, {currentWorkspace().hosts[i].name});
                }
            });
        } else if (!password.isEmpty() && updated.credentialMode == QStringLiteral("custom")) {
            m_keyring->store(id, updated.name, password, [this, id](bool ok, const QString &err) {
                if (!ok) {
                    setRawError(err);
                    return;
                }
                const int i = hostIndexById(id);
                if (i >= 0) {
                    currentWorkspace().hosts[i].hasKeyringPassword = true;
                    if (currentWorkspace().linked)
                        saveState();
                    else
                        save();
                    rebuildView();
                    setStatus(StatusKind::KeyringSaved, false, {currentWorkspace().hosts[i].name});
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
    pushUndoSnapshot();
    currentWorkspace().hosts.removeAt(idx);
    m_probes.remove(id);
    save();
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

    pushUndoSnapshot();
    currentWorkspace().hosts.append(copy);
    m_selectedId = copy.id;
    save();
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
    if (!m_singleFileMode) {
        // Favorites are personal (stored in state.json), allowed even on read-only linked workspaces.
        currentWorkspace().hosts[idx].favorite = !currentWorkspace().hosts[idx].favorite;
        saveState();
        rebuildView();
        return;
    }
    pushUndoSnapshot();
    currentWorkspace().hosts[idx].favorite = !currentWorkspace().hosts[idx].favorite;
    save();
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

    pushUndoSnapshot();
    currentWorkspace().credentials.append(c);
    m_selectedCredentialId = c.id;
    save();
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::CredAdded, false, {c.name});

    if (!secret.isEmpty() && m_keyring && !m_demoMode) {
        const QString id = c.id;
        m_keyring->store(id, c.name, secret, [this, id](bool ok, const QString &err) {
            if (!ok) {
                setRawError(err);
                return;
            }
            const int idx = credIndexById(id);
            if (idx >= 0) {
                currentWorkspace().credentials[idx].hasKeyringPassword = true;
                if (currentWorkspace().linked)
                    saveState();
                else
                    save();
                rebuildCredentialsView();
                rebuildView();
                setStatus(StatusKind::KeyringSaved, false, {currentWorkspace().credentials[idx].name});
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
    pushUndoSnapshot();
    currentWorkspace().credentials[idx] = updated;
    save();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::CredUpdated, false, {updated.name});

    if (m_keyring && !m_demoMode) {
        if (removeSecret) {
            m_keyring->remove(id, [this, id](bool ok, const QString &err) {
                if (!ok) {
                    setRawError(err);
                    return;
                }
                const int i = credIndexById(id);
                if (i >= 0) {
                    currentWorkspace().credentials[i].hasKeyringPassword = false;
                    if (currentWorkspace().linked)
                        saveState();
                    else
                        save();
                    rebuildCredentialsView();
                    rebuildView();
                    setStatus(StatusKind::KeyringRemoved, false, {currentWorkspace().credentials[i].name});
                }
            });
        } else if (!secret.isEmpty()) {
            m_keyring->store(id, updated.name, secret, [this, id](bool ok, const QString &err) {
                if (!ok) {
                    setRawError(err);
                    return;
                }
                const int i = credIndexById(id);
                if (i >= 0) {
                    currentWorkspace().credentials[i].hasKeyringPassword = true;
                    if (currentWorkspace().linked)
                        saveState();
                    else
                        save();
                    rebuildCredentialsView();
                    rebuildView();
                    setStatus(StatusKind::KeyringSaved, false, {currentWorkspace().credentials[i].name});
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
    pushUndoSnapshot();
    currentWorkspace().credentials.removeAt(idx);
    // Clean workspace/group defaults that referenced this credential.
    removeCredentialReferences(currentWorkspace(), id);
    save();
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

    pushUndoSnapshot();
    currentWorkspace().credentials.append(copy);
    m_selectedCredentialId = copy.id;
    save();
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
    m_collapsedSections.remove(QStringLiteral("proto:") + c.protocol);
    m_collapsedSections.remove(QStringLiteral("group:") + (c.group.isEmpty() ? QStringLiteral("__ungrouped__") : c.group));
    setGroupFilter(QStringLiteral("__all__"));
    setProtocolFilter(QStringLiteral("all"));
    setSearchQuery(QString());
    rebuildView();
    setSelectedId(id);
    setViewMode(QStringLiteral("hosts"));
}

// --- Undo / Redo ---

static void restoreWorkspaceSnapshot(WorkspaceData &dst, WorkspaceData snapshot) {
    const QString liveHash = dst.contentHash;
    const QDateTime liveMtime = dst.lastModified;
    const bool liveLinked = dst.linked;
    const bool liveReadOnly = dst.readOnly;
    const bool liveCfgRo = dst.configuredReadOnly;
    const bool liveMissing = dst.missing;
    dst = std::move(snapshot);
    dst.contentHash = liveHash;
    dst.lastModified = liveMtime;
    dst.linked = liveLinked;
    dst.readOnly = liveReadOnly;
    dst.configuredReadOnly = liveCfgRo;
    dst.missing = liveMissing;
}

void Backend::undo() {
    if (m_undoStack.isEmpty() || !ensureWritable())
        return;
    m_redoStack.append(currentWorkspace());
    restoreWorkspaceSnapshot(currentWorkspace(), m_undoStack.takeLast());
    flushPendingKeyringRemovals(false);
    save();
    emit historyChanged();
    rebuildWorkspacesList();
    rebuildCredentialsView();
    rebuildView();
    setStatus(StatusKind::Undone);
}

void Backend::redo() {
    if (m_redoStack.isEmpty() || !ensureWritable())
        return;
    m_undoStack.append(currentWorkspace());
    restoreWorkspaceSnapshot(currentWorkspace(), m_redoStack.takeLast());
    flushPendingKeyringRemovals(false);
    save();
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

void Backend::startConnectFlow(const QString &id, bool force, bool forcePrompt) {
    const int idx = hostIndexById(id);
    if (idx < 0)
        return;

    const Connection conn = currentWorkspace().hosts[idx];
    const ResolvedCredential resolved = currentWorkspace().resolveCredential(conn);
    const LaunchCommand checkCmd = buildLaunchCommand(conn, resolved, false, m_toolFinder);
    if (!checkCmd.isValid()) {
        const QString reason = missingToolMessage(conn.protocol, checkCmd.error);
        setRawError(reason);
        emit launchFailed(conn.id, conn.name, conn.protocol, reason);
        return;
    }

    // SSH handles ProxyJump bastions and interactive diagnostics inside its own terminal.
    const bool needsPrecheck = m_precheckEnabled && !force
        && conn.protocol != QStringLiteral("ssh");
    if (!needsPrecheck) {
        proceedAfterPrecheck(conn, forcePrompt);
        return;
    }

    const QString host = conn.probeHost();
    const int port = conn.effectivePort();
    if (host.isEmpty() || port <= 0) {
        setRawError(tr("Host cannot be empty."));
        return;
    }
    if (m_launchingId == id)
        return;

    m_launchingId = id;
    emit launchingChanged();
    m_probes.insert(id, {ProbeState::Checking, -1});
    rebuildView();
    setStatus(StatusKind::Prechecking, false, {conn.name});

    const QString wsId = currentWorkspace().meta.id;
    const QString targetDisplay = (conn.protocol == QStringLiteral("web"))
        ? conn.targetUrl()
        : QStringLiteral("%1:%2").arg(host).arg(port);

    auto *socket = new QTcpSocket(this);
    auto *timer = new QTimer(socket);
    auto *elapsed = new QElapsedTimer();
    auto finished = std::make_shared<bool>(false);
    timer->setSingleShot(true);

    auto complete = [this, socket, elapsed, finished, conn, wsId, host, port, targetDisplay, forcePrompt](bool online, const QString &failReason) {
        if (*finished)
            return;
        *finished = true;
        const int ms = online ? static_cast<int>(elapsed->elapsed()) : -1;
        delete elapsed;
        socket->abort();
        socket->deleteLater();

        if (m_launchingId == conn.id) {
            m_launchingId.clear();
            emit launchingChanged();
        }
        if (currentWorkspace().meta.id != wsId)
            return;

        m_probes.insert(conn.id, {online ? ProbeState::Online : ProbeState::Offline, ms});
        rebuildView();

        if (online) {
            const int liveIdx = hostIndexById(conn.id);
            proceedAfterPrecheck(liveIdx >= 0 ? currentWorkspace().hosts[liveIdx] : conn, forcePrompt);
            return;
        }

        const QString reason = failReason.isEmpty()
            ? tr("Timed out reaching %1:%2 — verify your network or VPN connection.").arg(host).arg(port)
            : failReason;
        setRawError(tr("%1 is unreachable: %2").arg(conn.name, reason));
        emit launchUnreachable(conn.id, conn.name, conn.protocol, targetDisplay, reason);
    };

    connect(socket, &QTcpSocket::connected, this, [complete]() { complete(true, {}); });
    connect(socket, &QTcpSocket::errorOccurred, this, [complete, socket, host, port](QAbstractSocket::SocketError err) {
        QString reason;
        if (err == QAbstractSocket::HostNotFoundError)
            reason = tr("Could not resolve host \"%1\".").arg(host);
        else if (err == QAbstractSocket::ConnectionRefusedError)
            reason = tr("Connection refused on port %1.").arg(port);
        else
            reason = socket->errorString();
        complete(false, reason);
    });
    connect(timer, &QTimer::timeout, this, [complete]() { complete(false, {}); });

    elapsed->start();
    timer->start(m_probeTimeoutMs);
    socket->connectToHost(host, static_cast<quint16>(port));
}

void Backend::proceedAfterPrecheck(const Connection &conn, bool forcePrompt) {
    const int idx = hostIndexById(conn.id);
    const Connection liveConn = idx >= 0 ? currentWorkspace().hosts[idx] : conn;
    const ResolvedCredential resolved = currentWorkspace().resolveCredential(liveConn);

    if (liveConn.protocol == QStringLiteral("vnc")) {
        if (!forcePrompt && resolved.hasKeyringPassword && !resolved.keyringId.isEmpty()
            && m_keyring && !m_demoMode) {
            m_keyring->lookup(resolved.keyringId, [this, liveConn, resolved](bool ok, const QString &secret, const QString &) {
                launchWithPassword(liveConn, resolved, ok ? secret : QString());
            });
            return;
        }
        launchWithPassword(liveConn, resolved, {});
        return;
    }

    if (liveConn.protocol != QStringLiteral("rdp")) {
        launchWithPassword(liveConn, resolved, {});
        return;
    }

    if (!forcePrompt && !resolved.username.isEmpty() && resolved.hasKeyringPassword
        && !resolved.keyringId.isEmpty() && m_keyring && !m_demoMode) {
        m_keyring->lookup(resolved.keyringId, [this, liveConn, resolved](bool ok, const QString &secret, const QString &err) {
            if (!ok) {
                if (!m_hasCustomLaunchRunner) {
                    launchWithPassword(liveConn, resolved, {});
                    return;
                }
                emit rdpLoginRequested(liveConn.id, buildRdpPromptInfo(
                    liveConn, resolved, err.isEmpty() ? tr("No password found in keyring.") : err));
                return;
            }
            launchWithPassword(liveConn, resolved, secret);
        });
        return;
    }

    if (!forcePrompt && !m_hasCustomLaunchRunner) {
        launchWithPassword(liveConn, resolved, {});
        return;
    }

    emit rdpLoginRequested(liveConn.id, buildRdpPromptInfo(liveConn, resolved));
}

void Backend::storeSecretForHostOrCredential(const QString &hostId, const QString &username,
                                             const QString &domain, const QString &password,
                                             bool saveToKeyring) {
    if (!saveToKeyring || !m_keyring || m_demoMode || password.isEmpty())
        return;
    const int idx = hostIndexById(hostId);
    if (idx < 0)
        return;

    Connection conn = currentWorkspace().hosts[idx];
    const ResolvedCredential resolved = currentWorkspace().resolveCredential(conn);
    const QString cleanUser = username.trimmed();
    const QString cleanDomain = domain.trimmed();
    const QString wsId = currentWorkspace().meta.id;

    if (!resolved.credentialId.isEmpty()
        && cleanUser == resolved.username
        && cleanDomain == resolved.domain) {
        const QString credId = resolved.credentialId;
        const QString credName = resolved.credentialName.isEmpty() ? conn.name : resolved.credentialName;
        m_keyring->store(credId, credName, password, [this, credId, wsId](bool ok, const QString &err) {
            if (!ok) {
                setRawError(err);
                return;
            }
            if (currentWorkspace().meta.id != wsId)
                return;
            const int ci = credIndexById(credId);
            if (ci >= 0) {
                currentWorkspace().credentials[ci].hasKeyringPassword = true;
                if (currentWorkspace().linked)
                    saveState();
                else
                    save(false);
                rebuildCredentialsView();
                rebuildView();
            }
        });
        return;
    }

    if (cleanUser != resolved.username
        || cleanDomain != resolved.domain
        || !resolved.credentialId.isEmpty()
        || currentWorkspace().hosts[idx].credentialMode != QStringLiteral("custom")) {
        pushUndoSnapshot();
        currentWorkspace().hosts[idx].credentialMode = QStringLiteral("custom");
        currentWorkspace().hosts[idx].credentialId.clear();
        currentWorkspace().hosts[idx].username = cleanUser;
        currentWorkspace().hosts[idx].domain = cleanDomain;
        currentWorkspace().hosts[idx].keyFile.clear();
        conn = currentWorkspace().hosts[idx];
        save(false);
        rebuildCredentialsView();
        rebuildView();
    }

    m_keyring->store(conn.id, conn.name, password, [this, hostId = conn.id, wsId](bool ok, const QString &err) {
        if (!ok) {
            setRawError(err);
            return;
        }
        if (currentWorkspace().meta.id != wsId)
            return;
        const int hi = hostIndexById(hostId);
        if (hi >= 0) {
            currentWorkspace().hosts[hi].hasKeyringPassword = true;
            if (currentWorkspace().linked)
                saveState();
            else
                save(false);
            rebuildView();
        }
    });
}

void Backend::submitRdpCredentials(const QString &id, const QString &username,
                                   const QString &domain, const QString &password,
                                   bool saveToKeyring) {
    const int idx = hostIndexById(id);
    if (idx < 0)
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

    storeSecretForHostOrCredential(id, cleanUser, cleanDomain, password, saveToKeyring);
    const int liveIdx = hostIndexById(id);
    launchWithPassword(liveIdx >= 0 ? currentWorkspace().hosts[liveIdx] : conn, effective, password, true);
}

void Backend::openRdpSession(const Connection &conn, const ResolvedCredential &resolved,
                             const QString &password) {
    const bool canSave = !m_demoMode && m_keyring
        && !m_toolFinder(QStringLiteral("secret-tool")).isEmpty();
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
    connect(session, &RdpSession::saveCredentialsRequested, this,
            [this](const QString &hostId, const QString &user, const QString &domain,
                   const QString &pwd, bool saveFlag) {
                storeSecretForHostOrCredential(hostId, user, domain, pwd, saveFlag);
            });
    connect(session, &RdpSession::windowClosed, session, &QObject::deleteLater);
    const QString wsId = currentWorkspace().meta.id;
    const QString hostId = conn.id;
    connect(session, &RdpSession::stateChanged, this, [this, session, hostId, wsId]() {
        if (currentWorkspace().meta.id != wsId)
            return;
        if (session->state() == QStringLiteral("connected")) {
            m_probes.insert(hostId, {ProbeState::Online, 1});
            rebuildView();
        } else if (session->state() == QStringLiteral("error")) {
            m_probes.insert(hostId, {ProbeState::Offline, -1});
            rebuildView();
        }
    });
    // RdpViewerWindow starts the session once window/fullscreen geometry settles.
    emit rdpSessionRequested(session);
}

void Backend::openVncSession(const Connection &conn, const ResolvedCredential &resolved,
                             const QString &password) {
    const bool canSave = !m_demoMode && m_keyring
        && !m_toolFinder(QStringLiteral("secret-tool")).isEmpty();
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
    connect(session, &VncSession::saveCredentialsRequested, this,
            [this](const QString &hostId, const QString &user, const QString &pwd, bool saveFlag) {
                storeSecretForHostOrCredential(hostId, user, {}, pwd, saveFlag);
            });
    connect(session, &VncSession::windowClosed, session, &QObject::deleteLater);
    const QString wsId = currentWorkspace().meta.id;
    const QString hostId = conn.id;
    connect(session, &VncSession::stateChanged, this, [this, session, hostId, wsId]() {
        if (currentWorkspace().meta.id != wsId)
            return;
        if (session->state() == QStringLiteral("connected")) {
            m_probes.insert(hostId, {ProbeState::Online, 1});
            rebuildView();
        } else if (session->state() == QStringLiteral("error")) {
            m_probes.insert(hostId, {ProbeState::Offline, -1});
            rebuildView();
        }
    });
    emit vncSessionRequested(session);
    session->start();
}

void Backend::launchWithPassword(const Connection &conn, const ResolvedCredential &resolved,
                                 const QString &password, bool forceStdin) {
    const bool useStdin = (forceStdin || !password.isEmpty()) && conn.protocol == QStringLiteral("rdp");
    const LaunchCommand cmd = buildLaunchCommand(conn, resolved, useStdin, m_toolFinder);
    if (!cmd.isValid()) {
        const QString reason = missingToolMessage(conn.protocol, cmd.error);
        setRawError(reason);
        emit launchFailed(conn.id, conn.name, conn.protocol, reason);
        return;
    }

    QString err;
    const QByteArray payload = useStdin ? (password.toUtf8() + '\n') : QByteArray();
    if (!m_hasCustomLaunchRunner && conn.protocol == QStringLiteral("vnc")) {
        openVncSession(conn, resolved, password);
    } else if (!m_hasCustomLaunchRunner && conn.protocol == QStringLiteral("rdp")) {
        openRdpSession(conn, resolved, password);
    } else if (!m_launchRunner(cmd, payload, &err)) {
        setRawError(err);
        emit launchFailed(conn.id, conn.name, conn.protocol, err);
        return;
    } else {
        emit launchSucceeded(conn.id, conn.protocol);
    }

    const int idx = hostIndexById(conn.id);
    if (idx >= 0) {
        currentWorkspace().hosts[idx].lastConnected = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        if (m_singleFileMode)
            save(false);
        else
            saveState();
        rebuildView();
    }
    setStatus(StatusKind::Connected, false, {conn.name});
}

void Backend::probeSelected() {
    if (hostIndexById(m_selectedId) < 0)
        return;
    if (!m_probeQueue.contains(m_selectedId))
        m_probeQueue.append(m_selectedId);
    startNextProbes();
}

void Backend::probeVisible() {
    for (const QVariant &v : m_filteredHosts) {
        const QString id = v.toMap().value(QStringLiteral("id")).toString();
        if (!id.isEmpty() && !m_probeQueue.contains(id))
            m_probeQueue.append(id);
    }
    startNextProbes();
}

void Backend::startNextProbes() {
    const QString wsId = currentWorkspace().meta.id;
    while (m_probingCount < kMaxConcurrentProbes && !m_probeQueue.isEmpty()) {
        const QString id = m_probeQueue.takeFirst();
        const int idx = hostIndexById(id);
        if (idx < 0)
            continue;
        const QString host = currentWorkspace().hosts[idx].probeHost();
        const int port = currentWorkspace().hosts[idx].effectivePort();
        const QString name = currentWorkspace().hosts[idx].name;
        if (host.isEmpty() || port <= 0) {
            m_probes.insert(id, {ProbeState::Offline, -1});
            continue;
        }

        m_probes.insert(id, {ProbeState::Checking, -1});
        ++m_probingCount;
        emit probeChanged();
        rebuildView();

        auto *socket = new QTcpSocket(this);
        auto *timer = new QTimer(socket);
        auto *elapsed = new QElapsedTimer();
        auto finished = std::make_shared<bool>(false);
        timer->setSingleShot(true);

        auto complete = [this, socket, elapsed, finished, id, name, wsId](bool online) {
            if (*finished)
                return;
            *finished = true;
            const int ms = online ? static_cast<int>(elapsed->elapsed()) : -1;
            delete elapsed;
            socket->abort();
            socket->deleteLater();
            --m_probingCount;
            // Drop stale status updates if the user switched workspaces mid-probe.
            if (currentWorkspace().meta.id != wsId) {
                emit probeChanged();
                return;
            }
            m_probes.insert(id, {online ? ProbeState::Online : ProbeState::Offline, ms});
            emit probeChanged();
            rebuildView();
            if (m_probingCount == 0 && m_probeQueue.isEmpty()) {
                int onlineCount = 0;
                for (const QVariant &v : m_filteredHosts) {
                    if (v.toMap().value(QStringLiteral("probeState")).toString() == QStringLiteral("online"))
                        ++onlineCount;
                }
                if (m_filteredHosts.size() == 1 || id == m_selectedId)
                    setStatus(StatusKind::ProbeDone, !online, {name, QString::number(ms)});
                else
                    setStatus(StatusKind::ProbeBatchDone, false, {}, onlineCount, m_filteredHosts.size());
            }
            startNextProbes();
        };

        connect(socket, &QTcpSocket::connected, this, [complete]() { complete(true); });
        connect(socket, &QTcpSocket::errorOccurred, this, [complete](QAbstractSocket::SocketError) {
            complete(false);
        });
        connect(timer, &QTimer::timeout, this, [complete]() { complete(false); });

        elapsed->start();
        timer->start(m_probeTimeoutMs);
        socket->connectToHost(host, static_cast<quint16>(port));
    }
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
    m_picker->openImport(formatHint);
}

void Backend::openExportPicker(const QString &format) {
    if (!m_picker) {
        setRawError(tr("File picker is not available."));
        return;
    }
    const QString slug = WorkspaceMeta::sanitizeSlug(currentWorkspace().meta.name);
    const QString fileName = (format == QStringLiteral("ssh"))
        ? QStringLiteral("%1-ssh-config").arg(slug)
        : QStringLiteral("%1.uplink.json").arg(slug);
    m_picker->saveExport(QUrl::fromLocalFile(QDir::home().filePath(fileName)), format);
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

    pushUndoSnapshot();
    currentWorkspace().credentials.append(imported.credentials);
    mergeGroups(currentWorkspace().groups, imported.groups);
    currentWorkspace().hosts.append(imported.hosts);
    if (!imported.hosts.isEmpty())
        m_selectedId = imported.hosts.first().id;
    save();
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
    m_statusMessage.clear();
    emit statusChanged();
}

int Backend::defaultPortFor(const QString &protocol, bool useTls) const {
    return m_defaults.defaultPort(protocol, useTls);
}

void Backend::updateConnectionDefaults(const QVariantMap &defaults) {
    m_defaults = ConnectionDefaults::fromVariantMap(defaults, m_defaults);
    m_precheckEnabled = m_defaults.precheckEnabled;
    m_probeTimeoutMs = m_defaults.probeTimeoutMs;
    saveState();
    emit connectionDefaultsChanged();
    setStatus(StatusKind::DefaultsSaved, false);
}

void Backend::resetConnectionDefaults() {
    m_defaults = ConnectionDefaults{};
    m_precheckEnabled = m_defaults.precheckEnabled;
    m_probeTimeoutMs = m_defaults.probeTimeoutMs;
    saveState();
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
    emit statusChanged();
}
