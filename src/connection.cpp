#include "connection.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>
#include <QXmlStreamReader>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>
#endif

namespace {

QString cleanName(const QString &raw, int *nameSecretsSkipped) {
    QString trimmed = raw.trimmed();
    // Royal TS users occasionally paste passwords after a '|' delimiter in object names.
    const qsizetype pipePos = trimmed.indexOf(QLatin1Char('|'));
    if (pipePos > 0) {
        const QString tail = trimmed.mid(pipePos + 1).trimmed();
        if (!tail.isEmpty()) {
            trimmed = trimmed.left(pipePos).trimmed();
            // Drop trailing inline email/user left right before the secret.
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

QString extractHostFromUri(const QString &uri, int *parsedPort, bool *hasHttps, bool *hasHttp) {
    const QString trimmed = uri.trimmed();
    if (trimmed.isEmpty())
        return {};

    if (trimmed.contains(QStringLiteral("://"))) {
        const QUrl url(trimmed);
        if (url.isValid() && !url.host().isEmpty()) {
            if (parsedPort && url.port() > 0)
                *parsedPort = url.port();
            if (hasHttps)
                *hasHttps = url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0;
            if (hasHttp)
                *hasHttp = url.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0;
            return url.host();
        }
    }

    // Handle bare host:port (avoid splitting IPv6 literals without brackets).
    const qsizetype colon = trimmed.lastIndexOf(QLatin1Char(':'));
    if (colon > 0 && trimmed.indexOf(QLatin1Char(':')) == colon) {
        bool ok = false;
        const int p = trimmed.mid(colon + 1).toInt(&ok);
        if (ok && p > 0 && p <= 65535) {
            if (parsedPort)
                *parsedPort = p;
            return trimmed.left(colon);
        }
    }
    return trimmed;
}

bool autoFillHasHardcodedSecret(const QString &raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || trimmed == QStringLiteral("{}"))
        return false;

    static const QRegularExpression rvRe(QStringLiteral("\"ReplacementValue\":\"([^\"]+)\""));
    for (auto it = rvRe.globalMatch(trimmed); it.hasNext();) {
        const QString val = it.next().captured(1);
        if (!(val.startsWith(QLatin1Char('$')) && val.endsWith(QLatin1Char('$'))))
            return true;
    }
    if (trimmed.contains(QStringLiteral("credentials."), Qt::CaseInsensitive))
        return true;
    return false;
}

QString trConn(const char *text) {
    return QCoreApplication::translate("Connection", text);
}

QString trConnArg(const char *text, const QString &arg) {
    return QCoreApplication::translate("Connection", text).arg(arg);
}

} // namespace

QStringList Connection::protocols() {
    return {
        QStringLiteral("ssh"),
        QStringLiteral("rdp"),
        QStringLiteral("vnc"),
        QStringLiteral("web"),
        QStringLiteral("vmware"),
    };
}

bool Connection::isValidProtocol(const QString &protocol) {
    return protocols().contains(protocol.toLower());
}

int Connection::defaultPort(const QString &protocol, bool useTls) {
    const QString p = protocol.toLower();
    if (p == QStringLiteral("ssh"))
        return 22;
    if (p == QStringLiteral("rdp"))
        return 3389;
    if (p == QStringLiteral("vnc"))
        return 5900;
    if (p == QStringLiteral("vmware"))
        return 443;
    if (p == QStringLiteral("web"))
        return useTls ? 443 : 80;
    return 0;
}

QString Connection::newId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QJsonObject Connection::toJson() const {
    // Secrets are never serialized to disk; only the keyring flag is kept.
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), id.isEmpty() ? newId() : id);
    obj.insert(QStringLiteral("name"), name);
    obj.insert(QStringLiteral("protocol"), protocol.toLower());
    obj.insert(QStringLiteral("group"), group);
    obj.insert(QStringLiteral("host"), host);
    obj.insert(QStringLiteral("port"), effectivePort());
    obj.insert(QStringLiteral("username"), username);
    obj.insert(QStringLiteral("domain"), domain);
    obj.insert(QStringLiteral("keyFile"), keyFile);
    obj.insert(QStringLiteral("extraArgs"), extraArgs);
    obj.insert(QStringLiteral("useTls"), useTls);
    obj.insert(QStringLiteral("ignoreCert"), ignoreCert);
    obj.insert(QStringLiteral("fullscreen"), fullscreen);
    obj.insert(QStringLiteral("audio"), audio);
    obj.insert(QStringLiteral("dynamicRes"), dynamicRes);
    obj.insert(QStringLiteral("favorite"), favorite);
    obj.insert(QStringLiteral("hasKeyringPassword"), hasKeyringPassword);
    obj.insert(QStringLiteral("notes"), notes);
    obj.insert(QStringLiteral("lastConnected"), lastConnected);
    return obj;
}

Connection Connection::fromJson(const QJsonObject &obj) {
    Connection c;
    c.id = obj.value(QStringLiteral("id")).toString();
    if (c.id.isEmpty())
        c.id = newId();
    c.name = obj.value(QStringLiteral("name")).toString().trimmed();
    const QString proto = obj.value(QStringLiteral("protocol")).toString().toLower();
    c.protocol = isValidProtocol(proto) ? proto : QStringLiteral("ssh");
    c.group = obj.value(QStringLiteral("group")).toString().trimmed();
    c.host = obj.value(QStringLiteral("host")).toString().trimmed();
    c.useTls = obj.value(QStringLiteral("useTls")).toBool(true);
    const int p = obj.value(QStringLiteral("port")).toInt(0);
    c.port = (p > 0 && p <= 65535) ? p : defaultPort(c.protocol, c.useTls);
    c.username = obj.value(QStringLiteral("username")).toString().trimmed();
    c.domain = obj.value(QStringLiteral("domain")).toString().trimmed();
    c.keyFile = obj.value(QStringLiteral("keyFile")).toString().trimmed();
    c.extraArgs = obj.value(QStringLiteral("extraArgs")).toString().trimmed();
    c.ignoreCert = obj.value(QStringLiteral("ignoreCert")).toBool(false);
    c.fullscreen = obj.value(QStringLiteral("fullscreen")).toBool(false);
    c.audio = obj.value(QStringLiteral("audio")).toBool(false);
    c.dynamicRes = obj.value(QStringLiteral("dynamicRes")).toBool(true);
    c.favorite = obj.value(QStringLiteral("favorite")).toBool(false);
    c.hasKeyringPassword = obj.value(QStringLiteral("hasKeyringPassword")).toBool(false);
    c.notes = obj.value(QStringLiteral("notes")).toString();
    c.lastConnected = obj.value(QStringLiteral("lastConnected")).toString();
    return c;
}

QVariantMap Connection::toVariantMap() const {
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), name},
        {QStringLiteral("protocol"), protocol},
        {QStringLiteral("group"), group},
        {QStringLiteral("host"), host},
        {QStringLiteral("port"), effectivePort()},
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
        {QStringLiteral("displayTarget"), displayTarget()},
        {QStringLiteral("copyText"), copyText()},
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
    if (map.contains(QStringLiteral("group")))
        c.group = map.value(QStringLiteral("group")).toString().trimmed();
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
    if (map.contains(QStringLiteral("username")))
        c.username = map.value(QStringLiteral("username")).toString().trimmed();
    if (map.contains(QStringLiteral("domain")))
        c.domain = map.value(QStringLiteral("domain")).toString().trimmed();
    if (map.contains(QStringLiteral("keyFile")))
        c.keyFile = map.value(QStringLiteral("keyFile")).toString().trimmed();
    if (map.contains(QStringLiteral("extraArgs")))
        c.extraArgs = map.value(QStringLiteral("extraArgs")).toString().trimmed();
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
    if (map.contains(QStringLiteral("hasKeyringPassword")))
        c.hasKeyringPassword = map.value(QStringLiteral("hasKeyringPassword")).toBool();
    if (map.contains(QStringLiteral("notes")))
        c.notes = map.value(QStringLiteral("notes")).toString();
    if (map.contains(QStringLiteral("lastConnected")))
        c.lastConnected = map.value(QStringLiteral("lastConnected")).toString();
    if (c.name.isEmpty())
        c.name = c.probeHost().isEmpty() ? c.host : c.probeHost();
    return c;
}

int Connection::effectivePort() const {
    return (port > 0 && port <= 65535) ? port : defaultPort(protocol, useTls);
}

QString Connection::probeHost() const {
    QString trimmed = host.trimmed();
    if (trimmed.contains(QStringLiteral("://"))) {
        const QUrl url(trimmed);
        if (url.isValid() && !url.host().isEmpty())
            return url.host();
    }
    const qsizetype slash = trimmed.indexOf(QLatin1Char('/'));
    if (slash > 0)
        trimmed = trimmed.left(slash);
    const qsizetype colon = trimmed.lastIndexOf(QLatin1Char(':'));
    if (colon > 0 && trimmed.indexOf(QLatin1Char(':')) == colon)
        return trimmed.left(colon);
    return trimmed;
}

QString Connection::targetUrl() const {
    const QString trimmed = host.trimmed();
    if (trimmed.isEmpty())
        return {};

    if (trimmed.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)
        || trimmed.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)) {
        return trimmed;
    }

    const QString scheme = useTls ? QStringLiteral("https") : QStringLiteral("http");
    const int p = effectivePort();
    const int defPort = useTls ? 443 : 80;
    const QString h = trimmed.contains(QLatin1Char(':')) && !trimmed.startsWith(QLatin1Char('['))
        ? QStringLiteral("[%1]").arg(trimmed)
        : trimmed;
    const QString portPart = (p > 0 && p != defPort && !h.contains(QLatin1Char('/')))
        ? QStringLiteral(":%1").arg(p)
        : QString();
    if (protocol == QStringLiteral("vmware") && !trimmed.contains(QLatin1Char('/')))
        return QStringLiteral("%1://%2%3/ui/").arg(scheme, h, portPart);
    return QStringLiteral("%1://%2%3").arg(scheme, h, portPart);
}

QString Connection::displayTarget() const {
    if (protocol == QStringLiteral("web") || protocol == QStringLiteral("vmware"))
        return targetUrl();
    const QString pHost = probeHost();
    const int p = effectivePort();
    const QString hostPart = (p > 0 && p != defaultPort(protocol, useTls))
        ? QStringLiteral("%1:%2").arg(pHost).arg(p)
        : pHost;
    if (!username.isEmpty() && protocol == QStringLiteral("ssh"))
        return QStringLiteral("%1@%2").arg(username, hostPart);
    if (!domain.isEmpty() && !username.isEmpty() && protocol == QStringLiteral("rdp"))
        return QStringLiteral("%1\\%2@%3").arg(domain, username, hostPart);
    if (!username.isEmpty() && protocol == QStringLiteral("rdp"))
        return QStringLiteral("%1@%2").arg(username, hostPart);
    return hostPart;
}

QString Connection::copyText() const {
    if (protocol == QStringLiteral("web") || protocol == QStringLiteral("vmware"))
        return targetUrl();
    if (protocol == QStringLiteral("ssh")) {
        QStringList parts{QStringLiteral("ssh")};
        if (effectivePort() != 22)
            parts << QStringLiteral("-p") << QString::number(effectivePort());
        if (!keyFile.isEmpty())
            parts << QStringLiteral("-i") << keyFile;
        parts << (username.isEmpty() ? probeHost() : QStringLiteral("%1@%2").arg(username, probeHost()));
        return parts.join(QLatin1Char(' '));
    }
    return QStringLiteral("%1:%2").arg(probeHost()).arg(effectivePort());
}

bool Connection::matchesSearch(const QString &query) const {
    const QString q = query.trimmed().toLower();
    if (q.isEmpty())
        return true;
    const QString haystack = QStringList{name, protocol, group, host, username, domain, notes}
                                 .join(QLatin1Char(' '))
                                 .toLower();
    // Require every space-separated term to appear anywhere in the metadata.
    const QStringList terms = q.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString &term : terms) {
        if (!haystack.contains(term))
            return false;
    }
    return true;
}

ToolFinder defaultToolFinder() {
    return [](const QString &name) {
        return QStandardPaths::findExecutable(name);
    };
}

QString defaultConfigPath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return QDir(dir).filePath(QStringLiteral("reach/connections.json"));
}

bool loadConnectionsJson(const QString &path, QList<Connection> *out, QString *error) {
    QFile file(path);
    if (!file.exists()) {
        if (out)
            out->clear();
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = trConnArg("Could not open %1.", path);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = trConnArg("Invalid JSON in %1.", path);
        return false;
    }
    const QJsonArray arr = doc.object().value(QStringLiteral("connections")).toArray();
    QList<Connection> loaded;
    loaded.reserve(arr.size());
    for (const QJsonValue &val : arr) {
        if (val.isObject())
            loaded.append(Connection::fromJson(val.toObject()));
    }
    if (out)
        *out = loaded;
    return true;
}

bool saveConnectionsJson(const QString &path, const QList<Connection> &connections, QString *error) {
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath())) {
        if (error)
            *error = trConnArg("Could not create folder %1.", info.absolutePath());
        return false;
    }
    QJsonArray arr;
    for (const Connection &c : connections)
        arr.append(c.toJson());
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("connections"), arr);

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = trConnArg("Could not write %1.", path);
        return false;
    }
    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(data) != data.size() || !file.commit()) {
        if (error)
            *error = trConnArg("Could not save %1.", path);
        return false;
    }
    return true;
}

bool importRtszFile(const QString &path, QList<Connection> *out, ImportStats *stats, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = trConnArg("Could not open %1.", path);
        return false;
    }

    const QByteArray bytes = file.readAll();
    // Encrypted or compressed Royal TS documents start with the ZIP signature.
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
        if (obj.tag == QStringLiteral("RoyalRDSConnection"))
            protocol = QStringLiteral("rdp");
        else if (obj.tag == QStringLiteral("RoyalSSHConnection"))
            protocol = QStringLiteral("ssh");
        else if (obj.tag == QStringLiteral("RoyalWebConnection"))
            protocol = QStringLiteral("web");
        else if (obj.tag == QStringLiteral("RoyalVMwareConnection"))
            protocol = QStringLiteral("vmware");
        else
            continue;

        bool inTrash = false;
        const QString group = resolveGroup(obj.fields.value(QStringLiteral("ParentID")), &inTrash);
        if (inTrash) {
            ++localStats.skippedTrash;
            continue;
        }

        // Count and drop any embedded secrets instead of importing them.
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
        c.name = cleanName(obj.fields.value(QStringLiteral("Name")), &localStats.skippedNameSecrets);

        const QString uri = obj.fields.value(QStringLiteral("URI")).trimmed();
        if (uri.isEmpty())
            continue;

        int parsedPort = 0;
        bool hasHttps = false;
        bool hasHttp = false;
        const QString extractedHost = extractHostFromUri(uri, &parsedPort, &hasHttps, &hasHttp);

        if (protocol == QStringLiteral("web")) {
            c.host = uri;
            c.useTls = !hasHttp;
            if (hasHttps)
                c.useTls = true;
            c.port = parsedPort > 0 ? parsedPort : Connection::defaultPort(protocol, c.useTls);
        } else if (protocol == QStringLiteral("vmware")) {
            const QString useHttpsStr = obj.fields.value(QStringLiteral("UseHttps")).trimmed();
            c.useTls = useHttpsStr.compare(QStringLiteral("False"), Qt::CaseInsensitive) != 0 && !hasHttp;
            c.host = extractedHost;
            const int svcPort = obj.fields.value(QStringLiteral("ServicePort")).toInt();
            c.port = svcPort > 0 ? svcPort : (parsedPort > 0 ? parsedPort : 443);
        } else if (protocol == QStringLiteral("rdp")) {
            c.host = extractedHost;
            const int rdpPort = obj.fields.value(QStringLiteral("RDPPort")).toInt();
            c.port = rdpPort > 0 ? rdpPort : (parsedPort > 0 ? parsedPort : 3389);
        } else {
            c.host = extractedHost;
            const int sshPort = obj.fields.value(QStringLiteral("Port")).toInt();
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

bool importConnectionsFile(const QString &path, QList<Connection> *out, ImportStats *stats, QString *error) {
    if (path.endsWith(QStringLiteral(".rtsz"), Qt::CaseInsensitive))
        return importRtszFile(path, out, stats, error);
    QList<Connection> loaded;
    if (!loadConnectionsJson(path, &loaded, error))
        return false;
    for (Connection &c : loaded) {
        c.id = Connection::newId();
        c.hasKeyringPassword = false;
    }
    if (stats) {
        *stats = ImportStats{};
        stats->imported = loaded.size();
    }
    if (out)
        *out = loaded;
    return true;
}

LaunchCommand buildLaunchCommand(const Connection &connection, bool hasPassword,
                                 const ToolFinder &findTool) {
    LaunchCommand cmd;
    const QString proto = connection.protocol.toLower();
    const QString targetHost = connection.probeHost();
    if (targetHost.isEmpty()) {
        cmd.error = trConn("Connection host is empty.");
        return cmd;
    }

    if (proto == QStringLiteral("web") || proto == QStringLiteral("vmware")) {
        const QString url = connection.targetUrl();
        if (const QString webapp = findTool(QStringLiteral("omarchy-launch-webapp")); !webapp.isEmpty()) {
            cmd.program = webapp;
            cmd.args = {url};
            return cmd;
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
        QStringList sshArgs;
        sshArgs << ssh;
        const int p = connection.effectivePort();
        if (p != 22)
            sshArgs << QStringLiteral("-p") << QString::number(p);
        if (!connection.keyFile.isEmpty())
            sshArgs << QStringLiteral("-i") << connection.keyFile;
        if (!connection.extraArgs.isEmpty())
            sshArgs << QProcess::splitCommand(connection.extraArgs);
        sshArgs << (connection.username.isEmpty()
                        ? targetHost
                        : QStringLiteral("%1@%2").arg(connection.username, targetHost));

        const QString appId = QStringLiteral("org.omarchy.reach.ssh");
        const QString title = connection.name.isEmpty() ? targetHost : connection.name;
        if (const QString tui = findTool(QStringLiteral("omarchy-launch-tui")); !tui.isEmpty()) {
            cmd.program = tui;
            cmd.args = {QStringLiteral("--app-id=%1").arg(appId), QStringLiteral("--title=%1").arg(title)};
            cmd.args.append(sshArgs);
            return cmd;
        }
        if (const QString term = findTool(QStringLiteral("xdg-terminal-exec")); !term.isEmpty()) {
            cmd.program = term;
            cmd.args = {QStringLiteral("-e")};
            cmd.args.append(sshArgs);
            return cmd;
        }
        if (const QString foot = findTool(QStringLiteral("foot")); !foot.isEmpty()) {
            cmd.program = foot;
            cmd.args = {QStringLiteral("--app-id=%1").arg(appId), QStringLiteral("-T"), title};
            cmd.args.append(sshArgs);
            return cmd;
        }
        cmd.error = trConn("No terminal launcher found (install foot or xdg-terminal-exec).");
        return cmd;
    }

    if (proto == QStringLiteral("rdp")) {
        QString freerdp;
        for (const char *candidate : {"sdl-freerdp3", "xfreerdp3", "wlfreerdp3", "xfreerdp"}) {
            freerdp = findTool(QString::fromLatin1(candidate));
            if (!freerdp.isEmpty())
                break;
        }
        if (freerdp.isEmpty()) {
            cmd.error = trConn("FreeRDP is not installed (install freerdp).");
            return cmd;
        }
        const int p = connection.effectivePort();
        const QString server = (p != 3389) ? QStringLiteral("%1:%2").arg(targetHost).arg(p) : targetHost;
        cmd.program = freerdp;
        cmd.args << QStringLiteral("/v:%1").arg(server);
        if (!connection.username.isEmpty())
            cmd.args << QStringLiteral("/u:%1").arg(connection.username);
        if (!connection.domain.isEmpty())
            cmd.args << QStringLiteral("/d:%1").arg(connection.domain);
        if (!connection.name.isEmpty())
            cmd.args << QStringLiteral("/t:%1").arg(connection.name);
        cmd.args << (connection.ignoreCert ? QStringLiteral("/cert:ignore") : QStringLiteral("/cert:tofu"));
        if (connection.dynamicRes)
            cmd.args << QStringLiteral("+dynamic-resolution");
        cmd.args << QStringLiteral("/clipboard");
        if (connection.fullscreen)
            cmd.args << QStringLiteral("/f");
        if (connection.audio)
            cmd.args << QStringLiteral("/sound");
        if (hasPassword) {
            cmd.args << QStringLiteral("/from-stdin:force");
            cmd.needsStdinPassword = true;
        }
        return cmd;
    }

    if (proto == QStringLiteral("vnc")) {
        const int p = connection.effectivePort();
        for (const char *candidate : {"vncviewer", "xtigervncviewer", "gvncviewer"}) {
            if (const QString viewer = findTool(QString::fromLatin1(candidate)); !viewer.isEmpty()) {
                cmd.program = viewer;
                cmd.args = {QStringLiteral("%1::%2").arg(targetHost).arg(p)};
                return cmd;
            }
        }
        if (const QString remmina = findTool(QStringLiteral("remmina")); !remmina.isEmpty()) {
            cmd.program = remmina;
            cmd.args = {QStringLiteral("-c"), QStringLiteral("vnc://%1:%2").arg(targetHost).arg(p)};
            return cmd;
        }
        cmd.error = trConn("No VNC client found (install tigervnc or remmina).");
        return cmd;
    }

    cmd.error = trConnArg("Unsupported protocol: %1", connection.protocol);
    return cmd;
}

bool launchDetachedWithStdin(const QString &program, const QStringList &args,
                             const QByteArray &stdinData, QString *error) {
#ifdef Q_OS_UNIX
    // Double-fork inside setsid so the remote client survives closing Reach,
    // while passing the password strictly over an anonymous pipe (never argv).
    int pipeFds[2];
    if (pipe2(pipeFds, O_CLOEXEC) != 0) {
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
        if (error)
            *error = trConn("Could not start remote client.");
        return false;
    }
    if (pid == 0) {
        close(pipeFds[1]);
        setsid();
        const pid_t grand = fork();
        if (grand != 0)
            _exit(grand < 0 ? 1 : 0);
        if (dup2(pipeFds[0], STDIN_FILENO) < 0)
            _exit(127);
        close(pipeFds[0]);
        const int devnull = open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        execvp(argv[0], argv.data());
        _exit(127);
    }

    close(pipeFds[0]);
    const char *ptr = stdinData.constData();
    ssize_t remaining = stdinData.size();
    while (remaining > 0) {
        const ssize_t written = write(pipeFds[1], ptr, static_cast<size_t>(remaining));
        if (written < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        ptr += written;
        remaining -= written;
    }
    close(pipeFds[1]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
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

QList<Connection> demoConnections() {
    auto make = [](const QString &name, const QString &proto, const QString &group,
                   const QString &host, int port, const QString &user, const QString &domain,
                   bool fav, const QString &notes, const QString &lastConnected,
                   bool hasKeyring = false, bool ignoreCert = false, bool useTls = true) {
        Connection c;
        c.id = Connection::newId();
        c.name = name;
        c.protocol = proto;
        c.group = group;
        c.host = host;
        c.port = port;
        c.username = user;
        c.domain = domain;
        c.favorite = fav;
        c.notes = notes;
        c.lastConnected = lastConnected;
        c.hasKeyringPassword = hasKeyring;
        c.ignoreCert = ignoreCert;
        c.useTls = useTls;
        return c;
    };

    return {
        make(QStringLiteral("prod-app-01"), QStringLiteral("ssh"), QStringLiteral("Cloud / Production"),
             QStringLiteral("10.10.20.11"), 22, QStringLiteral("deploy"), {}, true,
             QStringLiteral("Primary API node behind Caddy reverse proxy."),
             QStringLiteral("2026-12-25T16:40:00Z"), false, false, true),
        make(QStringLiteral("prod-db-01"), QStringLiteral("ssh"), QStringLiteral("Cloud / Production"),
             QStringLiteral("10.10.20.21"), 2222, QStringLiteral("postgres"), {}, false,
             QStringLiteral("PostgreSQL 17 primary cluster node."),
             QStringLiteral("2026-12-24T11:15:00Z"), false, false, true),
        make(QStringLiteral("win-erp-01"), QStringLiteral("rdp"), QStringLiteral("Office / Servers"),
             QStringLiteral("erp.internal.example"), 3389, QStringLiteral("admin"), QStringLiteral("CORP"), true,
             QStringLiteral("Windows Server 2025 ERP host with dynamic resolution."),
             QStringLiteral("2026-12-25T09:12:00Z"), true, false, true),
        make(QStringLiteral("win-build-02"), QStringLiteral("rdp"), QStringLiteral("Office / Servers"),
             QStringLiteral("192.168.10.42"), 3389, QStringLiteral("builder"), {}, false,
             QStringLiteral("CI Windows runner for desktop packaging."),
             {}, false, true, true),
        make(QStringLiteral("Proxmox Cluster"), QStringLiteral("web"), QStringLiteral("Lab / Hypervisors"),
             QStringLiteral("https://pve.lab.example:8006"), 8006, QStringLiteral("root@pam"), {}, true,
             QStringLiteral("Main virtualization cluster web console."),
             QStringLiteral("2026-12-25T14:05:00Z"), false, false, true),
        make(QStringLiteral("ESXi Host 01"), QStringLiteral("vmware"), QStringLiteral("Lab / Hypervisors"),
             QStringLiteral("192.168.10.201"), 443, QStringLiteral("root"), {}, false,
             QStringLiteral("Dedicated ESXi host console."),
             {}, false, true, true),
        make(QStringLiteral("Portainer"), QStringLiteral("web"), QStringLiteral("Cloud / Production"),
             QStringLiteral("https://docker.internal.example:9443"), 9443, {}, {}, false,
             QStringLiteral("Container stack manager."),
             QStringLiteral("2026-12-22T18:30:00Z"), false, false, true),
        make(QStringLiteral("rack-kvm-01"), QStringLiteral("vnc"), QStringLiteral("Lab / Hypervisors"),
             QStringLiteral("192.168.10.15"), 5900, {}, {}, false,
             QStringLiteral("IP-KVM console for bare-metal maintenance."),
             {}, false, false, false),
        make(QStringLiteral("core-switch-01"), QStringLiteral("web"), QStringLiteral("Office / Network"),
             QStringLiteral("http://192.168.10.254"), 80, QStringLiteral("admin"), {}, false,
             QStringLiteral("Legacy switch management UI (HTTP only)."),
             {}, false, false, false),
    };
}
