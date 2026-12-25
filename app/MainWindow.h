#pragma once
#include "navigation/NavigationManager.h"
#include <ElaWindow.h>
#include <QMap>
class AppSettings;
class CommandPalette;
class ElaToolButton;
class ToolRegistry;
class HomePage;
class LazyToolPage;
class RailDrawerBar;
class SettingsPage;
class ShellStatusBar;
class ShellTopBar;
class TopNavBar;
class WorkbenchSidebar;
namespace theme { class ThemeManager; }
class MainWindow : public ElaWindow
{
    Q_OBJECT
public:
    MainWindow(AppSettings& settings, const ToolRegistry& tools, const NavigationManager& navigation,
               QWidget* parent = nullptr, theme::ThemeManager* themeManager = nullptr);
    QString pageKey(const QString& id) const;
    QString groupKey(const QString& id) const;
    void openCommandPalette();
protected:
    void showEvent(QShowEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
private:
    QString populateNavigationGroups();
    void rebuildNavigationTree();
    void applyActiveThemeLayout();
    void updateResponsiveShellLayout();
    void updateSidebarToggleState();
    bool sidebarExpanded() const;
    void rememberSidebar(bool expanded);
    void showOnlyGroup(const QString& groupId);
    void keepOneGroupOpen();
    void syncChromeCurrentPage(const QString& pageId);
    void navigateToPageId(const QString& pageId);
    void retranslate();
    void reveal();
    bool mayClose();  // asks the user if something would be lost
    AppSettings& m_settings;
    const ToolRegistry& m_tools;
    NavigationManager m_defaultNavigation;
    NavigationManager m_navigation;
    theme::ThemeManager* m_themeManager = nullptr;
    QMap<QString, QString> m_pageKeys;
    QMap<QString, QString> m_groupKeys;
    QMap<QString, QString> m_groupNames;
    QMap<QString, QString> m_toolNames;
    QMap<QString, QString> m_toolGroupIds;
    QMap<QString, LazyToolPage*> m_toolPages;
    HomePage* m_homePage = nullptr;
    SettingsPage* m_settingsPage = nullptr;
    CommandPalette* m_commandPalette = nullptr;
    ElaToolButton* m_sidebarToggle = nullptr;
    RailDrawerBar* m_railDrawer = nullptr;
    WorkbenchSidebar* m_workbenchSidebar = nullptr;
    QWidget* m_topChromeHost = nullptr;
    ShellTopBar* m_shellTopBar = nullptr;
    TopNavBar* m_topNavBar = nullptr;
    ShellStatusBar* m_shellStatusBar = nullptr;
    QString m_activeShell = QStringLiteral("classic");
    QString m_lastAppliedHomeLayout;
    int m_activeInsetRadius = 0;
    bool m_rebuildingNav = false;
    // The user's choice for a wide window, per kind of sidebar.
    bool m_navigationExpanded = true;
    bool m_workbenchSidebarVisible = true;
    bool m_railDrawerUserExpanded = true;
    // A narrow window starts with icons only; opening the sidebar there is not remembered.
    bool m_narrow = false;
    bool m_narrowExpanded = false;
    bool m_navigationReady = false;
    bool m_shownBefore = false;
    bool m_awaitingFirstPaint = false;
    bool m_askingToClose = false;
    bool m_closing = false;  // Ela closes the window handle after the window: ask once
    QString m_openGroupId;
};
