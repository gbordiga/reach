#include "cli_commands.h"

#include <algorithm>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <utility>

namespace cli {

void clearKeyringSecretBestEffort(const QString &id) {
    if (id.isEmpty())
        return;
    const QString tool = QStandardPaths::findExecutable(QStringLiteral("secret-tool"));
    if (tool.isEmpty())
        return;
    QProcess proc;
    proc.start(tool, {QStringLiteral("clear"),
                      QStringLiteral("app"), QStringLiteral("uplink"),
                      QStringLiteral("id"), id});
    proc.waitForFinished(3000);
}

namespace {

template <typename Entry>
qsizetype findId(const QList<Entry> &entries, const QString &id, bool *ambiguous) {
    qsizetype match = -1;
    *ambiguous = false;
    for (qsizetype i = 0; i < entries.size(); ++i) {
        if (entries[i].id == id) {
            *ambiguous = false;
            return i;
        }
        if (!id.isEmpty() && entries[i].id.startsWith(id)) {
            *ambiguous = match >= 0;
            match = i;
        }
    }
    return *ambiguous ? -1 : match;
}

} // namespace

int runList(const Arguments &args, const Context &context) {
    const bool jsonOut = args.json();
    const bool allWorkspaces = args.has(QStringLiteral("--all-workspaces"));
    const bool favoritesOnly = args.has(QStringLiteral("--favorites"));
    const QString proto = args.value(QStringLiteral("--protocol")).toLower();
    const QString typeFilter = args.value(QStringLiteral("--type")).trimmed().toLower();
    const QString group = args.value(QStringLiteral("--group"));
    const QString search = args.value(QStringLiteral("--search"));

    QJsonArray arr;
    QStringList lines;
    auto appendWorkspaceHosts = [&](const WorkspaceData &source, const QString &wsSlug) {
        for (const Connection &c : source.hosts) {
            if (favoritesOnly && !c.favorite)
                continue;
            if (!proto.isEmpty() && c.protocol != proto)
                continue;
            if (!typeFilter.isEmpty() && typeFilter != QStringLiteral("all")
                && source.resolveDeviceType(c) != typeFilter)
                continue;
            if (!group.isEmpty() && c.group != group && !c.group.startsWith(group + QStringLiteral(" / ")))
                continue;
            const ResolvedCredential r = source.resolveCredential(c);
            if (!search.isEmpty() && !c.matchesSearch(search, r.credentialName + QLatin1Char(' ') + r.username
                                                      + QLatin1Char(' ') + r.domain))
                continue;
            QJsonObject obj = c.toJson();
            const QString displayTarget = c.displayTarget(r.username, r.domain);
            if (allWorkspaces) {
                obj.insert(QStringLiteral("displayTarget"), displayTarget);
                obj.insert(QStringLiteral("workspaceId"), source.meta.id);
                obj.insert(QStringLiteral("workspaceSlug"), wsSlug);
                obj.insert(QStringLiteral("workspaceName"), source.meta.name);
                obj.insert(QStringLiteral("workspaceColor"), source.meta.color);
            }
            arr.append(obj);
            if (allWorkspaces) {
                lines << QStringLiteral("%1  [%2]  %3  %4  (%5)")
                             .arg(c.id.left(8), c.protocol.toUpper(), source.meta.name, c.name, displayTarget);
            } else {
                lines << QStringLiteral("%1  [%2]  %3  (%4)")
                             .arg(c.id.left(8), c.protocol.toUpper(), c.name, displayTarget);
            }
        }
    };

    if (allWorkspaces) {
        for (const DiscoveredWorkspace &entry : loadAllCliWorkspaces(defaultWorkspacesDir(), context.appState)) {
            if (!entry.ws.missing)
                appendWorkspaceHosts(entry.ws, entry.slug);
        }
    } else {
        WorkspaceData ws;
        QString err;
        if (!loadCliWorkspace(args, context, ws, err)) {
            writeErr(err);
            return 1;
        }
        appendWorkspaceHosts(ws, QFileInfo(ws.filePath).completeBaseName());
    }

    if (jsonOut)
        writeOut(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
    else if (!lines.isEmpty())
        writeOut(lines.join(QLatin1Char('\n')));
    return 0;
}

int runCredentials(const Arguments &args, const Context &context) {
    const bool jsonOut = args.json();
    const QString sub = args.positionals.isEmpty() ? QStringLiteral("list") : args.positionals.first();
    WorkspaceData ws;
    QString err;
    if (!loadCliWorkspace(args, context, ws, err, sub == QStringLiteral("add"))) {
        writeErr(err);
        return 1;
    }
    if (sub == QStringLiteral("list")) {
        QJsonArray arr;
        QStringList lines;
        for (const Credential &c : ws.credentials) {
            QJsonObject o = c.toJson();
            o.insert(QStringLiteral("usageCount"), ws.credentialUsageCount(c.id));
            arr.append(o);
            lines << QStringLiteral("%1  [%2]  %3  (%4)")
                         .arg(c.id.left(8), c.kind.toUpper(), c.name, c.displaySummary());
        }
        if (jsonOut)
            writeOut(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
        else if (!lines.isEmpty())
            writeOut(lines.join(QLatin1Char('\n')));
        return 0;
    }
    if (sub == QStringLiteral("add")) {
        Credential c;
        c.id = Credential::newId();
        c.name = args.value(QStringLiteral("--name")).trimmed();
        const QString kind = args.value(QStringLiteral("--kind")).toLower();
        if (args.has(QStringLiteral("--kind")) && !Credential::isValidKind(kind)) {
            writeErr(QStringLiteral("Invalid credential kind (expected password, ssh-key, or user)."));
            return 1;
        }
        if (!kind.isEmpty())
            c.kind = kind;
        c.username = args.value(QStringLiteral("--user")).trimmed();
        c.domain = args.value(QStringLiteral("--domain")).trimmed();
        c.keyFile = args.value(QStringLiteral("--key")).trimmed();
        if (c.name.isEmpty()) {
            writeErr(QStringLiteral("Credential name is required (--name)."));
            return 1;
        }
        ws.credentials.append(c);
        if (!saveCliWorkspace(ws, args, context, err)) {
            writeErr(err);
            return 1;
        }
        if (jsonOut)
            writeOut(QString::fromUtf8(QJsonDocument(c.toJson()).toJson(QJsonDocument::Compact)));
        else
            writeOut(QStringLiteral("Added credential %1 (%2)").arg(c.name, c.id));
        return 0;
    }
    if (sub == QStringLiteral("remove")) {
        if (args.positionals.size() < 2) {
            writeErr(QStringLiteral("Missing credential id."));
            return 1;
        }
        const QString target = args.positionals[1];
        bool ambiguous;
        const qsizetype match = findId(ws.credentials, target, &ambiguous);
        if (match < 0) {
            writeErr((ambiguous ? QStringLiteral("Ambiguous credential ID: %1")
                                : QStringLiteral("Credential not found: %1")).arg(target));
            return 1;
        }
        const Credential removed = ws.credentials.takeAt(match);
        removeCredentialReferences(ws, removed.id);
        auto clearSecret = [&] {
            if (removed.hasKeyringPassword)
                clearKeyringSecretBestEffort(removed.id);
        };
        if (!saveCliWorkspace(ws, args, context, err, clearSecret)) {
            writeErr(err);
            return 1;
        }
        if (jsonOut)
            writeOut(QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("removed"), removed.id}}).toJson(QJsonDocument::Compact)));
        else
            writeOut(QStringLiteral("Removed credential %1").arg(removed.name));
        return 0;
    }
    writeErr(QStringLiteral("Unknown credentials subcommand: %1").arg(sub));
    return 1;
}

int runAdd(const Arguments &args, const Context &context) {
    const bool jsonOut = args.json();
    WorkspaceData ws;
    QString err;
    if (!loadCliWorkspace(args, context, ws, err, true)) {
        writeErr(err);
        return 1;
    }
    Connection c;
    c.id = Connection::newId();
    c.favorite = args.has(QStringLiteral("--favorite"));
    c.ignoreCert = args.has(QStringLiteral("--ignore-cert"));
    c.useTls = !args.has(QStringLiteral("--no-tls"));
    c.name = args.value(QStringLiteral("--name")).trimmed();
    c.protocol = args.value(QStringLiteral("--protocol")).toLower();
    const QString typeStr = args.value(QStringLiteral("--type")).trimmed().toLower();
    if (!typeStr.isEmpty() && typeStr != QStringLiteral("auto")) {
        if (!Connection::deviceTypes().contains(typeStr)) {
            writeErr(QStringLiteral("Invalid device type (expected auto, %1).")
                         .arg(Connection::deviceTypes().join(QStringLiteral(", "))));
            return 1;
        }
        c.deviceType = typeStr;
    }
    c.host = args.value(QStringLiteral("--host")).trimmed();
    c.group = args.value(QStringLiteral("--group")).trimmed();
    c.username = args.value(QStringLiteral("--user")).trimmed();
    c.domain = args.value(QStringLiteral("--domain")).trimmed();
    c.keyFile = args.value(QStringLiteral("--key")).trimmed();
    c.extraArgs = args.value(QStringLiteral("--extra-args")).trimmed();
    c.notes = args.value(QStringLiteral("--notes"));
    const bool hasRequestedCred = args.has(QStringLiteral("--credential"));
    const QString requestedCred = args.value(QStringLiteral("--credential")).trimmed();
    const QString portStr = args.value(QStringLiteral("--port"));
    if (!Connection::isValidProtocol(c.protocol)) {
        writeErr(QStringLiteral("Invalid protocol (expected ssh, rdp, vnc, or web)."));
        return 1;
    }
    if (c.probeHost().isEmpty()) {
        writeErr(QStringLiteral("Host is required (--host)."));
        return 1;
    }
    if (hasRequestedCred) {
        if (requestedCred.isEmpty()) {
            writeErr(QStringLiteral("Credential ID cannot be empty (--credential)."));
            return 1;
        }
        bool ambiguous;
        const qsizetype match = findId(ws.credentials, requestedCred, &ambiguous);
        if (match < 0) {
            writeErr((ambiguous ? QStringLiteral("Ambiguous credential ID: %1")
                                : QStringLiteral("Credential not found: %1")).arg(requestedCred));
            return 1;
        }
        c.credentialId = ws.credentials[match].id;
    }
    if (c.name.isEmpty())
        c.name = c.probeHost();
    bool validPort = false;
    const int port = portStr.toInt(&validPort);
    if (args.has(QStringLiteral("--port")) && (!validPort || port < 1 || port > 65535)) {
        writeErr(QStringLiteral("Invalid port (expected 1–65535)."));
        return 1;
    }
    c.port = validPort ? port : Connection::defaultPort(c.protocol, c.useTls);
    if (!c.credentialId.isEmpty())
        c.credentialMode = QStringLiteral("linked");
    else if (!c.username.isEmpty() || !c.domain.isEmpty() || !c.keyFile.isEmpty())
        c.credentialMode = QStringLiteral("custom");
    else
        c.credentialMode = QStringLiteral("inherit");

    ws.hosts.append(c);
    if (!saveCliWorkspace(ws, args, context, err)) {
        writeErr(err);
        return 1;
    }
    if (jsonOut)
        writeOut(QString::fromUtf8(QJsonDocument(c.toJson()).toJson(QJsonDocument::Compact)));
    else
        writeOut(QStringLiteral("Added %1 (%2)").arg(c.name, c.id));
    return 0;
}

int runRemove(const Arguments &args, const Context &context) {
    const bool jsonOut = args.json();
    WorkspaceData ws;
    QString err;
    if (!loadCliWorkspace(args, context, ws, err)) {
        writeErr(err);
        return 1;
    }
    if (args.positionals.isEmpty()) {
        writeErr(QStringLiteral("Missing host id."));
        return 1;
    }
    const QString target = args.positionals.first();
    bool ambiguous;
    const qsizetype match = findId(ws.hosts, target, &ambiguous);
    if (match < 0) {
        writeErr((ambiguous ? QStringLiteral("Ambiguous connection ID: %1")
                            : QStringLiteral("Connection not found: %1")).arg(target));
        return 1;
    }
    const Connection removed = ws.hosts.takeAt(match);
    auto clearSecret = [&] {
        if (removed.hasKeyringPassword)
            clearKeyringSecretBestEffort(removed.id);
    };
    if (!saveCliWorkspace(ws, args, context, err, clearSecret)) {
        writeErr(err);
        return 1;
    }
    if (jsonOut)
        writeOut(QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("removed"), removed.id}}).toJson(QJsonDocument::Compact)));
    else
        writeOut(QStringLiteral("Removed %1").arg(removed.name));
    return 0;
}

int runImport(const Arguments &args, const Context &context) {
    const bool jsonOut = args.json();
    WorkspaceData ws;
    QString err;
    if (!loadCliWorkspace(args, context, ws, err, true)) {
        writeErr(err);
        return 1;
    }
    const QString formatHint = args.value(QStringLiteral("--format"), QStringLiteral("auto")).toLower();
    if (formatHint != QStringLiteral("auto") && formatHint != QStringLiteral("json")
        && formatHint != QStringLiteral("ssh") && formatHint != QStringLiteral("rtsz")) {
        writeErr(QStringLiteral("Invalid import format (expected auto, json, ssh, or rtsz)."));
        return 1;
    }
    if (args.positionals.isEmpty()) {
        writeErr(QStringLiteral("Missing file path."));
        return 1;
    }
    WorkspaceData imported;
    ImportStats stats;
    if (!importWorkspaceOrConnections(expandUserPath(args.positionals.first()), formatHint, &imported, &stats, &err)) {
        writeErr(err);
        return 1;
    }
    mergeImportedWorkspace(ws, std::move(imported));
    if (!saveCliWorkspace(ws, args, context, err)) {
        writeErr(err);
        return 1;
    }
    if (jsonOut) {
        const QJsonObject obj{
            {QStringLiteral("imported"), stats.imported},
            {QStringLiteral("importedCredentials"), stats.importedCredentials},
            {QStringLiteral("skippedCredentials"), stats.skippedCredentials},
            {QStringLiteral("skippedInlineSecrets"), stats.skippedInlineSecrets},
            {QStringLiteral("skippedAutofillSecrets"), stats.skippedAutofillSecrets},
            {QStringLiteral("skippedNameSecrets"), stats.skippedNameSecrets},
            {QStringLiteral("totalSkippedSecrets"), stats.totalSkippedSecrets()},
        };
        writeOut(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
    } else {
        writeOut(QStringLiteral("Imported %1 hosts and %2 credentials (skipped %3 secrets)")
                     .arg(stats.imported)
                     .arg(stats.importedCredentials)
                     .arg(stats.totalSkippedSecrets()));
    }
    return 0;
}

int runExport(const Arguments &args, const Context &context) {
    const bool jsonOut = args.json();
    WorkspaceData ws;
    QString err;
    if (!loadCliWorkspace(args, context, ws, err)) {
        writeErr(err);
        return 1;
    }
    const QString format = args.value(QStringLiteral("--format"), QStringLiteral("json")).toLower();
    if (format != QStringLiteral("json") && format != QStringLiteral("ssh")) {
        writeErr(QStringLiteral("Invalid export format (expected json or ssh)."));
        return 1;
    }
    if (args.positionals.isEmpty()) {
        writeErr(QStringLiteral("Missing destination path."));
        return 1;
    }
    const QString destination = expandUserPath(args.positionals.first());
    if (canonicalWorkspacePath(destination) == canonicalWorkspacePath(ws.filePath)) {
        writeErr(QStringLiteral("Export destination is the source workspace: %1").arg(destination));
        return 1;
    }
    qsizetype exportedCount = ws.hosts.size();
    if (format == QStringLiteral("ssh")) {
        if (!exportSshConfigFile(destination, ws, &err)) {
            writeErr(err);
            return 1;
        }
        exportedCount = std::count_if(ws.hosts.cbegin(), ws.hosts.cend(), [](const Connection &host) {
            return host.protocol == QStringLiteral("ssh");
        });
    } else {
        WorkspaceData exported = ws;
        exported.meta.id = Connection::newId();
        SaveWorkspaceOptions exportOpts;
        exportOpts.omitKeyringFlags = true;
        exportOpts.omitLocalFields = true;
        if (!saveWorkspaceFile(destination, exported, &err, exportOpts)) {
            writeErr(err);
            return 1;
        }
    }
    if (jsonOut) {
        writeOut(QString::fromUtf8(QJsonDocument(QJsonObject{
            {QStringLiteral("exported"), exportedCount},
            {QStringLiteral("format"), format},
            {QStringLiteral("path"), destination},
        }).toJson(QJsonDocument::Compact)));
    } else {
        writeOut(QStringLiteral("Exported workspace %1 to %2").arg(ws.meta.name, destination));
    }
    return 0;
}

} // namespace cli
