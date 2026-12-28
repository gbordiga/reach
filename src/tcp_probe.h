#pragma once

#include <QString>
#include <functional>

class QObject;

inline constexpr int kMaxConcurrentTcpProbes = 16;

struct TcpProbeResult {
    enum class Outcome { Online, InvalidEndpoint, TimedOut, HostNotFound, Refused, SocketError };

    Outcome outcome;
    int latencyMs = -1;
    QString detail;

    bool online() const { return outcome == Outcome::Online; }
};

// Completion is asynchronous. Deleting the returned object or its owner cancels the probe.
QObject *startTcpProbe(QObject *owner, const QString &host, int port, int timeoutMs,
                       std::function<void(const TcpProbeResult &)> complete);
