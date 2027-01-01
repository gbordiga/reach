#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <functional>

#include "connection.h"
#include "discovery_fingerprint.h"

inline constexpr int kMaxConcurrentDiscoveryProbes = 64;
inline constexpr int kDiscoveryConnectTimeoutMs = 700;

struct ExistingHostRef {
    QString id;
    QString name;
    QString probeHost;
    QString protocol;
    int port = 0;
    QString group;
    QString deviceType;
    QString effectiveDeviceType;
    QString notes;
};

class DiscoveryService : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(QString targetCidr READ targetCidr NOTIFY targetCidrChanged)
    Q_PROPERTY(int scannedTargets READ scannedTargets NOTIFY progressChanged)
    Q_PROPERTY(int totalTargets READ totalTargets NOTIFY progressChanged)
    Q_PROPERTY(int scannedHosts READ scannedHosts NOTIFY progressChanged)
    Q_PROPERTY(int totalHosts READ totalHosts NOTIFY progressChanged)
    Q_PROPERTY(int foundCount READ foundCount NOTIFY resultsChanged)
    Q_PROPERTY(int newCount READ newCount NOTIFY resultsChanged)
    Q_PROPERTY(int extraPortCount READ extraPortCount NOTIFY resultsChanged)
    Q_PROPERTY(int savedCount READ savedCount NOTIFY resultsChanged)
    Q_PROPERTY(int hiddenCount READ hiddenCount NOTIFY resultsChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorChanged)
    Q_PROPERTY(QVariantList localSubnets READ localSubnets NOTIFY localSubnetsChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
    Q_PROPERTY(bool extendedPorts READ extendedPorts WRITE setExtendedPorts NOTIFY settingsChanged)
    Q_PROPERTY(QString customPortsText READ customPortsText WRITE setCustomPortsText NOTIFY settingsChanged)
    Q_PROPERTY(QStringList ignoredHosts READ ignoredHosts NOTIFY settingsChanged)
    Q_PROPERTY(bool scanCompleted READ scanCompleted NOTIFY scanningChanged)

public:
    using ProbeRunner = std::function<QObject *(
        QObject *owner, const QString &ip, int port, int timeoutMs,
        std::function<void(bool open, const ServiceFingerprint &fp)> complete)>;
    using ArpReader = std::function<QHash<QString, QString>()>;
    using PtrLookup = std::function<void(const QString &ip, std::function<void(const QString &hostname)> complete)>;
    using ForwardLookup = std::function<void(const QString &hostname, std::function<void(const QStringList &ips)> complete)>;

    explicit DiscoveryService(QObject *parent = nullptr);
    ~DiscoveryService() override;

    // Test hooks for deterministic offline unit tests.
    void setProbeRunner(ProbeRunner runner);
    void setArpReader(ArpReader reader);
    void setPtrLookup(PtrLookup lookup);
    void setForwardLookup(ForwardLookup lookup);
    void setConnectTimeoutMs(int timeoutMs);

    // Sync active workspace state from Backend (never mutates workspace files).
    void setWorkspaceContext(const QList<ExistingHostRef> &hosts, const DiscoverySettings &settings);
    void setExistingHosts(const QList<ExistingHostRef> &hosts);
    DiscoverySettings currentSettings() const;

    bool scanning() const { return m_scanning; }
    bool scanCompleted() const { return m_scanCompleted; }
    QString targetCidr() const { return m_targetCidr; }
    int scannedTargets() const { return m_scannedTargets; }
    int totalTargets() const { return m_totalTargets; }
    int scannedHosts() const { return m_scannedHosts; }
    int totalHosts() const { return m_totalHosts; }
    int foundCount() const { return m_results.size(); }
    int newCount() const { return m_newCount; }
    int extraPortCount() const { return m_extraPortCount; }
    int savedCount() const { return m_savedCount; }
    int hiddenCount() const { return m_hiddenCount; }
    QString errorMessage() const { return m_errorMessage; }
    QVariantList localSubnets() const { return m_localSubnets; }
    QVariantList results() const { return m_results; }
    bool extendedPorts() const { return m_extendedPorts; }
    QString customPortsText() const { return m_customPortsText; }
    QStringList ignoredHosts() const;

    void setExtendedPorts(bool enabled);
    void setCustomPortsText(const QString &text);

    Q_INVOKABLE void refreshLocalSubnets();
    Q_INVOKABLE QVariantMap previewCidr(const QString &cidr) const;
    Q_INVOKABLE bool startScan(const QString &cidr, bool extendedPorts, const QString &customPortsText);
    Q_INVOKABLE bool startScanTargets(const QStringList &targets, bool extendedPorts = false);
    Q_INVOKABLE void stopScan();
    Q_INVOKABLE void clearResults();
    Q_INVOKABLE void setHostIgnored(const QString &ip, const QString &mac, bool ignored);
    Q_INVOKABLE void clearError();

signals:
    void scanningChanged();
    void targetCidrChanged();
    void progressChanged();
    void resultsChanged();
    void errorChanged();
    void localSubnetsChanged();
    void settingsChanged();

private:
    struct HostRecord {
        QString ip;
        QString mac;
        QString vendor;
        QString hostname;
        int bestLatencyMs = -1;
        QList<ServiceFingerprint> services;
        bool ptrRequested = false;
    };

    void setError(const QString &msg);
    void resolveExistingHostnames();
    void launchQueuedProbes();
    void scheduleFlush(bool immediate);
    void rebuildResults();
    QString ignoreKeyFor(const QString &ip, const QString &mac) const;
    bool isHostIgnored(const QString &ip, const QString &mac) const;
    void cancelActiveProbes();
    void finishScan();

    ProbeRunner m_probeRunner;
    ArpReader m_arpReader;
    PtrLookup m_ptrLookup;
    ForwardLookup m_forwardLookup;
    int m_connectTimeoutMs = kDiscoveryConnectTimeoutMs;

    QList<ExistingHostRef> m_existingHosts;
    QHash<QString, QSet<QString>> m_resolvedExistingIps; // lowercased domain -> resolved IPv4s
    QSet<QString> m_forwardRequestedHosts;
    bool m_extendedPorts = false;
    QString m_customPortsText;
    QSet<QString> m_ignoredHosts;

    bool m_scanning = false;
    bool m_launching = false;
    bool m_scanCompleted = false;
    quint64 m_generation = 0;
    QString m_targetCidr;
    QString m_errorMessage;
    QVariantList m_localSubnets;

    QHash<QString, QString> m_arpTable;
    QList<QPair<QString, int>> m_queue;
    QList<QObject *> m_activeProbes;
    QHash<QString, HostRecord> m_hosts;
    QHash<QString, int> m_remainingPortsPerHost;

    int m_scannedTargets = 0;
    int m_totalTargets = 0;
    int m_scannedHosts = 0;
    int m_totalHosts = 0;

    QVariantList m_results;
    int m_newCount = 0;
    int m_extraPortCount = 0;
    int m_savedCount = 0;
    int m_hiddenCount = 0;

    QTimer m_flushTimer;
    bool m_dirty = false;
    bool m_progressDirty = false;
};
