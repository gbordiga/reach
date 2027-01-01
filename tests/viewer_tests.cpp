#include "test_helpers.h"

class ViewerTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QCoreApplication::setApplicationVersion(QStringLiteral(UPLINK_VERSION));
        QQuickStyle::setStyle("Material");
    }

    void builtinVncSessionConnectsRendersAndHandlesAuth() {
        qmlRegisterType<VncCanvasItem>("Uplink", 1, 0, "VncCanvasItem");
        qmlRegisterUncreatableType<VncSession>("Uplink", 1, 0, "VncSession", QStringLiteral("Test"));

        QTcpServer probePort;
        QVERIFY(probePort.listen(QHostAddress::LocalHost, 0));
        const int port = probePort.serverPort();
        probePort.close();

        char prog[] = "uplink_test_vnc";
        char *argv[] = {prog, nullptr};
        int argc = 1;
        rfbScreenInfoPtr screen = rfbGetScreen(&argc, argv, 160, 120, 8, 3, 4);
        QVERIFY(screen);
        screen->desktopName = "UplinkTestVNC";
        screen->port = port;
        screen->ipv6port = 0;
        screen->listenInterface = htonl(INADDR_LOOPBACK);
        screen->frameBuffer = static_cast<char *>(std::malloc(160 * 120 * 4));
        QVERIFY(screen->frameBuffer);
        for (int i = 0; i < 160 * 120; ++i) {
            // Little-endian xRGB for screen (serverFormat defaults to RGBX/LE).
            auto *px = reinterpret_cast<uint8_t *>(screen->frameBuffer) + i * 4;
            px[0] = 0x22;
            px[1] = 0xaa;
            px[2] = 0x44;
            px[3] = 0xff;
        }
        screen->serverFormat.redShift = 0;
        screen->serverFormat.greenShift = 8;
        screen->serverFormat.blueShift = 16;

        static const char *passwords[] = {"secret123", nullptr};
        std::atomic<bool> requirePassword{false};
        screen->authPasswdData = static_cast<void *>(passwords);
        screen->passwordCheck = [](rfbClientPtr cl, const char *response, int len) -> rfbBool {
            return rfbCheckPasswordByList(cl, response, len);
        };
        // Start with open access first, then toggle password check.
        rfbPasswordCheckProcPtr checkFn = screen->passwordCheck;
        screen->passwordCheck = nullptr;
        screen->authPasswdData = nullptr;

        rfbInitServer(screen);
#ifdef Q_OS_WIN
        QVERIFY(screen->listenSock != RFB_INVALID_SOCKET);
#else
        QVERIFY(screen->listenSock >= 0);
#endif

        std::atomic<bool> serverStop{false};
        std::thread serverThread([&]() {
            while (!serverStop.load())
                rfbProcessEvents(screen, 10000);
        });

        auto stopServer = qScopeGuard([&]() {
            serverStop.store(true);
            if (serverThread.joinable())
                serverThread.join();
            rfbShutdownServer(screen, TRUE);
            std::free(screen->frameBuffer);
            rfbScreenCleanup(screen);
        });

        // 1. Open VNC connection receives framebuffer and renders pixels.
        VncSession openSession("h-vnc", "rack-kvm-01", "127.0.0.1", port, {}, {}, false, false);
        openSession.start();
        QTRY_COMPARE_WITH_TIMEOUT(openSession.state(), QStringLiteral("connected"), 5000);
        QCOMPARE(openSession.remoteWidth(), 160);
        QCOMPARE(openSession.remoteHeight(), 120);

        QImage painted(160, 120, QImage::Format_RGB32);
        painted.fill(Qt::black);
        QPainter p(&painted);
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            openSession.paintTo(&p, QRectF(0, 0, 160, 120), false);
            return painted.pixelColor(80, 60) == QColor(0x22, 0xaa, 0x44);
        })(), 5000);
        p.end();
        openSession.disconnectSession();
        QCOMPARE(openSession.state(), QStringLiteral("disconnected"));

        // 2. Password-protected VNC triggers auth_required when empty or wrong, then succeeds on retry.
        requirePassword.store(true);
        screen->authPasswdData = static_cast<void *>(passwords);
        screen->passwordCheck = checkFn;

        VncSession authSession("h-vnc-auth", QString(120, QLatin1Char('W')), "127.0.0.1", port, {}, {}, false, true);
        authSession.start();
        QTRY_COMPARE_WITH_TIMEOUT(authSession.state(), QStringLiteral("auth_required"), 5000);

        authSession.retryWithCredentials({}, QStringLiteral("wrongpass"), false);
        QTRY_COMPARE_WITH_TIMEOUT(authSession.state(), QStringLiteral("auth_required"), 5000);
        QVERIFY(!authSession.errorMessage().isEmpty());

        // 3. VncViewerWindow.qml loads cleanly with zero QML warnings across auth, connected, and disconnected states.
        QTemporaryDir dir;
        Theme theme(dir.path());
        Translator translator(dir.path() + "/lang");
        QQmlApplicationEngine engine;
        QStringList warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errs) {
            for (const QQmlError &err : errs)
                warnings << err.toString();
        });
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("translator", &translator);

        QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/VncViewerWindow.qml")));
        QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));
        auto *vncWin = qobject_cast<QQuickWindow *>(comp.create());
        QVERIFY(vncWin);
        vncWin->setProperty("session", QVariant::fromValue(&authSession));
        QTRY_VERIFY(vncWin->findChild<QObject *>("vncAuthOverlay")->property("visible").toBool());
        if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
            QDir().mkpath(auditDir);
            QTest::qWait(80);
            vncWin->grabWindow().save(auditDir + "/vnc-viewer-auth.png");
        }

        authSession.retryWithCredentials({}, QStringLiteral("secret123"), false);
        QTRY_COMPARE_WITH_TIMEOUT(authSession.state(), QStringLiteral("connected"), 5000);
        verifyViewerToolbar(vncWin, QStringLiteral("vnc"), &authSession);

        if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
            QDir().mkpath(auditDir);
            QTest::qWait(80);
            vncWin->grabWindow().save(auditDir + "/vnc-viewer-connected.png");
        }

        authSession.disconnectSession();
        QTRY_COMPARE(authSession.state(), QStringLiteral("disconnected"));
        if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
            QTest::qWait(80);
            vncWin->grabWindow().save(auditDir + "/vnc-viewer-disconnected.png");
        }

        delete vncWin;

        // 4. Main.qml's onVncSessionRequested instantiates VncViewerWindow, saves keyring password from inherit mode, and reuses it.
        {
            FakeKeyring vncKeyring;
            Backend liveBackend(dir.path() + "/live_ws.json", nullptr, &vncKeyring, &translator);
            const QString vncHostId = liveBackend.addConnection({
                {"name", "live-kvm"},
                {"protocol", "vnc"},
                {"host", "127.0.0.1"},
                {"port", port},
                {"credentialMode", "inherit"},
            });
            liveBackend.setSelectedId(vncHostId);
            liveBackend.setPrecheckEnabled(false);

            VncSession *lastSession = nullptr;
            QObject::connect(&liveBackend, &Backend::vncSessionRequested, this, [&](VncSession *s) {
                lastSession = s;
            });

            OmarchyPluginManager omarchyPlugin(QStringLiteral(""), QStringLiteral(""), dir.filePath("plugins"));
            UpdateChecker updateChecker(QStringLiteral(UPLINK_VERSION), QUrl());
            QQmlApplicationEngine mainEngine;
            QStringList mainWarnings;
            QObject::connect(&mainEngine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errs) {
                for (const QQmlError &err : errs)
                    mainWarnings << err.toString();
            });
            mainEngine.rootContext()->setContextProperty("translator", &translator);
            mainEngine.rootContext()->setContextProperty("theme", &theme);
            mainEngine.rootContext()->setContextProperty("backend", &liveBackend);
            mainEngine.rootContext()->setContextProperty("omarchyPlugin", &omarchyPlugin);
            mainEngine.rootContext()->setContextProperty("updateChecker", &updateChecker);
            mainEngine.load(QUrl("qrc:/Main.qml"));
            QVERIFY(!mainEngine.rootObjects().isEmpty());

            liveBackend.connectById(vncHostId);
            QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::topLevelWindows().size() >= 2, 5000);
            mainEngine.collectGarbage();
            QCoreApplication::processEvents();
            QWindow *openedViewer = nullptr;
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                if (w->objectName() == QStringLiteral("vncViewerWindow"))
                    openedViewer = w;
            }
            QVERIFY2(openedViewer, "Main.qml did not open VncViewerWindow");
            QVERIFY(openedViewer->isVisible());
            QVERIFY(lastSession);
            QTRY_COMPARE_WITH_TIMEOUT(lastSession->state(), QStringLiteral("auth_required"), 5000);

            QCOMPARE(liveBackend.recentCount(), 0);

            // Saving from an "inherit" host switches credentialMode to "custom" so subsequent connects auto-login.
            lastSession->retryWithCredentials({}, QStringLiteral("secret123"), true);
            QTRY_COMPARE_WITH_TIMEOUT(lastSession->state(), QStringLiteral("connected"), 5000);
            QCOMPARE(liveBackend.recentCount(), 1);
            QCOMPARE(vncKeyring.secrets.value(vncHostId), QStringLiteral("secret123"));
            QCOMPARE(liveBackend.selectedConnection().value("credentialMode").toString(), QStringLiteral("custom"));
            QCOMPARE(liveBackend.selectedConnection().value("hasKeyringPassword").toBool(), true);
            closeViewerFromToolbar(openedViewer, QStringLiteral("vnc"));
            QCoreApplication::processEvents();

            lastSession = nullptr;
            liveBackend.connectById(vncHostId);
            QTRY_VERIFY_WITH_TIMEOUT(lastSession != nullptr, 5000);
            QTRY_COMPARE_WITH_TIMEOUT(lastSession->state(), QStringLiteral("connected"), 5000);
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                if (w->objectName() == QStringLiteral("vncViewerWindow"))
                    w->close();
            }
            QCoreApplication::processEvents();
            QVERIFY2(mainWarnings.isEmpty(), qPrintable(mainWarnings.join('\n')));
        }

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void builtinRdpSessionConnectsRendersAndHandlesAuth() {
        qmlRegisterType<VncCanvasItem>("Uplink", 1, 0, "VncCanvasItem");
        qmlRegisterUncreatableType<VncSession>("Uplink", 1, 0, "VncSession", QStringLiteral("Test"));
        qmlRegisterType<RdpCanvasItem>("Uplink", 1, 0, "RdpCanvasItem");
        qmlRegisterUncreatableType<RdpSession>("Uplink", 1, 0, "RdpSession", QStringLiteral("Test"));
        // 1. Unit checks for MS-RDPEDISP clamping and XKB/Qt -> RDP scancode mapping.
        QCOMPARE(RdpSession::clampRemoteDimensions(1921, 1081), QSize(1920, 1081));
        QCOMPARE(RdpSession::clampRemoteDimensions(120, 140), QSize(200, 200));
        QCOMPARE(RdpSession::clampRemoteDimensions(9999, 9999), QSize(8192, 8192));
        QCOMPARE(RdpSession::computeDesktopScaleFactor(1.0), quint32(100));
        QCOMPARE(RdpSession::computeDesktopScaleFactor(1.6), quint32(160));
        QCOMPARE(RdpSession::computeDesktopScaleFactor(2.0), quint32(200));
        QCOMPARE(RdpSession::computeDesktopScaleFactor(6.0), quint32(500));
        QCOMPARE(RdpSession::computeDesktopScaleFactor(0.0), quint32(100));
        QCOMPARE(RdpSession::computeDeviceScaleFactor(100), quint32(100));
        QCOMPARE(RdpSession::computeDeviceScaleFactor(140), quint32(140));
        QCOMPARE(RdpSession::computeDeviceScaleFactor(160), quint32(180));
        QCOMPARE(RdpSession::computeDeviceScaleFactor(200), quint32(180));
        QCOMPARE(RdpSession::x11KeycodeToRdpScancode(108), static_cast<quint32>(RDP_SCANCODE_RMENU));
        QCOMPARE(RdpSession::x11KeycodeToRdpScancode(105), static_cast<quint32>(RDP_SCANCODE_RCONTROL));
        QCOMPARE(RdpSession::x11KeycodeToRdpScancode(133), static_cast<quint32>(RDP_SCANCODE_LWIN));
        {
            QKeyEvent retEv(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QKeyEvent f11Ev(QEvent::KeyPress, Qt::Key_F11, Qt::NoModifier);
            QKeyEvent aEv(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
            QCOMPARE(RdpSession::qtKeyToRdpScancode(&retEv), static_cast<quint32>(RDP_SCANCODE_RETURN));
            QCOMPARE(RdpSession::qtKeyToRdpScancode(&f11Ev), static_cast<quint32>(RDP_SCANCODE_F11));
            QCOMPARE(RdpSession::qtKeyToRdpScancode(&aEv), static_cast<quint32>(RDP_SCANCODE_KEY_A));
        }

        // 2. Spin up a local in-process FreeRDP server with ephemeral cert + NLA SAM credentials.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString certPath = dir.filePath("server.crt");
        const QString keyPath = dir.filePath("server.key");
        QProcess openssl;
        openssl.start(QStringLiteral("openssl"), {
            QStringLiteral("req"), QStringLiteral("-x509"),
            QStringLiteral("-newkey"), QStringLiteral("rsa:2048"),
            QStringLiteral("-nodes"),
            QStringLiteral("-keyout"), keyPath,
            QStringLiteral("-out"), certPath,
            QStringLiteral("-days"), QStringLiteral("1"),
            QStringLiteral("-subj"), QStringLiteral("/CN=127.0.0.1"),
        });
        QVERIFY2(openssl.waitForFinished(10000) && openssl.exitCode() == 0,
                 qPrintable(QString::fromUtf8(openssl.readAllStandardError())));

        const QString pwdStr = QStringLiteral("secret123");
        const QByteArray utf16Pwd(reinterpret_cast<const char *>(pwdStr.utf16()),
                                  pwdStr.size() * static_cast<int>(sizeof(char16_t)));
        const QByteArray ntHash = QCryptographicHash::hash(utf16Pwd, QCryptographicHash::Md4);
        const QByteArray ntHex = ntHash.toHex();
        const QString samPath = dir.filePath("sam");
        {
            QFile samFile(samPath);
            QVERIFY(samFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
            samFile.write("alice:::");
            samFile.write(ntHex);
            samFile.write(":::\n");
        }

        struct LocalRdpServerState {
            QByteArray certPath;
            QByteArray keyPath;
            QByteArray samPath;
            std::atomic<int> negotiatedW{0};
            std::atomic<int> negotiatedH{0};
            std::atomic<int> keyEvents{0};
            std::atomic<quint32> lastKeyCode{0};
            std::atomic<int> mouseEvents{0};
            std::atomic<bool> stop{false};
        } srvState;
        srvState.certPath = QDir::toNativeSeparators(certPath).toUtf8();
        srvState.keyPath = QDir::toNativeSeparators(keyPath).toUtf8();
        srvState.samPath = QDir::toNativeSeparators(samPath).toUtf8();

        QTcpServer probePort;
        QVERIFY(probePort.listen(QHostAddress::LocalHost, 0));
        const quint16 rdpPort = probePort.serverPort();
        probePort.close();

        freerdp_listener *listener = freerdp_listener_new();
        QVERIFY(listener);
        listener->info = &srvState;
        listener->PeerAccepted = [](freerdp_listener *inst, freerdp_peer *client) -> BOOL {
            auto *st = static_cast<LocalRdpServerState *>(inst->info);
            client->ContextExtra = st;
            client->Capabilities = [](freerdp_peer *) -> BOOL { return TRUE; };
            client->PostConnect = [](freerdp_peer *peer) -> BOOL {
                auto *s = static_cast<LocalRdpServerState *>(peer->ContextExtra);
                if (s && peer->context && peer->context->settings) {
                    s->negotiatedW.store(static_cast<int>(
                        freerdp_settings_get_uint32(peer->context->settings, FreeRDP_DesktopWidth)));
                    s->negotiatedH.store(static_cast<int>(
                        freerdp_settings_get_uint32(peer->context->settings, FreeRDP_DesktopHeight)));
                }
                return TRUE;
            };
            client->Activate = [](freerdp_peer *peer) -> BOOL {
                if (!peer || !peer->context || !peer->context->update)
                    return FALSE;
                const UINT32 bw = 64;
                const UINT32 bh = 64;
                QByteArray pixels(static_cast<int>(bw * bh * 4u), '\0');
                for (UINT32 i = 0; i < bw * bh; ++i) {
                    auto *p = reinterpret_cast<uchar *>(pixels.data()) + i * 4;
                    p[0] = 0x44; // B
                    p[1] = 0xaa; // G
                    p[2] = 0x22; // R -> RGB #22aa44
                    p[3] = 0xff;
                }
                BITMAP_DATA rect{};
                rect.destLeft = 0;
                rect.destTop = 0;
                rect.destRight = bw - 1;
                rect.destBottom = bh - 1;
                rect.width = bw;
                rect.height = bh;
                rect.bitsPerPixel = 32;
                rect.bitmapLength = static_cast<UINT32>(pixels.size());
                rect.bitmapDataStream = reinterpret_cast<BYTE *>(pixels.data());
                rect.compressed = FALSE;
                BITMAP_UPDATE upd{};
                upd.number = 1;
                upd.rectangles = &rect;
                upd.skipCompression = TRUE;
                (void)peer->context->update->BeginPaint(peer->context);
                (void)peer->context->update->BitmapUpdate(peer->context, &upd);
                (void)peer->context->update->EndPaint(peer->context);
                return TRUE;
            };
            if (!freerdp_peer_context_new(client))
                return FALSE;
            rdpSettings *s = client->context->settings;
            rdpCertificate *cert = freerdp_certificate_new_from_file(st->certPath.constData());
            rdpPrivateKey *key = freerdp_key_new_from_file(st->keyPath.constData());
            (void)freerdp_settings_set_pointer_len(s, FreeRDP_RdpServerCertificate, cert, 1);
            (void)freerdp_settings_set_pointer_len(s, FreeRDP_RdpServerRsaKey, key, 1);
            (void)freerdp_settings_set_string(s, FreeRDP_NtlmSamFile, st->samPath.constData());
            (void)freerdp_settings_set_bool(s, FreeRDP_NlaSecurity, TRUE);
            (void)freerdp_settings_set_bool(s, FreeRDP_TlsSecurity, TRUE);
            (void)freerdp_settings_set_bool(s, FreeRDP_RdpSecurity, FALSE);
            (void)freerdp_settings_set_uint32(s, FreeRDP_DesktopWidth, 800);
            (void)freerdp_settings_set_uint32(s, FreeRDP_DesktopHeight, 600);
            (void)freerdp_settings_set_uint32(s, FreeRDP_ColorDepth, 32);
            if (!client->Initialize(client)) {
                freerdp_peer_context_free(client);
                return FALSE;
            }

            if (client->context && client->context->input) {
                client->context->input->KeyboardEvent = [](rdpInput *input, UINT16 flags, UINT8 code) -> BOOL {
                    Q_UNUSED(flags);
                    auto *peer = input && input->context ? input->context->peer : nullptr;
                    auto *state = peer ? static_cast<LocalRdpServerState *>(peer->ContextExtra) : nullptr;
                    if (state) {
                        state->lastKeyCode.store(code);
                        state->keyEvents.fetch_add(1);
                    }
                    return TRUE;
                };
                client->context->input->MouseEvent = [](rdpInput *input, UINT16, UINT16, UINT16) -> BOOL {
                    auto *peer = input && input->context ? input->context->peer : nullptr;
                    auto *state = peer ? static_cast<LocalRdpServerState *>(peer->ContextExtra) : nullptr;
                    if (state)
                        state->mouseEvents.fetch_add(1);
                    return TRUE;
                };
            }

            std::thread([client, st]() {
                while (!st->stop.load()) {
                    HANDLE evs[MAXIMUM_WAIT_OBJECTS]{};
                    const DWORD n = client->GetEventHandles(client, evs, MAXIMUM_WAIT_OBJECTS);
                    if (n == 0)
                        break;
                    (void)WaitForMultipleObjects(n, evs, FALSE, 50);
                    if (!client->CheckFileDescriptor(client))
                        break;
                }
                client->Close(client);
                freerdp_peer_context_free(client);
                freerdp_peer_free(client);
            }).detach();
            return TRUE;
        };

        QVERIFY(listener->Open(listener, "127.0.0.1", rdpPort) != FALSE);
        std::thread listenerThread([listener, &srvState]() {
            while (!srvState.stop.load()) {
                HANDLE evs[MAXIMUM_WAIT_OBJECTS]{};
                const DWORD n = listener->GetEventHandles(listener, evs, MAXIMUM_WAIT_OBJECTS);
                if (n == 0)
                    break;
                const DWORD r = WaitForMultipleObjects(n, evs, FALSE, 50);
                if (r != WAIT_TIMEOUT && r != WAIT_FAILED) {
                    if (!listener->CheckFileDescriptor(listener))
                        break;
                }
            }
        });

        auto stopServer = [&]() {
            if (!listener)
                return;
            srvState.stop.store(true);
            listener->Close(listener);
            if (listenerThread.joinable())
                listenerThread.join();
            freerdp_listener_free(listener);
            listener = nullptr;
        };
        auto serverGuard = qScopeGuard([&]() { stopServer(); });

        // 3. Open RdpViewerWindow with wrong password -> auth_required overlay -> retry secret123 -> connected + render + input.
        Theme theme(dir.path() + "/theme");
        Translator translator(dir.path() + "/lang", QStringLiteral("en"));
        RdpSession session(
            QStringLiteral("r1"), QString(120, QLatin1Char('W')), QStringLiteral("127.0.0.1"),
            rdpPort, QStringLiteral("alice"), QString(), QStringLiteral("wrongpass"),
            true, false, false, true, true);

        QQmlApplicationEngine engine;
        QStringList warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errs) {
            for (const QQmlError &err : errs)
                warnings << err.toString();
        });
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("translator", &translator);

        QQmlComponent comp(&engine, QUrl(QStringLiteral("qrc:/RdpViewerWindow.qml")));
        QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));
        auto *rdpWin = qobject_cast<QQuickWindow *>(comp.create());
        QVERIFY(rdpWin);
        rdpWin->setProperty("session", QVariant::fromValue(&session));
        rdpWin->show();

        QTRY_VERIFY_WITH_TIMEOUT(session.state() != QStringLiteral("connecting")
                                 && session.state() != QStringLiteral("idle"), 20000);
        QVERIFY2(session.state() == QStringLiteral("auth_required"),
                 qPrintable(session.state() + " / " + session.errorMessage() + "\n" + session.diagnosticLog()));
        auto *authOverlay = rdpWin->findChild<QObject *>("rdpAuthOverlay");
        QVERIFY(authOverlay && authOverlay->property("visible").toBool());
        auto *canvas = rdpWin->findChild<RdpCanvasItem *>("rdpCanvas");
        QVERIFY(canvas);
        QCOMPARE(canvas->cursor().shape(), Qt::ArrowCursor);
        if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
            QDir().mkpath(auditDir);
            QTest::qWait(240);
            rdpWin->grabWindow().save(auditDir + "/rdp-viewer-auth.png");
        }

        session.retryWithCredentials(QStringLiteral("alice"), QString(), QStringLiteral("secret123"), false);
        QTRY_VERIFY_WITH_TIMEOUT(session.state() != QStringLiteral("connecting")
                                 && session.state() != QStringLiteral("idle"), 20000);
        QTRY_VERIFY2_WITH_TIMEOUT(session.state() == QStringLiteral("connected"),
                                  qPrintable(session.state() + " / " + session.errorMessage() + "\n" + session.diagnosticLog()),
                                  20000);
        QTRY_VERIFY_WITH_TIMEOUT(session.remoteWidth() > 0 && session.remoteHeight() > 0, 5000);
        QVERIFY2(srvState.negotiatedW.load() >= 640 && (srvState.negotiatedW.load() % 2) == 0,
                 qPrintable(QString("Expected settled width >= 640 even, got %1").arg(srvState.negotiatedW.load())));

        // Verify RdpCanvasItem paints the server's #22aa44 green framebuffer update.
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            QImage snap(200, 200, QImage::Format_RGB32);
            snap.fill(Qt::black);
            QPainter p(&snap);
            canvas->paint(&p);
            const QColor c = snap.pixelColor(8, 8);
            return qAbs(c.red() - 0x22) <= 4 && qAbs(c.green() - 0xaa) <= 4 && qAbs(c.blue() - 0x44) <= 4;
        })(), 5000);

        // Verify keyboard & mouse input roundtrip to the local RDP peer.
        canvas->forceActiveFocus();
        QCoreApplication::processEvents();
        QTest::keyClick(rdpWin, Qt::Key_A);
        QTest::mouseClick(rdpWin, Qt::LeftButton, Qt::NoModifier, canvas->mapToScene(QPointF(20, 80)).toPoint());
        QTRY_VERIFY_WITH_TIMEOUT(srvState.keyEvents.load() >= 1 && srvState.mouseEvents.load() >= 1, 5000);

        verifyViewerToolbar(rdpWin, QStringLiteral("rdp"), canvas);

        if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
            QDir().mkpath(auditDir);
            QTest::qWait(80);
            rdpWin->grabWindow().save(auditDir + "/rdp-viewer-connected.png");
        }

        session.disconnectSession();
        QTRY_COMPARE(session.state(), QStringLiteral("disconnected"));
        QTRY_COMPARE(canvas->cursor().shape(), Qt::ArrowCursor);
        if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
            QDir().mkpath(auditDir);
            QTest::qWait(80);
            rdpWin->grabWindow().save(auditDir + "/rdp-viewer-disconnected.png");
        }
        delete rdpWin;

        // 4. Main.qml onRdpSessionRequested + openRdpWindows GC retention + keyring save + reuse.
        {
            FakeKeyring rdpKeyring;
            Backend liveBackend(dir.path() + "/live_rdp.json", nullptr, &rdpKeyring, &translator);
            const QString hostId = liveBackend.addConnection({
                {"name", "live-win"},
                {"protocol", "rdp"},
                {"host", "127.0.0.1"},
                {"port", rdpPort},
                {"credentialMode", "inherit"},
                {"ignoreCert", true},
                {"fullscreen", false},
                {"dynamicRes", true},
            });
            liveBackend.setSelectedId(hostId);
            liveBackend.setPrecheckEnabled(false);

            RdpSession *lastSession = nullptr;
            QObject::connect(&liveBackend, &Backend::rdpSessionRequested, this, [&](RdpSession *s) {
                lastSession = s;
            });

            OmarchyPluginManager omarchyPlugin(QStringLiteral(""), QStringLiteral(""), dir.filePath("plugins"));
            UpdateChecker updateChecker(QStringLiteral(UPLINK_VERSION), QUrl());
            QQmlApplicationEngine mainEngine;
            QStringList mainWarnings;
            QObject::connect(&mainEngine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errs) {
                for (const QQmlError &err : errs)
                    mainWarnings << err.toString();
            });
            mainEngine.rootContext()->setContextProperty("translator", &translator);
            mainEngine.rootContext()->setContextProperty("theme", &theme);
            mainEngine.rootContext()->setContextProperty("backend", &liveBackend);
            mainEngine.rootContext()->setContextProperty("omarchyPlugin", &omarchyPlugin);
            mainEngine.rootContext()->setContextProperty("updateChecker", &updateChecker);
            mainEngine.load(QUrl("qrc:/Main.qml"));
            QVERIFY(!mainEngine.rootObjects().isEmpty());

            liveBackend.connectById(hostId);
            QTRY_VERIFY_WITH_TIMEOUT(lastSession != nullptr, 5000);
            mainEngine.collectGarbage();
            QCoreApplication::processEvents();
            QWindow *openedViewer = nullptr;
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                if (w->objectName() == QStringLiteral("rdpViewerWindow"))
                    openedViewer = w;
            }
            QVERIFY2(openedViewer, "Main.qml did not open RdpViewerWindow");
            QVERIFY(openedViewer->isVisible());
            QTRY_COMPARE_WITH_TIMEOUT(lastSession->state(), QStringLiteral("auth_required"), 8000);

            // Saving from an "inherit" host switches credentialMode to "custom" so subsequent connects auto-login.
            lastSession->retryWithCredentials(QStringLiteral("alice"), {}, QStringLiteral("secret123"), true);
            QTRY_COMPARE_WITH_TIMEOUT(lastSession->state(), QStringLiteral("connected"), 8000);
            QCOMPARE(rdpKeyring.secrets.value(hostId), QStringLiteral("secret123"));
            QCOMPARE(liveBackend.selectedConnection().value("credentialMode").toString(), QStringLiteral("custom"));
            QCOMPARE(liveBackend.selectedConnection().value("hasKeyringPassword").toBool(), true);
            QCOMPARE(liveBackend.selectedConnection().value("probeState").toString(), QString("online"));

            closeViewerFromToolbar(openedViewer, QStringLiteral("rdp"));
            QCoreApplication::processEvents();

            lastSession = nullptr;
            liveBackend.connectById(hostId);
            QTRY_VERIFY_WITH_TIMEOUT(lastSession != nullptr, 5000);
            QTRY_COMPARE_WITH_TIMEOUT(lastSession->state(), QStringLiteral("connected"), 8000);
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                if (w->objectName() == QStringLiteral("rdpViewerWindow"))
                    w->close();
            }
            QCoreApplication::processEvents();
            QVERIFY2(mainWarnings.isEmpty(), qPrintable(mainWarnings.join('\n')));
        }

        stopServer();
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

};

QTEST_MAIN(ViewerTests)
#include "viewer_tests.moc"
