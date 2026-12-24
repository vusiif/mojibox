#include "KMapPage.h"
#include "KMapSolver.h"
#include "KMapView.h"

#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTextOption>
#include <QVBoxLayout>

namespace kmap {

KMapPage::KMapPage(QWidget* parent) : ToolPage(parent) {
    setObjectName("kmapPage");
    m_frame = new ui::ToolFrame(this);

    m_mapPane = ui::makePane(m_frame->content());
    auto* input = m_mapPane.widget;
    m_variables = new ElaComboBox(input);
    m_variables->setObjectName("kmapVariables");
    m_variables->addItems({{}, {}, {}, {}, {}});
    m_variables->setCurrentIndex(2);
    m_fill = ui::menuButton(input, "kmapFill");
    m_fillActions[0] = m_fill->menu()->addAction({}, this, [this] { setCells(std::vector(m_map->cellStates().size(), CellState::Zero)); });
    m_fillActions[1] = m_fill->menu()->addAction({}, this, [this] { setCells(std::vector(m_map->cellStates().size(), CellState::One)); });
    m_fillActions[2] = m_fill->menu()->addAction({}, this, &KMapPage::showCorners);
    m_fillActions[3] = m_fill->menu()->addAction({}, this, &KMapPage::fillRandom);
    m_mapPane.header->addWidget(m_variables);
    m_mapPane.header->addWidget(m_fill);

    m_map = new KMapView(input);
    m_map->setObjectName("kmapBoard");
    m_mapPane.body->addWidget(m_map);
    const auto field = [input](QLabel*& label, const char* name) {
        auto* edit = new ElaLineEdit(input);
        edit->setObjectName(name);
        label = ui::label({}, ui::kBodySize, ui::Tone::Primary, input);
        label->setBuddy(edit);
        return edit;
    };
    m_ones = field(m_onesLabel, "kmapOnes");
    m_free = field(m_freeLabel, "kmapDontCares");
    m_expression = field(m_expressionLabel, "kmapExpression");
    auto* form = ui::makeForm();
    form->addRow(m_onesLabel, m_ones);
    form->addRow(m_freeLabel, m_free);
    form->addRow(m_expressionLabel, m_expression);
    m_mapPane.body->addLayout(form);
    m_mapPane.body->addStretch();

    auto* results = new QWidget(m_frame->content());
    auto* resultRows = new QVBoxLayout(results);
    resultRows->setContentsMargins(0, 0, 0, 0);
    resultRows->setSpacing(8);
    constexpr std::array names{"kmapSop", "kmapPos", "kmapVerilog", "kmapCpp"};
    for (std::size_t i = 0; i < m_results.size(); ++i) {
        m_resultPanes[i] = ui::makePane(results);
        m_copies[i] = ui::flatButton(m_resultPanes[i].widget, "kmapCopy", ElaIconType::Copy);
        m_resultPanes[i].header->addWidget(m_copies[i]);
        m_results[i] = new ElaPlainTextEdit(m_resultPanes[i].widget);
        m_results[i]->setObjectName(names[i]);
        m_results[i]->setFont(ui::monoFont(ui::kBodySize));
        m_results[i]->setReadOnly(true);
        m_results[i]->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        m_results[i]->setMinimumHeight(54);
        m_resultPanes[i].body->addWidget(m_results[i], 1);
        resultRows->addWidget(m_resultPanes[i].widget, 1);
        connect(m_copies[i], &QPushButton::clicked, this, [this, i] { m_frame->copy(m_results[i]->toPlainText()); });
    }
    m_frame->addSplit(input, results, 1, 1);

    m_copy = new ElaPushButton(this);
    m_copy->setObjectName("kmapCopySop");
    ui::primaryButton(m_copy);
    m_frame->addFooterButton(m_copy);
    connect(m_copy, &ElaPushButton::clicked, this, [this] { m_frame->copy(m_results[0]->toPlainText()); });

    connect(m_variables, &ElaComboBox::currentIndexChanged, this, [this](const int index) {
        m_map->setVariableCount(index + 2);
        onMapChanged();
    });
    connect(m_map, &KMapView::cellStateChanged, this, &KMapPage::onMapChanged);
    connect(m_ones, &ElaLineEdit::textEdited, this, &KMapPage::applyLists);
    connect(m_free, &ElaLineEdit::textEdited, this, &KMapPage::applyLists);
    connect(m_expression, &ElaLineEdit::textEdited, this, &KMapPage::applyExpression);
    showCorners();
    retranslate();
}

void KMapPage::solve() {
    m_solution = KMapSolver::solve(m_map->variableCount(), m_map->cellStates());
    m_map->setSolution(m_solution);
    m_results[0]->setPlainText(m_solution.sopExpression.isEmpty() ? "0" : m_solution.sopExpression);
    m_results[1]->setPlainText(m_solution.posExpression.isEmpty() ? "1" : m_solution.posExpression);
    m_results[2]->setPlainText(m_solution.verilogCode);
    m_results[3]->setPlainText(m_solution.cCode);
    showSummary();
}

void KMapPage::showSummary() {
    m_frame->setStatus(m_solution.valid
        ? tr("%1 ones  ·  %2 don't cares  ·  %3 prime implicants, %4 essential  ·  %5 literals")
              .arg(m_solution.mintermCount).arg(m_solution.dontCareCount).arg(m_solution.primeImplicants.size())
              .arg(m_solution.essentialPrimeImplicants.size()).arg(m_solution.totalLiterals)
        : QString());
}

// The lists always describe the map; an expression only does until the map changes.
void KMapPage::onMapChanged() {
    QStringList ones;
    QStringList free;
    const auto& states = m_map->cellStates();
    for (std::size_t i = 0; i < states.size(); ++i) {
        if (states[i] == CellState::One) ones << QString::number(i);
        else if (states[i] == CellState::DontCare) free << QString::number(i);
    }
    m_ones->setText(ones.join(", "));
    m_free->setText(free.join(", "));
    m_expression->clear();
    solve();
}

void KMapPage::setCells(const std::vector<CellState>& states) {
    m_map->setCellStates(states);
    onMapChanged();
}

void KMapPage::applyLists() {
    const int total = 1 << m_map->variableCount();
    std::vector<CellState> states(total, CellState::Zero);
    const auto mark = [&states, total](const QString& text, const CellState state) {
        static const QRegularExpression separators("[,\\s]+");
        for (const auto& part : text.split(separators, Qt::SkipEmptyParts)) {
            bool ok = false;
            if (const int cell = part.toInt(&ok); ok && cell >= 0 && cell < total) states[cell] = state;
        }
    };
    mark(m_ones->text(), CellState::One);
    mark(m_free->text(), CellState::DontCare);
    m_expression->clear();
    m_map->setCellStates(states);
    solve();
}

void KMapPage::applyExpression() {
    if (m_expression->text().trimmed().isEmpty()) {
        showSummary();
        return;
    }
    std::vector<CellState> states(1 << m_map->variableCount(), CellState::Zero);
    QString error;
    if (!KMapSolver::parseExpression(m_map->variableCount(), m_expression->text(), {"A", "B", "C", "D", "E", "F"}, states, error)) {
        m_frame->setStatus(tr("Expression parse error: %1").arg(error), ui::Tone::Danger);
        return;
    }
    const auto typed = m_expression->text();
    const int cursor = m_expression->cursorPosition();
    setCells(states);
    m_expression->setText(typed);
    m_expression->setCursorPosition(cursor);
}

void KMapPage::showCorners() {
    {
        const QSignalBlocker blocker(m_variables);
        m_variables->setCurrentIndex(2);
    }
    m_map->setVariableCount(4);
    std::vector<CellState> states(16, CellState::Zero);
    for (const int corner : {0, 2, 8, 10}) states[corner] = CellState::One;
    setCells(states);
}

void KMapPage::fillRandom() {
    std::vector<CellState> states(1 << m_map->variableCount(), CellState::Zero);
    for (auto& state : states) {
        const auto value = QRandomGenerator::global()->bounded(100);
        state = value < 40 ? CellState::One : value < 55 ? CellState::DontCare : CellState::Zero;
    }
    setCells(states);
}

void KMapPage::retranslate() {
    m_frame->setTitle(tr("Karnaugh Map"), tr("Simplifies Boolean functions of 2 to 6 variables. Click a cell to change it from 0 to 1 to X (don't care), list the cells, or type an expression; the result follows."));
    m_mapPane.title->setText(tr("Cells"));
    {
        const QSignalBlocker blocker(m_variables);
        for (int i = 0; i < m_variables->count(); ++i) m_variables->setItemText(i, tr("%1 variables").arg(i + 2));
    }
    m_fill->setText(tr("Fill"));
    m_fillActions[0]->setText(tr("Clear (All 0)"));
    m_fillActions[1]->setText(tr("Fill All 1s"));
    m_fillActions[2]->setText(tr("Example: four corners (B'D')"));
    m_fillActions[3]->setText(tr("Random Map"));
    m_onesLabel->setText(tr("Cells with 1"));
    m_ones->setPlaceholderText(tr("e.g. 0, 2, 8, 10 or 0 2 8 10"));
    m_freeLabel->setText(tr("Cells with X"));
    m_free->setPlaceholderText(tr("e.g. 5, 7, 13, 15"));
    m_expressionLabel->setText(tr("Expression"));
    m_expression->setPlaceholderText(tr("e.g. A'B + B C' D + ~A * C"));
    m_resultPanes[0].title->setText(tr("Sum of products"));
    m_resultPanes[1].title->setText(tr("Product of sums"));
    m_resultPanes[2].title->setText("Verilog");
    m_resultPanes[3].title->setText("C / C++");
    for (auto* button : m_copies) {
        button->setToolTip(tr("Copy"));
        button->setAccessibleName(tr("Copy"));
    }
    // The main button below copies the first result.
    m_copies[0]->hide();
    ui::setButtonText(m_copy, tr("Copy Sum of Products"));
    showSummary();
}

} // namespace kmap
