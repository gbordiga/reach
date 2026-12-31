#include "omarchy_plugin.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace {

constexpr auto kPluginId = "io.github.gbordiga.uplink-panel";
constexpr auto kPluginRelPath = "uplink/omarchy-plugin/io.github.gbordiga.uplink-panel";

bool isValidPluginDir(const QString &path) {
    if (path.isEmpty())
        return false;
    const QFileInfo dirInfo(path);
    return dirInfo.isDir() && QFileInfo::exists(QDir(path).filePath(QStringLiteral("manifest.json")));
}

} // namespace

QString OmarchyPluginManager::pluginId() {
    return QString::fromLatin1(kPluginId);
}

QString OmarchyPluginManager::defaultBundlePath() {
    QStringList candidates;

    // Relative to the installed binary (handles ~/.local/bin and /usr/bin cleanly).
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        candidates.append(QDir(appDir).cleanPath(
            QDir(appDir).filePath(QStringLiteral("../share/") + QString::fromLatin1(kPluginRelPath))));
    }

    candidates.append(QDir::home().filePath(
        QStringLiteral(".local/share/") + QString::fromLatin1(kPluginRelPath)));
    candidates.append(QStringLiteral("/usr/share/") + QString::fromLatin1(kPluginRelPath));

    const QStringList located = QStandardPaths::locateAll(
        QStandardPaths::GenericDataLocation,
        QString::fromLatin1(kPluginRelPath),
        QStandardPaths::LocateDirectory);
    candidates.append(located);

    for (const QString &candidate : candidates) {
        if (isValidPluginDir(candidate))
            return QDir(candidate).canonicalPath();
    }
    return {};
}

QString OmarchyPluginManager::defaultPluginsDir() {
    const QString configHome = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    if (!configHome.isEmpty())
        return QDir(configHome).filePath(QStringLiteral("omarchy/plugins"));
    return QDir::home().filePath(QStringLiteral(".config/omarchy/plugins"));
}

QString OmarchyPluginManager::normalizeSection(const QString &section) {
    const QString lower = section.trimmed().toLower();
    if (lower == QStringLiteral("left") || lower == QStringLiteral("center") || lower == QStringLiteral("right"))
        return lower;
    return QStringLiteral("right");
}

OmarchyPluginManager::OmarchyPluginManager(const QString &omarchyExecutable,
                                           const QString &bundleDirOverride,
                                           const QString &pluginsDirOverride,
                                           QObject *parent)
    : QObject(parent),
      m_omarchyExecutable(omarchyExecutable.isNull()
                              ? QStandardPaths::findExecutable(QStringLiteral("omarchy"))
                              : omarchyExecutable),
      m_sourcePath(bundleDirOverride.isNull() ? defaultBundlePath()
                                              : (isValidPluginDir(bundleDirOverride)
                                                     ? QDir(bundleDirOverride).canonicalPath()
                                                     : QString())),
      m_pluginsDir(pluginsDirOverride.isNull() ? defaultPluginsDir() : pluginsDirOverride),
      m_targetPath(QDir(m_pluginsDir).filePath(pluginId())) {
    updateLocalState();
}

OmarchyPluginManager::~OmarchyPluginManager() {
    if (m_process) {
        m_process->disconnect(this);
        if (m_process->state() != QProcess::NotRunning) {
            m_process->kill();
            m_process->waitForFinished(1000);
        }
    }
}

void OmarchyPluginManager::updateLocalState() {
    const QFileInfo info(m_targetPath);
    const bool newLinked = info.exists() || info.isSymLink();
    if (m_linked != newLinked) {
        m_linked = newLinked;
        emit stateChanged();
    }
}

void OmarchyPluginManager::setBusy(bool busy) {
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void OmarchyPluginManager::setError(const QString &message) {
    if (m_error == message)
        return;
    m_error = message;
    emit errorChanged();
}

void OmarchyPluginManager::clearError() {
    setError({});
}

bool OmarchyPluginManager::ensureSymlink(QString *errorOut) {
    if (m_sourcePath.isEmpty()) {
        if (errorOut)
            *errorOut = tr("Plugin files were not found.");
        return false;
    }

    QDir parentDir(m_pluginsDir);
    if (!parentDir.exists() && !parentDir.mkpath(QStringLiteral("."))) {
        if (errorOut)
            *errorOut = tr("Could not create Omarchy plugins directory.");
        return false;
    }

    const QFileInfo targetInfo(m_targetPath);
    if (targetInfo.isSymLink()) {
        const QString existingTarget = QDir::cleanPath(targetInfo.symLinkTarget());
        if (existingTarget == QDir::cleanPath(m_sourcePath))
            return true;
        // Replace stale or relocated uplink symlinks, but never touch unrelated user targets.
        if (existingTarget.contains(QString::fromLatin1(kPluginRelPath))) {
            if (!QFile::remove(m_targetPath)) {
                if (errorOut)
                    *errorOut = tr("Could not replace stale plugin symlink in Omarchy plugins directory.");
                return false;
            }
        } else {
            return true;
        }
    } else if (targetInfo.exists()) {
        // Real directory (e.g. cloned/customized by user): keep it intact.
        return true;
    }

    if (!QFile::link(m_sourcePath, m_targetPath)) {
        if (errorOut)
            *errorOut = tr("Could not link plugin into Omarchy plugins directory.");
        return false;
    }
    m_createdSymlinkForEnable = true;
    return true;
}

void OmarchyPluginManager::removeOwnedSymlink() {
    const QFileInfo targetInfo(m_targetPath);
    if (!targetInfo.isSymLink())
        return;
    const QString existingTarget = QDir::cleanPath(targetInfo.symLinkTarget());
    if (existingTarget == QDir::cleanPath(m_sourcePath)
        || existingTarget.contains(QString::fromLatin1(kPluginRelPath))) {
        QFile::remove(m_targetPath);
    }
}

void OmarchyPluginManager::refresh() {
    updateLocalState();
    if (!hasOmarchy()) {
        if (m_enabled) {
            m_enabled = false;
            emit stateChanged();
        }
        return;
    }
    if (m_busy)
        return;
    startProcess(Op::Refresh, {QStringLiteral("plugin"), QStringLiteral("list"), QStringLiteral("--json")});
}

QString OmarchyPluginManager::findShellExecutable() const {
    if (!m_omarchyExecutable.isEmpty()) {
        const QString sibling = QDir(QFileInfo(m_omarchyExecutable).absolutePath())
            .filePath(QStringLiteral("omarchy-shell"));
        if (QFileInfo(sibling).isExecutable())
            return sibling;
    }
    return QStandardPaths::findExecutable(QStringLiteral("omarchy-shell"));
}

void OmarchyPluginManager::setEnabled(bool enable, const QString &section) {
    if (m_busy)
        return;

    setError({});
    if (!hasOmarchy()) {
        setError(tr("Omarchy CLI not found."));
        return;
    }

    const QString targetSection = section.isEmpty() ? m_placementSection : normalizeSection(section);
    m_pendingSection = targetSection;

    if (enable) {
        if (!bundleFound()) {
            setError(tr("Plugin files were not found."));
            return;
        }
        m_createdSymlinkForEnable = false;
        QString linkError;
        if (!ensureSymlink(&linkError)) {
            setError(linkError);
            return;
        }
        updateLocalState();
        m_refreshAfterOp = true;
        const QString shellExe = findShellExecutable();
        if (!shellExe.isEmpty()) {
            startProcess(Op::RescanThenEnable, {
                QStringLiteral("shell"),
                QStringLiteral("rescanPlugins")
            }, shellExe);
        } else {
            startProcess(Op::Enable, {
                QStringLiteral("plugin"),
                QStringLiteral("enable"),
                pluginId(),
                QStringLiteral("--section"),
                targetSection
            });
        }
    } else {
        m_refreshAfterOp = true;
        startProcess(Op::Disable, {
            QStringLiteral("plugin"),
            QStringLiteral("disable"),
            pluginId()
        });
    }
}

void OmarchyPluginManager::moveToSection(const QString &section) {
    if (m_busy || !hasOmarchy() || !m_enabled)
        return;

    const QString targetSection = normalizeSection(section);
    if (m_placementSection == targetSection)
        return;

    setError({});
    m_pendingSection = targetSection;
    m_refreshAfterOp = false;
    startProcess(Op::Move, {
        QStringLiteral("bar"),
        QStringLiteral("move"),
        pluginId(),
        QStringLiteral("--section"),
        targetSection
    });
}

void OmarchyPluginManager::startProcess(Op op, const QStringList &args, const QString &program) {
    if (!m_process) {
        m_process = new QProcess(this);
        connect(m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
                this, &OmarchyPluginManager::handleProcessFinished);
        connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
            if (err == QProcess::FailedToStart) {
                const Op failedOp = m_currentOp;
                m_currentOp = Op::None;
                if (failedOp == Op::RescanThenEnable) {
                    const QString targetSection = m_pendingSection.isEmpty() ? m_placementSection : m_pendingSection;
                    startProcess(Op::Enable, {
                        QStringLiteral("plugin"),
                        QStringLiteral("enable"),
                        pluginId(),
                        QStringLiteral("--section"),
                        targetSection
                    });
                    return;
                }
                if (failedOp == Op::Enable && m_createdSymlinkForEnable) {
                    m_createdSymlinkForEnable = false;
                    removeOwnedSymlink();
                    updateLocalState();
                }
                m_refreshAfterOp = false;
                setBusy(false);
                if (failedOp != Op::Refresh)
                    setError(tr("Could not run Omarchy command."));
            }
        });
    }

    m_currentOp = op;
    setBusy(true);
    m_process->start(program.isEmpty() ? m_omarchyExecutable : program, args);
}

void OmarchyPluginManager::handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    const Op completedOp = m_currentOp;
    const bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0);
    const QByteArray stdOut = m_process->readAllStandardOutput();
    const QString stdErr = QString::fromUtf8(m_process->readAllStandardError()).trimmed();
    m_currentOp = Op::None;

    if (completedOp == Op::RescanThenEnable) {
        // Proceed to enable regardless of rescan exit status (e.g. already known).
        const QString targetSection = m_pendingSection.isEmpty() ? m_placementSection : m_pendingSection;
        startProcess(Op::Enable, {
            QStringLiteral("plugin"),
            QStringLiteral("enable"),
            pluginId(),
            QStringLiteral("--section"),
            targetSection
        });
        return;
    }

    setBusy(false);

    if (completedOp == Op::Refresh) {
        if (ok)
            parsePluginList(stdOut);
        return;
    }

    if (!ok) {
        if (completedOp == Op::Enable && m_createdSymlinkForEnable) {
            m_createdSymlinkForEnable = false;
            removeOwnedSymlink();
            updateLocalState();
        }
        const QString fallback = completedOp == Op::Enable
            ? tr("Could not enable the Omarchy bar widget.")
            : (completedOp == Op::Disable
                   ? tr("Could not disable the Omarchy bar widget.")
                   : tr("Could not move the Omarchy bar widget."));
        const QString outText = QString::fromUtf8(stdOut).trimmed();
        setError(!stdErr.isEmpty() ? stdErr : (!outText.isEmpty() ? outText : fallback));
        if (m_refreshAfterOp) {
            m_refreshAfterOp = false;
            refresh();
        }
        return;
    }

    if (completedOp == Op::Enable)
        m_createdSymlinkForEnable = false;
    if (completedOp == Op::Disable)
        removeOwnedSymlink();
    updateLocalState();

    bool dirty = false;
    if ((completedOp == Op::Enable || completedOp == Op::Move) && !m_pendingSection.isEmpty()
        && m_placementSection != m_pendingSection) {
        m_placementSection = m_pendingSection;
        dirty = true;
    }
    m_pendingSection.clear();

    const bool expectedEnabled = (completedOp == Op::Enable || completedOp == Op::Move);
    if (m_enabled != expectedEnabled) {
        m_enabled = expectedEnabled;
        dirty = true;
    }
    if (dirty)
        emit stateChanged();

    if (m_refreshAfterOp) {
        m_refreshAfterOp = false;
        refresh();
    }
}

void OmarchyPluginManager::parsePluginList(const QByteArray &output) {
    const QJsonDocument doc = QJsonDocument::fromJson(output);
    if (!doc.isArray())
        return;

    bool foundEnabled = false;
    const QString id = pluginId();
    for (const QJsonValue &val : doc.array()) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        if (obj.value(QStringLiteral("id")).toString() == id) {
            foundEnabled = obj.value(QStringLiteral("enabled")).toBool();
            break;
        }
    }

    if (m_enabled != foundEnabled) {
        m_enabled = foundEnabled;
        emit stateChanged();
    }
}
