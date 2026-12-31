#include "connection.h"
#include "workspace_storage.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>
#include <QXmlStreamReader>
#include <algorithm>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

QString cleanName(const QString &raw, int *nameSecretsSkipped) {
    QString trimmed = raw.trimmed();
    const qsizetype pipePos = trimmed.indexOf(QLatin1Char('|'));
    if (pipePos > 0) {
        const QString tail = trimmed.mid(pipePos + 1).trimmed();
        if (!tail.isEmpty()) {
            trimmed = trimmed.left(pipePos).trimmed();
            static const QRegularExpression trailingEmail(QStringLiteral("\\s+\\S+@\\S+$"));
            trimmed.remove(trailingEmail);
            if (nameSecretsSkipped)
                ++(*nameSecretsSkipped);
        }
    }
    static const QRegularExpression ws(QStringLiteral("\\s+"));
    trimmed.replace(ws, QStringLiteral(" "));
    return trimmed.trimmed();
}

QString normalizeGroupPath(const QString &raw) {
    const QStringList rawParts = raw.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QStringList parts;
    for (const QString &p : rawParts) {
        const QString t = p.trimmed();
        if (!t.isEmpty())
            parts.append(t);
    }
    return parts.join(QStringLiteral(" / "));
}

QString parentGroupPath(const QString &groupPath) {
    const QString norm = normalizeGroupPath(groupPath);
    const qsizetype idx = norm.lastIndexOf(QStringLiteral(" / "));
    return idx < 0 ? QString() : norm.left(idx);
}

QString formatHostPort(const QString &host, int port) {
    if (host.contains(QLatin1Char(':')) && !host.startsWith(QLatin1Char('[')))
        return QStringLiteral("[%1]:%2").arg(host).arg(port);
    return QStringLiteral("%1:%2").arg(host).arg(port);
}

QString shellQuoteArg(const QString &arg) {
    if (arg.isEmpty())
        return QStringLiteral("''");
    bool needsQuote = false;
    for (const QChar ch : arg) {
        if (ch.isSpace() || ch == QLatin1Char('\'') || ch == QLatin1Char('"')
            || ch == QLatin1Char('\\') || ch == QLatin1Char('$') || ch == QLatin1Char('`')
            || ch == QLatin1Char(';') || ch == QLatin1Char('&') || ch == QLatin1Char('|')
            || ch == QLatin1Char('<') || ch == QLatin1Char('>') || ch == QLatin1Char('(')
            || ch == QLatin1Char(')') || ch == QLatin1Char('*') || ch == QLatin1Char('?')
            || ch == QLatin1Char('[') || ch == QLatin1Char(']') || ch == QLatin1Char('!')
            || ch == QLatin1Char('#')) {
            needsQuote = true;
            break;
        }
    }
    if (!needsQuote)
        return arg;
    QString quoted = arg;
    quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

const QString &sshArgFlags() {
    static const QString kArgFlags = QStringLiteral("BbcDEeFIiJLlmOopQRSWw");
    return kArgFlags;
}

QString extractHostFromUri(const QString &uri, int *parsedPort, bool *hasHttps, bool *hasHttp) {
    const QString trimmed = uri.trimmed();
    if (trimmed.isEmpty())
        return {};

    if (trimmed.contains(QStringLiteral("://"))) {
        const QUrl url(trimmed);
        if (url.isValid() && !url.host().isEmpty()) {
            if (parsedPort && url.port() > 0 && url.port() <= 65535)
                *parsedPort = url.port();
            if (hasHttps)
                *hasHttps = url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0;
            if (hasHttp)
                *hasHttp = url.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0;
            return url.host();
        }
    }

    QString authority = trimmed;
    const qsizetype slash = authority.indexOf(QLatin1Char('/'));
    if (slash >= 0)
        authority = authority.left(slash);

    if (authority.startsWith(QLatin1Char('['))) {
        const qsizetype close = authority.indexOf(QLatin1Char(']'));
        if (close > 1) {
            const QString host = authority.mid(1, close - 1);
            if (close + 1 < authority.size() && authority.at(close + 1) == QLatin1Char(':')) {
                bool ok = false;
                const int p = authority.mid(close + 2).toInt(&ok);
                if (ok && p > 0 && p <= 65535 && parsedPort)
                    *parsedPort = p;
            }
            return host;
        }
    }

    const qsizetype colon = authority.lastIndexOf(QLatin1Char(':'));
    if (colon > 0 && authority.indexOf(QLatin1Char(':')) == colon) {
        bool ok = false;
        const int p = authority.mid(colon + 1).toInt(&ok);
        if (ok && p > 0 && p <= 65535) {
            if (parsedPort)
                *parsedPort = p;
            return authority.left(colon);
        }
    }
    return authority.isEmpty() ? trimmed : authority;
}

bool jsonHasHardcodedReplacementValue(const QJsonValue &val) {
    if (val.isObject()) {
        const QJsonObject obj = val.toObject();
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            if (it.key() == QStringLiteral("ReplacementValue") && it.value().isString()) {
                const QString s = it.value().toString();
                if (!s.isEmpty() && !(s.startsWith(QLatin1Char('$')) && s.endsWith(QLatin1Char('$'))))
                    return true;
            }
            if (jsonHasHardcodedReplacementValue(it.value()))
                return true;
        }
    } else if (val.isArray()) {
        for (const QJsonValue &item : val.toArray()) {
            if (jsonHasHardcodedReplacementValue(item))
                return true;
        }
    }
    return false;
}

bool autoFillHasHardcodedSecret(const QString &raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || trimmed == QStringLiteral("{}"))
        return false;

    if (trimmed.contains(QStringLiteral("credentials."), Qt::CaseInsensitive))
        return true;

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(trimmed.toUtf8(), &parseError);
    if (parseError.error == QJsonParseError::NoError && !doc.isNull()) {
        if (doc.isObject() && jsonHasHardcodedReplacementValue(doc.object()))
            return true;
        if (doc.isArray() && jsonHasHardcodedReplacementValue(doc.array()))
            return true;
        return false;
    }

    static const QRegularExpression rvRe(QStringLiteral("\"ReplacementValue\"\\s*:\\s*\"([^\"]+)\""));
    for (auto it = rvRe.globalMatch(trimmed); it.hasNext();) {
        const QString val = it.next().captured(1);
        if (!(val.startsWith(QLatin1Char('$')) && val.endsWith(QLatin1Char('$'))))
            return true;
    }
    return false;
}

QString trConn(const char *text) {
    return QCoreApplication::translate("Connection", text);
}

QString trConnArg(const char *text, const QString &arg) {
    return QCoreApplication::translate("Connection", text).arg(arg);
}

} // namespace

// --- Credential ---

QStringList Credential::kinds() {
    return {QStringLiteral("password"), QStringLiteral("ssh-key"), QStringLiteral("user")};
}

bool Credential::isValidKind(const QString &kind) {
    return kinds().contains(kind.toLower());
}

QString Credential::newId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QJsonObject Credential::toJson(const SaveWorkspaceOptions &opts) const {
    // Secrets are never serialized to disk; on shared files hasKeyringPassword is omitted too.
    QJsonObject obj{
        {QStringLiteral("id"), id.isEmpty() ? newId() : id},
        {QStringLiteral("name"), name},
        {QStringLiteral("kind"), isValidKind(kind) ? kind.toLower() : QStringLiteral("password")},
        {QStringLiteral("username"), username},
        {QStringLiteral("domain"), domain},
        {QStringLiteral("keyFile"), keyFile},
        {QStringLiteral("notes"), notes},
    };
    if (!opts.omitKeyringFlags)
        obj.insert(QStringLiteral("hasKeyringPassword"), hasKeyringPassword);
    return obj;
}

Credential Credential::fromJson(const QJsonObject &obj) {
    Credential c;
    c.id = obj.value(QStringLiteral("id")).toString();
    if (c.id.isEmpty())
        c.id = newId();
    c.name = obj.value(QStringLiteral("name")).toString().trimmed();
    const QString k = obj.value(QStringLiteral("kind")).toString().toLower();
    c.kind = isValidKind(k) ? k : QStringLiteral("password");
    c.username = obj.value(QStringLiteral("username")).toString().trimmed();
    c.domain = obj.value(QStringLiteral("domain")).toString().trimmed();
    c.keyFile = obj.value(QStringLiteral("keyFile")).toString().trimmed();
    c.hasKeyringPassword = obj.value(QStringLiteral("hasKeyringPassword")).toBool(false);
    c.notes = obj.value(QStringLiteral("notes")).toString();
    if (c.name.isEmpty())
        c.name = c.username.isEmpty() ? QStringLiteral("Credential") : c.username;
    return c;
}

QVariantMap Credential::toVariantMap() const {
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), name},
        {QStringLiteral("kind"), kind},
        {QStringLiteral("username"), username},
        {QStringLiteral("domain"), domain},
        {QStringLiteral("keyFile"), keyFile},
        {QStringLiteral("hasKeyringPassword"), hasKeyringPassword},
        {QStringLiteral("notes"), notes},
        {QStringLiteral("summary"), displaySummary()},
    };
}

Credential Credential::fromVariantMap(const QVariantMap &map) {
    return fromVariantMap(map, Credential{});
}

Credential Credential::fromVariantMap(const QVariantMap &map, const Credential &base) {
    Credential c = base;
    if (c.id.isEmpty())
        c.id = newId();
    if (map.contains(QStringLiteral("name")))
        c.name = map.value(QStringLiteral("name")).toString().trimmed();
    if (map.contains(QStringLiteral("kind"))) {
        const QString k = map.value(QStringLiteral("kind")).toString().toLower();
        if (isValidKind(k))
            c.kind = k;
    }
    if (map.contains(QStringLiteral("username")))
        c.username = map.value(QStringLiteral("username")).toString().trimmed();
    if (map.contains(QStringLiteral("domain")))
        c.domain = map.value(QStringLiteral("domain")).toString().trimmed();
    if (map.contains(QStringLiteral("keyFile")))
        c.keyFile = map.value(QStringLiteral("keyFile")).toString().trimmed();
    if (map.contains(QStringLiteral("hasKeyringPassword")))
        c.hasKeyringPassword = map.value(QStringLiteral("hasKeyringPassword")).toBool();
    if (map.contains(QStringLiteral("notes")))
        c.notes = map.value(QStringLiteral("notes")).toString();
    if (c.name.isEmpty())
        c.name = c.username.isEmpty() ? QStringLiteral("Credential") : c.username;
    return c;
}

QString Credential::displaySummary() const {
    if (!domain.isEmpty() && !username.isEmpty())
        return QStringLiteral("%1\\%2").arg(domain, username);
    if (!username.isEmpty())
        return username;
    if (!keyFile.isEmpty())
        return keyFile;
    return kind;
}

bool Credential::matchesSearch(const QString &query) const {
    const QString q = query.trimmed().toLower();
    if (q.isEmpty())
        return true;
    const QString hay = QStringList{name, kind, username, domain, keyFile, notes}
                            .join(QLatin1Char(' '))
                            .toLower();
    for (const QString &term : q.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (!hay.contains(term))
            return false;
    }
    return true;
}

// --- GroupConfig ---

QJsonObject GroupConfig::toJson() const {
    QJsonObject obj{
        {QStringLiteral("path"), normalizeGroupPath(path)},
        {QStringLiteral("defaultCredentialId"), defaultCredentialId},
    };
    const QString dt = defaultDeviceType.trimmed().toLower();
    if (!dt.isEmpty() && Connection::deviceTypes().contains(dt))
        obj.insert(QStringLiteral("defaultDeviceType"), dt);
    return obj;
}

GroupConfig GroupConfig::fromJson(const QJsonObject &obj) {
    GroupConfig g;
    g.path = normalizeGroupPath(obj.value(QStringLiteral("path")).toString());
    g.defaultCredentialId = obj.value(QStringLiteral("defaultCredentialId")).toString().trimmed();
    const QString dt = obj.value(QStringLiteral("defaultDeviceType")).toString().trimmed().toLower();
    g.defaultDeviceType = Connection::deviceTypes().contains(dt) ? dt : QString();
    return g;
}

// --- Connection ---

QStringList Connection::protocols() {
    return {
        QStringLiteral("ssh"),
        QStringLiteral("rdp"),
        QStringLiteral("vnc"),
        QStringLiteral("web"),
    };
}

QStringList Connection::deviceTypes() {
    return {
        QStringLiteral("server"),
        QStringLiteral("pc"),
        QStringLiteral("laptop"),
        QStringLiteral("network"),
        QStringLiteral("router"),
        QStringLiteral("switch"),
        QStringLiteral("firewall"),
        QStringLiteral("ap"),
        QStringLiteral("hypervisor"),
        QStringLiteral("container"),
        QStringLiteral("database"),
        QStringLiteral("storage"),
        QStringLiteral("printer"),
        QStringLiteral("camera"),
        QStringLiteral("ups"),
        QStringLiteral("industrial"),
        QStringLiteral("cloud"),
    };
}

bool Connection::isValidDeviceType(const QString &deviceType) {
    const QString t = deviceType.trimmed().toLower();
    return t.isEmpty() || deviceTypes().contains(t);
}

namespace {
QString formatWebUrl(const QString &rawHost, bool useTls, int port, const QString &defaultPath = {}) {
    const QString trimmed = rawHost.trimmed();
    if (trimmed.isEmpty())
        return {};
    if (trimmed.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)
        || trimmed.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)) {
        return trimmed;
    }
    const QString scheme = useTls ? QStringLiteral("https") : QStringLiteral("http");
    const int defPort = useTls ? 443 : 80;
    const qsizetype end = trimmed.indexOf(QRegularExpression(QStringLiteral("[/?#]")));
    const QString authority = trimmed.left(end < 0 ? trimmed.size() : end);
    const QString suffix = trimmed.mid(authority.size());
    const QString target = authority.count(QLatin1Char(':')) > 1 && !authority.startsWith(QLatin1Char('['))
        ? QStringLiteral("[%1]").arg(authority)
        : authority;
    QUrl url(scheme + QStringLiteral("://") + target + suffix);
    if (url.port() < 0 && port > 0 && port != defPort)
        url.setPort(port);
    if (url.path().isEmpty() && !defaultPath.isEmpty())
        url.setPath(defaultPath);
    return url.toString(QUrl::FullyEncoded);
}
} // namespace

QStringList Connection::credentialModes() {
    return {
        QStringLiteral("inherit"),
        QStringLiteral("linked"),
        QStringLiteral("custom"),
        QStringLiteral("none"),
    };
}

bool Connection::isValidProtocol(const QString &protocol) {
    return protocols().contains(protocol.toLower());
}

bool Connection::isValidCredentialMode(const QString &mode) {
    return credentialModes().contains(mode.toLower());
}

int Connection::defaultPort(const QString &protocol, bool useTls) {
    const QString p = protocol.toLower();
    if (p == QStringLiteral("ssh"))
        return 22;
    if (p == QStringLiteral("rdp"))
        return 3389;
    if (p == QStringLiteral("vnc"))
        return 5900;
    if (p == QStringLiteral("web"))
        return useTls ? 443 : 80;
    return 0;
}

QString Connection::newId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QJsonObject Connection::toJson(const SaveWorkspaceOptions &opts) const {
    // Secrets are never serialized to disk; on shared/local-state-managed files personal fields are omitted.
    QJsonObject obj{
        {QStringLiteral("id"), id.isEmpty() ? newId() : id},
        {QStringLiteral("name"), name},
        {QStringLiteral("protocol"), protocol.toLower()},
        {QStringLiteral("group"), normalizeGroupPath(group)},
        {QStringLiteral("host"), host},
        {QStringLiteral("port"), effectivePort()},
        {QStringLiteral("credentialMode"), isValidCredentialMode(credentialMode) ? credentialMode.toLower() : QStringLiteral("inherit")},
        {QStringLiteral("credentialId"), credentialId},
        {QStringLiteral("username"), username},
        {QStringLiteral("domain"), domain},
        {QStringLiteral("keyFile"), keyFile},
        {QStringLiteral("extraArgs"), extraArgs},
        {QStringLiteral("useTls"), useTls},
        {QStringLiteral("ignoreCert"), ignoreCert},
        {QStringLiteral("fullscreen"), fullscreen},
        {QStringLiteral("audio"), audio},
        {QStringLiteral("dynamicRes"), dynamicRes},
        {QStringLiteral("notes"), notes},
    };
    if (!opts.omitLocalFields) {
        obj.insert(QStringLiteral("favorite"), favorite);
        obj.insert(QStringLiteral("lastConnected"), lastConnected);
    }
    if (!opts.omitKeyringFlags)
        obj.insert(QStringLiteral("hasKeyringPassword"), hasKeyringPassword);
    const QString dt = deviceType.trimmed().toLower();
    if (!dt.isEmpty() && deviceTypes().contains(dt))
        obj.insert(QStringLiteral("deviceType"), dt);
    return obj;
}

Connection Connection::fromJson(const QJsonObject &obj) {
    Connection c;
    c.id = obj.value(QStringLiteral("id")).toString();
    if (c.id.isEmpty())
        c.id = newId();
    c.name = obj.value(QStringLiteral("name")).toString().trimmed();
    const QString proto = obj.value(QStringLiteral("protocol")).toString().toLower();
    const bool wasVmware = (proto == QStringLiteral("vmware"));
    c.protocol = wasVmware ? QStringLiteral("web")
                           : (isValidProtocol(proto) ? proto : QStringLiteral("ssh"));
    const QString dt = obj.value(QStringLiteral("deviceType")).toString().trimmed().toLower();
    c.deviceType = deviceTypes().contains(dt) ? dt : QString();
    c.group = normalizeGroupPath(obj.value(QStringLiteral("group")).toString());
    c.host = obj.value(QStringLiteral("host")).toString().trimmed();
    c.useTls = obj.value(QStringLiteral("useTls")).toBool(true);
    const int p = obj.value(QStringLiteral("port")).toInt(0);
    c.port = (p > 0 && p <= 65535) ? p : defaultPort(c.protocol, c.useTls);
    if (wasVmware && !c.host.isEmpty())
        c.host = formatWebUrl(c.host, c.useTls, c.port, QStringLiteral("/ui/"));
    c.credentialId = obj.value(QStringLiteral("credentialId")).toString().trimmed();
    c.username = obj.value(QStringLiteral("username")).toString().trimmed();
    c.domain = obj.value(QStringLiteral("domain")).toString().trimmed();
    c.keyFile = obj.value(QStringLiteral("keyFile")).toString().trimmed();
    c.extraArgs = obj.value(QStringLiteral("extraArgs")).toString().trimmed();
    c.hasKeyringPassword = obj.value(QStringLiteral("hasKeyringPassword")).toBool(false);

    const QString mode = obj.value(QStringLiteral("credentialMode")).toString().toLower();
    if (isValidCredentialMode(mode)) {
        c.credentialMode = mode;
    } else if (!c.credentialId.isEmpty()) {
        c.credentialMode = QStringLiteral("linked");
    } else if (!c.username.isEmpty() || !c.domain.isEmpty() || !c.keyFile.isEmpty() || c.hasKeyringPassword) {
        c.credentialMode = QStringLiteral("custom");
    } else {
        c.credentialMode = QStringLiteral("inherit");
    }

    c.ignoreCert = obj.value(QStringLiteral("ignoreCert")).toBool(false);
    c.fullscreen = obj.value(QStringLiteral("fullscreen")).toBool(false);
    c.audio = obj.value(QStringLiteral("audio")).toBool(false);
    c.dynamicRes = obj.value(QStringLiteral("dynamicRes")).toBool(true);
    c.favorite = obj.value(QStringLiteral("favorite")).toBool(false);
    c.notes = obj.value(QStringLiteral("notes")).toString();
    c.lastConnected = obj.value(QStringLiteral("lastConnected")).toString();
    return c;
}

QVariantMap Connection::toVariantMap() const {
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), name},
        {QStringLiteral("protocol"), protocol},
        {QStringLiteral("deviceType"), deviceType},
        {QStringLiteral("group"), normalizeGroupPath(group)},
        {QStringLiteral("host"), host},
        {QStringLiteral("port"), effectivePort()},
        {QStringLiteral("credentialMode"), credentialMode},
        {QStringLiteral("credentialId"), credentialId},
        {QStringLiteral("username"), username},
        {QStringLiteral("domain"), domain},
        {QStringLiteral("keyFile"), keyFile},
        {QStringLiteral("extraArgs"), extraArgs},
        {QStringLiteral("useTls"), useTls},
        {QStringLiteral("ignoreCert"), ignoreCert},
        {QStringLiteral("fullscreen"), fullscreen},
        {QStringLiteral("audio"), audio},
        {QStringLiteral("dynamicRes"), dynamicRes},
        {QStringLiteral("favorite"), favorite},
        {QStringLiteral("hasKeyringPassword"), hasKeyringPassword},
        {QStringLiteral("notes"), notes},
        {QStringLiteral("lastConnected"), lastConnected},
    };
}

Connection Connection::fromVariantMap(const QVariantMap &map) {
    return fromVariantMap(map, Connection{});
}

Connection Connection::fromVariantMap(const QVariantMap &map, const Connection &base) {
    Connection c = base;
    if (c.id.isEmpty())
        c.id = newId();
    if (map.contains(QStringLiteral("name")))
        c.name = map.value(QStringLiteral("name")).toString().trimmed();
    if (map.contains(QStringLiteral("protocol"))) {
        const QString p = map.value(QStringLiteral("protocol")).toString().toLower();
        if (isValidProtocol(p))
            c.protocol = p;
    }
    if (map.contains(QStringLiteral("deviceType"))) {
        const QString dt = map.value(QStringLiteral("deviceType")).toString().trimmed().toLower();
        if (dt.isEmpty() || dt == QStringLiteral("auto"))
            c.deviceType.clear();
        else if (deviceTypes().contains(dt))
            c.deviceType = dt;
    }
    if (map.contains(QStringLiteral("group")))
        c.group = normalizeGroupPath(map.value(QStringLiteral("group")).toString());
    if (map.contains(QStringLiteral("host")))
        c.host = map.value(QStringLiteral("host")).toString().trimmed();
    if (map.contains(QStringLiteral("useTls")))
        c.useTls = map.value(QStringLiteral("useTls")).toBool();
    if (map.contains(QStringLiteral("port"))) {
        const int p = map.value(QStringLiteral("port")).toInt();
        c.port = (p > 0 && p <= 65535) ? p : defaultPort(c.protocol, c.useTls);
    } else if (c.port <= 0) {
        c.port = defaultPort(c.protocol, c.useTls);
    }
    if (map.contains(QStringLiteral("credentialId")))
        c.credentialId = map.value(QStringLiteral("credentialId")).toString().trimmed();
    if (map.contains(QStringLiteral("username")))
        c.username = map.value(QStringLiteral("username")).toString().trimmed();
    if (map.contains(QStringLiteral("domain")))
        c.domain = map.value(QStringLiteral("domain")).toString().trimmed();
    if (map.contains(QStringLiteral("keyFile")))
        c.keyFile = map.value(QStringLiteral("keyFile")).toString().trimmed();
    if (map.contains(QStringLiteral("extraArgs")))
        c.extraArgs = map.value(QStringLiteral("extraArgs")).toString().trimmed();
    if (map.contains(QStringLiteral("hasKeyringPassword")))
        c.hasKeyringPassword = map.value(QStringLiteral("hasKeyringPassword")).toBool();

    if (map.contains(QStringLiteral("credentialMode"))) {
        const QString m = map.value(QStringLiteral("credentialMode")).toString().toLower();
        if (isValidCredentialMode(m))
            c.credentialMode = m;
    } else if (base.id.isEmpty()) {
        if (!c.credentialId.isEmpty())
            c.credentialMode = QStringLiteral("linked");
        else if (!c.username.isEmpty() || !c.domain.isEmpty() || !c.keyFile.isEmpty() || c.hasKeyringPassword)
            c.credentialMode = QStringLiteral("custom");
        else
            c.credentialMode = QStringLiteral("inherit");
    }

    if (map.contains(QStringLiteral("ignoreCert")))
        c.ignoreCert = map.value(QStringLiteral("ignoreCert")).toBool();
    if (map.contains(QStringLiteral("fullscreen")))
        c.fullscreen = map.value(QStringLiteral("fullscreen")).toBool();
    if (map.contains(QStringLiteral("audio")))
        c.audio = map.value(QStringLiteral("audio")).toBool();
    if (map.contains(QStringLiteral("dynamicRes")))
        c.dynamicRes = map.value(QStringLiteral("dynamicRes")).toBool();
    if (map.contains(QStringLiteral("favorite")))
        c.favorite = map.value(QStringLiteral("favorite")).toBool();
    if (map.contains(QStringLiteral("notes")))
        c.notes = map.value(QStringLiteral("notes")).toString();
    if (map.contains(QStringLiteral("lastConnected")))
        c.lastConnected = map.value(QStringLiteral("lastConnected")).toString();
    if (c.name.isEmpty())
        c.name = c.probeHost().isEmpty() ? c.host : c.probeHost();
    return c;
}

int Connection::effectivePort() const {
    if (protocol == QStringLiteral("web")) {
        const QUrl url(targetUrl());
        return url.port(defaultPort(protocol, url.scheme() != QStringLiteral("http")));
    }
    return (port > 0 && port <= 65535) ? port : defaultPort(protocol, useTls);
}

QString Connection::inferredDeviceType() const {
    // High-precision heuristic: inspect only explicit identity fields (name, host, URL path, port),
    // never free-form notes or group labels, and return empty when uncertain instead of guessing.
    const QString proto = protocol.toLower();
    const int p = effectivePort();
    const QString target = QStringList{name, probeHost()}.join(QLatin1Char(' ')).toLower();
    const QString rawHost = host.toLower();

    // Hypervisors / BMC consoles.
    static const QRegularExpression hypervisorRe(
        QStringLiteral("(?:^|[^a-z0-9])(proxmox|pve|esxi|vcenter|vmware|xcp-ng|idrac|ilo)(?:$|[^a-z0-9])"));
    if ((proto == QStringLiteral("web") && p == 8006)
        || (proto == QStringLiteral("web") && rawHost.contains(QStringLiteral("/ui/")))
        || hypervisorRe.match(target).hasMatch()) {
        return QStringLiteral("hypervisor");
    }

    // Firewalls.
    static const QRegularExpression firewallRe(
        QStringLiteral("(?:^|[^a-z0-9])(firewall|pfsense|opnsense|fortigate|sophos)(?:$|[^a-z0-9])"));
    static const QRegularExpression firewallPrefixRe(
        QStringLiteral("(?:^|[^a-z0-9])fw(?:[-_.][a-z0-9]+|[0-9]+)(?:$|[^a-z0-9])"));
    if (firewallRe.match(target).hasMatch() || firewallPrefixRe.match(target).hasMatch())
        return QStringLiteral("firewall");

    // Switches.
    static const QRegularExpression switchRe(
        QStringLiteral("(?:^|[^a-z0-9])switch(?:$|[^a-z0-9])"));
    static const QRegularExpression switchPrefixRe(
        QStringLiteral("(?:^|[^a-z0-9])sw(?:[-_.][a-z0-9]+|[0-9]+)(?:$|[^a-z0-9])"));
    if (switchRe.match(target).hasMatch() || switchPrefixRe.match(target).hasMatch())
        return QStringLiteral("switch");

    // Routers / gateways.
    static const QRegularExpression routerRe(
        QStringLiteral("(?:^|[^a-z0-9])(router|mikrotik|routeros|openwrt|vyos)(?:$|[^a-z0-9])"));
    static const QRegularExpression routerPrefixRe(
        QStringLiteral("(?:^|[^a-z0-9])(gw|rtr)(?:[-_.][a-z0-9]+|[0-9]+)(?:$|[^a-z0-9])"));
    if (routerRe.match(target).hasMatch() || routerPrefixRe.match(target).hasMatch())
        return QStringLiteral("router");

    // Access points (strict separator/digit so "app-01" or "api-01" never match).
    static const QRegularExpression apRe(
        QStringLiteral("(?:^|[^a-z0-9])(access-point|accesspoint)(?:$|[^a-z0-9])"));
    static const QRegularExpression apPrefixRe(
        QStringLiteral("(?:^|[^a-z0-9])(?:ap|wap)(?:[-_.][a-z0-9]+|[0-9]+)(?:$|[^a-z0-9])"));
    if (apRe.match(target).hasMatch() || apPrefixRe.match(target).hasMatch())
        return QStringLiteral("ap");

    // Generic network vendors.
    static const QRegularExpression networkRe(
        QStringLiteral("(?:^|[^a-z0-9])(unifi|ubiquiti|cisco|aruba|juniper)(?:$|[^a-z0-9])"));
    if (networkRe.match(target).hasMatch())
        return QStringLiteral("network");

    // Containers / orchestrators.
    static const QRegularExpression containerRe(
        QStringLiteral("(?:^|[^a-z0-9])(docker|portainer|kubernetes|k8s|lxc|podman|rancher)(?:$|[^a-z0-9])"));
    if (containerRe.match(target).hasMatch())
        return QStringLiteral("container");

    // Databases.
    static const QRegularExpression databaseRe(
        QStringLiteral("(?:^|[^a-z0-9])(postgres|postgresql|mysql|mariadb|mongodb|redis|influxdb|mssql)(?:$|[^a-z0-9])"));
    static const QRegularExpression databasePrefixRe(
        QStringLiteral("(?:^|[^a-z0-9])db(?:[-_.][a-z0-9]+|[0-9]+)(?:$|[^a-z0-9])"));
    if (databaseRe.match(target).hasMatch() || databasePrefixRe.match(target).hasMatch())
        return QStringLiteral("database");

    // Storage / NAS.
    static const QRegularExpression storageRe(
        QStringLiteral("(?:^|[^a-z0-9])(nas|synology|truenas|freenas|qnap|minio)(?:$|[^a-z0-9])"));
    if (storageRe.match(target).hasMatch())
        return QStringLiteral("storage");

    // Printers / IPP consoles.
    static const QRegularExpression printerRe(
        QStringLiteral("(?:^|[^a-z0-9])(printer|cups|laserjet)(?:$|[^a-z0-9])"));
    if ((proto == QStringLiteral("web") && p == 631) || printerRe.match(target).hasMatch())
        return QStringLiteral("printer");

    // Cameras / NVR.
    static const QRegularExpression cameraRe(
        QStringLiteral("(?:^|[^a-z0-9])(nvr|cctv|frigate|camera|ipcam)(?:$|[^a-z0-9])"));
    static const QRegularExpression cameraPrefixRe(
        QStringLiteral("(?:^|[^a-z0-9])cam(?:[-_.][a-z0-9]+|[0-9]+)(?:$|[^a-z0-9])"));
    if (cameraRe.match(target).hasMatch() || cameraPrefixRe.match(target).hasMatch())
        return QStringLiteral("camera");

    // UPS / power units (strict word boundary avoids "cups" / "backups" / "groups").
    static const QRegularExpression upsRe(
        QStringLiteral("(?:^|[^a-z0-9])ups(?:$|[^a-z0-9])"));
    if (upsRe.match(target).hasMatch())
        return QStringLiteral("ups");

    // Industrial controllers, PLC/HMI panels, SCADA.
    static const QRegularExpression industrialRe(
        QStringLiteral("(?:^|[^a-z0-9])(plc|hmi|scada|modbus|profinet|siemens|beckhoff|omron|schneider|allen-bradley|rockwell|panelview)(?:$|[^a-z0-9])"));
    if (industrialRe.match(target).hasMatch())
        return QStringLiteral("industrial");

    // Laptops.
    static const QRegularExpression laptopRe(
        QStringLiteral("(?:^|[^a-z0-9])(laptop|notebook|macbook|thinkpad|chromebook)(?:$|[^a-z0-9])"));
    if (laptopRe.match(target).hasMatch())
        return QStringLiteral("laptop");

    // Workstations / PCs (avoid generic "win-*" which is commonly Windows Server).
    static const QRegularExpression pcRe(
        QStringLiteral("(?:^|[^a-z0-9])(desktop|workstation|imac)(?:$|[^a-z0-9])"));
    static const QRegularExpression pcPrefixRe(
        QStringLiteral("(?:^|[^a-z0-9])(pc|ws)(?:[-_.][a-z0-9]+|[0-9]+)(?:$|[^a-z0-9])"));
    if (pcRe.match(target).hasMatch() || pcPrefixRe.match(target).hasMatch())
        return QStringLiteral("pc");

    // Explicit server tokens only — never assume bare SSH/RDP/VNC hosts are servers.
    static const QRegularExpression serverRe(
        QStringLiteral("(?:^|[^a-z0-9])server(?:$|[^a-z0-9])"));
    static const QRegularExpression serverPrefixRe(
        QStringLiteral("(?:^|[^a-z0-9])srv(?:[-_.][a-z0-9]+|[0-9]+)(?:$|[^a-z0-9])"));
    if (serverRe.match(target).hasMatch() || serverPrefixRe.match(target).hasMatch())
        return QStringLiteral("server");

    return {};
}

QString Connection::effectiveDeviceType() const {
    const QString dt = deviceType.trimmed().toLower();
    if (!dt.isEmpty() && deviceTypes().contains(dt))
        return dt;
    return inferredDeviceType();
}

QString Connection::probeHost() const {
    if (protocol == QStringLiteral("web"))
        return QUrl(targetUrl()).host();
    QString trimmed = host.trimmed();
    if (trimmed.contains(QStringLiteral("://"))) {
        const QUrl url(trimmed);
        if (url.isValid() && !url.host().isEmpty())
            return url.host();
    }
    const qsizetype slash = trimmed.indexOf(QLatin1Char('/'));
    if (slash > 0)
        trimmed = trimmed.left(slash);
    if (trimmed.startsWith(QLatin1Char('['))) {
        const qsizetype closeBracket = trimmed.indexOf(QLatin1Char(']'));
        if (closeBracket > 1)
            return trimmed.mid(1, closeBracket - 1);
    }
    const qsizetype colon = trimmed.lastIndexOf(QLatin1Char(':'));
    if (colon > 0 && trimmed.indexOf(QLatin1Char(':')) == colon)
        return trimmed.left(colon);
    return trimmed;
}

QString Connection::targetUrl() const {
    return formatWebUrl(host, useTls, port > 0 && port <= 65535 ? port : 0);
}

QString Connection::displayTarget(const QString &effectiveUser, const QString &effectiveDomain) const {
    if (protocol == QStringLiteral("web"))
        return targetUrl();
    const QString pHost = probeHost();
    const int p = effectivePort();
    const QString hostPart = (p > 0 && p != defaultPort(protocol, useTls))
        ? formatHostPort(pHost, p)
        : pHost;
    const QString user = effectiveUser.isEmpty() ? username : effectiveUser;
    const QString dom = effectiveDomain.isEmpty() ? domain : effectiveDomain;
    if (!user.isEmpty() && protocol == QStringLiteral("ssh"))
        return QStringLiteral("%1@%2").arg(user, hostPart);
    if (!dom.isEmpty() && !user.isEmpty() && protocol == QStringLiteral("rdp"))
        return QStringLiteral("%1\\%2@%3").arg(dom, user, hostPart);
    if (!user.isEmpty() && protocol == QStringLiteral("rdp"))
        return QStringLiteral("%1@%2").arg(user, hostPart);
    return hostPart;
}

QString Connection::copyText(const QString &effectiveUser, const QString &effectiveKeyFile) const {
    if (protocol == QStringLiteral("web"))
        return targetUrl();
    if (protocol == QStringLiteral("ssh")) {
        const QString user = effectiveUser.isEmpty() ? username : effectiveUser;
        const QString key = effectiveKeyFile.isEmpty() ? keyFile : effectiveKeyFile;
        QStringList parts{QStringLiteral("ssh")};
        if (effectivePort() != 22)
            parts << QStringLiteral("-p") << QString::number(effectivePort());
        if (!key.isEmpty())
            parts << QStringLiteral("-i") << shellQuoteArg(key);
        if (!extraArgs.isEmpty()) {
            for (const QString &tok : QProcess::splitCommand(extraArgs))
                parts << shellQuoteArg(tok);
        }
        const QString target = user.isEmpty() ? probeHost() : QStringLiteral("%1@%2").arg(user, probeHost());
        parts << QStringLiteral("--") << shellQuoteArg(target);
        return parts.join(QLatin1Char(' '));
    }
    return formatHostPort(probeHost(), effectivePort());
}

bool Connection::matchesSearch(const QString &query, const QString &extraText) const {
    const QString q = query.trimmed().toLower();
    if (q.isEmpty())
        return true;
    const QString haystack = QStringList{name, protocol, group, host, username, domain, notes, extraText}
                                 .join(QLatin1Char(' '))
                                 .toLower();
    for (const QString &term : q.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (!haystack.contains(term))
            return false;
    }
    return true;
}

// --- WorkspaceMeta ---

QStringList WorkspaceMeta::colors() {
    return {
        QStringLiteral("blue"),
        QStringLiteral("green"),
        QStringLiteral("orange"),
        QStringLiteral("red"),
        QStringLiteral("cyan"),
        QStringLiteral("magenta"),
    };
}

QString WorkspaceMeta::sanitizeSlug(const QString &name) {
    QString slug = name.trimmed().toLower();
    static const QRegularExpression nonSlug(QStringLiteral("[^a-z0-9]+"));
    slug.replace(nonSlug, QStringLiteral("-"));
    while (slug.startsWith(QLatin1Char('-')))
        slug.remove(0, 1);
    while (slug.endsWith(QLatin1Char('-')))
        slug.chop(1);
    return slug.isEmpty() ? QStringLiteral("workspace") : slug;
}

int WorkspaceMeta::clampSidebarWidth(int w) {
    return w > 0 ? qBound(176, w, 380) : 0;
}

int WorkspaceMeta::clampInspectorWidth(int w) {
    return w > 0 ? qBound(228, w, 520) : 0;
}

QJsonObject WorkspaceMeta::toJson(const SaveWorkspaceOptions &opts) const {
    QJsonObject obj{
        {QStringLiteral("id"), id.isEmpty() ? Connection::newId() : id},
        {QStringLiteral("name"), name.isEmpty() ? QStringLiteral("Default") : name},
        {QStringLiteral("color"), colors().contains(color) ? color : QStringLiteral("blue")},
        {QStringLiteral("defaultCredentialId"), defaultCredentialId},
        {QStringLiteral("notes"), notes},
    };
    if (!opts.omitLocalFields) {
        const int sw = clampSidebarWidth(sidebarWidth);
        const int iw = clampInspectorWidth(inspectorWidth);
        if (sw > 0)
            obj.insert(QStringLiteral("sidebarWidth"), sw);
        if (iw > 0)
            obj.insert(QStringLiteral("inspectorWidth"), iw);
    }
    return obj;
}

WorkspaceMeta WorkspaceMeta::fromJson(const QJsonObject &obj) {
    WorkspaceMeta m;
    m.id = obj.value(QStringLiteral("id")).toString();
    if (m.id.isEmpty())
        m.id = Connection::newId();
    m.name = obj.value(QStringLiteral("name")).toString().trimmed();
    if (m.name.isEmpty())
        m.name = QStringLiteral("Default");
    const QString col = obj.value(QStringLiteral("color")).toString().toLower();
    m.color = colors().contains(col) ? col : QStringLiteral("blue");
    m.defaultCredentialId = obj.value(QStringLiteral("defaultCredentialId")).toString().trimmed();
    m.notes = obj.value(QStringLiteral("notes")).toString();
    m.sidebarWidth = clampSidebarWidth(obj.value(QStringLiteral("sidebarWidth")).toInt(0));
    m.inspectorWidth = clampInspectorWidth(obj.value(QStringLiteral("inspectorWidth")).toInt(0));
    return m;
}

QVariantMap WorkspaceMeta::toVariantMap() const {
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), name},
        {QStringLiteral("color"), color},
        {QStringLiteral("defaultCredentialId"), defaultCredentialId},
        {QStringLiteral("notes"), notes},
        {QStringLiteral("sidebarWidth"), clampSidebarWidth(sidebarWidth)},
        {QStringLiteral("inspectorWidth"), clampInspectorWidth(inspectorWidth)},
    };
}

// --- ConnectionDefaults ---

namespace {

int clampPortOrDefault(int port, int fallback) {
    return (port >= 1 && port <= 65535) ? port : fallback;
}

QString sanitizeDefaultCredMode(const QString &mode, const QString &fallback) {
    const QString m = mode.trimmed().toLower();
    if (m == QStringLiteral("inherit") || m == QStringLiteral("custom") || m == QStringLiteral("none"))
        return m;
    return fallback;
}

} // namespace

int ConnectionDefaults::defaultPort(const QString &protocol, bool useTls) const {
    const QString p = protocol.trimmed().toLower();
    if (p == QStringLiteral("ssh"))
        return clampPortOrDefault(sshPort, 22);
    if (p == QStringLiteral("rdp"))
        return clampPortOrDefault(rdpPort, 3389);
    if (p == QStringLiteral("vnc"))
        return clampPortOrDefault(vncPort, 5900);
    if (p == QStringLiteral("web"))
        return useTls ? 443 : 80;
    return 0;
}

QJsonObject ConnectionDefaults::toJson() const {
    return {
        {QStringLiteral("defaultProtocol"), Connection::isValidProtocol(defaultProtocol) ? defaultProtocol : QStringLiteral("ssh")},
        {QStringLiteral("precheckEnabled"), precheckEnabled},
        {QStringLiteral("probeTimeoutMs"), qBound(200, probeTimeoutMs, 15000)},
        {QStringLiteral("sshPort"), clampPortOrDefault(sshPort, 22)},
        {QStringLiteral("sshCredentialMode"), sanitizeDefaultCredMode(sshCredentialMode, QStringLiteral("inherit"))},
        {QStringLiteral("sshExtraArgs"), sshExtraArgs},
        {QStringLiteral("rdpPort"), clampPortOrDefault(rdpPort, 3389)},
        {QStringLiteral("rdpCredentialMode"), sanitizeDefaultCredMode(rdpCredentialMode, QStringLiteral("inherit"))},
        {QStringLiteral("rdpFullscreen"), rdpFullscreen},
        {QStringLiteral("rdpDynamicRes"), rdpDynamicRes},
        {QStringLiteral("rdpAudio"), rdpAudio},
        {QStringLiteral("rdpIgnoreCert"), rdpIgnoreCert},
        {QStringLiteral("vncPort"), clampPortOrDefault(vncPort, 5900)},
        {QStringLiteral("vncCredentialMode"), sanitizeDefaultCredMode(vncCredentialMode, QStringLiteral("inherit"))},
        {QStringLiteral("vncIgnoreCert"), vncIgnoreCert},
        {QStringLiteral("webUseTls"), webUseTls},
        {QStringLiteral("webIgnoreCert"), webIgnoreCert},
    };
}

ConnectionDefaults ConnectionDefaults::fromJson(const QJsonObject &obj) {
    ConnectionDefaults d;
    const QString proto = obj.value(QStringLiteral("defaultProtocol")).toString().trimmed().toLower();
    if (Connection::isValidProtocol(proto))
        d.defaultProtocol = proto;
    if (obj.contains(QStringLiteral("precheckEnabled")))
        d.precheckEnabled = obj.value(QStringLiteral("precheckEnabled")).toBool(true);
    if (obj.contains(QStringLiteral("probeTimeoutMs")))
        d.probeTimeoutMs = qBound(200, obj.value(QStringLiteral("probeTimeoutMs")).toInt(1500), 15000);
    if (obj.contains(QStringLiteral("sshPort")))
        d.sshPort = clampPortOrDefault(obj.value(QStringLiteral("sshPort")).toInt(22), 22);
    if (obj.contains(QStringLiteral("sshCredentialMode")))
        d.sshCredentialMode = sanitizeDefaultCredMode(obj.value(QStringLiteral("sshCredentialMode")).toString(), d.sshCredentialMode);
    if (obj.contains(QStringLiteral("sshExtraArgs")))
        d.sshExtraArgs = obj.value(QStringLiteral("sshExtraArgs")).toString().trimmed();
    if (obj.contains(QStringLiteral("rdpPort")))
        d.rdpPort = clampPortOrDefault(obj.value(QStringLiteral("rdpPort")).toInt(3389), 3389);
    if (obj.contains(QStringLiteral("rdpCredentialMode")))
        d.rdpCredentialMode = sanitizeDefaultCredMode(obj.value(QStringLiteral("rdpCredentialMode")).toString(), d.rdpCredentialMode);
    if (obj.contains(QStringLiteral("rdpFullscreen")))
        d.rdpFullscreen = obj.value(QStringLiteral("rdpFullscreen")).toBool(false);
    if (obj.contains(QStringLiteral("rdpDynamicRes")))
        d.rdpDynamicRes = obj.value(QStringLiteral("rdpDynamicRes")).toBool(true);
    if (obj.contains(QStringLiteral("rdpAudio")))
        d.rdpAudio = obj.value(QStringLiteral("rdpAudio")).toBool(false);
    if (obj.contains(QStringLiteral("rdpIgnoreCert")))
        d.rdpIgnoreCert = obj.value(QStringLiteral("rdpIgnoreCert")).toBool(false);
    if (obj.contains(QStringLiteral("vncPort")))
        d.vncPort = clampPortOrDefault(obj.value(QStringLiteral("vncPort")).toInt(5900), 5900);
    if (obj.contains(QStringLiteral("vncCredentialMode")))
        d.vncCredentialMode = sanitizeDefaultCredMode(obj.value(QStringLiteral("vncCredentialMode")).toString(), d.vncCredentialMode);
    if (obj.contains(QStringLiteral("vncIgnoreCert")))
        d.vncIgnoreCert = obj.value(QStringLiteral("vncIgnoreCert")).toBool(false);
    if (obj.contains(QStringLiteral("webUseTls")))
        d.webUseTls = obj.value(QStringLiteral("webUseTls")).toBool(true);
    if (obj.contains(QStringLiteral("webIgnoreCert")))
        d.webIgnoreCert = obj.value(QStringLiteral("webIgnoreCert")).toBool(false);
    return d;
}

QVariantMap ConnectionDefaults::toVariantMap() const {
    return toJson().toVariantMap();
}

ConnectionDefaults ConnectionDefaults::fromVariantMap(const QVariantMap &map) {
    return fromVariantMap(map, ConnectionDefaults{});
}

ConnectionDefaults ConnectionDefaults::fromVariantMap(const QVariantMap &map, const ConnectionDefaults &base) {
    ConnectionDefaults d = base;
    if (map.contains(QStringLiteral("defaultProtocol"))) {
        const QString proto = map.value(QStringLiteral("defaultProtocol")).toString().trimmed().toLower();
        if (Connection::isValidProtocol(proto))
            d.defaultProtocol = proto;
    }
    if (map.contains(QStringLiteral("precheckEnabled")))
        d.precheckEnabled = map.value(QStringLiteral("precheckEnabled")).toBool();
    if (map.contains(QStringLiteral("probeTimeoutMs")))
        d.probeTimeoutMs = qBound(200, map.value(QStringLiteral("probeTimeoutMs")).toInt(), 15000);
    if (map.contains(QStringLiteral("sshPort")))
        d.sshPort = clampPortOrDefault(map.value(QStringLiteral("sshPort")).toInt(), 22);
    if (map.contains(QStringLiteral("sshCredentialMode")))
        d.sshCredentialMode = sanitizeDefaultCredMode(map.value(QStringLiteral("sshCredentialMode")).toString(), d.sshCredentialMode);
    if (map.contains(QStringLiteral("sshExtraArgs")))
        d.sshExtraArgs = map.value(QStringLiteral("sshExtraArgs")).toString().trimmed();
    if (map.contains(QStringLiteral("rdpPort")))
        d.rdpPort = clampPortOrDefault(map.value(QStringLiteral("rdpPort")).toInt(), 3389);
    if (map.contains(QStringLiteral("rdpCredentialMode")))
        d.rdpCredentialMode = sanitizeDefaultCredMode(map.value(QStringLiteral("rdpCredentialMode")).toString(), d.rdpCredentialMode);
    if (map.contains(QStringLiteral("rdpFullscreen")))
        d.rdpFullscreen = map.value(QStringLiteral("rdpFullscreen")).toBool();
    if (map.contains(QStringLiteral("rdpDynamicRes")))
        d.rdpDynamicRes = map.value(QStringLiteral("rdpDynamicRes")).toBool();
    if (map.contains(QStringLiteral("rdpAudio")))
        d.rdpAudio = map.value(QStringLiteral("rdpAudio")).toBool();
    if (map.contains(QStringLiteral("rdpIgnoreCert")))
        d.rdpIgnoreCert = map.value(QStringLiteral("rdpIgnoreCert")).toBool();
    if (map.contains(QStringLiteral("vncPort")))
        d.vncPort = clampPortOrDefault(map.value(QStringLiteral("vncPort")).toInt(), 5900);
    if (map.contains(QStringLiteral("vncCredentialMode")))
        d.vncCredentialMode = sanitizeDefaultCredMode(map.value(QStringLiteral("vncCredentialMode")).toString(), d.vncCredentialMode);
    if (map.contains(QStringLiteral("vncIgnoreCert")))
        d.vncIgnoreCert = map.value(QStringLiteral("vncIgnoreCert")).toBool();
    if (map.contains(QStringLiteral("webUseTls")))
        d.webUseTls = map.value(QStringLiteral("webUseTls")).toBool();
    if (map.contains(QStringLiteral("webIgnoreCert")))
        d.webIgnoreCert = map.value(QStringLiteral("webIgnoreCert")).toBool();
    return d;
}

// --- ResolvedCredential ---

QVariantMap ResolvedCredential::toVariantMap() const {
    return {
        {QStringLiteral("sourceKind"), sourceKind},
        {QStringLiteral("sourceLabel"), sourceLabel},
        {QStringLiteral("credentialId"), credentialId},
        {QStringLiteral("credentialName"), credentialName},
        {QStringLiteral("credentialKind"), credentialKind},
        {QStringLiteral("username"), username},
        {QStringLiteral("domain"), domain},
        {QStringLiteral("keyFile"), keyFile},
        {QStringLiteral("keyringId"), keyringId},
        {QStringLiteral("hasKeyringPassword"), hasKeyringPassword},
    };
}

// --- WorkspaceData ---

QString WorkspaceData::groupDefaultCredentialId(const QString &groupPath) const {
    const QString norm = normalizeGroupPath(groupPath);
    for (const GroupConfig &g : groups) {
        if (g.path == norm)
            return g.defaultCredentialId;
    }
    return {};
}

void WorkspaceData::setGroupDefaultCredentialId(const QString &groupPath, const QString &credId) {
    const QString norm = normalizeGroupPath(groupPath);
    if (norm.isEmpty())
        return;
    for (int i = 0; i < groups.size(); ++i) {
        if (groups[i].path == norm) {
            groups[i].defaultCredentialId = credId;
            return;
        }
    }
    groups.append(GroupConfig{norm, credId, {}});
}

QString WorkspaceData::groupDefaultDeviceType(const QString &groupPath) const {
    const QString norm = normalizeGroupPath(groupPath);
    for (const GroupConfig &g : groups) {
        if (g.path == norm)
            return g.defaultDeviceType;
    }
    return {};
}

void WorkspaceData::setGroupDefaultDeviceType(const QString &groupPath, const QString &deviceType) {
    const QString norm = normalizeGroupPath(groupPath);
    if (norm.isEmpty())
        return;
    const QString raw = deviceType.trimmed().toLower();
    const QString dt = (raw == QStringLiteral("auto") || !Connection::deviceTypes().contains(raw))
        ? QString()
        : raw;
    for (int i = 0; i < groups.size(); ++i) {
        if (groups[i].path == norm) {
            groups[i].defaultDeviceType = dt;
            return;
        }
    }
    if (!dt.isEmpty())
        groups.append(GroupConfig{norm, {}, dt});
}

QString WorkspaceData::effectiveGroupDeviceType(const QString &groupPath) const {
    QString current = normalizeGroupPath(groupPath);
    while (!current.isEmpty()) {
        const QString dt = groupDefaultDeviceType(current);
        if (!dt.isEmpty() && Connection::deviceTypes().contains(dt))
            return dt;
        current = parentGroupPath(current);
    }
    return {};
}

QString WorkspaceData::resolveDeviceType(const Connection &host, bool *inferred,
                                         QString *sourceKind, QString *sourceLabel) const {
    const QString explicitType = host.deviceType.trimmed().toLower();
    if (!explicitType.isEmpty() && Connection::deviceTypes().contains(explicitType)) {
        if (inferred) *inferred = false;
        if (sourceKind) *sourceKind = QStringLiteral("host");
        if (sourceLabel) sourceLabel->clear();
        return explicitType;
    }
    QString current = normalizeGroupPath(host.group);
    while (!current.isEmpty()) {
        const QString dt = groupDefaultDeviceType(current);
        if (!dt.isEmpty() && Connection::deviceTypes().contains(dt)) {
            if (inferred) *inferred = false;
            if (sourceKind) *sourceKind = QStringLiteral("group");
            if (sourceLabel) *sourceLabel = current;
            return dt;
        }
        current = parentGroupPath(current);
    }
    const QString autoType = host.inferredDeviceType();
    if (!autoType.isEmpty()) {
        if (inferred) *inferred = true;
        if (sourceKind) *sourceKind = QStringLiteral("auto");
        if (sourceLabel) sourceLabel->clear();
        return autoType;
    }
    if (inferred) *inferred = false;
    if (sourceKind) sourceKind->clear();
    if (sourceLabel) sourceLabel->clear();
    return {};
}

QStringList WorkspaceData::allGroupPaths() const {
    QSet<QString> set;
    for (const Connection &h : hosts) {
        const QString g = normalizeGroupPath(h.group);
        if (!g.isEmpty()) {
            set.insert(g);
            QString p = parentGroupPath(g);
            while (!p.isEmpty()) {
                set.insert(p);
                p = parentGroupPath(p);
            }
        }
    }
    for (const GroupConfig &gc : groups) {
        const QString g = normalizeGroupPath(gc.path);
        if (!g.isEmpty()) {
            set.insert(g);
            QString p = parentGroupPath(g);
            while (!p.isEmpty()) {
                set.insert(p);
                p = parentGroupPath(p);
            }
        }
    }
    QStringList out = set.values();
    std::sort(out.begin(), out.end(), [](const QString &a, const QString &b) {
        const QStringList pa = a.split(QStringLiteral(" / "));
        const QStringList pb = b.split(QStringLiteral(" / "));
        const qsizetype n = qMin(pa.size(), pb.size());
        for (qsizetype i = 0; i < n; ++i) {
            const int cmp = pa[i].compare(pb[i], Qt::CaseInsensitive);
            if (cmp != 0)
                return cmp < 0;
            if (pa[i] != pb[i])
                return pa[i] < pb[i];
        }
        return pa.size() < pb.size();
    });
    return out;
}

ResolvedCredential WorkspaceData::resolveCredential(const Connection &host) const {
    auto findCred = [&](const QString &cid) -> const Credential * {
        if (cid.isEmpty())
            return nullptr;
        for (const Credential &c : credentials) {
            if (c.id == cid)
                return &c;
        }
        return nullptr;
    };

    auto fromCred = [](const Credential &c, const QString &sourceKind, const QString &sourceLabel) {
        ResolvedCredential r;
        r.sourceKind = sourceKind;
        r.sourceLabel = sourceLabel;
        r.credentialId = c.id;
        r.credentialName = c.name;
        r.credentialKind = c.kind;
        r.username = c.username;
        r.domain = c.domain;
        r.keyFile = c.keyFile;
        r.keyringId = c.id;
        r.hasKeyringPassword = c.hasKeyringPassword;
        return r;
    };

    ResolvedCredential r;
    if (host.protocol == QStringLiteral("web"))
        return r;
    const QString mode = host.credentialMode.toLower();
    if (mode == QStringLiteral("none"))
        return r;

    if (mode == QStringLiteral("custom")) {
        r.sourceKind = QStringLiteral("custom");
        r.username = host.username;
        r.domain = host.domain;
        r.keyFile = host.keyFile;
        r.keyringId = host.id;
        r.hasKeyringPassword = host.hasKeyringPassword;
        r.credentialKind = !host.keyFile.isEmpty() ? QStringLiteral("ssh-key")
            : (host.hasKeyringPassword ? QStringLiteral("password") : QStringLiteral("user"));
        return r;
    }

    if (mode == QStringLiteral("linked")) {
        if (const Credential *c = findCred(host.credentialId))
            return fromCred(*c, QStringLiteral("linked"), c->name);
        r.sourceKind = QStringLiteral("missing");
        r.credentialId = host.credentialId;
        return r;
    }

    // "inherit": walk up group path, then fall back to workspace default.
    QString currentGroup = normalizeGroupPath(host.group);
    while (!currentGroup.isEmpty()) {
        const QString gCredId = groupDefaultCredentialId(currentGroup);
        if (!gCredId.isEmpty()) {
            if (const Credential *c = findCred(gCredId))
                return fromCred(*c, QStringLiteral("group"), currentGroup);
            r.sourceKind = QStringLiteral("missing");
            r.sourceLabel = currentGroup;
            r.credentialId = gCredId;
            return r;
        }
        currentGroup = parentGroupPath(currentGroup);
    }

    if (!meta.defaultCredentialId.isEmpty()) {
        if (const Credential *c = findCred(meta.defaultCredentialId))
            return fromCred(*c, QStringLiteral("workspace"), meta.name);
        r.sourceKind = QStringLiteral("missing");
        r.sourceLabel = meta.name;
        r.credentialId = meta.defaultCredentialId;
    }
    return r;
}

int WorkspaceData::credentialUsageCount(const QString &credId) const {
    if (credId.isEmpty())
        return 0;
    int count = 0;
    if (meta.defaultCredentialId == credId)
        ++count;
    for (const GroupConfig &g : groups) {
        if (g.defaultCredentialId == credId)
            ++count;
    }
    for (const Connection &h : hosts) {
        if (h.protocol != QStringLiteral("web") && h.credentialMode == QStringLiteral("linked") && h.credentialId == credId)
            ++count;
    }
    return count;
}

void removeCredentialReferences(WorkspaceData &ws, const QString &credId) {
    if (credId.isEmpty())
        return;
    if (ws.meta.defaultCredentialId == credId)
        ws.meta.defaultCredentialId.clear();
    for (int i = ws.groups.size() - 1; i >= 0; --i) {
        if (ws.groups[i].defaultCredentialId == credId) {
            ws.groups[i].defaultCredentialId.clear();
            if (ws.groups[i].defaultDeviceType.isEmpty())
                ws.groups.removeAt(i);
        }
    }
}

void mergeGroups(QList<GroupConfig> &dst, const QList<GroupConfig> &src) {
    for (const GroupConfig &incoming : src) {
        const QString norm = normalizeGroupPath(incoming.path);
        if (norm.isEmpty())
            continue;
        bool merged = false;
        for (GroupConfig &existing : dst) {
            if (normalizeGroupPath(existing.path) == norm) {
                existing.path = norm;
                if (existing.defaultCredentialId.isEmpty() && !incoming.defaultCredentialId.isEmpty())
                    existing.defaultCredentialId = incoming.defaultCredentialId;
                if (existing.defaultDeviceType.isEmpty() && !incoming.defaultDeviceType.isEmpty())
                    existing.defaultDeviceType = incoming.defaultDeviceType;
                merged = true;
                break;
            }
        }
        if (!merged)
            dst.append(GroupConfig{norm, incoming.defaultCredentialId, incoming.defaultDeviceType});
    }
}

QString extractProxyJumpFromExtraArgs(const QString &extraArgs) {
    const QStringList tokens = QProcess::splitCommand(extraArgs);
    const QString &argFlags = sshArgFlags();
    static const QRegularExpression optSep(QStringLiteral("[\\s=]"));
    for (qsizetype i = 0; i < tokens.size(); ++i) {
        const QString &tok = tokens.at(i);
        if (tok == QStringLiteral("--"))
            break;
        if (!tok.startsWith(QLatin1Char('-')) || tok == QStringLiteral("-"))
            continue;
        for (qsizetype j = 1; j < tok.size(); ++j) {
            const QChar ch = tok.at(j);
            if (ch == QLatin1Char('J')) {
                const QString jump = (j + 1 < tok.size())
                    ? tok.mid(j + 1)
                    : ((i + 1 < tokens.size()) ? tokens.at(++i) : QString());
                if (!jump.trimmed().isEmpty())
                    return jump.trimmed();
                break;
            }
            if (ch == QLatin1Char('o')) {
                const QString optArg = (j + 1 < tok.size())
                    ? tok.mid(j + 1)
                    : ((i + 1 < tokens.size()) ? tokens.at(++i) : QString());
                const QString trimmedOpt = optArg.trimmed();
                const qsizetype sepIdx = trimmedOpt.indexOf(optSep);
                if (sepIdx > 0) {
                    QString key = trimmedOpt.left(sepIdx).trimmed().toLower();
                    key.remove(QLatin1Char('"'));
                    key.remove(QLatin1Char('\''));
                    if (key == QStringLiteral("proxyjump")) {
                        QString val = trimmedOpt.mid(sepIdx + 1).trimmed();
                        if ((val.startsWith(QLatin1Char('"')) && val.endsWith(QLatin1Char('"')) && val.size() >= 2)
                            || (val.startsWith(QLatin1Char('\'')) && val.endsWith(QLatin1Char('\'')) && val.size() >= 2)) {
                            val = val.mid(1, val.size() - 2).trimmed();
                        }
                        if (!val.isEmpty())
                            return val;
                    }
                }
                break;
            }
            if (argFlags.contains(ch)) {
                if (j + 1 >= tok.size() && i + 1 < tokens.size())
                    ++i;
                break;
            }
        }
    }
    return {};
}

// --- Tools and local paths ---

ToolFinder defaultToolFinder() {
    return [](const QString &name) {
        return QStandardPaths::findExecutable(name);
    };
}

QString expandUserPath(const QString &path) {
    const QString trimmed = path.trimmed();
    if (trimmed == QStringLiteral("~"))
        return QDir::homePath();
    if (trimmed.startsWith(QStringLiteral("~/")))
        return QDir::home().filePath(trimmed.mid(2));
    return trimmed;
}

bool isKeyFileMissingLocal(const QString &keyFile) {
    const QString trimmed = keyFile.trimmed();
    if (trimmed.isEmpty())
        return false;
    return !QFileInfo::exists(expandUserPath(trimmed));
}

// --- Optional Royal TS .rtsz XML importer ---

bool importRtszFile(const QString &path, QList<Connection> *out, ImportStats *stats, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = trConnArg("Could not open %1.", path);
        return false;
    }

    constexpr qint64 kMaxRtszBytes = 32 * 1024 * 1024;
    if (file.size() > kMaxRtszBytes) {
        if (error)
            *error = trConnArg("File is too large: %1", path);
        return false;
    }
    const QByteArray bytes = file.read(kMaxRtszBytes + 1);
    if (bytes.size() > kMaxRtszBytes) {
        if (error)
            *error = trConnArg("File is too large: %1", path);
        return false;
    }
    if (bytes.startsWith("PK\x03\x04") || bytes.startsWith("PK\x05\x06")) {
        if (error) {
            *error = trConn("Encrypted or zipped .rtsz files cannot be imported directly. "
                            "Save a copy from Royal TS without complete-file encryption first.");
        }
        return false;
    }

    struct RawObj {
        QString tag;
        QHash<QString, QString> fields;
    };

    QXmlStreamReader xml(bytes);
    xml.setEntityExpansionLimit(64);
    bool sawRoot = false;
    QList<RawObj> objects;
    QHash<QString, RawObj> byId;
    QString trashId;

    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement())
            continue;
        if (xml.name() == QStringLiteral("RTSZDocument")) {
            sawRoot = true;
            continue;
        }
        if (!sawRoot)
            continue;

        RawObj obj;
        obj.tag = xml.name().toString();
        while (!(xml.readNext() == QXmlStreamReader::EndElement && xml.name() == obj.tag) && !xml.atEnd()) {
            if (xml.isStartElement()) {
                const QString fieldName = xml.name().toString();
                obj.fields.insert(fieldName, xml.readElementText(QXmlStreamReader::SkipChildElements));
            }
        }
        const QString oid = obj.fields.value(QStringLiteral("ID")).trimmed();
        if (!oid.isEmpty())
            byId.insert(oid, obj);
        if (obj.tag == QStringLiteral("RoyalTrash"))
            trashId = oid;
        objects.append(std::move(obj));
    }

    if (xml.hasError() || !sawRoot) {
        if (error)
            *error = trConnArg("Not a valid Royal TS XML document: %1", path);
        return false;
    }

    auto resolveGroup = [&](const QString &parentId, bool *inTrash) -> QString {
        QStringList parts;
        QSet<QString> seen;
        QString pid = parentId.trimmed();
        while (!pid.isEmpty() && byId.contains(pid) && !seen.contains(pid)) {
            seen.insert(pid);
            const RawObj &parent = byId.value(pid);
            if (pid == trashId || parent.tag == QStringLiteral("RoyalTrash")) {
                if (inTrash)
                    *inTrash = true;
                return {};
            }
            if (parent.tag == QStringLiteral("RoyalDocument"))
                break;
            if (parent.tag == QStringLiteral("RoyalFolder")) {
                int dummy = 0;
                const QString folderName = cleanName(parent.fields.value(QStringLiteral("Name")), &dummy);
                if (!folderName.isEmpty())
                    parts.prepend(folderName);
            }
            pid = parent.fields.value(QStringLiteral("ParentID")).trimmed();
        }
        return parts.join(QStringLiteral(" / "));
    };

    ImportStats localStats;
    QList<Connection> imported;

    for (const RawObj &obj : objects) {
        if (obj.tag == QStringLiteral("RoyalCredential")) {
            ++localStats.skippedCredentials;
            continue;
        }

        QString protocol;
        bool fromRoyalVmware = false;
        if (obj.tag == QStringLiteral("RoyalRDSConnection")) {
            protocol = QStringLiteral("rdp");
        } else if (obj.tag == QStringLiteral("RoyalSSHConnection")) {
            protocol = QStringLiteral("ssh");
        } else if (obj.tag == QStringLiteral("RoyalWebConnection")) {
            protocol = QStringLiteral("web");
        } else if (obj.tag == QStringLiteral("RoyalVMwareConnection")) {
            protocol = QStringLiteral("web");
            fromRoyalVmware = true;
        } else {
            continue;
        }

        bool inTrash = false;
        const QString group = resolveGroup(obj.fields.value(QStringLiteral("ParentID")), &inTrash);
        if (inTrash) {
            ++localStats.skippedTrash;
            continue;
        }

        if (!obj.fields.value(QStringLiteral("CredentialPassword")).trimmed().isEmpty()
            || !obj.fields.value(QStringLiteral("CredentialPassphrase")).trimmed().isEmpty()) {
            ++localStats.skippedInlineSecrets;
        }
        if (autoFillHasHardcodedSecret(obj.fields.value(QStringLiteral("AutoFillMapping")))
            || autoFillHasHardcodedSecret(obj.fields.value(QStringLiteral("AutoFillMappingX")))) {
            ++localStats.skippedAutofillSecrets;
        }

        Connection c;
        c.id = Connection::newId();
        c.protocol = protocol;
        c.group = group;
        c.credentialMode = QStringLiteral("inherit");
        c.name = cleanName(obj.fields.value(QStringLiteral("Name")), &localStats.skippedNameSecrets);

        const QString uri = obj.fields.value(QStringLiteral("URI")).trimmed();
        if (uri.isEmpty())
            continue;

        int parsedPort = 0;
        bool hasHttps = false;
        bool hasHttp = false;
        const QString extractedHost = extractHostFromUri(uri, &parsedPort, &hasHttps, &hasHttp);

        auto validPort = [](const QString &raw) -> int {
            bool ok = false;
            const int p = raw.trimmed().toInt(&ok);
            return (ok && p > 0 && p <= 65535) ? p : 0;
        };
        if (fromRoyalVmware) {
            const QString useHttpsStr = obj.fields.value(QStringLiteral("UseHttps")).trimmed();
            c.useTls = useHttpsStr.compare(QStringLiteral("False"), Qt::CaseInsensitive) != 0 && !hasHttp;
            const int svcPort = validPort(obj.fields.value(QStringLiteral("ServicePort")));
            c.port = svcPort > 0 ? svcPort : (parsedPort > 0 ? parsedPort : Connection::defaultPort(QStringLiteral("web"), c.useTls));
            c.host = formatWebUrl(extractedHost, c.useTls, c.port, QStringLiteral("/ui/"));
        } else if (protocol == QStringLiteral("web")) {
            c.host = uri;
            c.useTls = !hasHttp;
            if (hasHttps)
                c.useTls = true;
            c.port = parsedPort > 0 ? parsedPort : Connection::defaultPort(protocol, c.useTls);
        } else if (protocol == QStringLiteral("rdp")) {
            c.host = extractedHost;
            const int rdpPort = validPort(obj.fields.value(QStringLiteral("RDPPort")));
            c.port = rdpPort > 0 ? rdpPort : (parsedPort > 0 ? parsedPort : 3389);
        } else {
            c.host = extractedHost;
            const int sshPort = validPort(obj.fields.value(QStringLiteral("Port")));
            c.port = sshPort > 0 ? sshPort : (parsedPort > 0 ? parsedPort : 22);
        }

        c.ignoreCert = obj.fields.value(QStringLiteral("IgnoreCertificateErrors")).compare(QStringLiteral("True"), Qt::CaseInsensitive) == 0;
        c.favorite = obj.fields.value(QStringLiteral("Favorite")).compare(QStringLiteral("True"), Qt::CaseInsensitive) == 0;
        c.notes = obj.fields.value(QStringLiteral("Description")).trimmed();
        if (c.name.isEmpty())
            c.name = c.probeHost();
        imported.append(c);
    }

    localStats.imported = imported.size();
    if (out)
        *out = imported;
    if (stats)
        *stats = localStats;
    return true;
}

// --- Standard OpenSSH config importer & exporter ---

bool importSshConfigFile(const QString &path, QList<Connection> *out, ImportStats *stats, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error)
            *error = trConnArg("Could not open %1.", path);
        return false;
    }

    QList<Connection> imported;
    Connection current;
    bool inHost = false;
    bool skipHost = false;

    auto flush = [&]() {
        if (!inHost || skipHost)
            return;
        if (current.host.isEmpty())
            current.host = current.name;
        if (!current.probeHost().isEmpty()) {
            if (current.port <= 0)
                current.port = 22;
            current.credentialMode = (!current.username.isEmpty() || !current.keyFile.isEmpty())
                ? QStringLiteral("custom")
                : QStringLiteral("inherit");
            imported.append(current);
        }
    };

    while (!file.atEnd()) {
        QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        static const QRegularExpression sep(QStringLiteral("[\\s=]+"));
        const qsizetype firstSep = line.indexOf(sep);
        if (firstSep < 0)
            continue;
        const QString key = line.left(firstSep).toLower();
        QString value = line.mid(firstSep).trimmed();
        if (value.startsWith(QLatin1Char('=')))
            value = value.mid(1).trimmed();

        static const QRegularExpression wsSplit(QStringLiteral("\\s+"));
        auto unquoteValue = [](const QString &raw) -> QString {
            const QString t = raw.trimmed();
            if (t.size() >= 2
                && ((t.startsWith(QLatin1Char('"')) && t.endsWith(QLatin1Char('"')))
                    || (t.startsWith(QLatin1Char('\'')) && t.endsWith(QLatin1Char('\''))))) {
                return t.mid(1, t.size() - 2);
            }
            return t;
        };

        if (key == QStringLiteral("host")) {
            flush();
            const QStringList aliases = value.split(wsSplit, Qt::SkipEmptyParts);
            const QString alias = unquoteValue(aliases.value(0));
            inHost = true;
            skipHost = alias.isEmpty() || alias.startsWith(QLatin1Char('!'))
                || alias.contains(QLatin1Char('*')) || alias.contains(QLatin1Char('?'));
            current = Connection{};
            current.id = Connection::newId();
            current.name = alias;
            current.protocol = QStringLiteral("ssh");
            current.group = QStringLiteral("OpenSSH");
            current.port = 22;
        } else if (key == QStringLiteral("match")) {
            flush();
            inHost = false;
            skipHost = true;
        } else if (inHost && !skipHost) {
            const QString unquoted = unquoteValue(value);
            if (key == QStringLiteral("hostname")) {
                current.host = unquoted;
            } else if (key == QStringLiteral("user")) {
                current.username = unquoted;
            } else if (key == QStringLiteral("port")) {
                const int p = unquoted.toInt();
                if (p > 0 && p <= 65535)
                    current.port = p;
            } else if (key == QStringLiteral("identityfile")) {
                current.keyFile = unquoted;
            } else if (key == QStringLiteral("proxyjump")) {
                const QString arg = QStringLiteral("-J %1").arg(shellQuoteArg(unquoted));
                current.extraArgs = current.extraArgs.isEmpty() ? arg : (current.extraArgs + QLatin1Char(' ') + arg);
            }
        }
    }
    flush();

    if (out)
        *out = imported;
    if (stats) {
        *stats = ImportStats{};
        stats->imported = imported.size();
    }
    return true;
}

bool exportSshConfigFile(const QString &path, const WorkspaceData &ws, QString *error) {
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath())) {
        if (error)
            *error = trConnArg("Could not create folder %1.", info.absolutePath());
        return false;
    }

    auto cleanSshLine = [](const QString &value) {
        QString out = value;
        out.remove(QLatin1Char('\r'));
        out.remove(QLatin1Char('\n'));
        return out.trimmed();
    };
    auto quoteSshConfigValue = [&](const QString &value) {
        const QString clean = cleanSshLine(value);
        for (const QChar ch : clean) {
            if (ch.isSpace() || ch == QLatin1Char('"')) {
                QString escaped = clean;
                escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
                return QLatin1Char('"') + escaped + QLatin1Char('"');
            }
        }
        return clean;
    };
    auto slugifyAlias = [&](const QString &raw) {
        QString s = cleanSshLine(raw).toLower();
        static const QRegularExpression nonSlug(QStringLiteral("[^a-z0-9._-]+"));
        s.replace(nonSlug, QStringLiteral("-"));
        static const QRegularExpression trimDash(QStringLiteral("^-+|-+$"));
        s.remove(trimDash);
        return s;
    };

    QStringList lines;
    lines << QStringLiteral("# Exported by Uplink — workspace: %1").arg(cleanSshLine(ws.meta.name));
    lines << QString();

    QSet<QString> usedAliases;
    for (const Connection &h : ws.hosts) {
        if (h.protocol != QStringLiteral("ssh"))
            continue;
        const ResolvedCredential resolved = ws.resolveCredential(h);
        const QString pHost = cleanSshLine(h.probeHost());
        QString baseAlias = slugifyAlias(h.name);
        if (baseAlias.isEmpty())
            baseAlias = slugifyAlias(pHost);
        if (baseAlias.isEmpty())
            baseAlias = QStringLiteral("host");
        QString alias = baseAlias;
        int suffix = 2;
        while (usedAliases.contains(alias))
            alias = QStringLiteral("%1-%2").arg(baseAlias).arg(suffix++);
        usedAliases.insert(alias);

        lines << QStringLiteral("Host %1").arg(alias);
        lines << QStringLiteral("    HostName %1").arg(pHost);
        if (h.effectivePort() != 22)
            lines << QStringLiteral("    Port %1").arg(h.effectivePort());
        if (!resolved.username.isEmpty())
            lines << QStringLiteral("    User %1").arg(quoteSshConfigValue(resolved.username));
        if (!resolved.keyFile.isEmpty())
            lines << QStringLiteral("    IdentityFile %1").arg(quoteSshConfigValue(resolved.keyFile));
        const QString proxyJump = cleanSshLine(extractProxyJumpFromExtraArgs(h.extraArgs));
        if (!proxyJump.isEmpty())
            lines << QStringLiteral("    ProxyJump %1").arg(quoteSshConfigValue(proxyJump));
        lines << QString();
    }

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = trConnArg("Could not write %1.", path);
        return false;
    }
    if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        if (error)
            *error = trConnArg("Could not save %1.", path);
        return false;
    }
    const QByteArray bytes = lines.join(QLatin1Char('\n')).toUtf8();
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (error)
            *error = trConnArg("Could not save %1.", path);
        return false;
    }
    return true;
}

bool importWorkspaceOrConnections(const QString &path, const QString &formatHint,
                                  WorkspaceData *out, ImportStats *stats, QString *error) {
    QString fmt = formatHint.toLower();
    if (fmt.isEmpty() || fmt == QStringLiteral("auto")) {
        if (path.endsWith(QStringLiteral(".rtsz"), Qt::CaseInsensitive))
            fmt = QStringLiteral("rtsz");
        else if (path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
            fmt = QStringLiteral("json");
        else
            fmt = QStringLiteral("ssh");
    }

    WorkspaceData result;
    ImportStats localStats;

    if (fmt == QStringLiteral("rtsz")) {
        if (!importRtszFile(path, &result.hosts, &localStats, error))
            return false;
    } else if (fmt == QStringLiteral("ssh")) {
        if (!importSshConfigFile(path, &result.hosts, &localStats, error))
            return false;
    } else {
        if (!loadWorkspaceFile(path, &result, error))
            return false;
        if (result.contentHash.isEmpty()) {
            if (error)
                *error = trConnArg("Workspace file not found: %1", path);
            return false;
        }
        // Re-key imported IDs while preserving internal credential/group links.
        QHash<QString, QString> credMap;
        for (Credential &c : result.credentials) {
            const QString oldId = c.id;
            c.id = Credential::newId();
            c.hasKeyringPassword = false;
            credMap.insert(oldId, c.id);
        }
        result.meta.defaultCredentialId = credMap.value(result.meta.defaultCredentialId);
        for (GroupConfig &g : result.groups)
            g.defaultCredentialId = credMap.value(g.defaultCredentialId);
        for (Connection &h : result.hosts) {
            h.id = Connection::newId();
            h.hasKeyringPassword = false;
            if (!h.credentialId.isEmpty())
                h.credentialId = credMap.value(h.credentialId);
        }
        localStats.imported = result.hosts.size();
        localStats.importedCredentials = result.credentials.size();
    }

    if (out)
        *out = result;
    if (stats)
        *stats = localStats;
    return true;
}

void mergeImportedWorkspace(WorkspaceData &destination, WorkspaceData imported) {
    auto effectiveGroupDefault = [](const WorkspaceData &ws, const QString &groupPath) -> QString {
        QString cur = normalizeGroupPath(groupPath);
        while (!cur.isEmpty()) {
            const QString id = ws.groupDefaultCredentialId(cur);
            if (!id.isEmpty())
                return id;
            cur = parentGroupPath(cur);
        }
        return {};
    };
    for (Connection &host : imported.hosts) {
        const ResolvedCredential credential = imported.resolveCredential(host);
        if (credential.sourceKind == QStringLiteral("workspace")) {
            // An inventory merged into another workspace cannot keep its own default.
            host.credentialMode = QStringLiteral("linked");
            host.credentialId = credential.credentialId;
        } else if (credential.sourceKind == QStringLiteral("group")) {
            const QString dstDefault = effectiveGroupDefault(destination, host.group);
            if (!dstDefault.isEmpty() && dstDefault != credential.credentialId) {
                host.credentialMode = QStringLiteral("linked");
                host.credentialId = credential.credentialId;
            }
        }
    }
    destination.credentials.append(imported.credentials);
    mergeGroups(destination.groups, imported.groups);
    destination.hosts.append(imported.hosts);
}

// --- Command builder & launcher ---

LaunchCommand buildLaunchCommand(const Connection &connection,
                                 const ResolvedCredential &resolved,
                                 bool hasPassword,
                                 const ToolFinder &findTool) {
    LaunchCommand cmd;
    const QString proto = connection.protocol.toLower();
    const QString targetHost = connection.probeHost();
    if (targetHost.isEmpty()) {
        cmd.error = trConn("Connection host is empty.");
        return cmd;
    }

    if (proto == QStringLiteral("web")) {
        const QString rawHost = connection.host.trimmed();
        if (rawHost.startsWith(QLatin1Char('-'))
            || (rawHost.contains(QStringLiteral("://"))
                && !rawHost.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)
                && !rawHost.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive))) {
            cmd.error = trConn("Only http:// and https:// URLs are supported.");
            return cmd;
        }
        const QString url = connection.targetUrl();
        const QUrl parsed(url);
        const QString scheme = parsed.scheme().toLower();
        if (!parsed.isValid() || (scheme != QStringLiteral("http") && scheme != QStringLiteral("https"))
            || parsed.host().isEmpty()) {
            cmd.error = trConn("Invalid web URL.");
            return cmd;
        }
        auto appendInsecureChromiumArgs = [](QStringList &args, QString *errorOut) -> bool {
            const QString cacheRoot = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
            if (cacheRoot.isEmpty()) {
                if (errorOut)
                    *errorOut = trConn("Could not determine cache directory for isolated browser profile.");
                return false;
            }
            const QString uplinkDir = QDir(cacheRoot).filePath(QStringLiteral("uplink"));
            const QString profileDir = QDir(uplinkDir).filePath(QStringLiteral("webapp-insecure"));
            if (QFileInfo(uplinkDir).isSymLink() || QFileInfo(profileDir).isSymLink()) {
                if (errorOut)
                    *errorOut = trConn("Refusing to use symlinked browser profile directory.");
                return false;
            }
            if (!QDir().mkpath(profileDir)) {
                if (errorOut)
                    *errorOut = trConn("Could not create isolated browser profile directory.");
                return false;
            }
            if (!QFile::setPermissions(profileDir,
                                       QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)) {
                if (errorOut)
                    *errorOut = trConn("Could not secure isolated browser profile directory.");
                return false;
            }
            // Dedicated profile skips browser handoff so Chromium honours --ignore-certificate-errors
            // even while the main browser is already running, without weakening normal browsing.
            args << QStringLiteral("--ignore-certificate-errors")
                 << QStringLiteral("--user-data-dir=%1").arg(profileDir)
                 << QStringLiteral("--no-first-run")
                 << QStringLiteral("--no-default-browser-check")
                 << QStringLiteral("--test-type");
            return true;
        };
        if (const QString webapp = findTool(QStringLiteral("omarchy-launch-webapp")); !webapp.isEmpty()) {
            cmd.program = webapp;
            cmd.args = {url};
            if (connection.ignoreCert && !appendInsecureChromiumArgs(cmd.args, &cmd.error)) {
                cmd.program.clear();
                return cmd;
            }
            return cmd;
        }
        if (connection.ignoreCert) {
            for (const QString &candidate : {QStringLiteral("chromium"), QStringLiteral("google-chrome"), QStringLiteral("brave")}) {
                if (const QString bin = findTool(candidate); !bin.isEmpty()) {
                    cmd.program = bin;
                    cmd.args = {QStringLiteral("--app=%1").arg(url)};
                    if (!appendInsecureChromiumArgs(cmd.args, &cmd.error)) {
                        cmd.program.clear();
                        return cmd;
                    }
                    return cmd;
                }
            }
        }
        if (const QString browser = findTool(QStringLiteral("omarchy-launch-browser")); !browser.isEmpty()) {
            cmd.program = browser;
            cmd.args = {url};
            return cmd;
        }
        if (const QString xdg = findTool(QStringLiteral("xdg-open")); !xdg.isEmpty()) {
            cmd.program = xdg;
            cmd.args = {url};
            return cmd;
        }
        cmd.error = trConn("No browser launcher found (install Chromium or xdg-utils).");
        return cmd;
    }

    if (proto == QStringLiteral("ssh")) {
        const QString ssh = findTool(QStringLiteral("ssh"));
        if (ssh.isEmpty()) {
            cmd.error = trConn("ssh is not installed.");
            return cmd;
        }
        if (targetHost.startsWith(QLatin1Char('-')) || targetHost.contains(QLatin1Char('\n')) || targetHost.contains(QLatin1Char('\r'))) {
            cmd.error = trConn("Invalid SSH host.");
            return cmd;
        }
        auto hasInvalidUserChar = [](const QString &u) {
            for (const QChar ch : u) {
                if (ch.isSpace() || ch.unicode() < 0x20 || ch == QLatin1Char('@'))
                    return true;
            }
            return false;
        };
        if (resolved.username.startsWith(QLatin1Char('-')) || hasInvalidUserChar(resolved.username)) {
            cmd.error = trConn("Invalid SSH username.");
            return cmd;
        }
        QStringList sshArgs;
        sshArgs << ssh;
        const int p = connection.effectivePort();
        if (p != 22)
            sshArgs << QStringLiteral("-p") << QString::number(p);
        if (!resolved.keyFile.isEmpty())
            sshArgs << QStringLiteral("-i") << resolved.keyFile;
        if (!connection.extraArgs.isEmpty()) {
            const QStringList extraTokens = QProcess::splitCommand(connection.extraArgs);
            static const QStringList kBlockedOptions{
                QStringLiteral("proxycommand"),
                QStringLiteral("localcommand"),
                QStringLiteral("permitlocalcommand"),
                QStringLiteral("knownhostscommand"),
                QStringLiteral("remotecommand"),
                QStringLiteral("include"),
                QStringLiteral("match"),
                QStringLiteral("pkcs11provider"),
                QStringLiteral("securitykeyprovider"),
            };
            auto isBlockedOption = [&](const QString &rawOpt) -> QString {
                static const QRegularExpression sepRe(QStringLiteral("[\\s=]"));
                const QString rawKey = rawOpt.trimmed().section(sepRe, 0, 0);
                QString key = rawKey.toLower();
                for (const QChar ch : rawKey) {
                    if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')
                        || ch == QLatin1Char('\\') || ch.unicode() < 0x20) {
                        return rawKey;
                    }
                }
                for (const QString &blocked : kBlockedOptions) {
                    if (key == blocked)
                        return blocked;
                }
                return {};
            };
            const QString &kArgFlags = sshArgFlags();
            for (qsizetype i = 0; i < extraTokens.size(); ++i) {
                const QString &tok = extraTokens.at(i);
                if (tok == QStringLiteral("--")) {
                    cmd.error = trConnArg("Blocked unsafe SSH option: %1", tok);
                    return cmd;
                }
                if (!tok.startsWith(QLatin1Char('-')) || tok == QStringLiteral("-")) {
                    cmd.error = trConnArg("Blocked unsafe SSH option: %1", tok);
                    return cmd;
                }
                for (qsizetype j = 1; j < tok.size(); ++j) {
                    const QChar ch = tok.at(j);
                    if (ch == QLatin1Char('F') || ch == QLatin1Char('I')) {
                        cmd.error = trConnArg("Blocked unsafe SSH option: %1", tok);
                        return cmd;
                    }
                    if (ch == QLatin1Char('o')) {
                        const QString optArg = (j + 1 < tok.size())
                            ? tok.mid(j + 1)
                            : ((i + 1 < extraTokens.size()) ? extraTokens.at(++i) : QString());
                        if (const QString hit = isBlockedOption(optArg); !hit.isEmpty()) {
                            cmd.error = trConnArg("Blocked unsafe SSH option: %1", hit);
                            return cmd;
                        }
                        break;
                    }
                    if (kArgFlags.contains(ch)) {
                        if (j + 1 >= tok.size() && i + 1 < extraTokens.size())
                            ++i;
                        break;
                    }
                }
            }
            sshArgs << extraTokens;
        }
        // Terminate option parsing before the destination so host/user values cannot inject flags.
        sshArgs << QStringLiteral("--")
                << (resolved.username.isEmpty()
                        ? targetHost
                        : QStringLiteral("%1@%2").arg(resolved.username, targetHost));

        const QString appId = QStringLiteral("org.omarchy.uplink.ssh");
        const QString title = connection.name.isEmpty() ? targetHost : connection.name;
        // Keep the terminal open when ssh exits non-zero so auth/network errors stay readable.
        const QStringList keepOpenArgs{
            QStringLiteral("sh"),
            QStringLiteral("-c"),
            QStringLiteral("status=0; \"$@\" || status=$?; if [ \"$status\" -ne 0 ]; then printf '\\n[uplink] ssh exited with status %s — press Enter to close ' \"$status\"; IFS= read -r _ || true; fi; exit \"$status\""),
            QStringLiteral("_"),
        };
        QStringList wrappedArgs = keepOpenArgs;
        wrappedArgs.append(sshArgs);

        if (const QString tui = findTool(QStringLiteral("omarchy-launch-tui")); !tui.isEmpty()) {
            cmd.program = tui;
            cmd.args = {QStringLiteral("--app-id=%1").arg(appId), QStringLiteral("--title=%1").arg(title)};
            cmd.args.append(wrappedArgs);
            return cmd;
        }
        if (const QString term = findTool(QStringLiteral("xdg-terminal-exec")); !term.isEmpty()) {
            cmd.program = term;
            cmd.args = {QStringLiteral("-e")};
            cmd.args.append(wrappedArgs);
            return cmd;
        }
        if (const QString foot = findTool(QStringLiteral("foot")); !foot.isEmpty()) {
            cmd.program = foot;
            cmd.args = {QStringLiteral("--app-id=%1").arg(appId), QStringLiteral("-T"), title};
            cmd.args.append(wrappedArgs);
            return cmd;
        }
        cmd.error = trConn("No terminal launcher found (install foot or xdg-terminal-exec).");
        return cmd;
    }

    if (proto == QStringLiteral("rdp")) {
        cmd.program = QStringLiteral("uplink-internal-rdp");
        cmd.args = {formatHostPort(targetHost, connection.effectivePort())};
        if (!resolved.username.isEmpty())
            cmd.args << QStringLiteral("/u:%1").arg(resolved.username);
        if (!resolved.domain.isEmpty())
            cmd.args << QStringLiteral("/d:%1").arg(resolved.domain);
        cmd.args << (connection.ignoreCert ? QStringLiteral("/cert:ignore") : QStringLiteral("/cert:tofu"));
        if (connection.dynamicRes)
            cmd.args << QStringLiteral("+dynamic-resolution");
        if (connection.fullscreen)
            cmd.args << QStringLiteral("/f");
        if (connection.audio)
            cmd.args << QStringLiteral("/sound");
        cmd.needsStdinPassword = hasPassword;
        return cmd;
    }

    if (proto == QStringLiteral("vnc")) {
        cmd.program = QStringLiteral("uplink-internal-vnc");
        cmd.args = {formatHostPort(targetHost, connection.effectivePort())};
        return cmd;
    }

    cmd.error = trConnArg("Unsupported protocol: %1", connection.protocol);
    return cmd;
}

bool launchDetachedWithStdin(const QString &program, const QStringList &args,
                             const QByteArray &stdinData, QString *error) {
#ifdef Q_OS_UNIX
    int pipeFds[2];
    if (pipe2(pipeFds, O_CLOEXEC) != 0) {
        if (error)
            *error = trConn("Could not open pipe for credentials.");
        return false;
    }
    int statusFds[2];
    if (pipe2(statusFds, O_CLOEXEC) != 0) {
        close(pipeFds[0]);
        close(pipeFds[1]);
        if (error)
            *error = trConn("Could not open pipe for credentials.");
        return false;
    }

    QList<QByteArray> utf8Args;
    utf8Args.reserve(args.size() + 1);
    utf8Args.append(program.toLocal8Bit());
    for (const QString &arg : args)
        utf8Args.append(arg.toLocal8Bit());
    QList<char *> argv;
    argv.reserve(utf8Args.size() + 1);
    for (QByteArray &ba : utf8Args)
        argv.append(ba.data());
    argv.append(nullptr);

    const pid_t pid = fork();
    if (pid < 0) {
        close(pipeFds[0]);
        close(pipeFds[1]);
        close(statusFds[0]);
        close(statusFds[1]);
        if (error)
            *error = trConn("Could not start remote client.");
        return false;
    }
    if (pid == 0) {
        close(pipeFds[1]);
        close(statusFds[0]);
        auto reportChildErr = [&](int errCode) {
            const ssize_t ignored = write(statusFds[1], &errCode, sizeof(errCode));
            (void)ignored;
            close(statusFds[1]);
            _exit(127);
        };
        setsid();
        const pid_t childPid = fork();
        if (childPid < 0)
            reportChildErr(errno);
        if (childPid > 0) {
            close(statusFds[1]);
            _exit(0);
        }

        if (dup2(pipeFds[0], STDIN_FILENO) < 0)
            reportChildErr(errno);
        if (pipeFds[0] != STDIN_FILENO)
            close(pipeFds[0]);
        const int devnull = open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull != STDOUT_FILENO && devnull != STDERR_FILENO)
                close(devnull);
        }
        execvp(argv[0], argv.data());
        reportChildErr(errno);
    }

    close(pipeFds[0]);
    close(statusFds[1]);

    // Check grandchild launch status before streaming stdin.
    int childErrno = 0;
    ssize_t stRead = 0;
    do {
        stRead = read(statusFds[0], &childErrno, sizeof(childErrno));
    } while (stRead < 0 && errno == EINTR);
    close(statusFds[0]);

    bool writeOk = (stRead == 0);
    if (writeOk && !stdinData.isEmpty()) {
        // Block SIGPIPE only on this thread (never mutate process-global signal handler).
        sigset_t sigpipeSet;
        sigset_t oldSet;
        sigemptyset(&sigpipeSet);
        sigaddset(&sigpipeSet, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &sigpipeSet, &oldSet);

        const int origFlags = fcntl(pipeFds[1], F_GETFL, 0);
        if (origFlags >= 0)
            fcntl(pipeFds[1], F_SETFL, origFlags | O_NONBLOCK);

        const char *ptr = stdinData.constData();
        ssize_t remaining = stdinData.size();
        bool gotEpipe = false;
        while (remaining > 0) {
            struct pollfd pfd{};
            pfd.fd = pipeFds[1];
            pfd.events = POLLOUT;
            const int pr = poll(&pfd, 1, 5000);
            if (pr < 0) {
                if (errno == EINTR)
                    continue;
                writeOk = false;
                break;
            }
            if (pr == 0) {
                writeOk = false;
                break;
            }
            const ssize_t written = write(pipeFds[1], ptr, static_cast<size_t>(remaining));
            if (written < 0) {
                if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                    continue;
                if (errno == EPIPE)
                    gotEpipe = true;
                writeOk = false;
                break;
            }
            ptr += written;
            remaining -= written;
        }
        if (gotEpipe) {
            struct timespec zero{0, 0};
            sigtimedwait(&sigpipeSet, nullptr, &zero);
        }
        pthread_sigmask(SIG_SETMASK, &oldSet, nullptr);
    }

    close(pipeFds[1]);
    int status = 0;
    pid_t waited = -1;
    do {
        waited = waitpid(pid, &status, 0);
    } while (waited < 0 && errno == EINTR);

    const bool parentOk = (waited == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    if (!parentOk || stRead != 0 || !writeOk) {
        if (error)
            *error = trConn("Could not start remote client.");
        return false;
    }
    return true;
#else
    Q_UNUSED(program);
    Q_UNUSED(args);
    Q_UNUSED(stdinData);
    if (error)
        *error = trConn("Passing credentials over stdin is unsupported on this platform.");
    return false;
#endif
}

QList<WorkspaceData> demoWorkspaces() {
    WorkspaceData prod;
    prod.meta = {QStringLiteral("ws-prod"), QStringLiteral("Production"), QStringLiteral("blue"), QString(), QStringLiteral("Core cloud & office hosts")};
    Credential sshDeploy{QStringLiteral("cred-deploy"), QStringLiteral("Deploy SSH Key"), QStringLiteral("ssh-key"),
                         QStringLiteral("deploy"), {}, QStringLiteral("~/.ssh/id_ed25519"), false,
                         QStringLiteral("Standard deployment key for Linux nodes.")};
    Credential corpAdmin{QStringLiteral("cred-corp"), QStringLiteral("CORP Admin"), QStringLiteral("password"),
                         QStringLiteral("admin"), QStringLiteral("CORP"), {}, true,
                         QStringLiteral("Domain administrator account stored in system keyring.")};
    Credential pveRoot{QStringLiteral("cred-pve"), QStringLiteral("Hypervisor Root"), QStringLiteral("user"),
                       QStringLiteral("root@pam"), {}, {}, false,
                       QStringLiteral("Proxmox / ESXi console identity.")};
    prod.credentials = {sshDeploy, corpAdmin, pveRoot};
    prod.groups = {
        {QStringLiteral("Cloud / Production"), sshDeploy.id, QStringLiteral("cloud")},
        {QStringLiteral("Office / Servers"), corpAdmin.id, QStringLiteral("server")},
        {QStringLiteral("Lab / Hypervisors"), pveRoot.id, QStringLiteral("hypervisor")},
    };

    auto makeHost = [](const QString &id, const QString &name, const QString &proto, const QString &group,
                       const QString &host, int port, const QString &credMode, const QString &credId,
                       bool fav, const QString &notes, const QString &lastConnected,
                       bool ignoreCert = false, bool useTls = true) {
        Connection c;
        c.id = id;
        c.name = name;
        c.protocol = proto;
        c.group = group;
        c.host = host;
        c.port = port;
        c.credentialMode = credMode;
        c.credentialId = credId;
        c.favorite = fav;
        c.notes = notes;
        c.lastConnected = lastConnected;
        c.ignoreCert = ignoreCert;
        c.useTls = useTls;
        return c;
    };

    prod.hosts = {
        makeHost(QStringLiteral("h1"), QStringLiteral("prod-app-01"), QStringLiteral("ssh"), QStringLiteral("Cloud / Production"),
                 QStringLiteral("10.10.20.11"), 22, QStringLiteral("inherit"), {}, true,
                 QStringLiteral("Primary API node behind Caddy reverse proxy."),
                 QStringLiteral("2026-12-25T16:40:00Z")),
        makeHost(QStringLiteral("h2"), QStringLiteral("prod-db-01"), QStringLiteral("ssh"), QStringLiteral("Cloud / Production"),
                 QStringLiteral("10.10.20.21"), 2222, QStringLiteral("inherit"), {}, false,
                 QStringLiteral("PostgreSQL 17 primary cluster node."),
                 QStringLiteral("2026-12-24T11:15:00Z")),
        makeHost(QStringLiteral("h3"), QStringLiteral("win-erp-01"), QStringLiteral("rdp"), QStringLiteral("Office / Servers"),
                 QStringLiteral("erp.internal.example"), 3389, QStringLiteral("inherit"), {}, true,
                 QStringLiteral("Windows Server 2025 ERP host with dynamic resolution."),
                 QStringLiteral("2026-12-25T09:12:00Z")),
        makeHost(QStringLiteral("h4"), QStringLiteral("win-build-02"), QStringLiteral("rdp"), QStringLiteral("Office / Servers"),
                 QStringLiteral("192.168.10.42"), 3389, QStringLiteral("inherit"), {}, false,
                 QStringLiteral("CI Windows runner for desktop packaging."), {}, true),
        makeHost(QStringLiteral("h5"), QStringLiteral("Proxmox Cluster"), QStringLiteral("web"), QStringLiteral("Lab / Hypervisors"),
                 QStringLiteral("https://pve.lab.example:8006"), 8006, QStringLiteral("none"), {}, true,
                 QStringLiteral("Main virtualization cluster web console."),
                 QStringLiteral("2026-12-25T14:05:00Z")),
        makeHost(QStringLiteral("h6"), QStringLiteral("ESXi Host 01"), QStringLiteral("web"), QStringLiteral("Lab / Hypervisors"),
                 QStringLiteral("https://192.168.10.201/ui/"), 443, QStringLiteral("none"), {}, false,
                 QStringLiteral("Dedicated ESXi host console."), {}, true),
        makeHost(QStringLiteral("h7"), QStringLiteral("Portainer"), QStringLiteral("web"), QStringLiteral("Cloud / Production"),
                 QStringLiteral("https://docker.internal.example:9443"), 9443, QStringLiteral("none"), {}, false,
                 QStringLiteral("Container stack manager."),
                 QStringLiteral("2026-12-22T18:30:00Z")),
        makeHost(QStringLiteral("h8"), QStringLiteral("rack-kvm-01"), QStringLiteral("vnc"), QStringLiteral("Lab / Hypervisors"),
                 QStringLiteral("192.168.10.15"), 5900, QStringLiteral("none"), {}, false,
                 QStringLiteral("IP-KVM console for bare-metal maintenance."), {}),
        makeHost(QStringLiteral("h9"), QStringLiteral("core-switch-01"), QStringLiteral("web"), QStringLiteral("Office / Network"),
                 QStringLiteral("http://192.168.10.254"), 80, QStringLiteral("none"), {}, false,
                 QStringLiteral("Legacy switch management UI (HTTP only)."), {}, false, false),
    };

    WorkspaceData homelab;
    homelab.meta = {QStringLiteral("ws-home"), QStringLiteral("Homelab"), QStringLiteral("green"), QString(), QStringLiteral("Personal NAS, router, and sandbox VMs")};
    Credential homeSsh{QStringLiteral("cred-home-ssh"), QStringLiteral("Home SSH"), QStringLiteral("ssh-key"),
                       QStringLiteral("pi"), {}, QStringLiteral("~/.ssh/id_ed25519"), false, {}};
    homelab.credentials = {homeSsh};
    homelab.meta.defaultCredentialId = homeSsh.id;
    homelab.hosts = {
        makeHost(QStringLiteral("hl1"), QStringLiteral("nas-home"), QStringLiteral("web"), QStringLiteral("Storage"),
                 QStringLiteral("https://nas.home.arpa"), 443, QStringLiteral("none"), {}, true,
                 QStringLiteral("Backup NAS web interface."), QStringLiteral("2026-12-25T10:00:00Z")),
        makeHost(QStringLiteral("hl2"), QStringLiteral("pi-dns"), QStringLiteral("ssh"), QStringLiteral("Network"),
                 QStringLiteral("192.168.1.2"), 22, QStringLiteral("inherit"), {}, false,
                 QStringLiteral("Local DNS resolver."), {}),
    };

    WorkspaceData client;
    client.meta = {QStringLiteral("ws-client"), QStringLiteral("Northwind Client"), QStringLiteral("orange"), QString(), QStringLiteral("Isolated customer site access")};
    client.hosts = {
        makeHost(QStringLiteral("cl1"), QStringLiteral("nw-bastion"), QStringLiteral("ssh"), QStringLiteral("Edge"),
                 QStringLiteral("bastion.northwind.example"), 22, QStringLiteral("none"), {}, true,
                 QStringLiteral("VPN jump host."), {}),
    };

    return {prod, homelab, client};
}
