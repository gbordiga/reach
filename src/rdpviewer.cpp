#include "rdpviewer.h"
#include "platform/platform.h"

#include <QClipboard>
#include <QCursor>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QHostInfo>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QMetaObject>
#include <QMouseEvent>
#include <QMutexLocker>
#include <QPainter>
#include <QQuickWindow>
#include <QPixmap>
#include <QWheelEvent>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include <freerdp/addin.h>
#include <freerdp/channels/channels.h>
#include <freerdp/channels/cliprdr.h>
#include <freerdp/channels/disp.h>
#include <freerdp/channels/rdpgfx.h>
#include <freerdp/client.h>
#include <freerdp/client/channels.h>
#include <freerdp/client/cliprdr.h>
#include <freerdp/client/cmdline.h>
#include <freerdp/client/disp.h>
#include <freerdp/client/rdpgfx.h>
#include <freerdp/codec/color.h>
#include <freerdp/error.h>
#include <freerdp/freerdp.h>
#include <freerdp/gdi/gdi.h>
#include <freerdp/gdi/gfx.h>
#include <freerdp/graphics.h>
#include <freerdp/input.h>
#include <freerdp/scancode.h>
#include <freerdp/settings.h>
#include <freerdp/update.h>
#include <winpr/crt.h>
#include <winpr/input.h>
#include <winpr/ssl.h>
#include <winpr/synch.h>
#include <winpr/user.h>
#include <winpr/wlog.h>

namespace {

constexpr int kMaxLogLines = 24;
constexpr int kMaxOutgoingQueue = 2048;

thread_local QStringList *t_rdpLogLines = nullptr;
std::once_flag g_wlogInitOnce;

BOOL CALLBACK reachWLogMessageCallback(const wLogMessage *msg) {
    if (!msg || !msg->TextString)
        return TRUE;

    const QString text = QString::fromUtf8(msg->TextString).trimmed();
    if (text.isEmpty())
        return TRUE;

    if (t_rdpLogLines && msg->Level >= WLOG_WARN) {
        t_rdpLogLines->append(text);
        while (t_rdpLogLines->size() > kMaxLogLines)
            t_rdpLogLines->removeFirst();
    }
    return TRUE;
}

void installWLogCaptureOnce() {
    std::call_once(g_wlogInitOnce, []() {
        (void)winpr_InitializeSSL(WINPR_SSL_INIT_DEFAULT);
        (void)freerdp_register_addin_provider(freerdp_channels_load_static_addin_entry, 0);
        wLog *root = WLog_GetRoot();
        if (!root)
            return;
        if (!WLog_SetLogAppenderType(root, WLOG_APPENDER_CALLBACK))
            return;
        wLogAppender *appender = WLog_GetLogAppender(root);
        if (!appender)
            return;
        wLogCallbacks cb{};
        cb.message = reachWLogMessageCallback;
        if (!WLog_ConfigureAppender(appender, "callbacks", &cb))
            return;
        if (!WLog_OpenAppender(root))
            return;
        (void)WLog_SetLogLevel(root, WLOG_WARN);
    });
}

struct UplinkRdpPointer {
    rdpPointer base;
    QImage image;
};

struct UplinkRdpContext {
    rdpClientContext client;
    RdpSession *session = nullptr;
    quint64 generation = 0;
    HANDLE wakeEvent = nullptr;
    DispClientContext *disp = nullptr;
    CliprdrClientContext *cliprdr = nullptr;
    RdpgfxClientContext *gfx = nullptr;
    bool gfxInitialized = false;
    bool cliprdrUseLongNames = false;
    bool cliprdrReady = false;
    bool hasPendingResize = false;
    int pendingResizeW = 0;
    int pendingResizeH = 0;
    UINT32 pendingDesktopScale = 100;
    UINT32 pendingDeviceScale = 100;
};

UplinkRdpContext *asUplinkContext(rdpContext *context) {
    return reinterpret_cast<UplinkRdpContext *>(context);
}

UplinkRdpContext *asUplinkContext(freerdp *instance) {
    return instance ? asUplinkContext(instance->context) : nullptr;
}

QByteArray utf16LeWithCrlfAndNul(const QString &text) {
    QString normalized = text;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    normalized.replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
    const ushort *utf16 = normalized.utf16();
    const int units = normalized.size();
    QByteArray out((units + 1) * static_cast<int>(sizeof(char16_t)), '\0');
    if (units > 0)
        std::memcpy(out.data(), utf16, static_cast<size_t>(units) * sizeof(char16_t));
    return out;
}

QString fromUtf16LeBuffer(const BYTE *data, UINT32 sizeBytes) {
    if (!data || sizeBytes < sizeof(char16_t))
        return {};
    size_t units = sizeBytes / sizeof(char16_t);
    const auto *chars = reinterpret_cast<const char16_t *>(data);
    while (units > 0 && chars[units - 1] == u'\0')
        --units;
    QString text = QString::fromUtf16(chars, static_cast<qsizetype>(units));
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return text;
}

UINT sendMonitorLayout(UplinkRdpContext *ctx, int width, int height,
                       UINT32 desktopScaleFactor, UINT32 deviceScaleFactor) {
    if (!ctx || !ctx->disp || !ctx->disp->SendMonitorLayout)
        return CHANNEL_RC_NOT_CONNECTED;

    const QSize clamped = RdpSession::clampRemoteDimensions(width, height);
    const UINT32 desktopScale = std::clamp<UINT32>(desktopScaleFactor, 100, 500);
    const UINT32 deviceScale = RdpSession::computeDeviceScaleFactor(desktopScale);
    Q_UNUSED(deviceScaleFactor);
    DISPLAY_CONTROL_MONITOR_LAYOUT layout{};
    layout.Flags = DISPLAY_CONTROL_MONITOR_PRIMARY;
    layout.Left = 0;
    layout.Top = 0;
    layout.Width = static_cast<UINT32>(clamped.width());
    layout.Height = static_cast<UINT32>(clamped.height());
    layout.PhysicalWidth = static_cast<UINT32>(clamped.width());
    layout.PhysicalHeight = static_cast<UINT32>(clamped.height());
    layout.Orientation = 0; // 0 = Landscape
    layout.DesktopScaleFactor = desktopScale;
    layout.DeviceScaleFactor = deviceScale;
    return ctx->disp->SendMonitorLayout(ctx->disp, 1, &layout);
}

} // namespace

struct RdpCallbacks {
    static BOOL onPointerNew(rdpContext *context, rdpPointer *pointer) {
        auto *rp = reinterpret_cast<UplinkRdpPointer *>(pointer);
        if (!rp)
            return TRUE;
        new (&rp->image) QImage();
        if (pointer->width == 0 || pointer->height == 0
            || pointer->width > 256 || pointer->height > 256) {
            return TRUE;
        }
        QImage img(static_cast<int>(pointer->width), static_cast<int>(pointer->height),
                   QImage::Format_ARGB32);
        img.fill(Qt::transparent);
        const gdiPalette *palette = context && context->gdi ? &context->gdi->palette : nullptr;
        if (freerdp_image_copy_from_pointer_data(
                img.bits(), PIXEL_FORMAT_BGRA32,
                static_cast<UINT32>(img.bytesPerLine()), 0, 0,
                pointer->width, pointer->height,
                pointer->xorMaskData, pointer->lengthXorMask,
                pointer->andMaskData, pointer->lengthAndMask,
                pointer->xorBpp, palette)) {
            rp->image = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }
        return TRUE;
    }

    static void onPointerFree(rdpContext *context, rdpPointer *pointer) {
        Q_UNUSED(context);
        auto *rp = reinterpret_cast<UplinkRdpPointer *>(pointer);
        if (rp)
            rp->image.~QImage();
    }

    static BOOL onPointerSet(rdpContext *context, rdpPointer *pointer) {
        auto *ctx = asUplinkContext(context);
        auto *rp = reinterpret_cast<UplinkRdpPointer *>(pointer);
        if (!ctx || !ctx->session || !rp)
            return TRUE;
        ctx->session->updateCursorBitmap(
            rp->image,
            QPoint(static_cast<int>(pointer->xPos), static_cast<int>(pointer->yPos)),
            !rp->image.isNull());
        return TRUE;
    }

    static BOOL onPointerSetNull(rdpContext *context) {
        auto *ctx = asUplinkContext(context);
        if (ctx && ctx->session)
            ctx->session->updateCursorBitmap(QImage(), QPoint(), false);
        return TRUE;
    }

    static BOOL onPointerSetDefault(rdpContext *context) {
        auto *ctx = asUplinkContext(context);
        if (ctx && ctx->session)
            ctx->session->updateCursorBitmap(QImage(), QPoint(), true);
        return TRUE;
    }

    static BOOL onPointerSetPosition(rdpContext *context, UINT32 x, UINT32 y) {
        Q_UNUSED(context);
        Q_UNUSED(x);
        Q_UNUSED(y);
        return TRUE;
    }

    static UINT onDispCaps(DispClientContext *disp, UINT32 maxNumMonitors,
                           UINT32 maxAreaA, UINT32 maxAreaB) {
        Q_UNUSED(maxNumMonitors);
        Q_UNUSED(maxAreaA);
        Q_UNUSED(maxAreaB);
        auto *ctx = static_cast<UplinkRdpContext *>(disp ? disp->custom : nullptr);
        if (ctx && ctx->hasPendingResize) {
            ctx->hasPendingResize = false;
            (void)sendMonitorLayout(ctx, ctx->pendingResizeW, ctx->pendingResizeH,
                                    ctx->pendingDesktopScale, ctx->pendingDeviceScale);
        }
        return CHANNEL_RC_OK;
    }

    static UINT sendCliprdrFormatList(CliprdrClientContext *cliprdr) {
        if (!cliprdr || !cliprdr->ClientFormatList)
            return ERROR_INTERNAL_ERROR;

        CLIPRDR_FORMAT formats[2]{};
        formats[0].formatId = CF_UNICODETEXT;
        formats[1].formatId = CF_TEXT;

        CLIPRDR_FORMAT_LIST list{};
        list.common.msgType = CB_FORMAT_LIST;
        list.common.msgFlags = 0;
        list.numFormats = 2;
        list.formats = formats;
        return cliprdr->ClientFormatList(cliprdr, &list);
    }

    static UINT onCliprdrServerCapabilities(CliprdrClientContext *cliprdr,
                                            const CLIPRDR_CAPABILITIES *capabilities) {
        auto *ctx = static_cast<UplinkRdpContext *>(cliprdr ? cliprdr->custom : nullptr);
        if (!ctx || !capabilities)
            return CHANNEL_RC_OK;
        for (UINT32 i = 0; i < capabilities->cCapabilitiesSets; ++i) {
            const CLIPRDR_CAPABILITY_SET *cap = &capabilities->capabilitySets[i];
            if (cap && cap->capabilitySetType == CB_CAPSTYPE_GENERAL) {
                const auto *gen = reinterpret_cast<const CLIPRDR_GENERAL_CAPABILITY_SET *>(cap);
                ctx->cliprdrUseLongNames = (gen->generalFlags & CB_USE_LONG_FORMAT_NAMES) != 0;
            }
        }
        return CHANNEL_RC_OK;
    }

    static UINT onCliprdrMonitorReady(CliprdrClientContext *cliprdr,
                                      const CLIPRDR_MONITOR_READY *monitorReady) {
        Q_UNUSED(monitorReady);
        auto *ctx = static_cast<UplinkRdpContext *>(cliprdr ? cliprdr->custom : nullptr);
        if (!ctx || !cliprdr)
            return CHANNEL_RC_OK;

        CLIPRDR_GENERAL_CAPABILITY_SET general{};
        general.capabilitySetType = CB_CAPSTYPE_GENERAL;
        general.capabilitySetLength = CB_CAPSTYPE_GENERAL_LEN;
        general.version = CB_CAPS_VERSION_2;
        general.generalFlags = CB_USE_LONG_FORMAT_NAMES;

        CLIPRDR_CAPABILITIES caps{};
        caps.cCapabilitiesSets = 1;
        caps.capabilitySets = reinterpret_cast<CLIPRDR_CAPABILITY_SET *>(&general);
        if (cliprdr->ClientCapabilities) {
            const UINT rc = cliprdr->ClientCapabilities(cliprdr, &caps);
            if (rc != CHANNEL_RC_OK)
                return rc;
        }
        ctx->cliprdrReady = true;
        bool hasLocalText = false;
        if (ctx->session) {
            QMutexLocker locker(&ctx->session->m_clipboardMutex);
            hasLocalText = !ctx->session->m_localClipboardText.isEmpty();
        }
        return hasLocalText ? sendCliprdrFormatList(cliprdr) : CHANNEL_RC_OK;
    }

    static UINT onCliprdrServerFormatList(CliprdrClientContext *cliprdr,
                                           const CLIPRDR_FORMAT_LIST *formatList) {
        if (!cliprdr || !formatList)
            return CHANNEL_RC_OK;

        UINT32 desiredFormat = 0;
        for (UINT32 i = 0; i < formatList->numFormats; ++i) {
            const UINT32 id = formatList->formats[i].formatId;
            if (id == CF_UNICODETEXT) {
                desiredFormat = CF_UNICODETEXT;
                break;
            }
            if (id == CF_TEXT && desiredFormat == 0)
                desiredFormat = CF_TEXT;
        }

        if (cliprdr->ClientFormatListResponse) {
            CLIPRDR_FORMAT_LIST_RESPONSE resp{};
            resp.common.msgType = CB_FORMAT_LIST_RESPONSE;
            resp.common.msgFlags = CB_RESPONSE_OK;
            (void)cliprdr->ClientFormatListResponse(cliprdr, &resp);
        }

        if (desiredFormat != 0 && cliprdr->ClientFormatDataRequest) {
            CLIPRDR_FORMAT_DATA_REQUEST req{};
            req.common.msgType = CB_FORMAT_DATA_REQUEST;
            req.requestedFormatId = desiredFormat;
            cliprdr->lastRequestedFormatId = desiredFormat;
            (void)cliprdr->ClientFormatDataRequest(cliprdr, &req);
        }
        return CHANNEL_RC_OK;
    }

    static UINT onCliprdrServerFormatListResponse(CliprdrClientContext *cliprdr,
                                                   const CLIPRDR_FORMAT_LIST_RESPONSE *resp) {
        Q_UNUSED(cliprdr);
        Q_UNUSED(resp);
        return CHANNEL_RC_OK;
    }

    static UINT onCliprdrServerFormatDataRequest(CliprdrClientContext *cliprdr,
                                                  const CLIPRDR_FORMAT_DATA_REQUEST *request) {
        auto *ctx = static_cast<UplinkRdpContext *>(cliprdr ? cliprdr->custom : nullptr);
        if (!ctx || !ctx->session || !cliprdr || !cliprdr->ClientFormatDataResponse || !request)
            return CHANNEL_RC_OK;

        QString text;
        {
            QMutexLocker locker(&ctx->session->m_clipboardMutex);
            text = ctx->session->m_localClipboardText;
        }

        CLIPRDR_FORMAT_DATA_RESPONSE resp{};
        resp.common.msgType = CB_FORMAT_DATA_RESPONSE;

        if (request->requestedFormatId == CF_UNICODETEXT) {
            const QByteArray payload = utf16LeWithCrlfAndNul(text);
            resp.common.msgFlags = CB_RESPONSE_OK;
            resp.common.dataLen = static_cast<UINT32>(payload.size());
            resp.requestedFormatData = reinterpret_cast<const BYTE *>(payload.constData());
            return cliprdr->ClientFormatDataResponse(cliprdr, &resp);
        }
        if (request->requestedFormatId == CF_TEXT) {
            QString normalized = text;
            normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
            normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
            normalized.replace(QStringLiteral("\n"), QStringLiteral("\r\n"));
            QByteArray payload = normalized.toLatin1();
            payload.append('\0');
            resp.common.msgFlags = CB_RESPONSE_OK;
            resp.common.dataLen = static_cast<UINT32>(payload.size());
            resp.requestedFormatData = reinterpret_cast<const BYTE *>(payload.constData());
            return cliprdr->ClientFormatDataResponse(cliprdr, &resp);
        }

        resp.common.msgFlags = CB_RESPONSE_FAIL;
        resp.common.dataLen = 0;
        resp.requestedFormatData = nullptr;
        return cliprdr->ClientFormatDataResponse(cliprdr, &resp);
    }

    static UINT onCliprdrServerFormatDataResponse(CliprdrClientContext *cliprdr,
                                                   const CLIPRDR_FORMAT_DATA_RESPONSE *response) {
        auto *ctx = static_cast<UplinkRdpContext *>(cliprdr ? cliprdr->custom : nullptr);
        if (!ctx || !ctx->session || !response)
            return CHANNEL_RC_OK;
        if ((response->common.msgFlags & CB_RESPONSE_OK) == 0 || !response->requestedFormatData)
            return CHANNEL_RC_OK;

        QString clipText;
        if (cliprdr->lastRequestedFormatId == CF_UNICODETEXT) {
            clipText = fromUtf16LeBuffer(response->requestedFormatData, response->common.dataLen);
        } else {
            QByteArray raw(reinterpret_cast<const char *>(response->requestedFormatData),
                           static_cast<qsizetype>(response->common.dataLen));
            const int nulIdx = raw.indexOf('\0');
            if (nulIdx >= 0)
                raw.truncate(nulIdx);
            clipText = QString::fromUtf8(raw);
            clipText.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        }

        if (clipText.isEmpty())
            return CHANNEL_RC_OK;

        {
            QMutexLocker locker(&ctx->session->m_clipboardMutex);
            ctx->session->m_lastRemoteClipboardText = clipText;
        }
        RdpSession *session = ctx->session;
        const quint64 gen = ctx->generation;
        QMetaObject::invokeMethod(session, [session, gen, clipText]() {
            if (session->m_generation.load() != gen)
                return;
            if (QClipboard *cb = QGuiApplication::clipboard()) {
                if (cb->text() != clipText)
                    cb->setText(clipText);
            }
            emit session->remoteClipboardChanged(clipText);
        }, Qt::QueuedConnection);
        return CHANNEL_RC_OK;
    }

    static void onChannelConnected(void *context, const ChannelConnectedEventArgs *e) {
        auto *ctx = static_cast<UplinkRdpContext *>(context);
        if (!ctx || !e || !e->name)
            return;

        if (std::strcmp(e->name, RDPGFX_DVC_CHANNEL_NAME) == 0) {
            auto *gfx = static_cast<RdpgfxClientContext *>(e->pInterface);
            ctx->gfx = gfx;
            if (ctx->client.context.gdi && gfx && !ctx->gfxInitialized)
                ctx->gfxInitialized = gdi_graphics_pipeline_init(ctx->client.context.gdi, gfx) == TRUE;
            return;
        }
        if (std::strcmp(e->name, DISP_DVC_CHANNEL_NAME) == 0) {
            auto *disp = static_cast<DispClientContext *>(e->pInterface);
            ctx->disp = disp;
            if (disp) {
                disp->custom = ctx;
                disp->DisplayControlCaps = onDispCaps;
            }
            return;
        }
        if (std::strcmp(e->name, CLIPRDR_SVC_CHANNEL_NAME) == 0) {
            auto *cliprdr = static_cast<CliprdrClientContext *>(e->pInterface);
            ctx->cliprdr = cliprdr;
            if (cliprdr) {
                cliprdr->custom = ctx;
                cliprdr->ServerCapabilities = onCliprdrServerCapabilities;
                cliprdr->MonitorReady = onCliprdrMonitorReady;
                cliprdr->ServerFormatList = onCliprdrServerFormatList;
                cliprdr->ServerFormatListResponse = onCliprdrServerFormatListResponse;
                cliprdr->ServerFormatDataRequest = onCliprdrServerFormatDataRequest;
                cliprdr->ServerFormatDataResponse = onCliprdrServerFormatDataResponse;
            }
            return;
        }
        freerdp_client_OnChannelConnectedEventHandler(context, e);
    }

    static void onChannelDisconnected(void *context, const ChannelDisconnectedEventArgs *e) {
        auto *ctx = static_cast<UplinkRdpContext *>(context);
        if (!ctx || !e || !e->name)
            return;

        if (std::strcmp(e->name, RDPGFX_DVC_CHANNEL_NAME) == 0) {
            auto *gfx = static_cast<RdpgfxClientContext *>(e->pInterface);
            if (ctx->gfxInitialized && ctx->client.context.gdi && gfx)
                gdi_graphics_pipeline_uninit(ctx->client.context.gdi, gfx);
            ctx->gfx = nullptr;
            ctx->gfxInitialized = false;
            return;
        }
        if (std::strcmp(e->name, DISP_DVC_CHANNEL_NAME) == 0) {
            ctx->disp = nullptr;
            return;
        }
        if (std::strcmp(e->name, CLIPRDR_SVC_CHANNEL_NAME) == 0) {
            ctx->cliprdr = nullptr;
            ctx->cliprdrReady = false;
            return;
        }
        freerdp_client_OnChannelDisconnectedEventHandler(context, e);
    }

    static BOOL onBeginPaint(rdpContext *context) {
        Q_UNUSED(context);
        return TRUE;
    }

    static BOOL onEndPaint(rdpContext *context) {
        auto *ctx = asUplinkContext(context);
        if (!ctx || !ctx->session || !context->gdi)
            return TRUE;
        rdpGdi *gdi = context->gdi;
        if (gdi->suppressOutput || !gdi->primary || !gdi->primary->hdc)
            return TRUE;

        HGDI_WND hwnd = gdi->primary->hdc->hwnd;
        if (!hwnd || !hwnd->invalid || hwnd->invalid->null)
            return TRUE;

        const int x = hwnd->invalid->x;
        const int y = hwnd->invalid->y;
        const int w = hwnd->invalid->w;
        const int h = hwnd->invalid->h;
        hwnd->invalid->null = TRUE;
        hwnd->ninvalid = 0;

        if (w > 0 && h > 0)
            ctx->session->copyFrameRegionFromGdi(gdi, x, y, w, h, false);
        return TRUE;
    }

    static BOOL onDesktopResize(rdpContext *context) {
        auto *ctx = asUplinkContext(context);
        if (!ctx || !context->gdi || !context->settings)
            return FALSE;

        const UINT32 newW = freerdp_settings_get_uint32(context->settings, FreeRDP_DesktopWidth);
        const UINT32 newH = freerdp_settings_get_uint32(context->settings, FreeRDP_DesktopHeight);
        if (newW == 0 || newH == 0)
            return FALSE;

        if (!gdi_resize(context->gdi, newW, newH))
            return FALSE;

        const QString title = QString::fromUtf8(
            freerdp_settings_get_string(context->settings, FreeRDP_WindowTitle));
        if (ctx->session) {
            ctx->session->copyFrameRegionFromGdi(
                context->gdi, 0, 0, static_cast<int>(newW), static_cast<int>(newH), true);
            ctx->session->applyDesktopResize(static_cast<int>(newW), static_cast<int>(newH), title, ctx->generation);
        }
        return TRUE;
    }

    static BOOL onPlaySound(rdpContext *context, const PLAY_SOUND_UPDATE *playSound) {
        Q_UNUSED(playSound);
        auto *ctx = asUplinkContext(context);
        if (ctx && ctx->session) {
            RdpSession *session = ctx->session;
            QMetaObject::invokeMethod(session, [session]() {
                emit session->bell();
            }, Qt::QueuedConnection);
        }
        return TRUE;
    }

    static BOOL onPreConnect(freerdp *instance) {
        auto *ctx = asUplinkContext(instance);
        if (!ctx || !instance->context || !instance->context->settings)
            return FALSE;
        Q_UNUSED(ctx);
        return TRUE;
    }

    static BOOL onPostConnect(freerdp *instance) {
        auto *ctx = asUplinkContext(instance);
        if (!ctx || !instance->context)
            return FALSE;
        rdpContext *context = instance->context;
        if (!gdi_init(instance, PIXEL_FORMAT_BGRX32))
            return FALSE;

        if (ctx->gfx && !ctx->gfxInitialized)
            ctx->gfxInitialized = gdi_graphics_pipeline_init(context->gdi, ctx->gfx) == TRUE;

        if (context->update) {
            context->update->BeginPaint = onBeginPaint;
            context->update->EndPaint = onEndPaint;
            context->update->DesktopResize = onDesktopResize;
            context->update->PlaySound = onPlaySound;
        }

        if (context->graphics) {
            rdpPointer pointerProto{};
            pointerProto.size = sizeof(UplinkRdpPointer);
            pointerProto.New = onPointerNew;
            pointerProto.Free = onPointerFree;
            pointerProto.Set = onPointerSet;
            pointerProto.SetNull = onPointerSetNull;
            pointerProto.SetDefault = onPointerSetDefault;
            pointerProto.SetPosition = onPointerSetPosition;
            graphics_register_pointer(context->graphics, &pointerProto);
        }

        if (ctx->session && context->gdi) {
            const QString title = QString::fromUtf8(
                freerdp_settings_get_string(context->settings, FreeRDP_WindowTitle));
            ctx->session->copyFrameRegionFromGdi(
                context->gdi, 0, 0, context->gdi->width, context->gdi->height, true);
            ctx->session->applyDesktopResize(context->gdi->width, context->gdi->height, title, ctx->generation);
        }
        return TRUE;
    }

    static void onPostDisconnect(freerdp *instance) {
        auto *ctx = asUplinkContext(instance);
        if (!ctx || !instance->context)
            return;
        if (ctx->gfxInitialized && instance->context->gdi && ctx->gfx) {
            gdi_graphics_pipeline_uninit(instance->context->gdi, ctx->gfx);
            ctx->gfxInitialized = false;
        }
        ctx->gfx = nullptr;
        ctx->disp = nullptr;
        ctx->cliprdr = nullptr;
        ctx->cliprdrReady = false;
        gdi_free(instance);
    }

    static BOOL onAuthenticateEx(freerdp *instance, char **username, char **password,
                                 char **domain, rdp_auth_reason reason) {
        auto *ctx = asUplinkContext(instance);
        if (!ctx || !ctx->session)
            return FALSE;
        Q_UNUSED(reason);

        RdpSession *s = ctx->session;
        const bool haveUser = !s->m_username.isEmpty();
        const bool havePass = !s->m_password.isEmpty();
        const bool curPassMissing = !password || !*password || (*password)[0] == '\0';
        const bool curUserMissing = !username || !*username || (*username)[0] == '\0';

        // If we haven't already tried preset credentials in this callback pass and we have
        // non-empty credentials ready, fill them once for FreeRDP.
        if (!s->m_authSuppliedFromPreset.exchange(true)
            && ((havePass && curPassMissing) || (haveUser && curUserMissing))) {
            if (username && haveUser) {
                std::free(*username);
                *username = _strdup(s->m_username.toUtf8().constData());
            }
            if (password) {
                std::free(*password);
                *password = _strdup(s->m_password.toUtf8().constData());
            }
            if (domain && !s->m_domain.isEmpty()) {
                std::free(*domain);
                *domain = _strdup(s->m_domain.toUtf8().constData());
            }
            return TRUE;
        }

        // Credentials missing or rejected -> switch viewer cleanly into interactive auth_required.
        s->m_authPromptTriggered.store(true);
        s->m_authUsernameRequired.store(!haveUser || curUserMissing);
        return FALSE;
    }

    static DWORD onVerifyCertificateEx(freerdp *instance, const char *host, UINT16 port,
                                       const char *common_name, const char *subject,
                                       const char *issuer, const char *fingerprint, DWORD flags) {
        Q_UNUSED(host);
        Q_UNUSED(port);
        Q_UNUSED(common_name);
        Q_UNUSED(subject);
        Q_UNUSED(issuer);
        Q_UNUSED(fingerprint);
        Q_UNUSED(flags);
        auto *ctx = asUplinkContext(instance);
        if (ctx && ctx->session && ctx->session->m_ignoreCert)
            return 2; // Session-only trust when IgnoreCertificate is enabled.
        // TOFU (Trust On First Use): match historical `/cert:tofu` behavior and store cert.
        return 1;
    }

    static DWORD onVerifyChangedCertificateEx(freerdp *instance, const char *host, UINT16 port,
                                              const char *common_name, const char *subject,
                                              const char *issuer, const char *new_fingerprint,
                                              const char *old_subject, const char *old_issuer,
                                              const char *old_fingerprint, DWORD flags) {
        Q_UNUSED(port);
        Q_UNUSED(common_name);
        Q_UNUSED(old_subject);
        Q_UNUSED(old_issuer);
        Q_UNUSED(flags);
        auto *ctx = asUplinkContext(instance);
        if (!ctx || !ctx->session)
            return 0;
        RdpSession *s = ctx->session;
        if (s->m_ignoreCert)
            return 2;
        if (s->m_saveChangedCert.exchange(false))
            return 1;
        if (s->m_acceptChangedCertOnce.exchange(false))
            return 2;

        s->m_certPromptTriggered.store(true);
        s->setCertificateDetails(
            QString::fromUtf8(host ? host : ""),
            QString::fromUtf8(subject ? subject : ""),
            QString::fromUtf8(issuer ? issuer : ""),
            QString::fromUtf8(new_fingerprint ? new_fingerprint : ""),
            QString::fromUtf8(old_fingerprint ? old_fingerprint : ""));
        return 0;
    }

    static int onLogonErrorInfo(freerdp *instance, UINT32 data, UINT32 type) {
        auto *ctx = asUplinkContext(instance);
        if (!ctx || !ctx->session || !t_rdpLogLines)
            return 1;
        const char *typeStr = freerdp_get_logon_error_info_type(type);
        const char *dataStr = freerdp_get_logon_error_info_data(data);
        const QString line = QStringLiteral("Logon info: %1 / %2")
                                 .arg(QString::fromUtf8(typeStr ? typeStr : "?"),
                                      QString::fromUtf8(dataStr ? dataStr : "?"));
        t_rdpLogLines->append(line);
        while (t_rdpLogLines->size() > kMaxLogLines)
            t_rdpLogLines->removeFirst();
        return 1;
    }
};

RdpSession::RdpSession(QString hostId, QString hostName, QString host, int port,
                       QString username, QString domain, QString password,
                       bool ignoreCert, bool startFullscreen, bool audioEnabled,
                       bool dynamicResolution, bool canSaveCredentials,
                       QObject *parent)
    : QObject(parent)
    , m_hostId(std::move(hostId))
    , m_hostName(std::move(hostName))
    , m_host(std::move(host))
    , m_port((port >= 1 && port <= 65535) ? port : 3389)
    , m_username(std::move(username))
    , m_domain(std::move(domain))
    , m_password(std::move(password))
    , m_ignoreCert(ignoreCert)
    , m_startFullscreen(startFullscreen)
    , m_audioEnabled(audioEnabled)
    , m_dynamicResolution(dynamicResolution)
    , m_canSaveCredentials(canSaveCredentials) {
    installWLogCaptureOnce();
    if (QClipboard *cb = QGuiApplication::clipboard()) {
        QMutexLocker locker(&m_clipboardMutex);
        m_localClipboardText = cb->text();
    }
}

RdpSession::~RdpSession() {
    stopWorker();
}

void RdpSession::setDynamicResolution(bool enabled) {
    if (m_dynamicResolution == enabled)
        return;
    m_dynamicResolution = enabled;
    emit dynamicResolutionChanged();
}

QSize RdpSession::clampRemoteDimensions(int width, int height) {
    int w = std::clamp(width, DISPLAY_CONTROL_MIN_MONITOR_WIDTH, DISPLAY_CONTROL_MAX_MONITOR_WIDTH);
    w &= ~1; // MS-RDPEDISP requires even desktop widths.
    if (w < DISPLAY_CONTROL_MIN_MONITOR_WIDTH)
        w = DISPLAY_CONTROL_MIN_MONITOR_WIDTH;
    const int h = std::clamp(height, DISPLAY_CONTROL_MIN_MONITOR_HEIGHT,
                             DISPLAY_CONTROL_MAX_MONITOR_HEIGHT);
    return QSize(w, h);
}

quint32 RdpSession::computeDesktopScaleFactor(double devicePixelRatio) {
    if (!std::isfinite(devicePixelRatio) || devicePixelRatio <= 0.0)
        return 100;
    const int pct = static_cast<int>(std::lround(devicePixelRatio * 100.0));
    return static_cast<quint32>(std::clamp(pct, 100, 500));
}

quint32 RdpSession::computeDeviceScaleFactor(quint32 desktopScaleFactor) {
    // MS-RDPEDISP only allows 100, 140, or 180.
    if (desktopScaleFactor >= 160)
        return 180;
    if (desktopScaleFactor >= 120)
        return 140;
    return 100;
}

bool RdpSession::isAuthFailureCode(quint32 errorCode) {
    switch (errorCode) {
    case FREERDP_ERROR_AUTHENTICATION_FAILED:
    case FREERDP_ERROR_CONNECT_LOGON_FAILURE:
    case FREERDP_ERROR_CONNECT_WRONG_PASSWORD:
    case FREERDP_ERROR_CONNECT_ACCESS_DENIED:
    case FREERDP_ERROR_CONNECT_NO_OR_MISSING_CREDENTIALS:
    case FREERDP_ERROR_CONNECT_PASSWORD_EXPIRED:
    case FREERDP_ERROR_CONNECT_PASSWORD_MUST_CHANGE:
    case FREERDP_ERROR_CONNECT_ACCOUNT_DISABLED:
    case FREERDP_ERROR_CONNECT_ACCOUNT_RESTRICTION:
    case FREERDP_ERROR_CONNECT_ACCOUNT_LOCKED_OUT:
    case FREERDP_ERROR_CONNECT_ACCOUNT_EXPIRED:
    case FREERDP_ERROR_CONNECT_LOGON_TYPE_NOT_GRANTED:
    case FREERDP_ERROR_INSUFFICIENT_PRIVILEGES:
        return true;
    default:
        return false;
    }
}

void RdpSession::start(int initialWidth, int initialHeight, double devicePixelRatio) {
    stopWorker();
    if (initialWidth > 0 && initialHeight > 0) {
        const QSize clamped = clampRemoteDimensions(initialWidth, initialHeight);
        m_initialWidth = clamped.width();
        m_initialHeight = clamped.height();
    }
    if (std::isfinite(devicePixelRatio) && devicePixelRatio > 0.0) {
        m_devicePixelRatio = devicePixelRatio;
        m_desktopScaleFactor = computeDesktopScaleFactor(devicePixelRatio);
        m_deviceScaleFactor = computeDeviceScaleFactor(m_desktopScaleFactor);
    }
    m_stopRequested.store(false);
    m_lastRequestedWidth = 0;
    m_lastRequestedHeight = 0;
    m_lastRequestedDesktopScale = m_desktopScaleFactor;
    m_certPromptTriggered.store(false);
    setCertificateDetails({}, {}, {}, {}, {});
    {
        QMutexLocker locker(&m_fbMutex);
        m_frontBuffer = QImage();
    }
    {
        QMutexLocker locker(&m_cursorMutex);
        m_cursorImage = QImage();
        m_cursorHotspot = QPoint();
        m_cursorVisible = true;
    }
    m_remoteWidth = 0;
    m_remoteHeight = 0;
    m_desktopName.clear();
    emit desktopInfoChanged();
    emit cursorChanged();
    emit frameUpdated();

    const quint64 gen = ++m_generation;
    setSessionState(QStringLiteral("connecting"));
    m_worker = std::thread([this, gen]() { runWorker(gen); });
}

void RdpSession::reconnect() {
    start(m_lastRequestedWidth > 0 ? m_lastRequestedWidth : m_initialWidth,
          m_lastRequestedHeight > 0 ? m_lastRequestedHeight : m_initialHeight,
          m_devicePixelRatio);
}

void RdpSession::retryWithCredentials(const QString &username, const QString &domain,
                                      const QString &password, bool savePassword) {
    stopWorker();
    if (!username.isNull())
        m_username = username.trimmed();
    if (!domain.isNull())
        m_domain = domain.trimmed();
    m_password = password;
    emit desktopInfoChanged();
    if (savePassword && m_canSaveCredentials && !m_hostId.isEmpty())
        emit saveCredentialsRequested(m_hostId, m_username, m_domain, password, true);
    reconnect();
}

void RdpSession::retryWithCertificateTrust(bool saveNewCert) {
    // Stop any dying worker first so it cannot consume the new one-shot trust flags.
    stopWorker();
    if (saveNewCert)
        m_saveChangedCert.store(true);
    else
        m_acceptChangedCertOnce.store(true);
    reconnect();
}

void RdpSession::disconnectSession() {
    stopWorker();
    setSessionState(QStringLiteral("disconnected"));
}

void RdpSession::notifyWindowClosed() {
    disconnectSession();
    emit windowClosed();
}

void RdpSession::requestRemoteResize(int width, int height, double devicePixelRatio) {
    if (!m_dynamicResolution || m_state != QStringLiteral("connected"))
        return;
    const QSize clamped = clampRemoteDimensions(width, height);
    const double effDpr = (std::isfinite(devicePixelRatio) && devicePixelRatio > 0.0)
        ? devicePixelRatio
        : m_devicePixelRatio;
    const quint32 desktopScale = computeDesktopScaleFactor(effDpr);
    const quint32 deviceScale = computeDeviceScaleFactor(desktopScale);
    if (clamped.width() == m_remoteWidth && clamped.height() == m_remoteHeight
        && desktopScale == m_desktopScaleFactor)
        return;
    if (clamped.width() == m_lastRequestedWidth && clamped.height() == m_lastRequestedHeight
        && desktopScale == m_lastRequestedDesktopScale)
        return;
    m_devicePixelRatio = effDpr;
    m_desktopScaleFactor = desktopScale;
    m_deviceScaleFactor = deviceScale;
    m_lastRequestedWidth = clamped.width();
    m_lastRequestedHeight = clamped.height();
    m_lastRequestedDesktopScale = desktopScale;

    OutgoingEvent ev;
    ev.type = OutgoingEvent::Resize;
    ev.width = clamped.width();
    ev.height = clamped.height();
    ev.desktopScaleFactor = desktopScale;
    ev.deviceScaleFactor = deviceScale;
    enqueueEvent(std::move(ev));
}

void RdpSession::sendCtrlAltDel() {
    const quint32 seq[] = {RDP_SCANCODE_LCONTROL, RDP_SCANCODE_LMENU, RDP_SCANCODE_DELETE};
    for (quint32 sc : seq)
        queueKeyEvent(sc, true);
    for (int i = 2; i >= 0; --i)
        queueKeyEvent(seq[i], false);
}

void RdpSession::sendWinKey() {
    queueKeyEvent(RDP_SCANCODE_LWIN, true);
    queueKeyEvent(RDP_SCANCODE_LWIN, false);
}

void RdpSession::sendClipboardText(const QString &text) {
    {
        QMutexLocker locker(&m_clipboardMutex);
        m_localClipboardText = text;
    }
    OutgoingEvent ev;
    ev.type = OutgoingEvent::ClipboardAdvertise;
    enqueueEvent(std::move(ev));
}

void RdpSession::sendSystemClipboard() {
    QClipboard *cb = QGuiApplication::clipboard();
    if (!cb)
        return;
    const QString text = cb->text();
    if (text.isEmpty())
        return;
    {
        QMutexLocker locker(&m_clipboardMutex);
        if (text == m_lastRemoteClipboardText && text == m_localClipboardText)
            return;
    }
    sendClipboardText(text);
}

void RdpSession::queueMouseEvent(int x, int y, quint16 flags, bool extended) {
    OutgoingEvent ev;
    ev.type = extended ? OutgoingEvent::ExtendedMouse : OutgoingEvent::Mouse;
    ev.x = x;
    ev.y = y;
    ev.flags = flags;
    enqueueEvent(std::move(ev));
}

void RdpSession::queueKeyEvent(quint32 rdpScancode, bool down) {
    OutgoingEvent ev;
    ev.type = OutgoingEvent::Key;
    ev.scancode = rdpScancode;
    ev.down = down;
    enqueueEvent(std::move(ev));
}

void RdpSession::queueUnicodeKeyEvent(quint16 utf16Unit, bool down) {
    OutgoingEvent ev;
    ev.type = OutgoingEvent::UnicodeKey;
    ev.unicodeChar = utf16Unit;
    ev.down = down;
    enqueueEvent(std::move(ev));
}

void RdpSession::paintTo(QPainter *painter, const QRectF &targetRect, bool smooth) {
    QMutexLocker locker(&m_fbMutex);
    if (m_frontBuffer.isNull())
        return;
    painter->save();
    painter->setRenderHint(QPainter::SmoothPixmapTransform, smooth);
    painter->drawImage(targetRect, m_frontBuffer);
    painter->restore();
}

QImage RdpSession::currentCursorImage(QPoint *hotspot, bool *visible) const {
    QMutexLocker locker(&m_cursorMutex);
    if (hotspot)
        *hotspot = m_cursorHotspot;
    if (visible)
        *visible = m_cursorVisible;
    return m_cursorImage;
}

void RdpSession::enqueueEvent(OutgoingEvent ev) {
    {
        QMutexLocker locker(&m_queueMutex);
        // Coalesce consecutive pointer moves so dragging remains smooth under latency.
        if (ev.type == OutgoingEvent::Mouse && ev.flags == PTR_FLAGS_MOVE
            && !m_outgoing.empty()
            && m_outgoing.back().type == OutgoingEvent::Mouse
            && m_outgoing.back().flags == PTR_FLAGS_MOVE) {
            m_outgoing.back() = ev;
            wakeWorker();
            return;
        }
        // Coalesce pending resize targets to the newest viewport dimensions.
        if (ev.type == OutgoingEvent::Resize) {
            for (auto it = m_outgoing.rbegin(); it != m_outgoing.rend(); ++it) {
                if (it->type == OutgoingEvent::Resize) {
                    *it = ev;
                    wakeWorker();
                    return;
                }
            }
        }
        if (static_cast<int>(m_outgoing.size()) >= kMaxOutgoingQueue)
            m_outgoing.pop_front();
        m_outgoing.push_back(std::move(ev));
    }
    wakeWorker();
}

void RdpSession::wakeWorker() {
    QMutexLocker locker(&m_wakeMutex);
    if (m_wakeEventHandle)
        (void)SetEvent(static_cast<HANDLE>(m_wakeEventHandle));
}

void RdpSession::stopWorker() {
    m_stopRequested.store(true);
    ++m_generation;
    {
        QMutexLocker locker(&m_wakeMutex);
        if (m_activeContext)
            (void)freerdp_abort_connect_context(m_activeContext);
        if (m_wakeEventHandle)
            (void)SetEvent(static_cast<HANDLE>(m_wakeEventHandle));
    }
    if (m_worker.joinable())
        m_worker.join();
    QMutexLocker locker(&m_queueMutex);
    m_outgoing.clear();
}

void RdpSession::setSessionState(const QString &state, const QString &error,
                                 bool needsUsername, const QString &diagnostic) {
    if (m_state == state && m_errorMessage == error
        && m_needsUsername == needsUsername && m_diagnosticLog == diagnostic) {
        return;
    }
    m_state = state;
    m_errorMessage = error;
    m_needsUsername = needsUsername;
    m_diagnosticLog = diagnostic;
    emit stateChanged();
}

void RdpSession::setCertificateDetails(const QString &host, const QString &subject,
                                       const QString &issuer, const QString &fingerprint,
                                       const QString &oldFingerprint) {
    QMutexLocker locker(&m_certMutex);
    m_certHost = host;
    m_certSubject = subject;
    m_certIssuer = issuer;
    m_certFingerprint = fingerprint;
    m_certOldFingerprint = oldFingerprint;
}

void RdpSession::copyFrameRegionFromGdi(const void *gdiPtr, int x, int y, int w, int h, bool fullReset) {
    const auto *gdi = static_cast<const rdpGdi *>(gdiPtr);
    if (!gdi || !gdi->primary_buffer || gdi->width <= 0 || gdi->height <= 0 || gdi->stride == 0)
        return;

    const int srcW = gdi->width;
    const int srcH = gdi->height;
    if (srcW > INT_MAX / 4)
        return;
    const size_t minStride = static_cast<size_t>(srcW) * 4u;
    const size_t stride = static_cast<size_t>(gdi->stride);
    if (stride < minStride)
        return;

    bool emitFrame = false;
    {
        QMutexLocker locker(&m_fbMutex);
        if (fullReset || m_frontBuffer.isNull()
            || m_frontBuffer.width() != srcW || m_frontBuffer.height() != srcH) {
            m_frontBuffer = QImage(srcW, srcH, QImage::Format_RGB32);
            if (m_frontBuffer.isNull())
                return;
            for (int row = 0; row < srcH; ++row) {
                std::memcpy(m_frontBuffer.scanLine(row),
                            gdi->primary_buffer + static_cast<size_t>(row) * stride,
                            minStride);
            }
            emitFrame = true;
        } else {
            const int x0 = std::clamp(x, 0, srcW);
            const int y0 = std::clamp(y, 0, srcH);
            const int x1 = std::clamp(x + w, 0, srcW);
            const int y1 = std::clamp(y + h, 0, srcH);
            if (x1 > x0 && y1 > y0) {
                const size_t copyBytes = static_cast<size_t>(x1 - x0) * 4u;
                const size_t xOffset = static_cast<size_t>(x0) * 4u;
                for (int row = y0; row < y1; ++row) {
                    std::memcpy(m_frontBuffer.scanLine(row) + xOffset,
                                gdi->primary_buffer + static_cast<size_t>(row) * stride + xOffset,
                                copyBytes);
                }
                emitFrame = true;
            }
        }
    }

    if (emitFrame) {
        QMetaObject::invokeMethod(this, [this]() {
            emit frameUpdated();
        }, Qt::QueuedConnection);
    }
}

void RdpSession::applyDesktopResize(int width, int height, const QString &desktopName, quint64 generation) {
    QMetaObject::invokeMethod(this, [this, width, height, desktopName, generation]() {
        if (generation != 0 && m_generation.load() != generation)
            return;
        m_remoteWidth = width;
        m_remoteHeight = height;
        if (!desktopName.isEmpty())
            m_desktopName = desktopName;
        emit desktopInfoChanged();
    }, Qt::QueuedConnection);
}

void RdpSession::updateCursorBitmap(const QImage &image, const QPoint &hotspot, bool visible) {
    {
        QMutexLocker locker(&m_cursorMutex);
        m_cursorImage = image;
        m_cursorHotspot = hotspot;
        m_cursorVisible = visible;
    }
    QMetaObject::invokeMethod(this, [this]() {
        emit cursorChanged();
    }, Qt::QueuedConnection);
}

void RdpSession::runWorker(quint64 generation) {
    QStringList localLogLines;
    t_rdpLogLines = &localLogLines;

    auto cleanupThreadLog = [&]() { t_rdpLogLines = nullptr; };

    m_authPromptTriggered.store(false);
    m_authUsernameRequired.store(false);
    m_authSuppliedFromPreset.store(false);
    m_certPromptTriggered.store(false);

    freerdp *instance = freerdp_new();
    if (!instance) {
        cleanupThreadLog();
        QMetaObject::invokeMethod(this, [this, generation]() {
            if (m_generation.load() == generation)
                setSessionState(QStringLiteral("error"), tr("Could not allocate RDP client."));
        }, Qt::QueuedConnection);
        return;
    }

    instance->ContextSize = sizeof(UplinkRdpContext);
    instance->PreConnect = RdpCallbacks::onPreConnect;
    instance->PostConnect = RdpCallbacks::onPostConnect;
    instance->PostDisconnect = RdpCallbacks::onPostDisconnect;
    instance->LoadChannels = freerdp_client_load_channels;
    instance->AuthenticateEx = RdpCallbacks::onAuthenticateEx;
    instance->VerifyCertificateEx = RdpCallbacks::onVerifyCertificateEx;
    instance->VerifyChangedCertificateEx = RdpCallbacks::onVerifyChangedCertificateEx;
    instance->LogonErrorInfo = RdpCallbacks::onLogonErrorInfo;

    if (!freerdp_context_new(instance) || !instance->context || !instance->context->settings) {
        freerdp_free(instance);
        cleanupThreadLog();
        QMetaObject::invokeMethod(this, [this, generation]() {
            if (m_generation.load() == generation)
                setSessionState(QStringLiteral("error"), tr("Could not initialize RDP context."));
        }, Qt::QueuedConnection);
        return;
    }

    auto *ctx = asUplinkContext(instance);
    ctx->session = this;
    ctx->generation = generation;
    ctx->wakeEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);

    rdpContext *context = instance->context;
    rdpSettings *settings = context->settings;

    PubSub_SubscribeChannelConnected(context->pubSub, RdpCallbacks::onChannelConnected);
    PubSub_SubscribeChannelDisconnected(context->pubSub, RdpCallbacks::onChannelDisconnected);

    {
        QMutexLocker locker(&m_wakeMutex);
        m_activeContext = context;
        m_wakeEventHandle = ctx->wakeEvent;
    }

    auto configureSettings = [&]() -> bool {
        const QSize initialSize = clampRemoteDimensions(m_initialWidth, m_initialHeight);
        const QByteArray hostUtf8 = m_host.toUtf8();
        const QByteArray localHostUtf8 = QHostInfo::localHostName().left(15).toUtf8();

        bool settingsOk = true;
        settingsOk &= freerdp_settings_set_string(settings, FreeRDP_ServerHostname, hostUtf8.constData()) == TRUE;
        settingsOk &= freerdp_settings_set_uint32(settings, FreeRDP_ServerPort, static_cast<UINT32>(m_port)) == TRUE;
        if (!localHostUtf8.isEmpty())
            settingsOk &= freerdp_settings_set_string(settings, FreeRDP_ClientHostname, localHostUtf8.constData()) == TRUE;
        if (!m_username.isEmpty())
            settingsOk &= freerdp_settings_set_string(settings, FreeRDP_Username, m_username.toUtf8().constData()) == TRUE;
        if (!m_password.isEmpty())
            settingsOk &= freerdp_settings_set_string(settings, FreeRDP_Password, m_password.toUtf8().constData()) == TRUE;
        if (!m_domain.isEmpty())
            settingsOk &= freerdp_settings_set_string(settings, FreeRDP_Domain, m_domain.toUtf8().constData()) == TRUE;

        settingsOk &= freerdp_settings_set_uint32(settings, FreeRDP_DesktopWidth, static_cast<UINT32>(initialSize.width())) == TRUE;
        settingsOk &= freerdp_settings_set_uint32(settings, FreeRDP_DesktopHeight, static_cast<UINT32>(initialSize.height())) == TRUE;
        settingsOk &= freerdp_settings_set_uint32(settings, FreeRDP_DesktopScaleFactor, m_desktopScaleFactor) == TRUE;
        settingsOk &= freerdp_settings_set_uint32(settings, FreeRDP_DeviceScaleFactor, m_deviceScaleFactor) == TRUE;
        settingsOk &= freerdp_settings_set_uint32(settings, FreeRDP_ColorDepth, 32) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_SoftwareGdi, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_IgnoreCertificate, m_ignoreCert ? TRUE : FALSE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_AutoAcceptCertificate, m_ignoreCert ? TRUE : FALSE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_CertificateCallbackPreferPEM, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_SupportGraphicsPipeline, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_SupportDisplayControl, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_DynamicResolutionUpdate,
                                               m_dynamicResolution ? TRUE : FALSE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_SupportDynamicChannels, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_RedirectClipboard, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_AudioPlayback, m_audioEnabled ? TRUE : FALSE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_FastPathOutput, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_FastPathInput, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_UnicodeInput, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_FrameMarkerCommandEnabled, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_BitmapCacheEnabled, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_RemoteFxCodec, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_NSCodec, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_TcpKeepAlive, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_AutoReconnectionEnabled, TRUE) == TRUE;
        settingsOk &= freerdp_settings_set_uint32(settings, FreeRDP_AutoReconnectMaxRetries, 5) == TRUE;
        settingsOk &= freerdp_settings_set_bool(settings, FreeRDP_GrabKeyboard, FALSE) == TRUE;
        return settingsOk;
    };

    auto dispatchOutgoing = [&]() {
        std::deque<OutgoingEvent> batch;
        {
            QMutexLocker locker(&m_queueMutex);
            batch.swap(m_outgoing);
        }
        for (const OutgoingEvent &ev : batch) {
            if (m_stopRequested.load() || m_generation.load() != generation)
                break;
            switch (ev.type) {
            case OutgoingEvent::Mouse:
                if (context->input) {
                    (void)freerdp_input_send_mouse_event(
                        context->input, ev.flags,
                        static_cast<UINT16>(std::max(0, ev.x)),
                        static_cast<UINT16>(std::max(0, ev.y)));
                }
                break;
            case OutgoingEvent::ExtendedMouse:
                if (context->input) {
                    (void)freerdp_input_send_extended_mouse_event(
                        context->input, ev.flags,
                        static_cast<UINT16>(std::max(0, ev.x)),
                        static_cast<UINT16>(std::max(0, ev.y)));
                }
                break;
            case OutgoingEvent::Key:
                if (context->input) {
                    if (ev.scancode == RDP_SCANCODE_PAUSE) {
                        if (ev.down)
                            (void)freerdp_input_send_keyboard_pause_event(context->input);
                    } else {
                        (void)freerdp_input_send_keyboard_event_ex(
                            context->input, ev.down ? TRUE : FALSE, FALSE, ev.scancode);
                    }
                }
                break;
            case OutgoingEvent::UnicodeKey:
                if (context->input) {
                    (void)freerdp_input_send_unicode_keyboard_event(
                        context->input, ev.down ? 0 : KBD_FLAGS_RELEASE, ev.unicodeChar);
                }
                break;
            case OutgoingEvent::Resize:
                if (ctx->disp && ctx->disp->SendMonitorLayout) {
                    (void)sendMonitorLayout(ctx, ev.width, ev.height,
                                            ev.desktopScaleFactor, ev.deviceScaleFactor);
                } else {
                    ctx->hasPendingResize = true;
                    ctx->pendingResizeW = ev.width;
                    ctx->pendingResizeH = ev.height;
                    ctx->pendingDesktopScale = ev.desktopScaleFactor;
                    ctx->pendingDeviceScale = ev.deviceScaleFactor;
                }
                break;
            case OutgoingEvent::ClipboardAdvertise:
                if (ctx->cliprdr && ctx->cliprdrReady)
                    (void)RdpCallbacks::sendCliprdrFormatList(ctx->cliprdr);
                break;
            }
        }
    };

    auto runEventLoop = [&]() {
        while (!m_stopRequested.load() && m_generation.load() == generation
               && !freerdp_shall_disconnect_context(context)) {
            HANDLE handles[MAXIMUM_WAIT_OBJECTS]{};
            DWORD count = freerdp_get_event_handles(context, handles, MAXIMUM_WAIT_OBJECTS - 1);
            if (count == 0)
                break;
            if (ctx->wakeEvent)
                handles[count++] = ctx->wakeEvent;

            const DWORD waitRes = WaitForMultipleObjects(count, handles, FALSE, 500);
            if (waitRes == WAIT_FAILED)
                break;

            if (ctx->wakeEvent)
                (void)ResetEvent(ctx->wakeEvent);

            dispatchOutgoing();

            if (!freerdp_check_event_handles(context))
                break;
        }
    };

    auto reportOutcome = [&](bool connected, UINT32 lastErr, UINT32 errInfo, const QString &diag) {
        const bool certPrompt = m_certPromptTriggered.load();
        const bool authFailure = m_authPromptTriggered.load() || isAuthFailureCode(lastErr);
        const bool needUser = m_authUsernameRequired.load() || m_username.isEmpty();

        if (certPrompt && !m_ignoreCert) {
            const QString msg = tr("The server certificate for %1:%2 does not match the stored fingerprint.")
                                    .arg(m_host)
                                    .arg(m_port);
            QMetaObject::invokeMethod(this, [this, generation, msg, diag]() {
                if (m_generation.load() == generation)
                    setSessionState(QStringLiteral("cert_required"), msg, false, diag);
            }, Qt::QueuedConnection);
            return;
        }

        if (authFailure) {
            const QString msg = (lastErr == FREERDP_ERROR_CONNECT_WRONG_PASSWORD
                                 || lastErr == FREERDP_ERROR_CONNECT_LOGON_FAILURE
                                 || lastErr == FREERDP_ERROR_AUTHENTICATION_FAILED)
                ? tr("Authentication failed — check your username, domain, or password.")
                : tr("Enter credentials for %1:%2.").arg(m_host).arg(m_port);
            QMetaObject::invokeMethod(this, [this, generation, msg, needUser, diag]() {
                if (m_generation.load() == generation)
                    setSessionState(QStringLiteral("auth_required"), msg, needUser, diag);
            }, Qt::QueuedConnection);
            return;
        }

        if (connected) {
            // Server or remote user signed out / closed cleanly unless error info reports a fault.
            if (errInfo == 0
                || errInfo == ERRINFO_LOGOFF_BY_USER
                || errInfo == ERRINFO_RPC_INITIATED_DISCONNECT
                || errInfo == ERRINFO_RPC_INITIATED_DISCONNECT_BY_USER
                || errInfo == ERRINFO_RPC_INITIATED_LOGOFF) {
                QMetaObject::invokeMethod(this, [this, generation, diag]() {
                    if (m_generation.load() == generation)
                        setSessionState(QStringLiteral("disconnected"), {}, false, diag);
                }, Qt::QueuedConnection);
                return;
            }
        }

        QString errMsg;
        if (lastErr != FREERDP_ERROR_SUCCESS) {
            const char *str = freerdp_get_last_error_string(lastErr);
            if (str && str[0] != '\0')
                errMsg = QString::fromUtf8(str);
        }
        if (errMsg.isEmpty() && !localLogLines.isEmpty())
            errMsg = localLogLines.last();
        if (errMsg.isEmpty())
            errMsg = tr("Unable to connect to RDP server %1:%2.").arg(m_host).arg(m_port);

        QMetaObject::invokeMethod(this, [this, generation, errMsg, diag]() {
            if (m_generation.load() == generation)
                setSessionState(QStringLiteral("error"), errMsg, false, diag);
        }, Qt::QueuedConnection);
    };

    bool connected = false;
    if (!m_stopRequested.load() && m_generation.load() == generation) {
        if (!configureSettings()) {
            m_saveChangedCert.store(false);
            m_acceptChangedCertOnce.store(false);
            QMetaObject::invokeMethod(this, [this, generation]() {
                if (m_generation.load() == generation)
                    setSessionState(QStringLiteral("error"), tr("Could not configure RDP connection settings."));
            }, Qt::QueuedConnection);
        } else {
            connected = freerdp_connect(instance) == TRUE;
            // Always consume one-time certificate trust flags so they cannot leak into later retries.
            m_saveChangedCert.store(false);
            m_acceptChangedCertOnce.store(false);
            if (connected && !m_stopRequested.load() && m_generation.load() == generation) {
                QMetaObject::invokeMethod(this, [this, generation]() {
                    if (m_generation.load() == generation)
                        setSessionState(QStringLiteral("connected"));
                }, Qt::QueuedConnection);

                runEventLoop();
            }
        }
    }

    const UINT32 lastErr = freerdp_get_last_error(context);
    const UINT32 errInfo = connected ? freerdp_error_info(instance) : 0;
    const QString diag = localLogLines.join(QLatin1Char('\n'));

    if (connected)
        (void)freerdp_disconnect(instance);

    {
        QMutexLocker locker(&m_wakeMutex);
        m_activeContext = nullptr;
        m_wakeEventHandle = nullptr;
    }

    (void)PubSub_UnsubscribeChannelConnected(context->pubSub, RdpCallbacks::onChannelConnected);
    (void)PubSub_UnsubscribeChannelDisconnected(context->pubSub, RdpCallbacks::onChannelDisconnected);
    if (ctx->wakeEvent) {
        (void)CloseHandle(ctx->wakeEvent);
        ctx->wakeEvent = nullptr;
    }
    freerdp_context_free(instance);
    freerdp_free(instance);
    cleanupThreadLog();

    if (m_stopRequested.load() || m_generation.load() != generation)
        return;

    reportOutcome(connected, lastErr, errInfo, diag);
}

quint32 RdpSession::x11KeycodeToRdpScancode(quint32 keycode) {
    if (keycode < 8)
        return 0;

    // Handle evdev+8 extended / right-hand / special keys explicitly so Right Alt (AltGr),
    // Right Ctrl, Windows keys, arrows, and nav keys keep exact RDP_SCANCODE_* extended bits.
    switch (keycode) {
    case 62: return RDP_SCANCODE_RSHIFT;
    case 104: return RDP_SCANCODE_RETURN_KP;
    case 105: return RDP_SCANCODE_RCONTROL;
    case 106: return RDP_SCANCODE_DIVIDE;
    case 107: return RDP_SCANCODE_PRINTSCREEN;
    case 108: return RDP_SCANCODE_RMENU;
    case 110: return RDP_SCANCODE_HOME;
    case 111: return RDP_SCANCODE_UP;
    case 112: return RDP_SCANCODE_PRIOR;
    case 113: return RDP_SCANCODE_LEFT;
    case 114: return RDP_SCANCODE_RIGHT;
    case 115: return RDP_SCANCODE_END;
    case 116: return RDP_SCANCODE_DOWN;
    case 117: return RDP_SCANCODE_NEXT;
    case 118: return RDP_SCANCODE_INSERT;
    case 119: return RDP_SCANCODE_DELETE;
    case 127: return RDP_SCANCODE_PAUSE;
    case 133: return RDP_SCANCODE_LWIN;
    case 134: return RDP_SCANCODE_RWIN;
    case 135: return RDP_SCANCODE_APPS;
    default: break;
    }

    const DWORD vk = GetVirtualKeyCodeFromKeycode(keycode, WINPR_KEYCODE_TYPE_XKB);
    if (vk == 0 || vk == VK_NONE)
        return 0;
    const DWORD sc = GetVirtualScanCodeFromVirtualKeyCode(vk, WINPR_KBD_TYPE_IBM_ENHANCED);
    return static_cast<quint32>(sc);
}

quint32 RdpSession::qtKeyToRdpScancode(const QKeyEvent *ev) {
    if (!ev)
        return 0;

    if (const quint32 sc = platform::nativeKeyEventToRdpScancode(ev); sc != 0)
        return sc;

    const int k = ev->key();
    const bool keypad = (ev->modifiers() & Qt::KeypadModifier);

    switch (k) {
    case Qt::Key_Escape: return RDP_SCANCODE_ESCAPE;
    case Qt::Key_Backspace: return RDP_SCANCODE_BACKSPACE;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return RDP_SCANCODE_TAB;
    case Qt::Key_Return: return RDP_SCANCODE_RETURN;
    case Qt::Key_Enter: return RDP_SCANCODE_RETURN_KP;
    case Qt::Key_Space: return RDP_SCANCODE_SPACE;
    case Qt::Key_Shift: return RDP_SCANCODE_LSHIFT;
    case Qt::Key_Control: return RDP_SCANCODE_LCONTROL;
    case Qt::Key_Alt: return RDP_SCANCODE_LMENU;
    case Qt::Key_AltGr: return RDP_SCANCODE_RMENU;
    case Qt::Key_Meta:
    case Qt::Key_Super_L: return RDP_SCANCODE_LWIN;
    case Qt::Key_Super_R: return RDP_SCANCODE_RWIN;
    case Qt::Key_Menu: return RDP_SCANCODE_APPS;
    case Qt::Key_CapsLock: return RDP_SCANCODE_CAPSLOCK;
    case Qt::Key_NumLock: return RDP_SCANCODE_NUMLOCK;
    case Qt::Key_ScrollLock: return RDP_SCANCODE_SCROLLLOCK;
    case Qt::Key_Pause: return RDP_SCANCODE_PAUSE;
    case Qt::Key_Print: return RDP_SCANCODE_PRINTSCREEN;
    case Qt::Key_Insert: return keypad ? RDP_SCANCODE_NUMPAD0 : RDP_SCANCODE_INSERT;
    case Qt::Key_Delete: return keypad ? RDP_SCANCODE_DECIMAL : RDP_SCANCODE_DELETE;
    case Qt::Key_Home: return keypad ? RDP_SCANCODE_NUMPAD7 : RDP_SCANCODE_HOME;
    case Qt::Key_End: return keypad ? RDP_SCANCODE_NUMPAD1 : RDP_SCANCODE_END;
    case Qt::Key_Left: return keypad ? RDP_SCANCODE_NUMPAD4 : RDP_SCANCODE_LEFT;
    case Qt::Key_Up: return keypad ? RDP_SCANCODE_NUMPAD8 : RDP_SCANCODE_UP;
    case Qt::Key_Right: return keypad ? RDP_SCANCODE_NUMPAD6 : RDP_SCANCODE_RIGHT;
    case Qt::Key_Down: return keypad ? RDP_SCANCODE_NUMPAD2 : RDP_SCANCODE_DOWN;
    case Qt::Key_PageUp: return keypad ? RDP_SCANCODE_NUMPAD9 : RDP_SCANCODE_PRIOR;
    case Qt::Key_PageDown: return keypad ? RDP_SCANCODE_NUMPAD3 : RDP_SCANCODE_NEXT;
    case Qt::Key_F1: return RDP_SCANCODE_F1;
    case Qt::Key_F2: return RDP_SCANCODE_F2;
    case Qt::Key_F3: return RDP_SCANCODE_F3;
    case Qt::Key_F4: return RDP_SCANCODE_F4;
    case Qt::Key_F5: return RDP_SCANCODE_F5;
    case Qt::Key_F6: return RDP_SCANCODE_F6;
    case Qt::Key_F7: return RDP_SCANCODE_F7;
    case Qt::Key_F8: return RDP_SCANCODE_F8;
    case Qt::Key_F9: return RDP_SCANCODE_F9;
    case Qt::Key_F10: return RDP_SCANCODE_F10;
    case Qt::Key_F11: return RDP_SCANCODE_F11;
    case Qt::Key_F12: return RDP_SCANCODE_F12;
    case Qt::Key_Minus: return keypad ? RDP_SCANCODE_SUBTRACT : RDP_SCANCODE_OEM_MINUS;
    case Qt::Key_Equal: return RDP_SCANCODE_OEM_PLUS;
    case Qt::Key_Plus: return keypad ? RDP_SCANCODE_ADD : RDP_SCANCODE_OEM_PLUS;
    case Qt::Key_Asterisk: return keypad ? RDP_SCANCODE_MULTIPLY : RDP_SCANCODE_KEY_8;
    case Qt::Key_Slash: return keypad ? RDP_SCANCODE_DIVIDE : RDP_SCANCODE_OEM_2;
    case Qt::Key_Period: return keypad ? RDP_SCANCODE_DECIMAL : RDP_SCANCODE_OEM_PERIOD;
    case Qt::Key_Comma: return RDP_SCANCODE_OEM_COMMA;
    case Qt::Key_Semicolon: return RDP_SCANCODE_OEM_1;
    case Qt::Key_Apostrophe: return RDP_SCANCODE_OEM_7;
    case Qt::Key_QuoteLeft: return RDP_SCANCODE_OEM_3;
    case Qt::Key_BracketLeft: return RDP_SCANCODE_OEM_4;
    case Qt::Key_BracketRight: return RDP_SCANCODE_OEM_6;
    case Qt::Key_Backslash: return RDP_SCANCODE_OEM_5;
    case Qt::Key_0: return keypad ? RDP_SCANCODE_NUMPAD0 : RDP_SCANCODE_KEY_0;
    case Qt::Key_1: return keypad ? RDP_SCANCODE_NUMPAD1 : RDP_SCANCODE_KEY_1;
    case Qt::Key_2: return keypad ? RDP_SCANCODE_NUMPAD2 : RDP_SCANCODE_KEY_2;
    case Qt::Key_3: return keypad ? RDP_SCANCODE_NUMPAD3 : RDP_SCANCODE_KEY_3;
    case Qt::Key_4: return keypad ? RDP_SCANCODE_NUMPAD4 : RDP_SCANCODE_KEY_4;
    case Qt::Key_5: return keypad ? RDP_SCANCODE_NUMPAD5 : RDP_SCANCODE_KEY_5;
    case Qt::Key_6: return keypad ? RDP_SCANCODE_NUMPAD6 : RDP_SCANCODE_KEY_6;
    case Qt::Key_7: return keypad ? RDP_SCANCODE_NUMPAD7 : RDP_SCANCODE_KEY_7;
    case Qt::Key_8: return keypad ? RDP_SCANCODE_NUMPAD8 : RDP_SCANCODE_KEY_8;
    case Qt::Key_9: return keypad ? RDP_SCANCODE_NUMPAD9 : RDP_SCANCODE_KEY_9;
    case Qt::Key_A: return RDP_SCANCODE_KEY_A;
    case Qt::Key_B: return RDP_SCANCODE_KEY_B;
    case Qt::Key_C: return RDP_SCANCODE_KEY_C;
    case Qt::Key_D: return RDP_SCANCODE_KEY_D;
    case Qt::Key_E: return RDP_SCANCODE_KEY_E;
    case Qt::Key_F: return RDP_SCANCODE_KEY_F;
    case Qt::Key_G: return RDP_SCANCODE_KEY_G;
    case Qt::Key_H: return RDP_SCANCODE_KEY_H;
    case Qt::Key_I: return RDP_SCANCODE_KEY_I;
    case Qt::Key_J: return RDP_SCANCODE_KEY_J;
    case Qt::Key_K: return RDP_SCANCODE_KEY_K;
    case Qt::Key_L: return RDP_SCANCODE_KEY_L;
    case Qt::Key_M: return RDP_SCANCODE_KEY_M;
    case Qt::Key_N: return RDP_SCANCODE_KEY_N;
    case Qt::Key_O: return RDP_SCANCODE_KEY_O;
    case Qt::Key_P: return RDP_SCANCODE_KEY_P;
    case Qt::Key_Q: return RDP_SCANCODE_KEY_Q;
    case Qt::Key_R: return RDP_SCANCODE_KEY_R;
    case Qt::Key_S: return RDP_SCANCODE_KEY_S;
    case Qt::Key_T: return RDP_SCANCODE_KEY_T;
    case Qt::Key_U: return RDP_SCANCODE_KEY_U;
    case Qt::Key_V: return RDP_SCANCODE_KEY_V;
    case Qt::Key_W: return RDP_SCANCODE_KEY_W;
    case Qt::Key_X: return RDP_SCANCODE_KEY_X;
    case Qt::Key_Y: return RDP_SCANCODE_KEY_Y;
    case Qt::Key_Z: return RDP_SCANCODE_KEY_Z;
    default: break;
    }
    return 0;
}

// --- RdpCanvasItem ---

RdpCanvasItem::RdpCanvasItem(QQuickItem *parent)
    : QQuickPaintedItem(parent) {
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton
                            | Qt::BackButton | Qt::ForwardButton);
    setAcceptHoverEvents(true);
    setKeepMouseGrab(true);
    setFlag(ItemAcceptsInputMethod, false);
    setFocusPolicy(Qt::StrongFocus);
    setAntialiasing(false);
    setOpaquePainting(true);
}

RdpCanvasItem::~RdpCanvasItem() {
    releaseAllHeldKeys();
}

void RdpCanvasItem::setSession(RdpSession *session) {
    if (m_session == session)
        return;
    releaseAllHeldKeys();
    if (m_session)
        m_session->disconnect(this);
    m_session = session;
    m_pressedScancodes.clear();
    m_lastButtons = Qt::NoButton;
    m_hasLastRemotePos = false;
    if (m_session) {
        connect(m_session, &QObject::destroyed, this, [this]() {
            m_session.clear();
            m_pressedScancodes.clear();
            m_lastButtons = Qt::NoButton;
            updateContentSize();
            refreshRemoteCursor();
            update();
            emit sessionChanged();
        });
        connect(m_session, &RdpSession::frameUpdated, this, [this]() { update(); });
        connect(m_session, &RdpSession::desktopInfoChanged, this, [this]() {
            updateContentSize();
            update();
        });
        connect(m_session, &RdpSession::stateChanged, this, [this]() {
            refreshRemoteCursor();
        });
        connect(m_session, &RdpSession::cursorChanged, this, [this]() {
            refreshRemoteCursor();
        });
    }
    updateContentSize();
    refreshRemoteCursor();
    update();
    emit sessionChanged();
}

void RdpCanvasItem::setFitToWindow(bool fit) {
    if (m_fitToWindow == fit)
        return;
    m_fitToWindow = fit;
    update();
    emit fitToWindowChanged();
}

void RdpCanvasItem::setViewOnly(bool viewOnly) {
    if (m_viewOnly == viewOnly)
        return;
    m_viewOnly = viewOnly;
    if (m_viewOnly)
        releaseAllHeldKeys();
    emit viewOnlyChanged();
}

qreal RdpCanvasItem::devicePixelRatio() const {
    if (window() && window()->effectiveDevicePixelRatio() > 0.0)
        return window()->effectiveDevicePixelRatio();
    return 1.0;
}

void RdpCanvasItem::trackWindowDpr() {
    if (m_dprConn)
        QObject::disconnect(m_dprConn);
    const qreal current = devicePixelRatio();
    if (std::abs(current - m_lastDpr) > 0.001) {
        m_lastDpr = current;
        emit devicePixelRatioChanged();
        updateContentSize();
        refreshRemoteCursor();
        update();
    }
    if (QQuickWindow *win = window()) {
        m_dprConn = connect(win, &QWindow::screenChanged, this, [this]() {
            const qreal next = devicePixelRatio();
            if (std::abs(next - m_lastDpr) > 0.001) {
                m_lastDpr = next;
                emit devicePixelRatioChanged();
                updateContentSize();
                refreshRemoteCursor();
                update();
            }
        });
    }
}

void RdpCanvasItem::itemChange(ItemChange change, const ItemChangeData &value) {
    QQuickPaintedItem::itemChange(change, value);
    if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged)
        trackWindowDpr();
}

void RdpCanvasItem::paint(QPainter *painter) {
    painter->fillRect(boundingRect(), Qt::black);
    if (!m_session)
        return;
    const QRectF target = computeTargetRect();
    if (target.isEmpty())
        return;
    const qreal dpr = devicePixelRatio();
    const qreal physTargetW = target.width() * dpr;
    const qreal physTargetH = target.height() * dpr;
    const bool exact1to1 = std::abs(physTargetW - m_session->remoteWidth()) <= 1.5
        && std::abs(physTargetH - m_session->remoteHeight()) <= 1.5;
    // Skip bilinear filtering whenever the framebuffer already matches hardware pixels 1:1.
    const bool smooth = m_fitToWindow && !exact1to1;
    m_session->paintTo(painter, target, smooth);
}

QRectF RdpCanvasItem::computeTargetRect() const {
    if (!m_session)
        return {};
    const int rw = m_session->remoteWidth();
    const int rh = m_session->remoteHeight();
    if (rw <= 0 || rh <= 0 || width() <= 0 || height() <= 0)
        return {};

    const qreal dpr = devicePixelRatio();

    if (!m_fitToWindow) {
        const qreal dw = rw / dpr;
        const qreal dh = rh / dpr;
        return QRectF(0, 0, dw, dh);
    }

    const qreal scale = std::min(width() / static_cast<qreal>(rw),
                                 height() / static_cast<qreal>(rh));
    const qreal dw = rw * scale;
    const qreal dh = rh * scale;
    // Snap origin and size to the physical pixel grid so 1:1 lines never straddle subpixels.
    const qreal px = std::round((width() - dw) * 0.5 * dpr) / dpr;
    const qreal py = std::round((height() - dh) * 0.5 * dpr) / dpr;
    const qreal pw = std::round(dw * dpr) / dpr;
    const qreal ph = std::round(dh * dpr) / dpr;
    return QRectF(px, py, pw, ph);
}

bool RdpCanvasItem::mapToRemote(const QPointF &localPos, int *outX, int *outY) const {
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

void RdpCanvasItem::updateContentSize() {
    const qreal dpr = devicePixelRatio();
    const int rw = m_session ? m_session->remoteWidth() : 0;
    const int rh = m_session ? m_session->remoteHeight() : 0;
    const QSize next = (rw > 0 && rh > 0)
        ? QSize(std::max(1, static_cast<int>(std::ceil(rw / dpr))),
                std::max(1, static_cast<int>(std::ceil(rh / dpr))))
        : QSize();
    if (m_contentSize == next)
        return;
    m_contentSize = next;
    emit contentSizeChanged();
}

void RdpCanvasItem::refreshRemoteCursor() {
    if (!m_session || m_session->state() != QStringLiteral("connected")) {
        setCursor(Qt::ArrowCursor);
        return;
    }
    QPoint hot;
    bool visible = true;
    const QImage img = m_session->currentCursorImage(&hot, &visible);
    if (!visible) {
        setCursor(Qt::BlankCursor);
        return;
    }
    if (!img.isNull()) {
        // Wayland wl_surface.set_buffer_scale only accepts integer scales; passing a
        // fractional DPR (e.g. 1.6) directly on QPixmap can be truncated to 1 and blow
        // up the cursor. Scale to the true logical size at an integer bufferScale instead.
        const qreal dpr = devicePixelRatio();
        const int bufferScale = std::max(1, static_cast<int>(std::ceil(dpr)));
        const qreal logicalW = img.width() / dpr;
        const qreal logicalH = img.height() / dpr;
        QImage scaledImg = img;
        if (std::abs(bufferScale - dpr) > 0.01) {
            const int targetW = std::max(1, static_cast<int>(std::lround(logicalW * bufferScale)));
            const int targetH = std::max(1, static_cast<int>(std::lround(logicalH * bufferScale)));
            scaledImg = img.scaled(targetW, targetH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
        QPixmap pm = QPixmap::fromImage(scaledImg);
        pm.setDevicePixelRatio(bufferScale);
        const int hotX = std::clamp(static_cast<int>(std::lround(hot.x() / dpr)),
                                    0, std::max(0, static_cast<int>(std::lround(logicalW)) - 1));
        const int hotY = std::clamp(static_cast<int>(std::lround(hot.y() / dpr)),
                                    0, std::max(0, static_cast<int>(std::lround(logicalH)) - 1));
        setCursor(QCursor(pm, hotX, hotY));
        return;
    }
    setCursor(Qt::ArrowCursor);
}

bool RdpCanvasItem::event(QEvent *ev) {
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

namespace {

quint16 mouseButtonFlag(Qt::MouseButton button) {
    switch (button) {
    case Qt::LeftButton: return PTR_FLAGS_BUTTON1;
    case Qt::RightButton: return PTR_FLAGS_BUTTON2;
    case Qt::MiddleButton: return PTR_FLAGS_BUTTON3;
    default: return 0;
    }
}

quint16 extendedMouseButtonFlag(Qt::MouseButton button) {
    switch (button) {
    case Qt::BackButton: return PTR_XFLAGS_BUTTON1;
    case Qt::ForwardButton: return PTR_XFLAGS_BUTTON2;
    default: return 0;
    }
}

} // namespace

void RdpCanvasItem::mousePressEvent(QMouseEvent *ev) {
    forceActiveFocus(Qt::MouseFocusReason);
    if (!m_session || m_viewOnly) {
        ev->accept();
        return;
    }
    int rx = 0;
    int ry = 0;
    if (mapToRemote(ev->position(), &rx, &ry)) {
        m_lastRemoteX = rx;
        m_lastRemoteY = ry;
        m_hasLastRemotePos = true;
        m_lastButtons = ev->buttons();
        if (const quint16 ext = extendedMouseButtonFlag(ev->button())) {
            m_session->queueMouseEvent(rx, ry, ext | PTR_XFLAGS_DOWN, true);
        } else if (const quint16 btn = mouseButtonFlag(ev->button())) {
            m_session->queueMouseEvent(rx, ry, btn | PTR_FLAGS_DOWN, false);
        }
    }
    ev->accept();
}

void RdpCanvasItem::mouseMoveEvent(QMouseEvent *ev) {
    if (!m_session || m_viewOnly) {
        ev->accept();
        return;
    }
    int rx = 0;
    int ry = 0;
    if (mapToRemote(ev->position(), &rx, &ry)) {
        m_lastRemoteX = rx;
        m_lastRemoteY = ry;
        m_hasLastRemotePos = true;
        m_lastButtons = ev->buttons();
        m_session->queueMouseEvent(rx, ry, PTR_FLAGS_MOVE, false);
    }
    ev->accept();
}

void RdpCanvasItem::mouseReleaseEvent(QMouseEvent *ev) {
    if (!m_session || m_viewOnly) {
        ev->accept();
        return;
    }
    int rx = 0;
    int ry = 0;
    if (mapToRemote(ev->position(), &rx, &ry)) {
        m_lastRemoteX = rx;
        m_lastRemoteY = ry;
        m_hasLastRemotePos = true;
        m_lastButtons = ev->buttons();
        if (const quint16 ext = extendedMouseButtonFlag(ev->button())) {
            m_session->queueMouseEvent(rx, ry, ext, true);
        } else if (const quint16 btn = mouseButtonFlag(ev->button())) {
            m_session->queueMouseEvent(rx, ry, btn, false);
        }
    }
    ev->accept();
}

void RdpCanvasItem::hoverMoveEvent(QHoverEvent *ev) {
    if (!m_session || m_viewOnly)
        return;
    int rx = 0;
    int ry = 0;
    if (mapToRemote(ev->position(), &rx, &ry)) {
        m_lastRemoteX = rx;
        m_lastRemoteY = ry;
        m_hasLastRemotePos = true;
        m_session->queueMouseEvent(rx, ry, PTR_FLAGS_MOVE, false);
    }
}

void RdpCanvasItem::wheelEvent(QWheelEvent *ev) {
    if (!m_session || m_viewOnly) {
        ev->accept();
        return;
    }
    int rx = 0;
    int ry = 0;
    if (mapToRemote(ev->position(), &rx, &ry)) {
        const QPoint angle = ev->angleDelta();
        auto sendWheel = [&](int delta, quint16 axisFlag) {
            if (delta == 0)
                return;
            // MS-RDPBCGR 2.2.8.1.1.3.1.1.3: 9-bit two's complement inside WheelRotationMask.
            const int clamped = std::clamp(delta, -0x00FF, 0x00FF);
            const quint16 flags = axisFlag | static_cast<quint16>(clamped & WheelRotationMask);
            m_session->queueMouseEvent(rx, ry, flags, false);
        };
        sendWheel(angle.y(), PTR_FLAGS_WHEEL);
        sendWheel(angle.x(), PTR_FLAGS_HWHEEL);
    }
    ev->accept();
}

void RdpCanvasItem::keyPressEvent(QKeyEvent *ev) {
    if (!m_session || m_viewOnly) {
        ev->accept();
        return;
    }
    const quint32 sc = RdpSession::qtKeyToRdpScancode(ev);
    if (sc != 0) {
        if (!m_pressedScancodes.contains(sc))
            m_pressedScancodes.append(sc);
        m_session->queueKeyEvent(sc, true);
    } else if (const QString txt = ev->text(); txt.size() == 1) {
        const ushort ch = txt.at(0).unicode();
        if (ch >= 0x20)
            m_session->queueUnicodeKeyEvent(ch, true);
    }
    ev->accept();
}

void RdpCanvasItem::keyReleaseEvent(QKeyEvent *ev) {
    if (!m_session || m_viewOnly) {
        ev->accept();
        return;
    }
    const quint32 sc = RdpSession::qtKeyToRdpScancode(ev);
    if (sc != 0) {
        m_pressedScancodes.removeAll(sc);
        m_session->queueKeyEvent(sc, false);
    } else if (const QString txt = ev->text(); txt.size() == 1) {
        const ushort ch = txt.at(0).unicode();
        if (ch >= 0x20)
            m_session->queueUnicodeKeyEvent(ch, false);
    }
    ev->accept();
}

void RdpCanvasItem::focusOutEvent(QFocusEvent *ev) {
    releaseAllHeldKeys();
    QQuickPaintedItem::focusOutEvent(ev);
}

void RdpCanvasItem::releaseAllHeldKeys() {
    if (!m_session) {
        m_pressedScancodes.clear();
        m_lastButtons = Qt::NoButton;
        return;
    }
    for (quint32 sc : std::as_const(m_pressedScancodes))
        m_session->queueKeyEvent(sc, false);
    m_pressedScancodes.clear();
    const int rx = m_hasLastRemotePos ? m_lastRemoteX : 0;
    const int ry = m_hasLastRemotePos ? m_lastRemoteY : 0;
    if (m_lastButtons & Qt::LeftButton)
        m_session->queueMouseEvent(rx, ry, PTR_FLAGS_BUTTON1, false);
    if (m_lastButtons & Qt::RightButton)
        m_session->queueMouseEvent(rx, ry, PTR_FLAGS_BUTTON2, false);
    if (m_lastButtons & Qt::MiddleButton)
        m_session->queueMouseEvent(rx, ry, PTR_FLAGS_BUTTON3, false);
    if (m_lastButtons & Qt::BackButton)
        m_session->queueMouseEvent(rx, ry, PTR_XFLAGS_BUTTON1, true);
    if (m_lastButtons & Qt::ForwardButton)
        m_session->queueMouseEvent(rx, ry, PTR_XFLAGS_BUTTON2, true);
    m_lastButtons = Qt::NoButton;
}
