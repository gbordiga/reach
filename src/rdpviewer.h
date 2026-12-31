#pragma once

#include <QImage>
#include <QMutex>
#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QVector>

#include <atomic>
#include <deque>
#include <thread>

class QPainter;
class QKeyEvent;
class QMouseEvent;
class QHoverEvent;
class QWheelEvent;
class QFocusEvent;
struct rdp_context;
struct rdp_freerdp;

class RdpSession : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString hostId READ hostId CONSTANT)
    Q_PROPERTY(QString hostName READ hostName CONSTANT)
    Q_PROPERTY(QString host READ host CONSTANT)
    Q_PROPERTY(int port READ port CONSTANT)
    Q_PROPERTY(QString username READ username NOTIFY desktopInfoChanged)
    Q_PROPERTY(QString domain READ domain NOTIFY desktopInfoChanged)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
    Q_PROPERTY(QString diagnosticLog READ diagnosticLog NOTIFY stateChanged)
    Q_PROPERTY(bool needsUsername READ needsUsername NOTIFY stateChanged)
    Q_PROPERTY(bool canSaveCredentials READ canSaveCredentials CONSTANT)
    Q_PROPERTY(bool startFullscreen READ startFullscreen CONSTANT)
    Q_PROPERTY(bool audioEnabled READ audioEnabled CONSTANT)
    Q_PROPERTY(bool ignoreCert READ ignoreCert CONSTANT)
    Q_PROPERTY(bool dynamicResolution READ dynamicResolution WRITE setDynamicResolution NOTIFY dynamicResolutionChanged)
    Q_PROPERTY(int remoteWidth READ remoteWidth NOTIFY desktopInfoChanged)
    Q_PROPERTY(int remoteHeight READ remoteHeight NOTIFY desktopInfoChanged)
    Q_PROPERTY(QString desktopName READ desktopName NOTIFY desktopInfoChanged)
    Q_PROPERTY(QString certHost READ certHost NOTIFY stateChanged)
    Q_PROPERTY(QString certSubject READ certSubject NOTIFY stateChanged)
    Q_PROPERTY(QString certIssuer READ certIssuer NOTIFY stateChanged)
    Q_PROPERTY(QString certFingerprint READ certFingerprint NOTIFY stateChanged)
    Q_PROPERTY(QString certOldFingerprint READ certOldFingerprint NOTIFY stateChanged)

public:
    explicit RdpSession(QString hostId, QString hostName, QString host, int port,
                        QString username, QString domain, QString password,
                        bool ignoreCert, bool startFullscreen, bool audioEnabled,
                        bool dynamicResolution, bool canSaveCredentials,
                        QObject *parent = nullptr);
    ~RdpSession() override;

    QString hostId() const { return m_hostId; }
    QString hostName() const { return m_hostName; }
    QString host() const { return m_host; }
    int port() const { return m_port; }
    QString username() const { return m_username; }
    QString domain() const { return m_domain; }
    QString state() const { return m_state; }
    QString errorMessage() const { return m_errorMessage; }
    QString diagnosticLog() const { return m_diagnosticLog; }
    bool needsUsername() const { return m_needsUsername; }
    bool canSaveCredentials() const { return m_canSaveCredentials; }
    bool startFullscreen() const { return m_startFullscreen; }
    bool audioEnabled() const { return m_audioEnabled; }
    bool ignoreCert() const { return m_ignoreCert; }
    bool dynamicResolution() const { return m_dynamicResolution; }
    void setDynamicResolution(bool enabled);
    int remoteWidth() const { return m_remoteWidth; }
    int remoteHeight() const { return m_remoteHeight; }
    QString desktopName() const { return m_desktopName; }
    QString certHost() const { QMutexLocker l(&m_certMutex); return m_certHost; }
    QString certSubject() const { QMutexLocker l(&m_certMutex); return m_certSubject; }
    QString certIssuer() const { QMutexLocker l(&m_certMutex); return m_certIssuer; }
    QString certFingerprint() const { QMutexLocker l(&m_certMutex); return m_certFingerprint; }
    QString certOldFingerprint() const { QMutexLocker l(&m_certMutex); return m_certOldFingerprint; }

    Q_INVOKABLE void start(int initialWidth = 0, int initialHeight = 0, double devicePixelRatio = 1.0);
    Q_INVOKABLE void reconnect();
    Q_INVOKABLE void retryWithCredentials(const QString &username, const QString &domain,
                                          const QString &password, bool savePassword);
    Q_INVOKABLE void retryWithCertificateTrust(bool saveNewCert);
    Q_INVOKABLE void disconnectSession();
    Q_INVOKABLE void notifyWindowClosed();
    Q_INVOKABLE void requestRemoteResize(int width, int height, double devicePixelRatio = 1.0);
    Q_INVOKABLE void sendCtrlAltDel();
    Q_INVOKABLE void sendWinKey();
    Q_INVOKABLE void sendClipboardText(const QString &text);
    Q_INVOKABLE void sendSystemClipboard();

    void queueMouseEvent(int x, int y, quint16 flags, bool extended = false);
    void queueKeyEvent(quint32 rdpScancode, bool down);
    void queueUnicodeKeyEvent(quint16 utf16Unit, bool down);
    void paintTo(QPainter *painter, const QRectF &targetRect, bool smooth);

    QImage currentCursorImage(QPoint *hotspot, bool *visible) const;

    // Helpers exposed cleanly for unit tests.
    static quint32 qtKeyToRdpScancode(const QKeyEvent *ev);
    static quint32 x11KeycodeToRdpScancode(quint32 keycode);
    static QSize clampRemoteDimensions(int width, int height);
    static quint32 computeDesktopScaleFactor(double devicePixelRatio);
    static quint32 computeDeviceScaleFactor(quint32 desktopScaleFactor);
    static bool isAuthFailureCode(quint32 errorCode);

signals:
    void stateChanged();
    void desktopInfoChanged();
    void frameUpdated();
    void cursorChanged();
    void bell();
    void dynamicResolutionChanged();
    void remoteClipboardChanged(const QString &text);
    void saveCredentialsRequested(const QString &hostId, const QString &username,
                                  const QString &domain, const QString &password,
                                  bool saveToKeyring);
    void windowClosed();

private:
    struct OutgoingEvent {
        enum Type { Mouse, ExtendedMouse, Key, UnicodeKey, Resize, ClipboardAdvertise } type = Mouse;
        int x = 0;
        int y = 0;
        quint16 flags = 0;
        quint32 scancode = 0;
        quint16 unicodeChar = 0;
        bool down = false;
        int width = 0;
        int height = 0;
        quint32 desktopScaleFactor = 100;
        quint32 deviceScaleFactor = 100;
    };

    void runWorker(quint64 generation);
    void stopWorker();
    void enqueueEvent(OutgoingEvent ev);
    void wakeWorker();
    void setSessionState(const QString &state, const QString &error = {},
                         bool needsUsername = false, const QString &diagnostic = {});
    void setCertificateDetails(const QString &host, const QString &subject,
                               const QString &issuer, const QString &fingerprint,
                               const QString &oldFingerprint);
    void copyFrameRegionFromGdi(const void *gdiPtr, int x, int y, int w, int h, bool fullReset);
    void applyDesktopResize(int width, int height, const QString &desktopName, quint64 generation = 0);
    void updateCursorBitmap(const QImage &image, const QPoint &hotspot, bool visible);

    friend struct RdpCallbacks;

    QString m_hostId;
    QString m_hostName;
    QString m_host;
    int m_port = 3389;
    QString m_username;
    QString m_domain;
    QString m_password;
    bool m_ignoreCert = false;
    bool m_startFullscreen = false;
    bool m_audioEnabled = false;
    bool m_dynamicResolution = true;
    bool m_canSaveCredentials = false;
    int m_initialWidth = 1280;
    int m_initialHeight = 800;
    double m_devicePixelRatio = 1.0;
    quint32 m_desktopScaleFactor = 100;
    quint32 m_deviceScaleFactor = 100;

    QString m_state = QStringLiteral("idle");
    QString m_errorMessage;
    QString m_diagnosticLog;
    bool m_needsUsername = false;
    mutable QMutex m_certMutex;
    QString m_certHost;
    QString m_certSubject;
    QString m_certIssuer;
    QString m_certFingerprint;
    QString m_certOldFingerprint;

    int m_remoteWidth = 0;
    int m_remoteHeight = 0;
    QString m_desktopName;

    mutable QMutex m_fbMutex;
    QImage m_frontBuffer;

    mutable QMutex m_cursorMutex;
    QImage m_cursorImage;
    QPoint m_cursorHotspot;
    bool m_cursorVisible = false;

    mutable QMutex m_queueMutex;
    std::deque<OutgoingEvent> m_outgoing;

    mutable QMutex m_clipboardMutex;
    QString m_localClipboardText;
    QString m_lastRemoteClipboardText;

    mutable QMutex m_wakeMutex;
    void *m_wakeEventHandle = nullptr;
    rdp_context *m_activeContext = nullptr;

    std::atomic<bool> m_stopRequested{false};
    std::atomic<quint64> m_generation{0};
    std::atomic<bool> m_acceptChangedCertOnce{false};
    std::atomic<bool> m_saveChangedCert{false};
    std::atomic<bool> m_authPromptTriggered{false};
    std::atomic<bool> m_authUsernameRequired{false};
    std::atomic<bool> m_authSuppliedFromPreset{false};
    std::atomic<bool> m_certPromptTriggered{false};
    int m_lastRequestedWidth = 0;
    int m_lastRequestedHeight = 0;
    quint32 m_lastRequestedDesktopScale = 100;
    std::thread m_worker;
};

class RdpCanvasItem : public QQuickPaintedItem {
    Q_OBJECT

    Q_PROPERTY(RdpSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(bool fitToWindow READ fitToWindow WRITE setFitToWindow NOTIFY fitToWindowChanged)
    Q_PROPERTY(bool viewOnly READ viewOnly WRITE setViewOnly NOTIFY viewOnlyChanged)
    Q_PROPERTY(QSize contentSize READ contentSize NOTIFY contentSizeChanged)
    Q_PROPERTY(qreal devicePixelRatio READ devicePixelRatio NOTIFY devicePixelRatioChanged)

public:
    explicit RdpCanvasItem(QQuickItem *parent = nullptr);
    ~RdpCanvasItem() override;

    RdpSession *session() const { return m_session; }
    void setSession(RdpSession *session);

    bool fitToWindow() const { return m_fitToWindow; }
    void setFitToWindow(bool fit);

    bool viewOnly() const { return m_viewOnly; }
    void setViewOnly(bool viewOnly);

    QSize contentSize() const { return m_contentSize; }
    qreal devicePixelRatio() const;

    Q_INVOKABLE void releaseAllHeldKeys();

    void paint(QPainter *painter) override;

signals:
    void sessionChanged();
    void fitToWindowChanged();
    void viewOnlyChanged();
    void contentSizeChanged();
    void devicePixelRatioChanged();

protected:
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    bool event(QEvent *ev) override;
    void mousePressEvent(QMouseEvent *ev) override;
    void mouseMoveEvent(QMouseEvent *ev) override;
    void mouseReleaseEvent(QMouseEvent *ev) override;
    void hoverMoveEvent(QHoverEvent *ev) override;
    void wheelEvent(QWheelEvent *ev) override;
    void keyPressEvent(QKeyEvent *ev) override;
    void keyReleaseEvent(QKeyEvent *ev) override;
    void focusOutEvent(QFocusEvent *ev) override;

private:
    QRectF computeTargetRect() const;
    bool mapToRemote(const QPointF &localPos, int *outX, int *outY) const;
    void updateContentSize();
    void refreshRemoteCursor();
    void trackWindowDpr();
    qreal m_lastDpr = 1.0;
    QMetaObject::Connection m_dprConn;

    QPointer<RdpSession> m_session;
    bool m_fitToWindow = true;
    bool m_viewOnly = false;
    QSize m_contentSize;
    Qt::MouseButtons m_lastButtons = Qt::NoButton;
    int m_lastRemoteX = 0;
    int m_lastRemoteY = 0;
    bool m_hasLastRemotePos = false;
    QVector<quint32> m_pressedScancodes;
};
