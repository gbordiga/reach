#include "update_checker.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QVersionNumber>
#include <algorithm>
#include <utility>

namespace {

constexpr int kRequestTimeoutMs = 10000;
constexpr int kDownloadTimeoutMs = 60000;
constexpr qint64 kMaxReplyBytes = 1024 * 1024;
constexpr qint64 kMaxPackageBytes = 50 * 1024 * 1024;

bool isSafeReleaseUrl(const QUrl &url, bool requireGitHubHost = false) {
    if (!url.isValid() || url.scheme() != QStringLiteral("https") || url.host().isEmpty())
        return false;
    if (requireGitHubHost)
        return url.host().compare(QStringLiteral("github.com"), Qt::CaseInsensitive) == 0;
    return true;
}

bool isSafePackageUrl(const QUrl &url, bool requireGitHubHost) {
    if (!url.isValid() || url.host().isEmpty())
        return false;
    if (requireGitHubHost) {
        return url.scheme() == QStringLiteral("https")
            && url.host().compare(QStringLiteral("github.com"), Qt::CaseInsensitive) == 0;
    }
    return url.scheme() == QStringLiteral("https") || url.scheme() == QStringLiteral("http");
}

bool isValidPackageFilename(const QString &name) {
    static const QRegularExpression re(
        QStringLiteral("^uplink-[A-Za-z0-9._-]+-(x86_64|aarch64)\\.pkg\\.tar\\.zst$"));
    return re.match(name).hasMatch();
}

QString parseSha256Digest(const QString &raw) {
    const QString trimmed = raw.trimmed().toLower();
    if (!trimmed.startsWith(QStringLiteral("sha256:")))
        return {};
    const QString hex = trimmed.mid(7);
    static const QRegularExpression hexRe(QStringLiteral("^[0-9a-f]{64}$"));
    return hexRe.match(hex).hasMatch() ? hex : QString();
}

QString defaultFindTool(const QString &name) {
    return QStandardPaths::findExecutable(name);
}

bool defaultLaunchCommand(const QString &program, const QStringList &args, QString *errorOut) {
    const bool ok = QProcess::startDetached(program, args);
    if (!ok && errorOut)
        *errorOut = UpdateChecker::tr("Could not start terminal updater.");
    return ok;
}

int compareSemVerSuffix(const QString &candSuffix, const QString &currSuffix) {
    if (candSuffix.isEmpty() && currSuffix.isEmpty())
        return 0;
    if (candSuffix.isEmpty())
        return 1; // Final release is newer than pre-release of the same version.
    if (currSuffix.isEmpty())
        return -1;
    // Strip leading '-' / '+' separators and ignore build metadata after '+'.
    auto stripMeta = [](QString s) {
        if (s.startsWith(QLatin1Char('-')))
            s.remove(0, 1);
        const qsizetype plus = s.indexOf(QLatin1Char('+'));
        if (plus >= 0)
            s = s.left(plus);
        return s;
    };
    const QString a = stripMeta(candSuffix);
    const QString b = stripMeta(currSuffix);
    return QString::compare(a, b, Qt::CaseInsensitive);
}

} // namespace

QString UpdateChecker::defaultApiUrl() {
    return QStringLiteral("https://api.github.com/repos/gbordiga/uplink/releases/latest");
}

QString UpdateChecker::defaultReleasesUrl() {
    return QStringLiteral("https://github.com/gbordiga/uplink/releases/latest");
}

QString UpdateChecker::currentPackageArch() {
    const QString cpu = QSysInfo::currentCpuArchitecture().toLower();
    if (cpu == QStringLiteral("x86_64") || cpu == QStringLiteral("amd64"))
        return QStringLiteral("x86_64");
    if (cpu == QStringLiteral("arm64") || cpu == QStringLiteral("aarch64"))
        return QStringLiteral("aarch64");
    return {};
}

QString UpdateChecker::normalizeVersion(const QString &raw) {
    QString v = raw.trimmed();
    if (v.startsWith(QLatin1Char('v')) || v.startsWith(QLatin1Char('V')))
        v.remove(0, 1);
    return v.trimmed();
}

bool UpdateChecker::isNewerVersion(const QString &candidate, const QString &current) {
    const QString candNorm = normalizeVersion(candidate);
    const QString currNorm = normalizeVersion(current);
    qsizetype candSuffixIdx = -1;
    qsizetype currSuffixIdx = -1;
    const QVersionNumber candVer = QVersionNumber::fromString(candNorm, &candSuffixIdx);
    const QVersionNumber currVer = QVersionNumber::fromString(currNorm, &currSuffixIdx);
    if (candVer.isNull() || currVer.isNull())
        return false;
    const int cmp = QVersionNumber::compare(candVer.normalized(), currVer.normalized());
    if (cmp != 0)
        return cmp > 0;
    const QString candSuffix = candSuffixIdx >= 0 ? candNorm.mid(candSuffixIdx) : QString();
    const QString currSuffix = currSuffixIdx >= 0 ? currNorm.mid(currSuffixIdx) : QString();
    return compareSemVerSuffix(candSuffix, currSuffix) > 0;
}

bool UpdateChecker::parseLatestRelease(const QByteArray &payload,
                                       QString *versionOut,
                                       QString *urlOut,
                                       QString *errorOut,
                                       bool requireGitHubHost,
                                       PackageAsset *assetOut,
                                       const QString &arch) {
    if (payload.size() > kMaxReplyBytes) {
        if (errorOut)
            *errorOut = QStringLiteral("Release metadata is too large.");
        return false;
    }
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
    const QString resolvedUrl = isSafeReleaseUrl(htmlUrl, requireGitHubHost) ? htmlUrl.toString() : defaultReleasesUrl();

    if (assetOut) {
        *assetOut = {};
        const QString targetArch = arch.isEmpty() ? currentPackageArch() : arch;
        if (!targetArch.isEmpty()) {
            const QString versionedName = QStringLiteral("uplink-%1-1-%2.pkg.tar.zst").arg(version, targetArch);
            const QString latestName = QStringLiteral("uplink-latest-%1.pkg.tar.zst").arg(targetArch);
            PackageAsset fallbackAsset;
            for (const QJsonValue &entry : obj.value(QStringLiteral("assets")).toArray()) {
                if (!entry.isObject())
                    continue;
                const QJsonObject a = entry.toObject();
                const QString name = a.value(QStringLiteral("name")).toString().trimmed();
                if (!isValidPackageFilename(name))
                    continue;
                const QUrl dlUrl(a.value(QStringLiteral("browser_download_url")).toString().trimmed());
                if (!isSafePackageUrl(dlUrl, requireGitHubHost))
                    continue;
                const PackageAsset candidate{
                    name,
                    dlUrl.toString(),
                    parseSha256Digest(a.value(QStringLiteral("digest")).toString()),
                };
                if (name == versionedName) {
                    *assetOut = candidate;
                    break;
                }
                if (name == latestName && fallbackAsset.downloadUrl.isEmpty())
                    fallbackAsset = candidate;
            }
            if (assetOut->downloadUrl.isEmpty() && !fallbackAsset.downloadUrl.isEmpty())
                *assetOut = fallbackAsset;
        }
    }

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
      m_apiUrl(apiUrl),
      m_toolFinder(defaultFindTool),
      m_launcher(defaultLaunchCommand) {
}

UpdateChecker::~UpdateChecker() {
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
    }
    cleanupActiveDownload();
}

void UpdateChecker::setInstallHooksForTesting(ToolFinder toolFinder, LaunchCommandFn launcher, QString archOverride) {
    m_toolFinder = toolFinder ? std::move(toolFinder) : defaultFindTool;
    m_launcher = launcher ? std::move(launcher) : defaultLaunchCommand;
    m_archOverride = std::move(archOverride);
    emit stateChanged();
}

bool UpdateChecker::requiresGitHubHost() const {
    return m_apiUrl.host().compare(QStringLiteral("api.github.com"), Qt::CaseInsensitive) == 0;
}

bool UpdateChecker::canInstallUpdate() const {
    if (m_packageAsset.downloadUrl.isEmpty() || !isValidPackageFilename(m_packageAsset.name))
        return false;
    if (!isSafePackageUrl(QUrl(m_packageAsset.downloadUrl), requiresGitHubHost()))
        return false;
    if (!m_toolFinder || m_toolFinder(QStringLiteral("pacman")).isEmpty())
        return false;
    const bool hasTerminal = !m_toolFinder(QStringLiteral("omarchy-launch-tui")).isEmpty()
        || !m_toolFinder(QStringLiteral("xdg-terminal-exec")).isEmpty()
        || !m_toolFinder(QStringLiteral("foot")).isEmpty();
    return hasTerminal;
}

void UpdateChecker::checkNow() {
    if (m_reply || m_downloadReply)
        return;

    if (!m_apiUrl.isValid() || (m_apiUrl.scheme() != QStringLiteral("https")
                                && m_apiUrl.scheme() != QStringLiteral("http"))) {
        setState(QStringLiteral("error"), {}, {}, QStringLiteral("Invalid update URL."));
        return;
    }

    setState(QStringLiteral("checking"), m_latestVersion, m_releaseUrl, {}, m_packageAsset);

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
        setState(QStringLiteral("error"), m_latestVersion, m_releaseUrl, reply->errorString(), m_packageAsset);
        return;
    }

    QString latest;
    QString url;
    QString parseError;
    PackageAsset asset;
    const QByteArray payload = reply->read(kMaxReplyBytes + 1);
    if (!parseLatestRelease(payload, &latest, &url, &parseError, requiresGitHubHost(), &asset, m_archOverride)) {
        setState(QStringLiteral("error"), m_latestVersion, m_releaseUrl, parseError, m_packageAsset);
        return;
    }

    if (isNewerVersion(latest, m_currentVersion)) {
        const bool sameVersion = (latest == m_latestVersion);
        if (!sameVersion && m_dismissed) {
            m_dismissed = false;
            emit dismissedChanged();
        }
        setState(QStringLiteral("update_available"), latest, url, {}, asset);
    } else {
        setState(QStringLiteral("up_to_date"), latest, url, {}, {});
    }
}

void UpdateChecker::installUpdate() {
    if (!updateAvailable() || m_downloadReply || m_state == QStringLiteral("installing"))
        return;
    if (!canInstallUpdate()) {
        openReleasePage();
        return;
    }

    QTemporaryDir tempDir(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                              .filePath(QStringLiteral("uplink-update-XXXXXX")));
    if (!tempDir.isValid()) {
        setState(QStringLiteral("update_available"), m_latestVersion, m_releaseUrl,
                 tr("Could not create temporary download directory."), m_packageAsset);
        return;
    }
    const QString tempDirPath = tempDir.path();
    if (!QFile::setPermissions(tempDirPath,
                               QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)) {
        setState(QStringLiteral("update_available"), m_latestVersion, m_releaseUrl,
                 tr("Could not secure temporary download directory."), m_packageAsset);
        return;
    }
    tempDir.setAutoRemove(false);

    const QString pkgPath = QDir(tempDirPath).filePath(m_packageAsset.name);
    auto *file = new QFile(pkgPath, this);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        delete file;
        QDir(tempDirPath).removeRecursively();
        setState(QStringLiteral("update_available"), m_latestVersion, m_releaseUrl,
                 tr("Could not save downloaded update package."), m_packageAsset);
        return;
    }
    file->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);

    m_activeTempDir = tempDirPath;
    m_downloadFile = file;
    m_downloadOverflow = false;
    m_downloadedBytes = 0;
    setDownloadProgress(-1);
    setState(QStringLiteral("downloading"), m_latestVersion, m_releaseUrl, {}, m_packageAsset);

    QNetworkRequest request{QUrl(m_packageAsset.downloadUrl)};
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("uplink/%1").arg(m_currentVersion));
    request.setTransferTimeout(kDownloadTimeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_network.get(request);
    m_downloadReply = reply;

    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (total > 0)
            setDownloadProgress(std::clamp(static_cast<int>((received * 100) / total), 0, 100));
        else
            setDownloadProgress(-1);
    });
    connect(reply, &QNetworkReply::readyRead, this, [this, reply]() {
        if (!m_downloadFile || m_downloadOverflow)
            return;
        const QByteArray chunk = reply->readAll();
        m_downloadedBytes += chunk.size();
        if (m_downloadedBytes > kMaxPackageBytes) {
            m_downloadOverflow = true;
            reply->abort();
            return;
        }
        if (m_downloadFile->write(chunk) != chunk.size()) {
            m_downloadOverflow = true;
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, tempDirPath, pkgPath]() {
        handleDownloadFinished(reply, tempDirPath, pkgPath);
    });
}

void UpdateChecker::handleDownloadFinished(QNetworkReply *reply, const QString &tempDirPath, const QString &pkgPath) {
    if (m_downloadReply == reply)
        m_downloadReply.clear();
    reply->deleteLater();

    const bool overflow = m_downloadOverflow;
    m_downloadOverflow = false;
    if (m_downloadFile) {
        const QByteArray tail = reply->readAll();
        if (!overflow && !tail.isEmpty()) {
            m_downloadedBytes += tail.size();
            if (m_downloadedBytes > kMaxPackageBytes || m_downloadFile->write(tail) != tail.size()) {
                m_downloadFile->close();
                m_downloadFile->deleteLater();
                m_downloadFile.clear();
                QDir(tempDirPath).removeRecursively();
                m_activeTempDir.clear();
                setDownloadProgress(-1);
                setState(QStringLiteral("update_available"), m_latestVersion, m_releaseUrl,
                         tr("Downloaded update package is too large."), m_packageAsset);
                return;
            }
        }
        m_downloadFile->flush();
        m_downloadFile->close();
        m_downloadFile->deleteLater();
        m_downloadFile.clear();
    }

    auto fail = [&](const QString &msg) {
        QDir(tempDirPath).removeRecursively();
        if (m_activeTempDir == tempDirPath)
            m_activeTempDir.clear();
        setDownloadProgress(-1);
        setState(QStringLiteral("update_available"), m_latestVersion, m_releaseUrl, msg, m_packageAsset);
    };

    if (overflow) {
        fail(tr("Downloaded update package is too large."));
        return;
    }
    if (reply->error() != QNetworkReply::NoError) {
        fail(tr("Update download failed: %1").arg(reply->errorString()));
        return;
    }
    if (m_downloadedBytes <= 0) {
        fail(tr("Downloaded update package is empty."));
        return;
    }

    if (!m_packageAsset.sha256.isEmpty()) {
        QFile verifyFile(pkgPath);
        if (!verifyFile.open(QIODevice::ReadOnly)) {
            fail(tr("Could not verify downloaded update package."));
            return;
        }
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!hash.addData(&verifyFile)
            || QString::fromLatin1(hash.result().toHex()) != m_packageAsset.sha256) {
            fail(tr("Update checksum verification failed."));
            return;
        }
    }

    QString launchError;
    if (!launchPackageInstaller(pkgPath, tempDirPath, &launchError)) {
        fail(launchError.isEmpty() ? tr("Could not start terminal updater.") : launchError);
        return;
    }

    // Ownership of tempDirPath passes to the terminal wrapper's EXIT trap.
    if (m_activeTempDir == tempDirPath)
        m_activeTempDir.clear();
    setDownloadProgress(100);
    setState(QStringLiteral("installing"), m_latestVersion, m_releaseUrl, {}, m_packageAsset);
}

void UpdateChecker::cleanupActiveDownload() {
    if (m_downloadReply) {
        m_downloadReply->disconnect(this);
        m_downloadReply->abort();
        m_downloadReply->deleteLater();
        m_downloadReply.clear();
    }
    if (m_downloadFile) {
        m_downloadFile->close();
        m_downloadFile->deleteLater();
        m_downloadFile.clear();
    }
    if (!m_activeTempDir.isEmpty()) {
        QDir(m_activeTempDir).removeRecursively();
        m_activeTempDir.clear();
    }
}

bool UpdateChecker::launchPackageInstaller(const QString &pkgPath, const QString &tempDirPath, QString *errorOut) const {
    if (!m_toolFinder || !m_launcher) {
        if (errorOut)
            *errorOut = tr("Could not start terminal updater.");
        return false;
    }
    if (m_toolFinder(QStringLiteral("pacman")).isEmpty()) {
        if (errorOut)
            *errorOut = tr("pacman is not installed.");
        return false;
    }

    const QString appId = QStringLiteral("org.omarchy.uplink.update");
    const QString title = tr("Update Uplink to v%1").arg(m_latestVersion);
    const QStringList scriptArgs{
        QStringLiteral("sh"),
        QStringLiteral("-c"),
        QStringLiteral(
            "pkg=\"$1\"; dir=\"$2\"; "
            "cleanup() { rm -rf -- \"$dir\"; }; trap cleanup EXIT; "
            "echo \"[uplink] Installing $pkg with pacman...\"; "
            "sudo pacman -U -- \"$pkg\"; status=$?; "
            "if [ \"$status\" -eq 0 ]; then "
            "printf '\\n[uplink] Update installed. Restart Uplink to use the new version — press Enter to close '; "
            "else "
            "printf '\\n[uplink] Update failed (status %s) — press Enter to close ' \"$status\"; "
            "fi; "
            "IFS= read -r _ || true; exit \"$status\""),
        QStringLiteral("_"),
        pkgPath,
        tempDirPath,
    };

    if (const QString tui = m_toolFinder(QStringLiteral("omarchy-launch-tui")); !tui.isEmpty()) {
        QStringList args{QStringLiteral("--app-id=%1").arg(appId), QStringLiteral("--title=%1").arg(title)};
        args.append(scriptArgs);
        return m_launcher(tui, args, errorOut);
    }
    if (const QString term = m_toolFinder(QStringLiteral("xdg-terminal-exec")); !term.isEmpty()) {
        QStringList args{QStringLiteral("-e")};
        args.append(scriptArgs);
        return m_launcher(term, args, errorOut);
    }
    if (const QString foot = m_toolFinder(QStringLiteral("foot")); !foot.isEmpty()) {
        QStringList args{QStringLiteral("--app-id=%1").arg(appId), QStringLiteral("-T"), title};
        args.append(scriptArgs);
        return m_launcher(foot, args, errorOut);
    }
    if (errorOut)
        *errorOut = tr("No terminal launcher found (install foot or xdg-terminal-exec).");
    return false;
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

void UpdateChecker::resetDismissed() {
    if (m_dismissed) {
        m_dismissed = false;
        emit dismissedChanged();
    }
}

void UpdateChecker::setDownloadProgress(int percent) {
    if (m_downloadProgress == percent)
        return;
    m_downloadProgress = percent;
    emit downloadProgressChanged();
}

void UpdateChecker::setState(const QString &state,
                             const QString &latestVersion,
                             const QString &releaseUrl,
                             const QString &errorMessage,
                             const PackageAsset &asset) {
    const bool changed = (m_state != state)
        || (m_latestVersion != latestVersion)
        || (m_releaseUrl != releaseUrl)
        || (m_errorMessage != errorMessage)
        || (m_packageAsset.name != asset.name)
        || (m_packageAsset.downloadUrl != asset.downloadUrl)
        || (m_packageAsset.sha256 != asset.sha256);
    m_state = state;
    m_latestVersion = latestVersion;
    m_releaseUrl = releaseUrl;
    m_errorMessage = errorMessage;
    m_packageAsset = asset;
    if (changed)
        emit stateChanged();
}
