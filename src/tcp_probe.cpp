#include "tcp_probe.h"

#include <QElapsedTimer>
#include <QTcpSocket>
#include <QTimer>
#include <utility>

namespace {

class TcpProbe : public QObject {
public:
    TcpProbe(QObject *owner, const QString &host, int port, int timeoutMs,
             std::function<void(const TcpProbeResult &)> complete)
        : QObject(owner), m_complete(std::move(complete)) {
        connect(&m_socket, &QTcpSocket::connected, this, [this] {
            finish({TcpProbeResult::Outcome::Online, static_cast<int>(m_elapsed.elapsed()), {}});
        });
        connect(&m_socket, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError error) {
            using Outcome = TcpProbeResult::Outcome;
            if (error == QAbstractSocket::HostNotFoundError)
                finish({Outcome::HostNotFound, -1, {}});
            else if (error == QAbstractSocket::ConnectionRefusedError)
                finish({Outcome::Refused, -1, {}});
            else
                finish({Outcome::SocketError, -1, m_socket.errorString()});
        });
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            finish({TcpProbeResult::Outcome::TimedOut, -1, {}});
        });
        QTimer::singleShot(0, this, [this, host, port, timeoutMs] {
            const QString target = host.trimmed();
            if (target.isEmpty() || port < 1 || port > 65535) {
                finish({TcpProbeResult::Outcome::InvalidEndpoint, -1, {}});
                return;
            }
            m_elapsed.start();
            m_timer.start(qMax(1, timeoutMs));
            m_socket.connectToHost(target, static_cast<quint16>(port));
        });
    }

    ~TcpProbe() override {
        // A canceled socket must not call completion while its members are being destroyed.
        m_socket.disconnect(this);
    }

private:
    void finish(const TcpProbeResult &result) {
        auto complete = std::exchange(m_complete, {});
        if (!complete)
            return;
        m_timer.stop();
        m_socket.abort();
        deleteLater();
        complete(result);
    }

    QTcpSocket m_socket;
    QTimer m_timer;
    QElapsedTimer m_elapsed;
    std::function<void(const TcpProbeResult &)> m_complete;
};

} // namespace

QObject *startTcpProbe(QObject *owner, const QString &host, int port, int timeoutMs,
                       std::function<void(const TcpProbeResult &)> complete) {
    return new TcpProbe(owner, host, port, timeoutMs, std::move(complete));
}
