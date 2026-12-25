#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <functional>

struct Connection {
    QString id;
    QString name;
    QString protocol = QStringLiteral("ssh");
    QString group;
    QString host;
    int port = 0;
    QString username;
    QString domain;
    QString keyFile;
    QString extraArgs;
    bool useTls = true;
    bool ignoreCert = false;
    bool fullscreen = false;
    bool audio = false;
    bool dynamicRes = true;
    bool favorite = false;
    bool hasKeyringPassword = false;
    QString notes;
    QString lastConnected;

    static QStringList protocols();
    static bool isValidProtocol(const QString &protocol);
    static int defaultPort(const QString &protocol, bool useTls = true);
    static QString newId();

    QJsonObject toJson() const;
    static Connection fromJson(const QJsonObject &obj);
    QVariantMap toVariantMap() const;
    static Connection fromVariantMap(const QVariantMap &map);
    static Connection fromVariantMap(const QVariantMap &map, const Connection &base);

    int effectivePort() const;
    QString probeHost() const;
    QString targetUrl() const;
    QString displayTarget() const;
    QString copyText() const;
    bool matchesSearch(const QString &query) const;
};

struct ImportStats {
    int imported = 0;
    int skippedCredentials = 0;
    int skippedInlineSecrets = 0;
    int skippedAutofillSecrets = 0;
    int skippedNameSecrets = 0;
    int skippedTrash = 0;
    int totalSkippedSecrets() const {
        return skippedCredentials + skippedInlineSecrets + skippedAutofillSecrets + skippedNameSecrets;
    }
};

struct LaunchCommand {
    QString program;
    QStringList args;
    bool needsStdinPassword = false;
    QString error;

    bool isValid() const { return !program.isEmpty() && error.isEmpty(); }
};

using ToolFinder = std::function<QString(const QString &)>;

ToolFinder defaultToolFinder();

QString defaultConfigPath();
bool loadConnectionsJson(const QString &path, QList<Connection> *out, QString *error);
bool saveConnectionsJson(const QString &path, const QList<Connection> &connections, QString *error);
bool importRtszFile(const QString &path, QList<Connection> *out, ImportStats *stats, QString *error);
bool importConnectionsFile(const QString &path, QList<Connection> *out, ImportStats *stats, QString *error);

LaunchCommand buildLaunchCommand(const Connection &connection, bool hasPassword,
                                 const ToolFinder &findTool = defaultToolFinder());
bool launchDetachedWithStdin(const QString &program, const QStringList &args,
                             const QByteArray &stdinData, QString *error);
QList<Connection> demoConnections();
