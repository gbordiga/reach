#include "discovery_service.h"

#include <QHostAddress>
#include <QHostInfo>
#include <QPointer>
#include <algorithm>
#include <memory>
#include <utility>

namespace {

int statusSortOrder(const QString &status) {
    if (status == QStringLiteral("new"))
        return 0;
    if (status == QStringLiteral("extra_port"))
        return 1;
    if (status == QStringLiteral("saved"))
        return 2;
    return 3; // hidden
}

int protocolSortOrder(const QString &protocol) {
    if (protocol == QStringLiteral("web"))
        return 0;
    if (protocol == QStringLiteral("ssh"))
        return 1;
    if (protocol == QStringLiteral("rdp"))
        return 2;
    if (protocol == QStringLiteral("vnc"))
        return 3;
    return 4;
}

QString stripTrailingDot(QString s) {
    s = s.trimmed();
    while (s.endsWith(QLatin1Char('.')))
        s.chop(1);
    return s;
}

bool isIpv4Literal(const QString &s) {
    bool ok = false;
    QHostAddress(s.trimmed()).toIPv4Address(&ok);
    return ok;
}

bool isGenericHostname(const QString &shortLower) {
    return shortLower.size() < 2
        || shortLower == QStringLiteral("localhost")
        || shortLower == QStringLiteral("_gateway")
        || shortLower == QStringLiteral("gateway")
        || shortLower == QStringLiteral("router");
}

bool existingHostMatches(const ExistingHostRef &eh,
                         const QString &ip,
                         const QString &ptrHostname,
                         const QHash<QString, QSet<QString>> &resolvedMap) {
    const QString ehHost = stripTrailingDot(eh.probeHost);
    if (ehHost.isEmpty())
        return false;
    // 1. Direct IP match.
    if (ehHost.compare(ip, Qt::CaseInsensitive) == 0)
        return true;
    // 2. Forward DNS match (saved domain name resolved to this IPv4).
    const QString ehLower = ehHost.toLower();
    if (resolvedMap.value(ehLower).contains(ip))
        return true;
    // 3. Reverse DNS (PTR) match against saved domain names (FQDN or short name).
    if (!ptrHostname.isEmpty() && !isIpv4Literal(ehHost)) {
        const QString ptrClean = stripTrailingDot(ptrHostname);
        if (ehHost.compare(ptrClean, Qt::CaseInsensitive) == 0)
            return true;
        const QString ptrShort = extractShortHostname(ptrClean).toLower();
        const QString ehShort = extractShortHostname(ehHost).toLower();
        if (!ptrShort.isEmpty() && ptrShort == ehShort && !isGenericHostname(ptrShort))
            return true;
    }
    return false;
}

quint32 ipv4SortKey(const QString &ip) {
    bool ok = false;
    const quint32 val = QHostAddress(ip).toIPv4Address(&ok);
    return ok ? val : 0xFFFFFFFFu;
}

QString formatCustomPorts(const QList<int> &ports) {
    QStringList parts;
    parts.reserve(ports.size());
    for (int p : ports)
        parts.append(QString::number(p));
    return parts.join(QStringLiteral(", "));
}

} // namespace

DiscoveryService::DiscoveryService(QObject *parent)
    : QObject(parent),
      m_probeRunner(startServiceFingerprintProbe),
      m_arpReader(readArpTable) {
    m_ptrLookup = [this](const QString &ip, std::function<void(const QString &hostname)> complete) {
        const quint64 gen = m_generation;
        const QPointer<DiscoveryService> self(this);
        QHostInfo::lookupHost(ip, this, [self, gen, ip, complete = std::move(complete)](const QHostInfo &info) {
            if (!self || self->m_generation != gen)
                return;
            QString host;
            if (info.error() == QHostInfo::NoError) {
                const QString name = stripTrailingDot(info.hostName());
                if (!name.isEmpty() && name.compare(ip, Qt::CaseInsensitive) != 0)
                    host = name;
            }
            complete(host);
        });
    };
    m_forwardLookup = [this](const QString &hostname, std::function<void(const QStringList &ips)> complete) {
        const quint64 gen = m_generation;
        const QPointer<DiscoveryService> self(this);
        QHostInfo::lookupHost(hostname, this, [self, gen, complete = std::move(complete)](const QHostInfo &info) {
            if (!self || self->m_generation != gen)
                return;
            QStringList ips;
            if (info.error() == QHostInfo::NoError) {
                for (const QHostAddress &addr : info.addresses()) {
                    bool ok = false;
                    addr.toIPv4Address(&ok);
                    if (ok)
                        ips.append(addr.toString());
                }
            }
            complete(ips);
        });
    };

    m_flushTimer.setSingleShot(true);
    m_flushTimer.setInterval(80);
    connect(&m_flushTimer, &QTimer::timeout, this, [this] {
        scheduleFlush(true);
    });

    refreshLocalSubnets();
}

DiscoveryService::~DiscoveryService() {
    ++m_generation;
    cancelActiveProbes();
}

void DiscoveryService::setProbeRunner(ProbeRunner runner) {
    m_probeRunner = runner ? std::move(runner) : ProbeRunner(startServiceFingerprintProbe);
}

void DiscoveryService::setArpReader(ArpReader reader) {
    m_arpReader = reader ? std::move(reader) : ArpReader(readArpTable);
}

void DiscoveryService::setPtrLookup(PtrLookup lookup) {
    m_ptrLookup = std::move(lookup);
}

void DiscoveryService::setForwardLookup(ForwardLookup lookup) {
    m_forwardLookup = std::move(lookup);
}

void DiscoveryService::setConnectTimeoutMs(int timeoutMs) {
    m_connectTimeoutMs = qMax(50, timeoutMs);
}

void DiscoveryService::setWorkspaceContext(const QList<ExistingHostRef> &hosts, const DiscoverySettings &settings) {
    m_existingHosts = hosts;
    m_resolvedExistingIps.clear();
    m_forwardRequestedHosts.clear();
    const bool extChanged = (m_extendedPorts != settings.extendedPorts);
    const QString portsStr = formatCustomPorts(settings.customPorts);
    const bool portsChanged = (m_customPortsText != portsStr);
    QSet<QString> normalizedIgnored;
    for (const QString &raw : settings.ignoredHosts) {
        const QString mac = normalizeMac(raw);
        if (!mac.isEmpty())
            normalizedIgnored.insert(mac);
        else if (!raw.trimmed().isEmpty())
            normalizedIgnored.insert(raw.trimmed().toLower());
    }
    const bool ignoredChanged = (m_ignoredHosts != normalizedIgnored);

    m_extendedPorts = settings.extendedPorts;
    m_customPortsText = portsStr;
    m_ignoredHosts = normalizedIgnored;

    if (extChanged || portsChanged || ignoredChanged)
        emit settingsChanged();
    if (!m_hosts.isEmpty())
        rebuildResults();
}

void DiscoveryService::setExistingHosts(const QList<ExistingHostRef> &hosts) {
    m_existingHosts = hosts;
    if (!m_hosts.isEmpty()) {
        resolveExistingHostnames();
        rebuildResults();
    }
}

DiscoverySettings DiscoveryService::currentSettings() const {
    DiscoverySettings s;
    s.extendedPorts = m_extendedPorts;
    s.customPorts = parseCustomPorts(m_customPortsText);
    s.ignoredHosts = m_ignoredHosts;
    return s;
}

QStringList DiscoveryService::ignoredHosts() const {
    QStringList list = m_ignoredHosts.values();
    std::sort(list.begin(), list.end());
    return list;
}

void DiscoveryService::setExtendedPorts(bool enabled) {
    if (m_extendedPorts == enabled)
        return;
    m_extendedPorts = enabled;
    emit settingsChanged();
}

void DiscoveryService::setCustomPortsText(const QString &text) {
    const QString trimmed = text.trimmed();
    if (m_customPortsText == trimmed)
        return;
    m_customPortsText = trimmed;
    emit settingsChanged();
}

void DiscoveryService::refreshLocalSubnets() {
    QVariantList list;
    const QList<LocalSubnet> subnets = listLocalSubnets();
    list.reserve(subnets.size());
    for (const LocalSubnet &s : subnets)
        list.append(s.toVariantMap());
    m_localSubnets = list;
    emit localSubnetsChanged();
}

QVariantMap DiscoveryService::previewCidr(const QString &cidr) const {
    const CidrRange range = parseCidr(cidr, kMaxDiscoveryCidrHosts);
    return {
        {QStringLiteral("valid"), range.valid},
        {QStringLiteral("normalizedCidr"), range.normalizedCidr},
        {QStringLiteral("hostCount"), range.hostCount},
        {QStringLiteral("isPrivate"), range.isPrivate},
        {QStringLiteral("needsConfirm"), range.valid && range.hostCount > kDiscoveryConfirmHostThreshold},
        {QStringLiteral("tooLarge"), !range.valid && range.hostCount > kMaxDiscoveryCidrHosts},
        {QStringLiteral("error"), range.error},
    };
}

bool DiscoveryService::startScan(const QString &cidr, bool extendedPorts, const QString &customPortsText) {
    const CidrRange range = parseCidr(cidr, kMaxDiscoveryCidrHosts);
    if (!range.valid) {
        setError(range.error);
        return false;
    }

    stopScan();
    clearError();

    const bool settingsDirty = (m_extendedPorts != extendedPorts)
        || (m_customPortsText != customPortsText.trimmed());
    m_extendedPorts = extendedPorts;
    m_customPortsText = customPortsText.trimmed();
    if (settingsDirty)
        emit settingsChanged();

    const QList<int> ports = discoveryPorts(m_extendedPorts, parseCustomPorts(m_customPortsText));
    m_arpTable = m_arpReader ? m_arpReader() : QHash<QString, QString>();

    m_hosts.clear();
    m_resolvedExistingIps.clear();
    m_forwardRequestedHosts.clear();
    m_remainingPortsPerHost.clear();
    m_queue.clear();
    m_queue.reserve(range.hosts.size() * ports.size());
    for (const QString &ip : range.hosts) {
        m_remainingPortsPerHost.insert(ip, ports.size());
        for (int port : ports)
            m_queue.append(qMakePair(ip, port));
    }

    m_targetCidr = range.normalizedCidr;
    m_totalTargets = m_queue.size();
    m_scannedTargets = 0;
    m_totalHosts = range.hosts.size();
    m_scannedHosts = 0;
    m_scanning = true;
    m_scanCompleted = false;
    ++m_generation;

    emit targetCidrChanged();
    emit scanningChanged();
    emit progressChanged();
    rebuildResults();

    resolveExistingHostnames();
    launchQueuedProbes();
    return true;
}

bool DiscoveryService::startScanTargets(const QStringList &targets, bool extendedPorts) {
    QStringList ips;
    QStringList domains;
    for (const QString &raw : targets) {
        const QString clean = stripTrailingDot(raw);
        if (clean.isEmpty())
            continue;
        if (isIpv4Literal(clean)) {
            if (!ips.contains(clean))
                ips.append(clean);
        } else {
            const QString lower = clean.toLower();
            if (!domains.contains(lower))
                domains.append(lower);
        }
    }
    if (ips.isEmpty() && domains.isEmpty()) {
        setError(tr("No valid hosts to scan."));
        return false;
    }

    stopScan();
    clearError();

    m_extendedPorts = extendedPorts;
    const QList<int> ports = discoveryPorts(m_extendedPorts, parseCustomPorts(m_customPortsText));
    m_arpTable = m_arpReader ? m_arpReader() : QHash<QString, QString>();
    m_hosts.clear();
    m_resolvedExistingIps.clear();
    m_forwardRequestedHosts.clear();
    m_remainingPortsPerHost.clear();
    m_queue.clear();

    auto enqueueIp = [&](const QString &ip) {
        if (m_remainingPortsPerHost.contains(ip))
            return;
        m_remainingPortsPerHost.insert(ip, ports.size());
        m_totalHosts += 1;
        m_totalTargets += ports.size();
        for (int port : ports)
            m_queue.append(qMakePair(ip, port));
    };

    m_totalTargets = 0;
    m_scannedTargets = 0;
    m_totalHosts = 0;
    m_scannedHosts = 0;
    for (const QString &ip : std::as_const(ips))
        enqueueIp(ip);

    const int totalRequested = ips.size() + domains.size();
    m_targetCidr = (totalRequested == 1)
        ? (ips.isEmpty() ? domains.constFirst() : ips.constFirst())
        : tr("%Ln hosts", "", totalRequested);
    m_scanning = true;
    m_scanCompleted = false;
    ++m_generation;

    emit targetCidrChanged();
    emit scanningChanged();
    emit progressChanged();
    rebuildResults();
    resolveExistingHostnames();

    if (domains.isEmpty()) {
        launchQueuedProbes();
        return true;
    }

    if (!m_forwardLookup) {
        if (m_queue.isEmpty())
            finishScan();
        else
            launchQueuedProbes();
        return true;
    }

    const quint64 gen = m_generation;
    const QPointer<DiscoveryService> self(this);
    auto pending = std::make_shared<int>(domains.size());
    for (const QString &domain : std::as_const(domains)) {
        m_forwardLookup(domain, [self, gen, domain, ports, pending](const QStringList &resolved) {
            if (!self || self->m_generation != gen)
                return;
            if (!resolved.isEmpty()) {
                QSet<QString> &set = self->m_resolvedExistingIps[domain];
                for (const QString &ip : resolved) {
                    set.insert(ip);
                    if (!self->m_remainingPortsPerHost.contains(ip)) {
                        self->m_remainingPortsPerHost.insert(ip, ports.size());
                        self->m_totalHosts += 1;
                        self->m_totalTargets += ports.size();
                        for (int port : ports)
                            self->m_queue.append(qMakePair(ip, port));
                    }
                }
                self->m_progressDirty = true;
            }
            *pending -= 1;
            if (!self->m_queue.isEmpty()) {
                self->launchQueuedProbes();
                self->scheduleFlush(false);
            } else if (*pending <= 0 && self->m_activeProbes.isEmpty()) {
                self->finishScan();
            }
        });
    }
    if (!m_queue.isEmpty())
        launchQueuedProbes();
    return true;
}

void DiscoveryService::resolveExistingHostnames() {
    if (!m_forwardLookup)
        return;
    const quint64 gen = m_generation;
    const QPointer<DiscoveryService> self(this);
    QSet<QString> domains;
    for (const ExistingHostRef &eh : std::as_const(m_existingHosts)) {
        const QString host = stripTrailingDot(eh.probeHost);
        if (host.isEmpty() || isIpv4Literal(host))
            continue;
        const QString key = host.toLower();
        if (!m_forwardRequestedHosts.contains(key)) {
            m_forwardRequestedHosts.insert(key);
            domains.insert(key);
        }
    }
    for (const QString &key : std::as_const(domains)) {
        m_forwardLookup(key, [self, gen, key](const QStringList &ips) {
            if (!self || self->m_generation != gen || ips.isEmpty())
                return;
            QSet<QString> &set = self->m_resolvedExistingIps[key];
            bool added = false;
            for (const QString &ip : ips) {
                if (!ip.isEmpty() && !set.contains(ip)) {
                    set.insert(ip);
                    added = true;
                }
            }
            if (added && !self->m_hosts.isEmpty()) {
                self->m_dirty = true;
                self->scheduleFlush(false);
            }
        });
    }
}

void DiscoveryService::stopScan() {
    const bool wasScanning = m_scanning;
    ++m_generation;
    m_queue.clear();
    m_remainingPortsPerHost.clear();
    cancelActiveProbes();
    m_flushTimer.stop();
    if (wasScanning) {
        m_scanning = false;
        emit scanningChanged();
    }
    if (m_dirty || m_progressDirty)
        scheduleFlush(true);
}

void DiscoveryService::clearResults() {
    stopScan();
    m_hosts.clear();
    m_scanCompleted = false;
    m_scannedTargets = 0;
    m_totalTargets = 0;
    m_scannedHosts = 0;
    m_totalHosts = 0;
    clearError();
    emit scanningChanged();
    emit progressChanged();
    rebuildResults();
}

void DiscoveryService::setHostIgnored(const QString &ip, const QString &mac, bool ignored) {
    const QString normMac = normalizeMac(mac);
    const QString normIp = ip.trimmed().toLower();
    bool changed = false;
    if (ignored) {
        const QString key = !normMac.isEmpty() ? normMac : normIp;
        if (!key.isEmpty() && !m_ignoredHosts.contains(key)) {
            m_ignoredHosts.insert(key);
            changed = true;
        }
    } else {
        if (!normMac.isEmpty() && m_ignoredHosts.remove(normMac))
            changed = true;
        if (!normIp.isEmpty() && m_ignoredHosts.remove(normIp))
            changed = true;
    }
    if (changed) {
        emit settingsChanged();
        if (!m_hosts.isEmpty())
            rebuildResults();
    }
}

void DiscoveryService::clearError() {
    if (!m_errorMessage.isEmpty()) {
        m_errorMessage.clear();
        emit errorChanged();
    }
}

void DiscoveryService::setError(const QString &msg) {
    if (m_errorMessage != msg) {
        m_errorMessage = msg;
        emit errorChanged();
    }
}

void DiscoveryService::launchQueuedProbes() {
    if (m_launching)
        return;
    m_launching = true;
    const quint64 gen = m_generation;
    while (m_scanning && m_generation == gen
           && m_activeProbes.size() < kMaxConcurrentDiscoveryProbes
           && !m_queue.isEmpty()) {
        const auto target = m_queue.takeFirst();
        const QString ip = target.first;
        const int port = target.second;
        const QPointer<DiscoveryService> self(this);
        auto slot = std::make_shared<QObject *>();
        auto done = std::make_shared<bool>(false);

        QObject *rawProbe = m_probeRunner(
            this, ip, port, m_connectTimeoutMs,
            [self, gen, ip, slot, done](bool open, const ServiceFingerprint &fp) {
                *done = true;
                if (!self || self->m_generation != gen)
                    return;
                if (*slot)
                    self->m_activeProbes.removeOne(*slot);

                ++self->m_scannedTargets;
                auto remIt = self->m_remainingPortsPerHost.find(ip);
                if (remIt != self->m_remainingPortsPerHost.end()) {
                    remIt.value() -= 1;
                    if (remIt.value() <= 0) {
                        self->m_remainingPortsPerHost.erase(remIt);
                        ++self->m_scannedHosts;
                    }
                }
                self->m_progressDirty = true;

                if (open) {
                    HostRecord &rec = self->m_hosts[ip];
                    if (rec.ip.isEmpty()) {
                        rec.ip = ip;
                        rec.mac = self->m_arpTable.value(ip);
                        rec.vendor = lookupOuiVendor(rec.mac);
                    }
                    if (fp.latencyMs >= 0 && (rec.bestLatencyMs < 0 || fp.latencyMs < rec.bestLatencyMs))
                        rec.bestLatencyMs = fp.latencyMs;

                    bool replaced = false;
                    for (ServiceFingerprint &existing : rec.services) {
                        if (existing.port == fp.port) {
                            existing = fp;
                            replaced = true;
                            break;
                        }
                    }
                    if (!replaced)
                        rec.services.append(fp);

                    if (!rec.ptrRequested && self->m_ptrLookup) {
                        rec.ptrRequested = true;
                        self->m_ptrLookup(ip, [self, gen, ip](const QString &hostname) {
                            if (!self || self->m_generation != gen || hostname.isEmpty())
                                return;
                            auto hit = self->m_hosts.find(ip);
                            if (hit != self->m_hosts.end() && hit.value().hostname != hostname) {
                                hit.value().hostname = hostname;
                                self->m_dirty = true;
                                self->scheduleFlush(false);
                            }
                        });
                    }
                    self->m_dirty = true;
                }

                if (!self->m_launching) {
                    if (self->m_queue.isEmpty() && self->m_activeProbes.isEmpty())
                        self->finishScan();
                    else {
                        self->launchQueuedProbes();
                        self->scheduleFlush(false);
                    }
                }
            });
        *slot = rawProbe;
        if (rawProbe && !*done && m_generation == gen)
            m_activeProbes.append(rawProbe);
    }
    m_launching = false;

    if (m_scanning && m_generation == gen && m_queue.isEmpty() && m_activeProbes.isEmpty())
        finishScan();
}

void DiscoveryService::scheduleFlush(bool immediate) {
    if (immediate) {
        m_flushTimer.stop();
        if (m_progressDirty) {
            m_progressDirty = false;
            emit progressChanged();
        }
        if (m_dirty) {
            m_dirty = false;
            rebuildResults();
        }
        return;
    }
    if (!m_flushTimer.isActive())
        m_flushTimer.start();
}

void DiscoveryService::cancelActiveProbes() {
    const QList<QObject *> probes = std::exchange(m_activeProbes, {});
    for (QObject *p : probes)
        delete p;
}

void DiscoveryService::finishScan() {
    m_flushTimer.stop();
    m_scanning = false;
    m_scanCompleted = true;
    m_scannedHosts = m_totalHosts;
    m_scannedTargets = m_totalTargets;
    m_progressDirty = false;
    m_dirty = false;
    emit progressChanged();
    emit scanningChanged();
    rebuildResults();
}

QString DiscoveryService::ignoreKeyFor(const QString &ip, const QString &mac) const {
    const QString normMac = normalizeMac(mac);
    return !normMac.isEmpty() ? normMac : ip.trimmed().toLower();
}

bool DiscoveryService::isHostIgnored(const QString &ip, const QString &mac) const {
    const QString normMac = normalizeMac(mac);
    if (!normMac.isEmpty() && m_ignoredHosts.contains(normMac))
        return true;
    return m_ignoredHosts.contains(ip.trimmed().toLower());
}

void DiscoveryService::rebuildResults() {
    QList<QVariantMap> built;
    built.reserve(m_hosts.size());

    int newCount = 0;
    int extraCount = 0;
    int savedCount = 0;
    int hiddenCount = 0;

    for (auto it = m_hosts.constBegin(); it != m_hosts.constEnd(); ++it) {
        const HostRecord &rec = it.value();
        QList<ServiceFingerprint> sortedServices = rec.services;
        std::sort(sortedServices.begin(), sortedServices.end(),
                  [](const ServiceFingerprint &a, const ServiceFingerprint &b) {
                      const int pa = protocolSortOrder(a.protocol);
                      const int pb = protocolSortOrder(b.protocol);
                      if (pa != pb)
                          return pa < pb;
                      if (a.protocol == QStringLiteral("web") && a.useTls != b.useTls)
                          return a.useTls > b.useTls; // Prefer HTTPS over plain HTTP.
                      return a.port < b.port;
                  });

        const ClassificationResult cls = classifyDiscoveredHost(
            rec.ip, rec.hostname, rec.mac, rec.vendor, sortedServices);

        // Cross-reference against active workspace hosts (by IP, forward DNS, or PTR reverse DNS).
        QList<ExistingHostRef> matches;
        for (const ExistingHostRef &eh : m_existingHosts) {
            if (existingHostMatches(eh, rec.ip, rec.hostname, m_resolvedExistingIps))
                matches.append(eh);
        }

        // Detect paired plain HTTP ports superseded by their HTTPS twin (80->443, 5000->5001).
        auto isSupersededHttpPort = [&](int port) {
            const int tlsTwin = (port == 80) ? 443 : (port == 5000 ? 5001 : 0);
            if (tlsTwin == 0)
                return false;
            for (const ServiceFingerprint &s : sortedServices) {
                if (s.protocol == QStringLiteral("web") && s.port == tlsTwin)
                    return true;
            }
            for (const ExistingHostRef &m : matches) {
                if (m.protocol == QStringLiteral("web") && m.port == tlsTwin)
                    return true;
            }
            return false;
        };

        QVariantList servicesList;
        QStringList uplinkProtocols;
        QStringList extraProtocols;
        QVariantList importCandidates;
        int primaryPort = 0;
        QString primaryProtocol;
        bool primaryUseTls = false;

        for (const ServiceFingerprint &svc : sortedServices) {
            const bool supersededHttp = (svc.protocol == QStringLiteral("web"))
                && !svc.useTls && isSupersededHttpPort(svc.port);
            bool alreadySaved = false;
            for (const ExistingHostRef &m : matches) {
                if (m.protocol == svc.protocol && m.port == svc.port) {
                    alreadySaved = true;
                    break;
                }
            }
            QVariantMap sm = svc.toVariantMap();
            sm.insert(QStringLiteral("alreadySaved"), alreadySaved);
            sm.insert(QStringLiteral("supersededByTls"), supersededHttp);
            servicesList.append(sm);

            if (svc.isUplinkProtocol()) {
                if (!uplinkProtocols.contains(svc.protocol))
                    uplinkProtocols.append(svc.protocol);
                if (supersededHttp)
                    continue;
                if (primaryProtocol.isEmpty()) {
                    primaryProtocol = svc.protocol;
                    primaryPort = svc.port;
                    primaryUseTls = svc.useTls;
                }
                if (!alreadySaved) {
                    if (!matches.isEmpty() && !extraProtocols.contains(svc.protocol))
                        extraProtocols.append(svc.protocol);
                    importCandidates.append(QVariantMap{
                        {QStringLiteral("ip"), rec.ip},
                        {QStringLiteral("name"), cls.suggestedName},
                        {QStringLiteral("protocol"), svc.protocol},
                        {QStringLiteral("port"), svc.port},
                        {QStringLiteral("useTls"), svc.useTls},
                        {QStringLiteral("deviceType"), cls.deviceType},
                    });
                }
            }
        }

        // Build non-destructive enrichment candidates for already-saved hosts on this IP.
        QStringList discoveredNotesLines;
        auto addNoteLine = [&](const QString &label, const QString &value) {
            const QString clean = value.trimmed();
            if (clean.isEmpty())
                return;
            const QString line = QStringLiteral("%1: %2").arg(label, clean);
            if (!discoveredNotesLines.contains(line))
                discoveredNotesLines.append(line);
        };
        addNoteLine(QStringLiteral("MAC"), rec.mac);
        addNoteLine(QStringLiteral("Vendor"), rec.vendor);
        addNoteLine(QStringLiteral("Hostname"), rec.hostname);
        for (const ServiceFingerprint &svc : sortedServices) {
            if (!svc.banner.isEmpty() && svc.banner != QStringLiteral("RDP"))
                addNoteLine(svc.protocol.toUpper(), svc.banner);
            if (!svc.tlsCn.isEmpty())
                addNoteLine(QStringLiteral("TLS CN"), svc.tlsCn);
            if (!svc.tlsOrg.isEmpty())
                addNoteLine(QStringLiteral("TLS Org"), svc.tlsOrg);
            if (!svc.serverHeader.isEmpty())
                addNoteLine(QStringLiteral("Server"), svc.serverHeader);
            if (!svc.authRealm.isEmpty())
                addNoteLine(QStringLiteral("Auth"), svc.authRealm);
            if (!svc.redirectLocation.isEmpty())
                addNoteLine(QStringLiteral("Redirect"), svc.redirectLocation);
            if (!svc.poweredBy.isEmpty())
                addNoteLine(QStringLiteral("Powered-By"), svc.poweredBy);
            if (!svc.cookieHint.isEmpty())
                addNoteLine(QStringLiteral("Cookie"), svc.cookieHint);
            if (!svc.httpTitle.isEmpty())
                addNoteLine(QStringLiteral("HTTP"), svc.httpTitle);
        }

        QVariantList enrichCandidates;
        QStringList enrichSummaryParts;
        for (const ExistingHostRef &m : matches) {
            QVariantMap patch;
            QStringList hostChanges;

            // Fill deviceType only when the user hasn't set one explicitly.
            if (!cls.deviceType.isEmpty() && m.deviceType.isEmpty()) {
                patch.insert(QStringLiteral("deviceType"), cls.deviceType);
                hostChanges.append(QStringLiteral("type→%1").arg(cls.deviceType));
            }
            // Replace bare IP / empty names with a discovered hostname/CN/title.
            const QString trimmedName = m.name.trimmed();
            const bool nameIsBare = trimmedName.isEmpty()
                || trimmedName.compare(rec.ip, Qt::CaseInsensitive) == 0
                || trimmedName.compare(m.probeHost, Qt::CaseInsensitive) == 0;
            if (nameIsBare && !cls.suggestedName.isEmpty()
                && cls.suggestedName.compare(rec.ip, Qt::CaseInsensitive) != 0) {
                patch.insert(QStringLiteral("name"), cls.suggestedName);
                hostChanges.append(QStringLiteral("name→%1").arg(cls.suggestedName));
            }
            // Append only missing fingerprint facts to notes (never duplicate existing values).
            const QString existingNotesLower = m.notes.toLower();
            QStringList notesToAdd;
            for (const QString &line : std::as_const(discoveredNotesLines)) {
                const int colon = line.indexOf(QLatin1Char(':'));
                const QString val = (colon >= 0 ? line.mid(colon + 1) : line).trimmed().toLower();
                if (!val.isEmpty() && !existingNotesLower.contains(val))
                    notesToAdd.append(line);
            }
            if (!notesToAdd.isEmpty()) {
                patch.insert(QStringLiteral("appendNotes"), notesToAdd);
                hostChanges.append(QStringLiteral("+%1 info").arg(notesToAdd.size()));
            }

            if (!patch.isEmpty()) {
                patch.insert(QStringLiteral("id"), m.id);
                patch.insert(QStringLiteral("hostName"), m.name);
                patch.insert(QStringLiteral("summary"), hostChanges.join(QStringLiteral(", ")));
                enrichCandidates.append(patch);
                for (const QString &part : std::as_const(hostChanges)) {
                    if (!enrichSummaryParts.contains(part))
                        enrichSummaryParts.append(part);
                }
            }
        }

        QString status;
        if (isHostIgnored(rec.ip, rec.mac)) {
            status = QStringLiteral("hidden");
            ++hiddenCount;
        } else if (!matches.isEmpty()) {
            if (!extraProtocols.isEmpty()) {
                status = QStringLiteral("extra_port");
                ++extraCount;
            } else {
                status = QStringLiteral("saved");
                ++savedCount;
            }
        } else {
            status = QStringLiteral("new");
            ++newCount;
        }

        QStringList portLabels;
        for (const ServiceFingerprint &svc : sortedServices)
            portLabels.append(QStringLiteral(":%1").arg(svc.port));

        built.append(QVariantMap{
            {QStringLiteral("ip"), rec.ip},
            {QStringLiteral("mac"), rec.mac},
            {QStringLiteral("ignoreKey"), ignoreKeyFor(rec.ip, rec.mac)},
            {QStringLiteral("vendor"), rec.vendor},
            {QStringLiteral("hostname"), rec.hostname},
            {QStringLiteral("name"), cls.suggestedName},
            {QStringLiteral("deviceType"), cls.deviceType},
            {QStringLiteral("confidence"), cls.confidence},
            {QStringLiteral("evidence"), cls.evidence},
            {QStringLiteral("evidenceText"), cls.evidence.join(QStringLiteral(", "))},
            {QStringLiteral("latencyMs"), rec.bestLatencyMs},
            {QStringLiteral("services"), servicesList},
            {QStringLiteral("portSummary"), portLabels.join(QStringLiteral(", "))},
            {QStringLiteral("uplinkProtocols"), uplinkProtocols},
            {QStringLiteral("extraProtocols"), extraProtocols},
            {QStringLiteral("importCandidates"), importCandidates},
            {QStringLiteral("canImport"), !importCandidates.isEmpty()},
            {QStringLiteral("enrichCandidates"), enrichCandidates},
            {QStringLiteral("canEnrich"), !enrichCandidates.isEmpty()},
            {QStringLiteral("enrichSummary"), enrichSummaryParts.join(QStringLiteral(", "))},
            {QStringLiteral("primaryProtocol"), primaryProtocol},
            {QStringLiteral("primaryPort"), primaryPort},
            {QStringLiteral("primaryUseTls"), primaryUseTls},
            {QStringLiteral("status"), status},
            {QStringLiteral("matchedHostId"), matches.isEmpty() ? QString() : matches.constFirst().id},
            {QStringLiteral("matchedHostName"), matches.isEmpty() ? QString() : matches.constFirst().name},
            {QStringLiteral("matchedHostGroup"), matches.isEmpty() ? QString() : matches.constFirst().group},
        });
    }

    std::sort(built.begin(), built.end(), [](const QVariantMap &a, const QVariantMap &b) {
        const int sa = statusSortOrder(a.value(QStringLiteral("status")).toString());
        const int sb = statusSortOrder(b.value(QStringLiteral("status")).toString());
        if (sa != sb)
            return sa < sb;
        return ipv4SortKey(a.value(QStringLiteral("ip")).toString())
             < ipv4SortKey(b.value(QStringLiteral("ip")).toString());
    });

    QVariantList out;
    out.reserve(built.size());
    for (QVariantMap &m : built)
        out.append(std::move(m));

    m_results = std::move(out);
    m_newCount = newCount;
    m_extraPortCount = extraCount;
    m_savedCount = savedCount;
    m_hiddenCount = hiddenCount;
    emit resultsChanged();
}
