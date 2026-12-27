#include "RegexPage.h"
#include "RegexEngine.h"
#include "WrapLayout.h"

#include <ElaCheckBox.h>
#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <ElaSpinBox.h>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTextCursor>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>

namespace regex_tool {

namespace {
// More rows or highlights than this would make typing slow.
constexpr qsizetype kShownMatches = 500;

QTableWidget* makeTable(QWidget* parent, const char* name, const int columns, const std::initializer_list<int> stretched, const int height)
{
    auto* table = new QTableWidget(0, columns, parent);
    table->setObjectName(name);
    ui::styleTableWidget(table);
    for (int column = 0; column < columns; ++column)
        table->horizontalHeader()->setSectionResizeMode(column, std::ranges::find(stretched, column) != stretched.end()
                                                                    ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setMinimumHeight(height);
    return table;
}

ElaLineEdit* monoEdit(QWidget* parent, const char* name)
{
    auto* edit = new ElaLineEdit(parent);
    edit->setObjectName(name);
    edit->setFont(ui::monoFont(ui::kBodySize));
    return edit;
}

// The two ends of a range push each other along.
void linkRange(ElaSpinBox* least, ElaSpinBox* most)
{
    QObject::connect(least, &ElaSpinBox::valueChanged, most, [most](const int value) { if (most->value() < value) most->setValue(value); });
    QObject::connect(most, &ElaSpinBox::valueChanged, least, [least](const int value) { if (least->value() > value) least->setValue(value); });
}

void setItems(ElaComboBox* combo, const QStringList& names)
{
    const QSignalBlocker blocker(combo);
    for (int i = 0; i < names.size(); ++i) {
        if (i < combo->count()) combo->setItemText(i, names[i]);
        else combo->addItem(names[i]);
    }
}
}

RegexPage::RegexPage(QWidget* parent) : ToolPage(parent)
{
    setObjectName("regexPage");
    m_frame = new ui::ToolFrame(this);
    m_main = new ElaPushButton(this);
    m_main->setObjectName("regexMain");
    ui::primaryButton(m_main);
    setupTest();
    setupBuild();
    setupTemplates();
    setupExplain();
    m_frame->addFooterButton(m_main);
    connect(m_main, &ElaPushButton::clicked, this, &RegexPage::runMain);

    m_delay.setSingleShot(true);
    m_delay.setInterval(120);
    connect(&m_delay, &QTimer::timeout, this, &RegexPage::test);
    connect(&m_worker, &QFutureWatcher<Run>::finished, this, [this] {
        const auto run = m_worker.result();
        if (run.revision != m_revision) return;
        m_result = run.result;
        showMatches();
    });
    ui::onThemeChanged(this, [this] { highlightMatches(); });

    m_pattern->setText("\\b(?<area>\\d{3,4})-(?<num>\\d{7,8})\\b");
    m_text->setPlainText("Office Beijing: 010-88888888\nService line: 021-12345678\nMobile (should not match): 13800138000");
    m_replacement->setText("[$1] $2");
    m_frame->onModeChanged = [this](const int mode) {
        if (mode == Explain && m_explained->text().isEmpty()) m_explained->setText(m_pattern->text());
        showStatus();
        refreshMain();
    };
    retranslate();
    test();
}

RegexPage::~RegexPage()
{
    m_delay.stop();
    m_generation->store(++m_revision, std::memory_order_relaxed);
    m_worker.disconnect(this);
    m_worker.waitForFinished();
}

void RegexPage::setupTest()
{
    auto* body = m_frame->addMode("regexTest");
    auto* content = m_frame->content();
    m_patternLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, content);
    m_patternLabel->setWordWrap(false);
    m_pattern = monoEdit(content, "regexPattern");
    m_patternLabel->setBuddy(m_pattern);
    auto* patternRow = new QHBoxLayout;
    patternRow->setSpacing(8);
    patternRow->addWidget(m_patternLabel);
    patternRow->addWidget(m_pattern, 1);
    body->addLayout(patternRow);
    auto* flags = new ui::WrapLayout(16, 4);
    const auto flag = [this, content, flags](const char* name) {
        auto* box = new ElaCheckBox(content);
        box->setObjectName(name);
        flags->addWidget(box);
        connect(box, &ElaCheckBox::toggled, &m_delay, qOverload<>(&QTimer::start));
        return box;
    };
    m_ignoreCase = flag("regexIgnoreCase");
    m_multiline = flag("regexMultiline");
    m_dotAll = flag("regexDotAll");
    body->addLayout(flags);

    m_textPane = ui::makePane(content);
    m_text = new ElaPlainTextEdit(m_textPane.widget);
    m_text->setObjectName("regexText");
    m_text->setFont(ui::monoFont(ui::kBodySize));
    m_text->setMinimumHeight(100);
    m_textPane.body->addWidget(m_text, 1);
    m_clear = ui::flatButton(m_textPane.widget, "regexClear");
    m_textPane.header->addWidget(m_clear);

    m_replacePane = ui::makePane(content);
    m_replacement = monoEdit(m_replacePane.widget, "regexReplacement");
    m_replaced = new ElaPlainTextEdit(m_replacePane.widget);
    m_replaced->setObjectName("regexReplaced");
    m_replaced->setReadOnly(true);
    m_replaced->setFont(ui::monoFont(ui::kBodySize));
    m_replaced->setMinimumHeight(60);
    m_replacePane.body->addWidget(m_replacement);
    m_replacePane.body->addWidget(m_replaced, 1);
    m_copyReplaced = ui::flatButton(m_replacePane.widget, "regexCopyReplaced", ElaIconType::Copy);
    m_replacePane.header->addWidget(m_copyReplaced);
    m_frame->addSplit(body, {{m_textPane.widget, 1}, {m_replacePane.widget, 1}});

    m_matchPane = ui::makePane(content);
    m_copyMatches = ui::flatButton(m_matchPane.widget, "regexCopyMatches", ElaIconType::Copy);
    m_matchPane.header->addWidget(m_copyMatches);
    m_matches = makeTable(m_matchPane.widget, "regexMatches", 4, {2, 3}, 130);
    m_matchPane.body->addWidget(m_matches, 1);
    body->addWidget(m_matchPane.widget, 1);

    connect(m_pattern, &ElaLineEdit::textChanged, &m_delay, qOverload<>(&QTimer::start));
    connect(m_pattern, &ElaLineEdit::textChanged, this, &RegexPage::refreshMain);
    connect(m_text, &ElaPlainTextEdit::textChanged, &m_delay, qOverload<>(&QTimer::start));
    connect(m_replacement, &ElaLineEdit::textChanged, &m_delay, qOverload<>(&QTimer::start));
    connect(m_clear, &QPushButton::clicked, this, [this] {
        m_pattern->clear();
        m_text->clear();
        m_replacement->clear();
        test();
    });
    connect(m_copyReplaced, &QPushButton::clicked, this, [this] { m_frame->copy(m_replaced->toPlainText()); });
    connect(m_copyMatches, &QPushButton::clicked, this, [this] {
        QStringList values;
        for (const auto& match : m_result.matches) values << match.value;
        m_frame->copy(values.join('\n'));
    });
}

void RegexPage::setupBuild()
{
    auto* body = m_frame->addMode("regexBuild");
    m_partPane = ui::makePane(m_frame->content());
    auto* part = m_partPane.widget;
    const auto combo = [part](const char* name) {
        auto* box = new ElaComboBox(part);
        box->setObjectName(name);
        box->setMinimumContentsLength(10);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        return box;
    };
    m_contentLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, part);
    m_content = combo("regexContent");
    m_custom = monoEdit(part, "regexCustom");
    m_countLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, part);
    m_count = combo("regexCount");
    m_countRange = new QWidget(part);
    auto* range = new QHBoxLayout(m_countRange);
    range->setContentsMargins(0, 0, 0, 0);
    m_least = new ElaSpinBox(m_countRange);
    m_least->setRange(1, 100);
    m_rangeDash = ui::label("–", ui::kBodySize, ui::Tone::Secondary, m_countRange);
    m_most = new ElaSpinBox(m_countRange);
    m_most->setRange(1, 100);
    m_most->setValue(3);
    linkRange(m_least, m_most);
    range->addWidget(m_least);
    range->addWidget(m_rangeDash);
    range->addWidget(m_most);
    range->addStretch();
    m_custom->hide();
    m_countRange->hide();
    m_capture = new ElaCheckBox(part);
    m_capture->setObjectName("regexCapture");
    m_add = ui::flatButton(part, "regexAddBlock", ElaIconType::Plus, ui::FlatKind::Outline);
    auto* form = ui::makeForm();
    form->addRow(m_contentLabel, m_content);
    form->addRow(m_countLabel, m_count);
    m_partPane.body->addLayout(form);
    form->insertRow(1, m_custom);
    m_partPane.body->addWidget(m_countRange);
    m_partPane.body->addWidget(m_capture);
    m_partPane.body->addWidget(m_add, 0, Qt::AlignLeft);
    m_partPane.body->addStretch();
    connect(m_content, &ElaComboBox::currentIndexChanged, this, [this](const int index) {
        m_custom->setVisible(index == static_cast<int>(BlockType::CustomText));
    });
    connect(m_count, &ElaComboBox::currentIndexChanged, this, [this](const int index) {
        const bool several = index == static_cast<int>(QuantifierType::RangeCount);
        m_countRange->setVisible(several || index == static_cast<int>(QuantifierType::ExactCount));
        m_rangeDash->setVisible(several);
        m_most->setVisible(several);
    });
    connect(m_add, &QPushButton::clicked, this, &RegexPage::addBlock);
    connect(m_custom, &ElaLineEdit::returnPressed, this, &RegexPage::addBlock);

    m_blockPane = ui::makePane(m_frame->content());
    auto* blocks = m_blockPane.widget;
    constexpr std::array icons{ElaIconType::ArrowUp, ElaIconType::ArrowDown, ElaIconType::Trash, ElaIconType::None};
    constexpr std::array names{"regexBlockUp", "regexBlockDown", "regexBlockRemove", "regexBlocksClear"};
    for (std::size_t i = 0; i < icons.size(); ++i) {
        m_blockActions[i] = ui::flatButton(blocks, names[i], icons[i]);
        m_blockPane.header->addWidget(m_blockActions[i]);
    }
    connect(m_blockActions[0], &QPushButton::clicked, this, [this] { moveBlock(-1); });
    connect(m_blockActions[1], &QPushButton::clicked, this, [this] { moveBlock(1); });
    connect(m_blockActions[2], &QPushButton::clicked, this, [this] {
        const int row = m_blockList->currentRow();
        if (row < 0) return;
        m_blocks.removeAt(row);
        refreshBlocks(std::min(row, static_cast<int>(m_blocks.size()) - 1));
    });
    connect(m_blockActions[3], &QPushButton::clicked, this, [this] {
        m_blocks.clear();
        refreshBlocks();
    });
    m_blockList = makeTable(blocks, "regexBlocks", 3, {0, 2}, 130);
    m_blockList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_blockPane.body->addWidget(m_blockList, 1);
    auto* anchors = new ui::WrapLayout(16, 4);
    m_lineStart = new ElaCheckBox(blocks);
    m_lineEnd = new ElaCheckBox(blocks);
    anchors->addWidget(m_lineStart);
    anchors->addWidget(m_lineEnd);
    m_blockPane.body->addLayout(anchors);
    m_builtLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, blocks);
    m_built = monoEdit(blocks, "regexBuilt");
    m_built->setReadOnly(true);
    m_builtLabel->setBuddy(m_built);
    m_blockPane.body->addWidget(m_builtLabel);
    m_blockPane.body->addWidget(m_built);
    connect(m_lineStart, &ElaCheckBox::toggled, this, [this] { refreshBlocks(m_blockList->currentRow()); });
    connect(m_lineEnd, &ElaCheckBox::toggled, this, [this] { refreshBlocks(m_blockList->currentRow()); });
    connect(m_blockList, &QTableWidget::itemSelectionChanged, this, [this] {
        const int row = m_blockList->selectedItems().isEmpty() ? -1 : m_blockList->currentRow();
        m_blockActions[0]->setEnabled(row > 0);
        m_blockActions[1]->setEnabled(row >= 0 && row < m_blocks.size() - 1);
        m_blockActions[2]->setEnabled(row >= 0);
    });
    m_frame->addSplit(body, {{part, 1}, {blocks, 1}});
}

void RegexPage::setupTemplates()
{
    auto* body = m_frame->addMode("regexTemplates");
    const auto generator = [this](ui::Pane& pane, QPushButton*& use, QLabel*& pattern, const char* name) {
        pane = ui::makePane(m_frame->content());
        use = ui::flatButton(pane.widget, name, ElaIconType::ArrowRight);
        pane.header->addWidget(use);
        pattern = ui::valueLabel(pane.widget);
        pattern->setFont(ui::monoFont(ui::kBodySize));
        pattern->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    };
    generator(m_betweenPane, m_useBetween, m_betweenPattern, "regexUseBetween");
    auto* between = m_betweenPane.widget;
    m_left = monoEdit(between, "regexLeft");
    m_right = monoEdit(between, "regexRight");
    auto* sides = new QHBoxLayout;
    sides->setSpacing(8);
    sides->addWidget(m_left);
    sides->addWidget(m_right);
    m_include = new ElaCheckBox(between);
    m_greedy = new ElaCheckBox(between);
    auto* options = new ui::WrapLayout(16, 4);
    options->addWidget(m_include);
    options->addWidget(m_greedy);
    m_betweenPane.body->addLayout(sides);
    m_betweenPane.body->addLayout(options);
    m_betweenPane.body->addWidget(m_betweenPattern);
    m_betweenPane.body->addStretch();

    generator(m_numberPane, m_useNumber, m_numberPattern, "regexUseNumber");
    auto* number = m_numberPane.widget;
    m_prefix = monoEdit(number, "regexPrefix");
    m_suffix = monoEdit(number, "regexSuffix");
    auto* ends = new QHBoxLayout;
    ends->setSpacing(8);
    ends->addWidget(m_prefix);
    ends->addWidget(m_suffix);
    m_digitsLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, number);
    m_digitsLabel->setWordWrap(false);
    const auto digits = [number](const int value) {
        auto* box = new ElaSpinBox(number);
        box->setRange(1, 30);
        box->setValue(value);
        return box;
    };
    m_leastDigits = digits(4);
    m_mostDigits = digits(8);
    linkRange(m_leastDigits, m_mostDigits);
    auto* range = new QHBoxLayout;
    range->setSpacing(8);
    range->addWidget(m_digitsLabel);
    range->addWidget(m_leastDigits);
    range->addWidget(ui::label("–", ui::kBodySize, ui::Tone::Secondary, number));
    range->addWidget(m_mostDigits);
    range->addStretch();
    m_numberPane.body->addLayout(ends);
    m_numberPane.body->addLayout(range);
    m_numberPane.body->addWidget(m_numberPattern);
    m_numberPane.body->addStretch();
    m_frame->addSplit(body, {{between, 1}, {number, 1}}, 0);

    m_templatePane = ui::makePane(m_frame->content());
    m_templates = makeTable(m_templatePane.widget, "regexTemplateList", 4, {2, 3}, 200);
    m_templates->setSelectionMode(QAbstractItemView::SingleSelection);
    m_templatePane.body->addWidget(m_templates, 1);
    body->addWidget(m_templatePane.widget, 1);

    for (auto* edit : {m_left, m_right, m_prefix, m_suffix}) connect(edit, &ElaLineEdit::textChanged, this, &RegexPage::showGenerated);
    for (auto* box : {m_include, m_greedy}) connect(box, &ElaCheckBox::toggled, this, &RegexPage::showGenerated);
    for (auto* box : {m_leastDigits, m_mostDigits}) connect(box, &ElaSpinBox::valueChanged, this, &RegexPage::showGenerated);
    connect(m_useBetween, &QPushButton::clicked, this, [this] { useInTester(m_betweenPattern->text()); });
    connect(m_useNumber, &QPushButton::clicked, this, [this] { useInTester(m_numberPattern->text()); });
    connect(m_templates, &QTableWidget::itemSelectionChanged, this, &RegexPage::refreshMain);
    connect(m_templates, &QTableWidget::cellDoubleClicked, this, &RegexPage::runMain);
}

void RegexPage::setupExplain()
{
    auto* body = m_frame->addMode("regexExplain");
    m_explained = monoEdit(m_frame->content(), "regexExplained");
    m_fromTester = ui::flatButton(m_frame->content(), "regexFromTester");
    auto* row = new QHBoxLayout;
    row->setSpacing(4);
    row->addWidget(m_explained, 1);
    row->addWidget(m_fromTester);
    body->addLayout(row);
    m_explanation = makeTable(m_frame->content(), "regexExplanation", 2, {1}, 200);
    body->addWidget(m_explanation, 1);
    connect(m_explained, &ElaLineEdit::textChanged, this, &RegexPage::explain);
    connect(m_fromTester, &QPushButton::clicked, this, [this] { m_explained->setText(m_pattern->text()); });
}

void RegexPage::retranslate()
{
    m_frame->setTitle(tr("Regular Expression Assistant"), tr("Tests an expression and its replacement while you type. You can also build an expression from parts, start from a template, or have one explained in plain words."));
    m_frame->setModeText(Test, tr("Test"));
    m_frame->setModeText(Build, tr("Build"));
    m_frame->setModeText(Templates, tr("Templates"));
    m_frame->setModeText(Explain, tr("Explain"));

    m_patternLabel->setText(tr("Expression"));
    m_pattern->setPlaceholderText(tr("Enter regular expression (e.g. \\d+, [a-z]+)..."));
    m_ignoreCase->setText(tr("Case Insensitive (i)"));
    m_multiline->setText(tr("Multiline (m)"));
    m_dotAll->setText(tr("Dot Matches All (s)"));
    m_textPane.title->setText(tr("Test text"));
    m_text->setPlaceholderText(tr("Paste or enter test text here..."));
    m_clear->setText(tr("Clear"));
    m_replacePane.title->setText(tr("Replace with"));
    m_replacement->setPlaceholderText(tr("Replacement expression (e.g. $1, [redacted])..."));
    m_copyReplaced->setText(tr("Copy"));
    m_matchPane.title->setText(tr("Matches"));
    m_copyMatches->setText(tr("Copy All Matches"));
    m_matches->setHorizontalHeaderLabels({tr("#"), tr("Span"), tr("Matched Content"), tr("Capture Groups")});

    m_partPane.title->setText(tr("New part"));
    m_contentLabel->setText(tr("Content"));
    setItems(m_content, {tr("Digits (0-9, \\d)"), tr("Letters (a-zA-Z)"), tr("Chinese Characters (CJK)"), tr("Any Character (.)"),
                         tr("Whitespace (\\s)"), tr("Word Character (\\w)"), tr("Custom Text")});
    m_custom->setPlaceholderText(tr("Enter specific characters or words..."));
    m_countLabel->setText(tr("How often"));
    setItems(m_count, {tr("Exactly 1 time"), tr("At least 1 time (+)"), tr("0 or more times (*)"), tr("Optional (0 or 1 time, ?)"),
                       tr("Exact N times {n}"), tr("N to M times {n,m}")});
    m_capture->setText(tr("Capture as group ()"));
    m_add->setText(tr("Add part"));
    m_blockPane.title->setText(tr("Parts"));
    constexpr std::array actions{QT_TR_NOOP("Move Up"), QT_TR_NOOP("Move Down"), QT_TR_NOOP("Remove")};
    for (std::size_t i = 0; i < actions.size(); ++i) {
        m_blockActions[i]->setToolTip(tr(actions[i]));
        m_blockActions[i]->setAccessibleName(tr(actions[i]));
    }
    m_blockActions[3]->setText(tr("Clear"));
    m_blockList->setHorizontalHeaderLabels({tr("Content"), tr("How often"), tr("Pattern")});
    m_lineStart->setText(tr("Line Start (^)"));
    m_lineEnd->setText(tr("Line End ($)"));
    m_builtLabel->setText(tr("Expression"));
    refreshBlocks(m_blockList->currentRow());

    m_betweenPane.title->setText(tr("Text between two marks"));
    m_left->setPlaceholderText(tr("Left, e.g. ["));
    m_right->setPlaceholderText(tr("Right, e.g. ]"));
    m_include->setText(tr("Include the marks"));
    m_greedy->setText(tr("Up to the last mark"));
    m_numberPane.title->setText(tr("Number with prefix"));
    m_prefix->setPlaceholderText(tr("Prefix, e.g. ORD-"));
    m_suffix->setPlaceholderText(tr("Suffix (optional)"));
    m_digitsLabel->setText(tr("Digits"));
    for (auto* button : {m_useBetween, m_useNumber}) button->setText(tr("Use"));
    m_templatePane.title->setText(tr("Ready-made expressions"));
    m_templates->setHorizontalHeaderLabels({tr("Category"), tr("Name"), tr("Pattern"), tr("Description")});
    fillTemplates();
    showGenerated();

    m_explained->setPlaceholderText(tr("Input or paste a regular expression to explain..."));
    m_fromTester->setText(tr("Load from Tester"));
    m_explanation->setHorizontalHeaderLabels({tr("Part"), tr("Meaning")});
    explain();
    showStatus();
    refreshMain();
}

void RegexPage::test()
{
    m_delay.stop();
    const auto revision = ++m_revision;
    m_generation->store(revision, std::memory_order_relaxed);
    m_worker.setFuture(QtConcurrent::run([pattern = m_pattern->text(), text = m_text->toPlainText(), replacement = m_replacement->text(),
                                          ignoreCase = m_ignoreCase->isChecked(), multiline = m_multiline->isChecked(),
                                          dotAll = m_dotAll->isChecked(), revision, generation = m_generation] {
        Run run{revision, {}};
        if (generation->load(std::memory_order_relaxed) == revision && !pattern.isEmpty())
            run.result = RegexEngine::test(pattern, text, replacement, ignoreCase, multiline, dotAll);
        return run;
    }));
}

void RegexPage::showMatches()
{
    m_replaced->setPlainText(m_result.isValid ? m_result.replacedText : QString());
    const int rows = m_result.isValid ? static_cast<int>(std::min(m_result.matches.size(), kShownMatches)) : 0;
    m_matches->setUpdatesEnabled(false);
    m_matches->setRowCount(rows);
    for (int row = 0; row < rows; ++row) {
        const auto& match = m_result.matches[row];
        const QStringList cells{QString::number(match.index), QString("[%1, %2]").arg(match.start).arg(match.start + match.length),
                                match.value, match.groups.join(" | ")};
        for (int column = 0; column < cells.size(); ++column) m_matches->setItem(row, column, new QTableWidgetItem(cells[column]));
    }
    m_matches->setUpdatesEnabled(true);
    highlightMatches();
    m_copyMatches->setVisible(rows > 0);
    m_copyReplaced->setVisible(!m_replaced->toPlainText().isEmpty());
    m_clear->setVisible(!m_pattern->text().isEmpty() || !m_text->toPlainText().isEmpty());
    showStatus();
}

void RegexPage::highlightMatches()
{
    const auto palette = ui::activePalette();
    auto background = palette.primary;
    background.setAlpha(palette.surfaceBg.lightness() < 128 ? 80 : 52);
    QList<QTextEdit::ExtraSelection> selections;
    const auto length = m_text->document()->characterCount();
    for (qsizetype i = 0; m_result.isValid && i < std::min(m_result.matches.size(), kShownMatches); ++i) {
        const auto& match = m_result.matches[i];
        // The text may have changed since the matches were found.
        if (match.start + match.length >= length) break;
        QTextEdit::ExtraSelection selection;
        selection.cursor = m_text->textCursor();
        selection.cursor.setPosition(match.start);
        selection.cursor.setPosition(match.start + match.length, QTextCursor::KeepAnchor);
        selection.format.setBackground(background);
        selections << selection;
    }
    m_text->setExtraSelections(selections);
}

void RegexPage::showStatus()
{
    if (m_frame->currentMode() != Test || m_pattern->text().isEmpty()) m_frame->setStatus({});
    else if (!m_result.isValid) m_frame->setStatus(tr("Syntax error (offset %1): %2").arg(m_result.errorOffset).arg(m_result.errorString), ui::Tone::Danger);
    else if (m_result.truncated) m_frame->setStatus(tr("Stopped after %1 matches (showing first %2). The text after them was not searched or replaced.").arg(m_result.matchCount).arg(kShownMatches), ui::Tone::Danger);
    else if (m_result.matchCount > kShownMatches) m_frame->setStatus(tr("Total matches: %1 (showing first %2)").arg(m_result.matchCount).arg(kShownMatches));
    else m_frame->setStatus(tr("Total matches: %1").arg(m_result.matchCount));
}

void RegexPage::refreshMain()
{
    const int mode = m_frame->currentMode();
    const bool copies = mode == Test || mode == Explain;
    ui::setButtonText(m_main, copies ? tr("Copy Pattern") : tr("Use in Test"));
    m_main->setEnabled(mode == Test ? !m_pattern->text().isEmpty()
                       : mode == Build ? !m_built->text().isEmpty()
                       : mode == Templates ? !m_templates->selectedItems().isEmpty() : !m_explained->text().isEmpty());
}

void RegexPage::runMain()
{
    switch (m_frame->currentMode()) {
    case Test: m_frame->copy(m_pattern->text()); break;
    case Build: useInTester(m_built->text()); break;
    case Templates:
        if (const int row = m_templates->currentRow(); row >= 0) {
            m_text->setPlainText(m_templates->item(row, 0)->data(Qt::UserRole).toString());
            useInTester(m_templates->item(row, 2)->text());
        }
        break;
    default: m_frame->copy(m_explained->text()); break;
    }
}

void RegexPage::useInTester(const QString& pattern)
{
    if (pattern.isEmpty()) return;
    m_pattern->setText(pattern);
    test();
    m_frame->setCurrentMode(Test);
}

void RegexPage::addBlock()
{
    RegexBlock block{.type = static_cast<BlockType>(m_content->currentIndex()), .customText = {},
                     .quantifier = static_cast<QuantifierType>(m_count->currentIndex()),
                     .minCount = m_least->value(), .maxCount = m_most->value(), .isGroup = m_capture->isChecked()};
    if (block.type == BlockType::CustomText) {
        block.customText = m_custom->text();
        if (block.customText.isEmpty()) { m_custom->setFocus(); return; }
    }
    m_blocks << block;
    refreshBlocks(static_cast<int>(m_blocks.size()) - 1);
}

void RegexPage::moveBlock(const int step)
{
    const int row = m_blockList->currentRow();
    if (row < 0 || row + step < 0 || row + step >= m_blocks.size()) return;
    m_blocks.swapItemsAt(row, row + step);
    refreshBlocks(row + step);
}

void RegexPage::refreshBlocks(const int selected)
{
    const std::array contents{tr("Digits (0-9)"), tr("Letters (a-z, A-Z)"), tr("Chinese (CJK)"), tr("Any Character"), tr("Whitespace"), tr("Word Character")};
    m_blockList->clearSelection();
    m_blockList->setRowCount(static_cast<int>(m_blocks.size()));
    for (int row = 0; row < m_blocks.size(); ++row) {
        const auto& block = m_blocks[row];
        QString count;
        switch (block.quantifier) {
        case QuantifierType::Once: count = tr("1 time"); break;
        case QuantifierType::OneOrMore: count = tr("1+ times (+)"); break;
        case QuantifierType::ZeroOrMore: count = tr("0+ times (*)"); break;
        case QuantifierType::Optional: count = tr("Optional (?)"); break;
        case QuantifierType::ExactCount: count = tr("Exactly %1 times").arg(block.minCount); break;
        case QuantifierType::RangeCount: count = tr("%1 to %2 times").arg(block.minCount).arg(block.maxCount); break;
        }
        QString content = block.type == BlockType::CustomText ? tr("Text \"%1\"").arg(block.customText) : contents[static_cast<std::size_t>(block.type)];
        if (block.isGroup) content = tr("%1 (group)").arg(content);
        const QStringList cells{content, count, RegexEngine::buildFromBlocks({block})};
        for (int column = 0; column < cells.size(); ++column) m_blockList->setItem(row, column, new QTableWidgetItem(cells[column]));
    }
    m_blockList->selectRow(selected);
    for (auto* button : m_blockActions) button->setVisible(!m_blocks.isEmpty());
    m_built->setText(m_blocks.isEmpty() ? QString() : RegexEngine::buildFromBlocks(m_blocks, m_lineStart->isChecked(), m_lineEnd->isChecked()));
    refreshMain();
}

void RegexPage::fillTemplates()
{
    const auto templates = RegexEngine::getBuiltinTemplates();
    m_templates->setRowCount(static_cast<int>(templates.size()));
    for (int row = 0; row < templates.size(); ++row) {
        const auto& entry = templates[row];
        const QStringList cells{entry.category, entry.name, entry.pattern, entry.description};
        for (int column = 0; column < cells.size(); ++column) {
            auto* item = new QTableWidgetItem(cells[column]);
            item->setToolTip(ui::plainToolTip(cells[column]));
            m_templates->setItem(row, column, item);
        }
        m_templates->item(row, 0)->setData(Qt::UserRole, entry.example);
    }
}

void RegexPage::showGenerated()
{
    const auto left = m_left->text();
    const auto right = m_right->text();
    const bool marks = !left.isEmpty() && !right.isEmpty();
    m_betweenPattern->setText(marks ? RegexEngine::buildBetweenDelimiter(left, right, m_include->isChecked(), m_greedy->isChecked()) : QString());
    m_useBetween->setVisible(marks);
    m_numberPattern->setText(RegexEngine::buildPrefixNumberSuffix(m_prefix->text(), m_leastDigits->value(), m_mostDigits->value(), m_suffix->text()));
}

void RegexPage::explain()
{
    const auto items = m_explained->text().isEmpty() ? QList<RegexExplanationItem>() : RegexEngine::explain(m_explained->text());
    m_explanation->setRowCount(static_cast<int>(items.size()));
    for (int row = 0; row < items.size(); ++row) {
        auto* token = new QTableWidgetItem(items[row].token);
        token->setFont(ui::monoFont(ui::kBodySize, true));
        m_explanation->setItem(row, 0, token);
        m_explanation->setItem(row, 1, new QTableWidgetItem(items[row].explanation));
    }
    refreshMain();
}

} // namespace regex_tool
