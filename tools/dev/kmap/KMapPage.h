#pragma once

#include "tool/ToolPage.h"
#include "KMapTypes.h"
#include "ToolFrame.h"
#include <array>
#include <vector>

class ElaComboBox;
class ElaLineEdit;
class ElaPlainTextEdit;
class ElaPushButton;
class QAction;
class QLabel;
class QPushButton;

namespace kmap {

class KMapView;

class KMapPage : public ToolPage {
    Q_OBJECT

public:
    explicit KMapPage(QWidget* parent = nullptr);

private:
    void retranslate() override;
    void solve();
    void showSummary();
    void applyLists();
    void applyExpression();
    void setCells(const std::vector<CellState>& states);
    void onMapChanged();
    void fillRandom();
    void showCorners();

    ui::ToolFrame* m_frame;
    ui::Pane m_mapPane;
    ElaComboBox* m_variables;
    QPushButton* m_fill;
    std::array<QAction*, 4> m_fillActions{};
    KMapView* m_map;
    QLabel* m_onesLabel;
    QLabel* m_freeLabel;
    QLabel* m_expressionLabel;
    ElaLineEdit* m_ones;
    ElaLineEdit* m_free;
    ElaLineEdit* m_expression;

    // Sum of products, product of sums, Verilog, C++.
    std::array<ui::Pane, 4> m_resultPanes;
    std::array<ElaPlainTextEdit*, 4> m_results{};
    std::array<QPushButton*, 4> m_copies{};
    ElaPushButton* m_copy;

    KMapSolution m_solution;
};

} // namespace kmap
