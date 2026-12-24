#include "MatrixPage.h"

#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <QClipboard>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QTimer>
#include <QtConcurrentRun>
#include <cmath>

namespace matrix {

MatrixPage::MatrixPage(QWidget* parent) : ToolPage(parent) {
    setObjectName("matrixPage");
    m_frame = new ui::ToolFrame(this);
    setupAnalysis();
    setupArithmetic();
    setupEquations();

    m_copy = new ElaPushButton(this);
    m_copy->setObjectName("matrixCopy");
    ui::primaryButton(m_copy);
    m_frame->addFooterButton(m_copy);
    connect(m_copy, &ElaPushButton::clicked, this, [this] {
        // A delayed calculation must not leave an older result on the clipboard.
        if (m_delay->isActive()) computeAll();
        m_frame->copy(resultText());
    });

    m_delay = new QTimer(this);
    m_delay->setSingleShot(true);
    m_delay->setInterval(120);
    connect(m_delay, &QTimer::timeout, this, &MatrixPage::computeAll);
    for (auto* edit : {m_matrix, m_left, m_right, m_coefficients, m_constants})
        connect(edit, &QPlainTextEdit::textChanged, m_delay, qOverload<>(&QTimer::start));

    m_watcher = new QFutureWatcher<Analyzed>(this);
    connect(m_watcher, &QFutureWatcher<Analyzed>::finished, this, [this] {
        if (const auto done = m_watcher->result(); done.revision == m_revision) showAnalysis(done.analysis);
    });
    m_frame->onModeChanged = [this](int) {
        m_frame->setStatus({});
        refreshCopy();
    };
    retranslate();
}

MatrixPage::~MatrixPage() {
    m_generation->store(++m_revision, std::memory_order_relaxed);
    m_watcher->disconnect(this);
    m_watcher->waitForFinished();
}

ElaPlainTextEdit* MatrixPage::addEditor(ui::Pane& pane, const char* name, const QString& text, const bool readOnly) {
    pane = ui::makePane(m_frame->content());
    auto* edit = new ElaPlainTextEdit(pane.widget);
    edit->setObjectName(name);
    edit->setFont(ui::monoFont(ui::kBodySize));
    edit->setPlainText(text);
    edit->setReadOnly(readOnly);
    edit->setMinimumHeight(84);
    pane.body->addWidget(edit, 1);
    return edit;
}

void MatrixPage::setupAnalysis() {
    auto* body = m_frame->addMode("matrixAnalysis");
    m_matrix = addEditor(m_matrixPane, "matrixInput", "1  2  3\n0  1  4\n5  6  0");
    m_examples = ui::menuButton(m_matrixPane.widget, "matrixExamples");
    constexpr std::array matrices{"1 0 0\n0 1 0\n0 0 1", "2 -1 0\n-1 2 -1\n0 -1 2",
                                  "1  0.5  0.3333\n0.5  0.3333  0.25\n0.3333  0.25  0.2", "1 2 3\n2 4 6\n3 6 9"};
    for (std::size_t i = 0; i < matrices.size(); ++i)
        m_exampleActions[i] = m_examples->menu()->addAction({}, this, [this, text = matrices[i]] { m_matrix->setPlainText(text); });
    m_paste = ui::flatButton(m_matrixPane.widget, "matrixPaste", ElaIconType::Paste);
    connect(m_paste, &QPushButton::clicked, this, [this] { m_matrix->setPlainText(QGuiApplication::clipboard()->text()); });
    m_matrixPane.header->addWidget(m_examples);
    m_matrixPane.header->addWidget(m_paste);

    m_factsPane = ui::makePane(m_frame->content());
    auto* form = ui::makeForm();
    for (std::size_t i = 0; i < m_facts.size(); ++i) {
        m_factNames[i] = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_factsPane.widget);
        m_facts[i] = ui::valueLabel(m_factsPane.widget, ui::kBodySize, i == 0);
        form->addRow(m_factNames[i], m_facts[i]);
    }
    m_factsPane.body->addLayout(form);
    m_factsPane.body->addStretch();
    m_frame->addSplit(body, {{m_matrixPane.widget, 1}, {m_factsPane.widget, 1}});

    constexpr std::array names{"matrixInverseOutput", "matrixRrefOutput", "matrixTransposeOutput"};
    for (std::size_t i = 0; i < m_derived.size(); ++i) {
        m_derived[i] = addEditor(m_derivedPanes[i], names[i], {}, true);
        m_derivedCopy[i] = ui::flatButton(m_derivedPanes[i].widget, "matrixDerivedCopy", ElaIconType::Copy);
        m_derivedPanes[i].header->addWidget(m_derivedCopy[i]);
        connect(m_derivedCopy[i], &QPushButton::clicked, this, [this, edit = m_derived[i]] { m_frame->copy(edit->toPlainText()); });
    }
    m_frame->addSplit(body, {{m_derivedPanes[0].widget, 1}, {m_derivedPanes[1].widget, 1}, {m_derivedPanes[2].widget, 1}});
}

void MatrixPage::setupArithmetic() {
    auto* body = m_frame->addMode("matrixArithmetic");
    m_left = addEditor(m_leftPane, "matrixArithmeticA", "1  2\n3  4");
    m_right = addEditor(m_rightPane, "matrixArithmeticB", "5  6\n7  8");
    m_frame->addSplit(body, {{m_leftPane.widget, 1}, {m_rightPane.widget, 1}});

    m_calculated = addEditor(m_calculatedPane, "matrixArithmeticResult", {}, true);
    m_operation = new ui::Segmented(m_calculatedPane.widget);
    constexpr std::array operations{"A + B", "A − B", "A × B", "A²", "B²"};
    for (std::size_t i = 0; i < operations.size(); ++i) {
        m_operation->add("matrixOperation");
        m_operation->setText(static_cast<int>(i), QString::fromUtf8(operations[i]));
    }
    m_operation->onChanged = [this](int) { calculate(); };
    m_calculatedPane.header->addWidget(m_operation);
    m_calculationError = ui::label({}, ui::kBodySize, ui::Tone::Danger, m_calculatedPane.widget);
    m_calculationError->hide();
    m_calculatedPane.body->insertWidget(1, m_calculationError);
    body->addWidget(m_calculatedPane.widget, 1);
}

void MatrixPage::setupEquations() {
    auto* body = m_frame->addMode("matrixEquations");
    m_coefficients = addEditor(m_coefficientsPane, "matrixCoefficients", "2  1  -1\n-3 -1  2\n-2  1  2");
    m_constants = addEditor(m_constantsPane, "matrixConstants", "8\n-11\n-3");
    m_equationExamples = ui::menuButton(m_constantsPane.widget, "matrixEquationExamples");
    struct Example { const char* coefficients; const char* constants; };
    constexpr std::array<Example, 3> examples{{{"3  2\n1  2", "7\n5"}, {"1  2  3\n2  4  6", "4\n8"}, {"1  1\n1  1", "2\n3"}}};
    for (std::size_t i = 0; i < examples.size(); ++i)
        m_equationActions[i] = m_equationExamples->menu()->addAction({}, this, [this, example = examples[i]] {
            m_coefficients->setPlainText(example.coefficients);
            m_constants->setPlainText(example.constants);
        });
    m_constantsPane.header->addWidget(m_equationExamples);
    m_frame->addSplit(body, {{m_coefficientsPane.widget, 2}, {m_constantsPane.widget, 1}});

    m_solutionPane = ui::makePane(m_frame->content());
    m_solutionKind = ui::label({}, ui::kBodySize, ui::Tone::Success, m_solutionPane.widget);
    m_solutionKind->setObjectName("matrixSolutionKind");
    m_solution = ui::valueLabel(m_solutionPane.widget, ui::kSectionSize, true);
    m_solution->setObjectName("matrixSolution");
    m_solutionPane.body->addWidget(m_solutionKind);
    m_solutionPane.body->addWidget(m_solution);
    m_solutionPane.body->addStretch();
    body->addWidget(m_solutionPane.widget, 1);
}

void MatrixPage::retranslate() {
    m_frame->setTitle(tr("Matrix Calculator"), tr("Analyze a matrix, combine two matrices or solve linear equations. Write one row per line with spaces, tabs or commas between the numbers; cells copied from Excel work too. Results follow the input."));
    m_frame->setModeText(Analysis, tr("Analysis"));
    m_frame->setModeText(Arithmetic, tr("Arithmetic"));
    m_frame->setModeText(Equations, tr("Equations"));
    ui::setButtonText(m_copy, tr("Copy Result"));

    m_matrixPane.title->setText(tr("Matrix A"));
    m_examples->setText(tr("Examples"));
    m_exampleActions[0]->setText(tr("Identity matrix"));
    m_exampleActions[1]->setText(tr("Symmetric matrix"));
    m_exampleActions[2]->setText(tr("Hilbert matrix"));
    m_exampleActions[3]->setText(tr("Singular matrix"));
    m_paste->setText(tr("Paste"));
    m_factsPane.title->setText(tr("Properties"));
    m_factNames[0]->setText(tr("Determinant det(A)"));
    m_factNames[1]->setText(tr("Trace tr(A)"));
    m_factNames[2]->setText(tr("Rank rank(A)"));
    m_factNames[3]->setText(tr("Symmetric"));
    m_factNames[4]->setText(tr("Eigenvalues λ"));
    m_derivedPanes[0].title->setText(tr("Inverse A⁻¹"));
    m_derivedPanes[1].title->setText(tr("Reduced row echelon"));
    m_derivedPanes[2].title->setText(tr("Transpose Aᵀ"));
    for (auto* button : m_derivedCopy) {
        button->setToolTip(tr("Copy"));
        button->setAccessibleName(tr("Copy"));
    }

    m_leftPane.title->setText(tr("Matrix A"));
    m_rightPane.title->setText(tr("Matrix B"));
    m_calculatedPane.title->setText(tr("Result"));

    m_coefficientsPane.title->setText(tr("Coefficients A"));
    m_constantsPane.title->setText(tr("Constants b"));
    m_equationExamples->setText(tr("Examples"));
    m_equationActions[0]->setText(tr("One solution"));
    m_equationActions[1]->setText(tr("Infinitely many solutions"));
    m_equationActions[2]->setText(tr("No solution"));
    m_solutionPane.title->setText(tr("Solution of Ax = b"));
    computeAll();
}

void MatrixPage::computeAll() {
    m_delay->stop();
    m_frame->setStatus({});
    analyze();
    calculate();
    solve();
}

void MatrixPage::analyze() {
    const auto revision = ++m_revision;
    m_generation->store(revision, std::memory_order_relaxed);
    const Matrix a = MatrixMath::parseMatrix(m_matrix->toPlainText());
    if (a.rows == 0 || a.cols == 0) { clearAnalysis(); return; }
    if (std::max(a.rows, a.cols) <= 3) { showAnalysis(MatrixMath::analyze(a)); return; }

    clearAnalysis();
    m_facts[4]->setText(tr("Computing..."));
    m_watcher->setFuture(QtConcurrent::run([a, revision, generation = m_generation] {
        Analyzed done;
        done.revision = revision;
        if (generation->load(std::memory_order_relaxed) == revision) done.analysis = MatrixMath::analyze(a);
        return done;
    }));
}

void MatrixPage::clearAnalysis() {
    m_analyzed = false;
    for (auto* fact : m_facts) fact->setText("-");
    for (auto* edit : m_derived) edit->clear();
    for (auto* button : m_derivedCopy) button->hide();
    refreshCopy();
}

void MatrixPage::showAnalysis(const MatrixAnalysis& analysis) {
    m_analyzed = true;
    const auto notSquare = tr("Only for square matrices");
    m_facts[0]->setText(analysis.hasDeterminant ? QString::number(analysis.determinant, 'g', 6) : notSquare);
    m_facts[1]->setText(analysis.hasTrace ? QString::number(analysis.trace, 'g', 6) : notSquare);
    m_facts[2]->setText(QString::number(analysis.rank));
    m_facts[3]->setText(!analysis.isSquare ? notSquare : analysis.isSymmetric ? tr("Yes") : tr("No"));
    QStringList values;
    for (const auto& value : analysis.eigenvalues) {
        if (std::abs(value.imag()) < 1e-9) values << QString::number(value.real(), 'g', 5);
        else values << QString("%1 %2 %3 i").arg(QString::number(value.real(), 'g', 4), value.imag() >= 0 ? "+" : "-",
                                                 QString::number(std::abs(value.imag()), 'g', 4));
    }
    m_facts[4]->setText(values.isEmpty() ? notSquare : values.join(",  "));

    m_derived[0]->setPlainText(analysis.inverse ? MatrixMath::formatMatrix(*analysis.inverse)
                               : analysis.isSquare ? tr("The determinant is 0, so there is no inverse.") : notSquare);
    m_derived[1]->setPlainText(MatrixMath::formatMatrix(analysis.rref));
    m_derived[2]->setPlainText(MatrixMath::formatMatrix(analysis.transpose));
    m_derivedCopy[0]->setVisible(analysis.inverse.has_value());
    m_derivedCopy[1]->show();
    m_derivedCopy[2]->show();
    refreshCopy();
}

void MatrixPage::calculate() {
    const Matrix a = MatrixMath::parseMatrix(m_left->toPlainText());
    const Matrix b = MatrixMath::parseMatrix(m_right->toPlainText());
    const bool sameSize = a.rows == b.rows && a.cols == b.cols;
    QString error;
    Matrix result;
    switch (m_operation->current()) {
    case 0: if (sameSize) result = MatrixMath::add(a, b); else error = tr("A and B must have the same size."); break;
    case 1: if (sameSize) result = MatrixMath::subtract(a, b); else error = tr("A and B must have the same size."); break;
    case 2: if (a.cols == b.rows) result = MatrixMath::multiply(a, b); else error = tr("A must have as many columns as B has rows."); break;
    case 3: if (a.isSquare()) result = MatrixMath::multiply(a, a); else error = tr("Only a square matrix can be squared."); break;
    default: if (b.isSquare()) result = MatrixMath::multiply(b, b); else error = tr("Only a square matrix can be squared."); break;
    }
    m_calculationError->setText(error);
    m_calculationError->setVisible(!error.isEmpty());
    m_calculated->setPlainText(result.rows > 0 ? MatrixMath::formatMatrix(result) : QString());
    refreshCopy();
}

void MatrixPage::solve() {
    const Matrix a = MatrixMath::parseMatrix(m_coefficients->toPlainText());
    const auto b = MatrixMath::parseMatrix(m_constants->toPlainText()).data;
    m_solution->clear();
    if (a.rows == 0 || static_cast<int>(b.size()) != a.rows) {
        m_solutionKind->setText(a.rows == 0 && b.empty() ? QString() : tr("b needs one number for every row of A."));
        ui::setTone(m_solutionKind, ui::Tone::Danger);
        refreshCopy();
        return;
    }
    const auto result = MatrixMath::solveLinearSystem(a, b);
    switch (result.status) {
    case LinearSystemStatus::UniqueSolution:
        m_solutionKind->setText(tr("One solution"));
        ui::setTone(m_solutionKind, ui::Tone::Success);
        m_solution->setText(result.summary);
        break;
    case LinearSystemStatus::InfiniteSolutions:
        m_solutionKind->setText(tr("Infinitely many solutions"));
        ui::setTone(m_solutionKind, ui::Tone::Primary);
        m_solution->setText(tr("The rank of A is %1, less than the %2 unknowns.").arg(MatrixMath::rank(a)).arg(a.cols));
        break;
    case LinearSystemStatus::NoSolution:
        m_solutionKind->setText(tr("No solution"));
        ui::setTone(m_solutionKind, ui::Tone::Danger);
        m_solution->setText(tr("The equations contradict each other or contain a number that is not finite."));
        break;
    }
    refreshCopy();
}

QString MatrixPage::resultText() const {
    if (m_frame->currentMode() == Arithmetic) return m_calculated->toPlainText();
    if (m_frame->currentMode() == Equations)
        return m_solution->text().isEmpty() ? QString() : m_solutionKind->text() + '\n' + m_solution->text();
    if (!m_analyzed) return {};
    QStringList lines;
    for (std::size_t i = 0; i < m_facts.size(); ++i) lines << m_factNames[i]->text() + ": " + m_facts[i]->text();
    for (std::size_t i = 0; i < m_derived.size(); ++i) lines << m_derivedPanes[i].title->text() + ":\n" + m_derived[i]->toPlainText();
    return lines.join('\n');
}

void MatrixPage::refreshCopy() { m_copy->setEnabled(!resultText().isEmpty()); }

} // namespace matrix
