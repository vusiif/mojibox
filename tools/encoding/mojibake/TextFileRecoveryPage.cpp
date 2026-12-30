#include "TextFileRecoveryPage.h"
#include "DiagnosticReportWidget.h"
#include "LossyGbkRecovery.h"
#include "MojibakeAi.h"
#include "MojibakeAiPanel.h"
#include "MojibakePage.h"
#include "RepairKeeper.h"
#include "RecoveryWorkspace.h"
#include "ElidedLabel.h"
#include "ToolFrame.h"
#include "WrapLayout.h"
#include "services/AppSettings.h"
#include <ElaPushButton.h>
#include <ElaPlainTextEdit.h>
#include <ElaComboBox.h>
#include <ElaCheckBox.h>
#include "fun_progress/FunProgressBar.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QFrame>
#include <QFileDialog>
#include <QFileInfo>
#include <utility>
#include <QDir>
#include <QEvent>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QPointer>
#include <QSignalBlocker>
#include <QtConcurrentRun>
using namespace mojibake;
namespace {
constexpr qsizetype PreviewCharacters = 32768;
constexpr qsizetype MaxSuggestionBytes = 16 * 1024;
bool lossy(const FileCandidate& c) { return !c.repairPath.isEmpty() && c.repairPath.last().lossy && c.lossy; }
QString singleFile(const QMimeData* mime) {
    if (!mime || !mime->hasUrls() || mime->urls().size() != 1 || !mime->urls().first().isLocalFile()) return {};
    return mime->urls().first().toLocalFile();
}
}
TextFileRecoveryPage::TextFileRecoveryPage(QWidget* parent, AppSettings* settings, RepairHistory* history)
    : QWidget(parent), m_ai(new MojibakeAi(settings, this)), m_analysisProgress(std::make_shared<std::atomic_int>(0)), m_settings(settings) {
    if (history) m_keeper = new RepairKeeper(m_ai, history, settings, [this] { return m_path; }, this);
    setAcceptDrops(true);
    m_frame = new ui::ToolFrame(this);
    m_frame->hideTitle();
    auto* content = m_frame->content();
    auto* body = m_frame->body();
    m_dropZone = new QFrame(content); m_dropZone->setProperty("tbDropZone", true); m_dropZone->setMinimumHeight(140);
    m_description = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_dropZone); m_description->setAlignment(Qt::AlignCenter);
    (new QVBoxLayout(m_dropZone))->addWidget(m_description);
    body->addWidget(m_dropZone, 1);
    m_fileLine = new QWidget(content);
    m_pathLabel = new ElidedLabel(m_fileLine);
    m_analyze = ui::flatButton(m_fileLine, "fileRecoveryAnalyze", ElaIconType::ArrowsRotate);
    m_other = ui::flatButton(m_fileLine, "fileRecoveryOther", ElaIconType::FolderOpen);
    auto* fileLine = new QHBoxLayout(m_fileLine); fileLine->setContentsMargins(0, 0, 0, 0); fileLine->setSpacing(4);
    fileLine->addWidget(m_pathLabel, 1); fileLine->addWidget(m_analyze); fileLine->addWidget(m_other);
    body->addWidget(m_fileLine);

    m_workspace = new RecoveryWorkspace("fileRecovery", "fileRecoveryPreview", content);
    m_workspace->setPreviewLimit(PreviewCharacters);
    m_foundSource = ui::flatButton(m_workspace, "fileRecoveryFoundSource");
    m_detailsToggle = ui::flatButton(m_workspace, "fileRecoveryDetailsToggle"); m_detailsToggle->setCheckable(true); m_detailsToggle->setProperty("tbToggle", true);
    m_saveSmall = ui::flatButton(m_workspace, "fileRecoverySaveSmall", ElaIconType::FloppyDisk);
    for (auto* button : {m_foundSource, m_detailsToggle, m_saveSmall}) m_workspace->actions()->addWidget(button);
    auto* details = new QWidget(m_workspace);
    auto* detailsLayout = ui::makeRows(details); detailsLayout->setContentsMargins(0, 0, 0, 0); detailsLayout->setSpacing(8);
    m_details = new ElaPlainTextEdit(details); m_details->setObjectName("fileRecoveryDetails"); m_details->setReadOnly(true); m_details->setMinimumHeight(90);
    m_report = new DiagnosticReportWidget(details); m_report->setObjectName("fileDiagnosticReport");
    detailsLayout->addWidget(m_details, 1); detailsLayout->addWidget(m_report);
    m_workspace->setDetails(details);
    body->addWidget(m_workspace, 1);

    m_options = new ui::MoreOptions(content);
    auto* box = m_options->box();
    const auto populateEncodings = [](QComboBox* combo) {
        const auto all = EncodingConverter::supported();
        for (const auto e : all) if (!EncodingConverter::isExtended(e)) combo->addItem(EncodingConverter::name(e), static_cast<int>(e));
        for (const auto e : all) if (EncodingConverter::isExtended(e)) combo->addItem(EncodingConverter::name(e), static_cast<int>(e));
    };
    m_sourceLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, box);
    m_source = new ElaComboBox(box); m_source->setObjectName("fileRecoverySource"); m_source->addItem({}, -1);
    populateEncodings(m_source);
    m_outputLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, box);
    m_output = new ElaComboBox(box); m_output->setObjectName("fileRecoveryOutputEncoding");
    populateEncodings(m_output);
    m_newlineLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, box);
    m_newlines = new ElaComboBox(box); m_newlines->setObjectName("fileRecoveryNewlines");
    for (int i = 0; i < 3; ++i) m_newlines->addItem({}, i);
    m_bom = new ElaCheckBox(box); m_bom->setObjectName("fileRecoveryOutputBom");
    auto* choices = new ui::WrapLayout(20, 8); box->setLayout(choices);
    choices->addGroup({m_sourceLabel, m_source}); choices->addGroup({m_outputLabel, m_output}); choices->addGroup({m_newlineLabel, m_newlines}); choices->addWidget(m_bom);
    m_options->setFloating();
    m_options->placeButton(fileLine, 1);
    body->insertWidget(body->indexOf(m_fileLine) + 1, m_options);

    m_frame->status()->setObjectName("fileRecoveryStatus"); m_frame->status()->setTextFormat(Qt::PlainText);
    m_aiPanel = new MojibakeAiPanel(QStringLiteral("fileRecovery"), m_frame, this, m_ai, settings, this);
    m_aiPanel->options()->placeButton(fileLine, 2);
    body->insertWidget(body->indexOf(m_options) + 1, m_aiPanel->options());
    m_progress = new ui::FunProgressBar(this); m_progress->setObjectName("fileRecoveryProgress");
    m_progress->setRange(0, 1000); m_progress->setTextVisible(false); m_progress->hide();
    m_frame->addProgress(m_progress);
    m_cancel = ui::flatButton(this, "fileRecoveryCancel", ElaIconType::None, ui::FlatKind::Outline);
    m_frame->addFooterButton(m_cancel);
    m_open = new ElaPushButton(this); m_open->setObjectName("fileRecoveryOpen");
    m_save = new ElaPushButton(this); m_save->setObjectName("fileRecoverySave");
    for (auto* button : {m_open, m_save}) { ui::primaryButton(button); m_frame->addFooterButton(button); }

    connect(m_open, &ElaPushButton::clicked, this, &TextFileRecoveryPage::chooseFile);
    connect(m_other, &QPushButton::clicked, this, &TextFileRecoveryPage::chooseFile);
    connect(m_analyze, &QPushButton::clicked, this, [this] { openFile(m_path); });
    connect(m_cancel, &QPushButton::clicked, this, [this] { if (m_cancelToken) m_cancelToken->store(true); });
    connect(m_source, &QComboBox::currentIndexChanged, this, [this] { if (m_path.isEmpty()) refresh(); else openFile(m_path); });
    connect(m_output, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_newlines, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_workspace, &RecoveryWorkspace::selectionChanged, this, [this] { m_savedPath.clear(); m_saveError.clear(); refresh(); });
    connect(m_detailsToggle, &QPushButton::toggled, m_workspace, &RecoveryWorkspace::showDetails);
    connect(m_save, &ElaPushButton::clicked, this, &TextFileRecoveryPage::chooseCopy);
    connect(m_saveSmall, &QPushButton::clicked, this, &TextFileRecoveryPage::chooseCopy);
    connect(m_foundSource, &QPushButton::clicked, this, &TextFileRecoveryPage::requestFoundSource);
    connect(m_aiPanel, &MojibakeAiPanel::analyzeRequested, this, &TextFileRecoveryPage::requestAi);
    connect(m_ai, &MojibakeAi::changed, this, &TextFileRecoveryPage::aiChanged);
    m_progressPoll.setInterval(150);
    connect(&m_progressPoll, &QTimer::timeout, this, [this] {
        const int value = m_analysisProgress->load();
        m_progress->setVisible(value > 0); m_progress->setValue(value);
    });
    connect(&m_analysis, &QFutureWatcher<FileResult>::finished, this, [this] {
        m_analyzing = false;
        m_progressPoll.stop(); m_progress->hide();
        m_result = m_analysis.result();
        if (m_resetOutput) {
            const QSignalBlocker block(m_output), blockNewlines(m_newlines); m_output->setCurrentIndex(m_output->findData(static_cast<int>(Encoding::Utf8)));
            m_newlines->setCurrentIndex(0); m_bom->setChecked(m_result.bomEncoding.has_value());
        }
        refreshCards(); m_workspace->select(0); refresh();
        if (const auto record = std::exchange(m_reopen, {}); record && !m_result.cancelled && !restore(*record)) emit sourceChanged(*record);
    });
    connect(&m_export, &QFutureWatcher<SaveResult>::finished, this, [this] {
        m_exporting = false;
        const auto [success, error] = m_export.result(); m_saveError = error;
        if (success) m_ai->setKept(m_pendingAiText);
        m_savedPath = success ? m_pendingDestination : QString(); refresh();
    });
    retranslate();
}
TextFileRecoveryPage::~TextFileRecoveryPage() {
    m_progressPoll.stop();
    if (m_cancelToken) m_cancelToken->store(true);
    static_cast<void>(m_analysis.disconnect(this));
    static_cast<void>(m_export.disconnect(this));
    if (m_analysis.isRunning()) { m_analysis.cancel(); m_analysis.waitForFinished(); }
    if (m_export.isRunning()) { m_export.cancel(); m_export.waitForFinished(); }
    static_cast<void>(m_ai->disconnect(this));
    m_ai->reset();
}
void TextFileRecoveryPage::chooseFile() {
    QPointer<TextFileRecoveryPage> safeThis(this);
    if (const auto path = QFileDialog::getOpenFileName(this, tr("Open a text file"), {}, tr("Text files (*.txt *.csv *.log *.json *.ini *.xml *.yaml *.yml *.cpp *.h *.py *.md);;All files (*)"));
        safeThis && !path.isEmpty()) safeThis->openFile(path);
}
void TextFileRecoveryPage::chooseCopy() {
    QPointer<TextFileRecoveryPage> safeThis(this);
    const QFileInfo source(m_path);
    const auto suggested = source.dir().filePath(source.completeBaseName() + ".repaired" + (source.suffix().isEmpty() ? "" : "." + source.suffix()));
    QFileDialog dialog(nullptr, tr("Create a repaired copy"), suggested);
    if (testAttribute(Qt::WA_DontShowOnScreen)) dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.setAcceptMode(QFileDialog::AcceptSave); dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setOption(QFileDialog::DontConfirmOverwrite); // Backend always rejects existing paths.
    if (dialog.exec() == QDialog::Accepted && safeThis && !dialog.selectedFiles().isEmpty()) safeThis->exportCopy(dialog.selectedFiles().first());
}
std::optional<Encoding> TextFileRecoveryPage::forcedEncoding() const {
    return m_source->currentData().toInt() < 0 ? std::nullopt : std::optional{static_cast<Encoding>(m_source->currentData().toInt())};
}
Encoding TextFileRecoveryPage::outputEncoding() const { return static_cast<Encoding>(m_output->currentData().toInt()); }
bool TextFileRecoveryPage::lossyTop() const { return !m_result.candidates.isEmpty() && lossy(m_result.candidates.first()); }
void TextFileRecoveryPage::openFile(const QString& path) {
    if (path.isEmpty() || busy()) return;
    m_ai->reset(); m_reopen.reset();
    m_resetOutput = m_path != path || m_result.bytes.isEmpty();
    m_path = path; m_result = {}; m_found.reset(); m_savedPath.clear(); m_saveError.clear();
    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    m_analysisProgress = std::make_shared<std::atomic_int>(0);
    const auto cancel = m_cancelToken; const auto forced = forcedEncoding(); const auto progress = m_analysisProgress;
    m_progressPoll.start();
    m_analyzing = true;
    m_analysis.setFuture(QtConcurrent::run([path, forced, cancel, progress] {
        return ByteEncodingAnalyzer::load(path, forced, cancel, [progress](const double fraction) { progress->store(std::max(1, static_cast<int>(fraction * 1000))); });
    }));
    refreshCards(); refresh();
}
void TextFileRecoveryPage::openRecord(const RepairRecord& record) {
    if (busy()) return;
    if (!QFileInfo(record.summary.path).isFile()) { emit sourceChanged(record); return; }
    { const QSignalBlocker block(m_source); m_source->setCurrentIndex(0); }
    openFile(record.summary.path);
    m_reopen = record;
}
bool TextFileRecoveryPage::restore(const RepairRecord& record) {
    if (!m_keeper || m_result.candidates.isEmpty() || !m_keeper->restore(record)) return false;
    if (const auto local = m_ai->local()) {
        if (!lossyTop() || m_result.candidates.first().lossy->source != local->source) { m_ai->reset(); return false; }
        // refine() goes on with the reconstruction the repair was made from.
        auto& top = m_result.candidates.first();
        top.lossy = local; top.text = local->text; top.evidence = local->evidence;
    } else if (plainText() != m_ai->source()) { m_ai->reset(); return false; }
    refreshCards(); m_workspace->select(RecoveryWorkspace::AiSlot); refresh();
    return true;
}
QString TextFileRecoveryPage::plainText() const {
    const auto plain = std::ranges::find_if(m_result.candidates, [](const auto& c) { return c.repairPath.isEmpty(); });
    return plain != m_result.candidates.end() ? plain->text : m_result.candidates.isEmpty() ? QString() : m_result.candidates.first().text;
}
void TextFileRecoveryPage::exportCopy(const QString& destination) {
    const int selected = m_workspace->selected();
    if (destination.isEmpty() || m_analyzing || m_exporting || selected < 0) return;
    auto snapshot = m_result; int index = selected;
    m_pendingAiText.clear();
    if (selected == RecoveryWorkspace::AiSlot || selected == RecoveryWorkspace::GuessSlot || (selected == RecoveryWorkspace::FoundSlot && m_found)) {
        // These texts are saved like a candidate; the source checks stay the same.
        FileCandidate extra; extra.reversible = false;
        extra.text = selected == RecoveryWorkspace::AiSlot ? m_ai->text() : selected == RecoveryWorkspace::GuessSlot ? m_ai->guessText() : m_found->match->recovery.text;
        // An original put into the AI result contains that result.
        if (selected != RecoveryWorkspace::FoundSlot) m_pendingAiText = extra.text;
        else if (m_found->overAi) m_pendingAiText = m_ai->text();
        snapshot.candidates.append(extra); index = static_cast<int>(snapshot.candidates.size()) - 1;
    }
    const auto encoding = outputEncoding();
    const bool bom = m_bom->isEnabled() && m_bom->isChecked(); const auto newlines = static_cast<Newlines>(m_newlines->currentData().toInt());
    m_pendingDestination = destination; m_savedPath.clear(); m_saveError.clear();
    m_exporting = true;
    m_export.setFuture(QtConcurrent::run([snapshot, index, destination, encoding, bom, newlines] {
        return RecoveryOperation::saveCopy(snapshot, index, destination, encoding, bom, newlines);
    }));
    refresh();
}
QString TextFileRecoveryPage::fileName() const { return QFileInfo(m_path).fileName(); }
bool TextFileRecoveryPage::aiBusy() const { return m_ai->busy(); }
bool TextFileRecoveryPage::hasUnsavedAiResult() const { return m_ai->hasUnkeptResult() && !aiWorkStored(); }
bool TextFileRecoveryPage::aiWorkStored() const { return m_keeper && m_keeper->stored(); }
void TextFileRecoveryPage::refreshCards() {
    QList<WorkspaceCandidate> cards;
    for (int i = 0; i < m_result.candidates.size(); ++i) {
        const auto& c = m_result.candidates[i];
        WorkspaceCandidate w;
        if (c.repairPath.isEmpty()) {
            w.text = c.text; w.score = c.score;
            if (c.mixedEncodings && !c.mixedEncodingList.isEmpty()) {
                QStringList names;
                for (auto e : c.mixedEncodingList) names << EncodingConverter::name(e);
                w.title = tr("Mixed line encodings (%1)").arg(names.join(" + "));
                w.subtitle = tr("Decoded line by line; not single-encoding reversible");
            } else {
                w.title = tr("Decoded as %1").arg(EncodingConverter::name(c.encoding));
                QStringList aliases; for (auto e : c.aliases) aliases << EncodingConverter::name(e);
                w.subtitle = aliases.size() > 1 ? tr("Same text as %1").arg(aliases.join(", ")) : tr("Plain decoding, no repair");
            }
            if (i == 0) w.badge = tr("Recommended");
        } else {
            Candidate repaired{.text = c.text, .path = c.repairPath, .score = c.score, .anomalies = c.anomalies, .reversible = c.reversible, .evidence = c.evidence, .lossy = c.lossy};
            w = MojibakePage::describe(repaired, i == 0);
        }
        cards << w;
    }
    const auto ai = m_aiPanel->card();
    const auto found = m_found ? FoundSourceDialog::card(*m_found) : WorkspaceCandidate{};
    const auto guess = m_aiPanel->guessCard();
    m_workspace->setCandidates(cards, m_ai->hasResult() ? &ai : nullptr, m_found ? &found : nullptr, m_ai->hasGuess() ? &guess : nullptr);
    m_guessRevision = m_ai->guessRevision();
    m_aiRevision = m_ai->revision(); m_aiDraftRevision = m_ai->draftRevision();
}
void TextFileRecoveryPage::refresh() {
    const bool busy = m_analyzing || m_exporting;
    const int selected = m_workspace->selected();
    const bool local = selected >= 0 && selected < m_result.candidates.size();
    m_report->setReport(busy ? DiagnosticReport{} : DiagnosticReport::file(m_result, local ? selected : m_result.candidates.isEmpty() ? -1 : 0));
    updateSave();
    m_output->setEnabled(!busy); m_newlines->setEnabled(!busy);
    const bool supportsBom = !ByteEncodingAnalyzer::bom(outputEncoding()).isEmpty();
    m_bom->setEnabled(!busy && supportsBom); if (!supportsBom) m_bom->setChecked(false);
    m_options->setModified(m_source->currentIndex() != 0 || outputEncoding() != Encoding::Utf8 || m_newlines->currentIndex() != 0);
    m_pathLabel->setFullText(m_path);
    QString status;
    if (m_analyzing) status = tr("Analyzing file bytes locally…");
    else if (m_exporting) status = tr("Creating the complete repaired copy…");
    else if (!m_saveError.isEmpty()) status = m_saveError;
    else if (!m_savedPath.isEmpty()) status = tr("Created copy: %1. The source file was preserved.").arg(m_savedPath);
    else if (!m_result.error.isEmpty()) status = tr("Could not read the file: %1").arg(m_result.error);
    else if (m_result.cancelled) status = tr("File analysis cancelled.");
    else if (m_result.tooLarge) status = tr("File exceeds the 10 MiB limit.");
    else if (m_result.invalidBom) status = tr("The BOM conflicts with the selected encoding or the content cannot be decoded strictly. Try automatic detection.");
    else if (m_result.probablyBinary) status = tr("This appears to be a binary file. Text recovery is not applicable.");
    else if (m_result.candidates.isEmpty()) status = m_path.isEmpty() ? tr("Choose one text file. Analysis does not modify or upload it.") : tr("No valid text candidate for this encoding. Try automatic detection or another source encoding.");
    else if (lossyTop()) status = tr("This file is GBK text that was once opened as UTF-8 and saved again; some bytes are gone. Certain and guessed characters are shown, lost ones are marked.")
        + '\n' + tr("Look for a backup, an earlier version or the original download first: an undamaged copy can be restored completely without AI.");
    else status = tr("Compare the candidates before exporting. No existing file will be overwritten.");
    m_frame->setStatus(status);
    showSelection();
}
void TextFileRecoveryPage::updateSave() {
    const bool busy = m_analyzing || m_exporting;
    // Another file would throw away what the AI is doing: cancel it first.
    const bool open = !this->busy();
    m_open->setEnabled(open); m_other->setEnabled(open); m_source->setEnabled(open); m_analyze->setEnabled(open && !m_path.isEmpty());
    const int selected = m_workspace->selected();
    // A copy holds the checked text only: wait while provisional characters are on show.
    const bool ready = !busy && ((selected >= 0 && selected < m_result.candidates.size())
        || (selected == RecoveryWorkspace::AiSlot && m_ai->hasResult() && !m_ai->hasDraft()) || (selected == RecoveryWorkspace::GuessSlot && m_ai->hasGuess()) || (selected == RecoveryWorkspace::FoundSlot && m_found));
    m_save->setEnabled(ready); m_saveSmall->setEnabled(ready);
}
void TextFileRecoveryPage::arrange() {
    const bool results = !m_result.candidates.isEmpty(), analyzing = m_analyzing;
    // What goes away first: both parts at once would need more height than there is.
    ui::setVisibleInPage(results ? static_cast<QWidget*>(m_dropZone) : m_workspace, false);
    ui::setVisibleInPage(results ? static_cast<QWidget*>(m_workspace) : m_dropZone, true);
    m_fileLine->setVisible(!m_path.isEmpty());
    // Without a result, the source encoding may still be worth a try.
    m_options->setVisible(!m_path.isEmpty());
    // One main button: choose a file, the next AI step or save.
    const bool ai = m_aiPanel->leads() || m_ai->busy();
    m_cancel->setVisible(analyzing);
    m_open->setVisible(!results && !analyzing);
    m_other->setVisible(results || analyzing);
    m_save->setVisible(results && !ai);
    m_saveSmall->setVisible(results && ai);
}
void TextFileRecoveryPage::showSelection() {
    const int selected = m_workspace->selected();
    if (selected == RecoveryWorkspace::AiSlot) { m_details->setPlainText(m_ai->explanation().join('\n')); updateAiControls(); return; }
    if (selected == RecoveryWorkspace::GuessSlot) { m_details->setPlainText(m_ai->guessExplanation().join('\n')); updateAiControls(); return; }
    if (selected == RecoveryWorkspace::FoundSlot && m_found) { m_details->setPlainText(FoundSourceDialog::explanation(*m_found).join('\n')); updateAiControls(); return; }
    if (selected < 0 || selected >= m_result.candidates.size()) { m_details->clear(); updateAiControls(); return; }
    const auto& c = m_result.candidates[selected];
    QStringList aliases; for (const auto e : c.aliases) aliases << EncodingConverter::name(e);
    const auto crlf = c.text.count("\r\n"), lf = c.text.count('\n') - crlf, cr = c.text.count('\r') - crlf;
    QStringList details{
        tr("Source bytes: %1; decoded characters: %2.").arg(m_result.bytes.size()).arg(c.text.size()),
        tr("Source encoding candidates: %1").arg(aliases.join(", ")),
        tr("BOM: %1").arg(m_result.bomEncoding ? EncodingConverter::name(*m_result.bomEncoding) : tr("None")),
        tr("Newlines: CRLF %1, LF %2, CR %3.").arg(crlf).arg(lf).arg(cr),
        tr("Exact inverse verified: %1").arg(c.reversible ? tr("Yes") : tr("No; partial recovery"))};
    if (c.mixedEncodings && !c.mixedEncodingList.isEmpty()) {
        QStringList names;
        for (const auto e : c.mixedEncodingList) names << EncodingConverter::name(e);
        details << tr("Mixed-encoding file detected line by line: %1.").arg(names.join(" + "));
    }
    if (m_result.preferredEncoding) details << tr("Byte evidence prefers %1. This does not prove the original meaning.").arg(EncodingConverter::name(*m_result.preferredEncoding));
    if (lossy(c)) details << MojibakePage::processLines(Candidate{.text = c.text, .path = c.repairPath, .score = c.score, .anomalies = c.anomalies, .reversible = c.reversible, .evidence = c.evidence, .lossy = c.lossy}, 0, false);
    else for (const auto& step : c.repairPath) {
        if (step.escape == EscapeKind::HtmlEntity) details << tr("Text repair: unescape HTML character entities.");
        else if (step.escape == EscapeKind::JsonUnicode) details << tr("Text repair: unescape JSON Unicode sequences.");
        else details << tr("Text repair: encode as %1, then decode as %2.").arg(EncodingConverter::name(step.encodeAs), EncodingConverter::name(step.decodeAs));
    }
    if (c.text.contains(QChar(0xfffd)) || !c.reversible) details << tr("Possible missing information. Unknown characters cannot be uniquely restored.");
    if (m_result.inverseRepairSkipped) details << tr("For large text, only byte encoding detection was performed; further mojibake search is limited to 1 MiB.");
    if (c.text.size() > m_workspace->shownCharacters()) details << tr("Preview shows the first %1 characters. Export includes the complete candidate.").arg(m_workspace->shownCharacters());
    details << tr("Scores rank possibilities, not probabilities. File contents are sent to AI only when you click the AI button.");
    m_details->setPlainText(details.join('\n'));
    updateAiControls();
}
void TextFileRecoveryPage::requestAi() {
    if (busy() || m_result.candidates.isEmpty()) return;
    m_savedPath.clear(); m_saveError.clear();
    if (lossyTop()) {
        m_ai->refine(m_result.candidates.first().lossy);
        if (m_ai->hasResult()) m_workspace->select(RecoveryWorkspace::AiSlot);
        return;
    }
    QList<Candidate> candidates;
    for (const auto& c : m_result.candidates) candidates << Candidate{.text = c.text, .path = c.repairPath, .score = c.score, .anomalies = c.anomalies, .reversible = c.reversible};
    const auto original = plainText();
    m_ai->suggest(original, candidates, original.contains(QChar(0xfffd)));
}
void TextFileRecoveryPage::requestFoundSource() {
    if (m_analyzing || !lossyTop()) return;
    const auto local = m_result.candidates.first().lossy;
    QPointer<TextFileRecoveryPage> safeThis(this);
    const auto found = FoundSourceDialog::ask(this, local, m_workspace->selected() == RecoveryWorkspace::AiSlot ? m_ai : nullptr, m_found ? m_found->pasted : QString());
    // Another file may have been opened while the dialog was open.
    if (!safeThis || !found || !lossyTop() || m_result.candidates.first().lossy != local) return;
    m_found = found; m_savedPath.clear(); m_saveError.clear();
    refreshCards();
    m_workspace->select(RecoveryWorkspace::FoundSlot);
    refresh();
}
void TextFileRecoveryPage::aiChanged() {
    if (m_ai->busy() && !m_exporting) { m_savedPath.clear(); m_saveError.clear(); }  // the news is what the AI does now
    if (m_ai->revision() != m_aiRevision) {
        const bool first = !m_workspace->card(RecoveryWorkspace::AiSlot)->isEnabled();
        refreshCards();
        if (first && m_ai->hasResult()) m_workspace->select(RecoveryWorkspace::AiSlot);
        refresh();
        return;
    }
    if (m_ai->draftRevision() != m_aiDraftRevision) refreshCards();
    if (m_ai->guessRevision() != m_guessRevision) {
        const bool first = !m_workspace->card(RecoveryWorkspace::GuessSlot)->isEnabled();
        refreshCards();
        if (first && m_ai->hasGuess()) m_workspace->select(RecoveryWorkspace::GuessSlot);
    }
    if (const int slot = m_workspace->selected(); slot == RecoveryWorkspace::AiSlot || slot == RecoveryWorkspace::GuessSlot)
        if (const auto text = (slot == RecoveryWorkspace::AiSlot ? m_ai->explanation() : m_ai->guessExplanation()).join('\n'); text != m_details->toPlainText()) m_details->setPlainText(text);
    updateSave();
    updateAiControls();
}
void TextFileRecoveryPage::updateAiControls() {
    const bool lossyFile = lossyTop();
    const bool small = !m_result.candidates.isEmpty() && plainText().toUtf8().size() <= MaxSuggestionBytes;
    m_foundSource->setVisible(lossyFile && !m_analyzing);
    m_aiPanel->update({
        .analyzing = m_analyzing,
        .canSuggest = small,
        .lossy = lossyFile ? m_result.candidates.first().lossy : nullptr,
        .limit = lossyFile || small || m_result.candidates.isEmpty() ? QString() : tr("AI suggestions are limited to 16 KiB of text. Damaged GBK files can be refined in chunks of any size."),
        .localNews = m_exporting || !m_savedPath.isEmpty() || !m_saveError.isEmpty(),
    });
    arrange();
}
void TextFileRecoveryPage::dragEnterEvent(QDragEnterEvent* event) {
    if (!busy() && !singleFile(event->mimeData()).isEmpty()) event->acceptProposedAction();
}
void TextFileRecoveryPage::dropEvent(QDropEvent* event) {
    const auto path = singleFile(event->mimeData());
    if (path.isEmpty() || busy()) return;
    event->acceptProposedAction();
    openFile(path);
}
void TextFileRecoveryPage::retranslate() {
    m_description->setText(tr("Drop a text file here. It is analyzed locally and never modified; the repaired text is saved as a copy."));
    ui::setButtonText(m_open, tr("Choose file")); m_other->setText(tr("Choose another file")); m_analyze->setText(tr("Analyze again")); m_cancel->setText(tr("Cancel"));
    ui::setButtonText(m_save, tr("Save repaired copy…")); m_saveSmall->setText(tr("Save copy…"));
    m_options->setTitle(tr("Encoding"));
    m_detailsToggle->setText(tr("Details"));
    m_sourceLabel->setText(tr("Source encoding")); m_source->setItemText(0, tr("Automatic comparison"));
    m_outputLabel->setText(tr("Output encoding")); m_newlineLabel->setText(tr("Output newlines"));
    m_newlines->setItemText(0, tr("Preserve original")); m_newlines->setItemText(1, "LF"); m_newlines->setItemText(2, "CRLF");
    m_bom->setText(tr("Write BOM (defaults to source BOM presence)"));
    m_foundSource->setText(MojibakePage::tr("Original found…")); m_foundSource->setToolTip(MojibakePage::tr("Paste the original text you found, to fill in what was lost."));
    m_aiPanel->retranslate();
    refreshCards(); refresh();
}
void TextFileRecoveryPage::changeEvent(QEvent* event) { QWidget::changeEvent(event); if (event->type() == QEvent::LanguageChange) retranslate(); }
