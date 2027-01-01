#include "backend.h"

#include <QHostAddress>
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

QString deviceGroupKeyForRow(const QVariantMap &row) {
    QString key = row.value(QStringLiteral("probeHost")).toString().trimmed().toLower();
    while (key.endsWith(QLatin1Char('.')))
        key.chop(1);
    return key;
}

// Stably clusters rows sharing the same probeHost within one section/slice and tags
// them with deviceGroupRole ("first" | "middle" | "last") and deviceGroupCount.
QVariantList clusterSameDeviceRows(const QVariantList &slice) {
    if (slice.size() < 2)
        return slice;
    QHash<QString, QList<qsizetype>> positions;
    QStringList order;
    for (qsizetype i = 0; i < slice.size(); ++i) {
        const QString key = deviceGroupKeyForRow(slice[i].toMap());
        if (key.isEmpty()) {
            order.append(QStringLiteral("\0%1").arg(i));
            positions.insert(order.constLast(), {i});
            continue;
        }
        if (!positions.contains(key))
            order.append(key);
        positions[key].append(i);
    }

    QVariantList out;
    out.reserve(slice.size());
    for (const QString &key : std::as_const(order)) {
        const QList<qsizetype> &idxs = positions.value(key);
        const int count = static_cast<int>(idxs.size());
        const QString parentName = slice[idxs[0]].toMap().value(QStringLiteral("name")).toString();
        for (int pos = 0; pos < count; ++pos) {
            QVariantMap row = slice[idxs[pos]].toMap();
            if (count >= 2) {
                const QString role = (pos == 0)
                    ? QStringLiteral("first")
                    : (pos == count - 1 ? QStringLiteral("last") : QStringLiteral("middle"));
                row.insert(QStringLiteral("deviceGroupRole"), role);
                row.insert(QStringLiteral("deviceGroupCount"), count);
                if (pos > 0)
                    row.insert(QStringLiteral("deviceGroupParentName"), parentName);
            }
            out.append(std::move(row));
        }
    }
    return out;
}

QString subnetKeyForHost(const Connection &c) {
    const QString target = c.probeHost().trimmed();
    bool ok = false;
    const quint32 ip = QHostAddress(target).toIPv4Address(&ok);
    if (!ok)
        return QStringLiteral("__hostnames__");
    const QHostAddress network(ip & 0xFFFFFF00u);
    return network.toString() + QStringLiteral("/24");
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

    // Build subnet (/24 buckets + hostnames) and device-type sidebar trees.
    QHash<QString, int> subnetCounts;
    QHash<QString, int> typeCounts;
    for (const Connection &host : ws.hosts) {
        ++subnetCounts[subnetKeyForHost(host)];
        const QString effType = ws.resolveDeviceType(host);
        ++typeCounts[effType.isEmpty() ? QStringLiteral("__untyped__") : effType];
    }

    QList<QPair<quint32, QVariantMap>> subnets;
    bool hasHostnames = false;
    int hostnameCount = 0;
    for (auto it = subnetCounts.constBegin(); it != subnetCounts.constEnd(); ++it) {
        if (it.key() == QStringLiteral("__hostnames__")) {
            hasHostnames = true;
            hostnameCount = it.value();
            continue;
        }
        const QString netStr = it.key().section(QLatin1Char('/'), 0, 0);
        const quint32 sortVal = QHostAddress(netStr).toIPv4Address();
        subnets.append(qMakePair(sortVal, QVariantMap{
            {QStringLiteral("key"), it.key()},
            {QStringLiteral("label"), it.key()},
            {QStringLiteral("count"), it.value()},
            {QStringLiteral("isHostnames"), false},
        }));
    }
    std::sort(subnets.begin(), subnets.end(), [](const auto &a, const auto &b) {
        return a.first < b.first;
    });
    m_subnetTree.clear();
    for (const auto &entry : std::as_const(subnets))
        m_subnetTree.append(entry.second);
    if (hasHostnames) {
        m_subnetTree.append(QVariantMap{
            {QStringLiteral("key"), QStringLiteral("__hostnames__")},
            {QStringLiteral("label"), tr("Hostnames")},
            {QStringLiteral("count"), hostnameCount},
            {QStringLiteral("isHostnames"), true},
        });
    }

    m_deviceTypeTree.clear();
    const QStringList typeOrder = Connection::deviceTypes();
    for (const QString &dt : typeOrder) {
        const int count = typeCounts.value(dt);
        if (count <= 0)
            continue;
        m_deviceTypeTree.append(QVariantMap{
            {QStringLiteral("key"), dt},
            {QStringLiteral("count"), count},
        });
    }
    if (typeCounts.value(QStringLiteral("__untyped__")) > 0) {
        m_deviceTypeTree.append(QVariantMap{
            {QStringLiteral("key"), QStringLiteral("__untyped__")},
            {QStringLiteral("count"), typeCounts.value(QStringLiteral("__untyped__"))},
        });
    }
}

QList<const Connection *> Backend::filteredAndSortedHosts(const WorkspaceData &ws) const {
    QList<const Connection *> filtered;
    for (const Connection &c : ws.hosts) {
        if (m_protocolFilter != QStringLiteral("all") && c.protocol != m_protocolFilter)
            continue;
        if (m_deviceTypeFilter != QStringLiteral("all")) {
            const QString effType = ws.resolveDeviceType(c);
            if (m_deviceTypeFilter == QStringLiteral("__untyped__")) {
                if (!effType.isEmpty())
                    continue;
            } else if (effType != m_deviceTypeFilter) {
                continue;
            }
        }
        if (!m_subnetFilter.isEmpty() && subnetKeyForHost(c) != m_subnetFilter)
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
        QVariantList flat;
        flat.reserve(m_filteredHosts.size());
        for (const QVariant &entry : std::as_const(m_filteredHosts))
            flat.append(hostRow(entry));
        m_hostRows = clusterSameDeviceRows(flat);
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
            QVariantList sectionRows;
            sectionRows.reserve(section.indexes.size());
            for (const qsizetype index : section.indexes)
                sectionRows.append(hostRow(m_filteredHosts[index]));
            if (!byProtocol)
                sectionRows = clusterSameDeviceRows(sectionRows);
            for (const QVariant &r : std::as_const(sectionRows))
                m_hostRows.append(r);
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
