#include "CircuitPage.h"
#include "CircuitCalculator.h"

#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaPushButton.h>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>

namespace circuit {

CircuitPage::CircuitPage(QWidget* parent) : ToolPage(parent) {
    setObjectName("circuitPage");
    m_frame = new ui::ToolFrame(this);
    m_copy = new ElaPushButton(this);
    m_copy->setObjectName("circuitCopy");
    ui::primaryButton(m_copy);
    setupParallel();
    setupReactance();
    setupResonance();
    m_frame->addFooterButton(m_copy);
    connect(m_copy, &ElaPushButton::clicked, this, [this] { m_frame->copy(resultText()); });
    m_frame->onModeChanged = [this](int) {
        m_frame->setStatus({});
        refreshCopy();
    };
    retranslate();
}

CircuitPage::Field CircuitPage::addField(QFormLayout* form, QWidget* parent, const char* name, const QString& text) {
    Field field{ui::label({}, ui::kBodySize, ui::Tone::Primary, parent), new ElaLineEdit(parent)};
    field.edit->setObjectName(name);
    field.edit->setText(text);
    field.name->setBuddy(field.edit);
    form->addRow(field.name, field.edit);
    return field;
}

CircuitPage::Value CircuitPage::addValue(QFormLayout* form, QWidget* parent, const bool main) {
    const Value value{ui::label({}, ui::kBodySize, ui::Tone::Secondary, parent),
                      ui::valueLabel(parent, main ? ui::kSectionSize : ui::kBodySize, main)};
    form->addRow(value.name, value.text);
    return value;
}

void CircuitPage::setupParallel() {
    auto* body = m_frame->addMode("circuitParallel");
    m_parallelInput = ui::makePane(m_frame->content());
    auto* input = m_parallelInput.widget;
    auto* form = ui::makeForm();
    m_resistors = addField(form, input, "circuitResistors", "10k, 10k, 5k");
    m_voltage = addField(form, input, "circuitVoltage", "12");
    m_parallelInput.body->addLayout(form);
    m_parallelInput.body->addStretch();
    m_resistorExamples = ui::menuButton(input, "circuitExamples");
    for (const auto* list : {"10k, 10k", "10k, 10k, 10k", "4k7, 10k", "1k, 2k2, 4k7"})
        m_resistorExamples->menu()->addAction(list, this, [this, list] { m_resistors.edit->setText(list); });
    m_parallelInput.header->addWidget(m_resistorExamples);

    m_parallelResult = ui::makePane(m_frame->content());
    auto* totals = ui::makeForm();
    for (std::size_t i = 0; i < m_totals.size(); ++i) m_totals[i] = addValue(totals, m_parallelResult.widget, i == 0);
    m_totals[0].text->setObjectName("circuitResistance");
    m_parallelResult.body->addLayout(totals);
    m_parallelResult.body->addStretch();
    m_frame->addSplit(body, {{input, 1}, {m_parallelResult.widget, 1}}, 0);

    m_branches = new QTableWidget(m_frame->content());
    m_branches->setObjectName("circuitBranches");
    ui::styleTableWidget(m_branches);
    m_branches->setColumnCount(5);
    m_branches->horizontalHeader()->setMinimumSectionSize(48);
    for (int column = 0; column < 5; ++column)
        m_branches->horizontalHeader()->setSectionResizeMode(column, column == 0 ? QHeaderView::ResizeToContents : QHeaderView::Stretch);
    m_branches->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_branches->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_branches->setMinimumHeight(140);
    body->addWidget(m_branches, 1);

    connect(m_resistors.edit, &ElaLineEdit::textChanged, this, &CircuitPage::calculateParallel);
    connect(m_voltage.edit, &ElaLineEdit::textChanged, this, &CircuitPage::calculateParallel);
}

void CircuitPage::setupReactance() {
    auto* body = m_frame->addMode("circuitReactance");
    m_reactanceInput = ui::makePane(m_frame->content());
    auto* input = m_reactanceInput.widget;
    auto* form = ui::makeForm();
    m_reactanceFields = {addField(form, input, "circuitFrequency", "1 kHz"), addField(form, input, "circuitCapacitance", "100 nF"),
                         addField(form, input, "circuitInductance", "10 mH")};
    m_reactanceInput.body->addLayout(form);
    m_reactanceInput.body->addStretch();
    m_reactanceExamples = ui::menuButton(input, "circuitReactanceExamples");
    constexpr std::array<std::array<const char*, 3>, 3> examples{{{"50 Hz", "100 uF", "100 mH"}, {"1 kHz", "100 nF", "10 mH"},
                                                                 {"13.56 MHz", "100 pF", "1.38 uH"}}};
    for (std::size_t i = 0; i < examples.size(); ++i)
        m_reactanceActions[i] = m_reactanceExamples->menu()->addAction({}, this, [this, example = examples[i]] {
            for (std::size_t field = 0; field < example.size(); ++field) m_reactanceFields[field].edit->setText(example[field]);
        });
    m_reactanceInput.header->addWidget(m_reactanceExamples);

    m_reactanceResult = ui::makePane(m_frame->content());
    auto* values = ui::makeForm();
    for (auto& value : m_reactances) value = addValue(values, m_reactanceResult.widget, true);
    m_nature = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_reactanceResult.widget);
    m_reactanceResult.body->addLayout(values);
    m_reactanceResult.body->addWidget(m_nature);
    m_reactanceResult.body->addStretch();
    m_frame->addSplit(body, {{input, 1}, {m_reactanceResult.widget, 1}});
    for (const auto& field : m_reactanceFields) connect(field.edit, &ElaLineEdit::textChanged, this, &CircuitPage::calculateReactance);
}

void CircuitPage::setupResonance() {
    auto* body = m_frame->addMode("circuitResonance");
    m_resonanceInput = ui::makePane(m_frame->content());
    auto* input = m_resonanceInput.widget;
    m_resonanceForm = ui::makeForm();
    m_targetName = ui::label({}, ui::kBodySize, ui::Tone::Primary, input);
    m_target = new ElaComboBox(input);
    m_target->setObjectName("circuitTarget");
    m_target->addItems({{}, {}, {}});
    m_resonanceForm->addRow(m_targetName, m_target);
    m_resonanceFields = {addField(m_resonanceForm, input, "circuitResonanceFrequency", "13.56 MHz"),
                         addField(m_resonanceForm, input, "circuitResonanceInductance", "1.38 uH"),
                         addField(m_resonanceForm, input, "circuitResonanceCapacitance", "100 pF")};
    m_resonanceInput.body->addLayout(m_resonanceForm);
    m_resonanceInput.body->addStretch();

    m_resonanceResult = ui::makePane(m_frame->content());
    m_resonance = ui::valueLabel(m_resonanceResult.widget, ui::kTitleSize, true);
    m_resonance->setObjectName("circuitResonanceResult");
    auto* values = ui::makeForm();
    m_impedance = addValue(values, m_resonanceResult.widget);
    m_resonanceNote = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_resonanceResult.widget);
    m_resonanceResult.body->addWidget(m_resonance);
    m_resonanceResult.body->addLayout(values);
    m_resonanceResult.body->addWidget(m_resonanceNote);
    m_resonanceResult.body->addStretch();
    m_frame->addSplit(body, {{input, 1}, {m_resonanceResult.widget, 1}});

    connect(m_target, &ElaComboBox::currentIndexChanged, this, &CircuitPage::calculateResonance);
    for (const auto& field : m_resonanceFields) connect(field.edit, &ElaLineEdit::textChanged, this, &CircuitPage::calculateResonance);
}

void CircuitPage::retranslate() {
    m_frame->setTitle(tr("Circuit Calculator"), tr("Calculates parallel resistance, AC reactance and LC resonance. Values take the prefixes p, n, u, m, k, M and G, and forms such as 4k7 or 2R2. Results follow the input."));
    m_frame->setModeText(Parallel, tr("Parallel"));
    m_frame->setModeText(Reactance, tr("AC Reactance"));
    m_frame->setModeText(Resonance, tr("LC Resonance"));
    ui::setButtonText(m_copy, tr("Copy Result"));

    m_parallelInput.title->setText(tr("Values"));
    m_resistorExamples->setText(tr("Examples"));
    m_resistors.name->setText(tr("Resistors"));
    m_resistors.edit->setPlaceholderText(tr("e.g. 10k, 10k, 5k, 4k7, 100, 2R2, 1M"));
    m_voltage.name->setText(tr("Voltage (V)"));
    m_voltage.edit->setPlaceholderText(tr("Optional, for current and power"));
    m_parallelResult.title->setText(tr("Result"));
    m_totals[0].name->setText(tr("Total resistance"));
    m_totals[1].name->setText(tr("Conductance"));
    m_totals[2].name->setText(tr("Total current"));
    m_totals[3].name->setText(tr("Total power"));
    m_branches->setHorizontalHeaderLabels({tr("Branch"), tr("Resistance"), tr("Current"), tr("Power"), tr("Share")});

    m_reactanceInput.title->setText(tr("Values"));
    m_reactanceExamples->setText(tr("Examples"));
    m_reactanceFields[0].name->setText(tr("Frequency f"));
    m_reactanceFields[1].name->setText(tr("Capacitance C"));
    m_reactanceFields[2].name->setText(tr("Inductance L"));
    m_reactanceFields[0].edit->setPlaceholderText(tr("e.g. 50, 1k, 13.56M"));
    m_reactanceFields[1].edit->setPlaceholderText(tr("e.g. 100p, 100n, 10u, 100u"));
    m_reactanceFields[2].edit->setPlaceholderText(tr("e.g. 1u, 10m, 100m, 1"));
    m_reactanceActions[0]->setText(tr("Mains (50 Hz, 100uF, 100mH)"));
    m_reactanceActions[1]->setText(tr("Audio (1 kHz, 100nF, 10mH)"));
    m_reactanceActions[2]->setText(tr("HF RF (13.56 MHz, 100pF, 1.38μH)"));
    m_reactanceResult.title->setText(tr("Result"));
    m_reactances[0].name->setText(tr("Capacitive X_C = 1 / (2πfC)"));
    m_reactances[1].name->setText(tr("Inductive X_L = 2πfL"));
    m_reactances[2].name->setText(tr("Net |X_L − X_C|"));

    m_resonanceInput.title->setText(tr("Values"));
    m_targetName->setText(tr("Find"));
    m_target->setItemText(0, tr("Resonance frequency f₀"));
    m_target->setItemText(1, tr("Inductance L"));
    m_target->setItemText(2, tr("Capacitance C"));
    m_resonanceFields[0].name->setText(tr("Resonance frequency f₀"));
    m_resonanceFields[1].name->setText(tr("Inductance L"));
    m_resonanceFields[2].name->setText(tr("Capacitance C"));
    m_resonanceFields[0].edit->setPlaceholderText(tr("e.g. 100k, 13.56M, 100M"));
    m_resonanceFields[1].edit->setPlaceholderText(tr("e.g. 1u, 10u, 1m"));
    m_resonanceFields[2].edit->setPlaceholderText(tr("e.g. 10p, 100p, 10n"));
    m_resonanceResult.title->setText(tr("Result"));
    m_impedance.name->setText(tr("Impedance Z₀ = √(L/C)"));

    calculateParallel();
    calculateReactance();
    calculateResonance();
}

void CircuitPage::calculateParallel() {
    m_frame->setStatus({});
    const auto resistors = CircuitCalculator::parseResistorList(m_resistors.edit->text());
    m_parallelValid = !resistors.isEmpty();
    m_branches->setRowCount(0);
    if (!m_parallelValid) {
        for (const auto& total : m_totals) total.text->setText("-");
        m_totals[0].text->setText(tr("Invalid input"));
        refreshCopy();
        return;
    }
    const auto typed = CircuitCalculator::parseEngineeringValue(m_voltage.edit->text());
    const double voltage = typed && std::isfinite(*typed) && *typed > 0.0 ? *typed : 0.0;
    const bool powered = voltage > 0.0;
    const auto result = CircuitCalculator::calculateParallel(resistors, voltage);
    m_totals[0].text->setText(result.formattedEquivalentResistance);
    m_totals[1].text->setText(CircuitCalculator::formatEngineeringValue(result.conductance, "S"));
    m_totals[2].text->setText(powered ? CircuitCalculator::formatEngineeringValue(result.totalCurrent, "A") : tr("Needs a voltage"));
    m_totals[3].text->setText(powered ? CircuitCalculator::formatEngineeringValue(result.totalPower, "W") : tr("Needs a voltage"));

    m_branches->setRowCount(static_cast<int>(result.branches.size()));
    for (int i = 0; i < result.branches.size(); ++i) {
        const auto& branch = result.branches[i];
        const QStringList cells{QString("#%1").arg(i + 1), branch.formattedResistance, powered ? branch.formattedCurrent : "-",
                                powered ? branch.formattedPower : "-",
                                powered ? QString::number(branch.currentRatio, 'f', 1) + "%" : "-"};
        for (int column = 0; column < cells.size(); ++column) m_branches->setItem(i, column, new QTableWidgetItem(cells[column]));
    }
    refreshCopy();
}

void CircuitPage::calculateReactance() {
    m_frame->setStatus({});
    std::array<double, 3> values{};
    m_reactanceValid = true;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto text = m_reactanceFields[i].edit->text().trimmed();
        const auto value = CircuitCalculator::parseEngineeringValue(text);
        // The capacitor or the coil may be left out, the frequency not.
        const bool missing = text.isEmpty() && i > 0;
        const bool valid = missing || (value && std::isfinite(*value) && (i == 0 ? *value > 0.0 : *value >= 0.0));
        m_reactanceValid = m_reactanceValid && valid;
        values[i] = value.value_or(0.0);
    }
    if (!m_reactanceValid) {
        for (const auto& value : m_reactances) value.text->setText("-");
        m_nature->setText(tr("Invalid input"));
        refreshCopy();
        return;
    }
    const auto result = CircuitCalculator::calculateReactance(values[0], values[1], values[2]);
    m_reactances[0].text->setText(result.formattedXc);
    m_reactances[1].text->setText(result.formattedXl);
    m_reactances[2].text->setText(result.formattedNetReactance);
    switch (result.nature) {
    case CircuitNature::Capacitive: m_nature->setText(tr("Capacitive dominant (Current leads voltage)")); break;
    case CircuitNature::Inductive: m_nature->setText(tr("Inductive dominant (Voltage leads current)")); break;
    case CircuitNature::Resonant: m_nature->setText(tr("Purely Resistive / Resonant (In Phase)")); break;
    }
    refreshCopy();
}

void CircuitPage::calculateResonance() {
    m_frame->setStatus({});
    const int target = m_target->currentIndex();
    std::array<std::optional<double>, 3> values;
    bool known = true;
    for (int i = 0; i < 3; ++i) {
        // The wanted value is not an input, so its field goes away.
        m_resonanceForm->setRowVisible(m_resonanceFields[i].edit, i != target);
        if (i == target) continue;
        values[i] = CircuitCalculator::parseEngineeringValue(m_resonanceFields[i].edit->text());
        known = known && values[i] && std::isfinite(*values[i]) && *values[i] > 0.0;
    }
    ResonanceResult result;
    if (known) result = CircuitCalculator::calculateResonance(values[0], values[1], values[2]);
    m_resonanceValid = known && result.frequencyHz > 0.0 && result.inductanceH > 0.0 && result.capacitanceF > 0.0;
    if (!m_resonanceValid) {
        m_resonance->setText(tr("Invalid input"));
        m_impedance.text->setText("-");
        m_resonanceNote->setText(known ? tr("Calculation out of range.") : tr("Enter positive finite values for the two known parameters."));
    } else {
        m_resonance->setText(target == 0 ? QString("f₀ = %1").arg(result.formattedFrequency)
                             : target == 1 ? QString("L = %1").arg(result.formattedInductance)
                                           : QString("C = %1").arg(result.formattedCapacitance));
        m_impedance.text->setText(result.formattedZ0);
        m_resonanceNote->setText("f₀ = 1 / (2π√(LC))");
    }
    refreshCopy();
}

QString CircuitPage::resultText() const {
    const auto lines = [](const auto& values) {
        QStringList list;
        for (const auto& value : values) list << value.name->text() + ": " + value.text->text();
        return list.join('\n');
    };
    switch (m_frame->currentMode()) {
    case Parallel: return m_parallelValid ? lines(m_totals) : QString();
    case Reactance: return m_reactanceValid ? lines(m_reactances) + '\n' + m_nature->text() : QString();
    default: return m_resonanceValid ? m_resonance->text() : QString();
    }
}

void CircuitPage::refreshCopy() { m_copy->setEnabled(!resultText().isEmpty()); }

} // namespace circuit
