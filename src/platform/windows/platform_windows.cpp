#include "platform/platform.h"

#include "windows_filepicker.h"
#include "windows_keyring.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <mutex>

namespace {

std::once_flag g_winsockInitOnce;

void ensureWinsockInitialized() {
    std::call_once(g_winsockInitOnce, []() {
        WSADATA wsa{};
        (void)WSAStartup(MAKEWORD(2, 2), &wsa);
    });
}

} // namespace

namespace platform {

std::unique_ptr<FilePicker> createFilePicker(QObject *parent) {
    return std::make_unique<WindowsFilePicker>(parent);
}

std::unique_ptr<Keyring> createKeyring(QObject *parent) {
    return std::make_unique<WindowsKeyring>(parent);
}

QString defaultCaCertFile() {
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates{
        QDir(appDir).filePath(QStringLiteral("ca-bundle.crt")),
        QDir(appDir).filePath(QStringLiteral("curl-ca-bundle.crt")),
        QDir(appDir).filePath(QStringLiteral("ssl/certs/ca-certificates.crt")),
        QDir(appDir).filePath(QStringLiteral("etc/ssl/certs/ca-certificates.crt")),
    };
    for (const QString &path : candidates) {
        if (QFileInfo::exists(path))
            return path;
    }
    return {};
}

void interruptSocket(qintptr sock) {
    ensureWinsockInitialized();
    const SOCKET winSock = static_cast<SOCKET>(sock);
    if (winSock != INVALID_SOCKET)
        ::shutdown(winSock, SD_BOTH);
}

quint32 nativeKeyEventToRdpScancode(const QKeyEvent *ev) {
    if (!ev)
        return 0;
    // Let Pause and PrintScreen use the portable Qt::Key_* fallback because
    // Windows reports multi-byte / synthetic scancodes for those keys.
    const int key = ev->key();
    if (key == Qt::Key_Pause || key == Qt::Key_Print)
        return 0;
    const quint32 native = ev->nativeScanCode();
    if ((native & 0xFFu) == 0 || (native & ~0x1FFu) != 0)
        return 0;
    // Qt's Windows QPA encodes extended keys in bit 8 (0x100), matching FreeRDP's KBDEXT.
    return native;
}

quint32 nativeVirtualKeyToX11KeySym(const QKeyEvent *) {
    // Win32 VK_* constants are not X11 keysyms; force VncCanvasItem's portable fallback.
    return 0;
}

} // namespace platform
