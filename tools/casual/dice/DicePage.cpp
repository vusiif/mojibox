#include "DicePage.h"
#include "DiceDisplayWidget.h"
#include "DiceRoller.h"

#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <ElaSpinBox.h>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTextOption>
#include <QVBoxLayout>

namespace dice {

DicePage::DicePage(QWidget* parent) : ToolPage(parent) {
    setObjectName("dicePage");
    setFocusPolicy(Qt::StrongFocus);
    m_frame = new ui::ToolFrame(this);

    m_diceInput = ui::makePane(m_frame->content());
    auto* input = m_diceInput.widget;
    const auto spin = [input](const char* name, const int low, const int high, const int value) {
        auto* box = new ElaSpinBox(input);
        box->setObjectName(name);
        box->setRange(low, high);
        box->setValue(value);
        return box;
    };
    m_count = spin("diceCount", 1, 100, 1);
    m_sides = spin("diceSides", 2, 1000, 6);
    m_modifier = spin("diceModifier", -999, 999, 0);
    m_formula = new ElaLineEdit(input);
    m_formula->setObjectName("diceFormula");
    const auto name = [input](QWidget* field) {
        auto* label = ui::label({}, ui::kBodySize, ui::Tone::Primary, input);
        label->setBuddy(field);
        return label;
    };
    auto* form = ui::makeForm();
    form->addRow(m_countLabel = name(m_count), m_count);
    form->addRow(m_sidesLabel = name(m_sides), m_sides);
    form->addRow(m_modifierLabel = name(m_modifier), m_modifier);
    form->addRow(m_formulaLabel = name(m_formula), m_formula);
    m_diceInput.body->addLayout(form);
    m_commonDice = ui::menuButton(input, "diceCommon");
    for (const int sides : {2, 4, 6, 8, 10, 12, 20, 100})
        m_commonDice->menu()->addAction(QString("D%1").arg(sides), this, [this, sides] {
            setDice(m_count->value(), sides, m_modifier->value());
            m_formula->clear();
            roll();
        });
    m_reset = ui::flatButton(input, "diceReset");
    m_diceInput.header->addWidget(m_commonDice);
    m_diceInput.header->addWidget(m_reset);

    m_historyPane = ui::makePane(m_frame->content());
    m_history = new QTableWidget(m_historyPane.widget);
    m_history->setObjectName("diceHistory");
    ui::styleTableWidget(m_history);
    m_history->setColumnCount(4);
    m_history->horizontalHeader()->setMinimumSectionSize(56);
    for (int column = 0; column < 4; ++column)
        m_history->horizontalHeader()->setSectionResizeMode(column, column == 2 ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
    m_history->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_history->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_history->setMinimumHeight(120);
    m_historyPane.body->addWidget(m_history, 1);
    m_clearHistory = ui::flatButton(m_historyPane.widget, "diceClearHistory");
    m_historyPane.header->addWidget(m_clearHistory);

    m_resultPane = ui::makePane(m_frame->content());
    auto* result = m_resultPane.widget;
    m_copy = ui::flatButton(result, "diceCopy", ElaIconType::Copy);
    m_resultPane.header->addWidget(m_copy);
    auto* totals = new QHBoxLayout;
    totals->setSpacing(12);
    m_total = ui::valueLabel(result);
    m_total->setObjectName("diceTotal");
    m_total->setFont(ui::monoFont(24, true));
    m_total->setWordWrap(false);
    m_stats = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, result);
    totals->addWidget(m_total);
    totals->addWidget(m_stats, 1);
    m_resultPane.body->addLayout(totals);
    m_breakdown = new ElaPlainTextEdit(result);
    m_breakdown->setObjectName("diceBreakdown");
    m_breakdown->setReadOnly(true);
    m_breakdown->setFont(ui::monoFont(ui::kBodySize));
    m_breakdown->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_breakdown->setFixedHeight(54);
    m_resultPane.body->addWidget(m_breakdown);
    m_canvas = new DiceDisplayWidget(result);
    m_canvas->setObjectName("diceCanvas");
    m_resultPane.body->addWidget(m_canvas, 1);

    m_frame->addSplit(m_frame->body(), {{input, 1}, {result, 1}}, 1);
    m_frame->body()->addWidget(m_historyPane.widget, 1);

    m_roll = new ElaPushButton(this);
    m_roll->setObjectName("diceRoll");
    ui::primaryButton(m_roll);
    m_frame->addFooterButton(m_roll);

    // A formula describes a whole roll, so changing one part by hand drops it.
    for (auto* box : {m_count, m_sides, m_modifier}) connect(box, &ElaSpinBox::valueChanged, m_formula, &ElaLineEdit::clear);
    connect(m_formula, &ElaLineEdit::returnPressed, this, &DicePage::roll);
    connect(m_roll, &ElaPushButton::clicked, this, &DicePage::roll);
    connect(m_reset, &QPushButton::clicked, this, &DicePage::reset);
    connect(m_copy, &QPushButton::clicked, this, [this] {
        m_frame->copy(QString("%1 = %2 (%3)").arg(m_batch.formula).arg(m_batch.totalSum).arg(m_batch.breakdownText));
    });
    connect(m_clearHistory, &QPushButton::clicked, this, [this] {
        m_history->setRowCount(0);
        m_clearHistory->hide();
    });
    connect(m_canvas, &DiceDisplayWidget::rollAnimationFinished, this, [this] { m_roll->setEnabled(true); });

    execute(1, 6, 0);
    retranslate();
}

void DicePage::setDice(const int count, const int sides, const int modifier) {
    const QSignalBlocker countBlocker(m_count);
    const QSignalBlocker sidesBlocker(m_sides);
    const QSignalBlocker modifierBlocker(m_modifier);
    m_count->setValue(count);
    m_sides->setValue(sides);
    m_modifier->setValue(modifier);
}

void DicePage::roll() {
    if (const QString formula = m_formula->text().trimmed(); !formula.isEmpty()) {
        int count = 1;
        int sides = 6;
        int modifier = 0;
        QString error;
        if (!DiceRoller::parseFormula(formula, count, sides, modifier, &error)) {
            m_frame->setStatus(tr("Error: %1").arg(error), ui::Tone::Danger);
            return;
        }
        setDice(count, sides, modifier);
    }
    execute(m_count->value(), m_sides->value(), m_modifier->value());
}

void DicePage::reset() {
    setDice(1, 6, 0);
    m_formula->clear();
    roll();
}

void DicePage::execute(const int count, const int sides, const int modifier) {
    m_roll->setEnabled(false);
    m_batch = DiceRoller::roll(count, sides, modifier);
    m_canvas->setRollBatch(m_batch, true);
    m_frame->setStatus({});
    showResult();
    addHistoryEntry();
}

void DicePage::showResult() {
    m_total->setText(QString::number(m_batch.totalSum));
    auto tone = ui::Tone::Primary;
    if (m_batch.diceCount == 1 && m_batch.dieSides >= 4) {
        if (m_batch.dice.front().isCritSuccess) tone = ui::Tone::Success;
        else if (m_batch.dice.front().isCritFumble) tone = ui::Tone::Danger;
    }
    ui::setTone(m_total, tone);
    m_breakdown->setPlainText(QString("%1 → %2").arg(m_batch.formula, m_batch.breakdownText));
    m_stats->setText(tr("Lowest %1  ·  Highest %2  ·  Average %3").arg(m_batch.minVal).arg(m_batch.maxVal)
                         .arg(QString::number(m_batch.avgVal, 'f', 1)));
}

void DicePage::addHistoryEntry() {
    const int row = m_history->rowCount();
    m_history->insertRow(row);
    m_history->setItem(row, 0, new QTableWidgetItem(m_batch.timestamp.toString("HH:mm:ss")));
    m_history->setItem(row, 1, new QTableWidgetItem(m_batch.formula));
    auto* breakdown = new QTableWidgetItem(m_batch.breakdownText);
    breakdown->setToolTip(m_batch.breakdownText);
    m_history->setItem(row, 2, breakdown);
    auto* total = new QTableWidgetItem(QString::number(m_batch.totalSum));
    total->setTextAlignment(Qt::AlignCenter);
    m_history->setItem(row, 3, total);
    m_history->scrollToBottom();
    m_clearHistory->show();
}

void DicePage::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !m_formula->hasFocus()) {
        roll();
        event->accept();
        return;
    }
    ToolPage::keyPressEvent(event);
}

void DicePage::retranslate() {
    m_frame->setTitle(tr("Dice Roller"), tr("Rolls any number of dice and keeps a history. Set the dice here or type a formula such as 4d6+2 and press Enter. The space bar rolls again."));
    m_diceInput.title->setText(tr("Dice"));
    m_commonDice->setText(tr("Roll a common die"));
    m_reset->setText(tr("Reset"));
    m_countLabel->setText(tr("Number"));
    m_sidesLabel->setText(tr("Sides"));
    m_modifierLabel->setText(tr("Add to total"));
    m_formulaLabel->setText(tr("Or a formula"));
    m_formula->setPlaceholderText(tr("e.g. 4d6+2 or 1d20-1"));
    m_resultPane.title->setText(tr("Result"));
    m_copy->setText(tr("Copy Result"));
    m_historyPane.title->setText(tr("History"));
    m_clearHistory->setText(tr("Clear History"));
    m_history->setHorizontalHeaderLabels({tr("Time"), tr("Formula"), tr("Breakdown"), tr("Total")});
    ui::setButtonText(m_roll, tr("Roll (Space)"));
    showResult();
}

} // namespace dice
