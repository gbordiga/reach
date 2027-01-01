#pragma once

#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <functional>

class QObject;

inline constexpr int kMaxDiscoveryCidrHosts = 4096;
inline constexpr int kDiscoveryConfirmHostThreshold = 256;

struct LocalSubnet {
    QString interfaceName;
    QString cidr;
    QHostAddress network;
    int prefixLength = 24;
    int hostCount = 0;
    bool isPrivate = false;

    QVariantMap toVariantMap() const;
};

struct CidrRange {
    bool valid = false;
    QString normalizedCidr;
    QHostAddress network;
    int prefixLength = 0;
    int hostCount = 0;
    bool isPrivate = false;
    QStringList hosts;
    QString error;
};

struct ServiceFingerprint {
    int port = 0;
    QString protocol; // ssh | rdp | vnc | web | smb | rtsp | printer | industrial | winbox | other
    bool useTls = false;
    int latencyMs = -1;
    QString banner;
    QString serverHeader;
    QString httpTitle;
    QString authRealm;
    QString redirectLocation;
    QString poweredBy;
    QString cookieHint; // cookie name(s) only, never secret values
    QString tlsCn;
    QString tlsOrg;
    QString tlsIssuer;

    bool isUplinkProtocol() const;
    QString displayLabel() const;
    QVariantMap toVariantMap() const;
};

struct ClassificationResult {
    QString deviceType;    // one of Connection::deviceTypes(), or empty when generic
    QString confidence;    // high | medium | low
    QStringList evidence;  // short human-readable explanations
    QString suggestedName; // best display name (hostname / TLS CN / title / IP)
};

// Pure helpers (unit-testable offline).
bool isPrivateIpv4(const QHostAddress &addr);
QList<LocalSubnet> listLocalSubnets();
CidrRange parseCidr(const QString &input, int maxHosts = kMaxDiscoveryCidrHosts);
QList<int> parseCustomPorts(const QString &text);
QList<int> discoveryPorts(bool extendedPorts, const QList<int> &customPorts = {});
bool portUsesTlsByDefault(int port);
QString protocolForPort(int port, const QString &banner = {}, bool useTls = false);
QString normalizeMac(const QString &mac);
QString lookupOuiVendor(const QString &mac);
QHash<QString, QString> readArpTable();

QString extractHttpServerHeader(const QByteArray &rawHttpResponse);
QString extractHttpTitle(const QByteArray &rawHttpResponse);
QString extractHttpHeaderValue(const QByteArray &rawHttpResponse, const QString &headerName);
QString extractHttpCookieNames(const QByteArray &rawHttpResponse);
QString extractShortHostname(const QString &fqdn);
bool isPlausibleTitleName(const QString &title);

ClassificationResult classifyDiscoveredHost(const QString &ip,
                                            const QString &hostname,
                                            const QString &mac,
                                            const QString &vendor,
                                            const QList<ServiceFingerprint> &services);

// Asynchronous lightweight TCP + banner/TLS/HTTP probe. No authentication is ever attempted.
// Deleting the returned object or its owner cancels the probe.
QObject *startServiceFingerprintProbe(
    QObject *owner,
    const QString &ip,
    int port,
    int connectTimeoutMs,
    std::function<void(bool open, const ServiceFingerprint &fp)> complete);
