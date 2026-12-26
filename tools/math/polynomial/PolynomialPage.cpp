#include "PolynomialPage.h"
#include "PolynomialSolver.h"

#include <ElaComboBox.h>
#include <ElaFlowLayout.h>
#include <ElaLineEdit.h>
#include <ElaPushButton.h>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace poly {

PolynomialPage::PolynomialPage(QWidget* parent) : ToolPage(parent) {
    setObjectName("polynomialPage");
    m_frame = new ui::ToolFrame(this);
    auto* content = m_frame->content();

    auto* choice = new QHBoxLayout;
    choice->setSpacing(8);
    m_degree = new ElaComboBox(content);
    m_degree->setObjectName("polynomialDegree");
    m_degree->setMinimumContentsLength(14);
    m_degree->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    for (int degree = 1; degree <= 4; ++degree) m_degree->addItem({}, degree);
    m_degree->setCurrentIndex(1);
    m_examples = ui::menuButton(content, "polynomialExamples");
    struct Example { const char* text; QList<double> coefficients; };
    for (const auto& [text, coefficients] : {Example{"x² − 5x + 6 = 0", {1, -5, 6}}, Example{"x² + 1 = 0", {1, 0, 1}},
                                             Example{"x³ − 3x + 1 = 0", {1, 0, -3, 1}}, Example{"x³ − 1 = 0", {1, 0, 0, -1}},
                                             Example{"x⁴ − 5x² + 4 = 0", {1, 0, -5, 0, 4}}, Example{"x⁴ + 1 = 0", {1, 0, 0, 0, 1}}})
        m_examples->menu()->addAction(QString::fromUtf8(text), this, [this, coefficients] { applyExample(coefficients); });
    choice->addWidget(m_degree, 1);
    choice->addWidget(m_examples);
    m_frame->body()->addLayout(choice);

    auto* terms = new ElaFlowLayout(0, 6, 8);
    terms->setIsAnimation(false);
    constexpr std::array initial{"1", "-5", "6", "0", "0"};
    for (std::size_t i = 0; i < m_terms.size(); ++i) {
        m_terms[i] = new QWidget(content);
        m_terms[i]->setObjectName(QStringLiteral("polynomialTerm%1").arg(i));
        auto* row = new QHBoxLayout(m_terms[i]);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(6);
        m_coefficients[i] = new ElaLineEdit(m_terms[i]);
        m_coefficients[i]->setObjectName(QStringLiteral("polynomialCoefficient%1").arg(i));
        m_coefficients[i]->setMinimumWidth(56);
        m_coefficients[i]->setMaximumWidth(100);
        m_coefficients[i]->setText(initial[i]);
        m_powers[i] = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_terms[i]);
        m_powers[i]->setBuddy(m_coefficients[i]);
        row->addWidget(m_coefficients[i]);
        row->addWidget(m_powers[i]);
        terms->addWidget(m_terms[i]);
        connect(m_coefficients[i], &ElaLineEdit::textChanged, this, &PolynomialPage::solve);
    }
    m_frame->body()->addLayout(terms);

    m_roots = ui::makePane(content);
    m_equation = ui::valueLabel(m_roots.widget, ui::kSectionSize, true);
    m_summary = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_roots.widget);
    m_summary->setObjectName("polynomialSummary");
    m_table = new QTableWidget(m_roots.widget);
    m_table->setObjectName("polynomialRoots");
    ui::styleTableWidget(m_table);
    m_table->setColumnCount(4);
    m_table->horizontalHeader()->setMinimumSectionSize(64);
    for (int column = 0; column < 4; ++column)
        m_table->horizontalHeader()->setSectionResizeMode(column, column == 1 ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setMinimumHeight(170);
    m_roots.body->addWidget(m_equation);
    m_roots.body->addWidget(m_summary);
    m_roots.body->addWidget(m_table, 1);
    m_frame->body()->addWidget(m_roots.widget, 1);

    m_copy = new ElaPushButton(this);
    m_copy->setObjectName("polynomialCopy");
    ui::primaryButton(m_copy);
    m_frame->addFooterButton(m_copy);
    connect(m_copy, &ElaPushButton::clicked, this, &PolynomialPage::copyRoots);
    connect(m_degree, &ElaComboBox::currentIndexChanged, this, [this] {
        showTerms();
        solve();
    });
    showTerms();
    retranslate();
}

void PolynomialPage::retranslate() {
    m_frame->setTitle(tr("Polynomial Solver"), tr("Finds the real and complex roots of equations of degree 1 to 4. The roots follow the coefficients as you type."));
    m_degree->setItemText(0, tr("Linear: ax + b = 0"));
    m_degree->setItemText(1, tr("Quadratic: ax² + bx + c = 0"));
    m_degree->setItemText(2, tr("Cubic: ax³ + bx² + cx + d = 0"));
    m_degree->setItemText(3, tr("Quartic: ax⁴ + bx³ + cx² + dx + e = 0"));
    m_examples->setText(tr("Examples"));
    m_roots.title->setText(tr("Roots"));
    m_table->setHorizontalHeaderLabels({tr("Root"), tr("Value"), tr("Type"), tr("Multiplicity")});
    ui::setButtonText(m_copy, tr("Copy All Roots"));
    solve();
}

void PolynomialPage::showTerms() {
    const int degree = m_degree->currentData().toInt();
    static const std::array powers{QStringLiteral("= 0"), QStringLiteral("x +"), QStringLiteral("x² +"),
                                   QStringLiteral("x³ +"), QStringLiteral("x⁴ +")};
    for (int i = 0; i < static_cast<int>(m_terms.size()); ++i) {
        m_terms[i]->setVisible(i <= degree);
        if (i <= degree) m_powers[i]->setText(powers[degree - i]);
    }
}

void PolynomialPage::applyExample(const QList<double>& coefficients) {
    {
        const QSignalBlocker degree(m_degree);
        m_degree->setCurrentIndex(static_cast<int>(coefficients.size()) - 2);
        for (int i = 0; i < coefficients.size(); ++i) {
            const QSignalBlocker edit(m_coefficients[i]);
            m_coefficients[i]->setText(QString::number(coefficients[i]));
        }
    }
    showTerms();
    solve();
}

void PolynomialPage::solve() {
    QList<double> coefficients;
    for (int i = 0; i <= m_degree->currentData().toInt(); ++i) coefficients << m_coefficients[i]->text().toDouble();
    const auto result = PolynomialSolver::solve(coefficients);

    m_frame->setStatus({});
    m_equation->setText(result.equationString);
    if (!result.roots.isEmpty()) {
        QStringList parts{tr("Real roots: %1").arg(result.realRootCount), tr("Complex pairs: %1").arg(result.complexPairCount)};
        if (result.hasDiscriminant) parts << tr("Discriminant Δ = %1").arg(QString::number(result.discriminant, 'g', 6));
        if (!result.reliable) parts << tr("Only approximate");
        m_summary->setText(parts.join("  ·  "));
    } else if (!std::ranges::all_of(coefficients, [](const double value) { return std::isfinite(value); })) {
        m_summary->setText(tr("The coefficients must be ordinary numbers."));
    } else if (!result.reliable) {
        m_summary->setText(tr("The roots are too large or too small to be calculated."));
    } else {
        const bool always = std::ranges::all_of(coefficients, [](const double value) { return value == 0.0; });
        m_summary->setText(always ? tr("Every x is a solution.") : tr("There is no solution."));
    }

    m_table->setRowCount(static_cast<int>(result.roots.size()));
    for (int i = 0; i < result.roots.size(); ++i) {
        const auto& root = result.roots[i];
        m_table->setItem(i, 0, new QTableWidgetItem(QString("x%1").arg(i + 1)));
        auto* value = new QTableWidgetItem(root.formatted);
        value->setToolTip(root.formatted);
        m_table->setItem(i, 1, value);
        m_table->setItem(i, 2, new QTableWidgetItem(!root.isReal ? tr("Complex Conjugate")
                                                    : root.multiplicity > 1 ? tr("Real (Multiple)") : tr("Real (Simple)")));
        m_table->setItem(i, 3, new QTableWidgetItem(QString::number(root.multiplicity)));
    }
    m_copy->setEnabled(!result.roots.isEmpty());
}

void PolynomialPage::copyRoots() {
    QStringList lines{m_equation->text(), m_summary->text()};
    for (int i = 0; i < m_table->rowCount(); ++i)
        lines << QString("%1 = %2 (%3, %4: %5)").arg(m_table->item(i, 0)->text(), m_table->item(i, 1)->text(),
                                                    m_table->item(i, 2)->text(), tr("Multiplicity"), m_table->item(i, 3)->text());
    m_frame->copy(lines.join('\n'));
}

} // namespace poly
