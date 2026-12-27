#include "TestUi.h"
#include "HomePage.h"
#include "MainWindow.h"
#include "ShellChrome.h"
#include "UiTheme.h"
#include "Base64Page.h"
#include "navigation/NavigationManager.h"
#include "services/AppSettings.h"
#include "theme/ThemeManager.h"
#include "tool/ToolRegistry.h"
#include <ElaAppBar.h>
#include <ElaNavigationBar.h>
#include <ElaToolButton.h>
#include <QApplication>
#include <QDialog>
#include <QLabel>
#include <QTimer>
#include <QMenu>
#include <QPushButton>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

namespace {
class LosingPage : public Base64Page {
public:
    using Base64Page::Base64Page;
    QList<Unfinished> unfinished() const override { return {{"Something is not saved."}}; }
};
// Six tools, two in each of three categories: a1, a2, b1, b2, c1, c2.
void addTools(ToolRegistry& tools, NavigationManager& navigation)
{
    int order = 0;
    for (const QString group : {"a", "b", "c"}) {
        QVERIFY(navigation.addGroup({.id = group, .name = "Group " + group, .order = ++order}));
        for (const QString number : {"1", "2"}) {
            ToolDescriptor tool;
            tool.id = group + number;
            tool.name = "Tool " + tool.id;
            tool.description = "Does something with a rather long explanation that never fits on one line of a small card.";
            tool.factory = [](QWidget* parent) { return new Base64Page(parent); };
            QVERIFY(tools.registerTool(tool));
            QVERIFY(navigation.addItem({.toolId = tool.id, .groupId = group, .order = ++order}));
        }
    }
}
}

void TestUi::hiddenPagesAndCompactMenus()
{
    QTemporaryDir dir;
    AppSettings settings(dir.filePath("hidden.ini"));
    QVERIFY(settings.setLocale("en"));
    settings.setLastPage("a1");
    ToolRegistry tools;
    NavigationManager navigation;
    addTools(tools, navigation);
    ToolDescriptor losing;
    losing.id = "a3";
    losing.name = "Losing Tool";
    losing.description = "Text";
    losing.factory = [](QWidget* parent) { return new LosingPage(parent); };
    QVERIFY(tools.registerTool(losing));
    QVERIFY(navigation.addItem({.toolId = losing.id, .groupId = "a", .order = 99}));
    const bool quits = QApplication::quitOnLastWindowClosed();
    QApplication::setQuitOnLastWindowClosed(false);
    const auto restore = qScopeGuard([quits] { QApplication::setQuitOnLastWindowClosed(quits); });

    MainWindow window(settings, tools, navigation);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1000, 700);
    window.show();
    window.navigation(window.pageKey("a3"));
    QTRY_COMPARE(window.findChildren<Base64Page*>().size(), 2);
    window.navigation(window.pageKey("a1"));

    // The menus of the narrow sidebar follow a rebuilt navigation.
    const auto entries = [&window](const QString& text) {
        QList<QAction*> found;
        for (auto* menu : window.findChild<ElaNavigationBar*>()->findChildren<QMenu*>())
            for (auto* action : menu->actions()) if (action->text() == text) found << action;
        return found;
    };
    QCOMPARE(entries("Losing Tool").size(), 1);
    auto changed = navigation;
    QVERIFY(changed.setItemVisible("a3", false));
    for (int i = 0; i < 3; ++i) {
        QVERIFY(settings.clearNavigationConfig());
        QVERIFY(settings.setNavigationConfigJson(changed.toJson()));
    }
    QTRY_VERIFY(window.pageKey("a3").isEmpty());
    QTRY_COMPARE(entries("Losing Tool").size(), 0);
    QTRY_COMPARE(entries("Tool a2").size(), 1);
    entries("Tool a2").first()->trigger();
    QTRY_COMPARE(window.getCurrentNavigationPageKey(), window.pageKey("a2"));

    // Rebuilt while the sidebar is narrow, the groups that were open before are gone when it grows.
    window.expandNavigationNode(window.groupKey("b"));
    window.resize(640, 480);
    QTRY_COMPARE(window.findChild<ElaNavigationBar*>()->getDisplayMode(), ElaNavigationType::Compact);
    QVERIFY(settings.clearNavigationConfig());
    QVERIFY(settings.setNavigationConfigJson(changed.toJson()));
    QTest::qWait(300);
    window.resize(1000, 700);
    QTRY_COMPARE(window.findChild<ElaNavigationBar*>()->getDisplayMode(), ElaNavigationType::Maximal);
    QTest::qWait(300);

    // A page that was taken out of the navigation is still named when closing would lose its work.
    QString asked;
    QTimer watch;
    watch.setInterval(20);
    connect(&watch, &QTimer::timeout, &watch, [&] {
        auto* dialog = window.findChild<QDialog*>("closeDialog");
        if (!dialog || !dialog->isVisible()) return;
        asked = dialog->findChild<QLabel*>("closeDialogLosses")->text();
        dialog->reject();
    });
    watch.start();
    window.close();
    QVERIFY(window.isVisible());
    QVERIFY2(asked.contains("Losing Tool") && asked.contains("hidden"), qPrintable(asked));
}

void TestUi::sidebarFollowsPageAndWidth()
{
    QTemporaryDir dir;
    AppSettings settings(dir.filePath("sidebar.ini"));
    QVERIFY(settings.setLocale("en"));
    settings.setLastPage("a1");
    theme::ThemeManager themes(settings.themesDirectory());
    ui::initializeTheme(&themes, &themes);
    const auto cleanup = qScopeGuard([] { ui::initializeTheme(qApp, nullptr); });
    ToolRegistry tools;
    NavigationManager navigation;
    addTools(tools, navigation);

    MainWindow window(settings, tools, navigation, nullptr, &themes);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1000, 700);
    window.show();
    const auto open = [&window] {
        QStringList groups;
        for (const QString id : {"a", "b", "c"}) if (window.getNavigationNodeIsExpanded(window.groupKey(id))) groups << id;
        return groups;
    };
    QTRY_COMPARE(open(), QStringList{"a"});
    QTest::qWait(500);  // a new window still settles its sidebar, which opens the current group again

    // Opening a page or a category closes the one that was open; Home leaves it alone.
    window.navigation(window.pageKey("b2"));
    QTRY_COMPARE(open(), QStringList{"b"});
    window.expandNavigationNode(window.groupKey("c"));
    QTRY_COMPARE(open(), QStringList{"c"});
    window.navigation(window.pageKey("home"));
    QTest::qWait(50);
    QCOMPARE(open(), QStringList{"c"});

    // A narrow window shows icons, opens on request, and forgets that when it grows again.
    auto* bar = window.findChild<ElaNavigationBar*>();
    auto* toggle = window.findChild<ElaAppBar*>()->findChild<ElaToolButton*>("sidebarToggle");
    window.resize(640, 480);
    QTRY_COMPARE(bar->getDisplayMode(), ElaNavigationType::Compact);
    QVERIFY(!QApplication::activePopupWidget());
    toggle->click();
    QTRY_COMPARE(bar->getDisplayMode(), ElaNavigationType::Maximal);
    window.resize(660, 480);
    QCoreApplication::processEvents();
    QCOMPARE(bar->getDisplayMode(), ElaNavigationType::Maximal);
    toggle->click();
    window.resize(1000, 700);
    QTRY_COMPARE(bar->getDisplayMode(), ElaNavigationType::Maximal);
    QVERIFY(settings.navigationExpanded());
    QTRY_VERIFY(open().size() <= 1);

    // The other shells do the same with their own sidebars.
    auto* rail = window.findChild<RailDrawerBar*>();
    auto* sidebar = window.findChild<WorkbenchSidebar*>();
    QVERIFY(themes.setActiveTheme("obsidian-workbench", {}));
    QCoreApplication::processEvents();
    QVERIFY(sidebar->isVisibleTo(&window) && !rail->isVisibleTo(&window));
    window.navigation(window.pageKey("a2"));
    QCoreApplication::processEvents();
    auto* a1 = sidebar->findChild<QPushButton*>("workbenchBtn_a1");
    auto* b1 = sidebar->findChild<QPushButton*>("workbenchBtn_b1");
    QVERIFY(a1->isVisibleTo(sidebar) && !b1->isVisibleTo(sidebar));
    sidebar->findChild<QPushButton*>("workbenchGroup_b")->click();
    QVERIFY(!a1->isVisibleTo(sidebar) && b1->isVisibleTo(sidebar));

    window.resize(640, 480);
    QCoreApplication::processEvents();
    QVERIFY(!sidebar->isVisibleTo(&window) && rail->isVisibleTo(&window));
    QCOMPARE(rail->width(), 56);
    rail->findChild<QToolButton*>("railBtn_c")->click();
    auto* menu = rail->findChild<QMenu*>("railGroupMenu");
    QVERIFY(menu);
    QCOMPARE(menu->actions().size(), 2);
    menu->actions().constLast()->trigger();
    menu->close();
    QTRY_COMPARE(window.getCurrentNavigationPageKey(), window.pageKey("c2"));
    window.close();
    QVERIFY(settings.workbenchSidebarVisible());
    QVERIFY(settings.navigationExpanded());
}

void TestUi::homeShowsShortLists()
{
    QTemporaryDir dir;
    AppSettings settings(dir.filePath("home-lists.ini"));
    QVERIFY(settings.setLocale("en"));
    ToolRegistry tools;
    NavigationManager navigation;
    addTools(tools, navigation);
    for (const auto* id : {"c2", "c1", "b2", "b1", "a2", "a1"}) settings.recordRecentTool(id);

    HomePage home(settings, tools, navigation);
    home.setAttribute(Qt::WA_DontShowOnScreen);
    home.resize(760, 640);
    home.show();
    QCoreApplication::processEvents();
    const auto cards = [&home](const QString& prefix) {
        QStringList ids;
        for (const auto* card : home.findChildren<HomeToolCard*>())
            if (card->objectName().startsWith(prefix) && card->isVisibleTo(&home)) ids << card->toolId();
        ids.sort();
        return ids;
    };
    QCOMPARE(cards("homeRecentCard_"), (QStringList{"a1", "a2", "b1", "b2"}));
    // A pinned tool is not repeated among the recent ones; the next one takes its place.
    settings.toggleToolPinned("a1");
    QCoreApplication::processEvents();
    QCOMPARE(cards("homePinnedCard_"), QStringList{"a1"});
    QCOMPARE(cards("homeRecentCard_"), (QStringList{"a2", "b1", "b2", "c1"}));

    // Rebuilding while the window is frozen must not leave the list unpainted.
    home.setUpdatesEnabled(false);
    home.setLayoutMode("cards");
    home.setLayoutMode("list");
    home.setUpdatesEnabled(true);
    for (const auto* card : home.findChildren<HomeToolCard*>())
        if (card->isVisibleTo(&home)) QVERIFY2(card->updatesEnabled(), qPrintable(card->objectName()));

    // Every view keeps a card to two lines at most and shortens what does not fit.
    for (const QString mode : {"list", "cards", "workbench", "chapters", "matrix", "bento"}) {
        home.setLayoutMode(mode);
        QCoreApplication::processEvents();
        for (const auto* card : home.findChildren<HomeToolCard*>()) {
            if (!card->isVisibleTo(&home)) continue;
            const int limit = mode == "list" || !card->objectName().startsWith("homeCard_") ? 40 : 76;
            QVERIFY2(card->height() <= limit, qPrintable(QString("%1 %2: %3").arg(mode, card->objectName()).arg(card->height())));
            for (const auto* label : card->findChildren<QLabel*>())
                if (label->isVisibleTo(&home) && !label->text().isEmpty())
                    QVERIFY2(label->fontMetrics().horizontalAdvance(label->text()) <= label->contentsRect().width() + 1,
                             qPrintable(mode + ": " + label->text()));
            QVERIFY(card->toolTip().contains("rather long explanation"));
        }
    }
}
