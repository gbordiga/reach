// Adapted from omacom/omacut (MIT License, David Heinemeier Hansson).

#include "portalfilepicker.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QStandardPaths>

namespace {
struct PortalFilterRule {
    uint type;
    QString pattern;
};

using PortalFilterRules = QList<PortalFilterRule>;

struct PortalFileFilter {
    QString name;
    PortalFilterRules rules;
};

using PortalFileFilters = QList<PortalFileFilter>;

QDBusArgument &operator<<(QDBusArgument &argument, const PortalFilterRule &rule) {
    argument.beginStructure();
    argument << rule.type << rule.pattern;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, PortalFilterRule &rule) {
    argument.beginStructure();
    argument >> rule.type >> rule.pattern;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const PortalFileFilter &filter) {
    argument.beginStructure();
    argument << filter.name << filter.rules;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, PortalFileFilter &filter) {
    argument.beginStructure();
    argument >> filter.name >> filter.rules;
    argument.endStructure();
    return argument;
}

void registerPortalFilterTypes() {
    static const bool registered = [] {
        qDBusRegisterMetaType<PortalFilterRule>();
        qDBusRegisterMetaType<PortalFilterRules>();
        qDBusRegisterMetaType<PortalFileFilter>();
        qDBusRegisterMetaType<PortalFileFilters>();
        return true;
    }();
    Q_UNUSED(registered);
}

PortalFileFilter jsonFilter() {
    return {QCoreApplication::translate("PortalFilePicker", "Uplink Workspace JSON"), {{0, QStringLiteral("*.json")}}};
}

PortalFileFilter sshConfigFilter() {
    return {QCoreApplication::translate("PortalFilePicker", "OpenSSH Config"), {{0, QStringLiteral("config")}, {0, QStringLiteral("*.conf")}, {0, QStringLiteral("*")}}};
}

PortalFileFilter rtszFilter() {
    return {QCoreApplication::translate("PortalFilePicker", "Royal TS XML"), {{0, QStringLiteral("*.rtsz")}}};
}

PortalFileFilter allFilter() {
    return {QCoreApplication::translate("PortalFilePicker", "All files"), {{0, QStringLiteral("*")}}};
}

QString portalToken() {
    return QStringLiteral("uplink_%1").arg(QRandomGenerator::global()->generate());
}

QByteArray portalPathBytes(const QString &path) {
    QByteArray bytes = path.toUtf8();
    bytes.append('\0');
    return bytes;
}

QString openFolder(const QString &formatHint) {
    if (formatHint == QStringLiteral("ssh")) {
        const QString sshDir = QDir::home().filePath(QStringLiteral(".ssh"));
        if (QDir(sshDir).exists())
            return sshDir;
    }
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QDir(docs).exists() ? docs : QDir::homePath();
}
} // namespace

PortalFilePicker::PortalFilePicker(QObject *parent) : FilePicker(parent) {
    registerPortalFilterTypes();
}

PortalFilePicker::~PortalFilePicker() {
    closePendingRequest();
}

void PortalFilePicker::showDialog(const FileDialogRequest &request) {
    QVariantMap options;
    if (!request.acceptLabel.isEmpty())
        options.insert(QStringLiteral("accept_label"), request.acceptLabel);
    options.insert(QStringLiteral("modal"), true);
    if (request.mode == FileDialogRequest::Mode::Open)
        options.insert(QStringLiteral("multiple"), false);
    if (!request.initialFolder.isEmpty())
        options.insert(QStringLiteral("current_folder"), portalPathBytes(request.initialFolder));
    if (request.mode == FileDialogRequest::Mode::Save && !request.suggestedName.isEmpty())
        options.insert(QStringLiteral("current_name"), request.suggestedName);

    PortalFileFilters portalFilters;
    for (const FileFilter &f : request.filters) {
        PortalFilterRules rules;
        for (const QString &pattern : f.patterns)
            rules.append({0, pattern});
        portalFilters.append({f.name, rules});
    }
    if (!portalFilters.isEmpty()) {
        options.insert(QStringLiteral("filters"), QVariant::fromValue(portalFilters));
        options.insert(QStringLiteral("current_filter"), QVariant::fromValue(portalFilters.first()));
    }

    const QString method = (request.mode == FileDialogRequest::Mode::Open)
        ? QStringLiteral("OpenFile")
        : QStringLiteral("SaveFile");
    const Action action = (request.mode == FileDialogRequest::Mode::Open)
        ? Action::Import
        : Action::Export;
    requestFile(method, request.title, options, action, request.format);
}

void PortalFilePicker::openImport(const QString &formatHint) {
    if (formatHint == QStringLiteral("link-workspace")) {
        QVariantMap options;
        options.insert(QStringLiteral("accept_label"), tr("Open"));
        options.insert(QStringLiteral("modal"), true);
        options.insert(QStringLiteral("multiple"), false);
        options.insert(QStringLiteral("current_folder"), portalPathBytes(openFolder(formatHint)));
        const PortalFileFilter active = jsonFilter();
        options.insert(QStringLiteral("filters"), QVariant::fromValue(PortalFileFilters{active, allFilter()}));
        options.insert(QStringLiteral("current_filter"), QVariant::fromValue(active));
        requestFile(QStringLiteral("OpenFile"), tr("Open Workspace"), options, Action::Import, formatHint);
        return;
    }
    QVariantMap options;
    options.insert(QStringLiteral("accept_label"), tr("Import"));
    options.insert(QStringLiteral("modal"), true);
    options.insert(QStringLiteral("multiple"), false);
    options.insert(QStringLiteral("current_folder"), portalPathBytes(openFolder(formatHint)));

    PortalFileFilters filters;
    PortalFileFilter active;
    QString title = tr("Import Workspace");

    if (formatHint == QStringLiteral("rtsz")) {
        active = rtszFilter();
        filters = {active, allFilter()};
        title = tr("Import Royal TS XML");
    } else if (formatHint == QStringLiteral("ssh")) {
        active = sshConfigFilter();
        filters = {active, allFilter()};
        title = tr("Import OpenSSH Config");
    } else {
        active = jsonFilter();
        filters = {active, rtszFilter(), sshConfigFilter(), allFilter()};
    }

    options.insert(QStringLiteral("filters"), QVariant::fromValue(filters));
    options.insert(QStringLiteral("current_filter"), QVariant::fromValue(active));
    requestFile(QStringLiteral("OpenFile"), title, options, Action::Import, formatHint);
}

void PortalFilePicker::saveExport(const QUrl &suggestedUrl, const QString &format) {
    const QString localPath = suggestedUrl.toLocalFile();
    const QFileInfo target(localPath);

    QVariantMap options;
    const bool isCopy = (format == QStringLiteral("copy"));
    const bool isCreateShared = (format == QStringLiteral("create-shared"));
    const bool isPickNew = (format == QStringLiteral("pick-new-shared"));
    const bool isMoveShared = (format == QStringLiteral("move-shared"));
    options.insert(QStringLiteral("accept_label"),
                   isMoveShared ? tr("Move")
                   : (isPickNew ? tr("Select")
                      : (isCreateShared ? tr("Create") : (isCopy ? tr("Save copy") : tr("Export")))));
    options.insert(QStringLiteral("modal"), true);
    if (!localPath.isEmpty()) {
        options.insert(QStringLiteral("current_folder"), portalPathBytes(target.absolutePath()));
        if (!target.fileName().isEmpty())
            options.insert(QStringLiteral("current_name"), target.fileName());
    }

    const PortalFileFilter active = (format == QStringLiteral("ssh")) ? sshConfigFilter() : jsonFilter();
    options.insert(QStringLiteral("filters"), QVariant::fromValue(PortalFileFilters{active, allFilter()}));
    options.insert(QStringLiteral("current_filter"), QVariant::fromValue(active));

    const QString title = (format == QStringLiteral("ssh"))
        ? tr("Export OpenSSH Config")
        : (isMoveShared ? tr("Move Workspace to File")
           : (isPickNew ? tr("Choose Workspace File")
              : (isCreateShared ? tr("Create Workspace File")
                 : (isCopy ? tr("Save Workspace Copy") : tr("Export Workspace")))));
    requestFile(QStringLiteral("SaveFile"), title, options, Action::Export, format);
}

bool PortalFilePicker::connectToRequestPath(const QString &path) {
    m_pendingPath = path;
    return QDBusConnection::sessionBus().connect(
        QStringLiteral("org.freedesktop.portal.Desktop"), m_pendingPath,
        QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
        this, SLOT(handleResponse(uint,QVariantMap)));
}

void PortalFilePicker::closePendingRequest() {
    if (m_pendingPath.isEmpty())
        return;
    QDBusConnection::sessionBus().send(QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.portal.Desktop"), m_pendingPath,
        QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Close")));
}

void PortalFilePicker::requestFile(const QString &method, const QString &title,
                                   QVariantMap options, Action action, const QString &format) {
    if (m_pendingAction != Action::None) {
        closePendingRequest();
        clearPending();
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        emit failed(tr("The XDG desktop portal file chooser is not available."));
        return;
    }

    const QString token = portalToken();
    options.insert(QStringLiteral("handle_token"), token);
    QString sender = bus.baseService().mid(1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    const QString predictedPath =
        QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);

    m_pendingAction = action;
    m_pendingFormat = format;
    if (!connectToRequestPath(predictedPath)) {
        clearPending();
        emit failed(tr("Could not listen for the portal file picker response."));
        return;
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.portal.Desktop"),
        QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.portal.FileChooser"),
        method);
    msg << QString() << title << options;

    const int generation = ++m_pendingGeneration;
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    m_pendingWatcher = watcher;

    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation]() {
        QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        watcher->deleteLater();
        if (m_pendingWatcher == watcher)
            m_pendingWatcher = nullptr;

        if (generation != m_pendingGeneration || m_pendingAction == Action::None)
            return;

        if (reply.isError()) {
            clearPending();
            emit failed(tr("The portal file picker failed: %1").arg(reply.error().message()));
            return;
        }

        const QString actualPath = reply.value().path();
        if (actualPath.isEmpty()
            || !actualPath.startsWith(QStringLiteral("/org/freedesktop/portal/desktop/request/"))) {
            clearPending();
            emit failed(tr("Could not listen for the portal file picker response."));
            return;
        }
        if (actualPath != m_pendingPath) {
            QDBusConnection::sessionBus().disconnect(
                QStringLiteral("org.freedesktop.portal.Desktop"), m_pendingPath,
                QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                this, SLOT(handleResponse(uint,QVariantMap)));
            if (!connectToRequestPath(actualPath)) {
                clearPending();
                emit failed(tr("Could not listen for the portal file picker response."));
            }
        }
    });
}

void PortalFilePicker::handleResponse(uint response, const QVariantMap &results) {
    const Action action = m_pendingAction;
    const QString format = m_pendingFormat;
    clearPending();

    if (response == 2) {
        emit failed(tr("The portal file picker failed."));
        return;
    }
    if (response != 0)
        return;

    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (uris.isEmpty())
        return;

    const QUrl url(uris.first());
    if (!url.isValid() || url.isEmpty())
        return;
    if (action == Action::Import)
        emit importSelected(url, format);
    else if (action == Action::Export)
        emit exportSelected(url, format);
}

void PortalFilePicker::clearPending() {
    if (m_pendingWatcher) {
        m_pendingWatcher->deleteLater();
        m_pendingWatcher = nullptr;
    }
    if (!m_pendingPath.isEmpty()) {
        QDBusConnection::sessionBus().disconnect(
            QStringLiteral("org.freedesktop.portal.Desktop"), m_pendingPath,
            QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
            this, SLOT(handleResponse(uint,QVariantMap)));
    }

    m_pendingPath.clear();
    m_pendingAction = Action::None;
    m_pendingFormat.clear();
}
