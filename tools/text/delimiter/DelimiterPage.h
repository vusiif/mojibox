#pragma once
#include "tool/ToolPage.h"
#include "DelimiterTypes.h"
#include "ToolFrame.h"
#include <array>

class ElaCheckBox;
class ElaPlainTextEdit;
class ElaPushButton;
class QAction;
class QPushButton;
class QTableWidget;

namespace delimiter_tool {

class DelimiterPage : public ToolPage {
    Q_OBJECT
public:
    explicit DelimiterPage(QWidget* parent = nullptr);

private:
    void retranslate() override;
    void analyze();
    void showSummary();
    void colorIssues();
    void goToIssue();
    [[nodiscard]] static QString sample(int index);

    ui::ToolFrame* m_frame;
    ui::Pane m_textPane;
    ui::Pane m_resultPane;
    ElaPlainTextEdit* m_editor;
    QPushButton* m_examples;
    std::array<QAction*, 3> m_exampleActions{};
    QPushButton* m_copy;
    QPushButton* m_clear;

    ui::MoreOptions* m_more;
    ElaCheckBox* m_brackets;
    ElaCheckBox* m_angles;
    ElaCheckBox* m_quotes;
    ElaCheckBox* m_chinese;
    ElaCheckBox* m_escaped;

    ui::Segmented* m_view;
    QTableWidget* m_issues;
    QTableWidget* m_pairs;
    ElaPushButton* m_complete;

    DelimiterCheckResult m_result;
};

} // namespace delimiter_tool
