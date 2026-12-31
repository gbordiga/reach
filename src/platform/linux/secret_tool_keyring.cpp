#include "secret_tool_keyring.h"

#include <QEventLoopLocker>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <memory>

namespace {
bool isValidKeyringId(const QString &connectionId) {
    return !connectionId.isEmpty() && !connectionId.startsWith(QLatin1Char('-'));
}
} // namespace

SecretToolKeyring::SecretToolKeyring(QObject *parent) : Keyring(parent) {}

QString SecretToolKeyring::findSecretTool() const {
    return QStandardPaths::findExecutable(QStringLiteral("secret-tool"));
}

bool SecretToolKeyring::isAvailable() const {
    return !findSecretTool().isEmpty();
}

void SecretToolKeyring::store(const QString &connectionId, const QString &label,
                              const QString &secret, ResultCallback callback) {
    if (!isValidKeyringId(connectionId)) {
        if (callback)
            callback(false, tr("Invalid keyring entry ID."));
        return;
    }
    const QString tool = findSecretTool();
    if (tool.isEmpty()) {
        if (callback)
            callback(false, tr("secret-tool is not installed (install libsecret)."));
        return;
    }

    auto *proc = new QProcess(this);
    auto locker = std::make_shared<QEventLoopLocker>();
    auto done = std::make_shared<bool>(false);
    const QString itemLabel = label.isEmpty() ? tr("Uplink connection") : tr("Uplink: %1").arg(label);

    connect(proc, &QProcess::finished, this,
            [proc, locker, done, callback](int exitCode, QProcess::ExitStatus status) {
                if (*done)
                    return;
                *done = true;
                const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                proc->deleteLater();
                if (!callback)
                    return;
                if (status == QProcess::NormalExit && exitCode == 0)
                    callback(true, {});
                else
                    callback(false, err.isEmpty() ? tr("Could not store password in keyring.") : err);
            });
    connect(proc, &QProcess::errorOccurred, this,
            [proc, locker, done, callback](QProcess::ProcessError) {
                if (*done || proc->state() != QProcess::NotRunning)
                    return;
                *done = true;
                proc->deleteLater();
                if (callback)
                    callback(false, tr("Could not start secret-tool."));
            });

    // secret-tool reads the secret from stdin, never from argv.
    QPointer<QProcess> procGuard(proc);
    proc->start(tool, {QStringLiteral("store"),
                       QStringLiteral("--label=%1").arg(itemLabel),
                       QStringLiteral("app"), QStringLiteral("uplink"),
                       QStringLiteral("id"), connectionId});
    // FailedToStart can fire synchronously and destroy the callback owner (and proc).
    if (!procGuard || *done)
        return;
    QByteArray payload = secret.toUtf8();
    const qint64 written = procGuard->write(payload);
    const qint64 expected = payload.size();
    payload.fill('\0');
    if (written != expected) {
        *done = true;
        procGuard->kill();
        procGuard->deleteLater();
        if (callback)
            callback(false, tr("Could not store password in keyring."));
        return;
    }
    procGuard->closeWriteChannel();
}

void SecretToolKeyring::lookup(const QString &connectionId, LookupCallback callback) {
    if (!isValidKeyringId(connectionId)) {
        if (callback)
            callback(false, {}, tr("Invalid keyring entry ID."));
        return;
    }
    const QString tool = findSecretTool();
    if (tool.isEmpty()) {
        if (callback)
            callback(false, {}, tr("secret-tool is not installed (install libsecret)."));
        return;
    }

    auto *proc = new QProcess(this);
    auto done = std::make_shared<bool>(false);
    connect(proc, &QProcess::finished, this,
            [proc, done, callback](int exitCode, QProcess::ExitStatus status) {
                if (*done)
                    return;
                *done = true;
                QByteArray out = proc->readAllStandardOutput();
                // Strip only the single trailing newline emitted by `secret-tool lookup`.
                if (out.endsWith('\n'))
                    out.chop(1);
                if (out.endsWith('\r'))
                    out.chop(1);
                const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                proc->deleteLater();
                if (!callback)
                    return;
                if (status == QProcess::NormalExit && exitCode == 0) {
                    const QString secretText = QString::fromUtf8(out);
                    out.fill('\0');
                    callback(true, secretText, {});
                } else {
                    out.fill('\0');
                    callback(false, {}, err.isEmpty() ? tr("No password found in keyring.") : err);
                }
            });
    connect(proc, &QProcess::errorOccurred, this,
            [proc, done, callback](QProcess::ProcessError) {
                if (*done || proc->state() != QProcess::NotRunning)
                    return;
                *done = true;
                proc->deleteLater();
                if (callback)
                    callback(false, {}, tr("Could not start secret-tool."));
            });

    proc->start(tool, {QStringLiteral("lookup"),
                       QStringLiteral("app"), QStringLiteral("uplink"),
                       QStringLiteral("id"), connectionId});
}

void SecretToolKeyring::remove(const QString &connectionId, ResultCallback callback) {
    if (!isValidKeyringId(connectionId)) {
        if (callback)
            callback(false, tr("Invalid keyring entry ID."));
        return;
    }
    const QString tool = findSecretTool();
    if (tool.isEmpty()) {
        if (callback)
            callback(false, tr("secret-tool is not installed (install libsecret)."));
        return;
    }

    auto *proc = new QProcess(this);
    auto locker = std::make_shared<QEventLoopLocker>();
    auto done = std::make_shared<bool>(false);
    connect(proc, &QProcess::finished, this,
            [proc, locker, done, callback](int exitCode, QProcess::ExitStatus status) {
                if (*done)
                    return;
                *done = true;
                const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                proc->deleteLater();
                if (!callback)
                    return;
                if (status == QProcess::NormalExit && exitCode == 0)
                    callback(true, {});
                else
                    callback(false, err.isEmpty() ? tr("Could not remove password from keyring.") : err);
            });
    connect(proc, &QProcess::errorOccurred, this,
            [proc, locker, done, callback](QProcess::ProcessError) {
                if (*done || proc->state() != QProcess::NotRunning)
                    return;
                *done = true;
                proc->deleteLater();
                if (callback)
                    callback(false, tr("Could not start secret-tool."));
            });

    proc->start(tool, {QStringLiteral("clear"),
                       QStringLiteral("app"), QStringLiteral("uplink"),
                       QStringLiteral("id"), connectionId});
}

void SecretToolKeyring::removeSync(const QString &connectionId) {
    if (!isValidKeyringId(connectionId))
        return;
    const QString tool = findSecretTool();
    if (tool.isEmpty())
        return;
    QProcess proc;
    proc.start(tool, {QStringLiteral("clear"),
                      QStringLiteral("app"), QStringLiteral("uplink"),
                      QStringLiteral("id"), connectionId});
    if (proc.waitForStarted(1000))
        proc.waitForFinished(3000);
}
