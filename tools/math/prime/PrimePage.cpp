#include "PrimePage.h"
#include "PrimeMath.h"

#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QTextOption>
#include <QVBoxLayout>

namespace prime {

PrimePage::PrimePage(QWidget* parent) : ToolPage(parent) {
    setObjectName("primePage");
    m_frame = new ui::ToolFrame(this);
    auto* content = m_frame->content();

    auto* row = new QHBoxLayout;
    row->setSpacing(4);
    m_input = new ElaLineEdit(content);
    m_input->setObjectName("primeInput");
    m_input->setText("75600");
    m_examples = ui::menuButton(content, "primeExamples");
    for (const auto* number : {"75600", "2147483647", "1000000007", "1234567890123456789"})
        m_examples->menu()->addAction(number, this, [this, number] { m_input->setText(number); });
    row->addWidget(m_input, 1);
    row->addWidget(m_examples);
    m_frame->body()->addLayout(row);

    auto* answer = new QHBoxLayout;
    answer->setSpacing(8);
    m_number = ui::valueLabel(content, ui::kSectionSize, true);
    m_kind = ui::label({}, ui::kSectionSize, ui::Tone::Secondary, content);
    m_kind->setObjectName("primeKind");
    m_kind->setWordWrap(false);
    m_previous = ui::flatButton(content, "primePrevious", ElaIconType::ChevronLeft);
    m_next = ui::flatButton(content, "primeNext", ElaIconType::ChevronRight);
    answer->addWidget(m_number, 1);
    answer->addWidget(m_kind);
    answer->addWidget(m_previous);
    answer->addWidget(m_next);
    m_frame->body()->addLayout(answer);

    const auto view = [content](ui::Pane& pane, const char* name, const int height) {
        pane = ui::makePane(content);
        auto* edit = new ElaPlainTextEdit(pane.widget);
        edit->setObjectName(name);
        edit->setReadOnly(true);
        edit->setFont(ui::monoFont(ui::kSectionSize));
        edit->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        edit->setMinimumHeight(height);
        pane.body->addWidget(edit, 1);
        return edit;
    };
    m_factors = view(m_factorsPane, "primeFactors", 64);
    m_divisors = view(m_divisorsPane, "primeDivisors", 110);
    m_divisorFacts = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_divisorsPane.widget);
    m_divisorsPane.body->insertWidget(1, m_divisorFacts);
    m_copyDivisors = ui::flatButton(m_divisorsPane.widget, "primeCopyDivisors", ElaIconType::Copy);
    m_divisorsPane.header->addWidget(m_copyDivisors);
    m_frame->body()->addWidget(m_factorsPane.widget, 1);
    m_frame->body()->addWidget(m_divisorsPane.widget, 3);

    m_copy = new ElaPushButton(this);
    m_copy->setObjectName("primeCopyFactors");
    ui::primaryButton(m_copy);
    m_frame->addFooterButton(m_copy);

    // The slowest 64-bit numbers take about 10 ms, so every edit is analyzed at once.
    connect(m_input, &ElaLineEdit::textChanged, this, &PrimePage::onInputChanged);
    connect(m_previous, &QPushButton::clicked, this, [this] { m_input->setText(QString::number(m_result.prevPrime)); });
    connect(m_next, &QPushButton::clicked, this, [this] { m_input->setText(QString::number(m_result.nextPrime)); });
    connect(m_copy, &ElaPushButton::clicked, this, [this] { m_frame->copy(m_factors->toPlainText()); });
    connect(m_copyDivisors, &QPushButton::clicked, this, [this] { m_frame->copy(m_divisors->toPlainText()); });
    retranslate();
}

void PrimePage::onInputChanged() {
    QString clean = m_input->text().trimmed();
    for (const QChar separator : {',', ' ', '_'}) clean.remove(separator);
    m_frame->setStatus({});
    if (clean.isEmpty()) {
        showNoResult({}, {});
        return;
    }
    bool ok = false;
    const uint64_t number = clean.toULongLong(&ok);
    if (!ok) {
        showNoResult(tr("Not a valid number"), tr("Please enter a valid 64-bit unsigned integer (0 ~ 18,446,744,073,709,551,615)."));
        return;
    }
    m_result = PrimeMath::analyze(number);
    showResult();
}

// Clears every result, so that none is left over from an earlier number.
void PrimePage::showNoResult(const QString& kind, const QString& explanation) {
    m_result = {};
    m_number->clear();
    m_kind->setText(kind);
    ui::setTone(m_kind, ui::Tone::Danger);
    m_factors->setPlainText(explanation);
    m_divisorFacts->clear();
    m_divisors->clear();
    m_copy->setEnabled(false);
    for (auto* button : {m_previous, m_next, m_copyDivisors}) button->hide();
}

void PrimePage::showResult() {
    const auto number = [](const uint64_t value) { return QLocale().toString(static_cast<qulonglong>(value)); };
    m_number->setText(number(m_result.number));
    m_kind->setText(m_result.isSpecial ? tr("Neither prime nor composite") : m_result.isPrime ? tr("Prime") : tr("Composite"));
    ui::setTone(m_kind, m_result.isPrime ? ui::Tone::Success : ui::Tone::Secondary);
    m_factors->setPlainText(m_result.primeFactors.empty() ? m_result.factorizationExpression
                            : QString("%1 = %2").arg(m_result.number).arg(m_result.factorizationExpression));

    m_divisorFacts->setText(m_result.allDivisors.empty() ? QString()
                            : tr("Count τ(n) = %1  ·  Sum σ(n) = %2").arg(m_result.divisorCount).arg(m_result.divisorSum));
    QStringList divisors;
    divisors.reserve(static_cast<qsizetype>(m_result.allDivisors.size()));
    for (const uint64_t divisor : m_result.allDivisors) divisors << QString::number(divisor);
    QString text = divisors.join(", ");
    if (m_result.divisorsTruncated) text += tr("\n... (Truncated, showing first 2,000 divisors)");
    m_divisors->setPlainText(text);

    m_previous->setText(number(m_result.prevPrime));
    m_next->setText(number(m_result.nextPrime));
    m_previous->setVisible(m_result.prevPrime > 0);
    m_next->setVisible(m_result.nextPrime > 0);
    m_copyDivisors->setVisible(!m_result.allDivisors.empty());
    m_copy->setEnabled(true);
}

void PrimePage::retranslate() {
    m_frame->setTitle(tr("Prime Numbers"), tr("Tells whether an integer up to 2^64 − 1 is prime, splits it into prime factors and lists its divisors. The result follows the input; spaces, commas and underscores between digits are ignored."));
    m_input->setPlaceholderText(tr("Enter a positive integer, e.g. 75600"));
    m_examples->setText(tr("Examples"));
    m_previous->setToolTip(tr("Previous prime"));
    m_next->setToolTip(tr("Next prime"));
    m_factorsPane.title->setText(tr("Prime factorization"));
    m_divisorsPane.title->setText(tr("Divisors"));
    m_copyDivisors->setText(tr("Copy All Divisors"));
    ui::setButtonText(m_copy, tr("Copy Expression"));
    onInputChanged();
}

} // namespace prime
