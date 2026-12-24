#pragma once

#include "tool/ToolPage.h"
#include "DiceTypes.h"
#include "ToolFrame.h"

class ElaLineEdit;
class ElaPlainTextEdit;
class ElaPushButton;
class ElaSpinBox;
class QLabel;
class QPushButton;
class QTableWidget;

namespace dice {

class DiceDisplayWidget;

class DicePage : public ToolPage {
    Q_OBJECT

public:
    explicit DicePage(QWidget* parent = nullptr);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void retranslate() override;
    void roll();
    void reset();
    void setDice(int count, int sides, int modifier);
    void execute(int count, int sides, int modifier);
    void showResult();
    void addHistoryEntry();

    ui::ToolFrame* m_frame;
    QLabel* m_countLabel;
    QLabel* m_sidesLabel;
    QLabel* m_modifierLabel;
    QLabel* m_formulaLabel;
    ElaSpinBox* m_count;
    ElaSpinBox* m_sides;
    ElaSpinBox* m_modifier;
    ElaLineEdit* m_formula;
    QPushButton* m_commonDice;
    QPushButton* m_reset;
    ElaPushButton* m_roll;

    ui::Pane m_diceInput;
    ui::Pane m_resultPane;
    ui::Pane m_historyPane;
    QLabel* m_total;
    QLabel* m_stats;
    ElaPlainTextEdit* m_breakdown;
    DiceDisplayWidget* m_canvas;
    QPushButton* m_copy;
    QTableWidget* m_history;
    QPushButton* m_clearHistory;

    RollBatch m_batch;
};

} // namespace dice
