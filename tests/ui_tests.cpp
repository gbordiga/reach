#include "test_helpers.h"
#include "discovery_fingerprint.h"
#include "discovery_service.h"
#include <QQmlExpression>

class UiTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QCoreApplication::setApplicationVersion(QStringLiteral(UPLINK_VERSION));
        QQuickStyle::setStyle("Material");
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
#ifdef Q_OS_WIN
        QVERIFY(theme.accent().isValid());
        QVERIFY(theme.background().isValid());
        QVERIFY(theme.foreground().isValid());
        QCOMPARE(theme.colors().value("accent").value<QColor>(), theme.accent());
        QCOMPARE(theme.colors().value("selection").value<QColor>().isValid(), true);
        QVERIFY(theme.colors().value("selection").value<QColor>() != QColor("#3a3a40") || !theme.light());
        QVERIFY(theme.colors().value("lighter_background").value<QColor>().isValid());
        QVERIFY(theme.colors().value("dark_background").value<QColor>().isValid());
        QCOMPARE(theme.radius(), 8);
        if (theme.light()) {
            QVERIFY(theme.background().red() + theme.background().green() + theme.background().blue() > 382);
            QVERIFY(theme.accent() != QColor("#FFD60A"));
        } else {
            QVERIFY(theme.background().red() + theme.background().green() + theme.background().blue() <= 382);
        }
#else
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
        QCOMPARE(theme.textDim(), theme.foreground().darker(150));
        QCOMPARE(theme.textFaint(), theme.foreground().darker(200));
#endif
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QVERIFY(theme.light());
        QCOMPARE(theme.textSize(), 12);
        QVERIFY(!theme.monoFont().isEmpty());
        // spec/tokens.md light fallback: textDim mixes 1/3 toward background, textFaint 1/2.
        QCOMPARE(theme.textDim(), QColor(105, 105, 105));
        QCOMPARE(theme.textFaint(), QColor(141, 141, 141));
        // Minimal palettes derive distinct tonal surfaces for sidebar/panel separation.
        QVERIFY(theme.colors().value("lighter_background").value<QColor>().isValid());
        QVERIFY(theme.colors().value("dark_background").value<QColor>().isValid());
        QVERIFY(theme.colors().value("lighter_background").value<QColor>() != theme.background());
        QVERIFY(theme.colors().value("dark_background").value<QColor>() != theme.background());
    }

    void themeReadsShellMetricsAndReloadsLive() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/shell.toml", "[font]\nbase-size = 13\n[spacing]\nscale = 1.0\n"));
        QVERIFY(write(dir.path() + "/shell.toml", "[font]\nbase-size = 15 # user override\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.textSize(), 15);
        QCOMPARE(theme.fontPx(12), 15);
        QCOMPARE(theme.spacePx(20), 25);

        QVERIFY(write(dir.path() + "/shell.toml", "[font]\nbase-size = 18\n[spacing]\nscale-with-font = false\n"));
        QTRY_COMPARE(theme.textSize(), 18);
        QCOMPARE(theme.fontPx(12), 18);
        QCOMPARE(theme.spacePx(20), 20);
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
#ifdef Q_OS_WIN
        QSKIP("Hyprland shell script mock is Linux-only.");
#endif
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(250);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("configreloaded>>\n");
        hyprland->flush();
        QTRY_COMPARE(theme.radius(), 10);
    }

    void translatorFallsBackAndPicksPlurals() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
    }

    void recentSectionsAreUniqueAndSelectionFollowsVisibleRows() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("hosts.json");
        WorkspaceData workspace = workspaceWithHost("test", "first");
        auto &first = workspace.hosts[0];
        first.group = "Alpha";
        first.lastConnected = "2026-03-03T00:00:00Z";
        first.deviceType = "server";
        Connection second = first;
        second.id = "second";
        second.name = second.id;
        second.group = "Beta";
        second.protocol = "rdp";
        second.lastConnected = "2026-03-02T00:00:00Z";
        second.deviceType = "pc";
        Connection third = first;
        third.id = "third";
        third.name = third.id;
        third.lastConnected = "2026-03-01T00:00:00Z";
        workspace.hosts.append({second, third});
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));

        Backend backend(path);
        backend.setGroupFilter("__recent__");
        for (const QString &mode : {QString("protocol"), QString("group")}) {
            backend.setSortMode(mode);
            const QVariantList rows = backend.hostRows();
            QCOMPARE(rows.size(), 5);
            QCOMPARE(rows[0].toMap().value("count").toInt(), 2);
            QCOMPARE(rows[1].toMap().value("id").toString(), QString("first"));
            QCOMPARE(rows[2].toMap().value("id").toString(), QString("third"));
            QCOMPARE(rows[3].toMap().value("count").toInt(), 1);
            QCOMPARE(rows[4].toMap().value("id").toString(), QString("second"));

            backend.setSelectedId("first");
            backend.selectRelative(1);
            QCOMPARE(backend.selectedId(), QString("third"));
            const QString firstSection = rows[0].toMap().value("sectionKey").toString();
            const QString secondSection = rows[3].toMap().value("sectionKey").toString();
            backend.toggleSectionExpanded(firstSection);
            QCOMPARE(backend.selectedId(), QString("second"));
            backend.toggleSectionExpanded(secondSection);
            QVERIFY(backend.selectedId().isEmpty());
            QVERIFY(backend.selectedConnection().isEmpty());
            backend.toggleSectionExpanded(firstSection);
            backend.toggleSectionExpanded(secondSection);
        }
        backend.setDeviceTypeFilter("server");
        backend.jumpToHost("second");
        QCOMPARE(backend.deviceTypeFilter(), QString("all"));
        QCOMPARE(backend.selectedId(), QString("second"));
        const QVariantList visible = backend.hostRows();
        QVERIFY(std::any_of(visible.cbegin(), visible.cend(), [](const QVariant &row) {
            return row.toMap().value("id").toString() == QStringLiteral("second");
        }));
    }

    void groupTreeCountsDescendantsAndKeepsSectionKeysDistinct() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("hosts.json");
        WorkspaceData workspace = workspaceWithHost("test", "a");
        workspace.hosts[0].group = "Lab / Linux";
        for (const auto &entry : QList<QPair<QString, QString>>{
                 {"b", "Lab / Linux / DB"}, {"c", "lab"}, {"d", "__ungrouped__"}, {"e", ""}}) {
            Connection host = workspace.hosts[0];
            host.id = entry.first;
            host.group = entry.second;
            workspace.hosts.append(host);
        }
        QVERIFY(saveWorkspaceFile(path, workspace, nullptr));
        Backend backend(path);
        QHash<QString, QVariantMap> groups;
        for (const QVariant &value : backend.groupTree()) {
            const QVariantMap row = value.toMap();
            groups.insert(row.value("path").toString(), row);
        }
        QCOMPARE(groups.value("Lab").value("count").toInt(), 2);
        QCOMPARE(groups.value("Lab / Linux").value("count").toInt(), 2);
        QCOMPARE(groups.value("Lab / Linux / DB").value("count").toInt(), 1);
        QCOMPARE(groups.value("lab").value("count").toInt(), 1);
        backend.toggleGroupExpanded("Lab");
        QCOMPARE(backend.groupTree().size(), groups.size() - 2);

        backend.setSortMode("group");
        QString namedSection;
        QString emptySection;
        const QVariantList rows = backend.hostRows();
        for (const QVariant &value : rows) {
            const QVariantMap row = value.toMap();
            if (row.value("rowType").toString() != "section")
                continue;
            const QString group = row.value("groupPath").toString();
            if (group.isEmpty())
                emptySection = row.value("sectionKey").toString();
            if (group == "__ungrouped__")
                namedSection = row.value("sectionKey").toString();
        }
        QVERIFY(!namedSection.isEmpty());
        QVERIFY(!emptySection.isEmpty());
        QVERIFY(namedSection != emptySection);
        backend.toggleSectionExpanded(namedSection);
        backend.jumpToHost("d");
        QCOMPARE(backend.selectedId(), QString("d"));
        QCOMPARE(backend.hostRows().size(), rows.size());
    }

    void workspacePickerAndHostPaneWorkAcrossWorkspaceSwitch() {
        IsolatedConfig config;
        QVERIFY(config.directory.isValid());
        WorkspaceData first = workspaceWithHost("alpha", "host-a");
        WorkspaceData second = workspaceWithHost("beta", "host-b");
        second.hosts[0].group = "Servers";
        QVERIFY(saveWorkspaceFile(workspaceSlugPath(defaultWorkspacesDir(), "alpha"), first, nullptr));
        QVERIFY(saveWorkspaceFile(workspaceSlugPath(defaultWorkspacesDir(), "beta"), second, nullptr));
        Backend backend({}, nullptr);
        Theme theme;
        Translator translator;
        OmarchyPluginManager omarchyPlugin(QStringLiteral(""), QStringLiteral(""), config.directory.filePath("plugins"));
        UpdateChecker updateChecker(QStringLiteral(UPLINK_VERSION), QUrl());
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings.append(error.toString());
        });
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("omarchyPlugin", &omarchyPlugin);
        engine.rootContext()->setContextProperty("updateChecker", &updateChecker);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *switcher = item(window->contentItem(), "workspaceSwitcher");
        auto *picker = window->findChild<QObject *>("workspacePopup");
        QVERIFY(switcher && picker);
        const auto click = [&](QQuickItem *target) {
            const auto center = QPointF(target->width() / 2, target->height() / 2);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, target->mapToScene(center).toPoint());
        };
        click(switcher);
        QTRY_VERIFY(picker->property("opened").toBool());
        auto *content = qvariant_cast<QQuickItem *>(picker->property("contentItem"));
        QVERIFY(content);
        QQuickItem *row = nullptr;
        QTRY_VERIFY((row = item(content, "workspaceRow_beta")) != nullptr);
        click(row);
        QTRY_COMPARE(backend.activeWorkspaceId(), QString("beta"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(backend.selectedId(), QString("host-b"));

        backend.setSortMode("group");
        QQuickItem *section = nullptr;
        QTRY_VERIFY((section = item(window->contentItem(), "sectionHeader_group:Servers")) != nullptr);
        click(section);
        QTRY_VERIFY(backend.selectedId().isEmpty());
        QVERIFY(item(window->contentItem(), "inspectorPane") == nullptr);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void accordionGroupingByGroupAndProtocol() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        Backend backend(dir.path() + "/ws.json", nullptr, nullptr, &translator);
        backend.loadDemoData();

        // Name mode renders flat host rows without section headers.
        backend.setSortMode("name");
        const QVariantList flatRows = backend.hostRows();
        QCOMPARE(flatRows.size(), backend.filteredCount());
        for (const QVariant &v : flatRows)
            QCOMPARE(v.toMap().value("rowType").toString(), QString("host"));

        // Add an ungrouped host so we also verify the localized "Ungrouped" section sits last.
        const QString extraId = backend.addConnection({
            {"name", "edge-temp"},
            {"protocol", "ssh"},
            {"host", "10.9.9.9"}
        });
        QVERIFY(!extraId.isEmpty());

        // Group mode generates collapsible folder accordion sections.
        backend.setSortMode("group");
        const QVariantList groupRows = backend.hostRows();
        QVERIFY(groupRows.size() > backend.filteredCount());
        QVariantMap firstSection;
        QString collapsedHostId;
        int sectionCount = 0;
        QString lastSectionKey;
        for (int i = 0; i < groupRows.size(); ++i) {
            const QVariantMap row = groupRows[i].toMap();
            if (row.value("rowType").toString() == "section") {
                ++sectionCount;
                QCOMPARE(row.value("sectionKind").toString(), QString("group"));
                QCOMPARE(row.value("expanded").toBool(), true);
                lastSectionKey = row.value("sectionKey").toString();
                if (firstSection.isEmpty() && i + 1 < groupRows.size()) {
                    firstSection = row;
                    collapsedHostId = groupRows[i + 1].toMap().value("id").toString();
                }
            }
        }
        QVERIFY(sectionCount >= 3);
        QCOMPARE(lastSectionKey, QString("group:__ungrouped__"));
        QVERIFY(!collapsedHostId.isEmpty());

        const int countBefore = backend.hostRows().size();
        const int hiddenInFirst = firstSection.value("count").toInt();
        const QString firstKey = firstSection.value("sectionKey").toString();
        backend.toggleSectionExpanded(firstKey);
        QCOMPARE(backend.hostRows().size(), countBefore - hiddenInFirst);
        for (const QVariant &v : backend.hostRows()) {
            const QVariantMap row = v.toMap();
            if (row.value("rowType").toString() == "host")
                QVERIFY(row.value("id").toString() != collapsedHostId);
        }

        // selectRelative skips collapsed sections, and jumpToHost auto-expands target section.
        backend.selectRelative(1);
        QVERIFY(backend.selectedId() != collapsedHostId);
        backend.jumpToHost(collapsedHostId);
        QCOMPARE(backend.selectedId(), collapsedHostId);
        QCOMPARE(backend.hostRows().size(), countBefore);

        // Protocol mode generates protocol accordion sections in canonical order.
        backend.setSortMode("protocol");
        const QVariantList protoRows = backend.hostRows();
        QStringList protoOrder;
        for (const QVariant &v : protoRows) {
            const QVariantMap row = v.toMap();
            if (row.value("rowType").toString() == "section") {
                QCOMPARE(row.value("sectionKind").toString(), QString("protocol"));
                protoOrder << row.value("protocol").toString();
            }
        }
        QCOMPARE(protoOrder, (QStringList{"ssh", "rdp", "vnc", "web"}));

        // Side column widths persist independently per workspace across switches and reloads.
        QTemporaryDir persistDir;
        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", persistDir.path().toUtf8());
        {
            Backend persistent(QString(), nullptr, nullptr, &translator);
            const QString ws1 = persistent.activeWorkspaceId();
            persistent.setColumnWidths(310, 415);
            QCOMPARE(persistent.sidebarWidth(), 310);
            QCOMPARE(persistent.inspectorWidth(), 415);
            const QString ws2 = persistent.createWorkspace("Remote Ops", "green");
            QVERIFY(!ws2.isEmpty());
            QCOMPARE(persistent.sidebarWidth(), 0);
            QCOMPARE(persistent.inspectorWidth(), 0);
            persistent.setColumnWidths(200, 260);
            persistent.switchWorkspace(ws1);
            QCOMPARE(persistent.sidebarWidth(), 310);
            QCOMPARE(persistent.inspectorWidth(), 415);
            persistent.switchWorkspace(ws2);
            QCOMPARE(persistent.sidebarWidth(), 200);
            QCOMPARE(persistent.inspectorWidth(), 260);

            Backend reloaded(QString(), nullptr, nullptr, &translator);
            QCOMPARE(reloaded.activeWorkspaceId(), ws2);
            QCOMPARE(reloaded.sidebarWidth(), 200);
            QCOMPARE(reloaded.inspectorWidth(), 260);
            reloaded.switchWorkspace(ws1);
            QCOMPARE(reloaded.sidebarWidth(), 310);
            QCOMPARE(reloaded.inspectorWidth(), 415);
        }
        if (oldXdg.isEmpty())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", oldXdg);
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        qmlRegisterType<VncCanvasItem>("Uplink", 1, 0, "VncCanvasItem");
        qmlRegisterUncreatableType<VncSession>("Uplink", 1, 0, "VncSession", QStringLiteral("Test"));
        qmlRegisterType<RdpCanvasItem>("Uplink", 1, 0, "RdpCanvasItem");
        qmlRegisterUncreatableType<RdpSession>("Uplink", 1, 0, "RdpSession", QStringLiteral("Test"));
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.path() + "/ws.json", nullptr, nullptr, &translator);
        backend.loadDemoData();

        int launched = 0;
        backend.setToolFinder(fakeTools({"ssh", "omarchy-launch-tui", "sdl-freerdp3", "omarchy-launch-webapp"}));
        backend.setLaunchRunner([&](const LaunchCommand &, const QByteArray &, QString *) {
            ++launched;
            return true;
        });

        OmarchyPluginManager omarchyPlugin(QStringLiteral(""), QStringLiteral(""), dir.filePath("plugins"));
        UpdateChecker updateChecker(QStringLiteral(UPLINK_VERSION), QUrl());
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("omarchyPlugin", &omarchyPlugin);
        engine.rootContext()->setContextProperty("updateChecker", &updateChecker);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Space launches selected host.
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(launched, 1);

        // V switches between Hosts and Credentials views.
        QTest::keyClick(window, 'v');
        QCOMPARE(backend.viewMode(), QString("credentials"));
        QTest::keyClick(window, 'n');
        auto *credDlg = window->findChild<QObject *>("credentialDialog");
        QTRY_VERIFY(credDlg->property("opened").toBool());
        // Ctrl+N and Ctrl+Z must not stack a dialog or undo backend while a modal is open.
        QTest::keyClick(window, 'i', Qt::ControlModifier);
        auto *impGuard = window->findChild<QObject *>("importExportPopup");
        QVERIFY(!impGuard->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!credDlg->property("visible").toBool());

        // Delete credential dialog opens and cancels cleanly.
        auto *delDlg = window->findChild<QObject *>("deleteDialog");
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(delDlg->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!delDlg->property("visible").toBool());

        QTest::keyClick(window, 'v');
        QCOMPARE(backend.viewMode(), QString("hosts"));

        // Down/Up navigation keeps selection moving smoothly.
        const QString firstId = backend.selectedId();
        QTest::keyClick(window, Qt::Key_Down);
        QVERIFY(backend.selectedId() != firstId);
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(backend.selectedId(), firstId);

        // Search clears cleanly via backend.clearFilters() and stays synced.
        backend.setSearchQuery("prod-db");
        QCOMPARE(backend.filteredCount(), 1);
        auto *sf = item(window->contentItem(), "searchField");
        QVERIFY(sf);
        QCOMPARE(sf->property("text").toString(), QString("prod-db"));
        backend.clearFilters();
        QCOMPARE(sf->property("text").toString(), QString(""));
        QCOMPARE(backend.filteredCount(), 9);

        // Import format chooser opens with I and closes with Escape.
        auto *imp = window->findChild<QObject *>("importExportPopup");
        QTest::keyClick(window, 'i');
        QTRY_VERIFY(imp->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!imp->property("visible").toBool());

        // Protocol filter & favorite undo.
        QTest::keyClick(window, '2');
        QCOMPARE(backend.protocolFilter(), QString("ssh"));
        QCOMPARE(backend.filteredCount(), 2);
        QTest::keyClick(window, '1');
        QCOMPARE(backend.protocolFilter(), QString("all"));

        const bool wasFav = backend.selectedConnection().value("favorite").toBool();
        QTest::keyClick(window, 'f');
        QCOMPARE(backend.selectedConnection().value("favorite").toBool(), !wasFav);
        QTest::keyClick(window, 'z', Qt::ControlModifier);
        QCOMPARE(backend.selectedConnection().value("favorite").toBool(), wasFav);

        // The sidebar header shows the app version.
        auto *sidebar = item(window->contentItem(), "sidebarPane");
        QVERIFY(sidebar);
        auto *verLbl = item(sidebar, "versionLabel");
        QVERIFY(verLbl);
        QCOMPARE(verLbl->property("text").toString(), QStringLiteral("v") + QStringLiteral(UPLINK_VERSION));

        // Help overlay opens with ? and closes with Escape.
        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        const QString shotDir = qEnvironmentVariable("UPLINK_TEST_SHOTS");
        auto maybeSave = [&](const QString &name) {
            if (!shotDir.isEmpty()) {
                QDir().mkpath(shotDir);
                QTest::qWait(220);
                window->grabWindow().save(shotDir + "/" + name + ".png");
            }
        };
        maybeSave("help");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        // Clicking the inline host overflow button opens a visible, unclipped menu.
        auto *moreBtn = item(window->contentItem(), "moreButton");
        QVERIFY(moreBtn);
        const QPoint moreCenter = moreBtn->mapToScene(QPointF(moreBtn->width() / 2.0, moreBtn->height() / 2.0)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, moreCenter);
        auto *hostMoreMenu = window->findChild<QObject *>("hostMoreMenu");
        QVERIFY(hostMoreMenu);
        QTRY_VERIFY(hostMoreMenu->property("opened").toBool());
        QVERIFY(hostMoreMenu->property("width").toReal() >= 150.0);
        QVERIFY(hostMoreMenu->property("height").toReal() >= 60.0);
        auto *hostList = item(window->contentItem(), "connectionsList");
        QVERIFY(hostList);
        const qreal menuRightInScene = hostList->mapToScene(QPointF(hostMoreMenu->property("x").toReal() + hostMoreMenu->property("width").toReal(), 0)).x();
        QVERIFY2(menuRightInScene <= window->width(), qPrintable(QString("menu clipped right: %1 > %2").arg(menuRightInScene).arg(window->width())));
        maybeSave("more-menu");
        // Modal guard prevents single-key shortcuts while menu is open; Escape closes it.
        QTest::keyClick(window, 'v');
        QCOMPARE(backend.viewMode(), QString("hosts"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!hostMoreMenu->property("visible").toBool());

        // Hovering and clicking the tree folder `...` button opens the folder context menu.
        auto *grpMore = item(window->contentItem(), "groupMoreButton_0");
        QVERIFY(grpMore);
        QVERIFY(grpMore->width() >= 18.0);
        const QPoint morePt = grpMore->mapToScene(QPointF(grpMore->width() / 2.0, grpMore->height() / 2.0)).toPoint();
        QTest::mouseMove(window, morePt);
        QTest::qWait(50);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, morePt);
        auto *grpMenu = window->findChild<QObject *>("groupContextMenu");
        QVERIFY(grpMenu);
        QTRY_VERIFY(grpMenu->property("opened").toBool());
        QVERIFY(grpMenu->property("width").toReal() >= 180.0);
        maybeSave("group-context-menu");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!grpMenu->property("visible").toBool());

        // Workspace switcher popup opens cleanly.
        auto *wsBtn = item(window->contentItem(), "workspaceSwitcher");
        QVERIFY(wsBtn);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          wsBtn->mapToScene(QPointF(wsBtn->width() / 2.0, wsBtn->height() / 2.0)).toPoint());
        auto *wsPopup = window->findChild<QObject *>("workspacePopup");
        QVERIFY(wsPopup);
        QTRY_VERIFY(wsPopup->property("opened").toBool());
        maybeSave("workspace-popup");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!wsPopup->property("visible").toBool());

        // Modal dialog captures (host, credential, workspace, group default, delete, import).
        auto *connDlg = window->findChild<QObject *>("connectionDialog");
        QVERIFY(connDlg);
        QMetaObject::invokeMethod(connDlg, "openEdit", Q_ARG(QVariant, QVariant::fromValue(backend.selectedConnection())));
        QTRY_VERIFY(connDlg->property("opened").toBool());
        maybeSave("dialog-connection");
        if (const QVariantMap webHost = backend.connections().value(1).toMap(); webHost.value("protocol").toString() == "web") {
            QMetaObject::invokeMethod(connDlg, "openEdit", Q_ARG(QVariant, QVariant::fromValue(webHost)));
            auto *credBox = window->findChild<QObject *>("connectionCredBox");
            QVERIFY(credBox);
            QTRY_VERIFY(!credBox->property("visible").toBool());
        }
        // Simulate adding/selecting custom credential on an RDP host and ensure modal never overflows window.
        if (const QVariantMap rdpHost = backend.connections().value(2).toMap(); !rdpHost.isEmpty()) {
            QMetaObject::invokeMethod(connDlg, "openEdit", Q_ARG(QVariant, QVariant::fromValue(rdpHost)));
            connDlg->setProperty("selectedCredMode", QString("custom"));
            QTRY_VERIFY(connDlg->property("height").toReal() <= window->height() - 8.0);
            maybeSave("dialog-connection-custom");
            window->resize(1080, 620);
            QTRY_VERIFY(connDlg->property("height").toReal() <= window->height() - 8.0);
            maybeSave("dialog-connection-short");
            window->resize(860, 520);
            QTRY_VERIFY(connDlg->property("height").toReal() <= window->height() - 8.0);
            window->resize(1180, 730);
        }
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!connDlg->property("visible").toBool());

        // Settings modal configures standard connection defaults and applies them to New host.
        auto *settingsBtn = window->findChild<QObject *>("settingsButton");
        auto *settingsDlg = window->findChild<QObject *>("settingsDialog");
        QVERIFY(settingsBtn && settingsDlg);
        QMetaObject::invokeMethod(settingsDlg, "openSettings");
        QTRY_VERIFY(settingsDlg->property("opened").toBool());
        QVERIFY(settingsDlg->property("height").toReal() <= window->height() - 8.0);
        maybeSave("dialog-settings");
        auto *rdpFsTile = settingsDlg->findChild<QObject *>("settingsRdpFullscreenTile");
        auto *rdpPortField = settingsDlg->findChild<QObject *>("settingsRdpPortField");
        auto *settingsSaveBtn = settingsDlg->findChild<QObject *>("settingsSaveButton");
        QVERIFY(rdpFsTile && rdpPortField && settingsSaveBtn);
        rdpPortField->setProperty("text", QStringLiteral("3390"));
        QMetaObject::invokeMethod(rdpFsTile, "toggled");
        settingsDlg->setProperty("defaultProtocol", QStringLiteral("rdp"));
        QMetaObject::invokeMethod(settingsDlg, "submit");
        QTRY_VERIFY(!settingsDlg->property("visible").toBool());
        QCOMPARE(backend.connectionDefaults().value("defaultProtocol").toString(), QString("rdp"));
        QCOMPARE(backend.connectionDefaults().value("rdpPort").toInt(), 3390);
        QCOMPARE(backend.connectionDefaults().value("rdpFullscreen").toBool(), true);
        QMetaObject::invokeMethod(connDlg, "openNew", Q_ARG(QVariant, QString("")));
        QTRY_VERIFY(connDlg->property("opened").toBool());
        QCOMPARE(connDlg->property("currentProtocol").toString(), QString("rdp"));
        QCOMPARE(connDlg->findChild<QObject *>("dialogPortField")->property("text").toString(), QString("3390"));
        // Regression: activating a device type must not break binding when reopening a host without one.
        auto *typeBox = connDlg->findChild<QObject *>("dialogDeviceTypeBox");
        QVERIFY(typeBox);
        typeBox->setProperty("currentIndex", 5); // "router"
        QMetaObject::invokeMethod(typeBox, "activated", Q_ARG(int, 5));
        QCOMPARE(connDlg->property("selectedDeviceType").toString(), QString("router"));
        QCOMPARE(typeBox->property("selectedType").toString(), QString("router"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!connDlg->property("visible").toBool());
        QVariantMap noTypeHost{{QStringLiteral("id"), QStringLiteral("tmp-no-type")},
                               {QStringLiteral("name"), QStringLiteral("plain-host")},
                               {QStringLiteral("protocol"), QStringLiteral("ssh")},
                               {QStringLiteral("host"), QStringLiteral("10.0.0.5")}};
        QMetaObject::invokeMethod(connDlg, "openEdit", Q_ARG(QVariant, noTypeHost));
        QTRY_VERIFY(connDlg->property("opened").toBool());
        QCOMPARE(connDlg->property("selectedDeviceType").toString(), QString());
        QCOMPARE(typeBox->property("selectedType").toString(), QString());
        QCOMPARE(typeBox->property("currentIndex").toInt(), 0);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!connDlg->property("visible").toBool());
        backend.resetConnectionDefaults();
        QCOMPARE(backend.connectionDefaults().value("defaultProtocol").toString(), QString("ssh"));
        QCOMPARE(backend.connectionDefaults().value("rdpPort").toInt(), 3389);
        QCOMPARE(backend.connectionDefaults().value("rdpFullscreen").toBool(), false);

        auto *wsDlg = window->findChild<QObject *>("workspaceDialog");
        QVERIFY(wsDlg);
        QMetaObject::invokeMethod(wsDlg, "openEdit", Q_ARG(QVariant, QVariant::fromValue(backend.activeWorkspace())));
        QTRY_VERIFY(wsDlg->property("opened").toBool());
        QVERIFY2(wsDlg->property("width").toReal() >= 400.0,
                 qPrintable(QString("workspaceDialog too narrow: %1").arg(wsDlg->property("width").toReal())));
        maybeSave("dialog-workspace");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!wsDlg->property("visible").toBool());

        auto *grpDlg = window->findChild<QObject *>("groupCredDialog");
        QVERIFY(grpDlg);
        QMetaObject::invokeMethod(grpDlg, "openFor", Q_ARG(QVariant, QString("Cloud / Production")), Q_ARG(QVariant, QString()));
        QTRY_VERIFY(grpDlg->property("opened").toBool());
        maybeSave("dialog-group-cred");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!grpDlg->property("visible").toBool());

        // Exercise and capture visual Folder creation & Folder picker dialogs.
        auto *folderDlg = window->findChild<QObject *>("groupDialog");
        QVERIFY(folderDlg);
        QMetaObject::invokeMethod(folderDlg, "openCreate", Q_ARG(QVariant, QString("Cloud")), Q_ARG(QVariant, true));
        QTRY_VERIFY(folderDlg->property("opened").toBool());
        maybeSave("dialog-group-create");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!folderDlg->property("visible").toBool());

        auto *pickerDlg = window->findChild<QObject *>("folderPickerDialog");
        QVERIFY(pickerDlg);
        QMetaObject::invokeMethod(pickerDlg, "openForHost",
                                  Q_ARG(QVariant, QString("h1")),
                                  Q_ARG(QVariant, QString("prod-app-01")),
                                  Q_ARG(QVariant, QString("Cloud / Production")));
        QTRY_VERIFY(pickerDlg->property("opened").toBool());
        maybeSave("dialog-folder-picker");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!pickerDlg->property("visible").toBool());

        QMetaObject::invokeMethod(credDlg, "openEdit", Q_ARG(QVariant, QVariant::fromValue(backend.selectedCredential())));
        QTRY_VERIFY(credDlg->property("opened").toBool());
        maybeSave("dialog-credential");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!credDlg->property("visible").toBool());

        QMetaObject::invokeMethod(delDlg, "openForHost", Q_ARG(QVariant, QVariant::fromValue(backend.selectedConnection())));
        QTRY_VERIFY(delDlg->property("opened").toBool());
        maybeSave("dialog-delete");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!delDlg->property("visible").toBool());

        // Selecting Custom override for VNC in ConnectionDialog displays Password and hides Username.
        backend.setSelectedId("h8");
        QMetaObject::invokeMethod(connDlg, "openEdit", Q_ARG(QVariant, QVariant::fromValue(backend.selectedConnection())));
        QTRY_VERIFY(connDlg->property("opened").toBool());
        connDlg->setProperty("selectedCredMode", QString("custom"));
        connDlg->setProperty("activeTab", 1);
        auto *connUser = connDlg->findChild<QObject *>("connectionUserField");
        auto *connPass = connDlg->findChild<QObject *>("connectionPasswordField");
        QVERIFY(connUser && connPass);
        QTRY_VERIFY(!connUser->property("visible").toBool());
        QTRY_VERIFY(connPass->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!connDlg->property("visible").toBool());
        backend.setSelectedId("h1");

        // Exercise and capture the native RDP login and Host unreachable dialogs.
        auto *rdpDlg = window->findChild<QObject *>("rdpLoginDialog");
        QVERIFY(rdpDlg);
        QVariantMap sampleRdp{
            {"id", "h3"},
            {"name", "win-erp-01"},
            {"displayTarget", "CORP\\admin@erp.internal.example"},
            {"username", "admin"},
            {"domain", "CORP"},
            {"credentialId", "cred-corp"},
            {"credentialName", "CORP Admin"},
            {"canSaveKeyring", true},
            {"probeState", "online"},
            {"latencyMs", 6},
        };
        QMetaObject::invokeMethod(rdpDlg, "openFor", Q_ARG(QVariant, QVariant::fromValue(sampleRdp)));
        QTRY_VERIFY(rdpDlg->property("opened").toBool());
        maybeSave("dialog-rdp-login");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!rdpDlg->property("visible").toBool());

        auto *unreachDlg = window->findChild<QObject *>("unreachableDialog");
        QVERIFY(unreachDlg);
        QMetaObject::invokeMethod(unreachDlg, "openUnreachable",
                                  Q_ARG(QVariant, QString("h9")),
                                  Q_ARG(QVariant, QString("core-switch-01")),
                                  Q_ARG(QVariant, QString("web")),
                                  Q_ARG(QVariant, QString("http://10.0.0.254")),
                                  Q_ARG(QVariant, QString("Timed out reaching 10.0.0.254:80 — verify your network or VPN connection.")));
        QTRY_VERIFY(unreachDlg->property("opened").toBool());
        maybeSave("dialog-unreachable");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!unreachDlg->property("visible").toBool());

        // Built-in VNC & RDP are always available; missing external client alert applies to SSH/Web.
        backend.setToolFinder(fakeTools({}));
        QVERIFY(backend.availableTools().value("vnc").toBool());
        QVERIFY(backend.availableTools().value("rdp").toBool());
        QVERIFY(!backend.availableTools().value("ssh").toBool());

        // Missing SSH client alert displays the one-click Install openssh CTA button.
        QMetaObject::invokeMethod(unreachDlg, "openLaunchError",
                                  Q_ARG(QVariant, QString("h1")),
                                  Q_ARG(QVariant, QString("prod-web-01")),
                                  Q_ARG(QVariant, QString("ssh")),
                                  Q_ARG(QVariant, QString("SSH client not installed — run: omarchy pkg add openssh.")));
        QTRY_VERIFY(unreachDlg->property("opened").toBool());
        auto *installBtn = window->findChild<QObject *>("installClientButton");
        QVERIFY(installBtn);
        QTRY_VERIFY(installBtn->property("visible").toBool());
        maybeSave("dialog-missing-ssh");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!unreachDlg->property("visible").toBool());

        // Select SSH host without OpenSSH installed to verify inspector missing-client card.
        backend.setSelectedId("h1");
        auto *inspBanner = item(window->contentItem(), "inspectorMissingToolBanner");
        QVERIFY(inspBanner);
        QTRY_VERIFY(inspBanner->isVisible());
        maybeSave("inspector-missing-ssh");

        // Both RDP and VNC hosts never show missing-client banner because both viewers are built in.
        backend.setSelectedId("h3");
        QTRY_VERIFY(!inspBanner->isVisible());
        backend.setSelectedId("h8");
        QTRY_VERIFY(!inspBanner->isVisible());
        backend.setToolFinder(fakeTools({"ssh", "omarchy-launch-tui", "omarchy-launch-webapp"}));
        backend.setSelectedId("h1");

        // Accordion sorting modes (Group and Protocol) render section headers and toggle cleanly.
        backend.setSortMode("group");
        auto *connList = item(window->contentItem(), "connectionsList");
        QVERIFY(connList);
        QString firstGroupKey;
        for (const QVariant &v : backend.hostRows()) {
            const QVariantMap row = v.toMap();
            if (row.value("rowType").toString() == "section") {
                firstGroupKey = row.value("sectionKey").toString();
                break;
            }
        }
        QVERIFY(!firstGroupKey.isEmpty());
        auto *secHeader = item(window->contentItem(), "sectionHeader_" + firstGroupKey);
        QVERIFY(secHeader);
        maybeSave("accordion-group");
        const int rowsExpanded = backend.hostRows().size();
        const QPoint secPt = secHeader->mapToScene(QPointF(secHeader->width() / 2.0, secHeader->height() / 2.0)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, secPt);
        QTRY_VERIFY(backend.hostRows().size() < rowsExpanded);
        QTRY_VERIFY((secHeader = item(window->contentItem(), "sectionHeader_" + firstGroupKey)) != nullptr);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          secHeader->mapToScene(QPointF(secHeader->width() / 2.0, secHeader->height() / 2.0)).toPoint());
        QTRY_COMPARE(backend.hostRows().size(), rowsExpanded);

        backend.setSortMode("protocol");
        QTRY_VERIFY(item(window->contentItem(), "sectionHeader_proto:ssh") != nullptr);
        auto *offlinePill = item(window->contentItem(), "statusPill_h4");
        QVERIFY(offlinePill);
        QVERIFY(offlinePill->isVisible());
        QVERIFY(offlinePill->width() <= 30.0);
        maybeSave("accordion-protocol");

        // Dragging side column dividers resizes panes and double-click resets to auto.
        auto *sbPane = item(window->contentItem(), "sidebarPane");
        auto *sbDiv = item(window->contentItem(), "sidebarDivider");
        QVERIFY(sbPane && sbDiv);
        const qreal sbStartW = sbPane->width();
        const QPoint sbPt = sbDiv->mapToScene(QPointF(0.5, sbDiv->height() / 2.0)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, sbPt);
        QTest::mouseMove(window, sbPt + QPoint(44, 0));
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, sbPt + QPoint(44, 0));
        QTRY_VERIFY(backend.sidebarWidth() > static_cast<int>(sbStartW) + 20);
        QTRY_COMPARE(qRound(sbPane->width()), backend.sidebarWidth());

        // Double-click resets custom sidebar width back to responsive default (0).
        QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier,
                           sbDiv->mapToScene(QPointF(0.5, sbDiv->height() / 2.0)).toPoint());
        QTRY_COMPARE(backend.sidebarWidth(), 0);

        // Responsive narrow window shrinks smoothly down to 640x480 without clipping the center pane
        // or overlapping sidebar footer buttons.
        auto verifySidebarFooter = [&]() {
            auto *sb = item(window->contentItem(), "sidebarPane");
            auto *settingsButton = item(sb, "settingsButton");
            auto *shortcutsButton = item(sb, "shortcutsButton");
            QVERIFY(sb && settingsButton && shortcutsButton);
            const QRectF sbRect(sb->mapToScene(QPointF(0, 0)), QSizeF(sb->width(), sb->height()));
            const QRectF setRect(settingsButton->mapToScene(QPointF(0, 0)), QSizeF(settingsButton->width(), settingsButton->height()));
            const QRectF scRect(shortcutsButton->mapToScene(QPointF(0, 0)), QSizeF(shortcutsButton->width(), shortcutsButton->height()));
            QVERIFY2(setRect.right() <= scRect.left() + 0.5, "settingsButton overlaps shortcutsButton");
            QVERIFY2(setRect.left() >= sbRect.left() && scRect.right() <= sbRect.right(), "utility buttons overflow sidebar");
            QVERIFY2(qAbs(setRect.center().y() - scRect.center().y()) < 1.0,
                     qPrintable(QString("utility buttons misaligned vertically: set=%1 sc=%2")
                                    .arg(setRect.center().y()).arg(scRect.center().y())));
        };

        backend.setSortMode("group");
        window->resize(640, 480);
        QTRY_COMPARE(window->width(), 640);
        QTRY_VERIFY(connList->width() >= 200.0);
        verifySidebarFooter();
        maybeSave("narrow-640x480");

        window->resize(820, 520);
        QTRY_COMPARE(window->width(), 820);
        QTRY_VERIFY(connList->width() >= 260.0);
        verifySidebarFooter();
        maybeSave("narrow-820x520");

        window->resize(1180, 730);
        backend.setSortMode("name");

        // Live shell.toml text scaling applies cleanly with zero QML warnings.
        QVERIFY(write(dir.path() + "/shell.toml", "[font]\nbase-size = 14\n"));
        QTRY_COMPARE(theme.textSize(), 14);
        QTRY_VERIFY(connList->width() >= 400.0);
        verifySidebarFooter();

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void omarchyPluginManagerLinksEnablesMovesAndDisables() {
#ifdef Q_OS_WIN
        QSKIP("Omarchy bar plugin CLI mock is Linux-only.");
#endif
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString bundleDir = dir.filePath("bundle/io.github.gbordiga.uplink-panel");
        const QString pluginsDir = dir.filePath("config/omarchy/plugins");
        const QString stateFile = dir.filePath("enabled.state");
        const QString logFile = dir.filePath("calls.log");
        QVERIFY(QDir().mkpath(bundleDir));
        QVERIFY(write(bundleDir + "/manifest.json", "{\"id\":\"io.github.gbordiga.uplink-panel\"}\n"));

        const QString fakeOmarchy = dir.filePath("omarchy");
        const QString script = QStringLiteral(
            "#!/bin/sh\n"
            "echo \"$*\" >> \"%1\"\n"
            "if [ \"$1\" = \"plugin\" ] && [ \"$2\" = \"list\" ]; then\n"
            "  if [ -f \"%2\" ]; then\n"
            "    printf '[{\"id\":\"io.github.gbordiga.uplink-panel\",\"enabled\":true}]\\n'\n"
            "  else\n"
            "    printf '[]\\n'\n"
            "  fi\n"
            "  exit 0\n"
            "fi\n"
            "if [ \"$1\" = \"plugin\" ] && [ \"$2\" = \"enable\" ]; then\n"
            "  echo \"on\" > \"%2\"\n"
            "  exit 0\n"
            "fi\n"
            "if [ \"$1\" = \"plugin\" ] && [ \"$2\" = \"disable\" ]; then\n"
            "  rm -f \"%2\"\n"
            "  exit 0\n"
            "fi\n"
            "if [ \"$1\" = \"bar\" ] && [ \"$2\" = \"move\" ]; then\n"
            "  exit 0\n"
            "fi\n"
            "exit 1\n").arg(logFile, stateFile);
        QVERIFY(write(fakeOmarchy, script.toUtf8()));
        QVERIFY(QFile::setPermissions(fakeOmarchy, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

        const QString fakeShell = dir.filePath("omarchy-shell");
        const QString shellScript = QStringLiteral(
            "#!/bin/sh\n"
            "echo \"shell:$*\" >> \"%1\"\n"
            "exit 0\n").arg(logFile);
        QVERIFY(write(fakeShell, shellScript.toUtf8()));
        QVERIFY(QFile::setPermissions(fakeShell, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

        OmarchyPluginManager mgr(fakeOmarchy, bundleDir, pluginsDir);
        QVERIFY(mgr.hasOmarchy());
        QVERIFY(mgr.bundleFound());
        QVERIFY(mgr.available());
        QVERIFY(!mgr.linked());
        QVERIFY(!mgr.enabled());

        mgr.refresh();
        QTRY_VERIFY(!mgr.busy());
        QVERIFY(!mgr.enabled());

        mgr.setEnabled(true, "right");
        QTRY_VERIFY(!mgr.busy() && mgr.enabled());
        QVERIFY(mgr.linked());
        QCOMPARE(mgr.placementSection(), QString("right"));
        QVERIFY(QFileInfo(mgr.targetPath()).isSymLink());
        QCOMPARE(QDir::cleanPath(QFileInfo(mgr.targetPath()).symLinkTarget()),
                 QDir::cleanPath(QDir(bundleDir).canonicalPath()));
        QFile log(logFile);
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QString logText = QString::fromUtf8(log.readAll());
        QVERIFY(logText.contains("shell:shell rescanPlugins"));
        QVERIFY(logText.indexOf("shell:shell rescanPlugins") < logText.indexOf("plugin enable io.github.gbordiga.uplink-panel --section right"));

        mgr.moveToSection("left");
        QTRY_VERIFY(!mgr.busy());
        QCOMPARE(mgr.placementSection(), QString("left"));

        mgr.setEnabled(false);
        QTRY_VERIFY(!mgr.busy() && !mgr.enabled());
        QVERIFY(!mgr.linked());
        QVERIFY(!QFileInfo(mgr.targetPath()).exists() && !QFileInfo(mgr.targetPath()).isSymLink());
        QVERIFY(mgr.error().isEmpty());
    }

    void updateCheckerParsesComparesAndFetchesLatestRelease() {
        QCOMPARE(UpdateChecker::normalizeVersion(" v0.9.20 "), QString("0.9.20"));
        QVERIFY(UpdateChecker::isNewerVersion("v0.9.20", "0.9.19"));
        QVERIFY(UpdateChecker::isNewerVersion("1.0.0", "0.9.19"));
        QVERIFY(!UpdateChecker::isNewerVersion("v0.9.19", "0.9.19"));
        QVERIFY(!UpdateChecker::isNewerVersion("v0.9.18", "0.9.19"));
        QVERIFY(!UpdateChecker::isNewerVersion("invalid", "0.9.19"));
        QVERIFY(UpdateChecker::isNewerVersion("0.9.22", "0.9.22-rc1"));
        QVERIFY(!UpdateChecker::isNewerVersion("0.9.22-rc1", "0.9.22"));

        QString ver, url, err;
        QVERIFY(UpdateChecker::parseLatestRelease(
            R"({"tag_name":"v0.10.0","html_url":"https://github.com/gbordiga/uplink/releases/tag/v0.10.0"})",
            &ver, &url, &err));
        QCOMPARE(ver, QString("0.10.0"));
        QCOMPARE(url, QString("https://github.com/gbordiga/uplink/releases/tag/v0.10.0"));

        // Non-HTTPS URLs fall back to the default GitHub releases URL.
        QVERIFY(UpdateChecker::parseLatestRelease(
            R"({"tag_name":"v0.10.1","html_url":"http://example.com/bad"})",
            &ver, &url, &err));
        QCOMPARE(url, UpdateChecker::defaultReleasesUrl());
        QVERIFY(!UpdateChecker::parseLatestRelease("not-json", &ver, &url, &err));

        // Local HTTP server test covering update_available, dismiss, up_to_date, and error.
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QByteArray responseBody = R"({"tag_name":"v0.9.20","html_url":"https://github.com/gbordiga/uplink/releases/tag/v0.9.20"})";
        QByteArray statusLine = "HTTP/1.1 200 OK\r\n";
        connect(&server, &QTcpServer::newConnection, &server, [&]() {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [sock, &responseBody, &statusLine]() {
                    sock->readAll();
                    sock->write(statusLine + "Content-Type: application/json\r\nContent-Length: "
                                + QByteArray::number(responseBody.size())
                                + "\r\nConnection: close\r\n\r\n" + responseBody);
                    sock->flush();
                    sock->disconnectFromHost();
                });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });

        const QUrl apiUrl(QStringLiteral("http://127.0.0.1:%1/releases/latest").arg(server.serverPort()));
        UpdateChecker checker(QStringLiteral("0.9.19"), apiUrl);
        QCOMPARE(checker.state(), QString("idle"));

        checker.checkNow();
        QTRY_COMPARE(checker.state(), QString("update_available"));
        QVERIFY(checker.updateAvailable());
        QCOMPARE(checker.latestVersion(), QString("0.9.20"));
        QVERIFY(!checker.dismissed());

        checker.dismiss();
        QVERIFY(checker.dismissed());

        // A newer release resets the dismissed flag.
        responseBody = R"({"tag_name":"v0.9.21","html_url":"https://github.com/gbordiga/uplink/releases/tag/v0.9.21"})";
        checker.checkNow();
        QTRY_COMPARE(checker.latestVersion(), QString("0.9.21"));
        QVERIFY(!checker.dismissed());

        // Matching version reports up_to_date.
        responseBody = R"({"tag_name":"v0.9.19","html_url":"https://github.com/gbordiga/uplink/releases/tag/v0.9.19"})";
        checker.checkNow();
        QTRY_COMPARE(checker.state(), QString("up_to_date"));
        QVERIFY(!checker.updateAvailable());

        // HTTP errors report error state without crashing.
        statusLine = "HTTP/1.1 500 Internal Server Error\r\n";
        responseBody = "{}";
        checker.checkNow();
        QTRY_COMPARE(checker.state(), QString("error"));
        QVERIFY(!checker.errorMessage().isEmpty());

        // Package asset parsing & in-app one-click download/checksum/launch flow.
        {
            const QByteArray pkgBytes("fake-zst-package-bytes");
            const QString pkgHex = QString::fromLatin1(
                QCryptographicHash::hash(pkgBytes, QCryptographicHash::Sha256).toHex());

            QTcpServer updateServer;
            QVERIFY(updateServer.listen(QHostAddress::LocalHost, 0));
            const QString dlUrl = QStringLiteral("http://127.0.0.1:%1/uplink-remote-0.9.25-1-x86_64.pkg.tar.zst")
                                      .arg(updateServer.serverPort());
            QByteArray digestField = QByteArray("sha256:") + pkgHex.toLatin1();
            connect(&updateServer, &QTcpServer::newConnection, &updateServer, [&]() {
                while (QTcpSocket *sock = updateServer.nextPendingConnection()) {
                    connect(sock, &QTcpSocket::readyRead, sock, [sock, &dlUrl, &digestField, &pkgBytes]() {
                        const QByteArray req = sock->readAll();
                        const bool isMeta = req.startsWith("GET /releases/latest");
                        const QByteArray body = isMeta
                            ? QStringLiteral(
                                  "{\"tag_name\":\"v0.9.25\",\"html_url\":\"https://github.com/gbordiga/uplink/releases/tag/v0.9.25\","
                                  "\"assets\":[{\"name\":\"uplink-remote-0.9.25-1-x86_64.pkg.tar.zst\",\"browser_download_url\":\"%1\",\"digest\":\"%2\"}]}")
                                  .arg(dlUrl, QString::fromLatin1(digestField))
                                  .toUtf8()
                            : pkgBytes;
                        sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: "
                                    + QByteArray::number(body.size())
                                    + "\r\nConnection: close\r\n\r\n" + body);
                        sock->flush();
                        sock->disconnectFromHost();
                    });
                    connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
                }
            });

            // Reject insecure non-HTTPS asset URLs when requireGitHubHost is true.
            UpdateChecker::PackageAsset parsedAsset;
            const QByteArray insecureJson(
                "{\"tag_name\":\"v0.9.25\",\"assets\":[{\"name\":\"uplink-remote-0.9.25-1-x86_64.pkg.tar.zst\","
                "\"browser_download_url\":\"http://github.com/gbordiga/uplink/releases/download/v0.9.25/uplink-remote-0.9.25-1-x86_64.pkg.tar.zst\"}]}");
            QVERIFY(UpdateChecker::parseLatestRelease(
                insecureJson, &ver, &url, &err, true, &parsedAsset, QStringLiteral("x86_64")));
            QVERIFY(parsedAsset.downloadUrl.isEmpty());

            // Valid asset + checksum launches terminal installer with positional args and keeps temp dir for cleanup trap.
            UpdateChecker updater(QStringLiteral("0.9.22"),
                                  QUrl(QStringLiteral("http://127.0.0.1:%1/releases/latest").arg(updateServer.serverPort())));
            QString launchedProgram;
            QStringList launchedArgs;
            updater.setInstallHooksForTesting(
                [](const QString &name) {
                    if (name == QStringLiteral("pacman") || name == QStringLiteral("omarchy-launch-tui"))
                        return QStringLiteral("/usr/bin/") + name;
                    return QString();
                },
                [&](const QString &program, const QStringList &args, QString *) {
                    launchedProgram = program;
                    launchedArgs = args;
                    return true;
                },
                QStringLiteral("x86_64"));

            updater.checkNow();
            QTRY_COMPARE(updater.state(), QString("update_available"));
#ifdef Q_OS_WIN
            QVERIFY(!updater.canInstallUpdate());
#else
            QVERIFY(updater.canInstallUpdate());
            QCOMPARE(updater.packageName(), QString("uplink-remote-0.9.25-1-x86_64.pkg.tar.zst"));

            // Bad checksum must fail, keep update_available, never launch installer, and remove temp dir.
            digestField = QByteArray("sha256:") + QByteArray(64, '0');
            updater.checkNow();
            QTRY_COMPARE(updater.state(), QString("update_available"));
            updater.installUpdate();
            QTRY_COMPARE(updater.state(), QString("update_available"));
            QVERIFY(launchedProgram.isEmpty());
            QVERIFY(!updater.errorMessage().isEmpty());

            // Good checksum downloads and launches updater.
            digestField = QByteArray("sha256:") + pkgHex.toLatin1();
            updater.checkNow();
            QTRY_COMPARE(updater.state(), QString("update_available"));
            updater.installUpdate();
            QTRY_COMPARE(updater.state(), QString("installing"));
            QCOMPARE(launchedProgram, QString("/usr/bin/omarchy-launch-tui"));
            QVERIFY(launchedArgs.contains(QStringLiteral("pacman") ) || launchedArgs.join(QLatin1Char(' ')).contains(QStringLiteral("pacman -U")));
            QVERIFY(launchedArgs.size() >= 2);
            const QString tempDirToRemove = launchedArgs.last();
            QVERIFY(QFileInfo::exists(launchedArgs.at(launchedArgs.size() - 2)));
            QDir(tempDirToRemove).removeRecursively();
#endif
        }
    }

    void tabCyclesWithinDialogsAndPopups() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        Translator translator(dir.path() + "/language");
        Backend backend(dir.filePath("connections.json"), nullptr, nullptr, &translator);
        backend.loadDemoData();
        OmarchyPluginManager omarchyPlugin(QStringLiteral(""), QStringLiteral(""), dir.filePath("plugins"));
        UpdateChecker updateChecker(QStringLiteral(UPLINK_VERSION), QUrl());

        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("omarchyPlugin", &omarchyPlugin);
        engine.rootContext()->setContextProperty("updateChecker", &updateChecker);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto isInside = [](QObject *ancestor, QQuickItem *node) {
            for (QQuickItem *cur = node; cur; cur = cur->parentItem()) {
                if (cur == ancestor)
                    return true;
            }
            return false;
        };

        // Tab and Shift+Tab wrap inside GroupDialog without escaping to Main.qml.
        auto *grpDlg = window->findChild<QObject *>("groupDialog");
        QVERIFY(grpDlg);
        QVERIFY(QMetaObject::invokeMethod(grpDlg, "openCreate", Q_ARG(QVariant, QVariant(QString())), Q_ARG(QVariant, QVariant(true))));
        QTRY_VERIFY(grpDlg->property("opened").toBool());
        auto *grpContent = grpDlg->property("contentItem").value<QObject *>();
        auto *grpFooter = grpDlg->property("footer").value<QObject *>();
        QVERIFY(grpContent && grpFooter);

        QList<QQuickItem *> visited;
        for (int i = 0; i < 12; ++i) {
            QTest::keyClick(window, Qt::Key_Tab);
            QQuickItem *cur = window->activeFocusItem();
            QVERIFY(cur);
            QVERIFY2(isInside(grpContent, cur) || isInside(grpFooter, cur),
                     qPrintable(QStringLiteral("Focus escaped GroupDialog to %1").arg(cur->objectName())));
            if (!visited.contains(cur))
                visited.append(cur);
        }
        QVERIFY(visited.size() >= 4);

        // Shift+Tab cycles backward and stays inside GroupDialog.
        QTest::keyClick(window, Qt::Key_Backtab);
        QQuickItem *back = window->activeFocusItem();
        QVERIFY(back && (isInside(grpContent, back) || isInside(grpFooter, back)));
        QMetaObject::invokeMethod(grpDlg, "close");
        QTRY_VERIFY(!grpDlg->property("visible").toBool());

        // ImportExportDialog choice cards are reachable with Tab and stay trapped.
        auto *imp = window->findChild<QObject *>("importExportPopup");
        QVERIFY(imp);
        QMetaObject::invokeMethod(imp, "openImport");
        QTRY_VERIFY(imp->property("opened").toBool());
        auto *impContent = imp->property("contentItem").value<QObject *>();
        QVERIFY(impContent);
        QSet<QQuickItem *> impVisited;
        for (int i = 0; i < 8; ++i) {
            QTest::keyClick(window, Qt::Key_Tab);
            QQuickItem *cur = window->activeFocusItem();
            QVERIFY(cur && isInside(impContent, cur));
            impVisited.insert(cur);
        }
        QVERIFY(impVisited.size() >= 3);
        QMetaObject::invokeMethod(imp, "close");
    }

    void toolTipFollowsThemeColors() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        // Start with a Windows-like light palette.
        QVERIFY(write(dir.path() + "/theme/colors.toml",
                      "mode = \"light\"\n"
                      "accent = \"#0067C0\"\n"
                      "background = \"#F3F3F3\"\n"
                      "lighter_background = \"#FFFFFF\"\n"
                      "foreground = \"#1A1A1A\"\n"));

        Theme theme(dir.path());
        Translator translator(dir.path() + "/language");
        Backend backend(dir.filePath("connections.json"), nullptr, nullptr, &translator);
        backend.loadDemoData();
        OmarchyPluginManager omarchyPlugin(QStringLiteral(""), QStringLiteral(""), dir.filePath("plugins"));
        UpdateChecker updateChecker(QStringLiteral(UPLINK_VERSION), QUrl());

        QQmlApplicationEngine engine;
        QStringList warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errs) {
            for (const QQmlError &err : errs)
                warnings << err.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("omarchyPlugin", &omarchyPlugin);
        engine.rootContext()->setContextProperty("updateChecker", &updateChecker);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *versionBtn = window->findChild<QQuickItem *>("versionCheckButton");
        auto *settingsBtn = window->findChild<QQuickItem *>("settingsButton");
        QVERIFY(versionBtn && settingsBtn);

        QQmlExpression tipExpr(qmlContext(versionBtn), versionBtn, QStringLiteral("ToolTip.toolTip"));
        QObject *tip = tipExpr.evaluate().value<QObject *>();
        QQmlExpression settingsTipExpr(qmlContext(settingsBtn), settingsBtn, QStringLiteral("ToolTip.toolTip"));
        QObject *settingsTip = settingsTipExpr.evaluate().value<QObject *>();
        QVERIFY(tip);
        QCOMPARE(settingsTip, tip);

        auto *bg = tip->property("background").value<QObject *>();
        auto *content = tip->property("contentItem").value<QObject *>();
        QVERIFY(bg && content);
        QCOMPARE(bg->objectName(), QStringLiteral("uplinkToolTipBg"));
        QCOMPARE(content->objectName(), QStringLiteral("uplinkToolTipText"));
        QCOMPARE(bg->property("color").value<QColor>(), QColor("#FFFFFF"));
        QCOMPARE(content->property("color").value<QColor>(), QColor("#1A1A1A"));

        // Switch live to a Windows-like dark palette and confirm tooltip updates immediately.
        QVERIFY(write(dir.path() + "/theme/colors.toml",
                      "mode = \"dark\"\n"
                      "accent = \"#60CDFF\"\n"
                      "background = \"#202020\"\n"
                      "lighter_background = \"#2C2C2C\"\n"
                      "foreground = \"#FFFFFF\"\n"));
        QTRY_COMPARE(theme.light(), false);
        QTRY_COMPARE(bg->property("color").value<QColor>(), QColor("#2C2C2C"));
        QTRY_COMPARE(content->property("color").value<QColor>(), QColor("#FFFFFF"));

        // Footer icon buttons must center their icon inside the hover/focus background.
        for (const char *name : {"settingsButton", "shortcutsButton"}) {
            auto *btn = window->findChild<QQuickItem *>(QLatin1String(name));
            QVERIFY(btn);
            auto *btnBg = btn->property("background").value<QQuickItem *>();
            auto *btnContent = btn->property("contentItem").value<QQuickItem *>();
            QVERIFY(btnBg && btnContent && !btnContent->childItems().isEmpty());
            auto *glyph = btnContent->childItems().first();
            const QPointF bgCenter = btnBg->mapToScene(QPointF(btnBg->width() / 2.0, btnBg->height() / 2.0));
            const QPointF glyphCenter = glyph->mapToScene(QPointF(glyph->width() / 2.0, glyph->height() / 2.0));
            QVERIFY2(qAbs(bgCenter.x() - glyphCenter.x()) < 0.5 && qAbs(bgCenter.y() - glyphCenter.y()) < 0.5,
                     qPrintable(QStringLiteral("%1 icon center (%2,%3) != bg center (%4,%5)")
                                    .arg(QLatin1String(name))
                                    .arg(glyphCenter.x()).arg(glyphCenter.y())
                                    .arg(bgCenter.x()).arg(bgCenter.y())));
        }

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void probeVisibleDoesNotRebuildViewOrJumpScroll() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        const int port = static_cast<int>(server.serverPort());

        QTemporaryDir dir;
        Theme theme(dir.path());
        Translator translator(dir.path() + "/language");
        Backend backend(dir.filePath("connections.json"), nullptr, nullptr, &translator);
        backend.setSortMode(QStringLiteral("group"));

        QString firstId;
        for (int i = 0; i < 50; ++i) {
            const QString id = backend.addConnection({
                {"name", QStringLiteral("host-%1").arg(i, 2, 10, QLatin1Char('0'))},
                {"protocol", "ssh"},
                {"host", "127.0.0.1"},
                {"port", port},
                {"group", "Batch"},
            });
            if (i == 0)
                firstId = id;
        }
        backend.setSelectedId(firstId);

        OmarchyPluginManager omarchyPlugin(QStringLiteral(""), QStringLiteral(""), dir.filePath("plugins"));
        UpdateChecker updateChecker(QStringLiteral(UPLINK_VERSION), QUrl());
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("omarchyPlugin", &omarchyPlugin);
        engine.rootContext()->setContextProperty("updateChecker", &updateChecker);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *listView = window->findChild<QQuickItem *>("connectionsList");
        QVERIFY(listView);
        QCoreApplication::processEvents();
        const double maxScroll = qMax(0.0, listView->property("contentHeight").toDouble() - listView->height());
        QVERIFY(maxScroll > 200.0);
        listView->setProperty("contentY", maxScroll);
        QCoreApplication::processEvents();
        const double scrollBefore = listView->property("contentY").toDouble();

        int connectionsResets = 0;
        QObject::connect(&backend, &Backend::connectionsChanged, this, [&]() {
            ++connectionsResets;
        });

        backend.probeVisible();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.probing(), 10000);

        QCOMPARE(connectionsResets, 0);
        QVERIFY2(qAbs(listView->property("contentY").toDouble() - scrollBefore) < 1.0,
                 qPrintable(QStringLiteral("Scroll jumped from %1 to %2")
                                .arg(scrollBefore)
                                .arg(listView->property("contentY").toDouble())));
        QCOMPARE(backend.probeStateFor(firstId), QStringLiteral("online"));
        QCOMPARE(backend.selectedConnection().value("probeState").toString(), QStringLiteral("online"));
        QCOMPARE(backend.sectionOnlineCount(QStringLiteral("group:Batch")), 50);
    }

    void discoveryFingerprintHelpers() {
        QVERIFY(isPrivateIpv4(QHostAddress("192.168.10.1")));
        QVERIFY(isPrivateIpv4(QHostAddress("10.0.0.1")));
        QVERIFY(isPrivateIpv4(QHostAddress("172.16.5.2")));
        QVERIFY(!isPrivateIpv4(QHostAddress("8.8.8.8")));

        const QList<LocalSubnet> localNets = listLocalSubnets();
        for (const LocalSubnet &s : localNets)
            QVERIFY(s.prefixLength < 32);

        const CidrRange r24 = parseCidr("192.168.10.42/24");
        QVERIFY(r24.valid);
        QCOMPARE(r24.normalizedCidr, QString("192.168.10.0/24"));
        QCOMPARE(r24.hostCount, 254);
        QCOMPARE(r24.hosts.first(), QString("192.168.10.1"));
        QCOMPARE(r24.hosts.last(), QString("192.168.10.254"));

        const CidrRange r32 = parseCidr("10.1.2.3");
        QVERIFY(r32.valid);
        QCOMPARE(r32.normalizedCidr, QString("10.1.2.3/32"));
        QCOMPARE(r32.hostCount, 1);

        QVERIFY(!parseCidr("192.168.1.0/99").valid);
        QVERIFY(!parseCidr("192.168.0.0/16").valid);
        QVERIFY(!parseCidr("not-an-ip").valid);

        QCOMPARE(parseCustomPorts("2222, 3390; 2222 abc 70000 5901"), (QList<int>{2222, 3390, 5901}));
        const QList<int> defPorts = discoveryPorts(false);
        QVERIFY(defPorts.contains(22));
        QVERIFY(defPorts.contains(3389));
        QVERIFY(defPorts.contains(5900));
        QVERIFY(defPorts.contains(443));
        QVERIFY(defPorts.contains(8006));
        QVERIFY(!defPorts.contains(9100));
        const QList<int> extPorts = discoveryPorts(true, {2222});
        QVERIFY(extPorts.contains(9100));
        QVERIFY(extPorts.contains(2222));

        QCOMPARE(normalizeMac("BC-24-11-AA-BB-CC"), QString("bc:24:11:aa:bb:cc"));
        QCOMPARE(lookupOuiVendor("bc:24:11:12:34:56"), QString("Proxmox VE"));
        QCOMPARE(lookupOuiVendor("00:11:32:aa:bb:cc"), QString("Synology"));
        QCOMPARE(lookupOuiVendor("00:00:00:00:00:01"), QString());

        const QByteArray http = "HTTP/1.1 200 OK\r\nServer: pve-api-daemon/3.0\r\n\r\n<html><head><title>Proxmox &amp; Lab</title></head></html>";
        QCOMPARE(extractHttpServerHeader(http), QString("pve-api-daemon/3.0"));
        QCOMPARE(extractHttpTitle(http), QString("Proxmox & Lab"));

        // HTTP response headers (Auth realm, Location, X-Powered-By, Set-Cookie names only).
        const QByteArray hdrResp =
            "HTTP/1.1 302 Found\r\n"
            "Location: /ui/\r\n"
            "WWW-Authenticate: Basic realm=\"MikroTik\"\r\n"
            "X-Powered-By: PHP/8.2\r\n"
            "Set-Cookie: PVEAuthCookie=supersecret; HttpOnly\r\n"
            "Set-Cookie: sid=12345; Path=/\r\n\r\n";
        QCOMPARE(extractHttpHeaderValue(hdrResp, "Location"), QString("/ui/"));
        QCOMPARE(extractHttpHeaderValue(hdrResp, "WWW-Authenticate"), QString("Basic realm=\"MikroTik\""));
        QCOMPARE(extractHttpHeaderValue(hdrResp, "X-Powered-By"), QString("PHP/8.2"));
        const QString cookieNames = extractHttpCookieNames(hdrResp);
        QCOMPARE(cookieNames, QString("PVEAuthCookie, sid"));
        QVERIFY(!cookieNames.contains("supersecret"));

        ServiceFingerprint hdrOnly;
        hdrOnly.port = 80;
        hdrOnly.protocol = "web";
        hdrOnly.cookieHint = "PVEAuthCookie";
        QCOMPARE(classifyDiscoveredHost("192.168.10.22", "", "", "", {hdrOnly}).deviceType, QString("hypervisor"));

        ServiceFingerprint locOnly;
        locOnly.port = 80;
        locOnly.protocol = "web";
        locOnly.redirectLocation = "/cgi-bin/luci/";
        QCOMPARE(classifyDiscoveredHost("192.168.10.23", "", "", "", {locOnly}).deviceType, QString("router"));

        ServiceFingerprint sshSvc;
        sshSvc.port = 22;
        sshSvc.protocol = "ssh";
        sshSvc.banner = "SSH-2.0-OpenSSH_9.6";
        ServiceFingerprint pveSvc;
        pveSvc.port = 8006;
        pveSvc.protocol = "web";
        pveSvc.useTls = true;
        pveSvc.tlsCn = "pve-lab-02.local";
        pveSvc.httpTitle = "Proxmox Virtual Environment";

        const ClassificationResult pve = classifyDiscoveredHost(
            "192.168.10.20", "pve-lab-02.lab.local", "bc:24:11:aa:bb:cc", "Proxmox VE", {sshSvc, pveSvc});
        QCOMPARE(pve.deviceType, QString("hypervisor"));
        QCOMPARE(pve.confidence, QString("high"));
        QCOMPARE(pve.suggestedName, QString("pve-lab-02"));
        QVERIFY(!pve.evidence.isEmpty());

        ServiceFingerprint rdpSvc;
        rdpSvc.port = 3389;
        rdpSvc.protocol = "rdp";
        const ClassificationResult winHost = classifyDiscoveredHost(
            "192.168.10.31", "", "", "", {rdpSvc});
        QCOMPARE(winHost.deviceType, QString("pc"));
        QCOMPARE(winHost.suggestedName, QString("192.168.10.31"));

        // Real-world signature refinements.
        ServiceFingerprint web5000;
        web5000.port = 5000;
        web5000.protocol = "web";
        web5000.httpTitle = "Nest Wifi";
        QCOMPARE(classifyDiscoveredHost("192.168.86.1", "_gateway", "", "", {web5000}).deviceType, QString("router"));

        ServiceFingerprint eapSvc;
        eapSvc.port = 443;
        eapSvc.protocol = "web";
        eapSvc.useTls = true;
        eapSvc.tlsCn = "omadaeap.net";
        QCOMPARE(classifyDiscoveredHost("192.168.1.52", "", "", "", {eapSvc}).deviceType, QString("ap"));

        ServiceFingerprint esxiSvc;
        esxiSvc.port = 443;
        esxiSvc.protocol = "web";
        esxiSvc.useTls = true;
        QCOMPARE(classifyDiscoveredHost("192.168.1.201", "esxi01-temp", "", "", {esxiSvc}).deviceType, QString("hypervisor"));

        ServiceFingerprint xccSvc;
        xccSvc.port = 443;
        xccSvc.protocol = "web";
        xccSvc.useTls = true;
        xccSvc.serverHeader = "XCC Web Server";
        QCOMPARE(classifyDiscoveredHost("192.168.1.200", "", "", "", {xccSvc}).deviceType, QString("hypervisor"));

        ServiceFingerprint upsSvc;
        upsSvc.port = 443;
        upsSvc.protocol = "web";
        upsSvc.useTls = true;
        upsSvc.tlsCn = "cs141";
        QCOMPARE(classifyDiscoveredHost("192.168.1.100", "", "", "", {upsSvc}).deviceType, QString("ups"));

        ServiceFingerprint ricohSvc;
        ricohSvc.port = 80;
        ricohSvc.protocol = "web";
        ricohSvc.httpTitle = "Web Image Monitor";
        QCOMPARE(classifyDiscoveredHost("192.168.1.243", "RNP583879BAA37F", "", "", {ricohSvc}).deviceType, QString("printer"));

        QCOMPARE(classifyDiscoveredHost("192.168.1.21", "srv-dc1", "", "", {rdpSvc}).deviceType, QString("server"));
        ServiceFingerprint redirSvc;
        redirSvc.port = 80;
        redirSvc.protocol = "web";
        redirSvc.httpTitle = "Moved Temporarily";
        QCOMPARE(classifyDiscoveredHost("192.168.1.239", "SW-LAB-IT", "", "", {redirSvc}).deviceType, QString("switch"));
        QCOMPARE(classifyDiscoveredHost("192.168.1.15", "", "", "", {redirSvc}).suggestedName, QString("192.168.1.15"));
    }

    void discoveryServiceScanIgnoreAndImport() {
        QTemporaryDir dir;
        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
        {
            Backend backend;
            const QString existingId = backend.addConnection({
                {"name", "existing-ssh"},
                {"protocol", "ssh"},
                {"host", "192.168.10.10"},
                {"port", 22},
                {"group", "Lab"},
            });
            QVERIFY(!existingId.isEmpty());

            auto *disc = qobject_cast<DiscoveryService *>(backend.discovery());
            QVERIFY(disc);

            disc->setArpReader([]() {
                return QHash<QString, QString>{
                    {"192.168.10.10", "bc:24:11:00:00:10"},
                    {"192.168.10.11", "00:11:32:00:00:11"},
                    {"192.168.10.12", "cc:2d:e0:00:00:12"},
                };
            });
            disc->setPtrLookup([](const QString &ip, std::function<void(const QString &)> cb) {
                if (ip == "192.168.10.10") cb("pve01.lab.local");
                else if (ip == "192.168.10.11") cb("nas01.lab.local");
                else cb({});
            });
            disc->setProbeRunner([](QObject *, const QString &ip, int port, int,
                                    std::function<void(bool, const ServiceFingerprint &)> done) -> QObject * {
                ServiceFingerprint fp;
                fp.port = port;
                fp.latencyMs = 5;
                if (ip == "192.168.10.10" && port == 22) {
                    fp.protocol = "ssh";
                    fp.banner = "SSH-2.0-OpenSSH_9.6";
                    done(true, fp);
                } else if (ip == "192.168.10.10" && port == 8006) {
                    fp.protocol = "web";
                    fp.useTls = true;
                    fp.tlsCn = "pve01";
                    done(true, fp);
                } else if (ip == "192.168.10.11" && port == 5001) {
                    fp.protocol = "web";
                    fp.useTls = true;
                    fp.httpTitle = "Synology DiskStation";
                    done(true, fp);
                } else if (ip == "192.168.10.12" && port == 22) {
                    fp.protocol = "ssh";
                    fp.banner = "SSH-2.0-ROSSSH";
                    done(true, fp);
                } else {
                    done(false, fp);
                }
                return nullptr;
            });

            QVERIFY(disc->startScan("192.168.10.8/29", false, ""));
            QVERIFY(!disc->scanning());
            QVERIFY(disc->scanCompleted());
            QCOMPARE(disc->foundCount(), 3);
            QCOMPARE(disc->newCount(), 2);
            QCOMPARE(disc->extraPortCount(), 1);
            QCOMPARE(disc->savedCount(), 0);
            QCOMPARE(disc->hiddenCount(), 0);

            // Hide MikroTik router by MAC and ensure it persists in state.json only.
            disc->setHostIgnored("192.168.10.12", "cc:2d:e0:00:00:12", true);
            QCOMPARE(disc->hiddenCount(), 1);
            QCOMPARE(disc->newCount(), 1);

            AppState state;
            QVERIFY(loadAppState(defaultStatePath(), &state));
            QVERIFY(state.discoverySettings.value(backend.activeWorkspaceId()).ignoredHosts.contains("cc:2d:e0:00:00:12"));

            // Import the extra port on 192.168.10.10 and the new NAS on 192.168.10.11.
            QVariantList toImport;
            bool sawMatchedGroup = false;
            for (const QVariant &v : disc->results()) {
                const QVariantMap row = v.toMap();
                if (row.value("ip").toString() == "192.168.10.10") {
                    QCOMPARE(row.value("matchedHostGroup").toString(), QString("Lab"));
                    sawMatchedGroup = true;
                }
                if (row.value("status") == "new" || row.value("status") == "extra_port") {
                    for (const QVariant &cand : row.value("importCandidates").toList())
                        toImport.append(cand);
                }
            }
            QVERIFY(sawMatchedGroup);
            QCOMPARE(toImport.size(), 2);
            QCOMPARE(backend.importDiscoveredHosts(toImport, "Lab"), 2);
            QCOMPARE(disc->savedCount(), 2);
            QCOMPARE(disc->extraPortCount(), 0);
            QCOMPARE(disc->newCount(), 0);

            // Importing the exact same entries again skips duplicates.
            QCOMPARE(backend.importDiscoveredHosts(toImport, "Lab"), 0);

            // Atomic undo removes the entire import batch.
            backend.undo();
            QCOMPARE(backend.totalCount(), 1);
            QCOMPARE(disc->extraPortCount(), 1);
            QCOMPARE(disc->newCount(), 1);

            // Enrich an already-saved host (rename bare IP, set deviceType, append notes without duplicates).
            const QString bareId = backend.addConnection({
                {"name", "192.168.10.10"},
                {"protocol", "web"},
                {"host", "https://192.168.10.10:8006"},
                {"group", "Lab"},
            });
            QVERIFY(!bareId.isEmpty());
            QVariantList enrichEntries;
            for (const QVariant &v : disc->results()) {
                const QVariantMap row = v.toMap();
                if (row.value("ip").toString() == "192.168.10.10") {
                    QVERIFY(row.value("canEnrich").toBool());
                    enrichEntries = row.value("enrichCandidates").toList();
                }
            }
            QCOMPARE(enrichEntries.size(), 2);
            QCOMPARE(backend.enrichDiscoveredHosts(enrichEntries), 2);
            backend.setSelectedId(bareId);
            const QVariantMap enrichedBare = backend.selectedConnection();
            QCOMPARE(enrichedBare.value("name").toString(), QString("pve01"));
            QCOMPARE(enrichedBare.value("deviceType").toString(), QString("hypervisor"));
            QVERIFY(enrichedBare.value("notes").toString().contains("Proxmox VE"));
            QVERIFY(enrichedBare.value("notes").toString().contains("bc:24:11:00:00:10"));
            // Re-running enrichment is idempotent.
            QCOMPARE(backend.enrichDiscoveredHosts(enrichEntries), 0);
            for (const QVariant &v : disc->results()) {
                const QVariantMap row = v.toMap();
                if (row.value("ip").toString() == "192.168.10.10")
                    QVERIFY(!row.value("canEnrich").toBool());
            }
            // Undo reverts enrichment atomically.
            backend.undo();
            backend.setSelectedId(bareId);
            QCOMPARE(backend.selectedConnection().value("name").toString(), QString("192.168.10.10"));
            QCOMPARE(backend.selectedConnection().value("deviceType").toString(), QString(""));
            QCOMPARE(backend.selectedConnection().value("notes").toString(), QString(""));

            // Saved hosts referenced by domain name match via reverse DNS (PTR) and forward DNS.
            backend.addConnection({
                {"name", "NAS Domain"},
                {"protocol", "web"},
                {"host", "https://nas01.lab.local:5001"},
                {"group", "Lab"},
            });
            backend.addConnection({
                {"name", "RTR Domain"},
                {"protocol", "ssh"},
                {"host", "rtr-edge.lab.local"},
                {"group", "Lab"},
            });
            disc->setForwardLookup([](const QString &host, std::function<void(const QStringList &)> cb) {
                if (host == "rtr-edge.lab.local")
                    cb({"192.168.10.12"});
                else
                    cb({});
            });
            disc->setHostIgnored("192.168.10.12", "cc:2d:e0:00:00:12", false);
            QVERIFY(disc->startScan("192.168.10.8/29", false, ""));
            QTRY_COMPARE(disc->savedCount(), 3);
            QCOMPARE(disc->newCount(), 0);
            QCOMPARE(disc->extraPortCount(), 0);

            // Per-entry group assignment imports mixed destinations atomically (single Undo).
            const QVariantList mixed{
                QVariantMap{{"ip", "192.168.10.40"}, {"name", "ap-01"}, {"protocol", "web"}, {"port", 443}, {"useTls", true}, {"deviceType", "ap"}, {"group", "Network / AP"}},
                QVariantMap{{"ip", "192.168.10.50"}, {"name", "prt-01"}, {"protocol", "web"}, {"port", 80}, {"useTls", false}, {"deviceType", "printer"}, {"group", "Office / Printers"}},
            };
            const int beforeCount = backend.totalCount();
            QCOMPARE(backend.importDiscoveredHosts(mixed, "Fallback"), 2);
            QCOMPARE(backend.totalCount(), beforeCount + 2);
            QHash<QString, QString> groupByName;
            for (const QVariant &v : backend.connections()) {
                const QVariantMap m = v.toMap();
                groupByName.insert(m.value("name").toString(), m.value("group").toString());
            }
            QCOMPARE(groupByName.value("ap-01"), QString("Network / AP"));
            QCOMPARE(groupByName.value("prt-01"), QString("Office / Printers"));
            backend.undo();
            QCOMPARE(backend.totalCount(), beforeCount);

            // HTTP/HTTPS deduplication: 80+443 -> only 443; 5000+5001 -> only 5001; 8006 stays distinct.
            disc->setProbeRunner([](QObject *, const QString &ip, int port, int,
                                    std::function<void(bool, const ServiceFingerprint &)> done) -> QObject * {
                ServiceFingerprint fp;
                fp.port = port;
                fp.latencyMs = 3;
                if (ip == "192.168.10.9" && (port == 80 || port == 443 || port == 8006)) {
                    fp.protocol = "web";
                    fp.useTls = (port != 80);
                    done(true, fp);
                } else if (ip == "192.168.10.13" && (port == 5000 || port == 5001)) {
                    fp.protocol = "web";
                    fp.useTls = (port == 5001);
                    done(true, fp);
                } else {
                    done(false, fp);
                }
                return nullptr;
            });
            QVERIFY(disc->startScan("192.168.10.8/29", false, ""));
            QVERIFY(!disc->scanning());
            QHash<QString, QList<int>> candPorts;
            for (const QVariant &v : disc->results()) {
                const QVariantMap r = v.toMap();
                QList<int> ports;
                for (const QVariant &c : r.value("importCandidates").toList())
                    ports.append(c.toMap().value("port").toInt());
                candPorts.insert(r.value("ip").toString(), ports);
                if (r.value("ip").toString() == "192.168.10.9")
                    QCOMPARE(r.value("primaryPort").toInt(), 443);
            }
            QCOMPARE(candPorts.value("192.168.10.9"), (QList<int>{443, 8006}));
            QCOMPARE(candPorts.value("192.168.10.13"), (QList<int>{5001}));

            // Existing HTTPS :443 host does not turn HTTP :80 into an extra port.
            backend.addConnection({{"name", "tls-only"}, {"protocol", "web"}, {"host", "https://192.168.10.9:443"}, {"group", "Lab"}});
            backend.addConnection({{"name", "pve-ui"}, {"protocol", "web"}, {"host", "https://192.168.10.9:8006"}, {"group", "Lab"}});
            QVERIFY(disc->startScan("192.168.10.8/29", false, ""));
            for (const QVariant &v : disc->results()) {
                const QVariantMap r = v.toMap();
                if (r.value("ip").toString() == "192.168.10.9") {
                    QCOMPARE(r.value("status").toString(), QString("saved"));
                    QVERIFY(r.value("importCandidates").toList().isEmpty());
                }
            }
        }
        if (oldXdg.isEmpty())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", oldXdg);
    }

    void discoverDialogOpensWithoutWarnings() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        Translator translator(dir.path() + "/language");
        Backend backend(dir.filePath("connections.json"), nullptr, nullptr, &translator);
        OmarchyPluginManager omarchyPlugin(QStringLiteral(""), QStringLiteral(""), dir.filePath("plugins"));
        UpdateChecker updateChecker(QStringLiteral(UPLINK_VERSION), QUrl());

        QStringList warnings;
        QQmlApplicationEngine engine;
        engine.connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &errs) {
            for (const QQmlError &e : errs)
                warnings << e.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("omarchyPlugin", &omarchyPlugin);
        engine.rootContext()->setContextProperty("updateChecker", &updateChecker);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *btn = window->findChild<QQuickItem *>("discoverButton");
        QVERIFY(btn);
        QMetaObject::invokeMethod(btn, "clicked");
        auto *dlg = window->findChild<QObject *>("discoverDialog");
        QVERIFY(dlg);
        QTRY_VERIFY_WITH_TIMEOUT(dlg->property("opened").toBool(), 2000);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void multiSelectBatchActionsAndHostScan() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("connections.json"));
        const QString h1 = backend.addConnection({{"name", "node-a"}, {"protocol", "ssh"}, {"host", "192.168.10.21"}, {"group", "A"}});
        const QString h2 = backend.addConnection({{"name", "node-b"}, {"protocol", "ssh"}, {"host", "192.168.10.22"}, {"group", "B"}});
        const QString h2Web = backend.addConnection({{"name", "node-b"}, {"protocol", "web"}, {"host", "https://192.168.10.22:8006"}, {"group", "B"}});

        // Batch move moves selected hosts atomically.
        QCOMPARE(backend.moveConnectionsToGroup({h1, h2}, "Prod"), 2);
        backend.setSelectedId(h1);
        QCOMPARE(backend.selectedConnection().value("group").toString(), QString("Prod"));
        backend.setSelectedId(h2);
        QCOMPARE(backend.selectedConnection().value("group").toString(), QString("Prod"));
        backend.setSelectedId(h2Web);
        QCOMPARE(backend.selectedConnection().value("group").toString(), QString("B"));
        backend.undo();
        backend.setSelectedId(h1);
        QCOMPARE(backend.selectedConnection().value("group").toString(), QString("A"));

        // Batch device type updates selected hosts atomically.
        QCOMPARE(backend.setConnectionsDeviceType({h1, h2}, "hypervisor"), 2);
        backend.setSelectedId(h1);
        QCOMPARE(backend.selectedConnection().value("deviceType").toString(), QString("hypervisor"));
        backend.setSelectedId(h2);
        QCOMPARE(backend.selectedConnection().value("deviceType").toString(), QString("hypervisor"));
        backend.setSelectedId(h2Web);
        QCOMPARE(backend.selectedConnection().value("deviceType").toString(), QString(""));
        backend.undo();
        backend.setSelectedId(h2Web);
        QCOMPARE(backend.selectedConnection().value("deviceType").toString(), QString(""));

        // probeHostsForIds deduplicates same-device targets.
        QCOMPARE(backend.probeHostsForIds({h1, h2, h2Web}), (QStringList{"192.168.10.21", "192.168.10.22"}));

        // DiscoveryService::startScanTargets scans only the requested host(s).
        auto *disc = qobject_cast<DiscoveryService *>(backend.discovery());
        QVERIFY(disc);
        disc->setProbeRunner([](QObject *, const QString &ip, int port, int,
                                std::function<void(bool, const ServiceFingerprint &)> done) -> QObject * {
            ServiceFingerprint fp;
            fp.port = port;
            fp.latencyMs = 2;
            if (ip == "192.168.10.21" && (port == 22 || port == 443)) {
                fp.protocol = (port == 22) ? "ssh" : "web";
                fp.useTls = (port == 443);
                done(true, fp);
            } else {
                done(false, fp);
            }
            return nullptr;
        });
        QVERIFY(disc->startScanTargets({"192.168.10.21"}, false));
        QVERIFY(!disc->scanning());
        QCOMPARE(disc->foundCount(), 1);
        QCOMPARE(disc->extraPortCount(), 1);

        // Batch delete removes selected hosts in one Undo step.
        QCOMPARE(backend.deleteConnections({h1, h2}), 2);
        QCOMPARE(backend.totalCount(), 1);
        backend.undo();
        QCOMPARE(backend.totalCount(), 3);
    }

};

QTEST_MAIN(UiTests)
#include "ui_tests.moc"
