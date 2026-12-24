#include "CasePage.h"
#include "CaseConverter.h"

#include <ElaPlainTextEdit.h>
#include <QClipboard>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QResizeEvent>
#include <QTimer>
#include <QVBoxLayout>

namespace case_converter {

CasePage::CasePage(QWidget* parent) : ToolPage(parent)
{
    setObjectName("casePage");
    m_frame = new ui::ToolFrame(this);

    m_inputPane = ui::makePane(m_frame->content());
    m_input = new ElaPlainTextEdit(m_inputPane.widget);
    m_input->setObjectName("caseInputText");
    m_input->setFont(ui::monoFont(ui::kBodySize));
    m_input->setMinimumHeight(96);
    m_inputPane.body->addWidget(m_input, 1);
    m_change = ui::menuButton(m_inputPane.widget, "caseChangeInput");
    constexpr std::array changes{CaseMode::Uppercase, CaseMode::Lowercase, CaseMode::ToggleCase, CaseMode::TitleCase, CaseMode::SentenceCase};
    for (std::size_t i = 0; i < changes.size(); ++i)
        m_changeActions[i] = m_change->menu()->addAction({}, this, [this, mode = changes[i]] {
            m_input->setPlainText(CaseConverter::convert(m_input->toPlainText(), mode));
        });
    m_paste = ui::flatButton(m_inputPane.widget, "casePaste", ElaIconType::Paste);
    m_clear = ui::flatButton(m_inputPane.widget, "caseClear");
    for (auto* button : {m_change, m_paste, m_clear}) m_inputPane.header->addWidget(button);
    m_frame->body()->addWidget(m_inputPane.widget, 2);

    m_grid = new QGridLayout;
    m_grid->setObjectName("casePreviewGrid");
    m_grid->setHorizontalSpacing(12);
    m_grid->setVerticalSpacing(4);
    addPreview(CaseMode::Uppercase, QT_TR_NOOP("Uppercase"));
    addPreview(CaseMode::Lowercase, QT_TR_NOOP("Lowercase"));
    addPreview(CaseMode::ToggleCase, QT_TR_NOOP("Toggle case"));
    addPreview(CaseMode::TitleCase, QT_TR_NOOP("Title case"));
    addPreview(CaseMode::SentenceCase, QT_TR_NOOP("Sentence case"));
    addPreview(CaseMode::ConstantCase, QT_TR_NOOP("CONSTANT_CASE"));
    addPreview(CaseMode::CamelCase, QT_TR_NOOP("camelCase"));
    addPreview(CaseMode::PascalCase, QT_TR_NOOP("PascalCase"));
    addPreview(CaseMode::SnakeCase, QT_TR_NOOP("snake_case"));
    addPreview(CaseMode::KebabCase, QT_TR_NOOP("kebab-case"));
    addPreview(CaseMode::DotCase, QT_TR_NOOP("dot.case"));
    arrangePreviews(width());
    m_frame->body()->addLayout(m_grid, 5);

    m_delay = new QTimer(this);
    m_delay->setSingleShot(true);
    m_delay->setInterval(80);
    connect(m_delay, &QTimer::timeout, this, &CasePage::update);
    connect(m_input, &ElaPlainTextEdit::textChanged, this, [this] {
        // Typing waits for a short pause, everything else shows at once.
        if (m_input->hasFocus()) m_delay->start();
        else update();
    });
    connect(m_paste, &QPushButton::clicked, this, [this] {
        if (const auto text = QGuiApplication::clipboard()->text(); !text.isEmpty()) m_input->setPlainText(text);
    });
    connect(m_clear, &QPushButton::clicked, m_input, &ElaPlainTextEdit::clear);
    retranslate();
}

void CasePage::addPreview(const CaseMode mode, const char* name)
{
    Preview preview{mode, name, ui::makePane(m_frame->content()), nullptr, nullptr};
    preview.edit = new ElaPlainTextEdit(preview.pane.widget);
    preview.edit->setObjectName(QStringLiteral("casePreview%1").arg(m_previews.size()));
    preview.edit->setReadOnly(true);
    preview.edit->setFont(ui::monoFont(ui::kBodySize));
    preview.edit->setMinimumHeight(48);
    preview.edit->setTabChangesFocus(true);
    preview.pane.body->addWidget(preview.edit, 1);
    preview.copy = ui::flatButton(preview.pane.widget, "caseCopy", ElaIconType::Copy);
    preview.pane.header->addWidget(preview.copy);
    connect(preview.copy, &QPushButton::clicked, this, [this, edit = preview.edit] {
        if (m_delay->isActive()) update();
        m_frame->copy(edit->toPlainText());
    });
    m_previews.push_back(preview);
}

void CasePage::resizeEvent(QResizeEvent* event)
{
    ToolPage::resizeEvent(event);
    arrangePreviews(event->size().width());
}

void CasePage::arrangePreviews(const int width)
{
    const int columns = width >= 700 ? 3 : width >= 580 ? 2 : 1;
    if (m_columns == columns) return;
    for (int column = 0; column < m_columns; ++column) m_grid->setColumnStretch(column, 0);
    m_columns = columns;
    for (int i = 0; i < static_cast<int>(m_previews.size()); ++i) {
        m_grid->removeWidget(m_previews[i].pane.widget);
        m_grid->addWidget(m_previews[i].pane.widget, i / columns, i % columns);
    }
    for (int column = 0; column < columns; ++column) m_grid->setColumnStretch(column, 1);
}

void CasePage::update()
{
    m_delay->stop();
    const auto text = m_input->toPlainText();
    for (auto& preview : m_previews) {
        const auto result = text.isEmpty() ? QString() : CaseConverter::convert(text, preview.mode);
        preview.edit->setPlainText(result);
        preview.copy->setVisible(!result.isEmpty());
    }
    m_change->setVisible(!text.isEmpty());
    m_clear->setVisible(!text.isEmpty());

    const auto stats = CaseConverter::analyze(text);
    m_frame->setStatus(text.isEmpty() ? QString()
        : tr("Characters %1 · Without spaces %2 · Words %3 · Upper %4 · Lower %5 · Digits %6 · Lines %7")
              .arg(stats.charCount).arg(stats.charWithoutSpaces).arg(stats.wordCount).arg(stats.uppercaseCount)
              .arg(stats.lowercaseCount).arg(stats.digitCount).arg(stats.lineCount));
}

void CasePage::retranslate()
{
    m_frame->setTitle(tr("Case Converter"), tr("Shows the text in every letter case and code naming style while you type. Copy the one you need, or change the input itself."));
    m_inputPane.title->setText(tr("Input"));
    m_input->setPlaceholderText(tr("Type or paste text, e.g. Hello World"));
    m_change->setText(tr("Change input"));
    m_paste->setText(tr("Paste"));
    m_clear->setText(tr("Clear"));
    for (std::size_t i = 0; i < m_changeActions.size(); ++i) m_changeActions[i]->setText(tr(m_previews[i].name));
    for (const auto& preview : m_previews) {
        const auto name = tr(preview.name);
        preview.pane.title->setText(name);
        preview.edit->setAccessibleName(name);
        preview.copy->setToolTip(tr("Copy %1").arg(name));
        preview.copy->setAccessibleName(tr("Copy %1").arg(name));
    }
    update();
}

} // namespace case_converter
