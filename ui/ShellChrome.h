#pragma once

#include "navigation/NavigationManager.h"
#include "theme/ThemeManifest.h"
#include "tool/ToolDescriptor.h"

#include <QFrame>
#include <QList>
#include <QMap>
#include <QPointer>
#include <QString>
#include <QWidget>

class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QScrollArea;
class QShowEvent;
class QToolButton;
class QHBoxLayout;
class QVBoxLayout;
class ToolRegistry;

class RailDrawerBar : public QWidget {
    Q_OBJECT

public:
    RailDrawerBar(const ToolRegistry& tools, const NavigationManager& navigation, QWidget* parent = nullptr);

    void reloadNavigation(const ToolRegistry& tools, const NavigationManager& navigation);
    void setCurrentPage(const QString& pageId);
    void setDrawerExpanded(bool expanded);
    bool isDrawerExpanded() const;
    // Without a drawer only the icon rail remains; its icons open menus.
    void setDrawerAvailable(bool available);
    void retranslate();
    void refreshTheme();

signals:
    void pageSelected(const QString& pageId);
    void drawerToggled(bool expanded);

private:
    struct ToolItem {
        ToolDescriptor descriptor;
        int globalIndex = 0;
    };

    struct GroupEntry {
        NavigationGroup group;
        QList<ToolItem> tools;
    };

    void rebuildRailButtons();
    void rebuildDrawerItems();
    void selectGroup(const QString& groupId);
    void openGroupMenu(const QString& groupId);
    void updateSelectionVisuals();
    void updateDrawerTexts();

    QList<GroupEntry> m_groups;
    QMap<QString, QString> m_toolToGroup;
    QString m_activeGroupId;
    QString m_currentPageId = QStringLiteral("home");
    bool m_drawerExpanded = true;
    QPointer<QMenu> m_groupMenu;

    QFrame* m_rail = nullptr;
    QToolButton* m_homeBtn = nullptr;
    QScrollArea* m_railScroll = nullptr;
    QWidget* m_railGroupsHost = nullptr;
    QVBoxLayout* m_railGroupsLayout = nullptr;
    QMap<QString, QToolButton*> m_groupButtons;
    QToolButton* m_drawerToggleBtn = nullptr;
    QToolButton* m_settingsBtn = nullptr;
    QFrame* m_railFooter = nullptr;

    QFrame* m_drawer = nullptr;
    QLabel* m_drawerTitle = nullptr;
    QLabel* m_drawerCount = nullptr;
    QScrollArea* m_drawerScroll = nullptr;
    QWidget* m_drawerItemsHost = nullptr;
    QVBoxLayout* m_drawerItemsLayout = nullptr;
    QMap<QString, QPushButton*> m_toolButtons;
};

class WorkbenchSidebar : public QFrame {
    Q_OBJECT

public:
    WorkbenchSidebar(const ToolRegistry& tools, const NavigationManager& navigation, QWidget* parent = nullptr);

    void reloadNavigation(const ToolRegistry& tools, const NavigationManager& navigation);
    void setCurrentPage(const QString& pageId);
    void retranslate();
    void refreshTheme();

signals:
    void pageSelected(const QString& pageId);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct GroupEntry {
        NavigationGroup group;
        QList<ToolDescriptor> tools;
    };

    void rebuildList();
    void applyFilter();
    void updateSelectionVisuals();

    QList<GroupEntry> m_groups;
    QString m_currentPageId = QStringLiteral("home");
    QString m_openGroupId;

    QLineEdit* m_filterEdit = nullptr;
    QPushButton* m_homeBtn = nullptr;
    QScrollArea* m_scroll = nullptr;
    QWidget* m_listHost = nullptr;
    QVBoxLayout* m_listLayout = nullptr;
    QMap<QString, QPushButton*> m_groupHeaders;
    QMap<QString, QPushButton*> m_toolButtons;
    QMap<QString, QString> m_toolGroupMap;
    QMap<QString, QString> m_toolSearchKeys;
    QLabel* m_emptyLabel = nullptr;
    QPushButton* m_settingsBtn = nullptr;
    QFrame* m_footer = nullptr;
};

class TopNavBar : public QFrame {
    Q_OBJECT

public:
    TopNavBar(const ToolRegistry& tools, const NavigationManager& navigation, QWidget* parent = nullptr);

    void reloadNavigation(const ToolRegistry& tools, const NavigationManager& navigation);
    void setCurrentPage(const QString& pageId);
    void retranslate();
    void refreshTheme();

signals:
    void pageSelected(const QString& pageId);
    void commandPaletteRequested();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    struct GroupEntry {
        NavigationGroup group;
        QList<ToolDescriptor> tools;
    };

    void rebuildGroupButtons();
    void openGroupMenu(const QString& groupId, QWidget* anchor);
    void openOverflowMenu();
    void updateResponsiveOverflow();
    void updateSelectionVisuals();

    QList<GroupEntry> m_groups;
    QMap<QString, QString> m_toolToGroup;
    QString m_currentPageId = QStringLiteral("home");
    QString m_activeGroupId;

    QPushButton* m_homeBtn = nullptr;
    QWidget* m_tabsHost = nullptr;
    QHBoxLayout* m_tabsLayout = nullptr;
    QList<QPushButton*> m_groupButtons;
    QList<QString> m_overflowGroupIds;
    QToolButton* m_moreBtn = nullptr;
    QPushButton* m_cmdBtn = nullptr;
    QToolButton* m_settingsBtn = nullptr;
    QPointer<QMenu> m_activeMenu;
};

class ShellStatusBar : public QFrame {
    Q_OBJECT

public:
    explicit ShellStatusBar(QWidget* parent = nullptr);

    void setContext(const QString& pageTitle, int toolCount);
    void retranslate();
    void refreshTheme();

private:
    QString m_pageTitle;
    int m_toolCount = 0;
    QLabel* m_routeLabel = nullptr;
    QLabel* m_toolsLabel = nullptr;
};

class ShellTopBar : public QFrame {
    Q_OBJECT

public:
    explicit ShellTopBar(QWidget* parent = nullptr);

    void setShellMode(const QString& shell, const theme::ThemeManifest& manifest, const QString& activeAccentId);
    void setBreadcrumb(const QString& pageId, const QString& groupTitle, const QString& pageTitle);
    void retranslate();
    void refreshTheme();

signals:
    void homeRequested();
    void commandPaletteRequested();
    void accentSelected(const QString& accentId);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void rebuildAccentDots();
    void updateBreadcrumbVisuals();

    QString m_shell = QStringLiteral("classic");
    theme::ThemeManifest m_manifest;
    QString m_activeAccentId;
    QString m_pageId = QStringLiteral("home");
    QString m_groupTitle;
    QString m_pageTitle;

    QToolButton* m_crumbHomeBtn = nullptr;
    QLabel* m_crumbSep1 = nullptr;
    QLabel* m_crumbGroupLabel = nullptr;
    QLabel* m_crumbSep2 = nullptr;
    QLabel* m_crumbPageLabel = nullptr;

    QWidget* m_accentContainer = nullptr;
    QHBoxLayout* m_accentLayout = nullptr;
    QList<QToolButton*> m_accentButtons;
    QPushButton* m_cmdBtn = nullptr;
};
