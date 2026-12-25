#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <functional>

#include "connection.h"

class FilePicker;
class Keyring;
class Translator;

using LaunchRunner = std::function<bool(const LaunchCommand &cmd, const QByteArray &stdinData, QString *error)>;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList connections READ connections NOTIFY connectionsChanged)
    Q_PROPERTY(QVariantList groups READ groups NOTIFY connectionsChanged)
    Q_PROPERTY(QVariantMap selectedConnection READ selectedConnection NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedId READ selectedId WRITE setSelectedId NOTIFY selectionChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY filterChanged)
    Q_PROPERTY(QString protocolFilter READ protocolFilter WRITE setProtocolFilter NOTIFY filterChanged)
    Q_PROPERTY(QString groupFilter READ groupFilter WRITE setGroupFilter NOTIFY filterChanged)
    Q_PROPERTY(QString sortMode READ sortMode WRITE setSortMode NOTIFY filterChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY connectionsChanged)
    Q_PROPERTY(int filteredCount READ filteredCount NOTIFY connectionsChanged)
    Q_PROPERTY(int favoriteCount READ favoriteCount NOTIFY connectionsChanged)
    Q_PROPERTY(int recentCount READ recentCount NOTIFY connectionsChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(bool probing READ probing NOTIFY probeChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap availableTools READ availableTools CONSTANT)

public:
    explicit Backend(const QString &configPath = {}, FilePicker *picker = nullptr,
                     Keyring *keyring = nullptr, Translator *translator = nullptr,
                     QObject *parent = nullptr);
    ~Backend() override;

    void setToolFinder(ToolFinder finder);
    void setLaunchRunner(LaunchRunner runner);
    void setProbeTimeoutMs(int timeoutMs);
    void loadDemoData();

    QVariantList connections() const { return m_filtered; }
    QVariantList groups() const { return m_groups; }
    QVariantMap selectedConnection() const;
    QString selectedId() const { return m_selectedId; }
    QString searchQuery() const { return m_searchQuery; }
    QString protocolFilter() const { return m_protocolFilter; }
    QString groupFilter() const { return m_groupFilter; }
    QString sortMode() const { return m_sortMode; }
    int totalCount() const { return m_connections.size(); }
    int filteredCount() const { return m_filtered.size(); }
    int favoriteCount() const;
    int recentCount() const;
    bool canUndo() const { return !m_undoStack.isEmpty(); }
    bool canRedo() const { return !m_redoStack.isEmpty(); }
    bool probing() const { return m_probingCount > 0; }
    QString statusMessage() const { return m_statusMessage; }
    bool statusIsError() const { return m_statusIsError; }
    QVariantMap availableTools() const;

    const QList<Connection> &rawConnections() const { return m_connections; }

    Q_INVOKABLE void setSelectedId(const QString &id);
    Q_INVOKABLE void selectRelative(int delta);
    Q_INVOKABLE void setSearchQuery(const QString &query);
    Q_INVOKABLE void setProtocolFilter(const QString &protocol);
    Q_INVOKABLE void setGroupFilter(const QString &group);
    Q_INVOKABLE void setSortMode(const QString &mode);
    Q_INVOKABLE void clearFilters();

    Q_INVOKABLE QString addConnection(const QVariantMap &data, const QString &password = {});
    Q_INVOKABLE bool updateConnection(const QString &id, const QVariantMap &data,
                                      const QString &password = {}, bool removePassword = false);
    Q_INVOKABLE bool deleteConnection(const QString &id);
    Q_INVOKABLE QString duplicateConnection(const QString &id);
    Q_INVOKABLE void toggleFavorite(const QString &id);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    Q_INVOKABLE void connectSelected();
    Q_INVOKABLE void connectById(const QString &id);
    Q_INVOKABLE void probeSelected();
    Q_INVOKABLE void probeVisible();
    Q_INVOKABLE void copyTarget(const QString &id);
    Q_INVOKABLE void openImportPicker();
    Q_INVOKABLE void openExportPicker();
    Q_INVOKABLE bool importFromPath(const QString &path);
    Q_INVOKABLE bool exportToPath(const QString &path);
    Q_INVOKABLE void clearStatus();
    Q_INVOKABLE int defaultPortFor(const QString &protocol, bool useTls = true) const;

signals:
    void connectionsChanged();
    void selectionChanged();
    void filterChanged();
    void historyChanged();
    void probeChanged();
    void statusChanged();

private:
    enum class ProbeState {
        Unknown,
        Checking,
        Online,
        Offline
    };

    enum class StatusKind {
        None,
        Added,
        Updated,
        Deleted,
        Duplicated,
        Undone,
        Redone,
        Connected,
        Copied,
        Imported,
        ImportedWithSkipped,
        Exported,
        KeyringSaved,
        KeyringRemoved,
        ProbeDone,
        ProbeBatchDone,
        RawError
    };

    struct ProbeInfo {
        ProbeState state = ProbeState::Unknown;
        int latencyMs = -1;
    };

    int indexById(const QString &id) const;
    void pushUndoSnapshot();
    bool save(bool reportError = true);
    void rebuildView();
    void setStatus(StatusKind kind, bool isError = false, const QStringList &args = {}, int count = 0, int count2 = 0);
    void setRawError(const QString &message);
    void refreshStatusText();
    void startNextProbes();
    void launchWithPassword(const Connection &conn, const QString &password);

    QString m_configPath;
    bool m_demoMode = false;
    FilePicker *m_picker = nullptr;
    Keyring *m_keyring = nullptr;
    Translator *m_translator = nullptr;
    ToolFinder m_toolFinder;
    LaunchRunner m_launchRunner;
    int m_probeTimeoutMs = 1500;

    QList<Connection> m_connections;
    QVariantList m_filtered;
    QVariantList m_groups;
    QHash<QString, ProbeInfo> m_probes;
    QStringList m_probeQueue;
    int m_probingCount = 0;

    QList<QList<Connection>> m_undoStack;
    QList<QList<Connection>> m_redoStack;

    QString m_selectedId;
    QString m_searchQuery;
    QString m_protocolFilter = QStringLiteral("all");
    QString m_groupFilter = QStringLiteral("__all__");
    QString m_sortMode = QStringLiteral("name");

    StatusKind m_statusKind = StatusKind::None;
    bool m_statusIsError = false;
    QStringList m_statusArgs;
    int m_statusCount = 0;
    int m_statusCount2 = 0;
    QString m_statusMessage;
};
