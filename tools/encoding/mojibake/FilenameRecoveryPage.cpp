#include "FilenameRecoveryPage.h"
#include "DiagnosticReportWidget.h"
#include "ElidedLabel.h"
#include "RecoveryWorkspace.h"
#include "WrapLayout.h"
#include "fun_progress/FunProgressBar.h"
#include <ElaComboBox.h>
#include <ElaPushButton.h>
#include <ElaTreeView.h>
#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include <QHBoxLayout>
#include <QLabel>
#include <QStandardItemModel>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QPushButton>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QEvent>
#include <QPointer>
#include <QtConcurrentRun>
#include <array>
using namespace mojibake;
FilenameRecoveryPage::FilenameRecoveryPage(QWidget* parent) : QWidget(parent), m_view(this, "filename") {
    setAcceptDrops(true);
    m_applyRecommended = ui::flatButton(m_view.list.widget, "filenameApplyRecommended");
    m_restoreOriginals = ui::flatButton(m_view.list.widget, "filenameRestoreOriginals");
    m_view.list.header->addWidget(m_applyRecommended); m_view.list.header->addWidget(m_restoreOriginals);
    m_view.summary->hide();
    for (int i = 0; i < 5; ++i)
        connect(m_view.candidates[i], &ElaPushButton::clicked, this, [this, i] {
            if (m_selected >= 0 && i < m_plan.entries[m_selected].candidates.size()) setName(m_plan.entries[m_selected].candidates[i].text);
        });
    m_nameLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_view.entry.widget);
    m_name = new ElaLineEdit(m_view.entry.widget); m_name->setObjectName("filenameProposedName");
    m_nameLabel->setBuddy(m_name);
    m_apply = ui::flatButton(m_view.entry.widget, "filenameApplyName", ElaIconType::None, ui::FlatKind::Outline);
    m_original = ui::flatButton(m_view.entry.widget, "filenameOriginalName");
    auto* nameButtons = new ui::WrapLayout;
    nameButtons->addWidget(m_apply); nameButtons->addWidget(m_original);
    m_view.extra->addWidget(m_nameLabel); m_view.extra->addWidget(m_name); m_view.extra->addLayout(nameButtons);
    auto* box = m_view.options->box();
    m_folderEncLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, box);
    m_folderEncoding = new ElaComboBox(box);
    m_folderEncoding->setObjectName("filenameFolderEncoding");
    const std::array<Encoding, 12> encChoices{
        Encoding::Utf8, Encoding::Gbk, Encoding::ShiftJis, Encoding::Big5,
        Encoding::EucKr, Encoding::Windows1252, Encoding::Latin1,
        Encoding::EucJp, Encoding::Windows1251, Encoding::Koi8R, Encoding::Cp866, Encoding::Cp437
    };
    const auto supported = EncodingConverter::supported(false);
    for (const Encoding e : encChoices) {
        if (supported.contains(e)) m_folderEncoding->addItem(EncodingConverter::name(e), static_cast<int>(e));
    }
    m_applyFolderEncoding = ui::flatButton(box, "filenameApplyFolderEncoding", ElaIconType::None, ui::FlatKind::Outline);
    auto* folderRow = new ui::WrapLayout;
    folderRow->addWidget(m_folderEncLabel); folderRow->addGroup({m_folderEncoding, m_applyFolderEncoding});
    m_report = new DiagnosticReportWidget(box); m_report->setObjectName("nameDiagnosticReport");
    auto* boxLayout = ui::makeRows(box); boxLayout->setContentsMargins(0, 0, 0, 0); boxLayout->setSpacing(8);
    boxLayout->addLayout(folderRow); boxLayout->addWidget(m_report);
    connect(m_view.open, &ElaPushButton::clicked, this, &FilenameRecoveryPage::chooseDirectory);
    connect(m_view.other, &QPushButton::clicked, this, &FilenameRecoveryPage::chooseDirectory);
    connect(m_view.rescan, &QPushButton::clicked, this, [this] { scanDirectory(m_directory); });
    connect(m_view.cancel, &QPushButton::clicked, this, [this] { if (m_cancelToken) m_cancelToken->store(true); });
    connect(m_apply, &QPushButton::clicked, this, [this] { setName(m_name->text()); });
    connect(m_name, &QLineEdit::returnPressed, this, [this] { setName(m_name->text()); });
    connect(m_original, &QPushButton::clicked, this, [this] {
        if (m_selected >= 0) setName(m_plan.entries[m_selected].relativePath.section('/', -1));
    });
    connect(m_applyRecommended, &QPushButton::clicked, this, [this] {
        if (busy() || m_plan.entries.isEmpty()) return;
        if (FilenameRecovery::applyRecommendedAll(m_plan) > 0) { m_copyResult = {}; refreshPlan(); refresh(); }
    });
    connect(m_restoreOriginals, &QPushButton::clicked, this, [this] {
        if (busy() || m_plan.entries.isEmpty()) return;
        if (FilenameRecovery::restoreAllOriginals(m_plan) > 0) { m_copyResult = {}; refreshPlan(); refresh(); }
    });
    connect(m_applyFolderEncoding, &QPushButton::clicked, this, [this] {
        if (busy() || m_plan.entries.isEmpty() || m_folderEncoding->count() == 0) return;
        int targetParent = -1;
        if (m_selected >= 0 && m_selected < m_plan.entries.size()) {
            targetParent = m_plan.entries[m_selected].directory ? m_selected : m_plan.entries[m_selected].parent;
        }
        const auto enc = static_cast<Encoding>(m_folderEncoding->currentData().toInt());
        if (FilenameRecovery::applyDecodingToDirectory(m_plan, targetParent, enc) > 0) { m_copyResult = {}; refreshPlan(); refresh(); }
    });
    connect(m_view.tree->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& index) {
        selectEntry(index.isValid() ? index.siblingAtColumn(0).data(Qt::UserRole).toInt() : -1);
    });
    connect(m_view.save, &ElaPushButton::clicked, this, [this] {
        QPointer<FilenameRecoveryPage> safeThis(this);
        const QFileInfo source(m_plan.root);
        QFileDialog dialog(nullptr, tr("Create a directory copy with these names"), source.dir().filePath(source.fileName() + ".repaired"));
        if (testAttribute(Qt::WA_DontShowOnScreen)) dialog.setAttribute(Qt::WA_DontShowOnScreen);
        dialog.setAcceptMode(QFileDialog::AcceptSave); dialog.setFileMode(QFileDialog::AnyFile); dialog.setOption(QFileDialog::DontConfirmOverwrite);
        if (dialog.exec() == QDialog::Accepted && safeThis && !dialog.selectedFiles().isEmpty()) safeThis->exportCopy(dialog.selectedFiles().first());
    });
    connect(&m_scan, &QFutureWatcher<NamePlan>::finished, this, [this] { m_scanning = false; m_plan = m_scan.result(); m_timer.stop(); rebuildTree(); refresh(); });
    connect(&m_copy, &QFutureWatcher<NameCopyResult>::finished, this, [this] { m_copying = false; m_copyResult = m_copy.result(); m_timer.stop(); refresh(); });
    m_timer.setInterval(250); connect(&m_timer, &QTimer::timeout, this, [this] { refresh(); });
    retranslate();
}
FilenameRecoveryPage::~FilenameRecoveryPage() {
    m_timer.stop();
    if (m_cancelToken) m_cancelToken->store(true);
    static_cast<void>(m_scan.disconnect(this));
    static_cast<void>(m_copy.disconnect(this));
    if (m_scan.isRunning()) { m_scan.cancel(); m_scan.waitForFinished(); }
    if (m_copy.isRunning()) { m_copy.cancel(); m_copy.waitForFinished(); }
}
// The flags last until the finished handlers ran: a task that fails at once can
// stop running before refresh() looks, while its result is not shown yet.
bool FilenameRecoveryPage::busy() const { return m_scanning || m_copying; }
void FilenameRecoveryPage::chooseDirectory() {
    QPointer<FilenameRecoveryPage> safeThis(this);
    if (const auto path = QFileDialog::getExistingDirectory(this, tr("Choose the source directory")); safeThis && !path.isEmpty()) safeThis->scanDirectory(path);
}
void FilenameRecoveryPage::scanDirectory(const QString& path) {
    if (path.isEmpty() || busy()) return;
    m_directory = path; m_plan = {}; m_copyResult = {}; m_selected = -1; m_view.model->removeRows(0, m_view.model->rowCount()); m_rows.clear();
    m_cancelToken = std::make_shared<std::atomic_bool>(false); m_progress = std::make_shared<NameProgress>();
    const auto cancel = m_cancelToken; const auto progress = m_progress;
    m_scanning = true;
    m_scan.setFuture(QtConcurrent::run([path, cancel, progress] { return FilenameRecovery::scan(path, cancel, progress); }));
    m_timer.start(); refresh();
}
void FilenameRecoveryPage::exportCopy(const QString& path) {
    if (path.isEmpty() || busy() || !m_plan.error.isEmpty() || m_plan.cancelled || m_plan.root.isEmpty() || !FilenameRecovery::validate(m_plan).valid()) return;
    m_copyResult = {}; m_cancelToken = std::make_shared<std::atomic_bool>(false); m_progress = std::make_shared<NameProgress>();
    const auto plan = m_plan; const auto cancel = m_cancelToken; const auto progress = m_progress;
    m_copying = true;
    m_copy.setFuture(QtConcurrent::run([plan, path, cancel, progress] { return FilenameRecovery::copy(plan, path, cancel, progress); }));
    m_timer.start(); refresh();
}
void FilenameRecoveryPage::rebuildTree() {
    m_view.model->removeRows(0, m_view.model->rowCount()); m_rows.clear(); m_selected = -1;
    if (!m_plan.error.isEmpty() || m_plan.cancelled) return;
    for (int i = 0; i < m_plan.entries.size(); ++i) {
        const auto& e = m_plan.entries[i];
        auto* item = new QStandardItem(e.relativePath.section('/', -1)); item->setData(i, Qt::UserRole);
        auto font = item->font(); font.setBold(e.directory); item->setFont(font);
        QList row{item, new QStandardItem(e.selectedName), new QStandardItem(), new QStandardItem(e.directory ? tr("Folder") : tr("File"))};
        if (e.parent >= 0) m_rows[e.parent]->appendRow(row); else m_view.model->appendRow(row);
        m_rows.append(item);
    }
    m_view.tree->expandToDepth(1);
    refreshPlan();
    if (!m_rows.isEmpty()) m_view.tree->setCurrentIndex(m_rows.first()->index());
}
void FilenameRecoveryPage::refreshPlan() {
    const auto validation = FilenameRecovery::validate(m_plan);
    for (int i = 0; i < m_rows.size(); ++i) {
        const auto& e = m_plan.entries[i]; const auto* parent = m_rows[i]->parent();
        auto* name = parent ? parent->child(m_rows[i]->row(), 1) : m_view.model->item(m_rows[i]->row(), 1);
        auto* status = parent ? parent->child(m_rows[i]->row(), 2) : m_view.model->item(m_rows[i]->row(), 2);
        name->setText(e.selectedName); name->setToolTip(ui::plainToolTip(validation.paths[i]));
        status->setText(!validation.errors[i].isEmpty() ? validation.errors[i] : e.selectedName != e.relativePath.section('/', -1) ? tr("Name will change") : tr("Keep original"));
        status->setToolTip(ui::plainToolTip(status->text()));
        m_rows[i]->setToolTip(ui::plainToolTip(e.relativePath));
    }
}
void FilenameRecoveryPage::setName(const QString& name) {
    if (busy() || m_selected < 0) return;
    m_plan.entries[m_selected].selectedName = name; m_name->setText(name); m_copyResult = {}; refreshPlan(); refresh();
}
void FilenameRecoveryPage::selectEntry(const int index) {
    m_selected = index;
    if (index >= 0 && index < m_plan.entries.size()) m_name->setText(m_plan.entries[index].selectedName);
    refresh();
}
void FilenameRecoveryPage::refresh() {
    const bool working = busy(); const auto validation = FilenameRecovery::validate(m_plan);
    m_view.progress->setVisible(working);
    if (m_copying && !m_plan.entries.isEmpty()) {
        m_view.progress->setRange(0, static_cast<int>(m_plan.entries.size()));
        m_view.progress->setValue(m_progress ? m_progress->entries.load() : 0);
    } else m_view.progress->setRange(0, 0);
    m_report->setReport(working ? DiagnosticReport{} : DiagnosticReport::names(m_plan));
    const bool hasPlan = !m_plan.root.isEmpty() && m_plan.error.isEmpty() && !m_plan.cancelled;
    m_view.show(!m_directory.isEmpty(), working, hasPlan);
    m_view.options->setVisible(hasPlan);
    m_applyRecommended->setEnabled(!working && hasPlan && !m_plan.entries.isEmpty());
    m_restoreOriginals->setEnabled(!working && hasPlan && !m_plan.entries.isEmpty());
    m_folderEncoding->setEnabled(!working && hasPlan && !m_plan.entries.isEmpty());
    m_applyFolderEncoding->setEnabled(!working && hasPlan && !m_plan.entries.isEmpty());
    m_view.save->setEnabled(!working && hasPlan && validation.valid());
    const bool selected = m_selected >= 0 && m_selected < m_plan.entries.size();
    m_name->setEnabled(selected && !working); m_apply->setEnabled(selected && !working); m_original->setEnabled(selected && !working);
    m_view.path->setFullText(m_directory);
    QString status;
    if (m_scanning) status = tr("Scanning names and hashing file bytes locally: %1 entries, %2 MiB…").arg(m_progress->entries.load()).arg(static_cast<double>(m_progress->bytes.load()) / (1024 * 1024), 0, 'f', 1);
    else if (m_copying) status = tr("Verifying and copying: %1 / %2 entries, %3 MiB written…").arg(m_progress->entries.load()).arg(m_plan.entries.size()).arg(static_cast<double>(m_progress->bytes.load()) / (1024 * 1024), 0, 'f', 1);
    else if (!m_copyResult.error.isEmpty()) status = m_copyResult.error + (m_copyResult.outputCreated ? tr(" Partial output remains at %1; it is not a completed recovery. Choose a new destination for another attempt.").arg(m_copyResult.destination) : QString());
    else if (m_copyResult.success) status = tr("Created directory copy: %1. Source names and file bytes were preserved.").arg(m_copyResult.destination);
    else if (!m_plan.error.isEmpty()) status = m_plan.error;
    else if (m_plan.cancelled) status = tr("Scan cancelled; no complete plan is available.");
    else if (!m_plan.root.isEmpty()) {
        int changes = 0, errors = 0, damaged = 0;
        for (int i = 0; i < m_plan.entries.size(); ++i) {
            changes += m_plan.entries[i].selectedName != m_plan.entries[i].relativePath.section('/', -1);
            errors += !validation.errors[i].isEmpty();
            damaged += m_plan.entries[i].extractorDamageSuspected;
        }
        status = tr("%1 entries, %2 MiB; %3 name changes, %4 errors. Review the plan before creating a copy.").arg(m_plan.entries.size()).arg(static_cast<double>(m_plan.totalBytes) / (1024 * 1024), 0, 'f', 1).arg(changes).arg(errors)
            + (damaged > 0 ? tr(" %1 entries may have lost bytes during extraction; if you have the original ZIP, prefer ZIP archive mode.").arg(damaged) : QString());
    } else status = tr("Choose a small directory. All entries will be copied; only names selected in the plan change.");
    m_view.frame->setStatus(status);
    if (!selected) { m_name->clear(); m_view.details->clear(); }
    const NameEntry* entry = selected ? &m_plan.entries[m_selected] : nullptr;
    for (int i = 0; i < 5; ++i) {
        const bool available = entry && i < entry->candidates.size();
        const auto candidate = available ? entry->candidates[i] : Candidate{};
        m_view.setCandidate(i, available, available && entry->selectedName == candidate.text, !working, candidate.text,
                            candidate.reversible ? tr("Exact inverse verified") : tr("Partial recovery; not reversible"), candidate.score);
    }
    if (entry) {
        // Do not overwrite an in-progress manual edit on every timer tick.
        if (!m_name->hasFocus() || working) m_name->setText(entry->selectedName);
        QStringList details{tr("Original relative path: %1").arg(entry->relativePath), tr("Planned relative path: %1").arg(validation.paths[m_selected])};
        if (!validation.errors[m_selected].isEmpty()) details << validation.errors[m_selected];
        for (int i = 0; i < entry->candidates.size(); ++i) {
            const auto& c = entry->candidates[i];
            details << tr("Candidate %1: %2 — %3").arg(i + 1).arg(c.text, c.reversible ? tr("Exact inverse verified") : tr("Partial recovery; not reversible"));
            if (c.text == entry->selectedName) for (const auto& step : c.path) {
                if (step.escape == EscapeKind::HtmlEntity) details << tr("Unescape HTML character entities.");
                else if (step.escape == EscapeKind::JsonUnicode) details << tr("Unescape JSON Unicode sequences.");
                else details << tr("Encode as %1, then decode as %2.").arg(EncodingConverter::name(step.encodeAs), EncodingConverter::name(step.decodeAs));
            }
        }
        if (entry->siblingPriorApplied)
            details << tr("Sibling directory prior applied: candidates consistent with confident entries in the same folder were prioritized.");
        if (entry->extractorDamageSuspected)
            details << tr("Possible irreversible extractor damage: an external archiver may have replaced unmappable bytes with U+FFFD or '_' or split Shift-JIS 0x5C paths into folders. If the original .zip file is available, prefer ZIP archive mode to decode raw bytes directly.");
        if (entry->relativePath.contains(QChar(0xfffd)) || entry->selectedName.contains(QChar(0xfffd)))
            details << tr("Possible missing information: replacement characters do not identify the original name.");
        details << tr("Scores rank possibilities, not probabilities. Extensions are preserved in generated file-name candidates. No names or contents are sent to AI.");
        m_view.details->setPlainText(details.join('\n'));
    }
}
void FilenameRecoveryPage::retranslate() {
    m_view.zoneText->setText(tr("Drop a folder here to repair the names in it. You review every name, then a copy of the folder is created; the original and all file contents stay unchanged.")
        + '\n' + tr("Limits: 1,000 entries, 32 levels, 256 MiB. Links are not followed."));
    m_view.list.title->setText(tr("Names")); m_view.entry.title->setText(tr("Selected entry"));
    ui::setButtonText(m_view.open, tr("Choose directory")); m_view.other->setText(tr("Choose another")); m_view.rescan->setText(tr("Scan again")); m_view.cancel->setText(tr("Cancel"));
    ui::setButtonText(m_view.save, tr("Create directory copy…")); m_nameLabel->setText(tr("Proposed name")); m_apply->setText(tr("Apply to plan")); m_original->setText(tr("Keep original"));
    m_applyRecommended->setText(tr("Apply all recommended")); m_restoreOriginals->setText(tr("Restore all originals"));
    m_folderEncLabel->setText(tr("Folder decoding")); m_applyFolderEncoding->setText(tr("Apply to folder"));
    m_view.model->setHorizontalHeaderLabels({tr("Original name"), tr("Proposed name"), tr("Plan status"), tr("Type")});
    if (!m_rows.isEmpty()) {
        for (int i = 0; i < m_rows.size(); ++i) {
            const auto* parent = m_rows[i]->parent(); auto* type = parent ? parent->child(m_rows[i]->row(), 3) : m_view.model->item(m_rows[i]->row(), 3);
            type->setText(m_plan.entries[i].directory ? tr("Folder") : tr("File"));
        }
        refreshPlan();
    }
    refresh();
}
void FilenameRecoveryPage::changeEvent(QEvent* event) { QWidget::changeEvent(event); if (event->type() == QEvent::LanguageChange) retranslate(); }
void FilenameRecoveryPage::dragEnterEvent(QDragEnterEvent* event) { if (!droppedDirectory(event->mimeData()).isEmpty()) event->acceptProposedAction(); }
void FilenameRecoveryPage::dropEvent(QDropEvent* event) {
    const auto path = droppedDirectory(event->mimeData());
    if (path.isEmpty()) return;
    event->acceptProposedAction();
    scanDirectory(path);
}
