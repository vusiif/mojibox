#include "MojibakePage.h"
#include "DialogButtons.h"
#include <QTimer>
#include <QScrollBar>
#include "MojibakeAnalyzer.h"
#include "LossyGbkRecovery.h"
#include "MojibakeAi.h"
#include "MojibakeAiPanel.h"
#include "RepairHistoryDialog.h"
#include "RepairKeeper.h"
#include "RecoveryWorkspace.h"
#include "TextFileRecoveryPage.h"
#include "BatchFileRecoveryPage.h"
#include "FilenameRecoveryPage.h"
#include "ZipArchiveRecoveryPage.h"
#include "ClipboardSourcePage.h"
#include "DiagnosticReportWidget.h"
#include "ElidedLabel.h"
#include "services/AppSettings.h"
#include <ElaPlainTextEdit.h>
#include "fun_progress/FunProgressBar.h"
#include <ElaPushButton.h>
#include <QApplication>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QLabel>
#include <QMimeData>
#include <QStackedWidget>
#include <QTextDocument>
#include <QVBoxLayout>
#include <QDialog>
#include <QDir>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QtConcurrentRun>
using namespace mojibake;
void MojibakePage::showReceivedOutput(QWidget* parent, MojibakeAi* ai) {
    if (!ai) return;
    QPointer<QDialog> dialog(new QDialog(parent));
    if (parent && parent->testAttribute(Qt::WA_DontShowOnScreen)) dialog->setAttribute(Qt::WA_DontShowOnScreen);
    dialog->setWindowTitle(tr("Received AI output")); dialog->resize(780, 520);
    auto* layout = new QVBoxLayout(dialog);
    auto* received = new ElaPlainTextEdit(dialog); received->setObjectName("aiReceivedText");
    received->setReadOnly(true); received->setPlainText(ai->receivedText()); layout->addWidget(received);
    layout->addLayout(dialogButtons(dialog, nullptr, tr("Close")));
    // Follow the reply while it arrives. A reader who scrolled up stays there,
    // and selected text is left alone until it is copied or deselected.
    connect(ai, &MojibakeAi::changed, received, [ai, received] {
        const auto text = ai->receivedText();
        if (text.isEmpty() || received->textCursor().hasSelection() || text == received->toPlainText()) return;
        auto* bar = received->verticalScrollBar();
        const int at = bar->value(); const bool atEnd = at >= bar->maximum() - 1;
        received->setPlainText(text);
        bar->setValue(atEnd ? bar->maximum() : at);
    });
    QTimer::singleShot(0, received, [received] { received->verticalScrollBar()->setValue(received->verticalScrollBar()->maximum()); });
    dialog->exec();
    delete dialog.data();
}
void MojibakePage::requestReadableContext(QWidget* parent, MojibakeAi* ai) {
    if (!ai || !ai->canReview()) return;
    const auto revision = ai->revision();
    QPointer<MojibakeAi> safeAi(ai);
    QDialog dialog(parent);
    if (parent && parent->testAttribute(Qt::WA_DontShowOnScreen)) dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.setWindowTitle(tr("Review with readable context"));
    dialog.resize(560, 430);
    auto* layout = new QVBoxLayout(&dialog);
    auto* hint = new QLabel(tr("Paste readable text from the same document. The context and damaged chunks will be sent to %1 for review.").arg(ai->target()), &dialog);
    hint->setTextFormat(Qt::PlainText);
    hint->setWordWrap(true); layout->addWidget(hint);
    auto* before = new ElaPlainTextEdit(&dialog); before->setObjectName("readableContextBefore");
    auto* after = new ElaPlainTextEdit(&dialog); after->setObjectName("readableContextAfter");
    auto* beforeLabel = new QLabel(tr("Text before the damaged section"), &dialog);
    beforeLabel->setTextFormat(Qt::PlainText);
    auto* afterLabel = new QLabel(tr("Text after the damaged section"), &dialog);
    afterLabel->setTextFormat(Qt::PlainText);
    beforeLabel->setBuddy(before); afterLabel->setBuddy(after);
    layout->addWidget(beforeLabel); layout->addWidget(before, 1);
    layout->addWidget(afterLabel); layout->addWidget(after, 1);
    auto* limit = new QLabel(tr("Fill either field. Each accepts up to %1 characters.").arg(MojibakeAi::ReadableContextCharacters), &dialog);
    limit->setTextFormat(Qt::PlainText);
    limit->setWordWrap(true); layout->addWidget(limit);
    auto* start = new ElaPushButton(tr("Start review"), &dialog); start->setObjectName("readableContextStart"); start->setEnabled(false);
    layout->addLayout(dialogButtons(&dialog, start, tr("Cancel")));
    const auto update = [before, after, start] {
        const auto front = before->toPlainText().trimmed(), back = after->toPlainText().trimmed();
        start->setEnabled((!front.isEmpty() || !back.isEmpty()) && front.size() <= MojibakeAi::ReadableContextCharacters &&
                          back.size() <= MojibakeAi::ReadableContextCharacters);
    };
    connect(before, &QPlainTextEdit::textChanged, &dialog, update);
    connect(after, &QPlainTextEdit::textChanged, &dialog, update);
    if (dialog.exec() == QDialog::Accepted && safeAi && safeAi->revision() == revision) safeAi->review(before->toPlainText(), after->toPlainText());
}
namespace {
bool lossy(const Candidate& c) { return !c.path.isEmpty() && c.path.last().lossy; }
}
WorkspaceCandidate MojibakePage::describe(const Candidate& c, const bool recommended) {
    WorkspaceCandidate w;
    w.text = c.text; w.evidence = c.evidence; w.score = c.score;
    if (c.path.isEmpty()) { w.title = tr("Original text"); w.subtitle = tr("No conversion"); }
    else if (lossy(c)) {
        w.title = tr("Rebuilt damaged GBK text");
        if (c.lossy) { w.evidence = LossyGbkRecovery::shownEvidence(*c.lossy); w.note = MojibakeAi::lostCountNote(*c.lossy); }
        w.subtitle = tr("%1 certain · %2 guessed · %3 lost").arg(w.evidence.count(static_cast<char>(CharEvidence::Exact)))
                         .arg(c.evidence.count(static_cast<char>(CharEvidence::Partial))).arg(c.evidence.count(static_cast<char>(CharEvidence::Unknown)));
    } else {
        QStringList steps;
        bool partial = false;
        // Each step encodes as A and decodes as B: the bytes were B, misread as A.
        for (const auto& step : c.path) {
            if (step.escape == EscapeKind::HtmlEntity) steps << tr("HTML entities");
            else if (step.escape == EscapeKind::JsonUnicode) steps << tr("JSON Unicode escapes");
            else steps << tr("%1 read as %2").arg(EncodingConverter::name(step.decodeAs), EncodingConverter::name(step.encodeAs));
            partial = partial || step.partial;
        }
        w.title = steps.join(" · ");
        w.subtitle = partial ? tr("Partly readable; lost bytes stay marked") : c.reversible ? tr("Exact inverse verified") : tr("Inverse not proven");
    }
    if (recommended) w.badge = tr("Recommended");
    else if (c.path.isEmpty()) { w.badge = tr("Original"); w.accentBadge = false; }
    return w;
}
QStringList MojibakePage::processLines(const Candidate& candidate, const int examined, const bool limited) {
    QStringList path;
    path << tr("Quality score: %1 / 100 (not a probability).").arg(candidate.score, 0, 'f', 1);
    if (lossy(candidate)) {
        const auto e = candidate.lossy ? LossyGbkRecovery::shownEvidence(*candidate.lossy) : candidate.evidence;
        path << tr("The original bytes were GBK. They were read as UTF-8, which replaced every invalid byte sequence with U+FFFD, so those bytes are missing from this text.");
        path << tr("Every byte that formed valid UTF-8 survived. The tool searched GBK byte sequences that reproduce the damaged text exactly and ranked them with a character frequency model (jieba dictionary).");
        path << tr("Certain characters: %1 (both bytes survived). Guessed: %2 (one byte survived; the model chose the other). Lost: %3 (no byte survived), shown as □.")
                    .arg(e.count(static_cast<char>(CharEvidence::Exact))).arg(e.count(static_cast<char>(CharEvidence::Partial))).arg(e.count(static_cast<char>(CharEvidence::Unknown)));
        if (const auto doubtful = e.count(LossyGbkRecovery::DoubtMark))
            path << tr("Possibly misread characters: %1. Both bytes survived, but the first may be the end of one character and the second the start of the next.").arg(doubtful);
        if (candidate.lossy && candidate.lossy->replacement == Utf8Replacement::MaximalSubpart)
            path << tr("The number of □ is an estimate: each U+FFFD hides one to three bytes, and a character has two. A run of □ may stand for one character more, rarely for one fewer.");
        if (candidate.lossy) path << (candidate.lossy->replacement == Utf8Replacement::PerByte
            ? tr("The damage matches a decoder that writes one U+FFFD per invalid byte (for example Qt or .NET).")
            : tr("The damage matches a decoder that writes one U+FFFD per invalid sequence (for example browsers, Java or Python)."));
        path << tr("AI refinement can fill lost characters from context; it is checked against the surviving bytes, but filled characters remain guesses.");
        return path;
    }
    path << tr("Ranking uses anomaly density (encoding errors and uncommon CJK characters), conversion count, a preference for UTF-8 decoding, and penalties for incomplete recovery.");
    if (candidate.path.isEmpty()) path << tr("Original text: no conversion applied.");
    for (int i = 0; i < candidate.path.size(); ++i) {
        const auto& step = candidate.path[i];
        if (step.escape == EscapeKind::HtmlEntity)
            path << tr("Step %1: unescape HTML character entities.").arg(i + 1);
        else if (step.escape == EscapeKind::JsonUnicode)
            path << tr("Step %1: unescape JSON Unicode sequences.").arg(i + 1);
        else
            path << tr("Step %1: encode as %2, then decode as %3.").arg(i + 1)
                .arg(EncodingConverter::name(step.encodeAs), EncodingConverter::name(step.decodeAs));
        if (step.segmented) path << tr("Only representable text segments were changed; other text was preserved.");
        if (step.partial) path << tr("Readable sections were recovered. Unknown byte regions are marked with U+FFFD; their original content and length cannot be determined.");
    }
    path << tr("Exact inverse verified: %1").arg(candidate.reversible ? tr("Yes") : tr("Not proven for the complete text"));
    path << tr("Detected anomaly count: %1").arg(candidate.anomalies);
    path << tr("Search depth: at most 2; examined %1 unique candidates.").arg(examined);
    if (limited) path << tr("The bounded search was pruned; other possibilities may exist.");
    path << tr("A reversible encoding path does not prove that the meaning is correct.");
    return path;
}
MojibakePage::MojibakePage(QWidget* parent, AppSettings* settings)
    : ToolPage(parent), m_ai(new MojibakeAi(settings, this)), m_analysisProgress(std::make_shared<std::atomic_int>(0)), m_settings(settings) {
    setObjectName("mojibakePage");
    m_history = new RepairHistory(settings ? QDir(settings->settingsDirectory()).filePath(QStringLiteral("repair-history")) : QString(), this);
    m_keeper = new RepairKeeper(m_ai, m_history, settings, {}, this);
    m_clipboardWriter = [](const QString& text) { auto* clipboard = QApplication::clipboard(); clipboard->setText(text); return clipboard->ownsClipboard(); };
    m_pages = new QStackedWidget(this); m_pages->setObjectName("mojibakeSources");
    m_frame = new ui::ToolFrame(this, m_pages);
    m_modes = new ui::Segmented(this); m_modes->setObjectName("toolModes");
    for (const auto* name : {"mojibakeTextMode", "mojibakeFileMode", "mojibakeBatchMode", "mojibakeNameMode", "mojibakeZipMode", "mojibakeClipboardMode"}) m_modes->add(name);
    m_modes->onChanged = [this](const int mode) { ui::crossFade(m_pages, [this, mode] { m_pages->setCurrentIndex(mode); }); };
    m_frame->setMode(m_modes);
    m_historyButton = ui::flatButton(this, "mojibakeHistory", ElaIconType::ClockRotateLeft);
    m_historyButton->setVisible(m_history->usable());
    m_frame->addAction(m_historyButton);
    connect(m_historyButton, &QPushButton::clicked, this, &MojibakePage::openHistory);

    m_pages->addWidget(makeTextPage());
    m_filePage = new TextFileRecoveryPage(m_pages, settings, m_history);
    connect(m_filePage, &TextFileRecoveryPage::sourceChanged, this, [this](const RepairRecord& record) {
        openRecord(record, tr("The file is gone or has changed since, so its damaged text was opened here instead."));
    });
    m_pages->addWidget(m_filePage);
    m_batchPage = new BatchFileRecoveryPage(m_pages);
    m_pages->addWidget(m_batchPage);
    m_namePage = new FilenameRecoveryPage(m_pages);
    m_pages->addWidget(m_namePage);
    m_zipPage = new ZipArchiveRecoveryPage(m_pages);
    m_pages->addWidget(m_zipPage);
    auto* clipboardPage = new ClipboardSourcePage(m_pages);
    m_pages->addWidget(clipboardPage);
    connect(clipboardPage, &ClipboardSourcePage::textChosen, this, [this](const QString& text) {
        m_input->setPlainText(text); invalidate(); selectMode(0);
        m_textFrame->setStatus(tr("Selected clipboard text loaded. Run local analysis before requesting AI."));
    });
    connect(m_ai, &MojibakeAi::changed, this, &MojibakePage::aiChanged);
    m_progressPoll.setInterval(150);
    connect(&m_progressPoll, &QTimer::timeout, this, [this] {
        const int value = m_analysisProgress->load();
        m_progress->setVisible(value > 0); m_progress->setValue(value);
    });
    connect(&m_watcher, &QFutureWatcher<Result>::finished, this, [this] {
        m_analyzing = false;
        m_progressPoll.stop(); m_progress->hide();
        m_analyze->setEnabled(true);
        if (m_stale || inputText() != m_submitted) { m_result = {}; showResult(); return; }
        m_result = m_watcher.result();
        m_workspace->select(0);
        showResult();
        if (const auto record = std::exchange(m_reopen, {}); record && !m_result.candidates.isEmpty()) m_keeper->restore(*record);
    });
    MojibakePage::retranslate();
}
QWidget* MojibakePage::makeTextPage() {
    auto* page = new QWidget(m_pages);
    m_textFrame = new ui::ToolFrame(page);
    m_textFrame->hideTitle();
    auto* content = m_textFrame->content();
    auto* body = m_textFrame->body();

    m_inputPane = ui::makePane(content);
    m_paste = ui::flatButton(m_inputPane.widget, "mojibakePaste", ElaIconType::Paste);
    m_clear = ui::flatButton(m_inputPane.widget, "mojibakeClear");
    m_inputPane.header->addWidget(m_paste); m_inputPane.header->addWidget(m_clear);
    m_input = new ElaPlainTextEdit(m_inputPane.widget); m_input->setObjectName("mojibakeInput");
    m_input->setMinimumHeight(110);
    m_input->viewport()->installEventFilter(this);
    m_inputPane.body->addWidget(m_input, 1);
    body->addWidget(m_inputPane.widget, 1);

    // What is left of the input once there are results.
    m_sourceLine = new QWidget(content); m_sourceLine->setObjectName("mojibakeSourceLine");
    m_sourceLabel = ui::label({}, ui::kSectionSize, ui::Tone::Primary, m_sourceLine); m_sourceLabel->setWordWrap(false);
    m_source = new ElidedLabel(m_sourceLine, Qt::ElideRight);
    m_edit = ui::flatButton(m_sourceLine, "mojibakeEdit", ElaIconType::Pen);
    auto* source = new QHBoxLayout(m_sourceLine); source->setContentsMargins(0, 0, 0, 0); source->setSpacing(8);
    source->addWidget(m_sourceLabel); source->addWidget(m_source, 1); source->addWidget(m_edit);
    body->addWidget(m_sourceLine);

    m_workspace = new RecoveryWorkspace("mojibake", "mojibakeOutput", content);
    m_foundSource = ui::flatButton(m_workspace, "mojibakeFoundSource");
    m_details = ui::flatButton(m_workspace, "mojibakeDetails"); m_details->setCheckable(true); m_details->setProperty("tbToggle", true);
    m_copySmall = ui::flatButton(m_workspace, "mojibakeCopySmall", ElaIconType::Copy);
    for (auto* button : {m_foundSource, m_details, m_copySmall}) m_workspace->actions()->addWidget(button);
    auto* details = new QWidget(m_workspace);
    auto* detailsLayout = ui::makeRows(details); detailsLayout->setContentsMargins(0, 0, 0, 0); detailsLayout->setSpacing(8);
    m_process = new ElaPlainTextEdit(details); m_process->setObjectName("mojibakeProcess"); m_process->setReadOnly(true); m_process->setMinimumHeight(90);
    m_report = new DiagnosticReportWidget(details); m_report->setObjectName("textDiagnosticReport");
    detailsLayout->addWidget(m_process, 1); detailsLayout->addWidget(m_report);
    m_workspace->setDetails(details);
    body->addWidget(m_workspace, 1);

    m_textFrame->status()->setObjectName("mojibakeStatus");
    m_aiPanel = new MojibakeAiPanel(QStringLiteral("mojibake"), m_textFrame, page, m_ai, m_settings, this);
    m_aiPanel->options()->placeButton(source, 2);
    body->insertWidget(body->indexOf(m_sourceLine) + 1, m_aiPanel->options());
    m_progress = new ui::FunProgressBar(page); m_progress->setObjectName("mojibakeProgress");
    m_progress->setRange(0, 1000); m_progress->setTextVisible(false); m_progress->hide();
    m_textFrame->addProgress(m_progress);
    m_cancel = ui::flatButton(page, "mojibakeCancel", ElaIconType::None, ui::FlatKind::Outline);
    m_textFrame->addFooterButton(m_cancel);
    const auto mainButton = [this, page](const char* name) {
        auto* button = new ElaPushButton(page); button->setObjectName(name);
        ui::primaryButton(button); m_textFrame->addFooterButton(button);
        return button;
    };
    m_analyze = mainButton("mojibakeAnalyze"); m_back = mainButton("mojibakeBack"); m_copy = mainButton("mojibakeCopy");

    connect(m_analyze, &ElaPushButton::clicked, this, &MojibakePage::analyze);
    connect(m_paste, &QPushButton::clicked, this, [this] { m_input->selectAll(); m_input->paste(); });
    connect(m_clear, &QPushButton::clicked, this, [this] { m_input->clear(); invalidate(); });
    connect(m_cancel, &QPushButton::clicked, this, [this] { if (m_cancellation) m_cancellation->store(true); });
    connect(m_edit, &QPushButton::clicked, this, [this] { m_editing = true; updateAiControls(); m_input->setFocus(); });
    connect(m_back, &ElaPushButton::clicked, this, [this] { m_editing = false; updateAiControls(); });
    connect(m_input, &ElaPlainTextEdit::textChanged, this, &MojibakePage::invalidate);
    connect(m_workspace, &RecoveryWorkspace::selectionChanged, this, [this] { m_copied = false; showSelection(); });
    connect(m_details, &QPushButton::toggled, m_workspace, &RecoveryWorkspace::showDetails);
    connect(m_copy, &ElaPushButton::clicked, this, &MojibakePage::copyResult);
    connect(m_copySmall, &QPushButton::clicked, this, &MojibakePage::copyResult);
    connect(m_foundSource, &QPushButton::clicked, this, &MojibakePage::requestFoundSource);
    connect(m_aiPanel, &MojibakeAiPanel::analyzeRequested, this, &MojibakePage::requestAi);
    return page;
}
MojibakePage::~MojibakePage() {
    delete m_filePage;  // it still writes to the history
    m_progressPoll.stop();
    if (m_cancellation) m_cancellation->store(true);
    static_cast<void>(m_watcher.disconnect(this));
    if (m_watcher.isRunning()) { m_watcher.cancel(); m_watcher.waitForFinished(); }
    static_cast<void>(m_ai->disconnect(this));
    m_ai->reset();
}
void MojibakePage::selectMode(const int index) { m_modes->setCurrent(index); }
QString MojibakePage::inputText() const {
    // QTextDocument::toPlainText normalizes NBSP to ASCII spaces, destroying
    // byte evidence in common UTF-8-as-Latin-1 mojibake such as "ä½ å¥½".
    return m_input->document()->toRawText().replace(QChar::ParagraphSeparator, '\n')
        .replace(QChar::LineSeparator, '\n');
}
QString MojibakePage::selectedText() const {
    const int index = m_workspace->selected();
    if (index == RecoveryWorkspace::AiSlot) return m_ai->text();
    if (index == RecoveryWorkspace::GuessSlot) return m_ai->guessText();
    if (index == RecoveryWorkspace::FoundSlot) return m_found ? m_found->match->recovery.text : QString();
    return index >= 0 && index < m_result.candidates.size() ? m_result.candidates[index].text : QString();
}
void MojibakePage::invalidate() {
    m_ai->reset();
    m_stale = true; m_copied = false;
    if (m_cancellation) m_cancellation->store(true);
    m_result = {}; m_found.reset(); m_editing = false; m_reopen.reset(); m_note.clear();
    m_details->setChecked(false);
    if (!m_analyzing) showResult();
    else {
        m_workspace->setCandidates({}, nullptr);
        m_process->clear();
        m_report->setReport({});
        arrange();
    }
}
void MojibakePage::analyze() {
    if (m_analyzing) return;
    m_submitted = inputText();
    invalidate();
    m_stale = false;
    if (m_submitted.isEmpty()) { m_textFrame->setStatus(tr("Enter text to analyze.")); return; }
    m_analyze->setEnabled(false);
    m_textFrame->setStatus(tr("Analyzing locally…"));
    m_cancellation = std::make_shared<std::atomic_bool>(false);
    m_analysisProgress = std::make_shared<std::atomic_int>(0);
    m_progressPoll.start();
    const auto text = m_submitted;
    const auto cancel = m_cancellation;
    const auto progress = m_analysisProgress;
    // No QWidget or page pointer is captured by the worker.
    m_analyzing = true;
    m_watcher.setFuture(QtConcurrent::run([text, cancel, progress] {
        return MojibakeAnalyzer::analyze(text, cancel, [progress](const double fraction) { progress->store(std::max(1, static_cast<int>(fraction * 1000))); });
    }));
    updateAiControls();
}
void MojibakePage::refreshCards() {
    QList<WorkspaceCandidate> cards;
    for (int i = 0; i < m_result.candidates.size(); ++i) cards << describe(m_result.candidates[i], i == 0 && m_result.likelyMojibake);
    const auto ai = m_aiPanel->card();
    const auto found = m_found ? FoundSourceDialog::card(*m_found) : WorkspaceCandidate{};
    const auto guess = m_aiPanel->guessCard();
    m_workspace->setCandidates(cards, m_ai->hasResult() ? &ai : nullptr, m_found ? &found : nullptr, m_ai->hasGuess() ? &guess : nullptr);
    m_guessRevision = m_ai->guessRevision();
    m_aiRevision = m_ai->revision(); m_aiDraftRevision = m_ai->draftRevision();
}
void MojibakePage::showResult() {
    refreshCards();
    QString status;
    if (m_analyzing) status = tr("Analyzing locally…");
    else if (m_result.tooLarge) status = tr("Input exceeds the 1 MiB limit. Analyze a smaller section.");
    else if (m_result.cancelled) status = tr("Analysis cancelled.");
    else if (m_result.candidates.isEmpty()) status = tr("Paste text, then analyze. Scores rank possibilities; they are not probabilities.");
    else if (const auto& top = m_result.candidates.first(); lossy(top))
        status = (top.lossy && !MojibakeAi::heavyDamageWarning(*top.lossy).isEmpty()
            ? tr("Damaged GBK text detected. Characters whose bytes were lost are marked; too many were lost for AI to restore them reliably.")
            : tr("Damaged GBK text detected. Characters whose bytes were lost are marked; AI refinement can fill them from context."))
            + '\n' + tr("Look for the original first: if the file itself is still intact, open it under “Text file” and it can be restored completely without AI.");
    else if (m_result.possibleLoss) status = tr("Possible missing information: replacement characters or repeated question marks. Recovery is uncertain.");
    else if (!m_result.likelyMojibake) status = tr("No reliable improvement found. The original text is retained; alternatives may be incorrect.");
    else if (m_result.confidence == Confidence::High) status = tr("High confidence candidate. Check the meaning before using it.");
    else status = tr("Possible recovery. Several encodings may explain the same bytes; compare the candidates.");
    if (!m_note.isEmpty()) status = m_note;
    if (m_copied) status += " " + tr("Copied to clipboard.");
    m_textFrame->setStatus(status);
    m_details->setEnabled(!m_result.candidates.isEmpty());
    showSelection();
}
void MojibakePage::updateCopy() {
    // Provisional characters on show are not in selectedText(): do not offer a copy that differs from the view.
    const bool drafting = m_workspace->selected() == RecoveryWorkspace::AiSlot && m_ai->hasDraft();
    for (auto* button : std::initializer_list<QPushButton*>{m_copy, m_copySmall}) button->setEnabled(!selectedText().isEmpty() && !m_analyzing && !drafting);
}
void MojibakePage::copyResult() {
    const auto text = selectedText();
    if (text.isEmpty()) return;
    m_copied = m_clipboardWriter(text);
    // An original put into the AI result contains that result.
    if (m_copied) m_ai->setKept(m_workspace->selected() == RecoveryWorkspace::FoundSlot && m_found && m_found->overAi ? m_ai->text() : text);
    showResult();
}
void MojibakePage::openHistory() {
    const bool busy = m_analyzing || m_ai->busy() || m_filePage->busy();
    QPointer<MojibakePage> safeThis(this);
    const auto record = RepairHistoryDialog::ask(this, m_history, m_settings,
        busy ? tr("Something is still running. Wait for it or cancel it before opening an entry.") : QString());
    if (!safeThis || !record || m_analyzing || m_ai->busy() || m_filePage->busy()) return;
    if (record->summary.path.isEmpty()) openRecord(*record);
    else { selectMode(1); m_filePage->openRecord(*record); }
}
void MojibakePage::openRecord(const RepairRecord& record, const QString& note) {
    selectMode(0);
    const auto source = MojibakeAi::savedSource(record.state);
    m_input->setPlainText(source);
    invalidate();
    if (!record.summary.needed) { analyze(); m_reopen = record; m_note = note; return; }
    m_submitted = source; m_stale = false;
    if (!m_keeper->restore(record)) { m_note = tr("This entry could not be opened: it does not fit its damaged text."); showResult(); return; }
    m_result = MojibakeAnalyzer::reconstructed(m_ai->local());
    m_note = note;
    showResult();
    m_workspace->select(RecoveryWorkspace::AiSlot);
}
QList<ToolPage::Unfinished> MojibakePage::unfinished() const {
    QList<Unfinished> parts;
    const auto working = [](const bool stored) {
        return stored ? tr("the AI is still working. What it has written so far stays in the history and can be continued; chunks that are not finished will be asked for again.")
                      : tr("the AI is still working. What it has done so far will be lost.");
    };
    if (m_ai->busy()) parts << Unfinished{tr("Pasted text: %1").arg(working(m_keeper->stored())), true};
    else if (m_ai->hasUnkeptResult() && !m_keeper->stored()) parts << Unfinished{tr("Pasted text: the AI result was not copied and will be lost.")};
    if (m_filePage->aiBusy()) parts << Unfinished{tr("Text file %1: %2").arg(m_filePage->fileName(), working(m_filePage->aiWorkStored())), true};
    else if (m_filePage->hasUnsavedAiResult()) parts << Unfinished{tr("Text file %1: the AI result was not saved and will be lost.").arg(m_filePage->fileName())};
    if (m_filePage->exporting()) parts << Unfinished{tr("Text file %1: the copy is still being written. Closing waits for it, but an error could not be shown any more.").arg(m_filePage->fileName()), true};
    const auto copying = tr("%1: the copy is still being written. It will stop halfway, and the files written so far stay in the target folder.");
    if (m_batchPage->exporting()) parts << Unfinished{copying.arg(tr("Batch files")), true};
    if (m_namePage->exporting()) parts << Unfinished{copying.arg(tr("Names")), true};
    if (m_zipPage->exporting()) parts << Unfinished{copying.arg(tr("ZIP")), true};
    return parts;
}
void MojibakePage::arrange() {
    const bool analyzing = m_analyzing, results = !analyzing && !m_result.candidates.isEmpty();
    const bool reading = results && !m_editing;
    if (reading) m_source->setFullText(m_submitted.left(2000));
    // What goes away first: both parts at once would need more height than there is.
    ui::setVisibleInPage(reading ? m_inputPane.widget : m_workspace, false);
    m_sourceLine->setVisible(reading);
    ui::setVisibleInPage(reading ? static_cast<QWidget*>(m_workspace) : m_inputPane.widget, true);
    m_clear->setVisible(!m_input->document()->isEmpty());
    // One main button: analyze, back to the results, the next AI step or copy.
    const bool ai = m_aiPanel->leads() || m_ai->busy();
    m_cancel->setVisible(analyzing);
    m_analyze->setVisible(!analyzing && !results);
    m_back->setVisible(results && m_editing);
    m_copy->setVisible(reading && !ai);
    m_copySmall->setVisible(reading && ai);
}
void MojibakePage::showSelection() {
    const int index = m_workspace->selected();
    const bool local = index >= 0 && index < m_result.candidates.size();
    updateCopy();
    m_report->setReport(m_analyzing ? DiagnosticReport{} : DiagnosticReport::text(m_result, local ? index : m_result.candidates.isEmpty() ? -1 : 0));
    if (index == RecoveryWorkspace::AiSlot) m_process->setPlainText(m_ai->explanation().join('\n'));
    else if (index == RecoveryWorkspace::GuessSlot) m_process->setPlainText(m_ai->guessExplanation().join('\n'));
    else if (index == RecoveryWorkspace::FoundSlot && m_found) m_process->setPlainText(FoundSourceDialog::explanation(*m_found).join('\n'));
    else if (local) m_process->setPlainText(processLines(m_result.candidates[index], m_result.generated, m_result.searchLimited).join('\n'));
    else m_process->clear();
    updateAiControls();
}
void MojibakePage::requestAi() {
    if (m_analyzing || m_result.candidates.isEmpty() || m_ai->busy()) return;
    if (const auto& top = m_result.candidates.first(); lossy(top) && top.lossy) m_ai->refine(top.lossy);
    else m_ai->suggest(m_submitted, m_result.candidates, m_result.possibleLoss);
    m_copied = false;
    // A refinement shows its partial result at once: put it in front of the user.
    if (m_ai->refined() && m_ai->hasResult()) m_workspace->select(RecoveryWorkspace::AiSlot);
}
void MojibakePage::requestFoundSource() {
    if (m_analyzing || m_result.candidates.isEmpty()) return;
    const auto local = m_result.candidates.first().lossy;
    QPointer<MojibakePage> safeThis(this);
    const auto found = FoundSourceDialog::ask(this, local, m_workspace->selected() == RecoveryWorkspace::AiSlot ? m_ai : nullptr, m_found ? m_found->pasted : QString());
    // The text may have been replaced while the dialog was open.
    if (!safeThis || !found || m_result.candidates.isEmpty() || m_result.candidates.first().lossy != local) return;
    m_found = found; m_copied = false;
    refreshCards();
    m_workspace->select(RecoveryWorkspace::FoundSlot);
    showSelection();
}
void MojibakePage::aiChanged() {
    if (m_ai->busy()) { m_copied = false; m_note.clear(); }  // the news is what the AI does now
    if (m_ai->revision() != m_aiRevision) {
        const bool first = !m_workspace->card(RecoveryWorkspace::AiSlot)->isEnabled();
        refreshCards();
        // A finished suggestion is shown right away; later updates keep the user's choice.
        if (first && m_ai->hasResult()) m_workspace->select(RecoveryWorkspace::AiSlot);
    } else if (m_ai->draftRevision() != m_aiDraftRevision) refreshCards();
    if (m_ai->guessRevision() != m_guessRevision) {
        const bool first = !m_workspace->card(RecoveryWorkspace::GuessSlot)->isEnabled();
        refreshCards();
        if (first && m_ai->hasGuess()) m_workspace->select(RecoveryWorkspace::GuessSlot);
    }
    if (const int slot = m_workspace->selected(); slot == RecoveryWorkspace::AiSlot || slot == RecoveryWorkspace::GuessSlot)
        if (const auto text = (slot == RecoveryWorkspace::AiSlot ? m_ai->explanation() : m_ai->guessExplanation()).join('\n'); text != m_process->toPlainText()) m_process->setPlainText(text);
    updateCopy();
    updateAiControls();
}
void MojibakePage::updateAiControls() {
    const bool lossyTop = !m_result.candidates.isEmpty() && lossy(m_result.candidates.first()) && m_result.candidates.first().lossy;
    m_foundSource->setVisible(lossyTop && !m_analyzing);
    m_aiPanel->update({
        .analyzing = m_analyzing,
        .canSuggest = !m_result.candidates.isEmpty(),
        .lossy = lossyTop ? m_result.candidates.first().lossy : nullptr,
        .editing = m_editing,
        .localNews = m_copied || !m_note.isEmpty(),
    });
    arrange();
}
bool MojibakePage::openDroppedFile(const QMimeData* mime) {
    if (!mime || !mime->hasUrls() || mime->urls().size() != 1 || !mime->urls().first().isLocalFile()) return false;
    const auto path = mime->urls().first().toLocalFile();
    if (const QFileInfo info(path); info.isDir() && !info.isSymLink() && !info.isJunction()) {
        selectMode(2);
        m_batchPage->scanDirectory(path);
        return true;
    } else if (info.isFile() && !info.isSymLink() && !info.isJunction() && info.suffix().compare(QStringLiteral("zip"), Qt::CaseInsensitive) == 0) {
        selectMode(4);
        m_zipPage->openArchive(path);
        return true;
    }
    selectMode(1);
    m_filePage->openFile(path);
    return true;
}
bool MojibakePage::eventFilter(QObject* watched, QEvent* event) {
    // A file dropped on the text box opens in the file mode instead of pasting its path.
    if (watched == m_input->viewport()) {
        if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
            if (auto* drag = static_cast<QDragMoveEvent*>(event); drag->mimeData()->hasUrls() && drag->mimeData()->urls().size() == 1 && drag->mimeData()->urls().first().isLocalFile()) { drag->acceptProposedAction(); return true; }
        } else if (event->type() == QEvent::Drop) {
            if (auto* drop = static_cast<QDropEvent*>(event); openDroppedFile(drop->mimeData())) { drop->acceptProposedAction(); return true; }
        }
    }
    return ToolPage::eventFilter(watched, event);
}
void MojibakePage::retranslate() {
    m_frame->setTitle(tr("Mojibake Repair"), tr("Recover text that was saved or opened with the wrong encoding. Local analysis stays offline; AI is used only when you click it."));
    m_historyButton->setText(tr("History")); m_historyButton->setToolTip(tr("AI repairs kept on this computer"));
    const std::pair<QString, QString> modes[]{{tr("Pasted text"), {}}, {tr("Text file"), {}}, {tr("Batch files"), {}},
        {tr("Names"), tr("File and folder names")}, {tr("ZIP"), tr("ZIP archive")}, {tr("Clipboard"), {}}};
    for (int i = 0; const auto& [text, tip] : modes) { m_modes->setText(i, text); m_modes->button(i)->setToolTip(tip); ++i; }
    m_inputPane.title->setText(tr("Garbled text")); m_paste->setText(tr("Paste")); m_clear->setText(tr("Clear"));
    m_input->setPlaceholderText(tr("Paste the garbled text here exactly as it looks, or drop a text file."));
    m_sourceLabel->setText(tr("Garbled text")); m_edit->setText(tr("Edit"));
    ui::setButtonText(m_analyze, tr("Analyze")); m_cancel->setText(tr("Cancel")); ui::setButtonText(m_back, tr("Back to the results"));
    ui::setButtonText(m_copy, tr("Copy result")); m_copySmall->setText(tr("Copy")); m_details->setText(tr("Recovery process"));
    m_foundSource->setText(tr("Original found…")); m_foundSource->setToolTip(tr("Paste the original text you found, to fill in what was lost."));
    m_aiPanel->retranslate();
    showResult();
}
