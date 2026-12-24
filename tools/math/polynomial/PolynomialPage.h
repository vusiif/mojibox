#pragma once

#include "tool/ToolPage.h"
#include "ToolFrame.h"
#include <QList>
#include <array>

class ElaComboBox;
class ElaLineEdit;
class ElaPushButton;
class QLabel;
class QPushButton;
class QTableWidget;

namespace poly {

class PolynomialPage : public ToolPage {
    Q_OBJECT
public:
    explicit PolynomialPage(QWidget* parent = nullptr);

private:
    void retranslate() override;
    void showTerms();
    void applyExample(const QList<double>& coefficients);
    void solve();
    void copyRoots();

    ui::ToolFrame* m_frame;
    ElaPushButton* m_copy;
    ElaComboBox* m_degree;
    QPushButton* m_examples;
    std::array<QWidget*, 5> m_terms{};
    std::array<ElaLineEdit*, 5> m_coefficients{};
    std::array<QLabel*, 5> m_powers{};
    ui::Pane m_roots;
    QLabel* m_equation;
    QLabel* m_summary;
    QTableWidget* m_table;
};

} // namespace poly
