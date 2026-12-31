#pragma once

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QHash>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPainter>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSaveFile>
#include <QCryptographicHash>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QKeyEvent>
#include <QtTest>

#include "backend.h"
#include "connection.h"
#include "workspace_storage.h"
#include "tcp_probe.h"
#include <utility>
#include "filepicker.h"
#include "keyring.h"
#include "omarchy_plugin.h"
#include "rdpviewer.h"
#include "theme.h"
#include "translator.h"
#include "update_checker.h"
#include "vncviewer.h"

#include <freerdp/freerdp.h>
#include <freerdp/crypto/certificate.h>
#include <freerdp/crypto/privatekey.h>
#include <freerdp/input.h>
#include <freerdp/listener.h>
#include <freerdp/peer.h>
#include <freerdp/scancode.h>
#include <freerdp/settings.h>
#include <freerdp/update.h>
#include <winpr/ntlm.h>
#include <winpr/ssl.h>
#include <winpr/synch.h>

#ifdef Q_OS_UNIX
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>
#endif

#include <atomic>
#include <cstring>
#include <thread>
#include <rfb/rfb.h>

inline bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

inline int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

inline QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

inline void verifyViewerToolbar(QQuickWindow *window, const QString &protocol, QObject *viewerOptions) {
    auto *options = item(window->contentItem(), protocol + "OptionsButton");
    auto *fullscreen = item(window->contentItem(), protocol + "FullscreenButton");
    auto *close = item(window->contentItem(), protocol + "DisconnectButton");
    auto *title = item(window->contentItem(), protocol + "ViewerTitle");
    auto *menu = window->findChild<QObject *>(protocol + "OptionsMenu");
    QVERIFY(options && fullscreen && close && title && menu);

    const QSize originalSize = window->size();
    const auto originalDirection = QGuiApplication::layoutDirection();
    const auto restore = qScopeGuard([&] {
        QGuiApplication::setLayoutDirection(originalDirection);
        window->resize(originalSize);
    });
    const auto fits = [window](QQuickItem *control) {
        const QRectF bounds = control->mapRectToScene(control->boundingRect());
        return control->isVisible() && bounds.left() >= 0 && bounds.right() <= window->width();
    };
    const auto click = [window](QQuickItem *control) {
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          control->mapToScene(control->boundingRect().center()).toPoint());
    };

    window->resize(window->minimumWidth(), originalSize.height());
    for (auto direction : {Qt::RightToLeft, Qt::LeftToRight}) {
        QGuiApplication::setLayoutDirection(direction);
        QTRY_VERIFY(fits(options) && fits(fullscreen) && fits(close));
        QTRY_COMPARE(close->mapToScene(QPointF()).x(),
                     direction == Qt::RightToLeft ? 10.0 : window->width() - close->width() - 10.0);
        QTRY_VERIFY(title->property("truncated").toBool());
    }

    click(options);
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *fit = menu->findChild<QQuickItem *>(protocol + "FitMenuItem");
    auto *viewOnly = menu->findChild<QQuickItem *>(protocol + "ViewOnlyMenuItem");
    auto *clipboard = menu->findChild<QQuickItem *>(protocol + "ClipboardMenuItem");
    QVERIFY(fit && viewOnly && clipboard);
    QVERIFY(fits(close));

    if (const QString auditDir = qEnvironmentVariable("UPLINK_AUDIT_DIR"); !auditDir.isEmpty()) {
        QDir().mkpath(auditDir);
        window->grabWindow().save(auditDir + "/" + protocol + "-viewer-narrow-menu.png");
    }

    const bool originalFit = viewerOptions->property("fitToWindow").toBool();
    click(fit);
    QTRY_COMPARE(viewerOptions->property("fitToWindow").toBool(), !originalFit);
    QTRY_VERIFY(!menu->property("visible").toBool());
    click(options);
    QTRY_VERIFY(menu->property("opened").toBool());
    QCOMPARE(fit->property("checked").toBool(), !originalFit);
    click(fit);
    QTRY_COMPARE(viewerOptions->property("fitToWindow").toBool(), originalFit);
    QTRY_VERIFY(!menu->property("visible").toBool());

    click(options);
    QTRY_VERIFY(menu->property("opened").toBool());
    QVERIFY(clipboard->isEnabled());
    click(viewOnly);
    QTRY_VERIFY(viewerOptions->property("viewOnly").toBool());
    QTRY_VERIFY(!menu->property("visible").toBool());
    click(options);
    QTRY_VERIFY(menu->property("opened").toBool());
    QVERIFY(!clipboard->isEnabled());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("visible").toBool());
    QVERIFY(viewerOptions->setProperty("viewOnly", false));

    click(fullscreen);
    QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
    QTRY_VERIFY(!options->isVisible() && !close->isVisible());
    QTest::keyClick(window, Qt::Key_F11);
    QTRY_COMPARE(window->visibility(), QWindow::Windowed);
    QTRY_VERIFY(fits(options) && fits(close));
}

inline void closeViewerFromToolbar(QWindow *window, const QString &protocol) {
    auto *quickWindow = qobject_cast<QQuickWindow *>(window);
    QVERIFY(quickWindow);
    window->resize(window->minimumWidth(), window->height());
    auto *options = item(quickWindow->contentItem(), protocol + "OptionsButton");
    auto *close = item(quickWindow->contentItem(), protocol + "DisconnectButton");
    auto *menu = window->findChild<QObject *>(protocol + "OptionsMenu");
    QVERIFY(options && close && menu);
    QTRY_VERIFY(close->mapRectToScene(close->boundingRect()).right() <= window->width());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      options->mapToScene(options->boundingRect().center()).toPoint());
    QTRY_VERIFY(menu->property("opened").toBool());

    const QPointer<QWindow> closing(window);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      close->mapToScene(close->boundingRect().center()).toPoint());
    QTRY_VERIFY(!closing || !closing->isVisible());
}

inline QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

inline QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

inline QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

inline QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    QDirIterator it(folder, {"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info = it.nextFileInfo();
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr" && word != "translate") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (word == "translate") {
                    // QCoreApplication::translate("context", "source", ...)
                    if (i >= code.size() || code[i] != '"')
                        continue;
                    QString context;
                    literal(&context);
                    skipSpace();
                    if (i >= code.size() || code[i] != ',')
                        continue;
                    ++i;
                    skipSpace();
                    if (i >= code.size() || code[i] != '"')
                        continue;
                }
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

class FakeKeyring : public Keyring {
    Q_OBJECT
public:
    using Keyring::Keyring;
    QHash<QString, QString> secrets;

    void store(const QString &connectionId, const QString &,
               const QString &secret, ResultCallback callback) override {
        secrets.insert(connectionId, secret);
        if (callback)
            callback(true, {});
    }

    void lookup(const QString &connectionId, LookupCallback callback) override {
        if (!callback)
            return;
        if (secrets.contains(connectionId))
            callback(true, secrets.value(connectionId), {});
        else
            callback(false, {}, QStringLiteral("Missing"));
    }

    void remove(const QString &connectionId, ResultCallback callback) override {
        secrets.remove(connectionId);
        if (callback)
            callback(true, {});
    }
};

inline ToolFinder fakeTools(const QStringList &present) {
    return [present](const QString &name) -> QString {
        return present.contains(name) ? QStringLiteral("/usr/bin/%1").arg(name) : QString();
    };
}

struct IsolatedConfig {
    QTemporaryDir directory;
    const QByteArray previousOverride = qgetenv("UPLINK_CONFIG_DIR");
    const QByteArray previousXdg = qgetenv("XDG_CONFIG_HOME");

    IsolatedConfig() {
        qputenv("UPLINK_CONFIG_DIR", directory.filePath(QStringLiteral("uplink")).toUtf8());
        qputenv("XDG_CONFIG_HOME", directory.path().toUtf8());
    }
    ~IsolatedConfig() {
        if (previousOverride.isNull())
            qunsetenv("UPLINK_CONFIG_DIR");
        else
            qputenv("UPLINK_CONFIG_DIR", previousOverride);
        if (previousXdg.isNull())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", previousXdg);
    }
};

struct CliResult {
    int code;
    QByteArray output;
    QByteArray error;
};

inline QString uplinkCliBinary() {
#ifdef Q_OS_WIN
    return QCoreApplication::applicationDirPath() + QStringLiteral("/uplink-cli.exe");
#else
    return QCoreApplication::applicationDirPath() + QStringLiteral("/uplink");
#endif
}

inline CliResult runUplink(const QStringList &arguments) {
    QProcess process;
    process.start(uplinkCliBinary(), arguments);
    if (!process.waitForFinished(5000) || process.exitStatus() != QProcess::NormalExit)
        return {-1, process.readAllStandardOutput(), process.readAllStandardError()};
    return {process.exitCode(), process.readAllStandardOutput(), process.readAllStandardError()};
}

inline WorkspaceData workspaceWithHost(const QString &workspaceId, const QString &hostId) {
    WorkspaceData workspace;
    workspace.meta.id = workspaceId;
    workspace.meta.name = workspaceId;
    Connection host;
    host.id = hostId;
    host.name = hostId;
    host.protocol = QStringLiteral("ssh");
    host.host = QStringLiteral("127.0.0.1");
    workspace.hosts.append(host);
    return workspace;
}

class DeferredFilePicker : public FilePicker {
public:
    QString format;
    void openImport(const QString &) override {}
    void saveExport(const QUrl &, const QString &requestedFormat) override { format = requestedFormat; }
    void choose(const QString &path) { emit exportSelected(QUrl::fromLocalFile(path), format); }
};

