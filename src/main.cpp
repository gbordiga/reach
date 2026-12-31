// uplink — minimal remote access launcher for Omarchy.

#include <QCoreApplication>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSize>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include "backend.h"
#include "cli.h"
#include "filepicker.h"
#include "keyring.h"
#include "omarchy_plugin.h"
#include "platform/platform.h"
#include "theme.h"
#include "translator.h"
#include "update_checker.h"
#include "rdpviewer.h"
#include "vncviewer.h"

int main(int argc, char *argv[]) {
    QStringList rawArgs;
    rawArgs.reserve(argc);
    for (int i = 0; i < argc; ++i)
        rawArgs.append(QString::fromLocal8Bit(argv[i]));

    // Headless CLI commands run without a display server.
    if (isCliInvocation(rawArgs)) {
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
        QCoreApplication app(argc, argv);
        app.setApplicationName(QStringLiteral("uplink"));
        app.setApplicationVersion(QStringLiteral(UPLINK_VERSION));
        return runCli(rawArgs);
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("uplink"));
    app.setApplicationVersion(QStringLiteral(UPLINK_VERSION));
    app.setDesktopFileName(QStringLiteral("uplink"));
    QIcon appIcon = QIcon::fromTheme(QStringLiteral("uplink"));
    if (appIcon.isNull() || appIcon.pixmap(QSize(64, 64)).isNull())
        appIcon = QIcon(QStringLiteral(":/uplink.svg"));
    app.setWindowIcon(appIcon);

#ifdef Q_OS_WIN
    {
        const QStringList families = QFontDatabase::families();
        QFont uiFont = app.font();
        if (families.contains(QStringLiteral("Segoe UI Variable Text"), Qt::CaseInsensitive))
            uiFont.setFamily(QStringLiteral("Segoe UI Variable Text"));
        else if (families.contains(QStringLiteral("Segoe UI"), Qt::CaseInsensitive))
            uiFont.setFamily(QStringLiteral("Segoe UI"));
        app.setFont(uiFont);
    }
#endif

    QQuickStyle::setStyle(QStringLiteral("Material"));

    qmlRegisterType<VncCanvasItem>("Uplink", 1, 0, "VncCanvasItem");
    qmlRegisterUncreatableType<VncSession>("Uplink", 1, 0, "VncSession",
                                           QStringLiteral("VncSession is created by Backend"));
    qmlRegisterType<RdpCanvasItem>("Uplink", 1, 0, "RdpCanvasItem");
    qmlRegisterUncreatableType<RdpSession>("Uplink", 1, 0, "RdpSession",
                                           QStringLiteral("RdpSession is created by Backend"));

    Translator translator;
    app.installTranslator(&translator);

    const bool demoMode = rawArgs.contains(QStringLiteral("--demo"));
    Theme theme;
    auto picker = platform::createFilePicker();
    auto keyring = platform::createKeyring();
    OmarchyPluginManager omarchyPlugin;
    UpdateChecker updateChecker;
    // Use an isolated path in --demo mode so preview launches never touch user config.
    Backend backend(demoMode ? QStringLiteral(":/demo-unused.json") : QString(), picker.get(), keyring.get(), &translator);

    QString openWorkspaceArg;
    QString openConnectId;
    if (demoMode) {
        backend.loadDemoData();
    } else {
        // Optional flags open a workspace/host directly (used by the Omarchy bar plugin).
        // A bare file argument opens/imports an .rtsz or .json file directly.
        QString importArg;
        const QString workspacePrefix = QStringLiteral("--workspace=");
        for (int i = 1; i < rawArgs.size(); ++i) {
            const QString arg = rawArgs.at(i);
            if (arg == QStringLiteral("--workspace") && i + 1 < rawArgs.size()) {
                openWorkspaceArg = rawArgs.at(++i);
                continue;
            }
            if (arg.startsWith(workspacePrefix)) {
                openWorkspaceArg = arg.mid(workspacePrefix.size());
                continue;
            }
            if (arg == QStringLiteral("--connect") && i + 1 < rawArgs.size()) {
                openConnectId = rawArgs.at(++i);
                continue;
            }
            if (arg == QStringLiteral("open") || arg.startsWith(QLatin1Char('-')))
                continue;
            if (importArg.isEmpty())
                importArg = arg;
        }
        if (!openWorkspaceArg.isEmpty() && openConnectId.isEmpty()) {
            if (!backend.selectWorkspaceTarget(openWorkspaceArg) && !importArg.isEmpty()) {
                fprintf(stderr, "Workspace not found: %s\n", openWorkspaceArg.toUtf8().constData());
                return 1;
            }
        }
        if (!importArg.isEmpty() && openConnectId.isEmpty())
            backend.importFromPath(importArg);
    }

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    engine.rootContext()->setContextProperty(QStringLiteral("omarchyPlugin"), &omarchyPlugin);
    engine.rootContext()->setContextProperty(QStringLiteral("updateChecker"), &updateChecker);

    auto syncWindowChrome = [&theme]() {
        for (QWindow *window : QGuiApplication::topLevelWindows()) {
            platform::applyNativeWindowChrome(window, theme.light(), theme.background(), theme.foreground(), true);
        }
    };
    QObject::connect(&theme, &Theme::changed, &app, syncWindowChrome);

    // When invoked with `--connect <id>` (e.g., from the Omarchy bar plugin), open only
    // the connection viewer window (or launch SSH/Web and exit) without showing Main.qml.
    if (!openConnectId.isEmpty()) {
        app.setQuitOnLastWindowClosed(false);
        engine.load(QUrl(QStringLiteral("qrc:/SessionHost.qml")));
        if (engine.rootObjects().isEmpty())
            return 1;
        QTimer::singleShot(0, &app, syncWindowChrome);
        QTimer::singleShot(0, &backend, [&backend, openWorkspaceArg, openConnectId]() {
            if (!backend.openConnectionTarget(openWorkspaceArg, openConnectId)) {
                fprintf(stderr, "Connection not found: %s\n", openConnectId.toUtf8().constData());
                QCoreApplication::exit(1);
            }
        });
        return app.exec();
    }

    engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;
    if (auto *mainWindow = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
        platform::installIntegratedTitlebar(mainWindow, 46);
    syncWindowChrome();
    QTimer::singleShot(0, &app, syncWindowChrome);

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                if (engine.rootObjects().isEmpty())
                    return;
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (engine.rootObjects().isEmpty()) {
                QCoreApplication::quit();
                return;
            }
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    } else if (!demoMode) {
        QTimer::singleShot(1500, &updateChecker, &UpdateChecker::checkNow);
    }

    return app.exec();
}
