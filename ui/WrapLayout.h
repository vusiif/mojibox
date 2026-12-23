#pragma once
#include <QHBoxLayout>
#include <QLayout>
#include <QList>
#include <QStyle>
#include <QWidget>
#include <algorithm>
#include <initializer_list>
namespace ui {
// A row of controls that continues on the next line when the page is too narrow,
// so a row of buttons never makes the page wider than its window. Unlike
// ElaFlowLayout it leaves no gap for hidden controls and follows a control whose
// text, and so whose width, changes.
class WrapLayout final : public QLayout {
public:
    explicit WrapLayout(const int horizontal = 8, const int vertical = 8) : m_horizontal(horizontal), m_vertical(vertical) { setContentsMargins(0, 0, 0, 0); }
    ~WrapLayout() override { while (auto* item = WrapLayout::takeAt(0)) delete item; }
    // Controls that stay side by side, such as a label and its box.
    void addGroup(const std::initializer_list<QWidget*> widgets) {
        auto* group = new QHBoxLayout;
        group->setSpacing(8);
        for (auto* widget : widgets) group->addWidget(widget);
        addChildLayout(group);
        addItem(group);
    }
    void addItem(QLayoutItem* item) override { m_items.append(item); invalidate(); }
    [[nodiscard]] int count() const override { return static_cast<int>(m_items.size()); }
    [[nodiscard]] QLayoutItem* itemAt(const int index) const override { return m_items.value(index); }
    QLayoutItem* takeAt(const int index) override { return index >= 0 && index < m_items.size() ? m_items.takeAt(index) : nullptr; }
    [[nodiscard]] Qt::Orientations expandingDirections() const override { return {}; }
    [[nodiscard]] bool hasHeightForWidth() const override { return true; }
    [[nodiscard]] int heightForWidth(const int width) const override { return arrange({0, 0, width, 0}, false); }
    [[nodiscard]] QSize minimumSize() const override {
        QSize size;
        for (const auto* item : m_items) if (!item->isEmpty()) size = size.expandedTo(item->minimumSize());
        const auto margins = contentsMargins();
        return size + QSize(margins.left() + margins.right(), margins.top() + margins.bottom());
    }
    // Everything on one line, if there is room.
    [[nodiscard]] QSize sizeHint() const override {
        int width = 0;
        for (const auto* item : m_items) if (!item->isEmpty()) width += (width ? m_horizontal : 0) + item->sizeHint().width();
        const auto margins = contentsMargins();
        return {width + margins.left() + margins.right(), minimumSize().height()};
    }
    void setGeometry(const QRect& rect) override { QLayout::setGeometry(rect); arrange(rect, true); }

private:
    int arrange(const QRect& rect, const bool apply) const {
        const auto area = rect.marginsRemoved(contentsMargins());
        QList<std::pair<QLayoutItem*, QSize>> line;
        int x = 0, y = area.y(), height = 0;
        const auto finishLine = [&] {
            int at = area.x();
            for (const auto& [item, size] : line) {
                if (apply) item->setGeometry(QStyle::visualRect(parentWidget() ? parentWidget()->layoutDirection() : Qt::LeftToRight, area, {{at, y + (height - size.height()) / 2}, size}));
                at += size.width() + m_horizontal;
            }
            line.clear();
        };
        for (auto* item : m_items) {
            if (item->isEmpty()) continue;
            auto size = item->sizeHint().expandedTo(item->minimumSize());
            size.setWidth(std::max(std::min(size.width(), area.width()), item->minimumSize().width()));
            if (!line.isEmpty() && x + size.width() > area.width()) {
                finishLine();
                y += height + m_vertical; x = height = 0;
            }
            line.append({item, size});
            x += size.width() + m_horizontal; height = std::max(height, size.height());
        }
        finishLine();
        return y + height - rect.y() + contentsMargins().bottom();
    }
    QList<QLayoutItem*> m_items;
    int m_horizontal, m_vertical;
};
}
