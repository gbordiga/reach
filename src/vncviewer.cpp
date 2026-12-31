#include "vncviewer.h"
#include "platform/platform.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QMetaObject>
#include <QMouseEvent>
#include <QMutexLocker>
#include <QPainter>
#include <QWheelEvent>

#include <rfb/keysym.h>
#include <rfb/rfbclient.h>

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace {

int kSessionTag = 0;
int kGenerationTag = 0;
constexpr size_t kMaxVncOutgoingQueue = 2048;

thread_local QString t_lastVncError;
thread_local QStringList t_vncLogLines;

void appendVncLogLine(bool isError, const char *format, va_list args) {
    char buf[1024];
    std::vsnprintf(buf, sizeof(buf), format, args);
    const QString line = QString::fromUtf8(buf).trimmed();
    if (line.isEmpty())
        return;
    if (t_vncLogLines.size() >= 30)
        t_vncLogLines.removeFirst();
    t_vncLogLines.append(line);
    if (isError)
        t_lastVncError = line;
}

void captureVncInfo(const char *format, ...) {
    va_list args;
    va_start(args, format);
    appendVncLogLine(false, format, args);
    va_end(args);
}

void captureVncErr(const char *format, ...) {
    va_list args;
    va_start(args, format);
    appendVncLogLine(true, format, args);
    va_end(args);
}

void installVncLoggersOnce() {
    static std::once_flag flag;
    std::call_once(flag, []() {
        rfbEnableClientLogging = TRUE;
        rfbClientLog = captureVncInfo;
        rfbClientErr = captureVncErr;
    });
}

} // namespace

// Helper kept as a friend-like bridge inside this translation unit so
// <rfb/rfbclient.h> macros never leak into vncviewer.h or moc outputs.
struct VncClientBridge {
    static rfbBool mallocFrameBuffer(rfbClient *client) {
        auto *self = static_cast<VncSession *>(rfbClientGetClientData(client, &kSessionTag));
        if (!self)
            return FALSE;
        const QString desktop = client->desktopName ? QString::fromUtf8(client->desktopName) : QString();
        const auto *genPtr = static_cast<const quint64 *>(rfbClientGetClientData(client, &kGenerationTag));
        const quint64 gen = genPtr ? *genPtr : 0;
        uint8_t *buf = nullptr;
        if (!self->allocateFrameBuffer(client->width, client->height, desktop, &buf, gen))
            return FALSE;
        client->frameBuffer = buf;
        return TRUE;
    }

    static rfbCredential *getCredential(rfbClient *client, int credentialType,
                                        const QString &username, const QString &password,
                                        bool ignoreCert,
                                        std::atomic<bool> &authTriggered,
                                        std::atomic<bool> &usernameRequired) {
        Q_UNUSED(client);
        if (credentialType == rfbCredentialTypeX509) {
            auto *cred = static_cast<rfbCredential *>(std::calloc(1, sizeof(rfbCredential)));
            if (!cred)
                return nullptr;
            cred->x509Credential.x509CrlVerifyMode = rfbX509CrlVerifyNone;
            if (!ignoreCert) {
                const QString caFile = platform::defaultCaCertFile();
                if (!caFile.isEmpty())
                    cred->x509Credential.x509CACertFile = strdup(QFile::encodeName(caFile).constData());
            }
            return cred;
        }
        if (credentialType == rfbCredentialTypeUser) {
            authTriggered.store(true);
            if (password.isEmpty()) {
                usernameRequired.store(true);
                return nullptr;
            }
            auto *cred = static_cast<rfbCredential *>(std::calloc(1, sizeof(rfbCredential)));
            if (!cred)
                return nullptr;
            const QByteArray u = username.toUtf8();
            const QByteArray p = password.toUtf8();
            cred->userCredential.username = strdup(u.constData());
            cred->userCredential.password = strdup(p.constData());
            return cred;
        }
        return nullptr;
    }
};

namespace {

struct CredentialCtx {
    VncSession *session = nullptr;
    QString username;
    QString password;
    bool ignoreCert = false;
    std::atomic<bool> *authTriggered = nullptr;
    std::atomic<bool> *usernameRequired = nullptr;
};

int kCredCtxTag = 0;

rfbCredential *trampolineGetCredential(rfbClient *client, int credentialType) {
    auto *ctx = static_cast<CredentialCtx *>(rfbClientGetClientData(client, &kCredCtxTag));
    if (!ctx)
        return nullptr;
    return VncClientBridge::getCredential(client, credentialType, ctx->username, ctx->password,
                                          ctx->ignoreCert, *ctx->authTriggered, *ctx->usernameRequired);
}

} // namespace

VncSession::VncSession(QString hostId, QString title, QString host, int port,
                       QString username, QString password, bool ignoreCert,
                       bool canSaveKeyring, QObject *parent)
    : QObject(parent)
    , m_hostId(std::move(hostId))
    , m_title(std::move(title))
    , m_host(std::move(host))
    , m_port((port >= 1 && port <= 65535) ? port : 5900)
    , m_username(std::move(username))
    , m_password(std::move(password))
    , m_ignoreCert(ignoreCert)
    , m_canSaveKeyring(canSaveKeyring) {
    installVncLoggersOnce();
}

VncSession::~VncSession() {
    stopWorker();
}

QString VncSession::targetDisplay() const {
    return QStringLiteral("%1:%2").arg(m_host).arg(m_port);
}

void VncSession::setViewOnly(bool viewOnly) {
    if (m_viewOnly == viewOnly)
        return;
    m_viewOnly = viewOnly;
    emit optionsChanged();
}

void VncSession::setFitToWindow(bool fitToWindow) {
    if (m_fitToWindow == fitToWindow)
        return;
    m_fitToWindow = fitToWindow;
    emit optionsChanged();
}

void VncSession::start() {
    stopWorker();
    m_stopRequested.store(false);
    m_authPromptTriggered.store(false);
    m_authUsernameRequired.store(false);
    m_hadPasswordForAttempt.store(!m_password.isEmpty());
    setSessionState(QStringLiteral("connecting"));

    const quint64 gen = ++m_generation;
    m_worker = std::thread([this, gen]() { runWorker(gen); });
}

void VncSession::retryWithCredentials(const QString &username, const QString &password, bool saveToKeyring) {
    stopWorker();
    const QString cleanUser = username.trimmed();
    if (!cleanUser.isEmpty())
        m_username = cleanUser;
    m_password = password;
    if (saveToKeyring && m_canSaveKeyring && !password.isEmpty())
        emit saveCredentialsRequested(m_hostId, m_username, password, true);
    start();
}

void VncSession::reconnect() {
    start();
}

void VncSession::disconnectSession() {
    stopWorker();
    setSessionState(QStringLiteral("disconnected"));
}

void VncSession::notifyWindowClosed() {
    stopWorker();
    emit windowClosed();
}

void VncSession::sendCtrlAltDel() {
    OutgoingEvent ev;
    ev.type = OutgoingEvent::CtrlAltDel;
    enqueueEvent(std::move(ev));
}

void VncSession::sendClipboardText(const QString &text) {
    if (m_viewOnly || text.isEmpty())
        return;
    OutgoingEvent ev;
    ev.type = OutgoingEvent::Clipboard;
    ev.text = text;
    enqueueEvent(std::move(ev));
}

void VncSession::sendSystemClipboard() {
    if (const QClipboard *cb = QGuiApplication::clipboard())
        sendClipboardText(cb->text());
}

void VncSession::queuePointerEvent(int x, int y, int buttonMask) {
    if (m_viewOnly)
        return;
    OutgoingEvent ev;
    ev.type = OutgoingEvent::Pointer;
    ev.x = x;
    ev.y = y;
    ev.buttonMask = buttonMask;
    enqueueEvent(std::move(ev));
}

void VncSession::queueKeyEvent(quint32 keysym, bool down) {
    if (m_viewOnly || keysym == 0)
        return;
    OutgoingEvent ev;
    ev.type = OutgoingEvent::Key;
    ev.keysym = keysym;
    ev.down = down;
    enqueueEvent(std::move(ev));
}

void VncSession::paintTo(QPainter *painter, const QRectF &targetRect, bool smooth) {
    QMutexLocker locker(&m_fbMutex);
    if (m_frontBuffer.isNull())
        return;
    painter->save();
    painter->setRenderHint(QPainter::SmoothPixmapTransform, smooth);
    painter->drawImage(targetRect, m_frontBuffer);
    painter->restore();
}

void VncSession::enqueueEvent(OutgoingEvent ev) {
    QMutexLocker locker(&m_queueMutex);
    // Coalesce consecutive pointer moves so fast dragging stays crisp over high latency.
    if (ev.type == OutgoingEvent::Pointer && !m_outgoing.empty()
        && m_outgoing.back().type == OutgoingEvent::Pointer
        && m_outgoing.back().buttonMask == ev.buttonMask) {
        m_outgoing.back() = ev;
        return;
    }
    while (m_outgoing.size() >= kMaxVncOutgoingQueue) {
        // Prefer preserving key-release and pointer-release events to avoid stuck inputs.
        auto it = std::find_if(m_outgoing.begin(), m_outgoing.end(), [](const OutgoingEvent &item) {
            return !(item.type == OutgoingEvent::Key && !item.down)
                && !(item.type == OutgoingEvent::Pointer && item.buttonMask == 0);
        });
        if (it == m_outgoing.end())
            m_outgoing.pop_front();
        else
            m_outgoing.erase(it);
    }
    m_outgoing.push_back(std::move(ev));
}

void VncSession::stopWorker() {
    m_stopRequested.store(true);
    ++m_generation;
    {
        QMutexLocker locker(&m_clientMutex);
        if (m_activeClient)
            platform::interruptSocket(m_activeClient->sock);
    }
    if (m_worker.joinable())
        m_worker.join();
    QMutexLocker locker(&m_queueMutex);
    m_outgoing.clear();
}

void VncSession::setSessionState(const QString &state, const QString &error,
                                 bool needsUsername, const QString &diagnostic) {
    if (m_state == state && m_errorMessage == error
        && m_needsUsername == needsUsername && m_diagnosticLog == diagnostic)
        return;
    m_state = state;
    m_errorMessage = error;
    m_needsUsername = needsUsername;
    m_diagnosticLog = diagnostic;
    emit stateChanged();
}

bool VncSession::allocateFrameBuffer(int width, int height, const QString &desktopName, uint8_t **outBuffer, quint64 generation) {
    if (width <= 0 || height <= 0 || !outBuffer)
        return false;

    // 32-bit xRGB in little-endian matches QImage::Format_RGB32 with zero pixel copy/swizzle.
    m_backBuffer = QImage(width, height, QImage::Format_RGB32);
    if (m_backBuffer.isNull())
        return false;
    m_backBuffer.fill(Qt::black);
    *outBuffer = m_backBuffer.bits();

    QMetaObject::invokeMethod(this, [this, width, height, desktopName, generation]() {
        if (generation != 0 && m_generation.load() != generation)
            return;
        m_remoteWidth = width;
        m_remoteHeight = height;
        if (!desktopName.isEmpty())
            m_desktopName = desktopName;
        emit desktopInfoChanged();
    }, Qt::QueuedConnection);
    return true;
}

void VncSession::onGotFrameBufferUpdate(rfbClient *client, int x, int y, int w, int h) {
    Q_UNUSED(client);
    Q_UNUSED(x);
    Q_UNUSED(y);
    Q_UNUSED(w);
    Q_UNUSED(h);
}

void VncSession::onFinishedFrameBufferUpdate(rfbClient *client) {
    auto *self = static_cast<VncSession *>(rfbClientGetClientData(client, &kSessionTag));
    if (!self || self->m_backBuffer.isNull())
        return;

    {
        QMutexLocker locker(&self->m_fbMutex);
        self->m_frontBuffer = self->m_backBuffer.copy();
    }
    QMetaObject::invokeMethod(self, [self]() {
        emit self->frameUpdated();
    }, Qt::QueuedConnection);
}

char *VncSession::onGetPassword(rfbClient *client) {
    auto *self = static_cast<VncSession *>(rfbClientGetClientData(client, &kSessionTag));
    if (!self)
        return nullptr;
    self->m_authPromptTriggered.store(true);
    if (self->m_password.isEmpty())
        return nullptr;
    const QByteArray utf8 = self->m_password.toUtf8();
    return strdup(utf8.constData());
}

void VncSession::onGotXCutText(rfbClient *client, const char *text, int textlen) {
    auto *self = static_cast<VncSession *>(rfbClientGetClientData(client, &kSessionTag));
    if (!self || !text || textlen <= 0)
        return;
    const auto *genPtr = static_cast<const quint64 *>(rfbClientGetClientData(client, &kGenerationTag));
    const quint64 gen = genPtr ? *genPtr : 0;
    const QString clip = QString::fromLatin1(text, textlen);
    QMetaObject::invokeMethod(self, [self, gen, clip]() {
        if (gen != 0 && self->m_generation.load() != gen)
            return;
        if (QClipboard *cb = QGuiApplication::clipboard()) {
            if (cb->text() != clip)
                cb->setText(clip);
        }
        emit self->remoteClipboardChanged(clip);
    }, Qt::QueuedConnection);
}

void VncSession::onGotXCutTextUtf8(rfbClient *client, const char *buffer, int bufferLen) {
    auto *self = static_cast<VncSession *>(rfbClientGetClientData(client, &kSessionTag));
    if (!self || !buffer || bufferLen <= 0)
        return;
    const auto *genPtr = static_cast<const quint64 *>(rfbClientGetClientData(client, &kGenerationTag));
    const quint64 gen = genPtr ? *genPtr : 0;
    const QString clip = QString::fromUtf8(buffer, bufferLen);
    QMetaObject::invokeMethod(self, [self, gen, clip]() {
        if (gen != 0 && self->m_generation.load() != gen)
            return;
        if (QClipboard *cb = QGuiApplication::clipboard()) {
            if (cb->text() != clip)
                cb->setText(clip);
        }
        emit self->remoteClipboardChanged(clip);
    }, Qt::QueuedConnection);
}

void VncSession::onBell(rfbClient *client) {
    auto *self = static_cast<VncSession *>(rfbClientGetClientData(client, &kSessionTag));
    if (!self)
        return;
    QMetaObject::invokeMethod(self, [self]() { emit self->bell(); }, Qt::QueuedConnection);
}

void VncSession::runWorker(quint64 generation) {
    auto configureClient = [&](rfbClient *client, CredentialCtx *credCtx) {
        // Little-endian xRGB layout matching QImage::Format_RGB32 directly.
        client->format.bitsPerPixel = 32;
        client->format.depth = 24;
        client->format.redShift = 16;
        client->format.greenShift = 8;
        client->format.blueShift = 0;
        client->format.redMax = 255;
        client->format.greenMax = 255;
        client->format.blueMax = 255;
        client->format.bigEndian = 0;
        client->format.trueColour = 1;

        client->appData.shareDesktop = TRUE;
        client->appData.viewOnly = FALSE;
        client->appData.encodingsString = "tight zrle ultra copyrect hextile zlib corre rre raw";
        client->appData.compressLevel = 6;
        client->appData.qualityLevel = 8;
        client->appData.enableJPEG = TRUE;
        // Let the remote server paint its cursor into the framebuffer so every
        // hypervisor/KVM/desktop cursor renders cleanly without shape artifacts.
        client->appData.useRemoteCursor = FALSE;

        client->canHandleNewFBSize = TRUE;
        client->connectTimeout = 5;
        client->readTimeout = 30;

        const QByteArray hostBytes = m_host.toUtf8();
        client->serverHost = strdup(hostBytes.constData());
        client->serverPort = m_port;

        rfbClientSetClientData(client, &kSessionTag, this);
        rfbClientSetClientData(client, &kCredCtxTag, credCtx);

        client->MallocFrameBuffer = &VncClientBridge::mallocFrameBuffer;
        client->GotFrameBufferUpdate = &VncSession::onGotFrameBufferUpdate;
        client->FinishedFrameBufferUpdate = &VncSession::onFinishedFrameBufferUpdate;
        client->GetPassword = &VncSession::onGetPassword;
        client->GetCredential = &trampolineGetCredential;
        client->GotXCutText = &VncSession::onGotXCutText;
        client->GotXCutTextUTF8 = &VncSession::onGotXCutTextUtf8;
        client->Bell = &VncSession::onBell;
    };

    auto reportConnectFailure = [&]() {
        const bool authNeeded = m_authPromptTriggered.load();
        const bool needsUser = m_authUsernameRequired.load();
        const bool wrongPass = authNeeded && m_hadPasswordForAttempt.load();
        const QString errLog = t_lastVncError;
        const QString fullDiag = t_vncLogLines.join(QLatin1Char('\n'));

        if (!authNeeded || wrongPass) {
            qWarning().noquote() << "Uplink VNC error for" << targetDisplay() << ":"
                                 << (errLog.isEmpty() ? fullDiag : errLog);
        }

        QMetaObject::invokeMethod(this, [this, generation, authNeeded, needsUser, wrongPass, errLog, fullDiag]() {
            if (m_generation.load() != generation)
                return;
            if (authNeeded) {
                const QString msg = wrongPass
                    ? (errLog.isEmpty()
                           ? tr("Authentication failed — check your VNC password.")
                           : tr("Authentication failed — check your VNC password.") + QStringLiteral(" (") + errLog + QStringLiteral(")"))
                    : QString();
                setSessionState(QStringLiteral("auth_required"), msg, needsUser, fullDiag);
            } else {
                const QString msg = errLog.isEmpty()
                    ? tr("Failed to connect to VNC server %1:%2.").arg(m_host).arg(m_port)
                    : errLog;
                setSessionState(QStringLiteral("error"), msg, false, fullDiag);
            }
        }, Qt::QueuedConnection);
    };

    auto dispatchOutgoing = [&](rfbClient *client) {
        std::deque<OutgoingEvent> batch;
        {
            QMutexLocker locker(&m_queueMutex);
            batch.swap(m_outgoing);
        }
        for (const OutgoingEvent &ev : batch) {
            if (m_stopRequested.load())
                break;
            switch (ev.type) {
            case OutgoingEvent::Pointer:
                SendPointerEvent(client, ev.x, ev.y, ev.buttonMask);
                break;
            case OutgoingEvent::Key:
                SendKeyEvent(client, ev.keysym, ev.down ? TRUE : FALSE);
                break;
            case OutgoingEvent::Clipboard: {
                QByteArray utf8 = ev.text.toUtf8();
                if (!SendClientCutTextUTF8(client, utf8.data(), utf8.size())) {
                    QByteArray latin = ev.text.toLatin1();
                    SendClientCutText(client, latin.data(), latin.size());
                }
                break;
            }
            case OutgoingEvent::CtrlAltDel:
                SendKeyEvent(client, XK_Control_L, TRUE);
                SendKeyEvent(client, XK_Alt_L, TRUE);
                SendKeyEvent(client, XK_Delete, TRUE);
                SendKeyEvent(client, XK_Delete, FALSE);
                SendKeyEvent(client, XK_Alt_L, FALSE);
                SendKeyEvent(client, XK_Control_L, FALSE);
                break;
            }
        }
    };

    auto runEventLoop = [&](rfbClient *client) {
        while (!m_stopRequested.load()) {
            dispatchOutgoing(client);

            const int waitRes = WaitForMessage(client, 15000);
            if (waitRes < 0) {
                if (!m_stopRequested.load()) {
                    const QString errLog = t_lastVncError;
                    const QString fullDiag = t_vncLogLines.join(QLatin1Char('\n'));
                    qWarning().noquote() << "Uplink VNC connection lost for" << targetDisplay() << ":" << errLog;
                    QMetaObject::invokeMethod(this, [this, generation, errLog, fullDiag]() {
                        if (m_generation.load() != generation)
                            return;
                        const QString msg = errLog.isEmpty()
                            ? tr("VNC connection lost.")
                            : errLog;
                        setSessionState(QStringLiteral("error"), msg, false, fullDiag);
                    }, Qt::QueuedConnection);
                }
                break;
            }
            if (waitRes > 0) {
                if (!HandleRFBServerMessage(client)) {
                    if (!m_stopRequested.load()) {
                        const QString errLog = t_lastVncError;
                        const QString fullDiag = t_vncLogLines.join(QLatin1Char('\n'));
                        qWarning().noquote() << "Uplink VNC closed for" << targetDisplay() << ":" << errLog;
                        QMetaObject::invokeMethod(this, [this, generation, errLog, fullDiag]() {
                            if (m_generation.load() != generation)
                                return;
                            const QString msg = errLog.isEmpty()
                                ? tr("Remote VNC server closed the connection.")
                                : errLog;
                            setSessionState(QStringLiteral("disconnected"), msg, false, fullDiag);
                        }, Qt::QueuedConnection);
                    }
                    break;
                }
            }
        }
    };

    rfbClient *client = nullptr;
    bool connectedOk = false;
    // Keep CredentialCtx and generation alive past rfbInitClient() through runEventLoop() and cleanup.
    quint64 workerGen = generation;
    CredentialCtx credCtx{
        this,
        m_username,
        m_password,
        m_ignoreCert,
        &m_authPromptTriggered,
        &m_authUsernameRequired,
    };

    for (int attempt = 0; attempt < 2 && !m_stopRequested.load(); ++attempt) {
        if (attempt > 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(200));

        t_lastVncError.clear();
        t_vncLogLines.clear();
        m_authPromptTriggered.store(false);
        m_authUsernameRequired.store(false);

        client = rfbGetClient(8, 3, 4);
        if (!client) {
            QMetaObject::invokeMethod(this, [this, generation]() {
                if (m_generation.load() == generation)
                    setSessionState(QStringLiteral("error"), tr("Could not allocate VNC client."));
            }, Qt::QueuedConnection);
            return;
        }

        configureClient(client, &credCtx);
        rfbClientSetClientData(client, &kGenerationTag, &workerGen);
        {
            QMutexLocker locker(&m_clientMutex);
            m_activeClient = client;
        }

        char progName[] = "uplink";
        char *argv[] = {progName, nullptr};
        int argc = 1;

        QElapsedTimer attemptTimer;
        attemptTimer.start();
        if (rfbInitClient(client, &argc, argv)) {
            connectedOk = true;
            break;
        }
        {
            QMutexLocker locker(&m_clientMutex);
            m_activeClient = nullptr;
        }
        client = nullptr; // rfbInitClient already freed client on failure.

        if (m_stopRequested.load() || m_authPromptTriggered.load())
            break;
        // Embedded/PLC VNC servers may refuse an immediate reconnect within ~50ms
        // after a prior socket closed; retry once after a short cooldown — never
        // after a multi-second timeout to an unreachable host.
        if (attemptTimer.elapsed() > 1500
            || !t_lastVncError.contains(QStringLiteral("ConnectClientToTcpAddr"), Qt::CaseInsensitive))
            break;
    }

    if (!connectedOk || !client) {
        {
            QMutexLocker locker(&m_clientMutex);
            m_activeClient = nullptr;
        }
        if (!m_stopRequested.load())
            reportConnectFailure();
        return;
    }

    const int w = client->width;
    const int h = client->height;
    const QString desktop = client->desktopName ? QString::fromUtf8(client->desktopName) : QString();
    const QString initDiag = t_vncLogLines.join(QLatin1Char('\n'));
    QMetaObject::invokeMethod(this, [this, generation, w, h, desktop, initDiag]() {
        if (m_generation.load() != generation)
            return;
        m_remoteWidth = w;
        m_remoteHeight = h;
        if (!desktop.isEmpty())
            m_desktopName = desktop;
        emit desktopInfoChanged();
        setSessionState(QStringLiteral("connected"), {}, false, initDiag);
    }, Qt::QueuedConnection);

    runEventLoop(client);
    {
        QMutexLocker locker(&m_clientMutex);
        m_activeClient = nullptr;
    }
    rfbClientCleanup(client);
}

VncCanvasItem::VncCanvasItem(QQuickItem *parent)
    : QQuickPaintedItem(parent) {
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
    setFlag(ItemAcceptsInputMethod, true);
    setFlag(ItemIsFocusScope, false);
    setFocus(true);
    setOpaquePainting(true);
    setFillColor(Qt::black);
}

VncCanvasItem::~VncCanvasItem() {
    releaseAllHeldKeys();
}

void VncCanvasItem::setSession(VncSession *session) {
    if (m_session == session)
        return;
    if (m_session)
        m_session->disconnect(this);

    releaseAllHeldKeys();
    m_session = session;
    if (m_session) {
        m_fitToWindow = m_session->fitToWindow();
        m_viewOnly = m_session->viewOnly();
        connect(m_session, &VncSession::frameUpdated, this, [this]() { update(); });
        connect(m_session, &VncSession::desktopInfoChanged, this, [this]() {
            updateContentSize();
            update();
        });
        connect(m_session, &VncSession::optionsChanged, this, [this]() {
            setFitToWindow(m_session->fitToWindow());
            setViewOnly(m_session->viewOnly());
        });
        connect(m_session, &QObject::destroyed, this, [this]() {
            m_session = nullptr;
            emit sessionChanged();
            update();
        });
    }
    updateContentSize();
    emit sessionChanged();
    emit fitToWindowChanged();
    emit viewOnlyChanged();
    update();
}

void VncCanvasItem::setFitToWindow(bool fit) {
    if (m_fitToWindow == fit)
        return;
    m_fitToWindow = fit;
    updateContentSize();
    emit fitToWindowChanged();
    update();
}

void VncCanvasItem::setViewOnly(bool viewOnly) {
    if (m_viewOnly == viewOnly)
        return;
    m_viewOnly = viewOnly;
    if (m_viewOnly)
        releaseAllHeldKeys();
    emit viewOnlyChanged();
}

void VncCanvasItem::paint(QPainter *painter) {
    painter->fillRect(boundingRect(), QColor(QStringLiteral("#0b0c0e")));
    if (!m_session)
        return;
    const QRectF target = computeTargetRect();
    if (!target.isValid() || target.isEmpty())
        return;
    m_session->paintTo(painter, target, m_fitToWindow);
}

QRectF VncCanvasItem::computeTargetRect() const {
    if (!m_session)
        return {};
    const int rw = m_session->remoteWidth();
    const int rh = m_session->remoteHeight();
    if (rw <= 0 || rh <= 0 || width() <= 0 || height() <= 0)
        return {};

    if (!m_fitToWindow) {
        const qreal x = std::max<qreal>(0.0, (width() - rw) / 2.0);
        const qreal y = std::max<qreal>(0.0, (height() - rh) / 2.0);
        return QRectF(x, y, rw, rh);
    }

    const qreal scale = std::min(width() / static_cast<qreal>(rw), height() / static_cast<qreal>(rh));
    const qreal dw = rw * scale;
    const qreal dh = rh * scale;
    return QRectF((width() - dw) / 2.0, (height() - dh) / 2.0, dw, dh);
}

bool VncCanvasItem::mapToRemote(const QPointF &localPos, int *outX, int *outY) const {
    if (!m_session)
        return false;
    const int rw = m_session->remoteWidth();
    const int rh = m_session->remoteHeight();
    const QRectF target = computeTargetRect();
    if (rw <= 0 || rh <= 0 || target.isEmpty())
        return false;

    const qreal relX = (localPos.x() - target.x()) / target.width();
    const qreal relY = (localPos.y() - target.y()) / target.height();
    *outX = std::clamp(static_cast<int>(relX * rw), 0, rw - 1);
    *outY = std::clamp(static_cast<int>(relY * rh), 0, rh - 1);
    return true;
}

int VncCanvasItem::buttonMaskFromQt(Qt::MouseButtons buttons) const {
    int mask = 0;
    if (buttons & Qt::LeftButton)
        mask |= rfbButton1Mask;
    if (buttons & Qt::MiddleButton)
        mask |= rfbButton2Mask;
    if (buttons & Qt::RightButton)
        mask |= rfbButton3Mask;
    return mask;
}

void VncCanvasItem::updateContentSize() {
    const QSize next = m_session
        ? QSize(m_session->remoteWidth(), m_session->remoteHeight())
        : QSize();
    if (m_contentSize == next)
        return;
    m_contentSize = next;
    emit contentSizeChanged();
}

bool VncCanvasItem::event(QEvent *ev) {
    // Keep Tab / Backtab inside the remote desktop while the canvas is focused.
    if (ev->type() == QEvent::KeyPress || ev->type() == QEvent::KeyRelease) {
        auto *ke = static_cast<QKeyEvent *>(ev);
        if (ke->key() == Qt::Key_Tab || ke->key() == Qt::Key_Backtab) {
            if (ev->type() == QEvent::KeyPress)
                keyPressEvent(ke);
            else
                keyReleaseEvent(ke);
            return true;
        }
    }
    return QQuickPaintedItem::event(ev);
}

void VncCanvasItem::mousePressEvent(QMouseEvent *ev) {
    forceActiveFocus(Qt::MouseFocusReason);
    if (!m_session || m_viewOnly) {
        ev->accept();
        return;
    }
    int rx = 0, ry = 0;
    if (mapToRemote(ev->position(), &rx, &ry)) {
        m_lastRemoteX = rx;
        m_lastRemoteY = ry;
        m_hasLastRemotePos = true;
        m_lastButtonMask = buttonMaskFromQt(ev->buttons());
        m_session->queuePointerEvent(rx, ry, m_lastButtonMask);
    }
    ev->accept();
}

void VncCanvasItem::mouseMoveEvent(QMouseEvent *ev) {
    if (!m_session || m_viewOnly) {
        ev->accept();
        return;
    }
    int rx = 0, ry = 0;
    if (mapToRemote(ev->position(), &rx, &ry)) {
        m_lastRemoteX = rx;
        m_lastRemoteY = ry;
        m_hasLastRemotePos = true;
        m_lastButtonMask = buttonMaskFromQt(ev->buttons());
        m_session->queuePointerEvent(rx, ry, m_lastButtonMask);
    }
    ev->accept();
}

void VncCanvasItem::mouseReleaseEvent(QMouseEvent *ev) {
    if (!m_session || m_viewOnly) {
        ev->accept();
        return;
    }
    int rx = 0, ry = 0;
    if (mapToRemote(ev->position(), &rx, &ry)) {
        m_lastRemoteX = rx;
        m_lastRemoteY = ry;
        m_hasLastRemotePos = true;
        m_lastButtonMask = buttonMaskFromQt(ev->buttons());
        m_session->queuePointerEvent(rx, ry, m_lastButtonMask);
    }
    ev->accept();
}

void VncCanvasItem::hoverMoveEvent(QHoverEvent *ev) {
    if (!m_session || m_viewOnly)
        return;
    int rx = 0, ry = 0;
    if (mapToRemote(ev->position(), &rx, &ry)) {
        m_lastRemoteX = rx;
        m_lastRemoteY = ry;
        m_hasLastRemotePos = true;
        m_session->queuePointerEvent(rx, ry, m_lastButtonMask);
    }
}

void VncCanvasItem::wheelEvent(QWheelEvent *ev) {
    if (!m_session || m_viewOnly) {
        ev->accept();
        return;
    }
    int rx = 0, ry = 0;
    if (mapToRemote(ev->position(), &rx, &ry)) {
        const int deltaY = ev->angleDelta().y();
        if (deltaY != 0) {
            const int wheelBit = (deltaY > 0) ? rfbButton4Mask : rfbButton5Mask;
            m_session->queuePointerEvent(rx, ry, m_lastButtonMask | wheelBit);
            m_session->queuePointerEvent(rx, ry, m_lastButtonMask);
        }
    }
    ev->accept();
}

quint32 VncCanvasItem::qtKeyToX11KeySym(const QKeyEvent *ev) const {
    const int k = ev->key();
    const bool keypad = (ev->modifiers() & Qt::KeypadModifier);

    switch (k) {
    case Qt::Key_Backspace: return XK_BackSpace;
    case Qt::Key_Tab: return XK_Tab;
    case Qt::Key_Backtab: return XK_ISO_Left_Tab;
    case Qt::Key_Return: return XK_Return;
    case Qt::Key_Enter: return XK_KP_Enter;
    case Qt::Key_Escape: return XK_Escape;
    case Qt::Key_Insert: return keypad ? XK_KP_Insert : XK_Insert;
    case Qt::Key_Delete: return keypad ? XK_KP_Delete : XK_Delete;
    case Qt::Key_Pause: return XK_Pause;
    case Qt::Key_Print: return XK_Print;
    case Qt::Key_Home: return keypad ? XK_KP_Home : XK_Home;
    case Qt::Key_End: return keypad ? XK_KP_End : XK_End;
    case Qt::Key_Left: return keypad ? XK_KP_Left : XK_Left;
    case Qt::Key_Up: return keypad ? XK_KP_Up : XK_Up;
    case Qt::Key_Right: return keypad ? XK_KP_Right : XK_Right;
    case Qt::Key_Down: return keypad ? XK_KP_Down : XK_Down;
    case Qt::Key_PageUp: return keypad ? XK_KP_Page_Up : XK_Page_Up;
    case Qt::Key_PageDown: return keypad ? XK_KP_Page_Down : XK_Page_Down;
    case Qt::Key_Shift: return XK_Shift_L;
    case Qt::Key_Control: return XK_Control_L;
    case Qt::Key_Meta: return XK_Super_L;
    case Qt::Key_Super_L: return XK_Super_L;
    case Qt::Key_Super_R: return XK_Super_R;
    case Qt::Key_Alt: return XK_Alt_L;
    case Qt::Key_AltGr: return XK_ISO_Level3_Shift;
    case Qt::Key_CapsLock: return XK_Caps_Lock;
    case Qt::Key_NumLock: return XK_Num_Lock;
    case Qt::Key_ScrollLock: return XK_Scroll_Lock;
    case Qt::Key_Menu: return XK_Menu;
    case Qt::Key_F1: return XK_F1;
    case Qt::Key_F2: return XK_F2;
    case Qt::Key_F3: return XK_F3;
    case Qt::Key_F4: return XK_F4;
    case Qt::Key_F5: return XK_F5;
    case Qt::Key_F6: return XK_F6;
    case Qt::Key_F7: return XK_F7;
    case Qt::Key_F8: return XK_F8;
    case Qt::Key_F9: return XK_F9;
    case Qt::Key_F10: return XK_F10;
    case Qt::Key_F11: return XK_F11;
    case Qt::Key_F12: return XK_F12;
    default: break;
    }

    if (const QString txt = ev->text(); txt.size() == 1) {
        const uint cp = txt.at(0).unicode();
        if (cp >= 0x20 && cp <= 0x7e)
            return static_cast<quint32>(cp);
        if (cp > 0x7e)
            return static_cast<quint32>(0x01000000u | cp);
    }

    if (k >= 0x20 && k <= 0x7e) {
        // Fallback when Ctrl/Alt suppresses text() (e.g. Ctrl+C -> Key_C).
        if (k >= Qt::Key_A && k <= Qt::Key_Z && !(ev->modifiers() & Qt::ShiftModifier))
            return static_cast<quint32>(k - Qt::Key_A + 'a');
        return static_cast<quint32>(k);
    }
    return platform::nativeVirtualKeyToX11KeySym(ev);
}

void VncCanvasItem::keyPressEvent(QKeyEvent *ev) {
    if (!m_session || m_viewOnly) {
        ev->accept();
        return;
    }
    const quint32 sym = qtKeyToX11KeySym(ev);
    if (sym != 0) {
        if (!ev->isAutoRepeat() && ev->key() != Qt::Key_unknown)
            m_pressedByKey.insert(ev->key(), sym);
        if (!m_pressedSyms.contains(sym))
            m_pressedSyms.append(sym);
        m_session->queueKeyEvent(sym, true);
    }
    ev->accept();
}

void VncCanvasItem::keyReleaseEvent(QKeyEvent *ev) {
    if (!m_session || m_viewOnly) {
        ev->accept();
        return;
    }
    // Prefer the exact keysym sent on press so mid-keypress modifier changes cannot leave keys stuck.
    quint32 sym = 0;
    if (ev->key() != Qt::Key_unknown && m_pressedByKey.contains(ev->key()))
        sym = m_pressedByKey.take(ev->key());
    else
        sym = qtKeyToX11KeySym(ev);
    if (sym != 0) {
        m_pressedSyms.removeAll(sym);
        m_session->queueKeyEvent(sym, false);
    }
    ev->accept();
}

void VncCanvasItem::focusOutEvent(QFocusEvent *ev) {
    releaseAllHeldKeys();
    QQuickPaintedItem::focusOutEvent(ev);
}

void VncCanvasItem::releaseAllHeldKeys() {
    if (!m_session) {
        m_pressedByKey.clear();
        m_pressedSyms.clear();
        m_lastButtonMask = 0;
        return;
    }
    for (quint32 sym : std::as_const(m_pressedSyms))
        m_session->queueKeyEvent(sym, false);
    m_pressedByKey.clear();
    m_pressedSyms.clear();
    if (m_lastButtonMask != 0) {
        const int rx = m_hasLastRemotePos ? m_lastRemoteX : 0;
        const int ry = m_hasLastRemotePos ? m_lastRemoteY : 0;
        m_session->queuePointerEvent(rx, ry, 0);
        m_lastButtonMask = 0;
    }
}
