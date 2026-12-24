#include "HomePage.h"

#include "HomeHeaderChrome.h"
#include "ToolFrame.h"
#include "UiTheme.h"
#include "services/AppSettings.h"
#include "theme/ThemeColorMath.h"
#include "tool/ToolRegistry.h"

#include <ElaFlowLayout.h>
#include <ElaIcon.h>
#include <ElaLineEdit.h>
#include <ElaPushButton.h>
#include <ElaScrollArea.h>

#include <QActionGroup>
#include <QCoreApplication>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace {

constexpr int kCompactBreakpoint = 760;
constexpr int kRecentShown = 4;

// Pinned and recent tools are always one-line cards; the view applies to the catalogue.
const QString kQuickMode = QStringLiteral("list");

int quickColumns(const int width) { return width >= 720 ? 4 : width >= 540 ? 3 : 2; }
int gridSpacing(const QString& mode) { return mode == QLatin1String("list") ? 6 : mode == QLatin1String("chapters") || mode == QLatin1String("bento") ? 10 : 8; }

QString translatedGroup(const QString& name)
{
    return QCoreApplication::translate("Navigation", name.toUtf8().constData());
}

QString translatedToolName(const QString& name)
{
    return QCoreApplication::translate("Tools", name.toUtf8().constData());
}

QString translatedToolDescription(const QString& description)
{
    return description.isEmpty()
        ? QString()
        : QCoreApplication::translate("ToolDescriptions", description.toUtf8().constData());
}

}  // namespace

HomePage::HomePage(AppSettings& settings, const ToolRegistry& tools,
                   const NavigationManager& navigationConfig, QWidget* parent)
    : QWidget(parent), m_settings(settings), m_cardPool(std::make_unique<QWidget>())
{
    setObjectName(QStringLiteral("homePage"));

    int globalIdx = 1;
    for (const auto& section : navigationConfig.sections(tools)) {
        SectionData data;
        data.group = section.group;
        for (const auto& item : section.items) {
            if (!item.visible) continue;
            const auto tool = tools.findTool(item.toolId);
            if (!tool) continue;
            HomeToolEntry entry{
                .descriptor = *tool,
                .groupId = section.group.id,
                .groupName = section.group.name,
                .globalIndex = globalIdx++
            };
            data.tools.append(entry);
            m_allTools.append(entry);
        }
        if (!data.tools.isEmpty()) m_sections.append(std::move(data));
    }

    auto [scroll, content, layout] = ui::makeToolPageScroll(this, {28, 24, 28, 28}, 16);
    m_scroll = scroll;
    m_content = content;
    m_contentLayout = layout;
    m_content->setMinimumWidth(0);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->installEventFilter(this);

    m_headerChrome = new HomeHeaderChrome(m_content);
    m_headerChrome->hide();
    connect(m_headerChrome, &HomeHeaderChrome::openThemeStudioRequested,
            this, &HomePage::openThemeStudioRequested);
    layout->addWidget(m_headerChrome);

    auto* searchRow = new QHBoxLayout;
    searchRow->setSpacing(8);
    m_searchEdit = new ElaLineEdit(m_content);
    m_searchEdit->setObjectName(QStringLiteral("homeSearchEdit"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setMinimumWidth(0);
    m_searchEdit->setFixedHeight(36);
    m_searchEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    searchRow->addWidget(m_searchEdit, 1);

    m_viewButton = ui::flatButton(m_content, "homeViewButton", ElaIconType::Grid2, ui::FlatKind::Outline);
    m_viewButton->setFixedHeight(32);
    auto* viewMenu = ui::themedMenu(m_viewButton);
    auto* viewGroup = new QActionGroup(viewMenu);
    for (const auto& [mode, name] : {std::pair{"list", "homeViewList"}, {"cards", "homeViewCards"},
                                     {"workbench", "homeViewWorkbench"}, {"chapters", "homeViewChapters"},
                                     {"matrix", "homeViewMatrix"}, {"bento", "homeViewBento"}}) {
        auto* action = viewMenu->addAction(QString());
        action->setObjectName(QLatin1String(name));
        action->setData(QString::fromLatin1(mode));
        action->setCheckable(true);
        viewGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, action] { setLayoutMode(action->data().toString()); });
        m_viewActions.append(action);
    }
    m_viewButton->setMenu(viewMenu);
    searchRow->addWidget(m_viewButton);
    layout->addLayout(searchRow);

    m_pillContainer = new QWidget(m_content);
    m_pillLayout = new ElaFlowLayout(m_pillContainer, 0, 8, 8);
    m_pillLayout->setContentsMargins(0, 0, 0, 0);
    m_pillContainer->hide();
    layout->addWidget(m_pillContainer);

    m_pinnedSection = new QWidget(m_content);
    auto* pinnedLayout = new QVBoxLayout(m_pinnedSection);
    pinnedLayout->setContentsMargins(0, 0, 0, 0);
    pinnedLayout->setSpacing(6);
    m_pinnedHeading = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_pinnedSection);
    m_pinnedHeading->setWordWrap(true);
    pinnedLayout->addWidget(m_pinnedHeading);
    m_pinnedGrid = new QGridLayout;
    m_pinnedGrid->setContentsMargins(0, 0, 0, 0);
    m_pinnedGrid->setSpacing(6);
    pinnedLayout->addLayout(m_pinnedGrid);
    layout->addWidget(m_pinnedSection);

    m_recentSection = new QWidget(m_content);
    auto* recentLayout = new QVBoxLayout(m_recentSection);
    recentLayout->setContentsMargins(0, 0, 0, 0);
    recentLayout->setSpacing(6);
    m_recentHeading = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_recentSection);
    m_recentHeading->setWordWrap(true);
    recentLayout->addWidget(m_recentHeading);
    m_recentGrid = new QGridLayout;
    m_recentGrid->setContentsMargins(0, 0, 0, 0);
    m_recentGrid->setSpacing(6);
    recentLayout->addLayout(m_recentGrid);
    layout->addWidget(m_recentSection);

    m_catalogWidget = new QWidget(m_content);
    m_catalogLayout = new QVBoxLayout(m_catalogWidget);
    m_catalogLayout->setContentsMargins(0, 0, 0, 0);
    m_catalogLayout->setSpacing(12);
    layout->addWidget(m_catalogWidget);

    m_emptyWidget = new QWidget(m_content);
    auto* emptyLayout = new QVBoxLayout(m_emptyWidget);
    emptyLayout->setContentsMargins(0, 24, 0, 24);
    emptyLayout->setSpacing(12);
    emptyLayout->setAlignment(Qt::AlignHCenter);
    m_emptyLabel = ui::label({}, 11, ui::Tone::Secondary, m_emptyWidget);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    emptyLayout->addWidget(m_emptyLabel);
    m_clearFiltersBtn = new ElaPushButton(m_emptyWidget);
    m_clearFiltersBtn->setObjectName(QStringLiteral("homeClearFilters"));
    emptyLayout->addWidget(m_clearFiltersBtn, 0, Qt::AlignCenter);
    layout->addWidget(m_emptyWidget);

    layout->addStretch(1);

    connect(m_searchEdit, &QLineEdit::textChanged, this, [this] {
        rebuildQuickAccess();
        rebuildCatalog();
    });
    connect(m_searchEdit, &QLineEdit::returnPressed, this, [this] {
        if (!m_firstVisibleToolId.isEmpty()) emit toolSelected(m_firstVisibleToolId);
    });
    connect(m_clearFiltersBtn, &ElaPushButton::clicked, this, [this] {
        {
            const QSignalBlocker blocker(m_searchEdit);
            m_searchEdit->clear();
        }
        m_selectedCategory = QStringLiteral("all");
        updateCategoryPillSelection();
        rebuildQuickAccess();
        rebuildCatalog();
        m_searchEdit->setFocus(Qt::OtherFocusReason);
    });
    connect(&m_settings, &AppSettings::recentToolsChanged, this, [this] { rebuildQuickAccess(); });
    connect(&m_settings, &AppSettings::pinnedToolsChanged, this, [this] {
        const QStringList pinnedIds = m_settings.pinnedTools();
        const QSet<QString> pinnedSet(pinnedIds.cbegin(), pinnedIds.cend());
        rebuildQuickAccess(pinnedIds, pinnedSet);
        for (auto* card : m_catalogCards) {
            card->setPinned(pinnedSet.contains(card->toolId()));
        }
    });
    ui::onThemeChanged(this, [this] { refreshThemeStyles(); });

    const int initWidth = m_scroll->viewport()->width();
    updateResponsiveLayout();
    m_columns = columnCountForWidth(initWidth);
    initCatalogSections();
    retranslate();
    refreshThemeStyles();
}

HomePage::~HomePage()
{
    qDeleteAll(m_pinnedCards);
    m_pinnedCards.clear();
    qDeleteAll(m_recentCards);
    m_recentCards.clear();
}

void HomePage::reloadNavigation(const ToolRegistry& tools, const NavigationManager& navigationConfig)
{
    while (QLayoutItem* item = m_pinnedGrid->takeAt(0)) delete item;
    while (QLayoutItem* item = m_recentGrid->takeAt(0)) delete item;
    for (auto* card : m_pinnedCards) {
        card->hide();
        card->setParent(nullptr);
        card->deleteLater();
    }
    m_pinnedCards.clear();
    for (auto* card : m_recentCards) {
        card->hide();
        card->setParent(nullptr);
        card->deleteLater();
    }
    m_recentCards.clear();

    for (auto& sec : m_catalogSections) {
        if (sec.grid) {
            while (QLayoutItem* item = sec.grid->takeAt(0)) delete item;
        }
        for (auto* card : sec.cards) {
            card->hide();
            card->setParent(nullptr);
            card->deleteLater();
        }
        if (sec.box) {
            m_catalogLayout->removeWidget(sec.box);
            sec.box->hide();
            sec.box->setParent(nullptr);
            sec.box->deleteLater();
        }
    }
    m_catalogSections.clear();
    m_catalogCards.clear();
    m_sections.clear();
    m_allTools.clear();

    int globalIdx = 1;
    for (const auto& section : navigationConfig.sections(tools)) {
        SectionData data;
        data.group = section.group;
        for (const auto& item : section.items) {
            if (!item.visible) continue;
            const auto tool = tools.findTool(item.toolId);
            if (!tool) continue;
            HomeToolEntry entry{
                .descriptor = *tool,
                .groupId = section.group.id,
                .groupName = section.group.name,
                .globalIndex = globalIdx++
            };
            data.tools.append(entry);
            m_allTools.append(entry);
        }
        if (!data.tools.isEmpty()) m_sections.append(std::move(data));
    }

    if (m_selectedCategory != QLatin1String("all")) {
        const bool stillExists = std::ranges::any_of(m_sections, [this](const SectionData& s) {
            return s.group.id == m_selectedCategory;
        });
        if (!stillExists) m_selectedCategory = QStringLiteral("all");
    }

    initCatalogSections();
    retranslate();
    refreshThemeStyles();
}

void HomePage::setLayoutMode(const QString& mode)
{
    QString normalized = mode.trimmed().toLower();
    if (normalized != QLatin1String("cards") && normalized != QLatin1String("workbench")
        && normalized != QLatin1String("chapters") && normalized != QLatin1String("matrix")
        && normalized != QLatin1String("bento") && normalized != QLatin1String("list")) {
        normalized = QStringLiteral("cards");
    }
    const bool changed = (m_layoutMode != normalized);
    m_layoutMode = normalized;
    updateViewMenu();
    m_headerChrome->setVisible(m_layoutMode == QLatin1String("bento"));
    updateContentMarginsForMode();
    if (!changed) return;

    for (auto* card : m_catalogCards) card->setViewMode(m_layoutMode);

    for (auto& sec : m_catalogSections) {
        if (sec.grid) sec.grid->setSpacing(gridSpacing(m_layoutMode));
        sec.lastColumns = 0;
    }

    m_columns = columnCountForWidth(m_scroll->viewport()->width());
    rebuildQuickAccess();
    rebuildCatalog();
    refreshThemeStyles();
}

QString HomePage::layoutMode() const
{
    return m_layoutMode;
}

void HomePage::updateResponsiveLayout()
{
    updateContentMarginsForMode();
    updateCategoryButtons();
}

void HomePage::setCategoryButtonsShown(const bool shown)
{
    m_categoryButtonsShown = shown;
    updateCategoryButtons();
}

void HomePage::updateCategoryButtons()
{
    // In a narrow window they would fill half the page; the top bar's menus remain.
    const bool shown = m_categoryButtonsShown && m_scroll->viewport()->width() >= kCompactBreakpoint;
    m_pillContainer->setVisible(shown);
    if (shown || m_selectedCategory == QLatin1String("all")) return;
    m_selectedCategory = QStringLiteral("all");
    updateCategoryPillSelection();
    rebuildQuickAccess();
    rebuildCatalog();
}

void HomePage::updateContentMarginsForMode()
{
    if (!m_contentLayout || !m_scroll) return;
    const int vpW = m_scroll->viewport()->width();
    const bool compact = (vpW > 0 && vpW < kCompactBreakpoint);
    int side = compact ? 14 : ui::activeDensity().margin + 4;
    if (m_layoutMode == QLatin1String("chapters")) {
        constexpr int maxMeasure = 1040;
        side = (vpW > maxMeasure + 56) ? (vpW - maxMeasure) / 2 : (compact ? 14 : 28);
    }
    m_contentLayout->setContentsMargins(side, 14, side, 20);
    m_contentLayout->setSpacing(ui::activeDensity().gap);
}

int HomePage::columnCountForWidth(const int width) const
{
    if (m_layoutMode == QLatin1String("list")) return width >= 1000 ? 4 : width >= 620 ? 3 : width >= 380 ? 2 : 1;
    if (m_layoutMode == QLatin1String("chapters")) {
        const int side = (width > 1096) ? (width - 1040) / 2 : (width < kCompactBreakpoint ? 14 : 28);
        const int effective = std::min(width - side * 2, 1040);
        return effective >= 700 ? 2 : 1;
    }
    if (m_layoutMode == QLatin1String("workbench")) {
        if (width >= 1060) return 3;
        if (width >= 500) return 2;
        return 1;
    }
    if (m_layoutMode == QLatin1String("matrix")) {
        if (width >= 1100) return 4;
        if (width >= 760) return 3;
        if (width >= 480) return 2;
        return 1;
    }
    if (m_layoutMode == QLatin1String("bento")) {
        if (width >= 1120) return 3;
        if (width >= 540) return 2;
        return 1;
    }
    if (width >= 1160) return 4;
    if (width >= 820) return 3;
    if (width >= 520) return 2;
    return 1;
}

HomeToolCard* HomePage::createCard(const HomeToolEntry& entry, const bool pinned,
                                   const QString& objectNamePrefix, QWidget* parent)
{
    const bool quick = objectNamePrefix != QLatin1String("homeCard_");
    auto* card = new HomeToolCard(entry, pinned, objectNamePrefix, quick ? kQuickMode : m_layoutMode, parent);
    const QString id = entry.descriptor.id;
    card->onActivated = [this, id] { emit toolSelected(id); };
    connect(card->pinButton(), &QToolButton::clicked, this, [this, id] { m_settings.toggleToolPinned(id); });
    return card;
}

void HomePage::syncQuickAccessGrid(QGridLayout* grid, QList<HomeToolCard*>& pool,
                                   const QList<HomeToolEntry>& entries, const QString& prefix,
                                   const QSet<QString>& pinnedSet)
{
    while (QLayoutItem* item = grid->takeAt(0)) delete item;
    for (int col = 0; col < 6; ++col) grid->setColumnStretch(col, 0);

    const int cols = quickColumns(m_scroll->viewport()->width());
    for (int col = 0; col < cols; ++col) grid->setColumnStretch(col, 1);

    QList<HomeToolCard*> nextPool;
    nextPool.reserve(entries.size());

    for (int idx = 0; idx < entries.size(); ++idx) {
        const auto& entry = entries.at(idx);
        HomeToolCard* reused = nullptr;
        for (int pIdx = 0; pIdx < pool.size(); ++pIdx) {
            if (pool[pIdx]->toolId() == entry.descriptor.id) {
                reused = pool.takeAt(pIdx);
                break;
            }
        }
        if (!reused) {
            reused = createCard(entry, pinnedSet.contains(entry.descriptor.id), prefix, m_content);
        } else {
            reused->setPinned(pinnedSet.contains(entry.descriptor.id));
            if (reused->parentWidget() != m_content) reused->setParent(m_content);
        }
        grid->addWidget(reused, idx / cols, idx % cols);
        reused->show();
        nextPool.append(reused);
    }

    // Defer deletion so a clicked pin button is never destroyed mid-handler.
    for (auto* stale : pool) {
        stale->hide();
        stale->setParent(m_cardPool.get());
        QTimer::singleShot(0, stale, [stale] { stale->deleteLater(); });
    }
    pool = std::move(nextPool);
}

void HomePage::initCatalogSections()
{
    const QStringList pinnedIds = m_settings.pinnedTools();
    const QSet<QString> pinnedSet(pinnedIds.cbegin(), pinnedIds.cend());

    m_catalogSections.reserve(m_sections.size());
    for (const auto& section : m_sections) {
        CatalogSection uiSection;
        uiSection.box = new QWidget(m_catalogWidget);
        auto* sectionLayout = new QVBoxLayout(uiSection.box);
        sectionLayout->setContentsMargins(0, 0, 0, 0);
        sectionLayout->setSpacing(6);

        uiSection.heading = ui::label({}, ui::kBodySize, ui::Tone::Primary, uiSection.box);
        uiSection.heading->setWordWrap(true);
        sectionLayout->addWidget(uiSection.heading);

        uiSection.rule = new QFrame(uiSection.box);
        uiSection.rule->setFixedHeight(1);
        uiSection.rule->hide();
        sectionLayout->addWidget(uiSection.rule);

        uiSection.grid = new QGridLayout;
        uiSection.grid->setContentsMargins(0, 0, 0, 0);
        uiSection.grid->setSpacing(gridSpacing(m_layoutMode));
        sectionLayout->addLayout(uiSection.grid);

        uiSection.cards.reserve(section.tools.size());
        for (const auto& entry : section.tools) {
            auto* card = createCard(entry, pinnedSet.contains(entry.descriptor.id),
                                    QStringLiteral("homeCard_"), m_cardPool.get());
            card->hide();
            uiSection.cards.append(card);
            m_catalogCards.append(card);
        }

        uiSection.box->hide();
        m_catalogLayout->addWidget(uiSection.box);
        m_catalogSections.append(std::move(uiSection));
    }
}

void HomePage::updateCategoryPillSelection()
{
    for (auto* candidate : m_categoryButtons) {
        const bool active = candidate->property("categoryId").toString() == m_selectedCategory;
        candidate->setChecked(active);
        ui::styleSegmentedButton(candidate, active);
    }
}

void HomePage::rebuildCategoryPills()
{
    for (auto* btn : m_categoryButtons) {
        m_pillLayout->removeWidget(btn);
        btn->hide();
        btn->setParent(nullptr);
        btn->deleteLater();
    }
    m_categoryButtons.clear();

    auto makePill = [this](const QString& categoryId, const QString& labelText) {
        auto* btn = new ElaPushButton(m_pillContainer);
        btn->setObjectName(QStringLiteral("homeCategory_") + categoryId);
        btn->setProperty("categoryId", categoryId);
        btn->setCheckable(true);
        const bool selected = (m_selectedCategory == categoryId);
        btn->setChecked(selected);
        ui::setButtonText(btn, labelText);
        ui::styleSegmentedButton(btn, selected);
        connect(btn, &ElaPushButton::clicked, this, [this, categoryId] {
            if (m_selectedCategory == categoryId) {
                for (auto* candidate : m_categoryButtons) {
                    candidate->setChecked(candidate->property("categoryId").toString() == m_selectedCategory);
                }
                return;
            }
            m_selectedCategory = categoryId;
            updateCategoryPillSelection();
            rebuildQuickAccess();
            rebuildCatalog();
        });
        m_pillLayout->addWidget(btn);
        m_categoryButtons.append(btn);
    };

    makePill(QStringLiteral("all"), tr("All (%1)").arg(m_allTools.size()));
    for (const auto& section : m_sections) {
        makePill(section.group.id, QStringLiteral("%1 (%2)").arg(translatedGroup(section.group.name)).arg(section.tools.size()));
    }
}

void HomePage::rebuildQuickAccess()
{
    const QStringList pinnedIds = m_settings.pinnedTools();
    const QSet<QString> pinnedSet(pinnedIds.cbegin(), pinnedIds.cend());
    rebuildQuickAccess(pinnedIds, pinnedSet);
}

void HomePage::rebuildQuickAccess(const QStringList& pinnedIds, const QSet<QString>& pinnedSet)
{
    const bool showQuickAccess = m_searchEdit->text().trimmed().isEmpty() && m_selectedCategory == QLatin1String("all");
    if (!showQuickAccess) {
        syncQuickAccessGrid(m_pinnedGrid, m_pinnedCards, {}, QStringLiteral("homePinnedCard_"), pinnedSet);
        syncQuickAccessGrid(m_recentGrid, m_recentCards, {}, QStringLiteral("homeRecentCard_"), pinnedSet);
        m_pinnedSection->hide();
        m_recentSection->hide();
        return;
    }

    auto resolveEntries = [this](const QStringList& ids) {
        QList<HomeToolEntry> out;
        for (const auto& id : ids) {
            for (const auto& entry : m_allTools) {
                if (entry.descriptor.id == id) {
                    out.append(entry);
                    break;
                }
            }
        }
        return out;
    };

    const QList<HomeToolEntry> pinned = resolveEntries(pinnedIds);
    syncQuickAccessGrid(m_pinnedGrid, m_pinnedCards, pinned, QStringLiteral("homePinnedCard_"), pinnedSet);
    m_pinnedSection->setVisible(!pinned.isEmpty());

    // A pinned tool is right above already.
    QStringList recentIds = m_settings.recentTools();
    recentIds.removeIf([&](const QString& id) { return pinnedSet.contains(id); });
    const QList<HomeToolEntry> recent = resolveEntries(recentIds).mid(0, kRecentShown);
    syncQuickAccessGrid(m_recentGrid, m_recentCards, recent, QStringLiteral("homeRecentCard_"), pinnedSet);
    m_recentSection->setVisible(!recent.isEmpty());
}

void HomePage::rebuildCatalog()
{
    m_firstVisibleToolId.clear();

    const QString query = m_searchEdit->text().trimmed();
    const int cols = std::max(1, m_columns);
    int visibleTotal = 0;

    // updatesEnabled() is also false while only a parent is frozen; restoring that would hide the list for good.
    const bool updatesWereEnabled = !m_catalogWidget->testAttribute(Qt::WA_ForceUpdatesDisabled);
    m_catalogWidget->setUpdatesEnabled(false);
    for (int i = 0; i < m_sections.size(); ++i) {
        const auto& section = m_sections.at(i);
        auto& uiSection = m_catalogSections[i];

        QList<HomeToolCard*> visibleCards;
        if (m_selectedCategory == QLatin1String("all") || section.group.id == m_selectedCategory) {
            if (query.isEmpty()) {
                visibleCards = uiSection.cards;
            } else {
                const QString groupTr = translatedGroup(section.group.name);
                for (int j = 0; j < section.tools.size(); ++j) {
                    const auto& entry = section.tools.at(j);
                    const QString nameTr = translatedToolName(entry.descriptor.name);
                    const QString descTr = translatedToolDescription(entry.descriptor.description);
                    if (nameTr.contains(query, Qt::CaseInsensitive)
                        || entry.descriptor.name.contains(query, Qt::CaseInsensitive)
                        || descTr.contains(query, Qt::CaseInsensitive)
                        || entry.descriptor.description.contains(query, Qt::CaseInsensitive)
                        || entry.descriptor.keywords.contains(query, Qt::CaseInsensitive)
                        || groupTr.contains(query, Qt::CaseInsensitive)
                        || entry.groupName.contains(query, Qt::CaseInsensitive)
                        || entry.descriptor.id.contains(query, Qt::CaseInsensitive)) {
                        visibleCards.append(uiSection.cards.at(j));
                    }
                }
            }
        }

        if (visibleCards.isEmpty()) {
            if (!uiSection.lastVisible.isEmpty() || !uiSection.box->isHidden()) {
                while (QLayoutItem* item = uiSection.grid->takeAt(0)) delete item;
                for (auto* card : uiSection.cards) {
                    if (card->parentWidget() != m_cardPool.get()) {
                        card->hide();
                        card->setParent(m_cardPool.get());
                    }
                }
                uiSection.lastVisible.clear();
                uiSection.lastColumns = 0;
                uiSection.box->hide();
            }
            continue;
        }

        if (m_firstVisibleToolId.isEmpty()) m_firstVisibleToolId = visibleCards.first()->toolId();
        visibleTotal += visibleCards.size();

        const QString grpTitle = translatedGroup(section.group.name);
        const bool numbered = m_layoutMode == QLatin1String("chapters") || m_layoutMode == QLatin1String("matrix");
        const QString number = QStringLiteral("%1").arg(i + 1, 2, 10, QLatin1Char('0'));
        if (m_layoutMode == QLatin1String("chapters")) {
            uiSection.heading->setText(QStringLiteral("%1 — %2").arg(number, grpTitle));
            uiSection.heading->setFont(ui::headingFont(12, true));
        } else if (m_layoutMode == QLatin1String("matrix")) {
            uiSection.heading->setText(QStringLiteral("%1 // %2").arg(number, grpTitle.toUpper()));
            uiSection.heading->setFont(ui::monoFont(ui::kBodySize, true));
        } else {
            uiSection.heading->setText(grpTitle);
            uiSection.heading->setFont(ui::headingFont(ui::kBodySize, true));
        }
        uiSection.rule->setVisible(numbered);

        if (uiSection.lastVisible != visibleCards || uiSection.lastColumns != cols) {
            while (QLayoutItem* item = uiSection.grid->takeAt(0)) delete item;
            for (int col = 0; col < 6; ++col) uiSection.grid->setColumnStretch(col, col < cols ? 1 : 0);

            const QSet<HomeToolCard*> visibleSet(visibleCards.cbegin(), visibleCards.cend());
            for (auto* card : uiSection.cards) {
                if (!visibleSet.contains(card) && card->parentWidget() != m_cardPool.get()) {
                    card->hide();
                    card->setParent(m_cardPool.get());
                }
            }
            for (int idx = 0; idx < visibleCards.size(); ++idx) {
                auto* card = visibleCards.at(idx);
                uiSection.grid->addWidget(card, idx / cols, idx % cols);
                card->show();
            }
            uiSection.lastVisible = visibleCards;
            uiSection.lastColumns = cols;
        }
        uiSection.box->show();
    }
    m_catalogWidget->setUpdatesEnabled(updatesWereEnabled);

    m_catalogWidget->setVisible(visibleTotal > 0);
    m_emptyWidget->setVisible(visibleTotal == 0);
}

void HomePage::updateViewMenu()
{
    for (auto* action : m_viewActions) action->setChecked(action->data().toString() == m_layoutMode);
}

void HomePage::refreshThemeStyles()
{
    const auto p = ui::activePalette();
    m_headerChrome->refreshThemeStyles();
    for (const auto& sec : m_catalogSections) {
        if (sec.rule) {
            sec.rule->setStyleSheet(QStringLiteral("background: %1; border: none;").arg(p.border.name()));
        }
    }
    updateContentMarginsForMode();
    for (auto* btn : m_categoryButtons) ui::styleSegmentedButton(btn, btn->isChecked());
    for (auto* card : m_catalogCards) card->refreshTheme();
    for (auto* card : m_pinnedCards) card->refreshTheme();
    for (auto* card : m_recentCards) card->refreshTheme();
}

void HomePage::retranslate()
{
    m_headerChrome->setToolCount(static_cast<int>(m_allTools.size()));
    m_headerChrome->retranslate();
    m_searchEdit->setPlaceholderText(tr("Search by name, category, or function; old names work too…"));
    m_pinnedHeading->setText(tr("Pinned"));
    m_recentHeading->setText(tr("Recently Used"));
    m_emptyLabel->setText(tr("No matching tools found."));
    ui::setButtonText(m_clearFiltersBtn, tr("Clear filters"));

    m_viewButton->setText(tr("View"));
    const QStringList viewNames{tr("Compact list"), tr("Cards"), tr("Workbench"), tr("Chapters"),
                                tr("Numbered matrix"), tr("Bento dashboard")};
    for (int i = 0; i < m_viewActions.size(); ++i) m_viewActions.at(i)->setText(viewNames.at(i));
    updateViewMenu();

    for (auto* card : m_catalogCards) card->retranslate();
    for (auto* card : m_pinnedCards) card->retranslate();
    for (auto* card : m_recentCards) card->retranslate();
    rebuildCategoryPills();
    rebuildQuickAccess();
    rebuildCatalog();
}

void HomePage::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) retranslate();
}

bool HomePage::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_scroll->viewport() && event->type() == QEvent::Resize) {
        const auto* resizeEvent = static_cast<QResizeEvent*>(event);
        const int w = resizeEvent->size().width();
        const bool quickChanged = quickColumns(w) != quickColumns(resizeEvent->oldSize().width());
        updateResponsiveLayout();
        const int nextCols = columnCountForWidth(w);
        if (quickChanged || nextCols != m_columns) {
            m_columns = nextCols;
            rebuildQuickAccess();
            rebuildCatalog();
        }
    }
    return QWidget::eventFilter(watched, event);
}
