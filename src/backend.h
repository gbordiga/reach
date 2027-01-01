#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <functional>

#include "connection.h"
#include "rdpviewer.h"
#include "vncviewer.h"

class FilePicker;
class DiscoveryService;
struct WorkspaceWriteResult;
class Keyring;
class QFileSystemWatcher;
class Translator;

using LaunchRunner = std::function<bool(const LaunchCommand &cmd, const QByteArray &stdinData, QString *error)>;

class Backend : public QObject {
    Q_OBJECT
    // Multi-workspace state.
    Q_PROPERTY(QVariantList workspaces READ workspaces NOTIFY workspacesChanged)
    Q_PROPERTY(QVariantMap activeWorkspace READ activeWorkspace NOTIFY workspacesChanged)
    Q_PROPERTY(QString activeWorkspaceId READ activeWorkspaceId NOTIFY workspacesChanged)
    Q_PROPERTY(bool activeWorkspaceReadOnly READ activeWorkspaceReadOnly NOTIFY workspacesChanged)
    Q_PROPERTY(bool activeWorkspaceLinked READ activeWorkspaceLinked NOTIFY workspacesChanged)
    Q_PROPERTY(bool activeWorkspaceMissing READ activeWorkspaceMissing NOTIFY workspacesChanged)
    Q_PROPERTY(bool workspaceConflict READ workspaceConflict NOTIFY workspacesChanged)
    Q_PROPERTY(QString viewMode READ viewMode WRITE setViewMode NOTIFY viewModeChanged)

    // Hosts view.
    Q_PROPERTY(QVariantList connections READ connections NOTIFY connectionsChanged)
    Q_PROPERTY(QVariantList hostRows READ hostRows NOTIFY connectionsChanged)
    Q_PROPERTY(QVariantList groupTree READ groupTree NOTIFY connectionsChanged)
    Q_PROPERTY(QVariantList groups READ groups NOTIFY connectionsChanged)
    Q_PROPERTY(QVariantMap selectedConnection READ selectedConnection NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedId READ selectedId WRITE setSelectedId NOTIFY selectionChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY filterChanged)
    Q_PROPERTY(QString protocolFilter READ protocolFilter WRITE setProtocolFilter NOTIFY filterChanged)
    Q_PROPERTY(QString deviceTypeFilter READ deviceTypeFilter WRITE setDeviceTypeFilter NOTIFY filterChanged)
    Q_PROPERTY(QString groupFilter READ groupFilter WRITE setGroupFilter NOTIFY filterChanged)
    Q_PROPERTY(QString sortMode READ sortMode WRITE setSortMode NOTIFY filterChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY connectionsChanged)
    Q_PROPERTY(int filteredCount READ filteredCount NOTIFY connectionsChanged)
    Q_PROPERTY(int favoriteCount READ favoriteCount NOTIFY connectionsChanged)
    Q_PROPERTY(int recentCount READ recentCount NOTIFY connectionsChanged)

    // Centralized credentials view.
    Q_PROPERTY(QVariantList credentials READ credentials NOTIFY credentialsChanged)
    Q_PROPERTY(QVariantList allCredentials READ allCredentials NOTIFY credentialsChanged)
    Q_PROPERTY(QVariantMap selectedCredential READ selectedCredential NOTIFY credentialSelectionChanged)
    Q_PROPERTY(QString selectedCredentialId READ selectedCredentialId WRITE setSelectedCredentialId NOTIFY credentialSelectionChanged)
    Q_PROPERTY(int credentialCount READ credentialCount NOTIFY credentialsChanged)
    Q_PROPERTY(QString credentialSearchQuery READ credentialSearchQuery WRITE setCredentialSearchQuery NOTIFY filterChanged)

    // Common state.
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(bool probing READ probing NOTIFY probeChanged)
    Q_PROPERTY(int probeRevision READ probeRevision NOTIFY probeChanged)
    Q_PROPERTY(bool launching READ launching NOTIFY launchingChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap availableTools READ availableTools NOTIFY toolsChanged)
    Q_PROPERTY(int sidebarWidth READ sidebarWidth NOTIFY columnWidthsChanged)
    Q_PROPERTY(int inspectorWidth READ inspectorWidth NOTIFY columnWidthsChanged)
    Q_PROPERTY(QVariantMap connectionDefaults READ connectionDefaults NOTIFY connectionDefaultsChanged)
    Q_PROPERTY(QObject *discovery READ discovery CONSTANT)

public:
    explicit Backend(const QString &configPath = {}, FilePicker *picker = nullptr,
                     Keyring *keyring = nullptr, Translator *translator = nullptr,
                     QObject *parent = nullptr);
    ~Backend() override;

    void setToolFinder(ToolFinder finder);
    void setLaunchRunner(LaunchRunner runner);
    void setProbeTimeoutMs(int timeoutMs);
    void setPrecheckEnabled(bool enabled);
    void loadDemoData();

    QVariantList workspaces() const { return m_workspaceList; }
    QVariantMap activeWorkspace() const;
    QString activeWorkspaceId() const;
    bool activeWorkspaceReadOnly() const;
    bool activeWorkspaceLinked() const;
    bool activeWorkspaceMissing() const;
    bool workspaceConflict() const { return m_workspaceConflict || m_workspaceReloadFailed; }
    QString viewMode() const { return m_viewMode; }

    QVariantList connections() const { return m_filteredHosts; }
    QVariantList hostRows() const { return m_hostRows; }
    QVariantList groupTree() const { return m_groupTree; }
    QVariantList groups() const { return m_groups; }
    QVariantMap selectedConnection() const;
    QString selectedId() const { return m_selectedId; }
    QString searchQuery() const { return m_searchQuery; }
    QString protocolFilter() const { return m_protocolFilter; }
    QString deviceTypeFilter() const { return m_deviceTypeFilter; }
    QString groupFilter() const { return m_groupFilter; }
    QString sortMode() const { return m_sortMode; }
    int totalCount() const;
    int filteredCount() const { return m_filteredHosts.size(); }
    int favoriteCount() const;
    int recentCount() const;

    QVariantList credentials() const { return m_filteredCredentials; }
    QVariantList allCredentials() const { return m_allCredentials; }
    QVariantMap selectedCredential() const;
    QString selectedCredentialId() const { return m_selectedCredentialId; }
    int credentialCount() const;
    QString credentialSearchQuery() const { return m_credentialSearchQuery; }

    bool canUndo() const { return !m_undoStack.isEmpty(); }
    bool canRedo() const { return !m_redoStack.isEmpty(); }
    bool probing() const { return !m_runningProbes.isEmpty(); }
    bool launching() const { return !m_launchingId.isEmpty(); }
    QString statusMessage() const { return m_statusMessage; }
    bool statusIsError() const { return m_statusIsError || hasPendingWorkspaceState(); }
    QVariantMap availableTools() const;
    int sidebarWidth() const;
    int inspectorWidth() const;
    QVariantMap connectionDefaults() const { return m_defaults.toVariantMap(); }
    QObject *discovery() const;

    // Workspace actions.
    Q_INVOKABLE QString createWorkspace(const QString &name, const QString &color = QStringLiteral("blue"),
                                        const QString &notes = {});
    Q_INVOKABLE bool updateWorkspace(const QString &id, const QString &name, const QString &color,
                                     const QString &defaultCredentialId, const QString &notes = {});
    Q_INVOKABLE bool deleteWorkspace(const QString &id);
    Q_INVOKABLE void openLinkWorkspacePicker();
    Q_INVOKABLE void openCreateSharedWorkspacePicker();
    Q_INVOKABLE void openPickNewWorkspaceFile(const QString &suggestedName = {});
    Q_INVOKABLE void openMoveWorkspaceToSharedPicker();
    Q_INVOKABLE QString createSharedWorkspace(const QString &path, const QString &name = {},
                                              const QString &color = QStringLiteral("blue"),
                                              const QString &notes = {});
    Q_INVOKABLE bool moveWorkspaceToSharedFile(const QString &id, const QString &destPath,
                                               bool overwrite = false);
    Q_INVOKABLE bool linkWorkspace(const QString &path, bool readOnly = false);
    Q_INVOKABLE void copyFilePath(const QString &path);
    Q_INVOKABLE bool unlinkWorkspace(const QString &id);
    Q_INVOKABLE bool setWorkspaceReadOnly(const QString &id, bool readOnly);
    Q_INVOKABLE void reloadActiveWorkspace();
    Q_INVOKABLE void openSaveCopyPicker();
    Q_INVOKABLE bool saveWorkspaceCopy(const QString &destPath);
    Q_INVOKABLE void switchWorkspace(const QString &id);
    Q_INVOKABLE bool selectWorkspaceTarget(const QString &workspaceRef);
    Q_INVOKABLE bool openConnectionTarget(const QString &workspaceRef, const QString &hostId);
    Q_INVOKABLE void setColumnWidths(int sidebarWidth, int inspectorWidth);

    // Navigation & filters.
    Q_INVOKABLE void setViewMode(const QString &mode);
    Q_INVOKABLE void setSelectedId(const QString &id);
    Q_INVOKABLE void setSelectedCredentialId(const QString &id);
    Q_INVOKABLE void selectRelative(int delta);
    Q_INVOKABLE void setSearchQuery(const QString &query);
    Q_INVOKABLE void setCredentialSearchQuery(const QString &query);
    Q_INVOKABLE void setProtocolFilter(const QString &protocol);
    Q_INVOKABLE void setDeviceTypeFilter(const QString &deviceType);
    Q_INVOKABLE void setGroupFilter(const QString &group);
    Q_INVOKABLE void toggleGroupExpanded(const QString &groupPath);
    Q_INVOKABLE void toggleSectionExpanded(const QString &sectionKey);
    Q_INVOKABLE void setGroupDefaultCredential(const QString &groupPath, const QString &credentialId);
    Q_INVOKABLE void setGroupDefaultDeviceType(const QString &groupPath, const QString &deviceType);
    Q_INVOKABLE QString createGroup(const QString &parentPath, const QString &name,
                                    const QString &defaultCredentialId = {},
                                    const QString &defaultDeviceType = {});
    Q_INVOKABLE bool renameGroup(const QString &oldPath, const QString &newName);
    Q_INVOKABLE bool moveGroup(const QString &sourcePath, const QString &targetParentPath);
    Q_INVOKABLE bool deleteGroup(const QString &groupPath);
    Q_INVOKABLE bool moveConnectionToGroup(const QString &hostId, const QString &targetGroupPath);
    Q_INVOKABLE int moveConnectionsToGroup(const QStringList &hostIds, const QString &targetGroupPath);
    Q_INVOKABLE int setConnectionsDeviceType(const QStringList &hostIds, const QString &deviceType);
    Q_INVOKABLE int deleteConnections(const QStringList &hostIds);
    Q_INVOKABLE void probeConnections(const QStringList &hostIds);
    Q_INVOKABLE QStringList probeHostsForIds(const QStringList &hostIds) const;
    Q_INVOKABLE void setSortMode(const QString &mode);
    Q_INVOKABLE void clearFilters();

    // Host CRUD.
    Q_INVOKABLE QString addConnection(const QVariantMap &data, const QString &password = {});
    Q_INVOKABLE int importDiscoveredHosts(const QVariantList &entries, const QString &groupPath = {});
    Q_INVOKABLE int enrichDiscoveredHosts(const QVariantList &entries);
    Q_INVOKABLE bool updateConnection(const QString &id, const QVariantMap &data,
                                      const QString &password = {}, bool removePassword = false);
    Q_INVOKABLE bool deleteConnection(const QString &id);
    Q_INVOKABLE QString duplicateConnection(const QString &id);
    Q_INVOKABLE void toggleFavorite(const QString &id);

    // Centralized credential CRUD.
    Q_INVOKABLE QString addCredential(const QVariantMap &data, const QString &secret = {});
    Q_INVOKABLE bool updateCredential(const QString &id, const QVariantMap &data,
                                      const QString &secret = {}, bool removeSecret = false);
    Q_INVOKABLE bool deleteCredential(const QString &id);
    Q_INVOKABLE QString duplicateCredential(const QString &id);
    Q_INVOKABLE QVariantMap credentialUsage(const QString &id) const;
    Q_INVOKABLE void jumpToCredential(const QString &id);
    Q_INVOKABLE void jumpToHost(const QString &id);

    // Undo / Redo.
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    // Actions.
    Q_INVOKABLE void connectSelected(bool force = false);
    Q_INVOKABLE void connectById(const QString &id, bool force = false);
    Q_INVOKABLE void connectRdpPrompted(const QString &id, bool force = false);
    Q_INVOKABLE void submitRdpCredentials(const QString &id, const QString &username,
                                          const QString &domain, const QString &password,
                                          bool saveToKeyring = false);
    Q_INVOKABLE void probeSelected();
    Q_INVOKABLE void probeVisible();
    Q_INVOKABLE QString probeStateFor(const QString &id) const;
    Q_INVOKABLE int probeLatencyFor(const QString &id) const;
    Q_INVOKABLE int sectionOnlineCount(const QString &sectionKey) const;
    int probeRevision() const { return m_probeRevision; }
    Q_INVOKABLE void copyTarget(const QString &id);
    Q_INVOKABLE void openImportPicker(const QString &formatHint = QStringLiteral("auto"));
    Q_INVOKABLE void openExportPicker(const QString &format = QStringLiteral("json"));
    Q_INVOKABLE bool importFromPath(const QString &path, const QString &formatHint = QStringLiteral("auto"));
    Q_INVOKABLE bool exportToPath(const QString &path, const QString &format = QStringLiteral("json"));
    Q_INVOKABLE void clearStatus();
    Q_INVOKABLE int defaultPortFor(const QString &protocol, bool useTls = true) const;
    Q_INVOKABLE void updateConnectionDefaults(const QVariantMap &defaults);
    Q_INVOKABLE void resetConnectionDefaults();
    Q_INVOKABLE QString installPackageForProtocol(const QString &protocol) const;
    Q_INVOKABLE void installClientForProtocol(const QString &protocol);
    Q_INVOKABLE void refreshTools();

signals:
    void toolsChanged();
    void workspacesChanged();
    void newWorkspaceFilePicked(const QString &path);
    void columnWidthsChanged();
    void viewModeChanged();
    void connectionsChanged();
    void selectionChanged();
    void credentialsChanged();
    void credentialSelectionChanged();
    void filterChanged();
    void historyChanged();
    void probeChanged();
    void launchingChanged();
    void launchUnreachable(const QString &id, const QString &name, const QString &protocol,
                           const QString &targetDisplay, const QString &reason);
    void launchFailed(const QString &id, const QString &name, const QString &protocol,
                      const QString &reason);
    void launchSucceeded(const QString &id, const QString &protocol);
    void rdpLoginRequested(const QString &id, const QVariantMap &promptInfo);
    void rdpErrorDialog(const QString &id, const QString &name, const QString &reason, bool certError);
    void rdpSessionRequested(RdpSession *session);
    void vncSessionRequested(VncSession *session);
    void statusChanged();
    void connectionDefaultsChanged();

private:
    enum class ProbeState {
        Unknown,
        Checking,
        Online,
        Offline
    };

    enum class StatusKind {
        None,
        WorkspaceCreated,
        WorkspaceUpdated,
        WorkspaceDeleted,
        WorkspaceLinked,
        WorkspaceUnlinked,
        WorkspaceMovedShared,
        WorkspaceReloaded,
        WorkspaceSwitched,
        Added,
        Updated,
        Deleted,
        Duplicated,
        CredAdded,
        CredUpdated,
        CredDeleted,
        CredDuplicated,
        GroupCreated,
        GroupRenamed,
        GroupMoved,
        GroupDeleted,
        HostMoved,
        GroupCredUpdated,
        GroupTypeUpdated,
        Undone,
        Redone,
        Connected,
        Copied,
        Imported,
        Enriched,
        ImportedWorkspace,
        ImportedWithSkipped,
        Exported,
        ExportedSsh,
        KeyringSaved,
        KeyringRemoved,
        Prechecking,
        ProbeDone,
        ProbeBatchDone,
        InstallingPackage,
        DefaultsSaved,
        DefaultsReset,
        RawError
    };

    struct ProbeInfo {
        ProbeState state = ProbeState::Unknown;
        int latencyMs = -1;
    };

    WorkspaceData &currentWorkspace();
    const WorkspaceData &currentWorkspace() const;
    int workspaceIndexById(const QString &id) const;
    int hostIndexById(const QString &id) const;
    int credIndexById(const QString &id) const;
    void loadMultiWorkspaceStore();
    bool saveState(const std::function<void(AppState &)> &update = {});
    bool hasPendingWorkspaceState() const;
    void syncFileWatcher();
    void handleWatchedFileChanged();
    bool reloadActiveWorkspaceFromDisk(bool fromWatcher);
    void activateWorkspace(const std::function<void(AppState &)> &update = {});
    bool ensureWritable();
    bool commitEdit(WorkspaceData before);
    bool save(bool reportError = true);
    bool saveWorkspace(WorkspaceData &ws, bool reportError, const std::function<bool()> &writeState = {});
    void reportWorkspaceWriteFailure(const WorkspaceWriteResult &result, const WorkspaceData &ws, bool reportError);
    bool saveNewExternalWorkspace(WorkspaceData &destination, const WorkspaceData *source = nullptr);
    void rebuildWorkspacesList();
    void rebuildCredentialsView();
    void rebuildView();
    void syncDiscoveryWorkspace();
    void syncDiscoveryHosts();
    void persistDiscoverySettings();
    void rebuildGroupTree(const WorkspaceData &ws);
    QList<const Connection *> filteredAndSortedHosts(const WorkspaceData &ws) const;
    void rebuildHostRows(const WorkspaceData &ws, const QList<const Connection *> &hosts);
    static QString hostSectionKey(const Connection &host, bool byProtocol);
    QVariantMap hostToUiMap(const Connection &c) const;
    QVariantMap credToUiMap(const Credential &c) const;
    void setStatus(StatusKind kind, bool isError = false, const QStringList &args = {}, int count = 0, int count2 = 0);
    void setRawError(const QString &message);
    void refreshStatusText();
    void startNextProbes(bool notify = true);
    void applyProbeStateToView(const QString &id, ProbeState prevState, ProbeState newState, int latencyMs);
    void scheduleProbeNotify(bool immediate);
    void cancelReachability(bool clearResults = true);
    void invalidateRestoredProbes(const WorkspaceData &before);
    void cancelPendingLaunch();
    void invalidateHostProbe(const QString &id);
    void recordConnected(const QString &workspaceId, const Connection &conn);
    void updateViewerState(const QString &workspaceId, const Connection &conn, const QString &state);
    QString missingToolMessage(const QString &protocol, const QString &fallback) const;
    void startConnectFlow(const QString &id, bool force, bool forcePrompt);
    void proceedAfterPrecheck(const QString &id, bool forcePrompt);
    QVariantMap buildRdpPromptInfo(const Connection &conn, const ResolvedCredential &resolved,
                                   const QString &errorMessage = {}) const;
    bool isKeyringIdReferenced(const QString &id) const;
    bool isKeyringIdInAnyWorkspace(const QString &id) const;
    void flushPendingKeyringRemovals(bool forceAll = false, bool sync = false);
    bool persistWorkspaceAfterKeyring(WorkspaceData &ws, bool isActive);
    bool isDestinationOverwritingLoadedWorkspace(const QString &destPath) const;
    void storeSecretForHostOrCredential(const QString &hostId, const QString &username,
                                        const QString &domain, const QString &password,
                                        bool saveToKeyring,
                                        const QString &targetWorkspaceId = {});
    void openRdpSession(const Connection &conn, const ResolvedCredential &resolved,
                        const QString &password);
    void openVncSession(const Connection &conn, const ResolvedCredential &resolved,
                        const QString &password);
    bool launchWithPassword(const Connection &conn, const ResolvedCredential &resolved,
                            const QString &password, bool forceStdin = false);

    bool m_singleFileMode = false;
    QString m_singleFilePath;
    QString m_workspacesDir;
    QString m_statePath;
    bool m_demoMode = false;

    FilePicker *m_picker = nullptr;
    Keyring *m_keyring = nullptr;
    Translator *m_translator = nullptr;
    ToolFinder m_toolFinder;
    LaunchRunner m_launchRunner;
    bool m_hasCustomLaunchRunner = false;
    bool m_precheckEnabled = true;
    int m_probeTimeoutMs = 1500;

    QList<WorkspaceData> m_workspaces;
    QHash<QString, LocalWorkspaceState> m_workspaceStates;
    QHash<QString, DiscoverySettings> m_discoverySettings;
    QSet<QString> m_pendingWorkspaceStates;
    DiscoveryService *m_discovery = nullptr;
    bool m_syncingDiscovery = false;
    int m_activeWorkspaceIndex = 0;
    bool m_workspaceConflict = false;
    bool m_workspaceReloadFailed = false;
    QString m_moveWorkspaceId;
    QFileSystemWatcher *m_fileWatcher = nullptr;
    QVariantList m_workspaceList;
    QString m_viewMode = QStringLiteral("hosts"); // hosts | credentials

    QVariantList m_filteredHosts;
    QVariantList m_hostRows;
    QVariantList m_groupTree;
    QVariantList m_groups;
    QSet<QString> m_collapsedGroups;
    QSet<QString> m_collapsedSections;
    QVariantList m_allCredentials;
    QVariantList m_filteredCredentials;
    QVariantMap m_cachedTools;
    ConnectionDefaults m_defaults;

    QHash<QString, ProbeInfo> m_probes;
    QHash<QString, int> m_sectionOnlineCounts;
    QStringList m_probeQueue;
    QHash<QString, QObject *> m_runningProbes;
    QTimer m_probeNotifyTimer;
    int m_probeRevision = 0;
    bool m_probeSelectionDirty = false;
    int m_batchCompleted = 0;
    int m_batchOnline = 0;
    QObject *m_launchProbe = nullptr;
    quint64 m_launchGeneration = 0;
    QString m_launchingId;

    QList<WorkspaceData> m_undoStack;
    QList<WorkspaceData> m_redoStack;
    QSet<QString> m_pendingKeyringRemovals;

    QString m_selectedId;
    QString m_selectedCredentialId;
    QString m_searchQuery;
    QString m_credentialSearchQuery;
    QString m_protocolFilter = QStringLiteral("all");
    QString m_deviceTypeFilter = QStringLiteral("all");
    QString m_groupFilter = QStringLiteral("__all__");
    QString m_sortMode = QStringLiteral("name");

    StatusKind m_statusKind = StatusKind::None;
    bool m_statusIsError = false;
    QStringList m_statusArgs;
    int m_statusCount = 0;
    int m_statusCount2 = 0;
    QString m_statusMessage;
};
