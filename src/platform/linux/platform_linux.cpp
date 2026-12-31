#include "platform/platform.h"

#include "portalfilepicker.h"
#include "rdpviewer.h"
#include "secret_tool_keyring.h"

#include <QFileInfo>
#include <QKeyEvent>

#include <sys/socket.h>

namespace platform {

std::unique_ptr<FilePicker> createFilePicker(QObject *parent) {
    return std::make_unique<PortalFilePicker>(parent);
}

std::unique_ptr<Keyring> createKeyring(QObject *parent) {
    return std::make_unique<SecretToolKeyring>(parent);
}

QString defaultCaCertFile() {
    static const QStringList kCandidates{
        QStringLiteral("/etc/ssl/certs/ca-certificates.crt"),
        QStringLiteral("/etc/pki/tls/certs/ca-bundle.crt"),
    };
    for (const QString &path : kCandidates) {
        if (QFileInfo::exists(path))
            return path;
    }
    return {};
}

void interruptSocket(qintptr sock) {
    if (sock >= 0)
        ::shutdown(static_cast<int>(sock), SHUT_RDWR);
}

quint32 nativeKeyEventToRdpScancode(const QKeyEvent *ev) {
    if (!ev)
        return 0;
    const quint32 native = ev->nativeScanCode();
    return native >= 8 ? RdpSession::x11KeycodeToRdpScancode(native) : 0;
}

quint32 nativeVirtualKeyToX11KeySym(const QKeyEvent *ev) {
    return ev ? static_cast<quint32>(ev->nativeVirtualKey()) : 0;
}

void applyNativeWindowChrome(QWindow *, bool, const QColor &, const QColor &, bool) {}

void installIntegratedTitlebar(QWindow *, int) {}

} // namespace platform
