#pragma once
#include "tool/ToolPage.h"
#include "RegexTypes.h"
#include "ToolFrame.h"
#include <QFutureWatcher>
#include <QList>
#include <QTimer>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

class ElaCheckBox;
class ElaComboBox;
class ElaLineEdit;
class ElaPlainTextEdit;
class ElaPushButton;
class ElaSpinBox;
class QLabel;
class QPushButton;
class QTableWidget;

namespace regex_tool {

class RegexPage : public ToolPage {
    Q_OBJECT
public:
    explicit RegexPage(QWidget* parent = nullptr);
    ~RegexPage() override;

private:
    enum Mode { Test, Build, Templates, Explain };
    struct Run {
        uint64_t revision = 0;
        RegexResult result;
    };

    void retranslate() override;
    void setupTest();
    void setupBuild();
    void setupTemplates();
    void setupExplain();

    void test();
    void showMatches();
    void highlightMatches();
    void showStatus();
    void refreshMain();
    void runMain();
    void useInTester(const QString& pattern);

    void addBlock();
    void moveBlock(int step);
    void refreshBlocks(int selected = -1);
    void fillTemplates();
    void showGenerated();
    void explain();

    ui::ToolFrame* m_frame;
    // Copies the expression, or takes the built one to the test.
    ElaPushButton* m_main;

    // Test
    QLabel* m_patternLabel;
    ElaLineEdit* m_pattern;
    ElaCheckBox* m_ignoreCase;
    ElaCheckBox* m_multiline;
    ElaCheckBox* m_dotAll;
    ui::Pane m_textPane;
    ElaPlainTextEdit* m_text;
    QPushButton* m_clear;
    ui::Pane m_replacePane;
    ElaLineEdit* m_replacement;
    ElaPlainTextEdit* m_replaced;
    QPushButton* m_copyReplaced;
    ui::Pane m_matchPane;
    QPushButton* m_copyMatches;
    QTableWidget* m_matches;
    RegexResult m_result;
    QTimer m_delay;
    QFutureWatcher<Run> m_worker;
    std::shared_ptr<std::atomic_uint64_t> m_generation = std::make_shared<std::atomic_uint64_t>(0);
    uint64_t m_revision = 0;

    // Build
    ui::Pane m_partPane;
    QLabel* m_contentLabel;
    ElaComboBox* m_content;
    ElaLineEdit* m_custom;
    QLabel* m_countLabel;
    ElaComboBox* m_count;
    QWidget* m_countRange;
    ElaSpinBox* m_least;
    QLabel* m_rangeDash;
    ElaSpinBox* m_most;
    ElaCheckBox* m_capture;
    QPushButton* m_add;
    ui::Pane m_blockPane;
    // Up, down, remove, clear.
    std::array<QPushButton*, 4> m_blockActions{};
    QTableWidget* m_blockList;
    ElaCheckBox* m_lineStart;
    ElaCheckBox* m_lineEnd;
    QLabel* m_builtLabel;
    ElaLineEdit* m_built;
    QList<RegexBlock> m_blocks;

    // Templates
    ui::Pane m_betweenPane;
    ElaLineEdit* m_left;
    ElaLineEdit* m_right;
    ElaCheckBox* m_include;
    ElaCheckBox* m_greedy;
    QLabel* m_betweenPattern;
    QPushButton* m_useBetween;
    ui::Pane m_numberPane;
    ElaLineEdit* m_prefix;
    ElaLineEdit* m_suffix;
    QLabel* m_digitsLabel;
    ElaSpinBox* m_leastDigits;
    ElaSpinBox* m_mostDigits;
    QLabel* m_numberPattern;
    QPushButton* m_useNumber;
    ui::Pane m_templatePane;
    QTableWidget* m_templates;

    // Explain
    ElaLineEdit* m_explained;
    QPushButton* m_fromTester;
    QTableWidget* m_explanation;
};

} // namespace regex_tool
