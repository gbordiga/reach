#pragma once

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QPointF>
#include <QQuickPaintedItem>
#include <QRectF>
#include <QSize>
#include <QString>
#include <atomic>
#include <deque>
#include <memory>
#include <thread>

struct _rfbClient;

class VncSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString hostId READ hostId CONSTANT)
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString targetDisplay READ targetDisplay CONSTANT)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
    Q_PROPERTY(QString diagnosticLog READ diagnosticLog NOTIFY stateChanged)
    Q_PROPERTY(QString desktopName READ desktopName NOTIFY desktopInfoChanged)
    Q_PROPERTY(int remoteWidth READ remoteWidth NOTIFY desktopInfoChanged)
    Q_PROPERTY(int remoteHeight READ remoteHeight NOTIFY desktopInfoChanged)
    Q_PROPERTY(bool viewOnly READ viewOnly WRITE setViewOnly NOTIFY optionsChanged)
    Q_PROPERTY(bool fitToWindow READ fitToWindow WRITE setFitToWindow NOTIFY optionsChanged)
    Q_PROPERTY(bool canSaveKeyring READ canSaveKeyring CONSTANT)
    Q_PROPERTY(bool needsUsername READ needsUsername NOTIFY stateChanged)
    Q_PROPERTY(QString username READ username NOTIFY stateChanged)

public:
    struct OutgoingEvent {
        enum Type {
            Pointer,
            Key,
            Clipboard,
            CtrlAltDel,
        } type = Pointer;
        int x = 0;
        int y = 0;
        int buttonMask = 0;
        quint32 keysym = 0;
        bool down = false;
        QString text;
    };

    explicit VncSession(QString hostId, QString title, QString host, int port,
                        QString username, QString password, bool ignoreCert,
                        bool canSaveKeyring, QObject *parent = nullptr);
    ~VncSession() override;

    QString hostId() const { return m_hostId; }
    QString title() const { return m_title; }
    QString targetDisplay() const;
    QString state() const { return m_state; }
    QString errorMessage() const { return m_errorMessage; }
    QString diagnosticLog() const { return m_diagnosticLog; }
    QString desktopName() const { return m_desktopName; }
    int remoteWidth() const { return m_remoteWidth; }
    int remoteHeight() const { return m_remoteHeight; }
    bool viewOnly() const { return m_viewOnly; }
    bool fitToWindow() const { return m_fitToWindow; }
    bool canSaveKeyring() const { return m_canSaveKeyring; }
    bool needsUsername() const { return m_needsUsername; }
    QString username() const { return m_username; }

    void setViewOnly(bool viewOnly);
    void setFitToWindow(bool fitToWindow);

    Q_INVOKABLE void start();
    Q_INVOKABLE void retryWithCredentials(const QString &username, const QString &password, bool saveToKeyring);
    Q_INVOKABLE void reconnect();
    Q_INVOKABLE void disconnectSession();
    Q_INVOKABLE void notifyWindowClosed();
    Q_INVOKABLE void sendCtrlAltDel();
    Q_INVOKABLE void sendClipboardText(const QString &text);
    Q_INVOKABLE void sendSystemClipboard();

    void queuePointerEvent(int x, int y, int buttonMask);
    void queueKeyEvent(quint32 keysym, bool down);
    void paintTo(QPainter *painter, const QRectF &targetRect, bool smooth);

signals:
    void stateChanged();
    void desktopInfoChanged();
    void optionsChanged();
    void frameUpdated();
    void windowClosed();
    void bell();
    void remoteClipboardChanged(const QString &text);
    void saveCredentialsRequested(const QString &hostId, const QString &username,
                                  const QString &password, bool saveToKeyring);

private:
    void runWorker(quint64 generation);
    void stopWorker();
    void setSessionState(const QString &state, const QString &error = {},
                         bool needsUsername = false, const QString &diagnostic = {});
    void enqueueEvent(OutgoingEvent ev);

    // LibVNCClient static trampolines.
    friend struct VncClientBridge;
    bool allocateFrameBuffer(int width, int height, const QString &desktopName, uint8_t **outBuffer, quint64 generation = 0);
    static void onGotFrameBufferUpdate(_rfbClient *client, int x, int y, int w, int h);
    static void onFinishedFrameBufferUpdate(_rfbClient *client);
    static char *onGetPassword(_rfbClient *client);
    static void onGotXCutText(_rfbClient *client, const char *text, int textlen);
    static void onGotXCutTextUtf8(_rfbClient *client, const char *buffer, int bufferLen);
    static void onBell(_rfbClient *client);

    QString m_hostId;
    QString m_title;
    QString m_host;
    int m_port = 5900;
    QString m_username;
    QString m_password;
    bool m_ignoreCert = false;
    bool m_canSaveKeyring = false;

    QString m_state = QStringLiteral("connecting");
    QString m_errorMessage;
    QString m_diagnosticLog;
    QString m_desktopName;
    int m_remoteWidth = 0;
    int m_remoteHeight = 0;
    bool m_viewOnly = false;
    bool m_fitToWindow = true;
    bool m_needsUsername = false;

    QMutex m_fbMutex;
    QImage m_backBuffer;
    QImage m_frontBuffer;

    QMutex m_queueMutex;
    std::deque<OutgoingEvent> m_outgoing;

    QMutex m_clientMutex;
    _rfbClient *m_activeClient = nullptr;

    std::atomic<bool> m_stopRequested{false};
    std::atomic<bool> m_authPromptTriggered{false};
    std::atomic<bool> m_authUsernameRequired{false};
    std::atomic<bool> m_hadPasswordForAttempt{false};
    std::atomic<quint64> m_generation{0};
    std::thread m_worker;
};

class VncCanvasItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(VncSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(bool fitToWindow READ fitToWindow WRITE setFitToWindow NOTIFY fitToWindowChanged)
    Q_PROPERTY(bool viewOnly READ viewOnly WRITE setViewOnly NOTIFY viewOnlyChanged)
    Q_PROPERTY(QSize contentSize READ contentSize NOTIFY contentSizeChanged)

public:
    explicit VncCanvasItem(QQuickItem *parent = nullptr);
    ~VncCanvasItem() override;

    VncSession *session() const { return m_session; }
    void setSession(VncSession *session);

    bool fitToWindow() const { return m_fitToWindow; }
    void setFitToWindow(bool fit);

    bool viewOnly() const { return m_viewOnly; }
    void setViewOnly(bool viewOnly);

    QSize contentSize() const { return m_contentSize; }

    void paint(QPainter *painter) override;

signals:
    void sessionChanged();
    void fitToWindowChanged();
    void viewOnlyChanged();
    void contentSizeChanged();

protected:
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
    int buttonMaskFromQt(Qt::MouseButtons buttons) const;
    quint32 qtKeyToX11KeySym(const QKeyEvent *ev) const;
    void releaseAllHeldKeys();
    void updateContentSize();

    VncSession *m_session = nullptr;
    bool m_fitToWindow = true;
    bool m_viewOnly = false;
    QSize m_contentSize;
    int m_lastButtonMask = 0;
    int m_lastRemoteX = 0;
    int m_lastRemoteY = 0;
    bool m_hasLastRemotePos = false;
    QHash<int, quint32> m_pressedByKey;
    QList<quint32> m_pressedSyms;
};
