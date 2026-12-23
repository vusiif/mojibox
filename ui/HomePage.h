#pragma once

#include "HomeToolCard.h"
#include "navigation/NavigationManager.h"

#include <QList>
#include <QSet>
#include <QString>
#include <QWidget>
#include <memory>

class AppSettings;
class ElaFlowLayout;
class ElaLineEdit;
class ElaPushButton;
class ElaScrollArea;
class HomeHeaderChrome;
class QAction;
class QFrame;
class QGridLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;
class ToolRegistry;

class HomePage : public QWidget {
    Q_OBJECT

public:
    HomePage(AppSettings& settings, const ToolRegistry& tools, const NavigationManager& navigationConfig, QWidget* parent = nullptr);
    ~HomePage() override;
    void reloadNavigation(const ToolRegistry& tools, const NavigationManager& navigationConfig);
    void setLayoutMode(const QString& mode);
    QString layoutMode() const;
    // Category buttons repeat what a sidebar already offers, so only shells without one show them.
    void setCategoryButtonsShown(bool shown);

signals:
    void toolSelected(const QString& toolId);
    void openThemeStudioRequested();

protected:
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct SectionData {
        NavigationGroup group;
        QList<HomeToolEntry> tools;
    };

    struct CatalogSection {
        QWidget* box = nullptr;
        QLabel* heading = nullptr;
        QFrame* rule = nullptr;
        QGridLayout* grid = nullptr;
        QList<HomeToolCard*> cards;
        QList<HomeToolCard*> lastVisible;
        int lastColumns = 0;
    };

    int columnCountForWidth(int width) const;
    void updateResponsiveLayout();
    void updateContentMarginsForMode();
    HomeToolCard* createCard(const HomeToolEntry& entry, bool pinned, const QString& objectNamePrefix, QWidget* parent);
    void syncQuickAccessGrid(QGridLayout* grid, QList<HomeToolCard*>& pool,
                             const QList<HomeToolEntry>& entries, const QString& prefix,
                             const QSet<QString>& pinnedSet);
    void initCatalogSections();
    void rebuildQuickAccess();
    void rebuildQuickAccess(const QStringList& pinnedIds, const QSet<QString>& pinnedSet);
    void rebuildCatalog();
    void rebuildCategoryPills();
    void updateCategoryPillSelection();
    void updateViewMenu();
    void updateCategoryButtons();
    void refreshThemeStyles();
    void retranslate();

    AppSettings& m_settings;
    QList<SectionData> m_sections;
    QList<HomeToolEntry> m_allTools;
    QString m_selectedCategory = QStringLiteral("all");
    QString m_layoutMode = QStringLiteral("cards");
    QString m_firstVisibleToolId;
    int m_columns = 2;
    bool m_categoryButtonsShown = false;

    std::unique_ptr<QWidget> m_cardPool;
    QList<CatalogSection> m_catalogSections;
    QList<HomeToolCard*> m_catalogCards;
    QList<HomeToolCard*> m_pinnedCards;
    QList<HomeToolCard*> m_recentCards;

    ElaScrollArea* m_scroll = nullptr;
    QWidget* m_content = nullptr;
    QVBoxLayout* m_contentLayout = nullptr;
    HomeHeaderChrome* m_headerChrome = nullptr;

    ElaLineEdit* m_searchEdit = nullptr;
    QPushButton* m_viewButton = nullptr;
    QList<QAction*> m_viewActions;
    QWidget* m_pillContainer = nullptr;
    ElaFlowLayout* m_pillLayout = nullptr;
    QList<ElaPushButton*> m_categoryButtons;

    QWidget* m_pinnedSection = nullptr;
    QLabel* m_pinnedHeading = nullptr;
    QGridLayout* m_pinnedGrid = nullptr;

    QWidget* m_recentSection = nullptr;
    QLabel* m_recentHeading = nullptr;
    QGridLayout* m_recentGrid = nullptr;

    QWidget* m_catalogWidget = nullptr;
    QVBoxLayout* m_catalogLayout = nullptr;

    QWidget* m_emptyWidget = nullptr;
    QLabel* m_emptyLabel = nullptr;
    ElaPushButton* m_clearFiltersBtn = nullptr;
};
