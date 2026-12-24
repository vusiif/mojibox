#include "ProgressGalleryPage.h"

#include "ToolFrame.h"
#include "fun_progress/FunProgressBar.h"
#include "fun_progress/FunProgressCatalog.h"
#include "services/AppSettings.h"

#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaScrollArea.h>

#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollBar>
#include <QVBoxLayout>
#include <algorithm>
#include <array>

namespace progress_gallery {

namespace {
constexpr std::array<ui::FunProgressCategory, 7> kCategories = {{
    ui::FunProgressCategory::ClassicGag,
    ui::FunProgressCategory::Physics,
    ui::FunProgressCategory::FourthWall,
    ui::FunProgressCategory::Workplace,
    ui::FunProgressCategory::Arcade,
    ui::FunProgressCategory::Meta,
    ui::FunProgressCategory::Optical,
}};
} // namespace

ProgressGalleryPage::ProgressGalleryPage(QWidget* parent, AppSettings* settings)
    : ToolPage(parent),
      m_settings(settings)
{
    setObjectName(QStringLiteral("progressGalleryPage"));
    m_frame = new ui::ToolFrame(this);
    m_scroll = findChild<ElaScrollArea*>(Qt::FindDirectChildrenOnly);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->installEventFilter(this);

    m_pauseAllBtn = ui::flatButton(this, "progressGalleryPauseAll", ElaIconType::Pause);
    m_replayAllBtn = ui::flatButton(this, "progressGalleryReplayAll", ElaIconType::ArrowRotateLeft);
    m_randomDefaultBtn = ui::flatButton(this, "progressGalleryRandomDefault", ElaIconType::Shuffle);
    m_frame->addAction(m_pauseAllBtn);
    m_frame->addAction(m_replayAllBtn);
    m_frame->addAction(m_randomDefaultBtn);

    auto* content = m_frame->content();
    auto* filters = new QHBoxLayout;
    filters->setSpacing(8);
    m_search = new ElaLineEdit(content);
    m_search->setObjectName(QStringLiteral("progressGallerySearch"));
    m_search->setMinimumWidth(120);
    m_search->setClearButtonEnabled(true);
    m_category = new ElaComboBox(content);
    m_category->setObjectName(QStringLiteral("progressGalleryCategory"));
    m_category->setMinimumWidth(150);
    for (size_t i = 0; i <= kCategories.size(); ++i) m_category->addItem(QString());
    m_countLabel = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, content);
    m_countLabel->setWordWrap(false);
    filters->addWidget(m_search, 1);
    filters->addWidget(m_category);
    filters->addWidget(m_countLabel);
    m_frame->body()->addLayout(filters);

    m_gridHost = new QWidget(content);
    m_gridHost->setMinimumWidth(0);
    m_grid = new QGridLayout(m_gridHost);
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setSpacing(12);
    m_frame->body()->addWidget(m_gridHost);
    m_frame->body()->addStretch(1);

    buildCards();

    connect(m_search, &QLineEdit::textChanged, this, &ProgressGalleryPage::applyFilters);
    connect(m_category, &QComboBox::currentIndexChanged, this, &ProgressGalleryPage::applyFilters);
    connect(m_pauseAllBtn, &QPushButton::clicked, this, [this] {
        m_allPaused = !m_allPaused;
        for (auto& entry : m_cards) {
            if (entry.bar) entry.bar->setPaused(m_allPaused);
        }
        retranslate();
    });
    connect(m_replayAllBtn, &QPushButton::clicked, this, [this] {
        for (auto& entry : m_cards) {
            if (entry.bar) entry.bar->replay();
        }
    });
    connect(m_randomDefaultBtn, &QPushButton::clicked, this, [this] { useStyle(QStringLiteral("random")); });

    if (m_scroll && m_scroll->verticalScrollBar()) {
        connect(m_scroll->verticalScrollBar(), &QScrollBar::valueChanged,
                this, &ProgressGalleryPage::updateViewportCulling);
    }
    ui::onProgressBarStyleChanged(this, [this] { syncUseButtons(); });

    retranslate();
    applyFilters();
}

void ProgressGalleryPage::useStyle(const QString& style)
{
    if (m_settings) m_settings->setProgressBarStyle(style);
    else ui::setProgressBarStyle(style);
    syncUseButtons();
}

void ProgressGalleryPage::buildCards()
{
    const auto& styles = ui::allFunProgressStyles();
    m_cards.reserve(styles.size());

    for (const auto& info : styles) {
        CardEntry entry;
        entry.info = info;
        entry.card = ui::makeCard(m_gridHost);
        entry.card->setObjectName(QStringLiteral("funCard_%1").arg(info.id));
        entry.card->setMinimumWidth(0);
        entry.card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

        auto* box = new QVBoxLayout(entry.card);
        box->setContentsMargins(14, 12, 14, 12);
        box->setSpacing(8);

        // Top row: Index badge + Title + Hint
        auto* headRow = new QHBoxLayout;
        headRow->setSpacing(8);
        entry.badge = ui::label(QStringLiteral("%1").arg(info.index, 2, 10, QLatin1Char('0')),
                                ui::kNoteSize, ui::Tone::Secondary, entry.card);
        entry.badge->setFont(ui::monoFont(ui::kNoteSize));
        entry.badge->setWordWrap(false);
        headRow->addWidget(entry.badge, 0);

        entry.title = ui::label({}, ui::kSectionSize, ui::Tone::Primary, entry.card);
        headRow->addWidget(entry.title, 1);

        if (info.interactionHint && info.interactionHint[0]) {
            entry.hint = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, entry.card);
            entry.hint->setWordWrap(false);
            headRow->addWidget(entry.hint, 0);
        }
        box->addLayout(headRow);

        entry.subtitle = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, entry.card);
        box->addWidget(entry.subtitle);

        // Interactive Stage
        entry.bar = new ui::FunProgressBar(entry.card, ui::FunProgressBar::DisplayMode::Stage);
        entry.bar->setObjectName(QStringLiteral("funStage_%1").arg(info.id));
        entry.bar->setStyleOverride(info.id);
        entry.bar->setMinimumHeight(info.tallStage ? 186 : 164);
        entry.bar->setMaximumHeight(info.tallStage ? 196 : 172);
        box->addWidget(entry.bar);

        // Status & Pct Row
        auto* statusRow = new QHBoxLayout;
        statusRow->setSpacing(8);
        entry.statusLabel = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, entry.card);
        entry.statusLabel->setWordWrap(true);
        entry.pctLabel = ui::label({}, ui::kNoteSize, ui::Tone::Primary, entry.card);
        entry.pctLabel->setFont(ui::monoFont(ui::kNoteSize));
        entry.pctLabel->setWordWrap(false);
        entry.pctLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        statusRow->addWidget(entry.statusLabel, 1);
        statusRow->addWidget(entry.pctLabel, 0);
        box->addLayout(statusRow);

        // Controls row
        auto* controls = new QHBoxLayout;
        controls->setSpacing(4);

        const QString actLbl = entry.bar->actionLabel();
        if (!actLbl.isEmpty()) {
            entry.actionBtn = ui::flatButton(entry.card, "funAction", ElaIconType::None, ui::FlatKind::Outline);
            if (entry.bar->isActionHold()) {
                connect(entry.actionBtn, &QPushButton::pressed, entry.bar, [bar = entry.bar] {
                    bar->setActionHeld(true);
                });
                connect(entry.actionBtn, &QPushButton::released, entry.bar, [bar = entry.bar] {
                    bar->setActionHeld(false);
                });
            } else {
                connect(entry.actionBtn, &QPushButton::clicked, entry.bar, &ui::FunProgressBar::triggerAction);
            }
            controls->addWidget(entry.actionBtn);
        }

        entry.replayBtn = ui::flatButton(entry.card, "funReplay", ElaIconType::ArrowRotateLeft);
        connect(entry.replayBtn, &QPushButton::clicked, entry.bar, &ui::FunProgressBar::replay);
        controls->addWidget(entry.replayBtn);
        controls->addStretch();

        entry.useBtn = ui::flatButton(entry.card, "funUse");
        connect(entry.useBtn, &QPushButton::clicked, this, [this, id = info.id] { useStyle(id); });
        controls->addWidget(entry.useBtn);
        box->addLayout(controls);

        connect(entry.bar, &ui::FunProgressBar::statusUpdated, this,
                [st = entry.statusLabel, pc = entry.pctLabel, bar = entry.bar] {
                    const QString s = bar->statusText();
                    if (st->text() != s) st->setText(s);
                    const QString p = bar->pctText();
                    if (pc->text() != p) pc->setText(p);
                });

        entry.statusLabel->setText(entry.bar->statusText());
        entry.pctLabel->setText(entry.bar->pctText());
        m_cards.append(entry);
    }
}

void ProgressGalleryPage::applyFilters()
{
    const QString query = m_search ? m_search->text().trimmed().toLower() : QString();
    int visibleCount = 0;

    for (auto& entry : m_cards) {
        bool ok = true;
        if (const int category = m_category->currentIndex(); category > 0) {
            ok = entry.info.category == kCategories[static_cast<size_t>(category - 1)];
        }
        if (ok && !query.isEmpty()) {
            const QString hay = (entry.info.id + QLatin1Char(' ')
                + ui::localizedFunProgressName(entry.info) + QLatin1Char(' ')
                + ui::localizedFunProgressSubtitle(entry.info) + QLatin1Char(' ')
                + QString::number(entry.info.index)).toLower();
            ok = hay.contains(query);
        }
        entry.filteredIn = ok;
        if (entry.card) entry.card->setVisible(ok);
        if (ok) ++visibleCount;
    }

    if (m_countLabel) {
        m_countLabel->setText(tr("%1 / %2").arg(visibleCount).arg(m_cards.size()));
    }
    m_lastColumns = 0; // force relayout
    relayoutGrid();
    updateViewportCulling();
}

void ProgressGalleryPage::relayoutGrid()
{
    if (!m_grid) return;
    const int cols = m_scroll->viewport()->width() - 2 * ui::activeDensity().margin >= 640 ? 2 : 1;
    if (cols == m_lastColumns && m_grid->count() > 0) return;
    m_lastColumns = cols;

    while (auto* item = m_grid->takeAt(0)) {
        delete item;
    }
    int slot = 0;
    for (auto& entry : m_cards) {
        if (!entry.filteredIn || !entry.card) continue;
        m_grid->addWidget(entry.card, slot / cols, slot % cols);
        ++slot;
    }
    for (int c = 0; c < 2; ++c) {
        m_grid->setColumnStretch(c, c < cols ? 1 : 0);
    }
}

void ProgressGalleryPage::updateViewportCulling()
{
    if (!m_scroll || !m_scroll->viewport()) return;
    const QRect vpRect(QPoint(0, 0), m_scroll->viewport()->size());
    const QRect expanded = vpRect.adjusted(0, -180, 0, 180);
    const bool pageVisible = isVisible();

    for (auto& entry : m_cards) {
        if (!entry.bar || !entry.card) continue;
        if (!pageVisible || !entry.filteredIn) {
            entry.bar->setViewportVisible(false);
            continue;
        }
        const QPoint topLeft = entry.card->mapTo(m_scroll->viewport(), QPoint(0, 0));
        const QRect cardRect(topLeft, entry.card->size());
        entry.bar->setViewportVisible(cardRect.intersects(expanded));
    }
}

void ProgressGalleryPage::syncUseButtons()
{
    const QString active = ui::progressBarStyle();
    const auto show = [](QPushButton* button, const bool on, const ElaIconType::IconName icon) {
        button->setEnabled(!on);
        ui::setFlatIcon(button, on ? ElaIconType::Check : icon);
    };
    for (auto& entry : m_cards) {
        const bool used = active == entry.info.id;
        entry.useBtn->setText(used ? tr("In use") : tr("Use in Toolbox"));
        show(entry.useBtn, used, ElaIconType::None);
    }
    const bool random = active == QLatin1String("random");
    m_randomDefaultBtn->setText(random ? tr("Using a random one") : tr("Use a random one"));
    show(m_randomDefaultBtn, random, ElaIconType::Shuffle);
}

void ProgressGalleryPage::retranslate()
{
    m_frame->setTitle(tr("Fun Progress Gallery"), tr("%1 playful progress bars to click and drag. The one you choose is shown in Toolbox while you wait.").arg(m_cards.size()));
    m_search->setPlaceholderText(tr("Search by name or number..."));
    m_pauseAllBtn->setText(m_allPaused ? tr("Resume All") : tr("Pause All"));
    ui::setFlatIcon(m_pauseAllBtn, m_allPaused ? ElaIconType::Play : ElaIconType::Pause);
    m_replayAllBtn->setText(tr("Replay All"));
    m_category->setItemText(0, tr("All kinds"));
    for (size_t i = 0; i < kCategories.size(); ++i)
        m_category->setItemText(static_cast<int>(i) + 1, ui::localizedFunCategoryName(kCategories[i]));

    for (auto& entry : m_cards) {
        entry.title->setText(ui::localizedFunProgressName(entry.info));
        entry.subtitle->setText(ui::localizedFunProgressSubtitle(entry.info));
        if (entry.hint) entry.hint->setText(ui::localizedFunProgressHint(entry.info));
        if (entry.actionBtn) entry.actionBtn->setText(entry.bar->actionLabel());
        entry.replayBtn->setText(tr("Replay"));
    }
    syncUseButtons();
}

void ProgressGalleryPage::showEvent(QShowEvent* event)
{
    ToolPage::showEvent(event);
    relayoutGrid();
    updateViewportCulling();
}

void ProgressGalleryPage::hideEvent(QHideEvent* event)
{
    ToolPage::hideEvent(event);
    updateViewportCulling();
}

bool ProgressGalleryPage::eventFilter(QObject* watched, QEvent* event)
{
    if (m_scroll && watched == m_scroll->viewport() && event->type() == QEvent::Resize) {
        relayoutGrid();
        updateViewportCulling();
    }
    return ToolPage::eventFilter(watched, event);
}

} // namespace progress_gallery
