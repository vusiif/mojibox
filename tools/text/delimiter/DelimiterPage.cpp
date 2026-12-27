#include "DelimiterPage.h"
#include "DelimiterEngine.h"
#include "WrapLayout.h"

#include <ElaCheckBox.h>
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QTableWidget>
#include <QTextCursor>
#include <QTextEdit>
#include <QVBoxLayout>

namespace delimiter_tool {

DelimiterPage::DelimiterPage(QWidget* parent) : ToolPage(parent)
{
    setObjectName("delimiterPage");
    m_frame = new ui::ToolFrame(this);

    m_textPane = ui::makePane(m_frame->content());
    m_editor = new ElaPlainTextEdit(m_textPane.widget);
    m_editor->setObjectName("delimiterEditor");
    m_editor->setFont(ui::monoFont(ui::kBodySize));
    m_editor->setMinimumHeight(130);
    m_textPane.body->addWidget(m_editor, 1);
    m_examples = ui::menuButton(m_textPane.widget, "delimiterExamples");
    for (int i = 0; i < static_cast<int>(m_exampleActions.size()); ++i)
        m_exampleActions[i] = m_examples->menu()->addAction({}, this, [this, i] { m_editor->setPlainText(sample(i)); });
    m_copy = ui::flatButton(m_textPane.widget, "delimiterCopy", ElaIconType::Copy);
    m_clear = ui::flatButton(m_textPane.widget, "delimiterClear");
    for (auto* button : {m_examples, m_copy, m_clear}) m_textPane.header->addWidget(button);

    m_more = new ui::MoreOptions(m_textPane.widget);
    auto* options = new ui::WrapLayout(16, 4);
    m_more->box()->setLayout(options);
    const auto option = [this, options](const char* name, const bool checked) {
        auto* box = new ElaCheckBox(m_more->box());
        box->setObjectName(name);
        box->setChecked(checked);
        options->addWidget(box);
        connect(box, &ElaCheckBox::toggled, this, &DelimiterPage::analyze);
        return box;
    };
    m_brackets = option("delimiterBrackets", true);
    m_quotes = option("delimiterQuotes", true);
    m_chinese = option("delimiterChinese", true);
    m_angles = option("delimiterAngles", false);
    m_escaped = option("delimiterEscaped", true);
    m_more->placeButton(m_textPane.header, m_textPane.header->indexOf(m_examples));
    m_textPane.body->insertWidget(1, m_more);
    m_frame->body()->addWidget(m_textPane.widget, 1);

    m_resultPane = ui::makePane(m_frame->content());
    m_view = new ui::Segmented(m_resultPane.widget);
    m_view->setObjectName("delimiterResults");
    m_view->add("delimiterShowIssues");
    m_view->add("delimiterShowPairs");
    m_resultPane.header->addWidget(m_view);
    const auto table = [this](const char* name, const int columns) {
        auto* view = new QTableWidget(0, columns, m_resultPane.widget);
        view->setObjectName(name);
        ui::styleTableWidget(view);
        for (int column = 0; column < columns; ++column)
            view->horizontalHeader()->setSectionResizeMode(column, column == columns - 1 ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
        view->setEditTriggers(QAbstractItemView::NoEditTriggers);
        view->setSelectionBehavior(QAbstractItemView::SelectRows);
        view->setSelectionMode(QAbstractItemView::SingleSelection);
        view->setMinimumHeight(150);
        m_resultPane.body->addWidget(view, 1);
        return view;
    };
    m_issues = table("delimiterIssues", 5);
    m_pairs = table("delimiterPairStats", 3);
    m_pairs->hide();
    m_view->onChanged = [this](const int view) {
        m_issues->setVisible(view == 0);
        m_pairs->setVisible(view == 1);
    };
    m_frame->body()->addWidget(m_resultPane.widget, 1);

    m_complete = new ElaPushButton(this);
    m_complete->setObjectName("delimiterAutoClose");
    ui::primaryButton(m_complete);
    m_frame->addFooterButton(m_complete);

    connect(m_editor, &ElaPlainTextEdit::textChanged, this, &DelimiterPage::analyze);
    connect(m_copy, &QPushButton::clicked, this, [this] { m_frame->copy(m_editor->toPlainText()); });
    connect(m_clear, &QPushButton::clicked, m_editor, &ElaPlainTextEdit::clear);
    connect(m_complete, &ElaPushButton::clicked, this, [this] { m_editor->setPlainText(m_result.autoClosedText); });
    connect(m_issues, &QTableWidget::itemSelectionChanged, this, &DelimiterPage::goToIssue);
    ui::onThemeChanged(this, [this] { colorIssues(); });
    retranslate();
}

void DelimiterPage::analyze()
{
    const auto text = m_editor->toPlainText();
    m_result = DelimiterEngine::analyze(text, {.checkCodeBrackets = m_brackets->isChecked(), .checkAngleBrackets = m_angles->isChecked(),
                                               .checkQuotes = m_quotes->isChecked(), .checkChinese = m_chinese->isChecked(),
                                               .ignoreEscaped = m_escaped->isChecked()});
    m_more->setModified(!m_brackets->isChecked() || m_angles->isChecked() || !m_quotes->isChecked() || !m_chinese->isChecked() || !m_escaped->isChecked());
    m_copy->setVisible(!text.isEmpty());
    m_clear->setVisible(!text.isEmpty());
    m_complete->setEnabled(!m_result.isBalanced && !m_result.autoClosedText.isEmpty() && m_result.autoClosedText != text);
    showSummary();

    m_issues->setRowCount(static_cast<int>(m_result.issues.size()));
    for (int row = 0; row < m_result.issues.size(); ++row) {
        const auto& issue = m_result.issues[row];
        QString type;
        QString suggestion;
        switch (issue.type) {
        case DelimiterIssueType::Unclosed:
            type = tr("Unclosed");
            suggestion = tr("Add %1 to close %2.").arg(issue.expectedChar, issue.foundChar);
            break;
        case DelimiterIssueType::ExtraCloser:
            type = tr("Extra closer");
            suggestion = tr("Remove the extra %1.").arg(issue.foundChar);
            break;
        case DelimiterIssueType::Mismatched:
            type = tr("Mismatch");
            suggestion = tr("Expected %1 here.").arg(issue.expectedChar);
            break;
        }
        const QStringList cells{QString::number(row + 1), tr("Line %1, column %2").arg(issue.line).arg(issue.column), type, issue.foundChar, suggestion};
        for (int column = 0; column < cells.size(); ++column) m_issues->setItem(row, column, new QTableWidgetItem(cells[column]));
        m_issues->item(row, 4)->setToolTip(suggestion);
    }

    m_pairs->setRowCount(static_cast<int>(m_result.stats.size()));
    for (int row = 0; row < m_result.stats.size(); ++row) {
        const auto& pair = m_result.stats[row];
        const QStringList cells{pair.opener + ' ' + pair.closer, QString("%1 / %2").arg(pair.openCount).arg(pair.closeCount),
                                pair.balance == 0 ? tr("Balanced") : pair.balance > 0 ? tr("Missing %1 closers").arg(pair.balance)
                                                                                      : tr("Extra closers: %1").arg(-pair.balance)};
        for (int column = 0; column < cells.size(); ++column) m_pairs->setItem(row, column, new QTableWidgetItem(cells[column]));
    }
    colorIssues();
}

void DelimiterPage::showSummary()
{
    if (m_editor->toPlainText().trimmed().isEmpty()) m_frame->setStatus(tr("Enter or paste text to check."));
    else if (m_result.isBalanced) m_frame->setStatus(tr("All delimiters are balanced."), ui::Tone::Success);
    else m_frame->setStatus(tr("Issues found: %1. Select an issue to jump to it.").arg(m_result.issues.size()), ui::Tone::Danger);
}

void DelimiterPage::colorIssues()
{
    const auto palette = ui::activePalette();
    auto highlight = palette.danger;
    highlight.setAlpha(palette.surfaceBg.lightness() < 128 ? 76 : 48);
    QList<QTextEdit::ExtraSelection> selections;
    for (const auto& issue : m_result.issues) {
        QTextEdit::ExtraSelection selection;
        selection.cursor = m_editor->textCursor();
        selection.cursor.setPosition(issue.position);
        selection.cursor.setPosition(issue.position + 1, QTextCursor::KeepAnchor);
        selection.format.setBackground(highlight);
        selections << selection;
    }
    m_editor->setExtraSelections(selections);
    for (int row = 0; row < m_issues->rowCount(); ++row) m_issues->item(row, 2)->setForeground(palette.danger);
    for (int row = 0; row < m_pairs->rowCount(); ++row)
        if (m_result.stats[row].balance != 0) m_pairs->item(row, 2)->setForeground(palette.warning);
}

void DelimiterPage::goToIssue()
{
    const int row = m_issues->currentRow();
    if (row < 0 || row >= m_result.issues.size() || m_issues->selectedItems().isEmpty()) return;
    auto cursor = m_editor->textCursor();
    cursor.setPosition(m_result.issues[row].position);
    cursor.setPosition(m_result.issues[row].position + 1, QTextCursor::KeepAnchor);
    m_editor->setTextCursor(cursor);
    m_editor->centerCursor();
    m_editor->setFocus();
}

QString DelimiterPage::sample(const int index)
{
    if (index == 0)
        return tr("{\n"
                  "    \"service\": \"toolbox\",\n"
                  "    \"active\": true,\n"
                  "    \"items\": [\n"
                  "        {\"id\": 1, \"name\": \"regex\"},\n"
                  "        {\"id\": 2, \"name\": \"case\"\n"
                  "    ]\n"
                  "    // Note: missing closing brace '}' at the end");
    if (index == 1)
        return tr("void calculate(int x, int y) {\n"
                  "    int result = (x + y * [10 - 2);\n"
                  "    // Note: the line above has mismatched and unclosed brackets!\n"
                  "    return result;\n"
                  "}");
    return tr("【System Notice】\n"
              "Welcome to Mojibox! This release adds 《File Tree Generator》 and “Regex Assistant.\n"
              "Notice the opening double quote in this sentence is not closed.");
}

void DelimiterPage::retranslate()
{
    m_frame->setTitle(tr("Delimiter Checker"), tr("Finds brackets and quotes without a partner in text or code while you type. Choose which kinds to check under More options."));
    m_textPane.title->setText(tr("Text or code"));
    m_editor->setPlaceholderText(tr("Enter or paste text to check."));
    m_examples->setText(tr("Examples"));
    m_exampleActions[0]->setText("JSON");
    m_exampleActions[1]->setText("C++");
    m_exampleActions[2]->setText(tr("Chinese text"));
    m_copy->setText(tr("Copy"));
    m_clear->setText(tr("Clear"));
    m_brackets->setText(tr("Brackets () [] {}"));
    m_quotes->setText(tr("Quotes"));
    m_chinese->setText(tr("Chinese punctuation"));
    m_angles->setText(tr("Angle brackets <>"));
    m_escaped->setText(tr("Ignore escaped characters"));
    m_resultPane.title->setText(tr("Result"));
    m_view->setText(0, tr("Issues"));
    m_view->setText(1, tr("Pair counts"));
    m_issues->setHorizontalHeaderLabels({tr("#"), tr("Location"), tr("Type"), tr("Character"), tr("Suggestion")});
    m_pairs->setHorizontalHeaderLabels({tr("Pair"), tr("Open / close"), tr("Status")});
    ui::setButtonText(m_complete, tr("Complete pairs"));
    analyze();
}

} // namespace delimiter_tool
