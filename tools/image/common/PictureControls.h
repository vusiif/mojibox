#pragma once

#include "UiTheme.h"

#include <ElaComboBox.h>
#include <ElaSlider.h>

#include <QApplication>
#include <QClipboard>
#include <QGridLayout>
#include <QImage>
#include <QLabel>
#include <QMimeData>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>
#include <functional>
#include <initializer_list>

// The controls the picture tools have in common.
namespace image_common {

// A picture to pick: thumbnail and caption, clickable as a whole.
struct PictureSlot {
    QPushButton* button = nullptr;
    QLabel* preview = nullptr;
    QLabel* caption = nullptr;

    void show(const QImage& image, const QString& text, const QString& empty, const QString& tip) const {
        caption->setText(text);
        button->setAccessibleName(text);
        button->setToolTip(tip);
        if (image.isNull()) {
            preview->setPixmap({});
            preview->setText(empty);
            return;
        }
        // The frame of the button and the caption take the rest of the height.
        const int height = button->height() - 40;
        preview->setPixmap(QPixmap::fromImage(image.scaled(height * 16 / 9, height, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    }
    [[nodiscard]] bool contains(const QWidget* page, const QPoint& position) const {
        return QRect(button->mapTo(page, QPoint()), button->size()).contains(position);
    }
};

inline PictureSlot makePictureSlot(QWidget* parent, const char* name, const int height = 112) {
    PictureSlot slot;
    slot.button = new QPushButton(parent);
    slot.button->setObjectName(name);
    slot.button->setProperty("tbKind", "slot");
    slot.button->setCursor(Qt::PointingHandCursor);
    slot.button->setFocusPolicy(Qt::TabFocus);
    slot.button->setFixedHeight(height);
    slot.button->setMinimumWidth(96);
    auto* layout = new QVBoxLayout(slot.button);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(4);
    slot.preview = new QLabel(slot.button);
    slot.preview->setAlignment(Qt::AlignCenter);
    slot.preview->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    slot.caption = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, slot.button);
    slot.caption->setWordWrap(false);
    slot.caption->setAlignment(Qt::AlignCenter);
    for (auto* label : {slot.preview, slot.caption}) label->setAttribute(Qt::WA_TransparentForMouseEvents);
    layout->addWidget(slot.preview, 1);
    layout->addWidget(slot.caption);
    return slot;
}

// Name, slider and value on one line of a grid.
struct SliderRow {
    QLabel* label = nullptr;
    ElaSlider* slider = nullptr;
    QLabel* value = nullptr;
    int initial = 0;
    [[nodiscard]] bool modified() const { return slider && slider->value() != initial; }
    void setVisible(const bool visible) const {
        label->setVisible(visible);
        slider->setVisible(visible);
        value->setVisible(visible);
    }
};

inline QGridLayout* makeSliderGrid() {
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(6);
    grid->setColumnStretch(1, 1);
    return grid;
}

inline SliderRow addSlider(QGridLayout* grid, QWidget* box, const char* name, const int low, const int high, const int initial,
                           const std::function<QString(int)>& text = {}) {
    const auto shown = [text](const int value) { return text ? text(value) : QString::number(value); };
    SliderRow row;
    const int line = grid->rowCount();
    row.initial = initial;
    row.label = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, box);
    row.slider = new ElaSlider(Qt::Horizontal, box);
    row.slider->setObjectName(name);
    row.slider->setRange(low, high);
    row.slider->setValue(initial);
    row.value = ui::label(shown(initial), ui::kNoteSize, ui::Tone::Secondary, box);
    const auto metrics = row.value->fontMetrics();
    row.value->setFixedWidth(6 + qMax(24, qMax(metrics.horizontalAdvance(shown(high)), metrics.horizontalAdvance(shown(low)))));
    row.value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    grid->addWidget(row.label, line, 0);
    grid->addWidget(row.slider, line, 1);
    grid->addWidget(row.value, line, 2);
    QObject::connect(row.slider, &ElaSlider::valueChanged, row.value, [value = row.value, shown](const int v) { value->setText(shown(v)); });
    return row;
}

// A named choice; the name stands above the box.
struct Choice {
    QLabel* label = nullptr;
    ElaComboBox* combo = nullptr;
};

inline Choice addChoice(QVBoxLayout* layout, QWidget* box, const char* name, const std::initializer_list<int> values) {
    Choice choice;
    choice.label = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, box);
    choice.combo = new ElaComboBox(box);
    choice.combo->setObjectName(name);
    for (const int value : values) choice.combo->addItem(QString(), value);
    // Long names must not widen the narrow column.
    choice.combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    choice.combo->setMinimumContentsLength(10);
    layout->addWidget(choice.label);
    layout->addWidget(choice.combo);
    return choice;
}

// False when another program keeps the clipboard, which Windows does not report otherwise.
inline bool copyImage(const QImage& image) {
    auto* clipboard = QApplication::clipboard();
    clipboard->setImage(image);
    return clipboard->ownsClipboard();
}

inline QStringList localFiles(const QMimeData* mime) {
    QStringList paths;
    for (const auto& url : mime->urls())
        if (const auto path = url.toLocalFile(); !path.isEmpty()) paths << path;
    return paths;
}

} // namespace image_common
