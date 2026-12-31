#pragma once

#include "keyring.h"

class WindowsKeyring : public Keyring {
    Q_OBJECT

public:
    explicit WindowsKeyring(QObject *parent = nullptr);

    bool isAvailable() const override { return true; }
    QString backendName() const override { return QStringLiteral("windows-credential-manager"); }

    void store(const QString &connectionId, const QString &label,
               const QString &secret, ResultCallback callback) override;
    void lookup(const QString &connectionId, LookupCallback callback) override;
    void remove(const QString &connectionId, ResultCallback callback) override;
    void removeSync(const QString &connectionId) override;

private:
    static QString targetName(const QString &connectionId);
};
