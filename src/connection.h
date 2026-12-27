#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <functional>

struct SaveWorkspaceOptions {
    bool omitKeyringFlags = false;
    bool omitLocalFields = false;
};

struct Credential {
    QString id;
    QString name;
    QString kind = QStringLiteral("password"); // password | ssh-key | user
    QString username;
    QString domain;
    QString keyFile;
    bool hasKeyringPassword = false;
    QString notes;

    static QStringList kinds();
    static bool isValidKind(const QString &kind);
    static QString newId();

    QJsonObject toJson(const SaveWorkspaceOptions &opts = {}) const;
    static Credential fromJson(const QJsonObject &obj);
    QVariantMap toVariantMap() const;
    static Credential fromVariantMap(const QVariantMap &map);
    static Credential fromVariantMap(const QVariantMap &map, const Credential &base);
    QString displaySummary() const;
    bool matchesSearch(const QString &query) const;
};

struct GroupConfig {
    QString path;
    QString defaultCredentialId;
    QString defaultDeviceType;

    QJsonObject toJson() const;
    static GroupConfig fromJson(const QJsonObject &obj);
};

struct Connection {
    QString id;
    QString name;
    QString protocol = QStringLiteral("ssh");
    QString deviceType; // empty = auto (inherit group default, else heuristic) | Connection::deviceTypes()
    QString group;
    QString host;
    int port = 0;
    QString credentialMode = QStringLiteral("inherit"); // inherit | linked | custom | none
    QString credentialId;
    QString username;
    QString domain;
    QString keyFile;
    QString extraArgs;
    bool useTls = true;
    bool ignoreCert = false;
    bool fullscreen = false;
    bool audio = false;
    bool dynamicRes = true;
    bool favorite = false;
    bool hasKeyringPassword = false;
    QString notes;
    QString lastConnected;

    static QStringList protocols();
    static QStringList deviceTypes();
    static QStringList credentialModes();
    static bool isValidProtocol(const QString &protocol);
    static bool isValidDeviceType(const QString &deviceType);
    static bool isValidCredentialMode(const QString &mode);
    static int defaultPort(const QString &protocol, bool useTls = true);
    static QString newId();

    QJsonObject toJson(const SaveWorkspaceOptions &opts = {}) const;
    static Connection fromJson(const QJsonObject &obj);
    QVariantMap toVariantMap() const;
    static Connection fromVariantMap(const QVariantMap &map);
    static Connection fromVariantMap(const QVariantMap &map, const Connection &base);

    int effectivePort() const;
    QString inferredDeviceType() const;
    QString effectiveDeviceType() const;
    QString probeHost() const;
    QString targetUrl() const;
    QString displayTarget(const QString &effectiveUser = {}, const QString &effectiveDomain = {}) const;
    QString copyText(const QString &effectiveUser = {}, const QString &effectiveKeyFile = {}) const;
    bool matchesSearch(const QString &query, const QString &extraText = {}) const;
};

struct WorkspaceMeta {
    QString id;
    QString name = QStringLiteral("Default");
    QString color = QStringLiteral("blue"); // blue | green | orange | red | cyan | magenta
    QString defaultCredentialId;
    QString notes;
    int sidebarWidth = 0;   // 0 = responsive default
    int inspectorWidth = 0; // 0 = responsive default

    static QStringList colors();
    static QString sanitizeSlug(const QString &name);
    static int clampSidebarWidth(int w);
    static int clampInspectorWidth(int w);
    QJsonObject toJson(const SaveWorkspaceOptions &opts = {}) const;
    static WorkspaceMeta fromJson(const QJsonObject &obj);
    QVariantMap toVariantMap() const;
};

struct ConnectionDefaults {
    QString defaultProtocol = QStringLiteral("ssh");
    bool precheckEnabled = true;
    int probeTimeoutMs = 1500;

    int sshPort = 22;
    QString sshCredentialMode = QStringLiteral("inherit");
    QString sshExtraArgs;

    int rdpPort = 3389;
    QString rdpCredentialMode = QStringLiteral("inherit");
    bool rdpFullscreen = false;
    bool rdpDynamicRes = true;
    bool rdpAudio = false;
    bool rdpIgnoreCert = false;

    int vncPort = 5900;
    QString vncCredentialMode = QStringLiteral("inherit");
    bool vncIgnoreCert = false;

    bool webUseTls = true;
    bool webIgnoreCert = false;

    int defaultPort(const QString &protocol, bool useTls = true) const;
    QJsonObject toJson() const;
    static ConnectionDefaults fromJson(const QJsonObject &obj);
    QVariantMap toVariantMap() const;
    static ConnectionDefaults fromVariantMap(const QVariantMap &map);
    static ConnectionDefaults fromVariantMap(const QVariantMap &map, const ConnectionDefaults &base);
};

struct ResolvedCredential {
    QString sourceKind = QStringLiteral("none"); // none | workspace | group | linked | custom | missing
    QString sourceLabel; // Group path, credential name, or empty
    QString credentialId;
    QString credentialName;
    QString credentialKind;
    QString username;
    QString domain;
    QString keyFile;
    QString keyringId; // ID used with secret-tool lookup (credential ID or host ID)
    bool hasKeyringPassword = false;

    QVariantMap toVariantMap() const;
};

struct LinkedWorkspaceEntry {
    QString path;
    bool readOnly = false;
};

struct LocalWorkspaceState {
    int sidebarWidth = 0;
    int inspectorWidth = 0;
    QHash<QString, QString> lastConnected; // hostId -> ISO timestamp
    QSet<QString> favorites;               // hostIds
    QSet<QString> localKeyringIds;         // credentialId or hostId saved in this machine's keyring
};

struct AppState {
    QString activeWorkspaceId;
    ConnectionDefaults connectionDefaults;
    QList<LinkedWorkspaceEntry> linkedWorkspaces;
    QHash<QString, LocalWorkspaceState> workspaceStates; // keyed by workspaceId
};

struct WorkspaceData {
    WorkspaceMeta meta;
    QList<Credential> credentials;
    QList<GroupConfig> groups;
    QList<Connection> hosts;
    QString filePath;
    bool linked = false;
    bool readOnly = false;           // effective read-only (configured or filesystem non-writable)
    bool configuredReadOnly = false; // user's readOnly preference for linked workspace
    bool missing = false;            // linked path currently unavailable on disk
    QString contentHash;             // SHA-256 hex of the file bytes last loaded/saved
    QDateTime lastModified;          // mtime last loaded/saved

    ResolvedCredential resolveCredential(const Connection &host) const;
    int credentialUsageCount(const QString &credId) const;
    QString groupDefaultCredentialId(const QString &groupPath) const;
    void setGroupDefaultCredentialId(const QString &groupPath, const QString &credId);
    QString groupDefaultDeviceType(const QString &groupPath) const;
    void setGroupDefaultDeviceType(const QString &groupPath, const QString &deviceType);
    QString effectiveGroupDeviceType(const QString &groupPath) const;
    QString resolveDeviceType(const Connection &host, bool *inferred = nullptr,
                              QString *sourceKind = nullptr, QString *sourceLabel = nullptr) const;
    QStringList allGroupPaths() const;
};

struct ImportStats {
    int imported = 0;
    int importedCredentials = 0;
    int skippedCredentials = 0;
    int skippedInlineSecrets = 0;
    int skippedAutofillSecrets = 0;
    int skippedNameSecrets = 0;
    int skippedTrash = 0;
    int totalSkippedSecrets() const {
        return skippedCredentials + skippedInlineSecrets + skippedAutofillSecrets + skippedNameSecrets;
    }
};

struct LaunchCommand {
    QString program;
    QStringList args;
    bool needsStdinPassword = false;
    QString error;

    bool isValid() const { return !program.isEmpty() && error.isEmpty(); }
};

using ToolFinder = std::function<QString(const QString &)>;

ToolFinder defaultToolFinder();

QString defaultConfigDir();
QString defaultWorkspacesDir();
QString defaultConfigPath();
QString defaultStatePath();
QString workspaceSlugPath(const QString &workspacesDir, const QString &nameOrSlug);

QString expandUserPath(const QString &path);
bool isKeyFileMissingLocal(const QString &keyFile);
QString fileContentHash(const QString &path);
bool isPathReadOnly(const QString &path);
QString canonicalWorkspacePath(const QString &path);

bool loadAppState(const QString &statePath, AppState *out);
bool saveAppState(const QString &statePath, const AppState &state);
void applyLocalWorkspaceState(WorkspaceData &ws, const LocalWorkspaceState &local,
                              bool hasSavedState, bool trustFileKeyringFlag);
void captureLocalWorkspaceState(const WorkspaceData &ws, LocalWorkspaceState &local);

struct DiscoveredWorkspace {
    QString slug;
    WorkspaceData ws;
};

QList<DiscoveredWorkspace> loadAllWorkspaces(
    const QString &workspacesDir,
    const AppState &state,
    QHash<QString, LocalWorkspaceState> *migratedOut = nullptr);

bool loadWorkspaceFile(const QString &path, WorkspaceData *out, QString *error);
bool saveWorkspaceFile(const QString &path, const WorkspaceData &ws, QString *error,
                       const SaveWorkspaceOptions &opts = {});

// Legacy convenience wrappers kept for single-file callers/tests.
bool loadConnectionsJson(const QString &path, QList<Connection> *out, QString *error);
bool saveConnectionsJson(const QString &path, const QList<Connection> &connections, QString *error);

bool importRtszFile(const QString &path, QList<Connection> *out, ImportStats *stats, QString *error);
bool importSshConfigFile(const QString &path, QList<Connection> *out, ImportStats *stats, QString *error);
bool exportSshConfigFile(const QString &path, const WorkspaceData &ws, QString *error);
bool importWorkspaceOrConnections(const QString &path, const QString &formatHint,
                                  WorkspaceData *out, ImportStats *stats, QString *error);

LaunchCommand buildLaunchCommand(const Connection &connection,
                                 const ResolvedCredential &resolved,
                                 bool hasPassword,
                                 const ToolFinder &findTool = defaultToolFinder());

void removeCredentialReferences(WorkspaceData &ws, const QString &credId);
void mergeGroups(QList<GroupConfig> &dst, const QList<GroupConfig> &src);
QString extractProxyJumpFromExtraArgs(const QString &extraArgs);

bool launchDetachedWithStdin(const QString &program, const QStringList &args,
                             const QByteArray &stdinData, QString *error);

QList<WorkspaceData> demoWorkspaces();
