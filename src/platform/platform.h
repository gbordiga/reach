#pragma once

#include <QString>
#include <QtGlobal>
#include <memory>

class FilePicker;
class Keyring;
class QKeyEvent;
class QObject;

namespace platform {

std::unique_ptr<FilePicker> createFilePicker(QObject *parent = nullptr);
std::unique_ptr<Keyring> createKeyring(QObject *parent = nullptr);

// System CA certificate bundle path for TLS verification when using OpenSSL/GnuTLS directly.
QString defaultCaCertFile();

// Interrupts a blocking socket wait/recv from another thread (e.g. shutting down a VNC session).
void interruptSocket(qintptr sock);

// Maps a platform-native scancode to an RDP Set 1 scancode, or 0 to use Qt::Key fallback.
quint32 nativeKeyEventToRdpScancode(const QKeyEvent *ev);

// Maps a platform-native virtual key to an X11 keysym, or 0 when unavailable/unsupported.
quint32 nativeVirtualKeyToX11KeySym(const QKeyEvent *ev);

} // namespace platform
