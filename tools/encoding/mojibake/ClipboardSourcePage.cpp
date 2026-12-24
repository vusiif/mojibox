#include "ClipboardSourcePage.h"
#include "DiagnosticReportWidget.h"
#include "ToolFrame.h"
#include <ElaPushButton.h>
#include <ElaPlainTextEdit.h>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include <QEvent>
#include <QtConcurrentRun>
using namespace mojibake;
namespace {
constexpr qsizetype PreviewLimit = 32768;
QString preview(const QString& text) {
    auto size = std::min(text.size(), PreviewLimit);
    if (size < text.size() && size && text[size - 1].isHighSurrogate()) --size;
    return text.left(size);
}
}
ClipboardSourcePage::ClipboardSourcePage(QWidget* parent) : QWidget(parent) {
    m_frame = new ui::ToolFrame(this);
    m_frame->hideTitle();
    auto* content = m_frame->content();
    m_zone = new QFrame(content); m_zone->setProperty("tbDropZone", true); m_zone->setMinimumHeight(140);
    m_zoneText = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_zone); m_zoneText->setAlignment(Qt::AlignCenter);
    (new QVBoxLayout(m_zone))->addWidget(m_zoneText);
    m_frame->body()->addWidget(m_zone, 1);
    const auto edit = [](QWidget* host, const char* name, const int height) {
        auto* widget = new ElaPlainTextEdit(host); widget->setObjectName(name); widget->setReadOnly(true); widget->setMinimumHeight(height); return widget;
    };
    // Each heading is the button that chooses the text below it.
    m_previews = new QWidget(content);
    auto* columns = new QVBoxLayout(m_previews); columns->setContentsMargins(0, 0, 0, 0);
    const auto preview = [this, &edit](const char* choice, const char* text, QPushButton*& button, ElaPlainTextEdit*& view) {
        auto pane = ui::makePane(m_previews);
        pane.title->hide();
        button = ui::flatButton(pane.widget, choice, ElaIconType::None, ui::FlatKind::Outline);
        button->setCheckable(true); button->setProperty("tbToggle", true);
        pane.header->insertWidget(0, button);
        view = edit(pane.widget, text, 120);
        pane.body->addWidget(view, 1);
        return pane.widget;
    };
    auto* plain = preview("clipboardPlain", "clipboardPlainPreview", m_plain, m_plainPreview);
    auto* html = preview("clipboardHtml", "clipboardHtmlPreview", m_html, m_htmlPreview);
    m_frame->addSplit(columns, {{plain, 1}, {html, 1}});
    m_frame->body()->addWidget(m_previews, 1);
    m_notes = new ui::MoreOptions(content);
    auto* notes = ui::makeRows(m_notes->box()); notes->setContentsMargins(0, 0, 0, 0); notes->setSpacing(8);
    m_details = edit(m_notes->box(), "clipboardDetails", 120);
    m_formats = edit(m_notes->box(), "clipboardFormats", 80);
    m_report = new DiagnosticReportWidget(m_notes->box()); m_report->setObjectName("clipboardDiagnosticReport");
    // Text boxes have no preferred height. Without a stretch factor they get equal shares, however small.
    notes->addWidget(m_details, 3); notes->addWidget(m_formats, 2); notes->addWidget(m_report);
    m_frame->body()->addWidget(m_notes);
    m_frame->status()->setObjectName("clipboardStatus"); m_frame->status()->setTextFormat(Qt::PlainText);
    m_clear = ui::flatButton(this, "clipboardClear", ElaIconType::None, ui::FlatKind::Outline);
    m_frame->addFooterButton(m_clear);
    m_read = new ElaPushButton(this); m_read->setObjectName("clipboardRead");
    m_use = new ElaPushButton(this); m_use->setObjectName("clipboardUse");
    for (auto* button : {m_read, m_use}) { ui::primaryButton(button); m_frame->addFooterButton(button); }
    connect(m_read, &ElaPushButton::clicked, this, [this] {
        if (const auto* mime = QApplication::clipboard()->mimeData(QClipboard::Clipboard)) inspect(*mime);
        else { const QMimeData empty; inspect(empty); }
    });
    connect(m_plain, &QPushButton::clicked, this, [this] { m_selected = 0; refresh(); });
    connect(m_html, &QPushButton::clicked, this, [this] { m_selected = 1; refresh(); });
    connect(m_clear, &QPushButton::clicked, this, [this] { m_snapshot = {}; m_readOnce = false; m_selected = -1; refresh(); });
    connect(m_use, &ElaPushButton::clicked, this, [this] {
        if (m_extracting) return;
        if (m_selected == 0 && m_snapshot.plainUsable()) emit textChosen(m_snapshot.capture.plain);
        else if (m_selected == 1 && m_snapshot.htmlUsable()) emit textChosen(m_snapshot.htmlText);
    });
    connect(&m_worker, &QFutureWatcher<ClipboardTexts>::finished, this, [this] {
        m_extracting = false;
        m_snapshot = m_worker.result(); m_selected = m_snapshot.plainUsable() ? 0 : m_snapshot.htmlUsable() ? 1 : -1; refresh();
    });
    retranslate();
}
ClipboardSourcePage::~ClipboardSourcePage() {
    m_worker.disconnect(this);
    if (m_worker.isRunning()) m_worker.waitForFinished();
}
void ClipboardSourcePage::inspect(const QMimeData& mime) {
    if (m_extracting) return;
    m_extracting = true; m_readOnce = true; m_snapshot = {}; m_selected = -1;
    auto capture = ClipboardSource::capture(mime);
    m_worker.setFuture(QtConcurrent::run([capture = std::move(capture)]() mutable { return ClipboardSource::extract(std::move(capture)); }));
    refresh();
}
void ClipboardSourcePage::refresh() {
    const bool busy = m_extracting; const auto& capture = m_snapshot.capture;
    const auto report = busy || !m_readOnce ? DiagnosticReport{} : DiagnosticReport::clipboard(m_snapshot, m_selected);
    m_report->setReport(report);
    m_read->setEnabled(!busy); m_clear->setEnabled(!busy && m_readOnce);
    m_plain->setEnabled(!busy && m_snapshot.plainUsable()); m_html->setEnabled(!busy && m_snapshot.htmlUsable());
    m_plain->setChecked(m_selected == 0); m_html->setChecked(m_selected == 1); m_use->setEnabled(!busy && m_selected >= 0);
    // One main button: read, then use what was chosen.
    const bool usable = !busy && m_selected >= 0;
    ui::setVisibleInPage(usable ? static_cast<QWidget*>(m_zone) : m_previews, false);
    ui::setVisibleInPage(usable ? m_previews : static_cast<QWidget*>(m_zone), true);
    m_notes->setVisible(m_readOnce && !busy);
    if (m_readOnce && !busy && !usable) m_notes->setExpanded(true);  // it says why nothing can be used
    m_clear->setVisible(m_readOnce && !busy); m_read->setVisible(!usable); m_use->setVisible(usable);
    QString status;
    if (busy) status = tr("Extracting clipboard text locally…");
    else if (!m_readOnce) status = tr("Read the clipboard explicitly. It is not monitored automatically.");
    else if (m_selected < 0) status = tr("No usable text representation. Check the format and limit notes below.");
    else if (m_snapshot.plainUsable() && m_snapshot.htmlUsable() && capture.plain != m_snapshot.htmlText)
        status = tr("The two representations differ. Compare them; formatting differences can also explain this.");
    else status = tr("Select a representation, then use it in the text analysis page.");
    m_frame->setStatus(status);
    m_formats->setPlainText(capture.formats.isEmpty() ? tr("No advertised formats in this snapshot.") : tr("Advertised formats (not all are decoded):") + '\n' + capture.formats.join('\n'));
    m_plainPreview->setPlainText(preview(capture.plain)); m_htmlPreview->setPlainText(preview(m_snapshot.htmlText));
    QStringList details;
    if (m_readOnce && !busy) {
        const auto metrics = report.data.value("metrics").toObject();
        auto describe = [&details](const QString& label, const QString& text, const int anomalies, const int replacements, const bool present, const bool oversized, const bool invalid) {
            if (!present) details << tr("%1: not provided.").arg(label);
            else if (oversized) details << tr("%1: exceeds the 1 MiB limit; not loaded.").arg(label);
            else if (invalid) details << tr("%1: invalid Unicode; not loaded.").arg(label);
            else details << tr("%1: %2 UTF-16 units, %3 anomalies, %4 replacement characters.").arg(label).arg(text.size()).arg(anomalies).arg(replacements);
        };
        describe(tr("Plain text"), capture.plain, metrics.value("plain_anomalies").toInt(), metrics.value("plain_replacement_characters").toInt(), capture.hasPlain, capture.plainTooLarge, capture.plainInvalid);
        describe(tr("HTML-extracted text"), m_snapshot.htmlText, metrics.value("html_anomalies").toInt(), metrics.value("html_replacement_characters").toInt(), capture.hasHtml, capture.htmlTooLarge || m_snapshot.htmlTextTooLarge, capture.htmlInvalid || m_snapshot.htmlTextInvalid);
        if (m_snapshot.plainUsable() && m_snapshot.htmlUsable() && capture.plain == m_snapshot.htmlText) details << tr("Both representations contain identical Unicode text.");
        if (capture.hasRtf) details << tr("RTF is advertised but is not parsed in this stage.");
        if (capture.plain.contains(QChar(0xfffd)) || m_snapshot.htmlText.contains(QChar(0xfffd))) details << tr("Possible information loss. A replacement character does not identify the missing original bytes.");
        if (m_snapshot.htmlText.contains(QChar::ObjectReplacementCharacter)) details << tr("HTML contains non-text objects. Their placeholders are retained; images are not loaded.");
        if (capture.plain.size() > PreviewLimit || m_snapshot.htmlText.size() > PreviewLimit) details << tr("Previews show at most 32,768 UTF-16 units. Using a representation transfers its complete text.");
    }
    details << tr("Clipboard text is decoded Unicode, not proven original file bytes. HTML may offer different text but does not prove the original meaning.");
    details << tr("HTML is extracted as text without loading external resources. Unknown formats are not read. AI is only called separately from the text analysis page.");
    m_details->setPlainText(details.join('\n'));
}
void ClipboardSourcePage::retranslate() {
    m_zoneText->setText(tr("Compare the plain and the HTML version of what you copied, and use the one that is not garbled. Nothing is uploaded, and your current input stays until you choose."));
    m_notes->setTitle(tr("Formats and details"));
    ui::setButtonText(m_read, tr("Read clipboard")); m_clear->setText(tr("Clear snapshot")); m_plain->setText(tr("Plain text")); m_html->setText(tr("HTML-extracted text")); ui::setButtonText(m_use, tr("Use selected text")); refresh();
}
void ClipboardSourcePage::changeEvent(QEvent* event) { QWidget::changeEvent(event); if (event->type() == QEvent::LanguageChange) retranslate(); }
