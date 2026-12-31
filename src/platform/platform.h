#pragma once

#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <functional>
#include <memory>

class FilePicker;
class Keyring;
class QColor;
class QKeyEvent;
class QObject;
class QWindow;
struct Connection;
struct LaunchCommand;

namespace platform {

using ToolFinder = std::function<QString(const QString &)>;
using CommandLauncher = std::function<bool(const QString &program, const QStringList &args, QString *errorOut)>;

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

// Platform-specific launch command assembly (validation stays in the core).
bool canLaunchWeb(const ToolFinder &findTool);
LaunchCommand buildWebLaunchCommand(const Connection &connection,
                                    const QString &url,
                                    const ToolFinder &findTool);
LaunchCommand buildSshLaunchCommand(const Connection &connection,
                                    const QStringList &sshArgs,
                                    const QString &targetHost,
                                    const ToolFinder &findTool);

// Platform-specific SSH command quoting for clipboard copy text.
QString quoteShellArg(const QString &arg);

// Platform-specific package auto-update support.
bool canInstallPackageUpdate(const ToolFinder &findTool);
bool launchPackageInstaller(const QString &pkgPath,
                            const QString &tempDirPath,
                            const QString &latestVersion,
                            const ToolFinder &findTool,
                            const CommandLauncher &launcher,
                            QString *errorOut);

// Platform-specific native window chrome styling (e.g. Windows DWM caption colors & icon).
void applyNativeWindowChrome(QWindow *window, bool light, const QColor &captionColor, const QColor &textColor,
                             bool hideTitlebarIcon = false);

// Extends client content into the native titlebar area while preserving native resize,
// shadow, rounded corners, and snap behavior (no-op on platforms that do not support it).
void installIntegratedTitlebar(QWindow *window, int titlebarHeightPx);

} // namespace platform
