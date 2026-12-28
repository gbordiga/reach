#include "keyring.h"

#include <QEventLoopLocker>
#include <QProcess>
#include <QStandardPaths>
#include <memory>

SecretToolKeyring::SecretToolKeyring(QObject *parent) : Keyring(parent) {}

QString SecretToolKeyring::findSecretTool() const {
    return QStandardPaths::findExecutable(QStringLiteral("secret-tool"));
}

void SecretToolKeyring::store(const QString &connectionId, const QString &label,
                              const QString &secret, ResultCallback callback) {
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
    proc->start(tool, {QStringLiteral("store"),
                       QStringLiteral("--label=%1").arg(itemLabel),
                       QStringLiteral("app"), QStringLiteral("uplink"),
                       QStringLiteral("id"), connectionId});
    QByteArray payload = secret.toUtf8();
    proc->write(payload);
    payload.fill('\0');
    proc->closeWriteChannel();
}

void SecretToolKeyring::lookup(const QString &connectionId, LookupCallback callback) {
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
                while (out.endsWith('\n') || out.endsWith('\r'))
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
