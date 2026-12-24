#pragma once

#include "tool/ToolPage.h"
#include "MatrixMath.h"
#include "ToolFrame.h"
#include <QFutureWatcher>
#include <array>
#include <atomic>
#include <memory>

class ElaPlainTextEdit;
class ElaPushButton;
class QAction;
class QBoxLayout;
class QLabel;
class QPushButton;
class QTimer;

namespace matrix {

class MatrixPage : public ToolPage {
    Q_OBJECT
public:
    explicit MatrixPage(QWidget* parent = nullptr);
    ~MatrixPage() override;

private:
    enum Mode { Analysis, Arithmetic, Equations };
    struct Analyzed {
        quint64 revision{0};
        MatrixAnalysis analysis;
    };

    void retranslate() override;
    void setupAnalysis();
    void setupArithmetic();
    void setupEquations();
    void computeAll();
    void analyze();
    void showAnalysis(const MatrixAnalysis& analysis);
    void clearAnalysis();
    void calculate();
    void solve();
    void refreshCopy();
    [[nodiscard]] QString resultText() const;
    ElaPlainTextEdit* addEditor(ui::Pane& pane, const char* name, const QString& text, bool readOnly = false);

    ui::ToolFrame* m_frame;
    ElaPushButton* m_copy;

    ui::Pane m_matrixPane;
    ui::Pane m_factsPane;
    ElaPlainTextEdit* m_matrix;
    QPushButton* m_paste;
    QPushButton* m_examples;
    std::array<QAction*, 4> m_exampleActions{};
    // Determinant, trace, rank, symmetric, eigenvalues.
    std::array<QLabel*, 5> m_factNames{};
    std::array<QLabel*, 5> m_facts{};
    // Inverse, reduced row echelon form, transpose.
    std::array<ui::Pane, 3> m_derivedPanes;
    std::array<ElaPlainTextEdit*, 3> m_derived{};
    std::array<QPushButton*, 3> m_derivedCopy{};
    bool m_analyzed{false};

    ui::Pane m_leftPane;
    ui::Pane m_rightPane;
    ui::Pane m_calculatedPane;
    ElaPlainTextEdit* m_left;
    ElaPlainTextEdit* m_right;
    ElaPlainTextEdit* m_calculated;
    ui::Segmented* m_operation;
    QLabel* m_calculationError;

    ui::Pane m_coefficientsPane;
    ui::Pane m_constantsPane;
    ui::Pane m_solutionPane;
    ElaPlainTextEdit* m_coefficients;
    ElaPlainTextEdit* m_constants;
    QPushButton* m_equationExamples;
    std::array<QAction*, 3> m_equationActions{};
    QLabel* m_solutionKind;
    QLabel* m_solution;

    QTimer* m_delay;
    QFutureWatcher<Analyzed>* m_watcher;
    std::shared_ptr<std::atomic<quint64>> m_generation{std::make_shared<std::atomic<quint64>>(0)};
    quint64 m_revision{0};
};

} // namespace matrix
