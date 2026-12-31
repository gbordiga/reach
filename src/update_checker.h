#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

class QNetworkReply;

class UpdateChecker : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY stateChanged)
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY stateChanged)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY stateChanged)
    Q_PROPERTY(QString releaseUrl READ releaseUrl NOTIFY stateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
    Q_PROPERTY(bool dismissed READ dismissed NOTIFY dismissedChanged)

public:
    static QString defaultApiUrl();
    static QString defaultReleasesUrl();
    static QString normalizeVersion(const QString &raw);
    static bool isNewerVersion(const QString &candidate, const QString &current);
    static bool parseLatestRelease(const QByteArray &payload,
                                   QString *versionOut,
                                   QString *urlOut,
                                   QString *errorOut = nullptr,
                                   bool requireGitHubHost = false);

    explicit UpdateChecker(const QString &currentVersion = QStringLiteral(UPLINK_VERSION),
                           const QUrl &apiUrl = QUrl(defaultApiUrl()),
                           QObject *parent = nullptr);
    ~UpdateChecker() override;

    QString state() const { return m_state; }
    bool checking() const { return m_state == QStringLiteral("checking"); }
    bool updateAvailable() const { return m_state == QStringLiteral("update_available"); }
    QString currentVersion() const { return m_currentVersion; }
    QString latestVersion() const { return m_latestVersion; }
    QString releaseUrl() const { return m_releaseUrl; }
    QString errorMessage() const { return m_errorMessage; }
    bool dismissed() const { return m_dismissed; }

    Q_INVOKABLE void checkNow();
    Q_INVOKABLE void openReleasePage() const;
    Q_INVOKABLE void dismiss();

signals:
    void stateChanged();
    void dismissedChanged();

private:
    void handleReply(QNetworkReply *reply);
    void setState(const QString &state,
                  const QString &latestVersion = {},
                  const QString &releaseUrl = {},
                  const QString &errorMessage = {});

    QString m_currentVersion;
    QUrl m_apiUrl;
    QString m_state = QStringLiteral("idle");
    QString m_latestVersion;
    QString m_releaseUrl;
    QString m_errorMessage;
    bool m_dismissed = false;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
};
