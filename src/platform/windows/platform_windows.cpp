#include "platform/platform.h"

#include "windows_filepicker.h"
#include "windows_keyring.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <uxtheme.h>

#include <QAbstractNativeEventFilter>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMetaObject>
#include <QPointer>
#include <QVariant>
#include <QWindow>
#include <algorithm>
#include <cmath>
#include <mutex>

namespace {

std::once_flag g_winsockInitOnce;

void ensureWinsockInitialized() {
    std::call_once(g_winsockInitOnce, []() {
        WSADATA wsa{};
        (void)WSAStartup(MAKEWORD(2, 2), &wsa);
    });
}

class IntegratedTitlebarFilter : public QAbstractNativeEventFilter {
public:
    IntegratedTitlebarFilter(QWindow *window, HWND hwnd, int titlebarHeightPx)
        : m_window(window), m_hwnd(hwnd), m_titlebarHeightPx(titlebarHeightPx) {}

    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override {
        if (eventType != "windows_generic_MSG" || !message || !m_window)
            return false;
        const auto *msg = static_cast<MSG *>(message);
        if (msg->hwnd != m_hwnd)
            return false;

        if (msg->message == WM_NCCALCSIZE && msg->wParam == TRUE) {
            if (IsZoomed(m_hwnd)) {
                auto *params = reinterpret_cast<NCCALCSIZE_PARAMS *>(msg->lParam);
                const UINT dpi = GetDpiForWindow(m_hwnd);
                const int frameX = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                const int frameY = GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                params->rgrc[0].left += frameX;
                params->rgrc[0].top += frameY;
                params->rgrc[0].right -= frameX;
                params->rgrc[0].bottom -= frameY;
            }
            if (result)
                *result = 0;
            return true;
        }

        if (msg->message == WM_NCHITTEST) {
            POINT pt{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
            if (!ScreenToClient(m_hwnd, &pt))
                return false;
            RECT rc{};
            if (!GetClientRect(m_hwnd, &rc))
                return false;

            const qreal dpr = m_window->devicePixelRatio() > 0.0 ? m_window->devicePixelRatio() : (GetDpiForWindow(m_hwnd) / 96.0);
            if (!IsZoomed(m_hwnd)) {
                const int border = std::max(4, static_cast<int>(std::lround(6.0 * dpr)));
                const bool left = pt.x < border;
                const bool right = pt.x >= rc.right - border;
                const bool top = pt.y < border;
                const bool bottom = pt.y >= rc.bottom - border;
                if (top && left) { if (result) *result = HTTOPLEFT; return true; }
                if (top && right) { if (result) *result = HTTOPRIGHT; return true; }
                if (bottom && left) { if (result) *result = HTBOTTOMLEFT; return true; }
                if (bottom && right) { if (result) *result = HTBOTTOMRIGHT; return true; }
                if (left) { if (result) *result = HTLEFT; return true; }
                if (right) { if (result) *result = HTRIGHT; return true; }
                if (top) { if (result) *result = HTTOP; return true; }
                if (bottom) { if (result) *result = HTBOTTOM; return true; }
            }

            const qreal logicalX = pt.x / dpr;
            const qreal logicalY = pt.y / dpr;
            if (logicalY >= 0.0 && logicalY < m_titlebarHeightPx) {
                QVariant canDrag = false;
                const bool invoked = QMetaObject::invokeMethod(
                    m_window.data(),
                    "isTitlebarDragPoint",
                    Qt::DirectConnection,
                    Q_RETURN_ARG(QVariant, canDrag),
                    Q_ARG(QVariant, logicalX),
                    Q_ARG(QVariant, logicalY));
                if (invoked && canDrag.toBool()) {
                    if (result)
                        *result = HTCAPTION;
                    return true;
                }
            }
            return false;
        }

        return false;
    }

private:
    QPointer<QWindow> m_window;
    HWND m_hwnd = nullptr;
    int m_titlebarHeightPx = 46;
};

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

void applyNativeWindowChrome(QWindow *window, bool light, const QColor &captionColor, const QColor &textColor,
                             bool hideTitlebarIcon) {
    if (!window || QGuiApplication::platformName() != QLatin1String("windows"))
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd)
        return;

    const BOOL darkMode = light ? FALSE : TRUE;
    constexpr DWORD kImmersiveDarkMode = 20;
    constexpr DWORD kImmersiveDarkModeLegacy = 19;
    if (FAILED(DwmSetWindowAttribute(hwnd, kImmersiveDarkMode, &darkMode, sizeof(darkMode))))
        (void)DwmSetWindowAttribute(hwnd, kImmersiveDarkModeLegacy, &darkMode, sizeof(darkMode));

    if (captionColor.isValid()) {
        const COLORREF captionRef = RGB(captionColor.red(), captionColor.green(), captionColor.blue());
        constexpr DWORD kCaptionColor = 35;
        (void)DwmSetWindowAttribute(hwnd, kCaptionColor, &captionRef, sizeof(captionRef));
    }
    if (textColor.isValid()) {
        const COLORREF textRef = RGB(textColor.red(), textColor.green(), textColor.blue());
        constexpr DWORD kTextColor = 36;
        (void)DwmSetWindowAttribute(hwnd, kTextColor, &textRef, sizeof(textRef));
    }

    if (hideTitlebarIcon) {
        // Hide the small titlebar icon with the native theme attribute while keeping
        // the app icon intact in the taskbar and Alt+Tab.
        WTA_OPTIONS options{};
        options.dwFlags = WTNCA_NODRAWICON;
        options.dwMask = WTNCA_NODRAWICON;
        (void)SetWindowThemeAttribute(hwnd, WTA_NONCLIENT, &options, sizeof(options));

        const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        const bool styleChanged = (exStyle & WS_EX_DLGMODALFRAME) == 0;
        if (styleChanged)
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle | WS_EX_DLGMODALFRAME);
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, 0);
        if (styleChanged) {
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
    }
}

void installIntegratedTitlebar(QWindow *window, int titlebarHeightPx) {
    if (!window || QGuiApplication::platformName() != QLatin1String("windows"))
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd)
        return;

    if (window->property("_uplinkIntegratedTitlebar").toBool())
        return;
    window->setProperty("_uplinkIntegratedTitlebar", true);

    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MAXIMIZEBOX | WS_MINIMIZEBOX);

    // Keep Windows 11 rounded corners and drop shadow around the borderless client area.
    constexpr DWORD kCornerPreference = 33;
    constexpr DWORD kRoundCorners = 2;
    (void)DwmSetWindowAttribute(hwnd, kCornerPreference, &kRoundCorners, sizeof(kRoundCorners));

    const MARGINS margins{0, 0, 1, 0};
    (void)DwmExtendFrameIntoClientArea(hwnd, &margins);

    auto *filter = new IntegratedTitlebarFilter(window, hwnd, titlebarHeightPx);
    QCoreApplication::instance()->installNativeEventFilter(filter);
    QObject::connect(window, &QObject::destroyed, QCoreApplication::instance(), [filter]() {
        if (auto *app = QCoreApplication::instance())
            app->removeNativeEventFilter(filter);
        delete filter;
    });

    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

} // namespace platform
