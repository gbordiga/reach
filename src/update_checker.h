#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <functional>

class QFile;
class QNetworkReply;

class UpdateChecker : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY stateChanged)
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY stateChanged)
    Q_PROPERTY(bool canInstallUpdate READ canInstallUpdate NOTIFY stateChanged)
    Q_PROPERTY(bool installing READ installing NOTIFY stateChanged)
    Q_PROPERTY(int downloadProgress READ downloadProgress NOTIFY downloadProgressChanged)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY stateChanged)
    Q_PROPERTY(QString releaseUrl READ releaseUrl NOTIFY stateChanged)
    Q_PROPERTY(QString packageName READ packageName NOTIFY stateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
    Q_PROPERTY(bool dismissed READ dismissed NOTIFY dismissedChanged)

public:
    struct PackageAsset {
        QString name;
        QString downloadUrl;
        QString sha256; // lowercase 64-hex if provided by release metadata, empty otherwise
    };

    using ToolFinder = std::function<QString(const QString &)>;
    using LaunchCommandFn = std::function<bool(const QString &program, const QStringList &args, QString *errorOut)>;

    static QString defaultApiUrl();
    static QString defaultReleasesUrl();
    static QString currentPackageArch();
    static QString normalizeVersion(const QString &raw);
    static bool isNewerVersion(const QString &candidate, const QString &current);
    static bool parseLatestRelease(const QByteArray &payload,
                                   QString *versionOut,
                                   QString *urlOut,
                                   QString *errorOut = nullptr,
                                   bool requireGitHubHost = false,
                                   PackageAsset *assetOut = nullptr,
                                   const QString &arch = {});

    explicit UpdateChecker(const QString &currentVersion = QStringLiteral(UPLINK_VERSION),
                           const QUrl &apiUrl = QUrl(defaultApiUrl()),
                           QObject *parent = nullptr);
    ~UpdateChecker() override;

    void setInstallHooksForTesting(ToolFinder toolFinder, LaunchCommandFn launcher, QString archOverride = {});

    QString state() const { return m_state; }
    bool checking() const { return m_state == QStringLiteral("checking"); }
    bool updateAvailable() const {
        return m_state == QStringLiteral("update_available")
            || m_state == QStringLiteral("downloading")
            || m_state == QStringLiteral("installing");
    }
    bool canInstallUpdate() const;
    bool installing() const {
        return m_state == QStringLiteral("downloading")
            || m_state == QStringLiteral("installing");
    }
    int downloadProgress() const { return m_downloadProgress; }
    QString currentVersion() const { return m_currentVersion; }
    QString latestVersion() const { return m_latestVersion; }
    QString releaseUrl() const { return m_releaseUrl; }
    QString packageName() const { return m_packageAsset.name; }
    QString errorMessage() const { return m_errorMessage; }
    bool dismissed() const { return m_dismissed; }

    Q_INVOKABLE void checkNow();
    Q_INVOKABLE void installUpdate();
    Q_INVOKABLE void openReleasePage() const;
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void resetDismissed();

signals:
    void stateChanged();
    void dismissedChanged();
    void downloadProgressChanged();

private:
    void handleReply(QNetworkReply *reply);
    void handleDownloadFinished(QNetworkReply *reply, const QString &tempDirPath, const QString &pkgPath);
    void cleanupActiveDownload();
    bool launchPackageInstaller(const QString &pkgPath, const QString &tempDirPath, QString *errorOut) const;
    bool requiresGitHubHost() const;
    void setDownloadProgress(int percent);
    void setState(const QString &state,
                  const QString &latestVersion = {},
                  const QString &releaseUrl = {},
                  const QString &errorMessage = {},
                  const PackageAsset &asset = {});

    QString m_currentVersion;
    QUrl m_apiUrl;
    QString m_state = QStringLiteral("idle");
    QString m_latestVersion;
    QString m_releaseUrl;
    PackageAsset m_packageAsset;
    QString m_errorMessage;
    int m_downloadProgress = -1;
    bool m_dismissed = false;
    bool m_downloadOverflow = false;
    qint64 m_downloadedBytes = 0;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QPointer<QNetworkReply> m_downloadReply;
    QPointer<QFile> m_downloadFile;
    QString m_activeTempDir;
    ToolFinder m_toolFinder;
    LaunchCommandFn m_launcher;
    QString m_archOverride;
};
