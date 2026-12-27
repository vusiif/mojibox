#include "ShellChrome.h"

#include "UiTheme.h"
#include "theme/ThemeColorMath.h"
#include "tool/ToolRegistry.h"

#include <ElaIcon.h>
#include <ElaTheme.h>

#include <QAction>
#include <QCoreApplication>
#include <QEvent>
#include <QFont>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShowEvent>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace {

QString trGroup(const QString& name)
{
    return QCoreApplication::translate("Navigation", name.toUtf8().constData());
}

QString trTool(const QString& name)
{
    return QCoreApplication::translate("Tools", name.toUtf8().constData());
}

QString trDesc(const QString& desc)
{
    return desc.isEmpty() ? QString() : QCoreApplication::translate("ToolDescriptions", desc.toUtf8().constData());
}

QLabel* makePlainLabel(const QString& text, QWidget* parent)
{
    auto* lbl = new QLabel(text, parent);
    lbl->setTextFormat(Qt::PlainText);
    return lbl;
}

QIcon dualStateIcon(ElaIconType::IconName icon, int size, const QColor& offColor, const QColor& onColor)
{
    QIcon res;
    const QPixmap offPx = ElaIcon::getInstance()->getElaIcon(icon, size, offColor).pixmap(size, size);
    const QPixmap onPx = ElaIcon::getInstance()->getElaIcon(icon, size, onColor).pixmap(size, size);
    res.addPixmap(offPx, QIcon::Normal, QIcon::Off);
    res.addPixmap(offPx, QIcon::Active, QIcon::Off);
    res.addPixmap(onPx, QIcon::Normal, QIcon::On);
    res.addPixmap(onPx, QIcon::Active, QIcon::On);
    return res;
}

class AccentDotButton : public QToolButton {
public:
    explicit AccentDotButton(QWidget* parent = nullptr) : QToolButton(parent)
    {
        setFixedSize(24, 24);
        setCheckable(true);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
    }

    void setColors(const QColor& fill, const QColor& ring, const QColor& checkFg)
    {
        m_fill = fill;
        m_ring = ring;
        m_checkFg = checkFg;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QPointF c(width() * 0.5, height() * 0.5);

        if (hasFocus()) {
            painter.setPen(QPen(m_ring, 1.5, Qt::SolidLine));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(c, 10.5, 10.5);
        }
        if (isChecked()) {
            painter.setPen(QPen(m_ring, 2.0));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(c, 8.5, 8.5);
        } else if (underMouse()) {
            QColor hoverRing = m_ring;
            hoverRing.setAlpha(150);
            painter.setPen(QPen(hoverRing, 1.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(c, 8.5, 8.5);
        }

        painter.setPen(Qt::NoPen);
        painter.setBrush(m_fill);
        painter.drawEllipse(c, isChecked() ? 5.8 : 6.0, isChecked() ? 5.8 : 6.0);

        if (isChecked()) {
            painter.setPen(QPen(m_checkFg, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const QPointF p1(c.x() - 2.6, c.y() + 0.2);
            const QPointF p2(c.x() - 0.7, c.y() + 2.1);
            const QPointF p3(c.x() + 2.8, c.y() - 1.9);
            painter.drawLine(p1, p2);
            painter.drawLine(p2, p3);
        }
    }

private:
    QColor m_fill;
    QColor m_ring;
    QColor m_checkFg;
};

}  // namespace

// ============================================================================
// RailDrawerBar (Braun Precision Instrument — locked 56px rail + 216px drawer)
// ============================================================================

RailDrawerBar::RailDrawerBar(const ToolRegistry& tools, const NavigationManager& navigation, QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("shellRailDrawer"));
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // 56px fixed icon rail
    m_rail = new QFrame(this);
    m_rail->setObjectName(QStringLiteral("shellRail"));
    m_rail->setFixedWidth(56);
    m_rail->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    auto* railLayout = new QVBoxLayout(m_rail);
    railLayout->setContentsMargins(6, 8, 6, 8);
    railLayout->setSpacing(4);

    m_homeBtn = new QToolButton(m_rail);
    m_homeBtn->setObjectName(QStringLiteral("railBtn_home"));
    m_homeBtn->setFixedSize(42, 36);
    m_homeBtn->setCheckable(true);
    m_homeBtn->setAutoRaise(false);
    m_homeBtn->setCursor(Qt::PointingHandCursor);
    connect(m_homeBtn, &QToolButton::clicked, this, [this] { emit pageSelected(QStringLiteral("home")); });
    railLayout->addWidget(m_homeBtn, 0, Qt::AlignHCenter);

    m_railScroll = new QScrollArea(m_rail);
    m_railScroll->setObjectName(QStringLiteral("shellRailScroll"));
    m_railScroll->setFrameShape(QFrame::NoFrame);
    m_railScroll->setWidgetResizable(true);
    m_railScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_railScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_railGroupsHost = new QWidget(m_railScroll);
    m_railGroupsHost->setStyleSheet(QStringLiteral("background: transparent;"));
    m_railGroupsLayout = new QVBoxLayout(m_railGroupsHost);
    m_railGroupsLayout->setContentsMargins(0, 2, 0, 2);
    m_railGroupsLayout->setSpacing(4);
    m_railGroupsLayout->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
    m_railScroll->setWidget(m_railGroupsHost);
    railLayout->addWidget(m_railScroll, 1);

    m_railFooter = new QFrame(m_rail);
    m_railFooter->setObjectName(QStringLiteral("shellRailFooter"));
    auto* footerLayout = new QVBoxLayout(m_railFooter);
    footerLayout->setContentsMargins(0, 6, 0, 0);
    footerLayout->setSpacing(4);

    m_drawerToggleBtn = new QToolButton(m_railFooter);
    m_drawerToggleBtn->setObjectName(QStringLiteral("railDrawerToggle"));
    m_drawerToggleBtn->setFixedSize(42, 30);
    m_drawerToggleBtn->setCursor(Qt::PointingHandCursor);
    connect(m_drawerToggleBtn, &QToolButton::clicked, this, [this] {
        const bool next = !m_drawerExpanded;
        setDrawerExpanded(next);
        emit drawerToggled(next);
    });
    footerLayout->addWidget(m_drawerToggleBtn, 0, Qt::AlignHCenter);

    m_settingsBtn = new QToolButton(m_railFooter);
    m_settingsBtn->setObjectName(QStringLiteral("railBtn_settings"));
    m_settingsBtn->setFixedSize(42, 36);
    m_settingsBtn->setCheckable(true);
    m_settingsBtn->setCursor(Qt::PointingHandCursor);
    connect(m_settingsBtn, &QToolButton::clicked, this, [this] { emit pageSelected(QStringLiteral("settings")); });
    footerLayout->addWidget(m_settingsBtn, 0, Qt::AlignHCenter);
    railLayout->addWidget(m_railFooter, 0);

    root->addWidget(m_rail, 0);

    // 216px collapsible category drawer
    m_drawer = new QFrame(this);
    m_drawer->setObjectName(QStringLiteral("shellDrawer"));
    m_drawer->setFixedWidth(216);
    m_drawer->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    auto* drawerLayout = new QVBoxLayout(m_drawer);
    drawerLayout->setContentsMargins(10, 12, 10, 10);
    drawerLayout->setSpacing(8);

    auto* headerRow = new QHBoxLayout;
    headerRow->setContentsMargins(2, 0, 2, 4);
    headerRow->setSpacing(6);
    m_drawerTitle = makePlainLabel(QString(), m_drawer);
    m_drawerTitle->setObjectName(QStringLiteral("shellDrawerTitle"));
    m_drawerTitle->setFont(ui::monoFont(8, true));
    m_drawerTitle->setWordWrap(false);
    headerRow->addWidget(m_drawerTitle, 1);

    m_drawerCount = makePlainLabel(QString(), m_drawer);
    m_drawerCount->setFont(ui::monoFont(8, true));
    m_drawerCount->setAlignment(Qt::AlignCenter);
    m_drawerCount->setFixedHeight(20);
    headerRow->addWidget(m_drawerCount, 0);
    drawerLayout->addLayout(headerRow);

    m_drawerScroll = new QScrollArea(m_drawer);
    m_drawerScroll->setFrameShape(QFrame::NoFrame);
    m_drawerScroll->setWidgetResizable(true);
    m_drawerScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_drawerScroll->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    m_drawerItemsHost = new QWidget(m_drawerScroll);
    m_drawerItemsHost->setStyleSheet(QStringLiteral("background: transparent;"));
    m_drawerItemsLayout = new QVBoxLayout(m_drawerItemsHost);
    m_drawerItemsLayout->setContentsMargins(0, 0, 0, 0);
    m_drawerItemsLayout->setSpacing(4);
    m_drawerItemsLayout->setAlignment(Qt::AlignTop);
    m_drawerScroll->setWidget(m_drawerItemsHost);
    drawerLayout->addWidget(m_drawerScroll, 1);

    root->addWidget(m_drawer, 0);
    setFixedWidth(m_drawerExpanded ? 272 : 56);

    ui::onThemeChanged(this, [this] { refreshTheme(); });
    reloadNavigation(tools, navigation);
}

void RailDrawerBar::reloadNavigation(const ToolRegistry& tools, const NavigationManager& navigation)
{
    m_groups.clear();
    m_toolToGroup.clear();

    int globalIdx = 1;
    for (const auto& sec : navigation.sections(tools)) {
        GroupEntry entry;
        entry.group = sec.group;
        for (const auto& item : sec.items) {
            if (!item.visible) continue;
            const auto tool = tools.findTool(item.toolId);
            if (!tool) continue;
            entry.tools.append({*tool, globalIdx++});
            m_toolToGroup.insert(tool->id, sec.group.id);
        }
        if (!entry.tools.isEmpty()) {
            m_groups.append(std::move(entry));
        }
    }

    if (m_activeGroupId.isEmpty() || !std::any_of(m_groups.cbegin(), m_groups.cend(), [this](const GroupEntry& g) {
            return g.group.id == m_activeGroupId;
        })) {
        m_activeGroupId = m_groups.isEmpty() ? QString{} : m_groups.first().group.id;
    }

    rebuildRailButtons();
    rebuildDrawerItems();
    retranslate();
    refreshTheme();
}

void RailDrawerBar::setCurrentPage(const QString& pageId)
{
    m_currentPageId = pageId;
    if (const QString grp = m_toolToGroup.value(pageId); !grp.isEmpty() && grp != m_activeGroupId) {
        m_activeGroupId = grp;
        rebuildDrawerItems();
    }
    updateSelectionVisuals();
}

void RailDrawerBar::setDrawerExpanded(const bool expanded)
{
    m_drawerExpanded = expanded;
    m_drawer->setVisible(m_drawerExpanded);
    setFixedWidth(m_drawerExpanded ? 272 : 56);
    const QString tip = m_drawerExpanded ? tr("Collapse drawer") : tr("Expand drawer");
    m_drawerToggleBtn->setToolTip(tip);
    m_drawerToggleBtn->setAccessibleName(tip);
    const auto p = ui::activePalette();
    m_drawerToggleBtn->setIcon(ElaIcon::getInstance()->getElaIcon(
        m_drawerExpanded ? ElaIconType::AnglesLeft : ElaIconType::AnglesRight, 13, p.textMuted));
}

bool RailDrawerBar::isDrawerExpanded() const
{
    return m_drawerExpanded;
}

void RailDrawerBar::rebuildRailButtons()
{
    while (QLayoutItem* item = m_railGroupsLayout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    m_groupButtons.clear();

    for (const auto& entry : m_groups) {
        auto* btn = new QToolButton(m_railGroupsHost);
        const QString gid = entry.group.id;
        btn->setObjectName(QStringLiteral("railBtn_") + gid);
        btn->setFixedSize(42, 36);
        btn->setCheckable(true);
        btn->setCursor(Qt::PointingHandCursor);
        const QString label = trGroup(entry.group.name);
        btn->setToolTip(label);
        btn->setAccessibleName(label);
        connect(btn, &QToolButton::clicked, this, [this, gid] { selectGroup(gid); });
        m_railGroupsLayout->addWidget(btn, 0, Qt::AlignHCenter);
        m_groupButtons.insert(gid, btn);
    }
}

void RailDrawerBar::rebuildDrawerItems()
{
    while (QLayoutItem* item = m_drawerItemsLayout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    m_toolButtons.clear();

    const GroupEntry* active = nullptr;
    for (const auto& entry : m_groups) {
        if (entry.group.id == m_activeGroupId) {
            active = &entry;
            break;
        }
    }
    if (!active) {
        m_drawerTitle->clear();
        m_drawerCount->clear();
        return;
    }

    m_drawerTitle->setText(trGroup(active->group.name).toUpper());
    m_drawerCount->setText(QStringLiteral("%1").arg(active->tools.size(), 2, 10, QLatin1Char('0')));

    const auto p = ui::activePalette();
    const auto m = ui::activeMetrics();
    const QColor drawerHover = theme::ThemeColorMath::blend(p.wellBg, p.textPrimary, 0.07);
    const int bw = std::max(1, m.borderWidth);
    const QString itemQss = QStringLiteral(
        "QPushButton { text-align: left; padding: 6px 10px; background: transparent; color: %1; "
        "border: %2px solid transparent; border-radius: %3px; font-size: 12px; }"
        "QPushButton:hover { background: %4; color: %5; }"
        "QPushButton:focus { border: %2px solid %8; }"
        "QPushButton:checked { background: %6; color: %7; border-left: 3px solid %8; font-weight: 600; }")
        .arg(p.textSecondary.name())
        .arg(bw)
        .arg(m.radiusSm)
        .arg(drawerHover.name(), p.textPrimary.name(), p.primaryTint.name(), p.primaryTintText.name(), p.primary.name());

    int localIdx = 1;
    for (const auto& item : active->tools) {
        auto* btn = new QPushButton(m_drawerItemsHost);
        const QString tid = item.descriptor.id;
        btn->setObjectName(QStringLiteral("drawerBtn_") + tid);
        btn->setCheckable(true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setMinimumHeight(34);
        btn->setStyleSheet(itemQss);
        const QString toolLabel = trTool(item.descriptor.name);
        btn->setText(QStringLiteral("%1  %2").arg(localIdx++, 2, 10, QLatin1Char('0')).arg(toolLabel));
        btn->setToolTip(toolLabel);
        btn->setAccessibleName(toolLabel);
        connect(btn, &QPushButton::clicked, this, [this, tid] { emit pageSelected(tid); });
        m_drawerItemsLayout->addWidget(btn);
        m_toolButtons.insert(tid, btn);
    }
    m_drawerItemsLayout->addStretch(1);
    updateSelectionVisuals();
}

void RailDrawerBar::selectGroup(const QString& groupId)
{
    if (!m_drawerExpanded) {
        updateSelectionVisuals();
        openGroupMenu(groupId);
        return;
    }
    if (m_activeGroupId != groupId) {
        m_activeGroupId = groupId;
        rebuildDrawerItems();
    }
    updateSelectionVisuals();
}

void RailDrawerBar::openGroupMenu(const QString& groupId)
{
    const auto entry = std::ranges::find_if(m_groups, [&](const GroupEntry& g) { return g.group.id == groupId; });
    auto* anchor = m_groupButtons.value(groupId, nullptr);
    if (entry == m_groups.end() || !anchor) return;
    if (m_groupMenu) m_groupMenu->close();
    m_groupMenu = new QMenu(this);
    m_groupMenu->setObjectName(QStringLiteral("railGroupMenu"));
    m_groupMenu->setAttribute(Qt::WA_DeleteOnClose);
    m_groupMenu->setStyleSheet(ui::menuStyleSheet());
    for (const auto& item : entry->tools) {
        const QString tid = item.descriptor.id;
        auto* act = m_groupMenu->addAction(trTool(item.descriptor.name));
        act->setCheckable(true);
        act->setChecked(tid == m_currentPageId);
        connect(act, &QAction::triggered, this, [this, tid] { emit pageSelected(tid); });
    }
    m_groupMenu->popup(anchor->mapToGlobal(QPoint(anchor->width() + 4, 0)));
}

void RailDrawerBar::setDrawerAvailable(const bool available)
{
    m_drawerToggleBtn->setVisible(available);
    if (!available) setDrawerExpanded(false);
}

void RailDrawerBar::updateDrawerTexts()
{
    const GroupEntry* active = nullptr;
    for (const auto& entry : m_groups) {
        if (entry.group.id == m_activeGroupId) {
            active = &entry;
            break;
        }
    }
    if (!active) {
        m_drawerTitle->clear();
        m_drawerCount->clear();
        return;
    }
    m_drawerTitle->setText(trGroup(active->group.name).toUpper());
    m_drawerCount->setText(QStringLiteral("%1").arg(active->tools.size(), 2, 10, QLatin1Char('0')));
    int localIdx = 1;
    for (const auto& item : active->tools) {
        if (auto* btn = m_toolButtons.value(item.descriptor.id, nullptr)) {
            const QString toolLabel = trTool(item.descriptor.name);
            btn->setText(QStringLiteral("%1  %2").arg(localIdx++, 2, 10, QLatin1Char('0')).arg(toolLabel));
            btn->setToolTip(toolLabel);
            btn->setAccessibleName(toolLabel);
        }
    }
}

void RailDrawerBar::retranslate()
{
    m_homeBtn->setToolTip(tr("Home"));
    m_homeBtn->setAccessibleName(tr("Home"));
    m_settingsBtn->setToolTip(tr("Settings"));
    m_settingsBtn->setAccessibleName(tr("Settings"));
    const QString toggleTip = m_drawerExpanded ? tr("Collapse drawer") : tr("Expand drawer");
    m_drawerToggleBtn->setToolTip(toggleTip);
    m_drawerToggleBtn->setAccessibleName(toggleTip);
    for (const auto& entry : m_groups) {
        if (auto* btn = m_groupButtons.value(entry.group.id, nullptr)) {
            const QString label = trGroup(entry.group.name);
            btn->setToolTip(label);
            btn->setAccessibleName(label);
        }
    }
    updateDrawerTexts();
}

void RailDrawerBar::updateSelectionVisuals()
{
    const bool onHome = (m_currentPageId == QLatin1String("home"));
    const bool onSettings = (m_currentPageId == QLatin1String("settings"));
    m_homeBtn->setChecked(onHome);
    m_settingsBtn->setChecked(onSettings);
    for (auto it = m_groupButtons.cbegin(); it != m_groupButtons.cend(); ++it) {
        it.value()->setChecked(!onHome && !onSettings && it.key() == m_activeGroupId);
    }
    for (auto it = m_toolButtons.cbegin(); it != m_toolButtons.cend(); ++it) {
        it.value()->setChecked(it.key() == m_currentPageId);
    }
}

void RailDrawerBar::refreshTheme()
{
    const auto p = ui::activePalette();
    const auto m = ui::activeMetrics();
    const QColor hoverBg = theme::ThemeColorMath::blend(p.shellBg, p.textPrimary, 0.08);
    const QColor drawerHover = theme::ThemeColorMath::blend(p.wellBg, p.textPrimary, 0.07);
    const int bw = std::max(1, m.borderWidth);

    m_rail->setStyleSheet(QStringLiteral(
        "QFrame#shellRail { background: %1; border: none; border-right: %2px solid %3; }")
        .arg(p.shellBg.name())
        .arg(bw)
        .arg(p.border.name()));

    m_railScroll->setStyleSheet(QStringLiteral(
        "QScrollArea#shellRailScroll { background: transparent; border: none; }"
        "QScrollBar:vertical { background: transparent; width: 3px; margin: 2px 0; }"
        "QScrollBar::handle:vertical { background: %1; border-radius: 1px; min-height: 20px; }"
        "QScrollBar::handle:vertical:hover { background: %2; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }")
        .arg(p.borderStrong.name(), p.primary.name()));

    m_railFooter->setStyleSheet(QStringLiteral(
        "QFrame#shellRailFooter { background: transparent; border: none; border-top: %1px solid %2; }")
        .arg(bw)
        .arg(p.border.name()));

    m_drawer->setStyleSheet(QStringLiteral(
        "QFrame#shellDrawer { background: %1; border: none; border-right: %2px solid %3; }")
        .arg(p.wellBg.name())
        .arg(bw)
        .arg(p.border.name()));

    const QString railBtnQss = QStringLiteral(
        "QToolButton { background: transparent; border: %1px solid transparent; border-radius: %2px; }"
        "QToolButton:hover { background: %3; }"
        "QToolButton:focus { border: 2px solid %5; }"
        "QToolButton:checked { background: %4; border: %1px solid %5; }")
        .arg(bw)
        .arg(m.radiusSm)
        .arg(hoverBg.name(), p.primary.name(), p.primary.name());

    auto styleRailBtn = [&](QToolButton* btn, ElaIconType::IconName icon) {
        if (!btn) return;
        btn->setStyleSheet(railBtnQss);
        btn->setIcon(dualStateIcon(icon, 16, p.textSecondary, p.primaryText));
        btn->setIconSize(QSize(18, 18));
    };

    styleRailBtn(m_homeBtn, ElaIconType::House);
    styleRailBtn(m_settingsBtn, ElaIconType::Gear);
    m_drawerToggleBtn->setStyleSheet(railBtnQss);
    m_drawerToggleBtn->setIcon(ElaIcon::getInstance()->getElaIcon(
        m_drawerExpanded ? ElaIconType::AnglesLeft : ElaIconType::AnglesRight, 13, p.textMuted));
    m_drawerToggleBtn->setIconSize(QSize(14, 14));
    const QString toggleTip = m_drawerExpanded ? tr("Collapse drawer") : tr("Expand drawer");
    m_drawerToggleBtn->setToolTip(toggleTip);
    m_drawerToggleBtn->setAccessibleName(toggleTip);

    for (const auto& entry : m_groups) {
        const auto icon = entry.group.icon == ElaIconType::None ? ElaIconType::Grid2 : entry.group.icon;
        styleRailBtn(m_groupButtons.value(entry.group.id, nullptr), icon);
    }

    m_drawerTitle->setStyleSheet(QStringLiteral("background: transparent; color: %1; letter-spacing: 0.6px;").arg(p.textMuted.name()));
    m_drawerCount->setStyleSheet(QStringLiteral(
        "background: %1; color: %2; border: %3px solid %4; border-radius: %5px; padding: 0 5px;")
        .arg(p.surfaceBg.name(), p.textSecondary.name())
        .arg(bw)
        .arg(p.border.name())
        .arg(m.radiusSm));

    const QString itemQss = QStringLiteral(
        "QPushButton { text-align: left; padding: 6px 10px; background: transparent; color: %1; "
        "border: %2px solid transparent; border-radius: %3px; font-size: 12px; }"
        "QPushButton:hover { background: %4; color: %5; }"
        "QPushButton:focus { border: %2px solid %8; }"
        "QPushButton:checked { background: %6; color: %7; border-left: 3px solid %8; font-weight: 600; }")
        .arg(p.textSecondary.name())
        .arg(bw)
        .arg(m.radiusSm)
        .arg(drawerHover.name(), p.textPrimary.name(), p.primaryTint.name(), p.primaryTintText.name(), p.primary.name());

    for (auto* btn : m_toolButtons) {
        if (btn) btn->setStyleSheet(itemQss);
    }
}

// ============================================================================
// WorkbenchSidebar (Obsidian Precision Workbench — IDE high-density sidebar)
// ============================================================================

WorkbenchSidebar::WorkbenchSidebar(const ToolRegistry& tools, const NavigationManager& navigation, QWidget* parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("shellWorkbenchSidebar"));
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    setFixedWidth(236);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 8);
    root->setSpacing(6);

    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setObjectName(QStringLiteral("workbenchFilterEdit"));
    m_filterEdit->setClearButtonEnabled(true);
    m_filterEdit->setFixedHeight(28);
    m_filterEdit->installEventFilter(this);
    connect(m_filterEdit, &QLineEdit::textChanged, this, &WorkbenchSidebar::applyFilter);
    root->addWidget(m_filterEdit);

    m_homeBtn = new QPushButton(this);
    m_homeBtn->setObjectName(QStringLiteral("workbenchBtn_home"));
    m_homeBtn->setCheckable(true);
    m_homeBtn->setFixedHeight(30);
    m_homeBtn->setCursor(Qt::PointingHandCursor);
    connect(m_homeBtn, &QPushButton::clicked, this, [this] { emit pageSelected(QStringLiteral("home")); });
    root->addWidget(m_homeBtn);

    m_scroll = new QScrollArea(this);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    m_listHost = new QWidget(m_scroll);
    m_listHost->setStyleSheet(QStringLiteral("background: transparent;"));
    m_listLayout = new QVBoxLayout(m_listHost);
    m_listLayout->setContentsMargins(0, 4, 2, 4);
    m_listLayout->setSpacing(2);
    m_listLayout->setAlignment(Qt::AlignTop);
    m_scroll->setWidget(m_listHost);
    root->addWidget(m_scroll, 1);

    m_footer = new QFrame(this);
    m_footer->setObjectName(QStringLiteral("workbenchFooter"));
    auto* footerLayout = new QVBoxLayout(m_footer);
    footerLayout->setContentsMargins(0, 6, 0, 0);
    footerLayout->setSpacing(0);
    m_settingsBtn = new QPushButton(m_footer);
    m_settingsBtn->setObjectName(QStringLiteral("workbenchBtn_settings"));
    m_settingsBtn->setCheckable(true);
    m_settingsBtn->setFixedHeight(30);
    m_settingsBtn->setCursor(Qt::PointingHandCursor);
    connect(m_settingsBtn, &QPushButton::clicked, this, [this] { emit pageSelected(QStringLiteral("settings")); });
    footerLayout->addWidget(m_settingsBtn);
    root->addWidget(m_footer);

    ui::onThemeChanged(this, [this] { refreshTheme(); });
    reloadNavigation(tools, navigation);
}

bool WorkbenchSidebar::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_filterEdit && event->type() == QEvent::KeyPress) {
        const auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Escape) {
            if (!m_filterEdit->text().isEmpty()) {
                m_filterEdit->clear();
                return true;
            }
        } else if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            for (const auto& entry : m_groups) {
                for (const auto& tool : entry.tools) {
                    if (auto* btn = m_toolButtons.value(tool.id, nullptr); btn && btn->isVisibleTo(m_listHost)) {
                        emit pageSelected(tool.id);
                        return true;
                    }
                }
            }
            return true;
        }
    }
    return QFrame::eventFilter(watched, event);
}

void WorkbenchSidebar::reloadNavigation(const ToolRegistry& tools, const NavigationManager& navigation)
{
    m_groups.clear();
    for (const auto& sec : navigation.sections(tools)) {
        GroupEntry entry;
        entry.group = sec.group;
        for (const auto& item : sec.items) {
            if (!item.visible) continue;
            const auto tool = tools.findTool(item.toolId);
            if (!tool) continue;
            entry.tools.append(*tool);
        }
        if (!entry.tools.isEmpty()) {
            m_groups.append(std::move(entry));
        }
    }
    rebuildList();
    retranslate();
    refreshTheme();
}

void WorkbenchSidebar::setCurrentPage(const QString& pageId)
{
    m_currentPageId = pageId;
    // Home and Settings belong to no category: leave the list as the user had it.
    if (const auto group = m_toolGroupMap.value(pageId); !group.isEmpty() && group != m_openGroupId) {
        m_openGroupId = group;
        applyFilter();
    }
    updateSelectionVisuals();
}

void WorkbenchSidebar::rebuildList()
{
    while (QLayoutItem* item = m_listLayout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    m_groupHeaders.clear();
    m_toolButtons.clear();
    m_toolGroupMap.clear();
    m_toolSearchKeys.clear();
    m_emptyLabel = nullptr;

    for (const auto& entry : m_groups) {
        auto* header = new QPushButton(m_listHost);
        const QString gid = entry.group.id;
        header->setObjectName(QStringLiteral("workbenchGroup_") + gid);
        header->setFixedHeight(28);
        header->setCursor(Qt::PointingHandCursor);
        connect(header, &QPushButton::clicked, this, [this, gid] {
            m_openGroupId = m_openGroupId == gid ? QString() : gid;
            applyFilter();
        });
        m_listLayout->addWidget(header);
        m_groupHeaders.insert(gid, header);

        for (const auto& tool : entry.tools) {
            auto* btn = new QPushButton(m_listHost);
            const QString tid = tool.id;
            btn->setObjectName(QStringLiteral("workbenchBtn_") + tid);
            btn->setCheckable(true);
            btn->setFixedHeight(28);
            btn->setCursor(Qt::PointingHandCursor);
            const QString tName = trTool(tool.name);
            const QString tDesc = trDesc(tool.description);
            btn->setText(tName);
            btn->setToolTip(tName);
            btn->setAccessibleName(tName);
            btn->setProperty("toolIcon", static_cast<int>(tool.icon == ElaIconType::None ? ElaIconType::Grid2 : tool.icon));
            connect(btn, &QPushButton::clicked, this, [this, tid] { emit pageSelected(tid); });
            m_listLayout->addWidget(btn);
            m_toolButtons.insert(tid, btn);
            m_toolGroupMap.insert(tid, entry.group.id);
            m_toolSearchKeys.insert(tid, (tName + u' ' + tool.name + u' ' + tDesc + u' ' + tool.description
                                          + u' ' + tool.keywords + u' ' + tid + u' ' + trGroup(entry.group.name) + u' ' + entry.group.name).toLower());
        }
    }

    m_emptyLabel = makePlainLabel(tr("No matching tools"), m_listHost);
    m_emptyLabel->setObjectName(QStringLiteral("workbenchEmptyLabel"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setContentsMargins(8, 16, 8, 16);
    m_emptyLabel->hide();
    m_listLayout->addWidget(m_emptyLabel);

    m_listLayout->addStretch(1);
    applyFilter();
    updateSelectionVisuals();
}

void WorkbenchSidebar::applyFilter()
{
    const QString query = m_filterEdit ? m_filterEdit->text().trimmed().toLower() : QString();
    QMap<QString, int> matchesPerGroup;
    for (auto it = m_toolButtons.cbegin(); it != m_toolButtons.cend(); ++it) {
        const auto group = m_toolGroupMap.value(it.key());
        const bool match = query.isEmpty() || m_toolSearchKeys.value(it.key()).contains(query);
        if (match) ++matchesPerGroup[group];
        // A search looks into every category, open or not.
        it.value()->setVisible(match && (!query.isEmpty() || group == m_openGroupId));
    }
    const auto muted = ui::activePalette().textMuted;
    for (auto it = m_groupHeaders.cbegin(); it != m_groupHeaders.cend(); ++it) {
        const bool open = !query.isEmpty() || it.key() == m_openGroupId;
        it.value()->setVisible(matchesPerGroup.contains(it.key()));
        it.value()->setIcon(ElaIcon::getInstance()->getElaIcon(
            open ? ElaIconType::ChevronDown : ElaIconType::ChevronRight, 10, muted));
    }
    if (m_emptyLabel) m_emptyLabel->setVisible(!query.isEmpty() && matchesPerGroup.isEmpty());
}

void WorkbenchSidebar::retranslate()
{
    m_filterEdit->setPlaceholderText(tr("Filter tools…"));
    m_filterEdit->setAccessibleName(tr("Filter tools"));
    m_homeBtn->setText(tr("Home"));
    m_homeBtn->setAccessibleName(tr("Home"));
    m_settingsBtn->setText(tr("Settings"));
    m_settingsBtn->setAccessibleName(tr("Settings"));
    if (m_emptyLabel) m_emptyLabel->setText(tr("No matching tools"));

    for (const auto& entry : m_groups) {
        if (auto* header = m_groupHeaders.value(entry.group.id, nullptr)) {
            header->setText(trGroup(entry.group.name));
            header->setAccessibleName(header->text());
        }
        const QString gTitle = trGroup(entry.group.name);
        for (const auto& tool : entry.tools) {
            const QString tName = trTool(tool.name);
            const QString tDesc = trDesc(tool.description);
            if (auto* btn = m_toolButtons.value(tool.id, nullptr)) {
                btn->setText(tName);
                btn->setToolTip(tName);
                btn->setAccessibleName(tName);
            }
            m_toolSearchKeys.insert(tool.id, (tName + u' ' + tool.name + u' ' + tDesc + u' ' + tool.description
                                              + u' ' + tool.keywords + u' ' + tool.id + u' ' + gTitle + u' ' + entry.group.name).toLower());
        }
    }
    applyFilter();
}

void WorkbenchSidebar::updateSelectionVisuals()
{
    m_homeBtn->setChecked(m_currentPageId == QLatin1String("home"));
    m_settingsBtn->setChecked(m_currentPageId == QLatin1String("settings"));
    for (auto it = m_toolButtons.cbegin(); it != m_toolButtons.cend(); ++it) {
        it.value()->setChecked(it.key() == m_currentPageId);
    }
}

void WorkbenchSidebar::refreshTheme()
{
    const auto p = ui::activePalette();
    const auto m = ui::activeMetrics();
    const QColor hoverBg = theme::ThemeColorMath::blend(p.shellBg, p.textPrimary, 0.08);
    const int bw = std::max(1, m.borderWidth);

    setStyleSheet(QStringLiteral(
        "QFrame#shellWorkbenchSidebar { background: %1; border: none; border-right: %2px solid %3; }")
        .arg(p.shellBg.name())
        .arg(bw)
        .arg(p.border.name()));

    if (m_footer) {
        m_footer->setStyleSheet(QStringLiteral(
            "QFrame#workbenchFooter { background: transparent; border: none; border-top: %1px solid %2; }")
            .arg(bw)
            .arg(p.border.name()));
    }

    m_filterEdit->setStyleSheet(QStringLiteral(
        "QLineEdit { background: %1; color: %2; border: %3px solid %4; border-radius: %5px; "
        "padding: 2px 8px; font-size: 12px; }"
        "QLineEdit:focus { border-color: %6; }")
        .arg(p.wellBg.name(), p.textPrimary.name())
        .arg(bw)
        .arg(p.border.name())
        .arg(m.radiusSm)
        .arg(p.primary.name()));

    const QString rowQss = QStringLiteral(
        "QPushButton { text-align: left; padding: 3px 8px; background: transparent; color: %1; "
        "border: 1px solid transparent; border-left: 2px solid transparent; border-radius: %2px; font-size: 12px; }"
        "QPushButton:hover { background: %3; color: %4; }"
        "QPushButton:focus { border: 1px solid %7; }"
        "QPushButton:checked { background: %5; color: %6; border-left: 2px solid %7; font-weight: 600; }")
        .arg(p.textSecondary.name())
        .arg(m.radiusSm)
        .arg(hoverBg.name(), p.textPrimary.name(), p.primaryTint.name(), p.primaryTintText.name(), p.primary.name());

    m_homeBtn->setStyleSheet(rowQss);
    m_homeBtn->setIcon(dualStateIcon(ElaIconType::House, 13, p.textSecondary, p.primary));
    m_homeBtn->setIconSize(QSize(14, 14));

    m_settingsBtn->setStyleSheet(rowQss);
    m_settingsBtn->setIcon(dualStateIcon(ElaIconType::Gear, 13, p.textSecondary, p.primary));
    m_settingsBtn->setIconSize(QSize(14, 14));

    const QString headerQss = QStringLiteral(
        "QPushButton { text-align: left; padding: 3px 8px; background: transparent; color: %1; "
        "border: 1px solid transparent; border-radius: %2px; font-size: 12px; font-weight: 600; }"
        "QPushButton:hover { background: %3; color: %4; }"
        "QPushButton:focus { border: 1px solid %5; }")
        .arg(p.textSecondary.name()).arg(m.radiusSm)
        .arg(hoverBg.name(), p.textPrimary.name(), p.primary.name());
    for (auto* header : m_groupHeaders) {
        header->setStyleSheet(headerQss);
        header->setIconSize(QSize(12, 12));
    }
    applyFilter();

    if (m_emptyLabel) {
        m_emptyLabel->setStyleSheet(QStringLiteral("background: transparent; color: %1; font-size: 12px;").arg(p.textMuted.name()));
    }

    for (auto it = m_toolButtons.cbegin(); it != m_toolButtons.cend(); ++it) {
        auto* btn = it.value();
        btn->setStyleSheet(rowQss);
        const auto icon = static_cast<ElaIconType::IconName>(btn->property("toolIcon").toInt());
        btn->setIcon(dualStateIcon(icon, 12, p.textMuted, p.primary));
        btn->setIconSize(QSize(13, 13));
    }
}

// ============================================================================
// TopNavBar (Warm Editorial Paper — sidebar-free horizontal top navigation)
// ============================================================================

TopNavBar::TopNavBar(const ToolRegistry& tools, const NavigationManager& navigation, QWidget* parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("shellTopNavBar"));
    setFixedHeight(48);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(18, 6, 18, 6);
    root->setSpacing(8);

    m_homeBtn = new QPushButton(this);
    m_homeBtn->setObjectName(QStringLiteral("topNavHomeBtn"));
    m_homeBtn->setCheckable(true);
    m_homeBtn->setFixedHeight(32);
    m_homeBtn->setCursor(Qt::PointingHandCursor);
    connect(m_homeBtn, &QPushButton::clicked, this, [this] { emit pageSelected(QStringLiteral("home")); });
    root->addWidget(m_homeBtn, 0);

    m_tabsHost = new QWidget(this);
    m_tabsHost->setStyleSheet(QStringLiteral("background: transparent;"));
    m_tabsLayout = new QHBoxLayout(m_tabsHost);
    m_tabsLayout->setContentsMargins(4, 0, 4, 0);
    m_tabsLayout->setSpacing(4);
    m_tabsLayout->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    root->addWidget(m_tabsHost, 1);

    m_moreBtn = new QToolButton(this);
    m_moreBtn->setObjectName(QStringLiteral("topNavMoreBtn"));
    m_moreBtn->setCheckable(true);
    m_moreBtn->setFixedHeight(30);
    m_moreBtn->setCursor(Qt::PointingHandCursor);
    connect(m_moreBtn, &QToolButton::clicked, this, [this] {
        m_moreBtn->setChecked(m_overflowGroupIds.contains(m_activeGroupId));
        openOverflowMenu();
    });
    m_moreBtn->hide();
    root->addWidget(m_moreBtn, 0);

    m_cmdBtn = new QPushButton(this);
    m_cmdBtn->setObjectName(QStringLiteral("topNavCmdBtn"));
    m_cmdBtn->setFixedHeight(30);
    m_cmdBtn->setCursor(Qt::PointingHandCursor);
    connect(m_cmdBtn, &QPushButton::clicked, this, &TopNavBar::commandPaletteRequested);
    root->addWidget(m_cmdBtn, 0);

    m_settingsBtn = new QToolButton(this);
    m_settingsBtn->setObjectName(QStringLiteral("topNavSettingsBtn"));
    m_settingsBtn->setCheckable(true);
    m_settingsBtn->setFixedSize(32, 32);
    m_settingsBtn->setCursor(Qt::PointingHandCursor);
    connect(m_settingsBtn, &QToolButton::clicked, this, [this] { emit pageSelected(QStringLiteral("settings")); });
    root->addWidget(m_settingsBtn, 0);

    ui::onThemeChanged(this, [this] { refreshTheme(); });
    reloadNavigation(tools, navigation);
}

void TopNavBar::reloadNavigation(const ToolRegistry& tools, const NavigationManager& navigation)
{
    m_groups.clear();
    m_toolToGroup.clear();
    for (const auto& sec : navigation.sections(tools)) {
        GroupEntry entry;
        entry.group = sec.group;
        for (const auto& item : sec.items) {
            if (!item.visible) continue;
            const auto tool = tools.findTool(item.toolId);
            if (!tool) continue;
            entry.tools.append(*tool);
            m_toolToGroup.insert(tool->id, sec.group.id);
        }
        if (!entry.tools.isEmpty()) {
            m_groups.append(std::move(entry));
        }
    }
    rebuildGroupButtons();
    retranslate();
    refreshTheme();
}

void TopNavBar::setCurrentPage(const QString& pageId)
{
    m_currentPageId = pageId;
    m_activeGroupId = m_toolToGroup.value(pageId);
    updateSelectionVisuals();
}

void TopNavBar::rebuildGroupButtons()
{
    for (auto* btn : m_groupButtons) {
        m_tabsLayout->removeWidget(btn);
        btn->hide();
        btn->deleteLater();
    }
    m_groupButtons.clear();

    for (const auto& entry : m_groups) {
        auto* btn = new QPushButton(m_tabsHost);
        const QString gid = entry.group.id;
        btn->setObjectName(QStringLiteral("topNavGroup_") + gid);
        btn->setProperty("groupId", gid);
        btn->setCheckable(true);
        btn->setFixedHeight(30);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setText(trGroup(entry.group.name));
        btn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        connect(btn, &QPushButton::clicked, this, [this, gid, btn] {
            btn->setChecked(!m_activeGroupId.isEmpty() && m_activeGroupId == gid);
            openGroupMenu(gid, btn);
        });
        m_tabsLayout->addWidget(btn);
        m_groupButtons.append(btn);
    }
}

void TopNavBar::openGroupMenu(const QString& groupId, QWidget* anchor)
{
    const GroupEntry* target = nullptr;
    for (const auto& g : m_groups) {
        if (g.group.id == groupId) {
            target = &g;
            break;
        }
    }
    if (!target || !anchor) return;

    if (m_activeMenu) {
        m_activeMenu->close();
    }
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setStyleSheet(ui::menuStyleSheet());
    for (const auto& tool : target->tools) {
        const QString tid = tool.id;
        QAction* act = menu->addAction(trTool(tool.name));
        act->setCheckable(true);
        act->setChecked(tid == m_currentPageId);
        connect(act, &QAction::triggered, this, [this, tid] { emit pageSelected(tid); });
    }
    m_activeMenu = menu;
    menu->popup(anchor->mapToGlobal(QPoint(0, anchor->height() + 4)));
}

void TopNavBar::openOverflowMenu()
{
    if (m_overflowGroupIds.isEmpty()) return;
    if (m_activeMenu) {
        m_activeMenu->close();
    }
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setStyleSheet(ui::menuStyleSheet());
    for (const QString& gid : m_overflowGroupIds) {
        for (const auto& g : m_groups) {
            if (g.group.id != gid) continue;
            QMenu* sub = menu->addMenu(trGroup(g.group.name));
            sub->setStyleSheet(menu->styleSheet());
            for (const auto& tool : g.tools) {
                const QString tid = tool.id;
                QAction* act = sub->addAction(trTool(tool.name));
                act->setCheckable(true);
                act->setChecked(tid == m_currentPageId);
                connect(act, &QAction::triggered, this, [this, tid] { emit pageSelected(tid); });
            }
            break;
        }
    }
    m_activeMenu = menu;
    menu->popup(m_moreBtn->mapToGlobal(QPoint(0, m_moreBtn->height() + 4)));
}

void TopNavBar::updateResponsiveOverflow()
{
    if (width() <= 0) return;

    m_overflowGroupIds.clear();
    if (m_groupButtons.isEmpty()) {
        m_moreBtn->setChecked(false);
        m_moreBtn->hide();
        return;
    }

    const auto* root = qobject_cast<QHBoxLayout*>(layout());
    const QMargins rm = root ? root->contentsMargins() : QMargins(18, 6, 18, 6);
    const int rSpacing = root ? root->spacing() : 8;
    const QMargins tm = m_tabsLayout ? m_tabsLayout->contentsMargins() : QMargins(4, 0, 4, 0);
    const int tSpacing = m_tabsLayout ? m_tabsLayout->spacing() : 4;

    const int fixedOverhead = rm.left() + rm.right() + tm.left() + tm.right()
        + m_homeBtn->sizeHint().width() + m_cmdBtn->sizeHint().width() + m_settingsBtn->sizeHint().width()
        + rSpacing * 3;
    const int moreReserve = m_moreBtn->sizeHint().width() + rSpacing;
    const int availTotal = std::max(0, width() - fixedOverhead);

    int totalNeeded = 0;
    for (int i = 0; i < m_groupButtons.size(); ++i) {
        totalNeeded += m_groupButtons.at(i)->sizeHint().width() + (i > 0 ? tSpacing : 0);
    }

    const bool needOverflow = (totalNeeded > availTotal);
    const int budget = needOverflow ? std::max(0, availTotal - moreReserve) : availTotal;

    int used = 0;
    bool overflowed = false;
    for (int i = 0; i < m_groupButtons.size(); ++i) {
        auto* btn = m_groupButtons.at(i);
        const int w = btn->sizeHint().width() + (used > 0 ? tSpacing : 0);
        if (!overflowed && used + w <= budget) {
            btn->show();
            used += w;
        } else {
            overflowed = true;
            btn->hide();
            m_overflowGroupIds.append(btn->property("groupId").toString());
        }
    }
    m_moreBtn->setVisible(!m_overflowGroupIds.isEmpty());
    m_moreBtn->setChecked(m_overflowGroupIds.contains(m_activeGroupId));
}

void TopNavBar::resizeEvent(QResizeEvent* event)
{
    QFrame::resizeEvent(event);
    updateResponsiveOverflow();
}

void TopNavBar::showEvent(QShowEvent* event)
{
    QFrame::showEvent(event);
    updateResponsiveOverflow();
}

void TopNavBar::retranslate()
{
    m_homeBtn->setText(tr("Home"));
    m_homeBtn->setAccessibleName(tr("Home"));
    m_moreBtn->setText(tr("More ▾"));
    m_moreBtn->setToolTip(tr("More categories"));
    m_moreBtn->setAccessibleName(tr("More categories"));
    m_cmdBtn->setText(tr("Ctrl+K"));
    m_cmdBtn->setToolTip(tr("Open Command Palette (Ctrl+K)"));
    m_cmdBtn->setAccessibleName(tr("Open Command Palette (Ctrl+K)"));
    m_settingsBtn->setToolTip(tr("Settings"));
    m_settingsBtn->setAccessibleName(tr("Settings"));
    for (int i = 0; i < m_groupButtons.size() && i < m_groups.size(); ++i) {
        const QString title = trGroup(m_groups.at(i).group.name);
        m_groupButtons.at(i)->setText(title);
        m_groupButtons.at(i)->setAccessibleName(title);
    }
    updateResponsiveOverflow();
}

void TopNavBar::updateSelectionVisuals()
{
    m_homeBtn->setChecked(m_currentPageId == QLatin1String("home"));
    m_settingsBtn->setChecked(m_currentPageId == QLatin1String("settings"));
    for (auto* btn : m_groupButtons) {
        btn->setChecked(!m_activeGroupId.isEmpty() && btn->property("groupId").toString() == m_activeGroupId);
    }
    m_moreBtn->setChecked(m_overflowGroupIds.contains(m_activeGroupId));
}

void TopNavBar::refreshTheme()
{
    const auto p = ui::activePalette();
    const auto m = ui::activeMetrics();
    const QColor hoverBg = theme::ThemeColorMath::blend(p.shellBg, p.textPrimary, 0.06);
    const int bw = std::max(1, m.borderWidth);

    setStyleSheet(QStringLiteral(
        "QFrame#shellTopNavBar { background: %1; border: none; border-bottom: %2px solid %3; }")
        .arg(p.shellBg.name())
        .arg(bw)
        .arg(p.border.name()));

    m_homeBtn->setFont(ui::headingFont(10, true));
    m_homeBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: transparent; color: %1; border: 1px solid transparent; border-bottom: 2px solid transparent; "
        "padding: 4px 10px; border-radius: %2px; }"
        "QPushButton:hover { background: %3; }"
        "QPushButton:focus { border: 1px solid %4; }"
        "QPushButton:checked { color: %4; border-bottom: 2px solid %4; }")
        .arg(p.textPrimary.name())
        .arg(m.radiusSm)
        .arg(hoverBg.name(), p.primary.name()));
    m_homeBtn->setIcon(dualStateIcon(ElaIconType::House, 13, p.textSecondary, p.primary));
    m_homeBtn->setIconSize(QSize(14, 14));

    const QString tabQss = QStringLiteral(
        "QPushButton { background: transparent; color: %1; border: 1px solid transparent; border-bottom: 2px solid transparent; "
        "padding: 4px 9px; font-size: 12px; }"
        "QPushButton:hover { background: %2; color: %3; border-radius: %4px; }"
        "QPushButton:focus { border: 1px solid %5; border-radius: %4px; }"
        "QPushButton:checked { color: %5; border-bottom: 2px solid %5; font-weight: 600; }")
        .arg(p.textSecondary.name(), hoverBg.name(), p.textPrimary.name())
        .arg(m.radiusSm)
        .arg(p.primary.name());
    for (auto* btn : m_groupButtons) {
        if (btn) btn->setStyleSheet(tabQss);
    }

    m_moreBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background: %1; color: %2; border: %3px solid %4; border-radius: %5px; padding: 3px 9px; font-size: 12px; }"
        "QToolButton:hover { background: %6; border-color: %7; color: %8; }"
        "QToolButton:focus { border: 2px solid %7; }"
        "QToolButton:checked { background: %9; color: %10; border-color: %7; font-weight: 600; }")
        .arg(p.surfaceBg.name(), p.textSecondary.name())
        .arg(bw)
        .arg(p.border.name())
        .arg(m.radiusSm)
        .arg(hoverBg.name(), p.primary.name(), p.textPrimary.name(), p.primaryTint.name(), p.primaryTintText.name()));

    m_cmdBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: %1; color: %2; border: %3px solid %4; border-radius: %5px; padding: 0 10px; font-size: 12px; }"
        "QPushButton:hover { background: %6; color: %7; border-color: %8; }"
        "QPushButton:focus { border: 2px solid %8; }")
        .arg(p.surfaceBg.name(), p.textSecondary.name())
        .arg(bw)
        .arg(p.border.name())
        .arg(m.radiusMd)
        .arg(hoverBg.name(), p.textPrimary.name(), p.primary.name()));
    m_cmdBtn->setIcon(ElaIcon::getInstance()->getElaIcon(ElaIconType::MagnifyingGlass, 12, p.textSecondary));
    m_cmdBtn->setIconSize(QSize(13, 13));

    m_settingsBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background: transparent; border: %1px solid transparent; border-radius: %2px; }"
        "QToolButton:hover { background: %3; }"
        "QToolButton:focus { border: 2px solid %5; }"
        "QToolButton:checked { background: %4; border-color: %5; }")
        .arg(bw)
        .arg(m.radiusSm)
        .arg(hoverBg.name(), p.primaryTint.name(), p.primary.name()));
    m_settingsBtn->setIcon(dualStateIcon(ElaIconType::Gear, 15, p.textSecondary, p.primary));
    m_settingsBtn->setIconSize(QSize(16, 16));
}

// ============================================================================
// ShellStatusBar (Obsidian Precision Workbench — 26px bottom IDE status bar)
// ============================================================================

ShellStatusBar::ShellStatusBar(QWidget* parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("shellStatusBar"));
    setFixedHeight(26);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(12, 0, 10, 0);
    layout->setSpacing(10);

    m_routeLabel = makePlainLabel(QString(), this);
    m_routeLabel->setObjectName(QStringLiteral("statusBarRoute"));
    layout->addWidget(m_routeLabel);
    layout->addStretch(1);
    m_toolsLabel = makePlainLabel(QString(), this);
    layout->addWidget(m_toolsLabel);

    ui::onThemeChanged(this, [this] { refreshTheme(); });
    retranslate();
    refreshTheme();
}

void ShellStatusBar::setContext(const QString& pageTitle, const int toolCount)
{
    m_pageTitle = pageTitle;
    m_toolCount = toolCount;
    m_routeLabel->setText(m_pageTitle.isEmpty() ? tr("Home") : m_pageTitle);
    m_toolsLabel->setText(tr("%1 tools").arg(m_toolCount));
}

void ShellStatusBar::retranslate()
{
    setContext(m_pageTitle, m_toolCount);
}

void ShellStatusBar::refreshTheme()
{
    const auto p = ui::activePalette();
    const auto m = ui::activeMetrics();
    const int bw = std::max(1, m.borderWidth);

    setStyleSheet(QStringLiteral(
        "QFrame#shellStatusBar { background: %1; border: none; border-top: %2px solid %3; }")
        .arg(p.wellBg.name())
        .arg(bw)
        .arg(p.border.name()));

    m_routeLabel->setStyleSheet(QStringLiteral("background: transparent; color: %1; font-size: 12px;").arg(p.textPrimary.name()));
    m_toolsLabel->setStyleSheet(QStringLiteral("background: transparent; color: %1; font-size: 12px;").arg(p.textMuted.name()));
}

// ============================================================================
// ShellTopBar (Breadcrumbs + Accent Dots)
// ============================================================================

ShellTopBar::ShellTopBar(QWidget* parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("shellTopBar"));
    setFixedHeight(40);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(16, 4, 16, 4);
    layout->setSpacing(6);

    m_crumbHomeBtn = new QToolButton(this);
    m_crumbHomeBtn->setObjectName(QStringLiteral("shellCrumbHome"));
    m_crumbHomeBtn->setAutoRaise(true);
    m_crumbHomeBtn->setCursor(Qt::PointingHandCursor);
    connect(m_crumbHomeBtn, &QToolButton::clicked, this, &ShellTopBar::homeRequested);
    layout->addWidget(m_crumbHomeBtn);

    m_crumbSep1 = makePlainLabel(QStringLiteral("/"), this);
    layout->addWidget(m_crumbSep1);

    m_crumbGroupLabel = makePlainLabel(QString(), this);
    layout->addWidget(m_crumbGroupLabel);

    m_crumbSep2 = makePlainLabel(QStringLiteral("/"), this);
    layout->addWidget(m_crumbSep2);

    m_crumbPageLabel = makePlainLabel(QString(), this);
    m_crumbPageLabel->setObjectName(QStringLiteral("shellCrumbCurrent"));
    QFont pageFont = m_crumbPageLabel->font();
    pageFont.setBold(true);
    m_crumbPageLabel->setFont(pageFont);
    layout->addWidget(m_crumbPageLabel);

    layout->addStretch(1);

    m_accentContainer = new QWidget(this);
    m_accentContainer->setObjectName(QStringLiteral("shellAccentDots"));
    m_accentLayout = new QHBoxLayout(m_accentContainer);
    m_accentLayout->setContentsMargins(0, 0, 6, 0);
    m_accentLayout->setSpacing(6);
    layout->addWidget(m_accentContainer);

    m_cmdBtn = new QPushButton(this);
    m_cmdBtn->setObjectName(QStringLiteral("shellCmdPaletteBtn"));
    m_cmdBtn->setCursor(Qt::PointingHandCursor);
    m_cmdBtn->setFixedHeight(26);
    connect(m_cmdBtn, &QPushButton::clicked, this, &ShellTopBar::commandPaletteRequested);
    layout->addWidget(m_cmdBtn);

    ui::onThemeChanged(this, [this] { refreshTheme(); });
    retranslate();
    refreshTheme();
}

void ShellTopBar::setShellMode(const QString& shell, const theme::ThemeManifest& manifest, const QString& activeAccentId)
{
    m_shell = shell;
    m_manifest = manifest;
    m_activeAccentId = activeAccentId;
    const bool visible = (m_shell != QLatin1String("classic") && m_shell != QLatin1String("top-nav"));
    setVisible(visible);
    setFixedHeight(m_shell == QLatin1String("workbench") ? 34 : 40);
    rebuildAccentDots();
    updateBreadcrumbVisuals();
    refreshTheme();
}

void ShellTopBar::setBreadcrumb(const QString& pageId, const QString& groupTitle, const QString& pageTitle)
{
    m_pageId = pageId;
    m_groupTitle = groupTitle;
    m_pageTitle = pageTitle;
    updateBreadcrumbVisuals();
}

void ShellTopBar::rebuildAccentDots()
{
    for (auto* btn : m_accentButtons) {
        m_accentLayout->removeWidget(btn);
        btn->hide();
        btn->deleteLater();
    }
    m_accentButtons.clear();

    const bool showDots = (m_shell != QLatin1String("classic") && m_shell != QLatin1String("top-nav"))
        && (m_manifest.accents.size() >= 2);
    m_accentContainer->setVisible(showDots);
    if (!showDots) return;

    const QString effectiveAccent = m_activeAccentId.isEmpty() ? m_manifest.accents.first().id : m_activeAccentId;

    for (const auto& preset : m_manifest.accents) {
        auto* dot = new AccentDotButton(m_accentContainer);
        dot->setObjectName(QStringLiteral("shellAccentDot_") + preset.id);
        const QString tip = preset.name.isEmpty() ? preset.id : preset.name;
        dot->setToolTip(ui::plainToolTip(tip));
        dot->setAccessibleName(tip);
        dot->setChecked(preset.id == effectiveAccent);
        dot->setProperty("accentId", preset.id);
        const QString aid = preset.id;
        connect(dot, &QToolButton::clicked, this, [this, aid] { emit accentSelected(aid); });
        m_accentLayout->addWidget(dot);
        m_accentButtons.append(dot);
    }
}

void ShellTopBar::resizeEvent(QResizeEvent* event)
{
    QFrame::resizeEvent(event);
    updateBreadcrumbVisuals();
}

void ShellTopBar::updateBreadcrumbVisuals()
{
    const int w = width();
    const bool onHome = m_pageId == QLatin1String("home") || m_pageId.isEmpty();
    const bool showGroup = !onHome && !m_groupTitle.isEmpty() && w >= 560;
    m_cmdBtn->setText(w < 560 ? tr("Ctrl+K") : tr("Search…  Ctrl+K"));
    m_crumbHomeBtn->setText(tr("Home"));
    m_crumbSep1->setVisible(!onHome);
    m_crumbGroupLabel->setVisible(showGroup);
    m_crumbGroupLabel->setText(m_groupTitle);
    m_crumbSep2->setVisible(showGroup);
    m_crumbPageLabel->setVisible(!onHome);

    // The page name takes what the other items leave and is shortened if need be.
    const auto* row = layout();
    int room = w - row->contentsMargins().left() - row->contentsMargins().right();
    for (int i = 0; i < row->count(); ++i) {
        const auto* item = row->itemAt(i)->widget();
        if (item && item != m_crumbPageLabel && !item->isHidden()) room -= item->sizeHint().width() + row->spacing();
    }
    m_crumbPageLabel->setText(m_crumbPageLabel->fontMetrics().elidedText(m_pageTitle, Qt::ElideRight, std::max(24, room - 8)));
    m_crumbPageLabel->setToolTip(m_crumbPageLabel->text() == m_pageTitle ? QString() : m_pageTitle);
}

void ShellTopBar::retranslate()
{
    m_crumbHomeBtn->setText(tr("Home"));
    m_crumbHomeBtn->setAccessibleName(tr("Home"));
    m_cmdBtn->setToolTip(tr("Open Command Palette (Ctrl+K)"));
    m_cmdBtn->setAccessibleName(tr("Open Command Palette (Ctrl+K)"));
    updateBreadcrumbVisuals();
}

void ShellTopBar::refreshTheme()
{
    const auto p = ui::activePalette();
    const auto m = ui::activeMetrics();
    const bool isDark = eTheme->getThemeMode() == ElaThemeType::Dark;
    const QColor barBg = (m_shell == QLatin1String("inset-canvas")) ? p.canvasBg : p.surfaceBg;
    const QColor hoverBg = theme::ThemeColorMath::blend(barBg, p.textPrimary, 0.06);
    const int bw = std::max(1, m.borderWidth);

    setStyleSheet(QStringLiteral(
        "QFrame#shellTopBar { background: %1; border: none; border-bottom: %2px solid %3; }")
        .arg(barBg.name())
        .arg(bw)
        .arg(p.border.name()));

    m_crumbHomeBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background: transparent; color: %1; border: 1px solid transparent; border-radius: %2px; padding: 3px 6px; font-weight: 500; }"
        "QToolButton:hover { background: %3; color: %4; }"
        "QToolButton:focus { border: 1px solid %5; }")
        .arg(p.textSecondary.name())
        .arg(m.radiusSm)
        .arg(hoverBg.name(), p.textPrimary.name(), p.primary.name()));

    const QString sepStyle = QStringLiteral("background: transparent; color: %1;").arg(p.textMuted.name());
    m_crumbSep1->setStyleSheet(sepStyle);
    m_crumbSep2->setStyleSheet(sepStyle);
    m_crumbGroupLabel->setStyleSheet(QStringLiteral("background: transparent; color: %1;").arg(p.textSecondary.name()));
    m_crumbPageLabel->setStyleSheet(QStringLiteral("background: transparent; color: %1;").arg(p.textPrimary.name()));

    m_cmdBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: %1; color: %2; border: %3px solid %4; border-radius: %5px; padding: 0 10px; font-size: 12px; }"
        "QPushButton:hover { background: %6; color: %7; border-color: %8; }"
        "QPushButton:focus { border: 2px solid %8; }")
        .arg(p.wellBg.name(), p.textSecondary.name())
        .arg(bw)
        .arg(p.border.name())
        .arg(m.radiusMd)
        .arg(hoverBg.name(), p.textPrimary.name(), p.primary.name()));
    m_cmdBtn->setIcon(ElaIcon::getInstance()->getElaIcon(ElaIconType::MagnifyingGlass, 12, p.textSecondary));
    m_cmdBtn->setIconSize(QSize(13, 13));

    const QString effectiveAccent = m_activeAccentId.isEmpty() && !m_manifest.accents.isEmpty()
        ? m_manifest.accents.first().id
        : m_activeAccentId;
    for (int i = 0; i < m_accentButtons.size() && i < m_manifest.accents.size(); ++i) {
        auto* dot = static_cast<AccentDotButton*>(m_accentButtons.at(i));
        const auto& preset = m_manifest.accents.at(i);
        const QColor fill = isDark ? preset.dark : preset.light;
        const QColor checkFg = theme::ThemeColorMath::contrastRatio(Qt::white, fill)
                >= theme::ThemeColorMath::contrastRatio(QColor(0x14, 0x14, 0x18), fill)
            ? QColor(Qt::white)
            : QColor(0x14, 0x14, 0x18);
        dot->setChecked(preset.id == effectiveAccent);
        dot->setColors(fill, p.textPrimary, checkFg);
    }
}
