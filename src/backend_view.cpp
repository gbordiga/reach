#include "backend.h"

#include <algorithm>

namespace {

bool hostMatchesGroupFilter(const Connection &c, const QString &filter) {
    if (filter == QStringLiteral("__all__"))
        return true;
    if (filter == QStringLiteral("__favorites__"))
        return c.favorite;
    if (filter == QStringLiteral("__recent__"))
        return !c.lastConnected.isEmpty();
    if (c.group == filter)
        return true;
    return c.group.startsWith(filter + QStringLiteral(" / "));
}

QString protocolLabel(const QString &protocol) {
    return protocol == QStringLiteral("web") ? QStringLiteral("Web") : protocol.toUpper();
}

QVariantMap hostRow(const QVariant &entry) {
    QVariantMap row = entry.toMap();
    row.insert(QStringLiteral("rowType"), QStringLiteral("host"));
    return row;
}

} // namespace

void Backend::rebuildGroupTree(const WorkspaceData &ws) {
    const QString separator = QStringLiteral(" / ");
    const QStringList allPaths = ws.allGroupPaths();
    QHash<QString, QString> credentialNames;
    for (const Credential &credential : ws.credentials)
        credentialNames.insert(credential.id, credential.name);

    QHash<QString, int> directOrChildCounts;
    for (const Connection &host : ws.hosts) {
        QString path = host.group;
        while (!path.isEmpty()) {
            ++directOrChildCounts[path];
            const qsizetype sep = path.lastIndexOf(separator);
            if (sep < 0)
                break;
            path.truncate(sep);
        }
    }

    QSet<QString> hasChildrenSet;
    for (const QString &gp : allPaths) {
        const qsizetype lastSep = gp.lastIndexOf(QStringLiteral(" / "));
        if (lastSep > 0)
            hasChildrenSet.insert(gp.left(lastSep));
    }

    m_groups.clear();
    m_groupTree.clear();
    for (const QString &gp : allPaths) {
        const QStringList parts = gp.split(QStringLiteral(" / "));
        const int depth = parts.size() - 1;
        // Skip rows hidden under a collapsed ancestor.
        bool hidden = false;
        for (int i = 1; i < parts.size(); ++i) {
            const QString ancestor = parts.mid(0, i).join(QStringLiteral(" / "));
            if (m_collapsedGroups.contains(ancestor)) {
                hidden = true;
                break;
            }
        }
        const QString defCredId = ws.groupDefaultCredentialId(gp);
        const QString defCredName = credentialNames.value(defCredId);
        const QString defDeviceType = ws.groupDefaultDeviceType(gp);
        const QString effDeviceType = ws.effectiveGroupDeviceType(gp);
        const QVariantMap row{
            {QStringLiteral("name"), gp},
            {QStringLiteral("path"), gp},
            {QStringLiteral("label"), parts.last()},
            {QStringLiteral("depth"), depth},
            {QStringLiteral("count"), directOrChildCounts.value(gp)},
            {QStringLiteral("hasChildren"), hasChildrenSet.contains(gp)},
            {QStringLiteral("expanded"), !m_collapsedGroups.contains(gp)},
            {QStringLiteral("defaultCredentialId"), defCredId},
            {QStringLiteral("defaultCredentialName"), defCredName},
            {QStringLiteral("defaultDeviceType"), defDeviceType},
            {QStringLiteral("effectiveDeviceType"), effDeviceType},
            {QStringLiteral("deviceTypeInherited"), defDeviceType.isEmpty() && !effDeviceType.isEmpty()},
        };
        m_groups.append(row);
        if (!hidden)
            m_groupTree.append(row);
    }

    // Build deduplicated ungrouped device rows shown directly in the sidebar.
    struct UngroupedDevice {
        QString id;
        QString name;
        QString probeHost;
        QString protocol;
        QString effectiveDeviceType;
        bool deviceTypeInferred = false;
        int count = 0;
    };
    QList<UngroupedDevice> ungrouped;
    QHash<QString, qsizetype> ungroupedIdxByKey;
    for (const Connection &host : ws.hosts) {
        if (!host.group.isEmpty())
            continue;
        QString devKey = host.probeHost().trimmed().toLower();
        while (devKey.endsWith(QLatin1Char('.')))
            devKey.chop(1);
        const bool isLoopback = devKey.isEmpty() || devKey == QStringLiteral("localhost")
            || devKey == QStringLiteral("127.0.0.1") || devKey == QStringLiteral("::1");
        const QString mapKey = isLoopback ? (QStringLiteral("\0") + host.id) : devKey;
        if (ungroupedIdxByKey.contains(mapKey)) {
            ++ungrouped[ungroupedIdxByKey.value(mapKey)].count;
            continue;
        }
        bool inferred = false;
        const QString effType = ws.resolveDeviceType(host, &inferred);
        ungroupedIdxByKey.insert(mapKey, ungrouped.size());
        ungrouped.append(UngroupedDevice{
            host.id,
            host.name,
            host.probeHost(),
            host.protocol,
            effType,
            inferred,
            1,
        });
    }
    std::sort(ungrouped.begin(), ungrouped.end(), [](const UngroupedDevice &a, const UngroupedDevice &b) {
        const int cmp = a.name.compare(b.name, Qt::CaseInsensitive);
        return cmp != 0 ? cmp < 0 : a.id < b.id;
    });
    m_ungroupedHosts.clear();
    m_ungroupedHosts.reserve(ungrouped.size());
    for (const UngroupedDevice &d : std::as_const(ungrouped)) {
        m_ungroupedHosts.append(QVariantMap{
            {QStringLiteral("id"), d.id},
            {QStringLiteral("name"), d.name},
            {QStringLiteral("probeHost"), d.probeHost},
            {QStringLiteral("protocol"), d.protocol},
            {QStringLiteral("effectiveDeviceType"), d.effectiveDeviceType},
            {QStringLiteral("deviceTypeInferred"), d.deviceTypeInferred},
            {QStringLiteral("count"), d.count},
        });
    }
}

QList<const Connection *> Backend::filteredAndSortedHosts(const WorkspaceData &ws) const {
    QList<const Connection *> filtered;
    for (const Connection &c : ws.hosts) {
        if (m_protocolFilter != QStringLiteral("all") && c.protocol != m_protocolFilter)
            continue;
        if (m_deviceTypeFilter != QStringLiteral("all") && ws.resolveDeviceType(c) != m_deviceTypeFilter)
            continue;
        if (!hostMatchesGroupFilter(c, m_groupFilter))
            continue;
        if (!m_searchQuery.isEmpty()) {
            const ResolvedCredential resolved = ws.resolveCredential(c);
            const QString extra = resolved.credentialName + QLatin1Char(' ') + resolved.username + QLatin1Char(' ') + resolved.domain;
            if (!c.matchesSearch(m_searchQuery, extra))
                continue;
        }
        filtered.append(&c);
    }

    std::sort(filtered.begin(), filtered.end(), [this](const Connection *left, const Connection *right) {
        const Connection &a = *left;
        const Connection &b = *right;
        if (m_sortMode == QStringLiteral("recent")) {
            if (a.lastConnected != b.lastConnected)
                return a.lastConnected > b.lastConnected;
        } else if (m_sortMode == QStringLiteral("protocol")) {
            static const QStringList order = Connection::protocols();
            const qsizetype ia = order.indexOf(a.protocol);
            const qsizetype ib = order.indexOf(b.protocol);
            if (ia != ib)
                return ia < ib;
            if (m_groupFilter == QStringLiteral("__recent__") && a.lastConnected != b.lastConnected)
                return a.lastConnected > b.lastConnected;
        } else if (m_sortMode == QStringLiteral("group")) {
            if (a.group.isEmpty() != b.group.isEmpty())
                return !a.group.isEmpty();
            if (a.group != b.group) {
                const QStringList pa = a.group.split(QStringLiteral(" / "));
                const QStringList pb = b.group.split(QStringLiteral(" / "));
                const qsizetype n = qMin(pa.size(), pb.size());
                for (qsizetype i = 0; i < n; ++i) {
                    const int folded = pa[i].compare(pb[i], Qt::CaseInsensitive);
                    if (folded != 0)
                        return folded < 0;
                    if (pa[i] != pb[i])
                        return pa[i] < pb[i];
                }
                if (pa.size() != pb.size())
                    return pa.size() < pb.size();
            }
            if (m_groupFilter == QStringLiteral("__recent__") && a.lastConnected != b.lastConnected)
                return a.lastConnected > b.lastConnected;
        } else if (m_groupFilter == QStringLiteral("__recent__")) {
            if (a.lastConnected != b.lastConnected)
                return a.lastConnected > b.lastConnected;
        }
        if (a.favorite != b.favorite && (m_sortMode == QStringLiteral("name") || m_sortMode == QStringLiteral("group") || m_sortMode == QStringLiteral("protocol")))
            return a.favorite && !b.favorite;
        const int cmp = a.name.compare(b.name, Qt::CaseInsensitive);
        return cmp != 0 ? cmp < 0 : a.id < b.id;
    });
    return filtered;
}

QString Backend::hostSectionKey(const Connection &host, bool byProtocol) {
    if (byProtocol)
        return QStringLiteral("proto:") + host.protocol;
    if (host.group.isEmpty())
        return QStringLiteral("group:__ungrouped__");
    if (host.group == QStringLiteral("__ungrouped__"))
        return QStringLiteral("group-path:__ungrouped__");
    return QStringLiteral("group:") + host.group;
}

void Backend::rebuildHostRows(const WorkspaceData &ws, const QList<const Connection *> &hosts) {
    m_hostRows.clear();
    m_sectionOnlineCounts.clear();
    const bool byProtocol = m_sortMode == QStringLiteral("protocol");
    if (!byProtocol && m_sortMode != QStringLiteral("group")) {
        m_hostRows.reserve(m_filteredHosts.size());
        for (const QVariant &entry : std::as_const(m_filteredHosts))
            m_hostRows.append(hostRow(entry));
        return;
    }

    struct Section {
        QString key;
        QList<qsizetype> indexes;
        int online = 0;
    };
    QHash<QString, qsizetype> indexesByKey;
    QList<Section> sections;
    for (qsizetype i = 0; i < hosts.size(); ++i) {
        const auto &host = *hosts[i];
        const QString key = hostSectionKey(host, byProtocol);
        auto section = indexesByKey.constFind(key);
        if (section == indexesByKey.cend()) {
            const qsizetype index = sections.size();
            sections.append(Section{key, {}, 0});
            indexesByKey.insert(key, index);
            section = indexesByKey.constFind(key);
        }
        auto &bucket = sections[section.value()];
        bucket.indexes.append(i);
        if (m_probes.value(host.id).state == ProbeState::Online)
            ++bucket.online;
    }

    for (const Section &section : sections) {
        m_sectionOnlineCounts.insert(section.key, section.online);
        const auto &first = *hosts[section.indexes.first()];
        const bool expanded = !m_collapsedSections.contains(section.key);
        m_hostRows.append(QVariantMap{
            {QStringLiteral("rowType"), QStringLiteral("section")},
            {QStringLiteral("sectionKey"), section.key},
            {QStringLiteral("sectionKind"), byProtocol ? QStringLiteral("protocol") : QStringLiteral("group")},
            {QStringLiteral("label"), byProtocol ? protocolLabel(first.protocol)
                : (first.group.isEmpty() ? tr("Ungrouped") : first.group)},
            {QStringLiteral("protocol"), byProtocol ? first.protocol : QString()},
            {QStringLiteral("groupPath"), byProtocol ? QString() : first.group},
            {QStringLiteral("groupDeviceType"), byProtocol ? QString() : ws.effectiveGroupDeviceType(first.group)},
            {QStringLiteral("count"), section.indexes.size()},
            {QStringLiteral("onlineCount"), section.online},
            {QStringLiteral("expanded"), expanded},
        });
        if (expanded) {
            for (const qsizetype index : section.indexes)
                m_hostRows.append(hostRow(m_filteredHosts[index]));
        }
    }
}

void Backend::rebuildView() {
    const WorkspaceData &ws = currentWorkspace();
    rebuildGroupTree(ws);
    const auto hosts = filteredAndSortedHosts(ws);
    m_filteredHosts.clear();
    m_filteredHosts.reserve(hosts.size());
    for (const Connection *host : hosts)
        m_filteredHosts.append(hostToUiMap(*host));
    rebuildHostRows(ws, hosts);

    const QString previous = m_selectedId;
    QString firstVisible;
    bool selectedVisible = false;
    for (const QVariant &row : std::as_const(m_hostRows)) {
        const QString id = row.toMap().value(QStringLiteral("id")).toString();
        if (id.isEmpty())
            continue;
        if (firstVisible.isEmpty())
            firstVisible = id;
        if (id == m_selectedId) {
            selectedVisible = true;
            break;
        }
    }
    if (!selectedVisible)
        m_selectedId = firstVisible;

    emit connectionsChanged();
    if (previous != m_selectedId || selectedVisible)
        emit selectionChanged();
}
