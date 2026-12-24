#include "ToolFrame.h"
#include <ElaComboBox.h>
#include <ElaIcon.h>
#include <ElaLineEdit.h>
#include <ElaPushButton.h>
#include <ElaScrollArea.h>
#include <ElaSpinBox.h>
#include <QBoxLayout>
#include <QButtonGroup>
#include <QClipboard>
#include <QAbstractScrollArea>
#include <QDateTimeEdit>
#include <QEvent>
#include <QFormLayout>
#include <QGraphicsOpacityEffect>
#include <QGuiApplication>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScrollBar>
#include <QToolButton>
#include <QToolTip>

namespace {
// Qt lays out parts with wrapped text by their preferred height only. Text boxes prefer none
// here, so without this such a part gets less than its minimum and its rows are squashed.
class PartLayout final : public QVBoxLayout {
public:
    using QVBoxLayout::QVBoxLayout;
    [[nodiscard]] int heightForWidth(const int width) const override {
        const int preferred = QVBoxLayout::heightForWidth(width);
        if (m_measuring) return preferred;  // minimumHeightForWidth() asks here first
        m_measuring = true;
        const int minimum = minimumHeightForWidth(width);
        m_measuring = false;
        return qMax(preferred, minimum);
    }

private:
    mutable bool m_measuring = false;
};

// Below this width of the middle part, two panes do not fit side by side.
constexpr int kSplitWidth = 620;
constexpr int kIconSize = 14;
// In milliseconds: long enough to see where something comes from, too short to wait for.
constexpr int kSlideTime = 160, kFadeTime = 130;
// Of opened options, in pixels.
constexpr int kSeenAtLeast = 120;

void paintIcon(QAbstractButton* button)
{
    const auto icon = static_cast<ElaIconType::IconName>(button->property("tbIcon").toInt());
    if (icon == ElaIconType::None) { button->setIcon({}); return; }
    // The style sheet cannot set a gap between icon and text, so the picture carries it.
    const int gap = button->text().isEmpty() ? 0 : 6;
    const QSize size(kIconSize + gap, kIconSize);
    const qreal scale = button->devicePixelRatioF();
    QPixmap picture(size * scale);
    picture.setDevicePixelRatio(scale);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    ElaIcon::getInstance()->getElaIcon(icon, qRound(kIconSize * scale), ui::activePalette().textSecondary)
        .paint(&painter, QRect(0, 0, kIconSize, kIconSize));
    painter.end();
    button->setIconSize(size);
    button->setIcon(picture);
}

void bindIcon(QAbstractButton* button, const ElaIconType::IconName icon)
{
    button->setProperty("tbIcon", static_cast<int>(icon));
    paintIcon(button);
    ui::onThemeChanged(button, [button] { paintIcon(button); });
}
}

QPushButton* ui::flatButton(QWidget* parent, const char* name, const ElaIconType::IconName icon, const FlatKind kind)
{
    auto* button = new QPushButton(parent);
    button->setObjectName(name);
    button->setProperty("tbKind", kind == FlatKind::Quiet ? "quiet" : "outline");
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::TabFocus);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    bindIcon(button, icon);
    return button;
}

QPushButton* ui::menuButton(QWidget* parent, const char* name, const ElaIconType::IconName icon)
{
    auto* button = flatButton(parent, name, icon);
    button->setMenu(themedMenu(button));
    return button;
}

void ui::setFlatIcon(QPushButton* button, const ElaIconType::IconName icon)
{
    button->setProperty("tbIcon", static_cast<int>(icon));
    paintIcon(button);
}

QMenu* ui::themedMenu(QWidget* parent)
{
    auto* menu = new QMenu(parent);
    menu->setStyleSheet(menuStyleSheet());
    onThemeChanged(menu, [menu] { menu->setStyleSheet(menuStyleSheet()); });
    return menu;
}

ui::Segmented::Segmented(QWidget* parent) : QFrame(parent), m_group(new QButtonGroup(this)), m_layout(new QHBoxLayout(this))
{
    setProperty("tbSegments", true);
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_layout->setContentsMargins(2, 2, 2, 2);
    m_layout->setSpacing(2);
    connect(m_group, &QButtonGroup::idToggled, this, [this](const int id, const bool checked) {
        if (checked && onChanged) onChanged(id);
    });
}

QPushButton* ui::Segmented::add(const char* name)
{
    auto* button = new QPushButton(this);
    button->setObjectName(name);
    button->setProperty("tbKind", "segment");
    button->setCheckable(true);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::TabFocus);
    const auto id = static_cast<int>(m_group->buttons().size());
    button->setChecked(id == 0);
    m_group->addButton(button, id);
    m_layout->addWidget(button);
    return button;
}

QPushButton* ui::Segmented::button(const int index) const { return static_cast<QPushButton*>(m_group->button(index)); }
void ui::Segmented::setText(const int index, const QString& text) { m_group->button(index)->setText(text); }
void ui::Segmented::setCurrent(const int index) { m_group->button(index)->setChecked(true); }
int ui::Segmented::current() const { return m_group->checkedId(); }

QVBoxLayout* ui::makeRows(QWidget* part) { return new PartLayout(part); }

void ui::crossFade(QWidget* area, const std::function<void()>& change)
{
    if (!area->isVisible() || !animationsOn()) { change(); return; }
    // From the window, because the area itself does not paint its background.
    auto* window = area->window();
    const auto before = window->grab(QRect(area->mapTo(window, QPoint()), area->size()));
    // One that is still fading is in the new picture already.
    qDeleteAll(area->findChildren<QLabel*>("fadingPicture", Qt::FindDirectChildrenOnly));
    change();
    auto* picture = new QLabel(area);
    picture->setObjectName("fadingPicture");
    picture->setAttribute(Qt::WA_TransparentForMouseEvents);
    picture->setPixmap(before);
    picture->setGeometry(QRect(QPoint(), before.deviceIndependentSize().toSize()));
    auto* opacity = new QGraphicsOpacityEffect(picture);
    picture->setGraphicsEffect(opacity);
    picture->show();
    picture->raise();
    auto* fade = new QPropertyAnimation(opacity, "opacity", picture);
    fade->setDuration(kFadeTime);
    fade->setStartValue(1.0);
    fade->setEndValue(0.0);
    QObject::connect(fade, &QPropertyAnimation::finished, picture, &QObject::deleteLater);
    fade->start();
}

// Shows the upper part of the box, which keeps its full height so that nothing in it is squeezed.
class ui::MoreOptions::Clip final : public QWidget {
public:
    explicit Clip(QWidget* parent) : QWidget(parent), box(new QWidget(this)) {}
    [[nodiscard]] QSize minimumSizeHint() const override { return {box->layout() ? box->layout()->totalMinimumSize().width() : 0, 0}; }
    [[nodiscard]] QSize sizeHint() const override { return minimumSizeHint(); }
    [[nodiscard]] int fullHeight() const
    {
        const auto* layout = box->layout();
        if (!layout) return 0;
        // Text boxes have a minimum height only.
        const int least = layout->totalMinimumSize().height();
        return layout->hasHeightForWidth() ? layout->totalHeightForWidth(width()) : qMax(least, layout->totalSizeHint().height());
    }
    void fit()
    {
        const int full = fullHeight();
        box->setGeometry(0, 0, width(), full);
        setFixedHeight(qRound(full * part));
    }
    QWidget* box;
    double part = 0;

protected:
    void resizeEvent(QResizeEvent*) override { fit(); }
    bool event(QEvent* event) override
    {
        if (event->type() == QEvent::LayoutRequest) { updateGeometry(); fit(); }
        return QWidget::event(event);
    }
};

ui::MoreOptions::MoreOptions(QWidget* parent) : QWidget(parent), m_clip(new Clip(this)), m_box(m_clip->box), m_slide(new QVariantAnimation(this))
{
    auto* layout = new PartLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    m_toggle = flatButton(this, "moreOptions", ElaIconType::ChevronRight);
    m_toggle->setCheckable(true);
    m_clip->hide();
    layout->addWidget(m_toggle, 0, Qt::AlignLeft);
    layout->addWidget(m_clip);
    m_slide->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_slide, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) { setPart(value.toDouble()); });
    connect(m_toggle, &QPushButton::toggled, this, [this](const bool open) {
        setFlatIcon(m_toggle, open ? ElaIconType::ChevronDown : ElaIconType::ChevronRight);
        slide(open);
    });
    refresh();
}

void ui::MoreOptions::slide(const bool open)
{
    m_slide->stop();
    const double target = open ? 1 : 0;
    if (!m_toggle->isVisible() || !animationsOn()) { setPart(target); return; }
    m_slide->setDuration(kSlideTime);
    m_slide->setStartValue(m_part);
    m_slide->setEndValue(target);
    m_slide->start();
}

void ui::MoreOptions::setPart(const double part)
{
    const bool growing = part > m_part;
    m_part = m_clip->part = part;
    m_clip->setVisible(part > 0);
    if (m_row) syncPlaced();
    m_clip->fit();
    settlePage(this);
    if (!growing) return;
    // Near the lower end of a page that scrolls, the click must not seem to do nothing.
    QScrollArea* area = nullptr;
    for (auto* w = parentWidget(); w && !area; w = w->parentWidget()) area = qobject_cast<QScrollArea*>(w);
    if (!area || !m_clip->isVisible()) return;
    const int needed = m_clip->mapTo(area->viewport(), QPoint(0, qMin(m_clip->height(), kSeenAtLeast))).y() - area->viewport()->height();
    if (needed > 0) area->verticalScrollBar()->setValue(area->verticalScrollBar()->value() + needed);
}

void ui::MoreOptions::placeButton(QHBoxLayout* row, const int index)
{
    layout()->removeWidget(m_toggle);
    row->insertWidget(index, m_toggle);
    m_row = row->parentWidget();
    m_toggle->setParent(m_row);
    m_toggle->setVisible(m_offered);
    m_row->installEventFilter(this);
    syncPlaced();
}

void ui::MoreOptions::setVisible(const bool visible)
{
    m_offered = visible;
    if (!m_row) { QWidget::setVisible(visible); return; }
    m_toggle->setVisible(visible);
    syncPlaced();
}

void ui::MoreOptions::syncPlaced() { QWidget::setVisible(m_offered && m_part > 0 && !m_row->isHidden()); }

bool ui::MoreOptions::eventFilter(QObject* watched, QEvent* event)
{
    // Options without the button that closes them would be stuck on the page.
    if (watched == m_row && (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent)) syncPlaced();
    return QWidget::eventFilter(watched, event);
}

void ui::MoreOptions::setModified(const bool modified)
{
    if (m_modified == modified) return;
    m_modified = modified;
    refresh();
}

void ui::MoreOptions::setExpanded(const bool expanded) { m_toggle->setChecked(expanded); }

void ui::MoreOptions::setTitle(const QString& title) { m_title = title; refresh(); }

void ui::MoreOptions::refresh()
{
    if (m_title.isEmpty()) m_toggle->setText(m_modified ? tr("More options (changed)") : tr("More options"));
    else m_toggle->setText(m_modified ? tr("%1 (changed)").arg(m_title) : m_title);
}

void ui::MoreOptions::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) refresh();
}

ui::Pane ui::makePane(QWidget* parent)
{
    Pane pane;
    pane.widget = new QWidget(parent);
    pane.body = new PartLayout(pane.widget);
    pane.body->setContentsMargins(0, 0, 0, 0);
    pane.body->setSpacing(6);
    pane.header = new QHBoxLayout;
    pane.header->setSpacing(4);
    pane.title = label({}, kSectionSize, Tone::Primary, pane.widget);
    pane.title->setWordWrap(false);
    pane.header->addWidget(pane.title);
    pane.header->addStretch();
    // Keeps headings of neighbouring panes level when only one has buttons.
    pane.title->setProperty("tbPaneTitle", true);
    pane.title->setMinimumHeight(activeDensity().control);
    pane.body->addLayout(pane.header);
    return pane;
}

QFormLayout* ui::makeForm()
{
    auto* form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8);
    return form;
}

QLabel* ui::valueLabel(QWidget* parent, const int pointSize, const bool bold)
{
    auto* value = label({}, pointSize, Tone::Primary, parent);
    if (bold) {
        auto font = value->font();
        font.setBold(true);
        value->setFont(font);
    }
    value->setTextFormat(Qt::PlainText);
    value->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return value;
}

ui::ToolFrame::ToolFrame(QWidget* page, QWidget* pages) : QObject(page), m_page(page)
{
    auto* outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    m_header = new QWidget(page);
    m_headerRows = new QVBoxLayout(m_header);
    m_titleRow = new QHBoxLayout;
    m_titleRow->setSpacing(4);
    m_title = label({}, kTitleSize, Tone::Primary, m_header);
    m_title->setObjectName("toolTitle");
    m_title->setWordWrap(false);
    const auto titleFont = [title = m_title] { title->setFont(headingFont(kTitleSize)); };
    titleFont();
    onThemeChanged(m_title, titleFont);
    m_help = new QToolButton(m_header);
    m_help->setObjectName("toolHelp");
    m_help->setProperty("tbKind", "quiet");
    m_help->setFocusPolicy(Qt::TabFocus);
    m_help->setCursor(Qt::PointingHandCursor);
    bindIcon(m_help, ElaIconType::CircleQuestion);
    // A click shows the help too: touch screens and keyboards cannot hover.
    connect(m_help, &QToolButton::clicked, this, [this] {
        QToolTip::showText(m_help->mapToGlobal(QPoint(0, m_help->height())), m_help->toolTip(), m_help);
    });
    m_actions = new QHBoxLayout;
    m_actions->setSpacing(8);
    m_titleRow->addWidget(m_title);
    m_titleRow->addWidget(m_help);
    m_titleRow->addStretch(1);
    m_titleRow->addLayout(m_actions);
    m_modeRow = new QHBoxLayout;
    m_headerRows->addLayout(m_titleRow);
    m_headerRows->addLayout(m_modeRow);
    outer->addWidget(m_header);

    if (pages) outer->addWidget(pages, 1);
    else {
        auto* scroll = new ElaScrollArea(page);
        styleToolScrollArea(scroll);
        m_content = new QWidget(scroll);
        scroll->setWidget(m_content);
        m_content->setAutoFillBackground(false);
        scroll->viewport()->setAutoFillBackground(false);
        m_body = new QVBoxLayout(m_content);
        outer->addWidget(scroll, 1);
    }

    m_footer = new QFrame(page);
    m_footer->setProperty("tbFooter", true);
    m_footerRows = new QVBoxLayout(m_footer);
    m_footerRows->setSpacing(6);
    m_footerRow = new QHBoxLayout;
    m_footerRow->setSpacing(8);
    m_status = label({}, kBodySize, Tone::Secondary, m_footer);
    m_status->setObjectName("statusLabel");
    // A long path must not widen the page.
    m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_statusLines = new QVBoxLayout;
    m_statusLines->setSpacing(2);
    m_statusLines->addWidget(m_status);
    m_footerRow->addLayout(m_statusLines, 1);
    m_footerRows->addLayout(m_footerRow);
    outer->addWidget(m_footer);
    m_footer->hide();

    page->installEventFilter(this);
    if (m_content) m_content->installEventFilter(this);
    onThemeChanged(this, [this] { applyDensity(); });
    applyDensity();
}

void ui::ToolFrame::setTitle(const QString& title, const QString& help)
{
    m_title->setText(title);
    m_help->setToolTip(help);
    m_help->setAccessibleName(help);
    m_help->setVisible(!help.isEmpty());
    arrange();
}

void ui::ToolFrame::setMode(QWidget* mode)
{
    m_mode = mode;
    m_titleRow->insertSpacing(2, 8);
    m_titleRow->insertWidget(3, mode);
    m_modeRow->addStretch(1);
}

QVBoxLayout* ui::ToolFrame::addMode(const char* name)
{
    if (!m_modes) {
        m_modes = new Segmented(m_header);
        m_modes->setObjectName("toolModes");
        setMode(m_modes);
        m_modes->onChanged = [this](const int mode) {
            crossFade(m_content, [this, mode] {
                for (int i = 0; i < m_modeParts.size(); ++i) if (i != mode) m_modeParts[i]->hide();
                if (mode < m_modeParts.size()) setVisibleInPage(m_modeParts[mode], true);
            });
            if (onModeChanged) onModeChanged(mode);
        };
    }
    m_modes->add(name);
    auto* part = new QWidget(m_content);
    part->setVisible(m_modeParts.isEmpty());
    m_modeParts << part;
    m_body->addWidget(part, 1);
    auto* layout = new PartLayout(part);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(activeDensity().gap);
    return layout;
}

void ui::ToolFrame::addAction(QWidget* action) { m_actions->addWidget(action); }

QBoxLayout* ui::ToolFrame::addSplit(QWidget* first, QWidget* second, const int firstStretch, const int secondStretch)
{
    return addSplit(m_body, {{first, firstStretch}, {second, secondStretch}});
}

QBoxLayout* ui::ToolFrame::addSplit(QVBoxLayout* into, const std::initializer_list<std::pair<QWidget*, int>> parts, const int stretch)
{
    auto* split = new QBoxLayout(QBoxLayout::TopToBottom);
    for (const auto& [part, width] : parts) split->addWidget(part, width);
    split->setSpacing(activeDensity().gap);
    into->addLayout(split, stretch);
    m_splits << split;
    return split;
}

void ui::ToolFrame::setStatus(const QString& text, const Tone tone)
{
    m_status->setText(text);
    setTone(m_status, tone);
    m_footer->setVisible(m_hasFooterButton || !text.isEmpty());
}

void ui::ToolFrame::copy(const QString& text)
{
    if (text.isEmpty()) return;
    auto* clipboard = QGuiApplication::clipboard();
    clipboard->setText(text);
    // Windows refuses the text while another program holds the clipboard.
    if (clipboard->ownsClipboard()) setStatus(tr("Copied to clipboard"), Tone::Success);
    else setStatus(tr("Another program is using the clipboard. Try again."), Tone::Danger);
}

void ui::ToolFrame::addStatusLine(QLabel* line)
{
    line->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_statusLines->addWidget(line);
}

void ui::ToolFrame::addFooterButton(QWidget* button)
{
    m_footerRow->addWidget(button);
    m_hasFooterButton = true;
    m_footer->show();
}

void ui::ToolFrame::addProgress(QWidget* progress) { m_footerRows->insertWidget(0, progress); }

void ui::ToolFrame::applyDensity()
{
    const auto density = activeDensity();
    m_headerRows->setContentsMargins(density.margin, density.margin, density.margin, 0);
    m_headerRows->setSpacing(4);
    if (m_body) {
        m_body->setContentsMargins(density.margin, density.gap, density.margin, density.margin);
        m_body->setSpacing(density.gap);
    }
    m_footerRows->setContentsMargins(density.margin, 6, density.margin, 6);
    for (auto* split : m_splits) split->setSpacing(density.gap);
    for (auto* part : m_modeParts) part->layout()->setSpacing(density.gap);
    for (auto* child : m_page->findChildren<QWidget*>()) {
        const auto kind = child->property("tbKind").toString();
        if (auto* button = qobject_cast<QAbstractButton*>(child); button && child->property("tbIcon").isValid()) paintIcon(button);
        if (child->property("tbPaneTitle").toBool()) child->setMinimumHeight(density.control);
        if (child->property("tbOwnHeight").toBool()) continue;
        // Segments sit inside a frame of their own that adds 3 px on each side.
        if (kind == QLatin1String("segment")) child->setFixedHeight(density.control - 6);
        else if (kind == QLatin1String("quiet") || kind == QLatin1String("outline")) child->setFixedHeight(density.control);
        // Ela draws its controls a little inside their own size to leave room for the shadow.
        else if (qobject_cast<ElaPushButton*>(child) || qobject_cast<ElaLineEdit*>(child)
                 || qobject_cast<ElaComboBox*>(child) || qobject_cast<ElaSpinBox*>(child))
            child->setFixedHeight(density.control + 4);
        else if (qobject_cast<QDateTimeEdit*>(child)) child->setFixedHeight(density.control);
        // A text box or table takes the room there is. Its size hint would make the page scroll instead.
        else if (qobject_cast<QAbstractScrollArea*>(child) && child->minimumHeight() > 0 && child->maximumHeight() == QWIDGETSIZE_MAX)
            child->setSizePolicy(child->sizePolicy().horizontalPolicy(), QSizePolicy::Ignored);
    }
    arrange();
}

void ui::ToolFrame::arrange()
{
    if (m_mode) {
        const int room = m_page->width() - 2 * activeDensity().margin;
        int need = m_title->sizeHint().width() + m_help->sizeHint().width() + m_mode->sizeHint().width() + 32;
        for (int i = 0; i < m_actions->count(); ++i) need += m_actions->itemAt(i)->sizeHint().width() + 8;
        if (const bool below = need > room; below != m_modeBelow) {
            m_modeBelow = below;
            if (below) { m_titleRow->removeWidget(m_mode); m_modeRow->insertWidget(0, m_mode); }
            else { m_modeRow->removeWidget(m_mode); m_titleRow->insertWidget(3, m_mode); }
        }
    }
    if (!m_body) return;
    const auto margins = m_body->contentsMargins();
    const bool wide = m_content->width() - margins.left() - margins.right() >= kSplitWidth;
    for (auto* split : m_splits) split->setDirection(wide ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
}

bool ui::ToolFrame::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Resize) arrange();
    // Controls are added after the frame, so their height is set when the page appears.
    if (event->type() == QEvent::Polish && watched == m_page) applyDensity();
    // A page that was resized or restyled while hidden can keep parts laid out for its old size.
    if (event->type() == QEvent::Show && watched == m_page && m_body) m_body->invalidate();
    return QObject::eventFilter(watched, event);
}
