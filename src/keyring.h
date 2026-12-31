#pragma once

#include <QObject>
#include <QString>
#include <functional>

class Keyring : public QObject {
    Q_OBJECT

public:
    explicit Keyring(QObject *parent = nullptr) : QObject(parent) {}
    ~Keyring() override = default;

    using ResultCallback = std::function<void(bool ok, const QString &error)>;
    using LookupCallback = std::function<void(bool ok, const QString &secret, const QString &error)>;

    virtual bool isAvailable() const { return true; }
    virtual QString backendName() const { return {}; }

    virtual void store(const QString &connectionId, const QString &label,
                       const QString &secret, ResultCallback callback) = 0;
    virtual void lookup(const QString &connectionId, LookupCallback callback) = 0;
    virtual void remove(const QString &connectionId, ResultCallback callback) = 0;
    virtual void removeSync(const QString &connectionId) { remove(connectionId, {}); }
};
