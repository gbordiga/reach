#include "discovery_fingerprint.h"

#include "connection.h"

#include <QAbstractSocket>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QRegularExpression>
#include <QSet>
#include <QSslCertificate>
#include <QSslSocket>
#include <QTcpSocket>
#include <QTimer>
#include <algorithm>
#include <cstring>
#include <utility>

#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>
#elif defined(Q_OS_LINUX)
#include <arpa/inet.h>
#endif

namespace {

constexpr int kReadTimeoutMs = 450;
constexpr qint64 kMaxHttpBytes = 8192;

// Sorted compact infrastructure/homelab/enterprise OUI table (uppercase XX:XX:XX prefixes).
struct OuiEntry {
    const char *prefix;
    const char *vendor;
};

constexpr OuiEntry kOuiTable[] = {
    {"00:00:5E", "IANA"},
    {"00:04:20", "Slim Devices"},
    {"00:05:69", "VMware"},
    {"00:09:0F", "Fortinet"},
    {"00:0C:29", "VMware"},
    {"00:0C:42", "MikroTik"},
    {"00:11:32", "Synology"},
    {"00:15:5D", "Microsoft Hyper-V"},
    {"00:16:3E", "Xen / KVM"},
    {"00:17:88", "Philips Hue"},
    {"00:1B:21", "Intel"},
    {"00:1C:14", "VMware"},
    {"00:1C:42", "Parallels"},
    {"00:1E:67", "Intel"},
    {"00:24:8C", "ASUS"},
    {"00:25:90", "Supermicro"},
    {"00:50:56", "VMware"},
    {"08:00:27", "VirtualBox"},
    {"0C:80:63", "TP-Link"},
    {"14:CC:20", "TP-Link"},
    {"18:E8:29", "Ubiquiti"},
    {"24:5A:4C", "Ubiquiti"},
    {"24:5E:BE", "QNAP"},
    {"28:70:4E", "Ubiquiti"},
    {"2C:CF:67", "Raspberry Pi"},
    {"30:B5:C2", "TP-Link"},
    {"3C:22:FB", "Apple"},
    {"44:D9:E7", "Ubiquiti"},
    {"48:8F:5A", "MikroTik"},
    {"4C:5E:0C", "MikroTik"},
    {"50:C7:BF", "TP-Link"},
    {"52:54:00", "QEMU / KVM"},
    {"58:D6:1F", "Ubiquiti"},
    {"60:22:32", "Ubiquiti"},
    {"64:D1:54", "MikroTik"},
    {"68:72:51", "Ubiquiti"},
    {"70:A7:41", "Ubiquiti"},
    {"74:83:C2", "Ubiquiti"},
    {"78:8A:20", "Ubiquiti"},
    {"78:9A:18", "MikroTik"},
    {"80:2A:A8", "Ubiquiti"},
    {"88:DC:96", "EnGenius"},
    {"90:09:D0", "Synology"},
    {"94:18:82", "Aruba / HPE"},
    {"98:DA:C4", "TP-Link"},
    {"A4:2B:B0", "TP-Link"},
    {"AC:1F:6B", "Supermicro"},
    {"AC:8B:A9", "Ubiquiti"},
    {"B4:FB:E4", "Ubiquiti"},
    {"B8:27:EB", "Raspberry Pi"},
    {"B8:69:F4", "MikroTik"},
    {"BC:24:11", "Proxmox VE"},
    {"C4:AD:34", "MikroTik"},
    {"CC:2D:E0", "MikroTik"},
    {"D4:CA:6D", "MikroTik"},
    {"D8:3A:DD", "Raspberry Pi"},
    {"DC:A6:32", "Raspberry Pi"},
    {"DC:9F:DB", "Ubiquiti"},
    {"E0:63:DA", "Ubiquiti"},
    {"E4:5F:01", "Raspberry Pi"},
    {"E4:8D:8C", "MikroTik"},
    {"EC:41:18", "Dell"},
    {"F0:9F:C2", "Ubiquiti"},
    {"FC:EC:DA", "Ubiquiti"},
};

QString decodeBasicHtmlEntities(QString text) {
    for (QChar &ch : text) {
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7F)
            ch = QLatin1Char(' ');
    }
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    text.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    return text.simplified();
}

QString firstSslSubjectField(const QSslCertificate &cert, QSslCertificate::SubjectInfo field) {
    const QStringList vals = cert.subjectInfo(field);
    return vals.isEmpty() ? QString() : vals.constFirst().trimmed();
}

QString firstSslIssuerField(const QSslCertificate &cert, QSslCertificate::SubjectInfo field) {
    const QStringList vals = cert.issuerInfo(field);
    return vals.isEmpty() ? QString() : vals.constFirst().trimmed();
}

bool isGenericTitle(const QString &lower) {
    return lower.isEmpty()
        || lower == QStringLiteral("index")
        || lower == QStringLiteral("home")
        || lower == QStringLiteral("login")
        || lower == QStringLiteral("sign in")
        || lower == QStringLiteral("welcome")
        || lower == QStringLiteral("document")
        || lower == QStringLiteral("redirect")
        || lower == QStringLiteral("redirect to login")
        || lower == QStringLiteral("moved temporarily")
        || lower == QStringLiteral("moved permanently")
        || lower == QStringLiteral("loading")
        || lower == QStringLiteral("loading...")
        || lower == QStringLiteral("embedded web server")
        || lower == QStringLiteral("301 moved permanently")
        || lower == QStringLiteral("302 found")
        || lower == QStringLiteral("400 bad request")
        || lower == QStringLiteral("401 unauthorized")
        || lower == QStringLiteral("403 forbidden")
        || lower == QStringLiteral("404 not found")
        || lower == QStringLiteral("502 bad gateway")
        || lower == QStringLiteral("welcome to nginx!")
        || lower == QStringLiteral("apache2 ubuntu default page: it works")
        || lower == QStringLiteral("apache2 debian default page: it works")
        || lower == QStringLiteral("iis windows server");
}

bool isGenericCn(const QString &lower) {
    static const QRegularExpression hexHashRe(QStringLiteral("^[0-9a-f]{32,}$"));
    return lower.isEmpty()
        || lower == QStringLiteral("localhost")
        || lower.startsWith(QStringLiteral("*."))
        || lower.contains(QStringLiteral("self-signed"))
        || lower == QStringLiteral("default")
        || lower == QStringLiteral("example.com")
        || hexHashRe.match(lower).hasMatch()
        || QHostAddress(lower).protocol() != QAbstractSocket::UnknownNetworkLayerProtocol;
}

quint32 hostMaskForPrefix(int prefixLength) {
    if (prefixLength <= 0)
        return 0u;
    if (prefixLength >= 32)
        return 0xFFFFFFFFu;
    return 0xFFFFFFFFu << (32 - prefixLength);
}

QByteArray rdpX224NegotiationRequest() {
    // TPKT (4B) + X.224 CR (7B) + RDP Negotiation Request (8B) asking for PROTOCOL_SSL (0x01).
    static constexpr const unsigned char kReq[] = {
        0x03, 0x00, 0x00, 0x13, // TPKT version 3, length 19
        0x0e, 0xe0, 0x00, 0x00, 0x00, 0x00, 0x00, // X.224 CR
        0x01, 0x00, 0x08, 0x00, // TYPE_RDP_NEG_REQ, flags=0, len=8
        0x03, 0x00, 0x00, 0x00  // PROTOCOL_SSL | PROTOCOL_HYBRID
    };
    return QByteArray(reinterpret_cast<const char *>(kReq), sizeof(kReq));
}

class ServiceFingerprintProbe : public QObject {
public:
    ServiceFingerprintProbe(QObject *owner, const QString &ip, int port, int connectTimeoutMs,
                            std::function<void(bool open, const ServiceFingerprint &fp)> complete)
        : QObject(owner),
          m_ip(ip.trimmed()),
          m_port(port),
          m_useTls(portUsesTlsByDefault(port)),
          m_complete(std::move(complete)) {
        m_fp.port = m_port;
        m_fp.useTls = m_useTls;
        m_fp.protocol = protocolForPort(m_port, {}, m_useTls);

        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            if (m_opened)
                finish(true);
            else
                finish(false);
        });

        QTimer::singleShot(0, this, [this, connectTimeoutMs] {
            if (QHostAddress(m_ip).protocol() == QAbstractSocket::UnknownNetworkLayerProtocol
                || m_port < 1 || m_port > 65535) {
                finish(false);
                return;
            }
            m_elapsed.start();
            m_timer.start(qMax(100, connectTimeoutMs));

            if (m_useTls)
                startTlsProbe();
            else
                startTcpProbe();
        });
    }

    ~ServiceFingerprintProbe() override {
        if (m_tcp)
            m_tcp->disconnect(this);
        if (m_ssl)
            m_ssl->disconnect(this);
    }

private:
    void startTcpProbe() {
        m_tcp = new QTcpSocket(this);
        connect(m_tcp, &QTcpSocket::connected, this, [this] {
            m_opened = true;
            m_fp.latencyMs = static_cast<int>(m_elapsed.elapsed());
            m_timer.start(kReadTimeoutMs);

            if (m_port == 3389) {
                m_tcp->write(rdpX224NegotiationRequest());
            } else if (m_port == 80 || m_port == 5000 || m_port == 8080 || m_port == 631) {
                sendHttpRequest(m_tcp);
            }
            // SSH (22), VNC (5900), and unknown ports speak first if they have a banner.
        });
        connect(m_tcp, &QTcpSocket::readyRead, this, [this] {
            handleTcpData();
        });
        connect(m_tcp, &QTcpSocket::disconnected, this, [this] {
            finish(m_opened);
        });
        connect(m_tcp, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
            finish(m_opened);
        });
        m_tcp->connectToHost(m_ip, static_cast<quint16>(m_port));
    }

    void startTlsProbe() {
        m_ssl = new QSslSocket(this);
        m_ssl->setPeerVerifyMode(QSslSocket::VerifyNone);
        connect(m_ssl, &QSslSocket::connected, this, [this] {
            m_opened = true;
            m_fp.latencyMs = static_cast<int>(m_elapsed.elapsed());
            m_timer.start(kReadTimeoutMs + 250);
        });
        connect(m_ssl, &QSslSocket::encrypted, this, [this] {
            captureCertificate(m_ssl->peerCertificate());
            if (m_port == 3389) {
                // RDP TLS cert extracted; no HTTP request should be sent.
                finish(true);
                return;
            }
            m_timer.start(kReadTimeoutMs);
            sendHttpRequest(m_ssl);
        });
        connect(m_ssl, &QSslSocket::readyRead, this, [this] {
            m_buffer.append(m_ssl->read(kMaxHttpBytes - m_buffer.size()));
            if (m_buffer.size() >= kMaxHttpBytes || hasCompleteHttpHeadOrTitle(m_buffer)) {
                parseHttpBuffer();
                finish(true);
            }
        });
        connect(m_ssl, &QSslSocket::sslErrors, this, [this](const QList<QSslError> &) {
            if (m_ssl)
                m_ssl->ignoreSslErrors();
        });
        connect(m_ssl, &QSslSocket::disconnected, this, [this] {
            if (m_opened)
                parseHttpBuffer();
            finish(m_opened);
        });
        connect(m_ssl, &QSslSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
            if (m_opened)
                parseHttpBuffer();
            finish(m_opened);
        });
        m_ssl->connectToHostEncrypted(m_ip, static_cast<quint16>(m_port));
    }

    void sendHttpRequest(QIODevice *dev) {
        const QByteArray req = "GET / HTTP/1.0\r\nHost: " + m_ip.toLatin1()
            + "\r\nUser-Agent: Uplink-Discovery/1.0\r\nConnection: close\r\n\r\n";
        dev->write(req);
    }

    static bool hasCompleteHttpHeadOrTitle(const QByteArray &data) {
        const QByteArray lower = data.toLower();
        return lower.contains("</title>") || lower.contains("</head>");
    }

    void captureCertificate(const QSslCertificate &cert) {
        if (cert.isNull())
            return;
        m_fp.tlsCn = firstSslSubjectField(cert, QSslCertificate::CommonName);
        m_fp.tlsOrg = firstSslSubjectField(cert, QSslCertificate::Organization);
        m_fp.tlsIssuer = firstSslIssuerField(cert, QSslCertificate::CommonName);
        if (m_fp.tlsIssuer.isEmpty())
            m_fp.tlsIssuer = firstSslIssuerField(cert, QSslCertificate::Organization);
    }

    void parseHttpBuffer() {
        if (m_buffer.isEmpty())
            return;
        if (m_fp.serverHeader.isEmpty())
            m_fp.serverHeader = extractHttpServerHeader(m_buffer);
        if (m_fp.authRealm.isEmpty())
            m_fp.authRealm = extractHttpHeaderValue(m_buffer, QStringLiteral("WWW-Authenticate"));
        if (m_fp.redirectLocation.isEmpty())
            m_fp.redirectLocation = extractHttpHeaderValue(m_buffer, QStringLiteral("Location"));
        if (m_fp.poweredBy.isEmpty())
            m_fp.poweredBy = extractHttpHeaderValue(m_buffer, QStringLiteral("X-Powered-By"));
        if (m_fp.cookieHint.isEmpty())
            m_fp.cookieHint = extractHttpCookieNames(m_buffer);
        if (m_fp.httpTitle.isEmpty())
            m_fp.httpTitle = extractHttpTitle(m_buffer);
        if (m_buffer.startsWith("HTTP/")) {
            m_fp.protocol = QStringLiteral("web");
        }
    }

    void handleTcpData() {
        if (!m_tcp)
            return;
        m_buffer.append(m_tcp->read(kMaxHttpBytes - m_buffer.size()));

        if (m_port == 3389) {
            // Confirm RDP X.224 Connection Confirm.
            if (m_buffer.size() >= 7
                && static_cast<unsigned char>(m_buffer[0]) == 0x03
                && static_cast<unsigned char>(m_buffer[5]) == 0xD0) {
                m_fp.protocol = QStringLiteral("rdp");
                m_fp.banner = QStringLiteral("RDP");
                finish(true);
            }
            return;
        }

        if (m_port == 80 || m_port == 5000 || m_port == 8080 || m_port == 631) {
            if (m_buffer.size() >= kMaxHttpBytes || hasCompleteHttpHeadOrTitle(m_buffer)) {
                parseHttpBuffer();
                finish(true);
            }
            return;
        }

        // Banner protocols (SSH, VNC, or custom ports speaking SSH/RFB/HTTP).
        const int nl = m_buffer.indexOf('\n');
        if (nl >= 0 || m_buffer.size() >= 256) {
            const QString line = QString::fromUtf8(nl >= 0 ? m_buffer.left(nl) : m_buffer).trimmed();
            if (!line.isEmpty()) {
                if (line.startsWith(QStringLiteral("SSH-"), Qt::CaseInsensitive)
                    || line.startsWith(QStringLiteral("RFB "), Qt::CaseInsensitive)) {
                    m_fp.banner = line.left(120);
                    m_fp.protocol = protocolForPort(m_port, m_fp.banner, false);
                    finish(true);
                    return;
                }
                if (line.startsWith(QStringLiteral("HTTP/"), Qt::CaseInsensitive)) {
                    if (m_buffer.size() >= kMaxHttpBytes || hasCompleteHttpHeadOrTitle(m_buffer)) {
                        parseHttpBuffer();
                        finish(true);
                    }
                    return;
                }
                m_fp.banner = line.left(120);
                finish(true);
            }
        }
    }

    void finish(bool open) {
        auto complete = std::exchange(m_complete, {});
        if (!complete)
            return;
        m_timer.stop();
        if (m_tcp) {
            m_tcp->disconnect(this);
            m_tcp->abort();
        }
        if (m_ssl) {
            m_ssl->disconnect(this);
            m_ssl->abort();
        }
        if (open) {
            if (!m_buffer.isEmpty() && m_port != 3389
                && m_fp.protocol != QStringLiteral("ssh")
                && m_fp.protocol != QStringLiteral("vnc")) {
                parseHttpBuffer();
            }
            if (m_fp.protocol.isEmpty())
                m_fp.protocol = protocolForPort(m_port, m_fp.banner, m_useTls);
            if (m_fp.protocol == QStringLiteral("web") && m_port == 631)
                m_fp.protocol = QStringLiteral("printer");
        }
        deleteLater();
        complete(open, m_fp);
    }

    QString m_ip;
    int m_port = 0;
    bool m_useTls = false;
    bool m_opened = false;
    QTcpSocket *m_tcp = nullptr;
    QSslSocket *m_ssl = nullptr;
    QByteArray m_buffer;
    QTimer m_timer;
    QElapsedTimer m_elapsed;
    ServiceFingerprint m_fp;
    std::function<void(bool open, const ServiceFingerprint &fp)> m_complete;
};

} // namespace

QVariantMap LocalSubnet::toVariantMap() const {
    return {
        {QStringLiteral("interfaceName"), interfaceName},
        {QStringLiteral("cidr"), cidr},
        {QStringLiteral("prefixLength"), prefixLength},
        {QStringLiteral("hostCount"), hostCount},
        {QStringLiteral("isPrivate"), isPrivate},
        {QStringLiteral("label"),
         interfaceName.isEmpty() ? cidr : QStringLiteral("%1 (%2)").arg(cidr, interfaceName)},
    };
}

bool ServiceFingerprint::isUplinkProtocol() const {
    return protocol == QStringLiteral("ssh")
        || protocol == QStringLiteral("rdp")
        || protocol == QStringLiteral("vnc")
        || protocol == QStringLiteral("web");
}

QString ServiceFingerprint::displayLabel() const {
    if (protocol == QStringLiteral("web"))
        return QStringLiteral("%1 :%2").arg(useTls ? QStringLiteral("HTTPS") : QStringLiteral("HTTP")).arg(port);
    if (protocol == QStringLiteral("ssh"))
        return QStringLiteral("SSH :%1").arg(port);
    if (protocol == QStringLiteral("rdp"))
        return QStringLiteral("RDP :%1").arg(port);
    if (protocol == QStringLiteral("vnc"))
        return QStringLiteral("VNC :%1").arg(port);
    return QStringLiteral("%1 :%2").arg(protocol.toUpper()).arg(port);
}

QVariantMap ServiceFingerprint::toVariantMap() const {
    return {
        {QStringLiteral("port"), port},
        {QStringLiteral("protocol"), protocol},
        {QStringLiteral("useTls"), useTls},
        {QStringLiteral("latencyMs"), latencyMs},
        {QStringLiteral("banner"), banner},
        {QStringLiteral("serverHeader"), serverHeader},
        {QStringLiteral("httpTitle"), httpTitle},
        {QStringLiteral("authRealm"), authRealm},
        {QStringLiteral("redirectLocation"), redirectLocation},
        {QStringLiteral("poweredBy"), poweredBy},
        {QStringLiteral("cookieHint"), cookieHint},
        {QStringLiteral("tlsCn"), tlsCn},
        {QStringLiteral("tlsOrg"), tlsOrg},
        {QStringLiteral("tlsIssuer"), tlsIssuer},
        {QStringLiteral("isUplinkProtocol"), isUplinkProtocol()},
        {QStringLiteral("label"), displayLabel()},
    };
}

bool isPrivateIpv4(const QHostAddress &addr) {
    bool ok = false;
    const quint32 ip = addr.toIPv4Address(&ok);
    if (!ok)
        return false;
    if ((ip & 0xFF000000u) == 0x0A000000u) // 10.0.0.0/8
        return true;
    if ((ip & 0xFFF00000u) == 0xAC100000u) // 172.16.0.0/12
        return true;
    if ((ip & 0xFFFF0000u) == 0xC0A80000u) // 192.168.0.0/16
        return true;
    return false;
}

QList<LocalSubnet> listLocalSubnets() {
    QList<LocalSubnet> result;
    QSet<QString> seen;

    auto addSubnet = [&](const QString &ifaceName, quint32 netNum, int prefix) {
        // Skip host-only /32 addresses (e.g. VPN tunnel / Tailscale local IPs) and default routes.
        if (prefix <= 0 || prefix >= 32)
            return;
        const quint32 mask = hostMaskForPrefix(prefix);
        const QHostAddress network(netNum & mask);
        const QString cidr = QStringLiteral("%1/%2").arg(network.toString()).arg(prefix);
        if (seen.contains(cidr))
            return;
        seen.insert(cidr);

        LocalSubnet s;
        s.interfaceName = ifaceName;
        s.cidr = cidr;
        s.network = network;
        s.prefixLength = prefix;
        s.isPrivate = isPrivateIpv4(network);
        if (prefix == 31)
            s.hostCount = 2;
        else {
            const quint64 total = (1ULL << (32 - prefix));
            s.hostCount = total > 2 ? static_cast<int>(qMin<quint64>(total - 2, INT_MAX)) : 0;
        }
        result.append(s);
    };

    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp)
            || !flags.testFlag(QNetworkInterface::IsRunning)
            || flags.testFlag(QNetworkInterface::IsLoopBack)) {
            continue;
        }
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            const QHostAddress ip = entry.ip();
            bool ok = false;
            const quint32 ipNum = ip.toIPv4Address(&ok);
            if (!ok || ip.isLoopback() || ip.isLinkLocal())
                continue;
            addSubnet(iface.humanReadableName(), ipNum, entry.prefixLength());
        }
    }

#ifdef Q_OS_LINUX
    // Also discover routed private IPv4 subnets (e.g. corporate VPN tunnels like /24 over tun).
    QFile routes(QStringLiteral("/proc/net/route"));
    if (routes.open(QIODevice::ReadOnly | QIODevice::Text)) {
        routes.readLine(); // skip header
        static const QRegularExpression ws(QStringLiteral("\\s+"));
        while (!routes.atEnd()) {
            const QString line = QString::fromLatin1(routes.readLine()).trimmed();
            const QStringList cols = line.split(ws, Qt::SkipEmptyParts);
            if (cols.size() < 8)
                continue;
            const QString ifaceName = cols.at(0);
            if (ifaceName == QStringLiteral("lo"))
                continue;
            bool okDest = false, okMask = false;
            const quint32 destRaw = cols.at(1).toUInt(&okDest, 16);
            const quint32 maskRaw = cols.at(7).toUInt(&okMask, 16);
            if (!okDest || !okMask || maskRaw == 0)
                continue;
            const quint32 destHost = ntohl(destRaw);
            const quint32 maskHost = ntohl(maskRaw);
            int prefix = 0;
            for (int bit = 31; bit >= 0 && (maskHost & (1u << bit)); --bit)
                ++prefix;
            if (prefix < 20 || prefix > 30)
                continue;
            if (!isPrivateIpv4(QHostAddress(destHost & maskHost)))
                continue;
            addSubnet(ifaceName, destHost, prefix);
        }
    }
#endif

    std::sort(result.begin(), result.end(), [](const LocalSubnet &a, const LocalSubnet &b) {
        if (a.isPrivate != b.isPrivate)
            return a.isPrivate > b.isPrivate;
        const bool aScannable = a.prefixLength >= 20 && a.prefixLength <= 30;
        const bool bScannable = b.prefixLength >= 20 && b.prefixLength <= 30;
        if (aScannable != bScannable)
            return aScannable > bScannable;
        return a.network.toIPv4Address() < b.network.toIPv4Address();
    });
    return result;
}

CidrRange parseCidr(const QString &input, int maxHosts) {
    CidrRange out;
    const QString trimmed = input.trimmed();
    if (trimmed.isEmpty()) {
        out.error = QCoreApplication::translate("DiscoveryService", "Enter a valid IPv4 address or CIDR range (e.g. 192.168.10.0/24).");
        return out;
    }

    QString addrPart = trimmed;
    int prefix = 32;
    const int slash = trimmed.indexOf(QLatin1Char('/'));
    if (slash >= 0) {
        addrPart = trimmed.left(slash).trimmed();
        bool okPrefix = false;
        prefix = trimmed.mid(slash + 1).trimmed().toInt(&okPrefix);
        if (!okPrefix || prefix < 0 || prefix > 32) {
            out.error = QCoreApplication::translate("DiscoveryService", "Invalid CIDR prefix length (must be 0–32).");
            return out;
        }
    }

    const QHostAddress parsed(addrPart);
    bool okIp = false;
    const quint32 ipNum = parsed.toIPv4Address(&okIp);
    if (!okIp) {
        out.error = QCoreApplication::translate("DiscoveryService", "Enter a valid IPv4 address or CIDR range (e.g. 192.168.10.0/24).");
        return out;
    }

    const quint32 mask = hostMaskForPrefix(prefix);
    const quint32 netNum = ipNum & mask;
    out.network = QHostAddress(netNum);
    out.prefixLength = prefix;
    out.normalizedCidr = QStringLiteral("%1/%2").arg(out.network.toString()).arg(prefix);
    out.isPrivate = isPrivateIpv4(out.network);

    const quint64 totalAddrs = (prefix == 0) ? (1ULL << 32) : (1ULL << (32 - prefix));
    const quint64 usable = (prefix >= 31) ? totalAddrs : (totalAddrs > 2 ? totalAddrs - 2 : 0);
    if (usable == 0) {
        out.error = QCoreApplication::translate("DiscoveryService", "CIDR range contains no usable host addresses.");
        return out;
    }
    if (usable > static_cast<quint64>(qMax(1, maxHosts))) {
        out.hostCount = static_cast<int>(qMin<quint64>(usable, INT_MAX));
        out.error = QCoreApplication::translate("DiscoveryService", "Range %1 contains %2 hosts (maximum allowed is %3). Use a smaller subnet such as /24.")
                        .arg(out.normalizedCidr)
                        .arg(usable)
                        .arg(maxHosts);
        return out;
    }

    out.hostCount = static_cast<int>(usable);
    out.hosts.reserve(out.hostCount);
    const quint32 start = (prefix >= 31) ? netNum : (netNum + 1u);
    for (int i = 0; i < out.hostCount; ++i)
        out.hosts.append(QHostAddress(start + static_cast<quint32>(i)).toString());
    out.valid = true;
    return out;
}

QList<int> parseCustomPorts(const QString &text) {
    QList<int> ports;
    QSet<int> seen;
    static const QRegularExpression sep(QStringLiteral("[,;\\s]+"));
    const QStringList parts = text.split(sep, Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        bool ok = false;
        const int p = part.toInt(&ok);
        if (ok && p >= 1 && p <= 65535 && !seen.contains(p)) {
            seen.insert(p);
            ports.append(p);
        }
    }
    return ports;
}

QList<int> discoveryPorts(bool extendedPorts, const QList<int> &customPorts) {
    QList<int> ports = {22, 3389, 5900, 80, 443, 8006, 8443, 9443, 5000, 5001};
    if (extendedPorts)
        ports.append({445, 554, 631, 9100, 502, 8291});
    QSet<int> seen(ports.begin(), ports.end());
    for (int p : customPorts) {
        if (p >= 1 && p <= 65535 && !seen.contains(p)) {
            seen.insert(p);
            ports.append(p);
        }
    }
    return ports;
}

bool portUsesTlsByDefault(int port) {
    return port == 443 || port == 8006 || port == 8443 || port == 9443 || port == 5001;
}

QString protocolForPort(int port, const QString &banner, bool useTls) {
    const QString b = banner.trimmed();
    if (b.startsWith(QStringLiteral("SSH-"), Qt::CaseInsensitive))
        return QStringLiteral("ssh");
    if (b.startsWith(QStringLiteral("RFB "), Qt::CaseInsensitive))
        return QStringLiteral("vnc");
    if (b.startsWith(QStringLiteral("HTTP/"), Qt::CaseInsensitive))
        return QStringLiteral("web");

    switch (port) {
    case 22:
    case 2222:
        return QStringLiteral("ssh");
    case 3389:
    case 3390:
        return QStringLiteral("rdp");
    case 5900:
    case 5901:
    case 5902:
        return QStringLiteral("vnc");
    case 80:
    case 443:
    case 5000:
    case 5001:
    case 8006:
    case 8080:
    case 8443:
    case 9443:
        return QStringLiteral("web");
    case 445:
        return QStringLiteral("smb");
    case 554:
        return QStringLiteral("rtsp");
    case 631:
    case 9100:
        return QStringLiteral("printer");
    case 502:
        return QStringLiteral("industrial");
    case 8291:
        return QStringLiteral("winbox");
    default:
        return useTls ? QStringLiteral("web") : QStringLiteral("other");
    }
}

QString normalizeMac(const QString &mac) {
    QString hex;
    hex.reserve(12);
    for (QChar ch : mac) {
        if ((ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))
            || (ch >= QLatin1Char('a') && ch <= QLatin1Char('f'))
            || (ch >= QLatin1Char('A') && ch <= QLatin1Char('F'))) {
            hex.append(ch.toLower());
        }
    }
    if (hex.size() != 12)
        return {};
    return QStringLiteral("%1:%2:%3:%4:%5:%6")
        .arg(hex.mid(0, 2), hex.mid(2, 2), hex.mid(4, 2),
             hex.mid(6, 2), hex.mid(8, 2), hex.mid(10, 2));
}

QString lookupOuiVendor(const QString &mac) {
    const QString norm = normalizeMac(mac);
    if (norm.size() < 8)
        return {};
    const QByteArray prefix = norm.left(8).toUpper().toLatin1();
    const auto begin = std::begin(kOuiTable);
    const auto end = std::end(kOuiTable);
    const auto it = std::lower_bound(begin, end, prefix.constData(),
                                     [](const OuiEntry &entry, const char *key) {
                                         return std::strcmp(entry.prefix, key) < 0;
                                     });
    if (it != end && std::strcmp(it->prefix, prefix.constData()) == 0)
        return QString::fromLatin1(it->vendor);
    return {};
}

QHash<QString, QString> readArpTable() {
    QHash<QString, QString> table;
#ifdef Q_OS_WIN
    PMIB_IPNET_TABLE2 ipNet = nullptr;
    if (GetIpNetTable2(AF_INET, &ipNet) == NO_ERROR && ipNet) {
        for (ULONG i = 0; i < ipNet->NumEntries; ++i) {
            const MIB_IPNET_ROW2 &row = ipNet->Table[i];
            if (row.State == NlnsIncomplete || row.State == NlnsUnreachable
                || row.PhysicalAddressLength != 6) {
                continue;
            }
            const quint32 ipNum = ntohl(row.Address.Ipv4.sin_addr.S_un.S_addr);
            const QString ip = QHostAddress(ipNum).toString();
            const QString mac = QStringLiteral("%1:%2:%3:%4:%5:%6")
                .arg(row.PhysicalAddress[0], 2, 16, QLatin1Char('0'))
                .arg(row.PhysicalAddress[1], 2, 16, QLatin1Char('0'))
                .arg(row.PhysicalAddress[2], 2, 16, QLatin1Char('0'))
                .arg(row.PhysicalAddress[3], 2, 16, QLatin1Char('0'))
                .arg(row.PhysicalAddress[4], 2, 16, QLatin1Char('0'))
                .arg(row.PhysicalAddress[5], 2, 16, QLatin1Char('0'));
            if (mac != QStringLiteral("00:00:00:00:00:00") && mac != QStringLiteral("ff:ff:ff:ff:ff:ff"))
                table.insert(ip, mac);
        }
        FreeMibTable(ipNet);
    }
#elif defined(Q_OS_LINUX)
    QFile f(QStringLiteral("/proc/net/arp"));
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        f.readLine(); // skip header
        static const QRegularExpression ws(QStringLiteral("\\s+"));
        while (!f.atEnd()) {
            const QString line = QString::fromLatin1(f.readLine()).trimmed();
            const QStringList cols = line.split(ws, Qt::SkipEmptyParts);
            if (cols.size() < 4)
                continue;
            const QString ip = cols.at(0);
            const QString flags = cols.at(2);
            const QString mac = normalizeMac(cols.at(3));
            if (flags == QStringLiteral("0x0") || mac.isEmpty() || mac == QStringLiteral("00:00:00:00:00:00"))
                continue;
            table.insert(ip, mac);
        }
    }
#endif
    return table;
}

QString extractHttpHeaderValue(const QByteArray &rawHttpResponse, const QString &headerName) {
    const int headerEnd = rawHttpResponse.indexOf("\r\n\r\n");
    const QByteArray head = headerEnd >= 0 ? rawHttpResponse.left(headerEnd) : rawHttpResponse;
    const QString needle = headerName.trimmed().toLower() + QLatin1Char(':');
    const QStringList lines = QString::fromUtf8(head).split(QLatin1Char('\n'));
    for (int i = 1; i < lines.size(); ++i) {
        const QString line = lines.at(i).trimmed();
        if (line.toLower().startsWith(needle))
            return line.mid(needle.size()).trimmed().left(120);
    }
    return {};
}

QString extractHttpCookieNames(const QByteArray &rawHttpResponse) {
    const int headerEnd = rawHttpResponse.indexOf("\r\n\r\n");
    const QByteArray head = headerEnd >= 0 ? rawHttpResponse.left(headerEnd) : rawHttpResponse;
    const QString needle = QStringLiteral("set-cookie:");
    QStringList names;
    const QStringList lines = QString::fromUtf8(head).split(QLatin1Char('\n'));
    for (int i = 1; i < lines.size() && names.size() < 4; ++i) {
        const QString line = lines.at(i).trimmed();
        if (!line.toLower().startsWith(needle))
            continue;
        const QString value = line.mid(needle.size()).trimmed();
        const int eq = value.indexOf(QLatin1Char('='));
        if (eq > 0) {
            const QString name = value.left(eq).trimmed();
            if (!name.isEmpty() && !names.contains(name))
                names.append(name);
        }
    }
    return names.join(QStringLiteral(", "));
}

QString extractHttpServerHeader(const QByteArray &rawHttpResponse) {
    return extractHttpHeaderValue(rawHttpResponse, QStringLiteral("Server")).left(80);
}

QString extractHttpTitle(const QByteArray &rawHttpResponse) {
    static const QRegularExpression titleRe(
        QStringLiteral("<title[^>]*>(.*?)</title>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpressionMatch m = titleRe.match(QString::fromUtf8(rawHttpResponse));
    if (!m.hasMatch())
        return {};
    return decodeBasicHtmlEntities(m.captured(1)).left(100);
}

QString extractShortHostname(const QString &fqdn) {
    const QString trimmed = fqdn.trimmed();
    if (trimmed.isEmpty())
        return {};
    if (QHostAddress(trimmed).protocol() != QAbstractSocket::UnknownNetworkLayerProtocol)
        return {};
    return trimmed.section(QLatin1Char('.'), 0, 0).trimmed();
}

bool isPlausibleTitleName(const QString &title) {
    const QString t = title.trimmed();
    if (t.size() < 2 || t.size() > 48)
        return false;
    return !isGenericTitle(t.toLower());
}

ClassificationResult classifyDiscoveredHost(const QString &ip,
                                            const QString &hostname,
                                            const QString &mac,
                                            const QString &vendor,
                                            const QList<ServiceFingerprint> &services) {
    Q_UNUSED(mac);
    QHash<QString, int> scores;
    QHash<QString, QStringList> evidenceByType;
    QStringList globalEvidence;

    auto addScore = [&](const QString &type, int points, const QString &reason) {
        if (type.isEmpty() || points <= 0)
            return;
        scores[type] += points;
        if (!reason.isEmpty() && !evidenceByType[type].contains(reason))
            evidenceByType[type].append(reason);
    };

    auto addGlobalEvidence = [&](const QString &reason) {
        if (!reason.isEmpty() && !globalEvidence.contains(reason))
            globalEvidence.append(reason);
    };

    QString combinedText = hostname.toLower();
    QString bestCn;
    QString bestTitle;
    bool hasSsh = false;
    bool hasRdp = false;
    bool hasVnc = false;
    bool hasWeb = false;

    if (!vendor.isEmpty())
        addGlobalEvidence(QStringLiteral("OUI: %1").arg(vendor));

    const QString vendorLower = vendor.toLower();
    if (vendorLower.contains(QStringLiteral("proxmox")))
        addScore(QStringLiteral("hypervisor"), 40, QStringLiteral("OUI: %1").arg(vendor));
    else if (vendorLower.contains(QStringLiteral("vmware")))
        addScore(QStringLiteral("hypervisor"), 20, QStringLiteral("OUI: %1").arg(vendor));
    else if (vendorLower.contains(QStringLiteral("synology")) || vendorLower.contains(QStringLiteral("qnap")))
        addScore(QStringLiteral("storage"), 45, QStringLiteral("OUI: %1").arg(vendor));
    else if (vendorLower.contains(QStringLiteral("mikrotik")))
        addScore(QStringLiteral("router"), 40, QStringLiteral("OUI: %1").arg(vendor));
    else if (vendorLower.contains(QStringLiteral("fortinet")))
        addScore(QStringLiteral("firewall"), 45, QStringLiteral("OUI: %1").arg(vendor));
    else if (vendorLower.contains(QStringLiteral("ubiquiti")) || vendorLower.contains(QStringLiteral("aruba")))
        addScore(QStringLiteral("network"), 30, QStringLiteral("OUI: %1").arg(vendor));
    else if (vendorLower.contains(QStringLiteral("raspberry pi")))
        addScore(QStringLiteral("server"), 12, QStringLiteral("OUI: %1").arg(vendor));

    for (const ServiceFingerprint &svc : services) {
        const QString portReason = QStringLiteral("port %1").arg(svc.port);
        if (svc.protocol == QStringLiteral("ssh")) {
            hasSsh = true;
            addScore(QStringLiteral("server"), 12, portReason);
        } else if (svc.protocol == QStringLiteral("rdp")) {
            hasRdp = true;
            addScore(QStringLiteral("pc"), 28, portReason);
        } else if (svc.protocol == QStringLiteral("vnc")) {
            hasVnc = true;
            addScore(QStringLiteral("pc"), 18, portReason);
        } else if (svc.protocol == QStringLiteral("web")) {
            hasWeb = true;
            addScore(QStringLiteral("server"), 6, portReason);
        }

        switch (svc.port) {
        case 8006:
            addScore(QStringLiteral("hypervisor"), 55, portReason);
            break;
        case 5000:
        case 5001:
            addScore(QStringLiteral("storage"), 35, portReason);
            break;
        case 445:
            addScore(QStringLiteral("storage"), 22, portReason);
            break;
        case 9443:
            addScore(QStringLiteral("container"), 25, portReason);
            break;
        case 554:
            addScore(QStringLiteral("camera"), 55, portReason);
            break;
        case 631:
        case 9100:
            addScore(QStringLiteral("printer"), 55, portReason);
            break;
        case 502:
            addScore(QStringLiteral("industrial"), 55, portReason);
            break;
        case 8291:
            addScore(QStringLiteral("router"), 50, portReason);
            break;
        default:
            break;
        }

        if (!svc.banner.isEmpty()) {
            const QString bLower = svc.banner.toLower();
            if (bLower.contains(QStringLiteral("openssh")))
                addGlobalEvidence(QStringLiteral("OpenSSH"));
            else if (bLower.contains(QStringLiteral("dropbear"))) {
                addScore(QStringLiteral("router"), 22, QStringLiteral("Dropbear SSH"));
                addGlobalEvidence(QStringLiteral("Dropbear"));
            } else if (bLower.contains(QStringLiteral("routeros")) || bLower.contains(QStringLiteral("mikrotik"))) {
                addScore(QStringLiteral("router"), 45, QStringLiteral("RouterOS"));
            } else if (bLower.contains(QStringLiteral("cisco"))) {
                addScore(QStringLiteral("switch"), 30, QStringLiteral("Cisco SSH"));
            } else if (bLower.startsWith(QStringLiteral("rfb "))) {
                addGlobalEvidence(svc.banner.left(12));
            }
            combinedText += QLatin1Char(' ') + bLower;
        }

        if (!svc.tlsCn.isEmpty()) {
            const QString cnLower = svc.tlsCn.toLower();
            if (!isGenericCn(cnLower)) {
                addGlobalEvidence(QStringLiteral("CN=%1").arg(svc.tlsCn.left(32)));
                if (bestCn.isEmpty())
                    bestCn = svc.tlsCn;
            }
            combinedText += QLatin1Char(' ') + cnLower;
        }
        if (!svc.tlsOrg.isEmpty())
            combinedText += QLatin1Char(' ') + svc.tlsOrg.toLower();
        if (!svc.tlsIssuer.isEmpty())
            combinedText += QLatin1Char(' ') + svc.tlsIssuer.toLower();
        if (!svc.serverHeader.isEmpty()) {
            addGlobalEvidence(svc.serverHeader.left(32));
            combinedText += QLatin1Char(' ') + svc.serverHeader.toLower();
        }
        if (!svc.authRealm.isEmpty()) {
            addGlobalEvidence(QStringLiteral("Auth: %1").arg(svc.authRealm.left(32)));
            combinedText += QLatin1Char(' ') + svc.authRealm.toLower();
        }
        if (!svc.redirectLocation.isEmpty()) {
            const QString locLower = svc.redirectLocation.toLower();
            if (locLower.contains(QStringLiteral("/ui/")))
                addScore(QStringLiteral("hypervisor"), 40, QStringLiteral("Location: /ui/"));
            else if (locLower.contains(QStringLiteral("/cgi-bin/luci")))
                addScore(QStringLiteral("router"), 45, QStringLiteral("Location: /cgi-bin/luci"));
            else if (locLower.contains(QStringLiteral("/webman/")))
                addScore(QStringLiteral("storage"), 45, QStringLiteral("Location: /webman/"));
            else if (locLower.contains(QStringLiteral("/manage/")))
                addScore(QStringLiteral("network"), 30, QStringLiteral("Location: /manage/"));
            else if (locLower.contains(QStringLiteral("/webfig")))
                addScore(QStringLiteral("router"), 45, QStringLiteral("Location: /webfig"));
            combinedText += QLatin1Char(' ') + locLower;
        }
        if (!svc.poweredBy.isEmpty()) {
            addGlobalEvidence(svc.poweredBy.left(32));
            combinedText += QLatin1Char(' ') + svc.poweredBy.toLower();
        }
        if (!svc.cookieHint.isEmpty()) {
            const QString ckLower = svc.cookieHint.toLower();
            if (ckLower.contains(QStringLiteral("pveauthcookie")))
                addScore(QStringLiteral("hypervisor"), 50, QStringLiteral("Cookie: PVEAuthCookie"));
            else if (ckLower.contains(QStringLiteral("vmware_soap")))
                addScore(QStringLiteral("hypervisor"), 50, QStringLiteral("Cookie: vmware_soap_session"));
            else if (ckLower.contains(QStringLiteral("tpomada")))
                addScore(QStringLiteral("network"), 40, QStringLiteral("Cookie: TPOMADA"));
            else if (ckLower.contains(QStringLiteral("ccsrftoken")) || ckLower.contains(QStringLiteral("apscookie")))
                addScore(QStringLiteral("firewall"), 40, QStringLiteral("Cookie: FortiGate"));
            else if (ckLower.contains(QStringLiteral("qid")))
                addScore(QStringLiteral("storage"), 30, QStringLiteral("Cookie: QNAP"));
            combinedText += QLatin1Char(' ') + ckLower;
        }
        if (!svc.httpTitle.isEmpty()) {
            if (!isGenericTitle(svc.httpTitle.toLower())) {
                addGlobalEvidence(QStringLiteral("\"%1\"").arg(svc.httpTitle.left(32)));
                if (bestTitle.isEmpty() && isPlausibleTitleName(svc.httpTitle))
                    bestTitle = svc.httpTitle;
            }
            combinedText += QLatin1Char(' ') + svc.httpTitle.toLower();
        }
    }

    // Keyword scoring across combined hostname/banner/TLS/HTTP evidence.
    struct KeywordRule {
        const char *pattern;
        const char *type;
        int points;
        const char *label;
    };
    static constexpr KeywordRule kRules[] = {
        {"proxmox|pve[0-9]*|esxi[0-9]*|vcenter|xcp-ng|idrac[0-9]*|ilo[0-9]*|ipmi|xcc|lenovo\\s*xcc|imm[0-9]*", "hypervisor", 45, "hypervisor signature"},
        {"pfsense|opnsense|fortigate|sophos|firewall", "firewall", 45, "firewall signature"},
        {"nest\\s*wifi|google\\s*wifi|fritz!?box|routeros|mikrotik|openwrt|vyos|edgerouter", "router", 55, "router signature"},
        {"omadaeap|eap[0-9]+|wap[0-9]+|u6-[a-z0-9]+|u7-[a-z0-9]+|access[\\s_-]?point", "ap", 45, "access point signature"},
        {"switch|sw[-_][a-z0-9]+", "switch", 40, "switch signature"},
        {"omada|unifi|ubiquiti|cisco|aruba|juniper|tp-link", "network", 32, "network appliance"},
        {"portainer|kubernetes|k8s|docker|podman|rancher", "container", 40, "container signature"},
        {"synology|diskstation|dsm|truenas|freenas|qnap|minio", "storage", 45, "storage signature"},
        {"laserjet|officejet|cups|printer|brother|epson|canon|ricoh|web image monitor|rnp[0-9a-f]{6,}|hpic[0-9a-f]{4,}|mf[0-9]{3,}", "printer", 45, "printer signature"},
        {"frigate|nvr|cctv|hikvision|dahua|ipcam|camera", "camera", 40, "camera signature"},
        {"postgres|mysql|mariadb|mongodb|redis|influxdb", "database", 35, "database signature"},
        {"apc|ups|nut|cyberpower|cs141|generex|eaton", "ups", 40, "UPS signature"},
        {"modbus|plc|scada|siemens|s7", "industrial", 40, "industrial signature"},
        {"srv[-_][a-z0-9]+", "server", 40, "server hostname"},
    };
    for (const KeywordRule &rule : kRules) {
        const QRegularExpression re(QStringLiteral("(?:^|[^a-z0-9])(%1)(?:$|[^a-z0-9])").arg(QLatin1String(rule.pattern)));
        if (re.match(combinedText).hasMatch())
            addScore(QString::fromLatin1(rule.type), rule.points, QString::fromLatin1(rule.label));
    }

    // Reuse Connection's existing hostname heuristic as a tie-breaker/bonus.
    Connection probeConn;
    probeConn.name = extractShortHostname(hostname);
    probeConn.host = ip;
    if (hasSsh)
        probeConn.protocol = QStringLiteral("ssh");
    else if (hasRdp)
        probeConn.protocol = QStringLiteral("rdp");
    else if (hasVnc)
        probeConn.protocol = QStringLiteral("vnc");
    else if (hasWeb)
        probeConn.protocol = QStringLiteral("web");
    const QString heuristic = probeConn.inferredDeviceType();
    if (!heuristic.isEmpty())
        addScore(heuristic, 20, QStringLiteral("hostname"));

    QString bestType;
    int bestScore = 0;
    for (auto it = scores.constBegin(); it != scores.constEnd(); ++it) {
        if (it.value() > bestScore) {
            bestScore = it.value();
            bestType = it.key();
        }
    }

    ClassificationResult res;
    res.deviceType = bestType;
    if (bestScore >= 50)
        res.confidence = QStringLiteral("high");
    else if (bestScore >= 25)
        res.confidence = QStringLiteral("medium");
    else
        res.confidence = QStringLiteral("low");

    QStringList evidence = evidenceByType.value(bestType);
    for (const QString &e : globalEvidence) {
        if (evidence.size() >= 4)
            break;
        if (!evidence.contains(e))
            evidence.append(e);
    }
    res.evidence = evidence.mid(0, 4);

    // Best display name: PTR short name > non-generic TLS CN > clean HTTP title > IP.
    const QString shortHost = extractShortHostname(hostname);
    if (!shortHost.isEmpty())
        res.suggestedName = shortHost;
    else if (!bestCn.isEmpty())
        res.suggestedName = extractShortHostname(bestCn).isEmpty() ? bestCn : extractShortHostname(bestCn);
    else if (!bestTitle.isEmpty())
        res.suggestedName = bestTitle;
    else
        res.suggestedName = ip;

    return res;
}

QObject *startServiceFingerprintProbe(
    QObject *owner,
    const QString &ip,
    int port,
    int connectTimeoutMs,
    std::function<void(bool open, const ServiceFingerprint &fp)> complete) {
    return new ServiceFingerprintProbe(owner, ip, port, connectTimeoutMs, std::move(complete));
}
