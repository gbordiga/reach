#pragma once

#include "keyring.h"

class SecretToolKeyring : public Keyring {
    Q_OBJECT

public:
    explicit SecretToolKeyring(QObject *parent = nullptr);

    bool isAvailable() const override;
    QString backendName() const override { return QStringLiteral("secret-tool"); }

    void store(const QString &connectionId, const QString &label,
               const QString &secret, ResultCallback callback) override;
    void lookup(const QString &connectionId, LookupCallback callback) override;
    void remove(const QString &connectionId, ResultCallback callback) override;
    void removeSync(const QString &connectionId) override;

private:
    QString findSecretTool() const;
};
