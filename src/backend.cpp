#include "backend.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QMap>
#include <QProcess>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <algorithm>

#include "filepicker.h"
#include "keyring.h"
#include "translator.h"

namespace {

constexpr int kMaxUndoSnapshots = 50;
constexpr int kMaxConcurrentProbes = 16;

QString probeStateString(int state) {
    switch (state) {
    case 1: return QStringLiteral("checking");
    case 2: return QStringLiteral("online");
    case 3: return QStringLiteral("offline");
    default: return QStringLiteral("unknown");
    }
}

bool defaultRunLaunch(const LaunchCommand &cmd, const QByteArray &stdinData, QString *error) {
    if (cmd.needsStdinPassword)
        return launchDetachedWithStdin(cmd.program, cmd.args, stdinData, error);
    const bool ok = QProcess::startDetached(cmd.program, cmd.args);
    if (!ok && error)
        *error = QCoreApplication::translate("Backend", "Could not start %1.").arg(cmd.program);
    return ok;
}

} // namespace

Backend::Backend(const QString &configPath, FilePicker *picker, Keyring *keyring,
                 Translator *translator, QObject *parent)
    : QObject(parent),
      m_configPath(configPath.isEmpty() ? defaultConfigPath() : configPath),
      m_picker(picker),
      m_keyring(keyring),
      m_translator(translator),
      m_toolFinder(defaultToolFinder()),
      m_launchRunner(defaultRunLaunch) {
    QString loadError;
    if (!loadConnectionsJson(m_configPath, &m_connections, &loadError))
        setRawError(loadError);

    if (m_picker) {
        connect(m_picker, &FilePicker::importSelected, this, [this](const QUrl &url) {
            if (url.isLocalFile())
                importFromPath(url.toLocalFile());
        });
        connect(m_picker, &FilePicker::exportSelected, this, [this](const QUrl &url) {
            if (url.isLocalFile())
                exportToPath(url.toLocalFile());
        });
        connect(m_picker, &FilePicker::failed, this, [this](const QString &msg) {
            setRawError(msg);
        });
    }

    if (m_translator)
        connect(m_translator, &Translator::changed, this, &Backend::refreshStatusText);

    rebuildView();
}

Backend::~Backend() = default;

void Backend::setToolFinder(ToolFinder finder) {
    m_toolFinder = finder ? std::move(finder) : defaultToolFinder();
}

void Backend::setLaunchRunner(LaunchRunner runner) {
    m_launchRunner = runner ? std::move(runner) : defaultRunLaunch;
}

void Backend::setProbeTimeoutMs(int timeoutMs) {
    m_probeTimeoutMs = qMax(100, timeoutMs);
}

void Backend::loadDemoData() {
    m_demoMode = true;
    m_connections = demoConnections();
    // Seed realistic probe statuses for the showcase screenshot without touching the network.
    const QList<int> fakeLatencies{12, 18, 6, -1, 4, 9, 24, -1, 3};
    for (int i = 0; i < m_connections.size() && i < fakeLatencies.size(); ++i) {
        ProbeInfo info;
        if (fakeLatencies[i] >= 0) {
            info.state = ProbeState::Online;
            info.latencyMs = fakeLatencies[i];
        } else {
            info.state = (i == 3) ? ProbeState::Offline : ProbeState::Unknown;
        }
        m_probes.insert(m_connections[i].id, info);
    }
    m_selectedId.clear();
    rebuildView();
}

int Backend::indexById(const QString &id) const {
    for (int i = 0; i < m_connections.size(); ++i) {
        if (m_connections[i].id == id)
            return i;
    }
    return -1;
}

int Backend::favoriteCount() const {
    int count = 0;
    for (const Connection &c : m_connections) {
        if (c.favorite)
            ++count;
    }
    return count;
}

int Backend::recentCount() const {
    int count = 0;
    for (const Connection &c : m_connections) {
        if (!c.lastConnected.isEmpty())
            ++count;
    }
    return count;
}

QVariantMap Backend::selectedConnection() const {
    const int idx = indexById(m_selectedId);
    if (idx < 0)
        return {};
    QVariantMap map = m_connections[idx].toVariantMap();
    const ProbeInfo probe = m_probes.value(m_selectedId);
    map.insert(QStringLiteral("probeState"), probeStateString(static_cast<int>(probe.state)));
    map.insert(QStringLiteral("latencyMs"), probe.latencyMs);
    return map;
}

QVariantMap Backend::availableTools() const {
    const bool hasFreeRdp = !m_toolFinder(QStringLiteral("sdl-freerdp3")).isEmpty()
        || !m_toolFinder(QStringLiteral("xfreerdp3")).isEmpty()
        || !m_toolFinder(QStringLiteral("wlfreerdp3")).isEmpty()
        || !m_toolFinder(QStringLiteral("xfreerdp")).isEmpty();
    const bool hasSsh = !m_toolFinder(QStringLiteral("ssh")).isEmpty();
    const bool hasVnc = !m_toolFinder(QStringLiteral("vncviewer")).isEmpty()
        || !m_toolFinder(QStringLiteral("xtigervncviewer")).isEmpty()
        || !m_toolFinder(QStringLiteral("gvncviewer")).isEmpty()
        || !m_toolFinder(QStringLiteral("remmina")).isEmpty();
    const bool hasWeb = !m_toolFinder(QStringLiteral("omarchy-launch-webapp")).isEmpty()
        || !m_toolFinder(QStringLiteral("omarchy-launch-browser")).isEmpty()
        || !m_toolFinder(QStringLiteral("xdg-open")).isEmpty();
    const bool hasKeyring = !m_toolFinder(QStringLiteral("secret-tool")).isEmpty();
    return {
        {QStringLiteral("ssh"), hasSsh},
        {QStringLiteral("rdp"), hasFreeRdp},
        {QStringLiteral("vnc"), hasVnc},
        {QStringLiteral("web"), hasWeb},
        {QStringLiteral("keyring"), hasKeyring},
    };
}

void Backend::pushUndoSnapshot() {
    m_undoStack.append(m_connections);
    if (m_undoStack.size() > kMaxUndoSnapshots)
        m_undoStack.removeFirst();
    m_redoStack.clear();
    emit historyChanged();
}

bool Backend::save(bool reportError) {
    if (m_demoMode)
        return true;
    QString err;
    if (!saveConnectionsJson(m_configPath, m_connections, &err)) {
        if (reportError)
            setRawError(err);
        return false;
    }
    return true;
}

void Backend::rebuildView() {
    // Group counts reflect all connections regardless of current search/protocol filters.
    QMap<QString, int> groupCounts;
    for (const Connection &c : m_connections) {
        const QString g = c.group.isEmpty() ? QString() : c.group;
        if (!g.isEmpty())
            ++groupCounts[g];
    }
    m_groups.clear();
    for (auto it = groupCounts.begin(); it != groupCounts.end(); ++it) {
        m_groups.append(QVariantMap{
            {QStringLiteral("name"), it.key()},
            {QStringLiteral("count"), it.value()},
        });
    }

    QList<Connection> filtered;
    for (const Connection &c : m_connections) {
        if (m_protocolFilter != QStringLiteral("all") && c.protocol != m_protocolFilter)
            continue;
        if (m_groupFilter == QStringLiteral("__favorites__") && !c.favorite)
            continue;
        if (m_groupFilter == QStringLiteral("__recent__") && c.lastConnected.isEmpty())
            continue;
        if (m_groupFilter != QStringLiteral("__all__")
            && m_groupFilter != QStringLiteral("__favorites__")
            && m_groupFilter != QStringLiteral("__recent__")
            && c.group != m_groupFilter) {
            continue;
        }
        if (!c.matchesSearch(m_searchQuery))
            continue;
        filtered.append(c);
    }

    std::sort(filtered.begin(), filtered.end(), [this](const Connection &a, const Connection &b) {
        if (m_sortMode == QStringLiteral("recent") || m_groupFilter == QStringLiteral("__recent__")) {
            if (a.lastConnected != b.lastConnected)
                return a.lastConnected > b.lastConnected;
        } else if (m_sortMode == QStringLiteral("protocol")) {
            if (a.protocol != b.protocol)
                return a.protocol < b.protocol;
        } else if (m_sortMode == QStringLiteral("group")) {
            if (a.group != b.group)
                return a.group.compare(b.group, Qt::CaseInsensitive) < 0;
        }
        if (a.favorite != b.favorite && m_sortMode == QStringLiteral("name"))
            return a.favorite && !b.favorite;
        const int cmp = a.name.compare(b.name, Qt::CaseInsensitive);
        return cmp != 0 ? cmp < 0 : a.id < b.id;
    });

    m_filtered.clear();
    m_filtered.reserve(filtered.size());
    bool selectedVisible = false;
    for (const Connection &c : filtered) {
        QVariantMap map = c.toVariantMap();
        const ProbeInfo probe = m_probes.value(c.id);
        map.insert(QStringLiteral("probeState"), probeStateString(static_cast<int>(probe.state)));
        map.insert(QStringLiteral("latencyMs"), probe.latencyMs);
        m_filtered.append(map);
        if (c.id == m_selectedId)
            selectedVisible = true;
    }

    const QString prevSelected = m_selectedId;
    if (!selectedVisible) {
        m_selectedId = filtered.isEmpty() ? QString() : filtered.first().id;
    }

    emit connectionsChanged();
    if (prevSelected != m_selectedId || selectedVisible)
        emit selectionChanged();
}

void Backend::setSelectedId(const QString &id) {
    if (m_selectedId == id)
        return;
    m_selectedId = id;
    emit selectionChanged();
}

void Backend::selectRelative(int delta) {
    if (m_filtered.isEmpty())
        return;
    int current = 0;
    for (int i = 0; i < m_filtered.size(); ++i) {
        if (m_filtered[i].toMap().value(QStringLiteral("id")).toString() == m_selectedId) {
            current = i;
            break;
        }
    }
    const int next = qBound(0, current + delta, static_cast<int>(m_filtered.size()) - 1);
    setSelectedId(m_filtered[next].toMap().value(QStringLiteral("id")).toString());
}

void Backend::setSearchQuery(const QString &query) {
    if (m_searchQuery == query)
        return;
    m_searchQuery = query;
    emit filterChanged();
    rebuildView();
}

void Backend::setProtocolFilter(const QString &protocol) {
    const QString normalized = protocol.isEmpty() ? QStringLiteral("all") : protocol.toLower();
    if (m_protocolFilter == normalized)
        return;
    m_protocolFilter = normalized;
    emit filterChanged();
    rebuildView();
}

void Backend::setGroupFilter(const QString &group) {
    const QString normalized = group.isEmpty() ? QStringLiteral("__all__") : group;
    if (m_groupFilter == normalized)
        return;
    m_groupFilter = normalized;
    emit filterChanged();
    rebuildView();
}

void Backend::setSortMode(const QString &mode) {
    if (m_sortMode == mode)
        return;
    m_sortMode = mode;
    emit filterChanged();
    rebuildView();
}

void Backend::clearFilters() {
    m_searchQuery.clear();
    m_protocolFilter = QStringLiteral("all");
    m_groupFilter = QStringLiteral("__all__");
    emit filterChanged();
    rebuildView();
}

QString Backend::addConnection(const QVariantMap &data, const QString &password) {
    Connection c = Connection::fromVariantMap(data);
    if (c.probeHost().isEmpty()) {
        setRawError(tr("Host cannot be empty."));
        return {};
    }
    c.id = Connection::newId();
    c.hasKeyringPassword = false;

    pushUndoSnapshot();
    m_connections.append(c);
    m_selectedId = c.id;
    save();
    rebuildView();
    setStatus(StatusKind::Added, false, {c.name});

    if (!password.isEmpty() && m_keyring && !m_demoMode) {
        const QString id = c.id;
        m_keyring->store(id, c.name, password, [this, id](bool ok, const QString &err) {
            if (!ok) {
                setRawError(err);
                return;
            }
            const int idx = indexById(id);
            if (idx >= 0) {
                m_connections[idx].hasKeyringPassword = true;
                save();
                rebuildView();
                setStatus(StatusKind::KeyringSaved, false, {m_connections[idx].name});
            }
        });
    }
    return c.id;
}

bool Backend::updateConnection(const QString &id, const QVariantMap &data,
                               const QString &password, bool removePassword) {
    const int idx = indexById(id);
    if (idx < 0)
        return false;

    Connection updated = Connection::fromVariantMap(data, m_connections[idx]);
    if (updated.probeHost().isEmpty()) {
        setRawError(tr("Host cannot be empty."));
        return false;
    }

    pushUndoSnapshot();
    const bool hostChanged = (updated.probeHost() != m_connections[idx].probeHost())
        || (updated.effectivePort() != m_connections[idx].effectivePort());
    m_connections[idx] = updated;
    if (hostChanged)
        m_probes.remove(id);
    save();
    rebuildView();
    setStatus(StatusKind::Updated, false, {updated.name});

    if (m_keyring && !m_demoMode) {
        if (removePassword) {
            m_keyring->remove(id, [this, id](bool ok, const QString &err) {
                if (!ok) {
                    setRawError(err);
                    return;
                }
                const int i = indexById(id);
                if (i >= 0) {
                    m_connections[i].hasKeyringPassword = false;
                    save();
                    rebuildView();
                    setStatus(StatusKind::KeyringRemoved, false, {m_connections[i].name});
                }
            });
        } else if (!password.isEmpty()) {
            m_keyring->store(id, updated.name, password, [this, id](bool ok, const QString &err) {
                if (!ok) {
                    setRawError(err);
                    return;
                }
                const int i = indexById(id);
                if (i >= 0) {
                    m_connections[i].hasKeyringPassword = true;
                    save();
                    rebuildView();
                    setStatus(StatusKind::KeyringSaved, false, {m_connections[i].name});
                }
            });
        }
    }
    return true;
}

bool Backend::deleteConnection(const QString &id) {
    const int idx = indexById(id);
    if (idx < 0)
        return false;

    const QString name = m_connections[idx].name;
    const bool hadPassword = m_connections[idx].hasKeyringPassword;
    pushUndoSnapshot();
    m_connections.removeAt(idx);
    m_probes.remove(id);
    save();
    rebuildView();
    setStatus(StatusKind::Deleted, false, {name});

    if (hadPassword && m_keyring && !m_demoMode) {
        m_keyring->remove(id, [](bool, const QString &) {});
    }
    return true;
}

QString Backend::duplicateConnection(const QString &id) {
    const int idx = indexById(id);
    if (idx < 0)
        return {};

    Connection copy = m_connections[idx];
    copy.id = Connection::newId();
    copy.name = tr("%1 (copy)").arg(copy.name);
    copy.hasKeyringPassword = false;
    copy.lastConnected.clear();

    pushUndoSnapshot();
    m_connections.append(copy);
    m_selectedId = copy.id;
    save();
    rebuildView();
    setStatus(StatusKind::Duplicated, false, {copy.name});
    return copy.id;
}

void Backend::toggleFavorite(const QString &id) {
    const int idx = indexById(id);
    if (idx < 0)
        return;
    pushUndoSnapshot();
    m_connections[idx].favorite = !m_connections[idx].favorite;
    save();
    rebuildView();
}

void Backend::undo() {
    if (m_undoStack.isEmpty())
        return;
    m_redoStack.append(m_connections);
    m_connections = m_undoStack.takeLast();
    save();
    emit historyChanged();
    rebuildView();
    setStatus(StatusKind::Undone);
}

void Backend::redo() {
    if (m_redoStack.isEmpty())
        return;
    m_undoStack.append(m_connections);
    m_connections = m_redoStack.takeLast();
    save();
    emit historyChanged();
    rebuildView();
    setStatus(StatusKind::Redone);
}

void Backend::connectSelected() {
    if (!m_selectedId.isEmpty())
        connectById(m_selectedId);
}

void Backend::launchWithPassword(const Connection &conn, const QString &password) {
    const bool useStdin = !password.isEmpty() && conn.protocol == QStringLiteral("rdp");
    const LaunchCommand cmd = buildLaunchCommand(conn, useStdin, m_toolFinder);
    if (!cmd.isValid()) {
        setRawError(cmd.error);
        return;
    }

    QString err;
    const QByteArray payload = useStdin ? (password.toUtf8() + '\n') : QByteArray();
    if (!m_launchRunner(cmd, payload, &err)) {
        setRawError(err);
        return;
    }

    const int idx = indexById(conn.id);
    if (idx >= 0) {
        m_connections[idx].lastConnected = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        save(false);
        rebuildView();
    }
    setStatus(StatusKind::Connected, false, {conn.name});
}

void Backend::connectById(const QString &id) {
    const int idx = indexById(id);
    if (idx < 0)
        return;
    const Connection conn = m_connections[idx];
    if (conn.protocol == QStringLiteral("rdp") && conn.hasKeyringPassword && m_keyring && !m_demoMode) {
        m_keyring->lookup(conn.id, [this, conn](bool ok, const QString &secret, const QString &err) {
            if (!ok) {
                setRawError(err);
                return;
            }
            launchWithPassword(conn, secret);
        });
        return;
    }
    launchWithPassword(conn, {});
}

void Backend::probeSelected() {
    const int idx = indexById(m_selectedId);
    if (idx < 0)
        return;
    if (!m_probeQueue.contains(m_selectedId))
        m_probeQueue.append(m_selectedId);
    startNextProbes();
}

void Backend::probeVisible() {
    for (const QVariant &v : m_filtered) {
        const QString id = v.toMap().value(QStringLiteral("id")).toString();
        if (!id.isEmpty() && !m_probeQueue.contains(id))
            m_probeQueue.append(id);
    }
    startNextProbes();
}

void Backend::startNextProbes() {
    while (m_probingCount < kMaxConcurrentProbes && !m_probeQueue.isEmpty()) {
        const QString id = m_probeQueue.takeFirst();
        const int idx = indexById(id);
        if (idx < 0)
            continue;
        const QString host = m_connections[idx].probeHost();
        const int port = m_connections[idx].effectivePort();
        const QString name = m_connections[idx].name;
        if (host.isEmpty() || port <= 0) {
            m_probes.insert(id, {ProbeState::Offline, -1});
            continue;
        }

        m_probes.insert(id, {ProbeState::Checking, -1});
        ++m_probingCount;
        emit probeChanged();
        rebuildView();

        auto *socket = new QTcpSocket(this);
        auto *timer = new QTimer(socket);
        auto *elapsed = new QElapsedTimer();
        auto finished = std::make_shared<bool>(false);
        timer->setSingleShot(true);

        auto complete = [this, socket, elapsed, finished, id, name](bool online) {
            if (*finished)
                return;
            *finished = true;
            const int ms = online ? static_cast<int>(elapsed->elapsed()) : -1;
            delete elapsed;
            socket->abort();
            socket->deleteLater();
            m_probes.insert(id, {online ? ProbeState::Online : ProbeState::Offline, ms});
            --m_probingCount;
            emit probeChanged();
            rebuildView();
            if (m_probingCount == 0 && m_probeQueue.isEmpty()) {
                int onlineCount = 0;
                for (const QVariant &v : m_filtered) {
                    if (v.toMap().value(QStringLiteral("probeState")).toString() == QStringLiteral("online"))
                        ++onlineCount;
                }
                if (m_filtered.size() == 1 || id == m_selectedId)
                    setStatus(StatusKind::ProbeDone, !online, {name, QString::number(ms)});
                else
                    setStatus(StatusKind::ProbeBatchDone, false, {}, onlineCount, m_filtered.size());
            }
            startNextProbes();
        };

        connect(socket, &QTcpSocket::connected, this, [complete]() { complete(true); });
        connect(socket, &QTcpSocket::errorOccurred, this, [complete](QAbstractSocket::SocketError) {
            complete(false);
        });
        connect(timer, &QTimer::timeout, this, [complete]() { complete(false); });

        elapsed->start();
        timer->start(m_probeTimeoutMs);
        socket->connectToHost(host, static_cast<quint16>(port));
    }
}

void Backend::copyTarget(const QString &id) {
    const int idx = indexById(id);
    if (idx < 0)
        return;
    const QString text = m_connections[idx].copyText();
    if (auto *clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
    setStatus(StatusKind::Copied, false, {text});
}

void Backend::openImportPicker() {
    if (!m_picker) {
        setRawError(tr("File picker is not available."));
        return;
    }
    m_picker->openImport();
}

void Backend::openExportPicker() {
    if (!m_picker) {
        setRawError(tr("File picker is not available."));
        return;
    }
    const QString suggested = QDir::home().filePath(QStringLiteral("reach-connections.json"));
    m_picker->saveExport(QUrl::fromLocalFile(suggested));
}

bool Backend::importFromPath(const QString &path) {
    QList<Connection> imported;
    ImportStats stats;
    QString err;
    if (!importConnectionsFile(path, &imported, &stats, &err)) {
        setRawError(err);
        return false;
    }
    if (imported.isEmpty()) {
        setRawError(tr("No connections found in %1.").arg(path));
        return false;
    }

    pushUndoSnapshot();
    m_connections.append(imported);
    m_selectedId = imported.first().id;
    save();
    rebuildView();
    if (stats.totalSkippedSecrets() > 0)
        setStatus(StatusKind::ImportedWithSkipped, false, {}, stats.imported, stats.totalSkippedSecrets());
    else
        setStatus(StatusKind::Imported, false, {}, stats.imported);
    return true;
}

bool Backend::exportToPath(const QString &path) {
    QString err;
    if (!saveConnectionsJson(path, m_connections, &err)) {
        setRawError(err);
        return false;
    }
    setStatus(StatusKind::Exported, false, {QFileInfo(path).fileName()}, m_connections.size());
    return true;
}

void Backend::clearStatus() {
    m_statusKind = StatusKind::None;
    m_statusIsError = false;
    m_statusArgs.clear();
    m_statusCount = 0;
    m_statusCount2 = 0;
    m_statusMessage.clear();
    emit statusChanged();
}

int Backend::defaultPortFor(const QString &protocol, bool useTls) const {
    return Connection::defaultPort(protocol, useTls);
}

void Backend::setStatus(StatusKind kind, bool isError, const QStringList &args, int count, int count2) {
    m_statusKind = kind;
    m_statusIsError = isError;
    m_statusArgs = args;
    m_statusCount = count;
    m_statusCount2 = count2;
    refreshStatusText();
}

void Backend::setRawError(const QString &message) {
    m_statusKind = StatusKind::RawError;
    m_statusIsError = true;
    m_statusArgs = {message};
    refreshStatusText();
}

void Backend::refreshStatusText() {
    switch (m_statusKind) {
    case StatusKind::None:
        m_statusMessage.clear();
        break;
    case StatusKind::Added:
        m_statusMessage = tr("Added %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Updated:
        m_statusMessage = tr("Saved %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Deleted:
        m_statusMessage = tr("Deleted %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Duplicated:
        m_statusMessage = tr("Duplicated %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Undone:
        m_statusMessage = tr("Undid last change");
        break;
    case StatusKind::Redone:
        m_statusMessage = tr("Redid change");
        break;
    case StatusKind::Connected:
        m_statusMessage = tr("Launched %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Copied:
        m_statusMessage = tr("Copied %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::Imported:
        m_statusMessage = tr("Imported %Ln connections", "", m_statusCount);
        break;
    case StatusKind::ImportedWithSkipped:
        m_statusMessage = tr("Imported %1 connections (skipped %2 stored secrets)")
                              .arg(m_statusCount)
                              .arg(m_statusCount2);
        break;
    case StatusKind::Exported:
        m_statusMessage = tr("Exported %Ln connections", "", m_statusCount);
        break;
    case StatusKind::KeyringSaved:
        m_statusMessage = tr("Stored password in keyring for %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::KeyringRemoved:
        m_statusMessage = tr("Removed keyring password for %1").arg(m_statusArgs.value(0));
        break;
    case StatusKind::ProbeDone:
        m_statusMessage = m_statusIsError
            ? tr("%1 is unreachable").arg(m_statusArgs.value(0))
            : tr("%1 reachable (%2 ms)").arg(m_statusArgs.value(0), m_statusArgs.value(1));
        break;
    case StatusKind::ProbeBatchDone:
        m_statusMessage = tr("%1 of %2 connections reachable").arg(m_statusCount).arg(m_statusCount2);
        break;
    case StatusKind::RawError:
        m_statusMessage = m_statusArgs.value(0);
        break;
    }
    emit statusChanged();
}
