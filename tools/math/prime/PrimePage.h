#pragma once

#include "tool/ToolPage.h"
#include "PrimeTypes.h"
#include "ToolFrame.h"

class ElaLineEdit;
class ElaPlainTextEdit;
class ElaPushButton;
class QLabel;
class QPushButton;

namespace prime {

class PrimePage : public ToolPage {
    Q_OBJECT

public:
    explicit PrimePage(QWidget* parent = nullptr);

private:
    void retranslate() override;
    void onInputChanged();
    void showResult();
    void showNoResult(const QString& kind, const QString& explanation);

    ui::ToolFrame* m_frame;
    ElaLineEdit* m_input;
    QPushButton* m_examples;
    QPushButton* m_previous;
    QPushButton* m_next;
    QLabel* m_number;
    QLabel* m_kind;
    ui::Pane m_factorsPane;
    ui::Pane m_divisorsPane;
    ElaPlainTextEdit* m_factors;
    ElaPlainTextEdit* m_divisors;
    QLabel* m_divisorFacts;
    QPushButton* m_copyDivisors;
    ElaPushButton* m_copy;
    PrimeAnalysisResult m_result;
};

} // namespace prime
