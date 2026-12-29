#include "update_checker.h"

#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QVersionNumber>

namespace {

constexpr int kRequestTimeoutMs = 10000;

bool isSafeReleaseUrl(const QUrl &url) {
    return url.isValid() && url.scheme() == QStringLiteral("https") && !url.host().isEmpty();
}

} // namespace

QString UpdateChecker::defaultApiUrl() {
    return QStringLiteral("https://api.github.com/repos/gbordiga/uplink/releases/latest");
}

QString UpdateChecker::defaultReleasesUrl() {
    return QStringLiteral("https://github.com/gbordiga/uplink/releases/latest");
}

QString UpdateChecker::normalizeVersion(const QString &raw) {
    QString v = raw.trimmed();
    if (v.startsWith(QLatin1Char('v')) || v.startsWith(QLatin1Char('V')))
        v.remove(0, 1);
    return v.trimmed();
}

bool UpdateChecker::isNewerVersion(const QString &candidate, const QString &current) {
    const QVersionNumber candVer = QVersionNumber::fromString(normalizeVersion(candidate));
    const QVersionNumber currVer = QVersionNumber::fromString(normalizeVersion(current));
    if (candVer.isNull() || currVer.isNull())
        return false;
    return QVersionNumber::compare(candVer.normalized(), currVer.normalized()) > 0;
}

bool UpdateChecker::parseLatestRelease(const QByteArray &payload,
                                       QString *versionOut,
                                       QString *urlOut,
                                       QString *errorOut) {
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut)
            *errorOut = QStringLiteral("Invalid release metadata.");
        return false;
    }

    const QJsonObject obj = doc.object();
    const QString version = normalizeVersion(obj.value(QStringLiteral("tag_name")).toString());
    if (version.isEmpty() || QVersionNumber::fromString(version).isNull()) {
        if (errorOut)
            *errorOut = QStringLiteral("Missing release version.");
        return false;
    }

    const QUrl htmlUrl(obj.value(QStringLiteral("html_url")).toString().trimmed());
    const QString resolvedUrl = isSafeReleaseUrl(htmlUrl) ? htmlUrl.toString() : defaultReleasesUrl();

    if (versionOut)
        *versionOut = version;
    if (urlOut)
        *urlOut = resolvedUrl;
    return true;
}

UpdateChecker::UpdateChecker(const QString &currentVersion,
                             const QUrl &apiUrl,
                             QObject *parent)
    : QObject(parent),
      m_currentVersion(normalizeVersion(currentVersion)),
      m_apiUrl(apiUrl) {
}

UpdateChecker::~UpdateChecker() {
    if (m_reply) {
        m_reply->abort();
        m_reply->deleteLater();
    }
}

void UpdateChecker::checkNow() {
    if (m_reply)
        return;

    if (!m_apiUrl.isValid() || (m_apiUrl.scheme() != QStringLiteral("https")
                                && m_apiUrl.scheme() != QStringLiteral("http"))) {
        setState(QStringLiteral("error"), {}, {}, QStringLiteral("Invalid update URL."));
        return;
    }

    setState(QStringLiteral("checking"), m_latestVersion, m_releaseUrl, {});

    QNetworkRequest request(m_apiUrl);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("uplink/%1").arg(m_currentVersion));
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    request.setTransferTimeout(kRequestTimeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_network.get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        handleReply(reply);
    });
}

void UpdateChecker::handleReply(QNetworkReply *reply) {
    if (m_reply == reply)
        m_reply.clear();
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        setState(QStringLiteral("error"), m_latestVersion, m_releaseUrl, reply->errorString());
        return;
    }

    QString latest;
    QString url;
    QString parseError;
    if (!parseLatestRelease(reply->readAll(), &latest, &url, &parseError)) {
        setState(QStringLiteral("error"), m_latestVersion, m_releaseUrl, parseError);
        return;
    }

    if (isNewerVersion(latest, m_currentVersion)) {
        const bool sameVersion = (latest == m_latestVersion);
        if (!sameVersion && m_dismissed) {
            m_dismissed = false;
            emit dismissedChanged();
        }
        setState(QStringLiteral("update_available"), latest, url, {});
    } else {
        setState(QStringLiteral("up_to_date"), latest, url, {});
    }
}

void UpdateChecker::openReleasePage() const {
    const QUrl url(m_releaseUrl);
    QDesktopServices::openUrl(isSafeReleaseUrl(url) ? url : QUrl(defaultReleasesUrl()));
}

void UpdateChecker::dismiss() {
    if (!m_dismissed) {
        m_dismissed = true;
        emit dismissedChanged();
    }
}

void UpdateChecker::setState(const QString &state,
                             const QString &latestVersion,
                             const QString &releaseUrl,
                             const QString &errorMessage) {
    const bool changed = (m_state != state)
        || (m_latestVersion != latestVersion)
        || (m_releaseUrl != releaseUrl)
        || (m_errorMessage != errorMessage);
    m_state = state;
    m_latestVersion = latestVersion;
    m_releaseUrl = releaseUrl;
    m_errorMessage = errorMessage;
    if (changed)
        emit stateChanged();
}
