#include "CurrencyChooser.h"
#include "CurrencyNames.h"
#include "UiTheme.h"

#include <ElaLineEdit.h>
#include <QApplication>
#include <QKeyEvent>
#include <QListWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace currency {

namespace {
constexpr int kWidth = 300, kHeight = 340, kGap = 4;
}

CurrencyChooser::CurrencyChooser(QWidget* page) : QFrame(page) {
    setObjectName("currencyChooser");
    setAttribute(Qt::WA_NoMousePropagation);
    hide();
    auto* rows = new QVBoxLayout(this);
    rows->setContentsMargins(8, 8, 8, 8);
    rows->setSpacing(6);
    m_search = new ElaLineEdit(this);
    m_search->setObjectName("currencySearch");
    m_list = new QListWidget(this);
    m_list->setObjectName("currencyList");
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setTextElideMode(Qt::ElideRight);
    m_list->setFocusPolicy(Qt::NoFocus);
    rows->addWidget(m_search);
    rows->addWidget(m_list, 1);
    connect(m_search, &QLineEdit::textChanged, this, &CurrencyChooser::fill);
    connect(m_list, &QListWidget::itemClicked, this, &CurrencyChooser::choose);
    ui::onThemeChanged(this, [this] { applyTheme(); });
    applyTheme();
}

void CurrencyChooser::applyTheme() {
    const auto p = ui::activePalette();
    const auto m = ui::activeMetrics();
    setStyleSheet(QStringLiteral(
        "QFrame#currencyChooser { background: %1; border: %2px solid %3; border-radius: %4px; }"
        "QListWidget#currencyList { background: transparent; color: %5; border: none; outline: none; }"
        "QListWidget#currencyList::item { padding: 6px 8px; border-radius: %6px; color: %5; }"
        "QListWidget#currencyList::item:hover { background: %7; }"
        "QListWidget#currencyList::item:selected { background: %8; color: %9; }"
        "QListWidget#currencyList::item:disabled { color: %10; }")
        .arg(p.surfaceBg.name()).arg(std::max(1, m.borderWidth)).arg(p.borderStrong.name()).arg(m.radiusMd)
        .arg(p.textPrimary.name()).arg(m.radiusSm)
        .arg(p.wellBg.name(), p.primaryTint.name(), p.primaryTintText.name(), p.textSecondary.name()));
}

void CurrencyChooser::setPlaceholderText(const QString& text) {
    m_search->setPlaceholderText(text);
    m_search->setAccessibleName(text);
}

void CurrencyChooser::open(QWidget* button, const QStringList& codes, const QString& current, std::function<void(const QString&)> chosen) {
    // A second click on the button closes the list again.
    if (isVisible() && m_button == button) { close(true); return; }
    m_button = button;
    m_codes = codes;
    m_current = current;
    m_chosen = std::move(chosen);
    m_search->clear();
    fill();
    place();
    if (!isVisible()) qApp->installEventFilter(this);
    show();
    raise();
    // A list that was never shown cannot scroll yet.
    if (auto* item = m_list->currentItem()) m_list->scrollToItem(item, QAbstractItemView::PositionAtCenter);
    m_search->setFocus(Qt::PopupFocusReason);
}

void CurrencyChooser::place() {
    if (!m_button) return;
    const auto* page = parentWidget();
    const int margin = ui::activeDensity().margin;
    const int width = std::min(kWidth, page->width() - 2 * margin);
    const int height = std::min(kHeight, page->height() - 2 * margin);
    const auto below = m_button->mapTo(page, QPoint(0, m_button->height() + kGap));
    setGeometry(std::clamp(below.x(), margin, std::max(margin, page->width() - margin - width)),
                std::clamp(below.y(), margin, std::max(margin, page->height() - margin - height)), width, height);
}

void CurrencyChooser::fill() {
    m_list->clear();
    const auto found = CurrencyNames::search(m_codes, m_search->text());
    for (const auto& code : found) {
        auto* item = new QListWidgetItem(code + QStringLiteral("  ") + CurrencyNames::name(code, m_locale), m_list);
        item->setData(Qt::UserRole, code);
        if (code == m_current && m_search->text().isEmpty()) m_list->setCurrentItem(item);
    }
    if (found.isEmpty()) {
        auto* item = new QListWidgetItem(m_emptyText, m_list);
        item->setFlags(Qt::NoItemFlags);
    } else if (!m_list->currentItem()) {
        m_list->setCurrentRow(0);
    }
}

void CurrencyChooser::choose() {
    const auto* item = m_list->currentItem();
    const QString code = item ? item->data(Qt::UserRole).toString() : QString();
    if (code.isEmpty()) return;
    close(true);
    if (m_chosen) m_chosen(code);
}

void CurrencyChooser::close(const bool restoreFocus) {
    if (restoreFocus && m_button && m_button->isVisible()) m_button->setFocus(Qt::PopupFocusReason);
    hide();
}

void CurrencyChooser::hideEvent(QHideEvent* event) {
    qApp->removeEventFilter(this);
    QFrame::hideEvent(event);
    // With its page: it must not be there still when the user comes back.
    if (!event->spontaneous()) hide();
}

bool CurrencyChooser::eventFilter(QObject* watched, QEvent* event) {
    const auto type = event->type();
    if (type == QEvent::Resize && watched == parentWidget()) {
        QMetaObject::invokeMethod(this, &CurrencyChooser::place, Qt::QueuedConnection);
    } else if (type == QEvent::MouseButtonPress) {
        const auto* widget = qobject_cast<QWidget*>(watched);
        if (widget && widget->window() == window() && widget != this && !isAncestorOf(widget) && widget != m_button) close(false);
    } else if (type == QEvent::ShortcutOverride && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        event->accept();
        return true;
    } else if (type == QEvent::KeyPress && watched == m_search) {
        const auto* pressed = static_cast<QKeyEvent*>(event);
        switch (pressed->key()) {
        case Qt::Key_Escape: close(true); return true;
        case Qt::Key_Tab: case Qt::Key_Backtab: close(true); return true;
        case Qt::Key_Return: case Qt::Key_Enter: choose(); return true;
        // The list knows how to move by one line or one page.
        case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_PageUp: case Qt::Key_PageDown:
            QCoreApplication::sendEvent(m_list, event);
            return true;
        default: break;
        }
    }
    return QFrame::eventFilter(watched, event);
}

} // namespace currency
