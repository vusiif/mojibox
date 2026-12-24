#pragma once

#include "tool/ToolPage.h"
#include "ToolFrame.h"
#include <array>

class ElaComboBox;
class ElaLineEdit;
class ElaPushButton;
class QAction;
class QFormLayout;
class QLabel;
class QPushButton;
class QTableWidget;

namespace circuit {

class CircuitPage : public ToolPage {
    Q_OBJECT
public:
    explicit CircuitPage(QWidget* parent = nullptr);

private:
    enum Mode { Parallel, Reactance, Resonance };
    // A named value to type in or to read.
    struct Field { QLabel* name; ElaLineEdit* edit; };
    struct Value { QLabel* name; QLabel* text; };

    void retranslate() override;
    void setupParallel();
    void setupReactance();
    void setupResonance();
    void calculateParallel();
    void calculateReactance();
    void calculateResonance();
    void refreshCopy();
    [[nodiscard]] QString resultText() const;
    static Field addField(QFormLayout* form, QWidget* parent, const char* name, const QString& text);
    static Value addValue(QFormLayout* form, QWidget* parent, bool main = false);

    ui::ToolFrame* m_frame;
    ElaPushButton* m_copy;

    ui::Pane m_parallelInput;
    ui::Pane m_parallelResult;
    Field m_resistors;
    Field m_voltage;
    QPushButton* m_resistorExamples;
    // Resistance, conductance, current, power.
    std::array<Value, 4> m_totals{};
    QTableWidget* m_branches;
    bool m_parallelValid = false;

    ui::Pane m_reactanceInput;
    ui::Pane m_reactanceResult;
    // Frequency, capacitance, inductance.
    std::array<Field, 3> m_reactanceFields{};
    QPushButton* m_reactanceExamples;
    std::array<QAction*, 3> m_reactanceActions{};
    // Capacitive, inductive, net.
    std::array<Value, 3> m_reactances{};
    QLabel* m_nature;
    bool m_reactanceValid = false;

    ui::Pane m_resonanceInput;
    ui::Pane m_resonanceResult;
    QFormLayout* m_resonanceForm;
    QLabel* m_targetName;
    ElaComboBox* m_target;
    // Frequency, inductance, capacitance.
    std::array<Field, 3> m_resonanceFields{};
    QLabel* m_resonance;
    Value m_impedance;
    QLabel* m_resonanceNote;
    bool m_resonanceValid = false;
};

} // namespace circuit
