#include "BatchFileRecoveryPage.h"
#include "ElidedLabel.h"
#include "RecoveryWorkspace.h"
#include "WrapLayout.h"
#include <ElaCheckBox.h>
#include <ElaComboBox.h>
#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include "fun_progress/FunProgressBar.h"
#include <ElaPushButton.h>
#include <ElaTreeView.h>
#include <QDir>
#include <QDragEnterEvent>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMimeData>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>
using namespace mojibake;
namespace {
QString formatSize(const qint64 bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QStringLiteral("%1 KiB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MiB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 2);
}
}
BatchFileRecoveryPage::BatchFileRecoveryPage(QWidget* parent) : QWidget(parent), m_view(this, "batch") {
    setAcceptDrops(true);
    m_selectAll = ui::flatButton(m_view.list.widget, "batchSelectAll");
    m_selectRepaired = ui::flatButton(m_view.list.widget, "batchSelectRepaired");
    m_deselectAll = ui::flatButton(m_view.list.widget, "batchDeselectAll");
    for (auto* button : {m_selectAll, m_selectRepaired, m_deselectAll}) m_view.list.header->addWidget(button);
    const auto combo = [](QWidget* host, const char* name) { auto* box = new ElaComboBox(host); box->setObjectName(name); return box; };
    // The one choice that nearly every conversion is about stays in view.
    m_outputLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_view.list.widget);
    m_outputLabel->setWordWrap(false);
    const auto populateEncodings = [](QComboBox* target) {
        const auto all = EncodingConverter::supported();
        for (const auto e : all) if (!EncodingConverter::isExtended(e)) target->addItem(EncodingConverter::name(e), static_cast<int>(e));
        for (const auto e : all) if (EncodingConverter::isExtended(e)) target->addItem(EncodingConverter::name(e), static_cast<int>(e));
    };
    m_output = combo(m_view.list.widget, "batchOutputEncoding");
    populateEncodings(m_output);
    m_output->setCurrentIndex(std::max(0, m_output->findData(static_cast<int>(Encoding::Utf8))));
    m_view.listFooter->addWidget(m_outputLabel); m_view.listFooter->addWidget(m_output);

    for (int i = 0; i < 5; ++i) connect(m_view.candidates[i], &ElaPushButton::clicked, this, [this, i] { setSelectedCandidate(i); });
    m_preview = new ElaPlainTextEdit(m_view.entry.widget);
    m_preview->setObjectName("batchPreview");
    m_preview->setReadOnly(true);
    m_preview->setMinimumHeight(100);
    m_view.extra->addWidget(m_preview, 1);
    m_view.entry.body->setStretchFactor(m_view.extra, 1);

    m_view.optionsFirst = true;  // the encoding and the filter apply to the first scan
    auto* box = m_view.options->box();
    const auto caption = [box] { return ui::label({}, ui::kBodySize, ui::Tone::Secondary, box); };
    m_sourceLabel = caption();
    m_source = combo(box, "batchSourceEncoding");
    m_source->addItem({}, -1);
    populateEncodings(m_source);
    m_filterLabel = caption();
    m_filter = new ElaLineEdit(box);
    m_filter->setObjectName("batchExtensionFilter");
    m_filter->setMinimumWidth(240);
    m_newlineLabel = caption();
    m_newlines = combo(box, "batchNewlines");
    for (int i = 0; i < 3; ++i) m_newlines->addItem({}, i);
    m_bomLabel = caption();
    m_bomPolicy = combo(box, "batchBomPolicy");
    m_bomPolicy->addItem({}, static_cast<int>(BomPolicy::PreserveSource));
    m_bomPolicy->addItem({}, static_cast<int>(BomPolicy::Strip));
    m_bomPolicy->addItem({}, static_cast<int>(BomPolicy::Write));
    m_copyUnchanged = new ElaCheckBox(box);
    m_copyUnchanged->setObjectName("batchCopyUnchanged");
    m_copyUnchanged->setChecked(true);
    auto* choices = new ui::WrapLayout(20, 8);
    box->setLayout(choices);
    choices->addGroup({m_sourceLabel, m_source});
    choices->addGroup({m_filterLabel, m_filter});
    choices->addGroup({m_newlineLabel, m_newlines});
    choices->addGroup({m_bomLabel, m_bomPolicy});
    choices->addWidget(m_copyUnchanged);

    connect(m_view.open, &ElaPushButton::clicked, this, &BatchFileRecoveryPage::chooseDirectory);
    connect(m_view.other, &QPushButton::clicked, this, &BatchFileRecoveryPage::chooseDirectory);
    connect(m_view.rescan, &QPushButton::clicked, this, [this] { scanDirectory(m_directory); });
    connect(m_view.cancel, &QPushButton::clicked, this, [this] { if (m_cancelToken) m_cancelToken->store(true); });
    connect(m_source, &QComboBox::currentIndexChanged, this, [this] { if (!m_directory.isEmpty() && !busy()) scanDirectory(m_directory); });
    connect(m_filter, &QLineEdit::returnPressed, this, [this] { if (!m_directory.isEmpty() && !busy()) scanDirectory(m_directory); });
    connect(m_selectAll, &QPushButton::clicked, this, [this] { setBulkSelection(true, false); });
    connect(m_selectRepaired, &QPushButton::clicked, this, [this] { setBulkSelection(true, true); });
    connect(m_deselectAll, &QPushButton::clicked, this, [this] { setBulkSelection(false, false); });
    connect(m_output, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_newlines, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_bomPolicy, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_copyUnchanged, &QCheckBox::toggled, this, [this] { refreshRows(); refresh(); });
    connect(m_view.model, &QStandardItemModel::itemChanged, this, [this](QStandardItem* item) {
        if (m_updatingModel || !item || item->column() != 0 || !item->isCheckable()) return;
        const int idx = item->data(Qt::UserRole).toInt();
        if (idx < 0 || idx >= m_plan.entries.size()) return;
        m_plan.entries[idx].convert = (item->checkState() == Qt::Checked);
        m_exportResult = {};
        refreshRows();
        refresh();
    });
    connect(m_view.tree->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& index) {
        selectEntry(index.isValid() ? index.siblingAtColumn(0).data(Qt::UserRole).toInt() : -1);
    });
    connect(m_view.save, &ElaPushButton::clicked, this, [this] {
        QPointer<BatchFileRecoveryPage> safeThis(this);
        const QFileInfo source(m_plan.root);
        QFileDialog dialog(nullptr, tr("Create a converted directory copy"), source.dir().filePath(source.fileName() + ".converted"));
        if (testAttribute(Qt::WA_DontShowOnScreen)) dialog.setAttribute(Qt::WA_DontShowOnScreen);
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setFileMode(QFileDialog::AnyFile);
        dialog.setOption(QFileDialog::DontConfirmOverwrite);
        if (dialog.exec() == QDialog::Accepted && safeThis && !dialog.selectedFiles().isEmpty())
            safeThis->exportCopy(dialog.selectedFiles().first());
    });
    connect(&m_scan, &QFutureWatcher<BatchPlan>::finished, this, [this] {
        m_scanning = false;
        m_plan = m_scan.result();
        m_timer.stop();
        rebuildTree();
        refresh();
    });
    connect(&m_exportWatcher, &QFutureWatcher<BatchExportResult>::finished, this, [this] {
        m_exporting = false;
        m_exportResult = m_exportWatcher.result();
        m_timer.stop();
        refresh();
    });
    m_timer.setInterval(200);
    connect(&m_timer, &QTimer::timeout, this, [this] { refresh(); });
    retranslate();
}

BatchFileRecoveryPage::~BatchFileRecoveryPage() {
    m_timer.stop();
    if (m_cancelToken) m_cancelToken->store(true);
    static_cast<void>(m_scan.disconnect(this));
    static_cast<void>(m_exportWatcher.disconnect(this));
    if (m_scan.isRunning()) { m_scan.cancel(); m_scan.waitForFinished(); }
    if (m_exportWatcher.isRunning()) { m_exportWatcher.cancel(); m_exportWatcher.waitForFinished(); }
}

bool BatchFileRecoveryPage::busy() const { return m_scanning || m_exporting; }

std::optional<Encoding> BatchFileRecoveryPage::forcedEncoding() const {
    return m_source->currentData().toInt() < 0 ? std::nullopt : std::optional{static_cast<Encoding>(m_source->currentData().toInt())};
}

BatchExportOptions BatchFileRecoveryPage::exportOptions() const {
    return {
        .outputEncoding = static_cast<Encoding>(m_output->currentData().toInt()),
        .bomPolicy = static_cast<BomPolicy>(m_bomPolicy->currentData().toInt()),
        .newlines = static_cast<Newlines>(m_newlines->currentData().toInt()),
        .copyNonConverted = m_copyUnchanged->isChecked(),
    };
}

void BatchFileRecoveryPage::chooseDirectory() {
    QPointer<BatchFileRecoveryPage> safeThis(this);
    if (const auto path = QFileDialog::getExistingDirectory(this, tr("Choose the source directory")); safeThis && !path.isEmpty())
        safeThis->scanDirectory(path);
}

void BatchFileRecoveryPage::scanDirectory(const QString& path) {
    if (path.isEmpty() || busy()) return;
    m_directory = path;
    m_plan = {};
    m_exportResult = {};
    m_selected = -1;
    m_view.model->removeRows(0, m_view.model->rowCount());
    m_rows.clear();
    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    m_scanProgress = std::make_shared<BatchProgress>();
    const auto forced = forcedEncoding();
    const auto extensions = BatchFileRecovery::parseExtensions(m_filter->text());
    const auto cancel = m_cancelToken;
    const auto progress = m_scanProgress;
    m_scanning = true;
    m_scan.setFuture(QtConcurrent::run([path, forced, extensions, cancel, progress] {
        return BatchFileRecovery::scan(path, forced, extensions, cancel, progress);
    }));
    m_timer.start();
    refresh();
}

void BatchFileRecoveryPage::exportCopy(const QString& destination) {
    const auto options = exportOptions();
    if (destination.isEmpty() || busy() || !BatchFileRecovery::validateExport(m_plan, options).isEmpty()) return;
    m_exportResult = {};
    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    m_exportProgress = std::make_shared<BatchProgress>();
    const auto plan = m_plan;
    const auto cancel = m_cancelToken;
    const auto progress = m_exportProgress;
    m_exporting = true;
    m_exportWatcher.setFuture(QtConcurrent::run([plan, destination, options, cancel, progress] {
        return BatchFileRecovery::exportCopy(plan, destination, options, cancel, progress);
    }));
    m_timer.start();
    refresh();
}

QString BatchFileRecoveryPage::candidateLabel(const BatchCandidateSummary& c) const {
    if (c.repairPath.isEmpty()) {
        if (c.mixedEncodings && !c.mixedEncodingList.isEmpty()) {
            QStringList names;
            for (const auto e : c.mixedEncodingList) names << EncodingConverter::name(e);
            return tr("Mixed (%1)").arg(names.join(" + "));
        }
        return EncodingConverter::name(c.encoding);
    }
    if (c.lossy) return tr("Rebuilt GBK (lossy)");
    QStringList steps;
    for (const auto& step : c.repairPath) {
        if (step.escape == EscapeKind::HtmlEntity) steps << tr("HTML entities");
        else if (step.escape == EscapeKind::JsonUnicode) steps << tr("JSON escapes");
        else steps << tr("%1 as %2").arg(EncodingConverter::name(step.decodeAs), EncodingConverter::name(step.encodeAs));
    }
    return EncodingConverter::name(c.encoding) + QStringLiteral(" · ") + steps.join(QStringLiteral(" → "));
}

QString BatchFileRecoveryPage::stateLabel(const BatchEntry& e) const {
    switch (e.state) {
    case BatchFileState::Directory: return tr("Folder");
    case BatchFileState::Binary: return tr("Binary");
    case BatchFileState::TooLarge: return tr("> 10 MiB");
    case BatchFileState::InvalidBom: return tr("BOM mismatch");
    case BatchFileState::NoCandidates: return tr("No valid decoding");
    case BatchFileState::FilteredOut: return tr("Filtered out");
    case BatchFileState::Ready:
        if (const auto* c = e.currentCandidate()) return candidateLabel(*c);
        return tr("Ready");
    }
    return {};
}

QString BatchFileRecoveryPage::actionLabel(const BatchEntry& e) const {
    if (e.directory) return m_copyUnchanged->isChecked() ? tr("Create folder") : tr("If needed");
    if (e.convert && e.state == BatchFileState::Ready)
        return e.hasRepair() ? tr("Repair & convert") : tr("Convert encoding");
    return m_copyUnchanged->isChecked() ? tr("Copy original") : tr("Skip");
}

void BatchFileRecoveryPage::rebuildTree() {
    m_updatingModel = true;
    m_view.model->removeRows(0, m_view.model->rowCount());
    m_rows.clear();
    m_selected = -1;
    if (m_plan.error.isEmpty() && !m_plan.cancelled) {
        for (int i = 0; i < m_plan.entries.size(); ++i) {
            const auto& e = m_plan.entries[i];
            auto* item = new QStandardItem(e.relativePath.section('/', -1));
            item->setData(i, Qt::UserRole);
            if (e.directory) {
                auto font = item->font();
                font.setBold(true);
                item->setFont(font);
            } else if (e.state == BatchFileState::Ready) {
                item->setCheckable(true);
                item->setCheckState(e.convert ? Qt::Checked : Qt::Unchecked);
            }
            QList<QStandardItem*> row{
                item,
                new QStandardItem(stateLabel(e)),
                new QStandardItem(actionLabel(e)),
                new QStandardItem(e.directory ? QString() : formatSize(e.size))
            };
            if (e.parent >= 0 && e.parent < m_rows.size()) m_rows[e.parent]->appendRow(row);
            else m_view.model->appendRow(row);
            m_rows.append(item);
        }
        m_view.tree->expandToDepth(1);
    }
    m_updatingModel = false;
    refreshRows();
    // Start with something to look at: the first text file, if there is one.
    qsizetype first = 0;
    while (first < m_rows.size() && m_plan.entries[first].state != BatchFileState::Ready) ++first;
    if (!m_rows.isEmpty()) m_view.tree->setCurrentIndex(m_rows[first < m_rows.size() ? first : 0]->index());
}

void BatchFileRecoveryPage::refreshRows() {
    m_updatingModel = true;
    for (int i = 0; i < m_rows.size() && i < m_plan.entries.size(); ++i) {
        const auto& e = m_plan.entries[i];
        const auto* parent = m_rows[i]->parent();
        const int row = m_rows[i]->row();
        auto* detected = parent ? parent->child(row, 1) : m_view.model->item(row, 1);
        auto* action = parent ? parent->child(row, 2) : m_view.model->item(row, 2);
        if (m_rows[i]->isCheckable()) m_rows[i]->setCheckState(e.convert ? Qt::Checked : Qt::Unchecked);
        m_rows[i]->setToolTip(ui::plainToolTip(e.relativePath));
        if (detected) {
            detected->setText(stateLabel(e));
            detected->setToolTip(ui::plainToolTip(detected->text()));
        }
        if (action) {
            action->setText(actionLabel(e));
            action->setToolTip(ui::plainToolTip(action->text()));
        }
    }
    m_updatingModel = false;
}

void BatchFileRecoveryPage::selectEntry(const int index) {
    m_selected = index;
    refresh();
}

void BatchFileRecoveryPage::setSelectedCandidate(const int candidateIndex) {
    if (busy() || m_selected < 0 || m_selected >= m_plan.entries.size()) return;
    auto& e = m_plan.entries[m_selected];
    if (e.state != BatchFileState::Ready || candidateIndex < 0 || candidateIndex >= e.candidates.size()) return;
    e.selectedCandidate = candidateIndex;
    e.convert = true;
    m_exportResult = {};
    refreshRows();
    refresh();
}

void BatchFileRecoveryPage::setBulkSelection(const bool selectAll, const bool repairedOnly) {
    if (busy()) return;
    for (auto& e : m_plan.entries) {
        if (e.state != BatchFileState::Ready) continue;
        if (!selectAll) e.convert = false;
        else if (repairedOnly) e.convert = e.hasRepair();
        else e.convert = true;
    }
    m_exportResult = {};
    refreshRows();
    refresh();
}

void BatchFileRecoveryPage::refresh() {
    const bool working = busy();
    const auto options = exportOptions();
    const bool bomSupported = !ByteEncodingAnalyzer::bom(options.outputEncoding).isEmpty();
    if (!bomSupported && options.bomPolicy == BomPolicy::Write) {
        const QSignalBlocker block(m_bomPolicy);
        m_bomPolicy->setCurrentIndex(0);
    }
    const auto validationError = BatchFileRecovery::validateExport(m_plan, exportOptions());

    m_source->setEnabled(!working);
    m_filter->setEnabled(!working);
    m_output->setEnabled(!working);
    m_newlines->setEnabled(!working);
    m_bomPolicy->setEnabled(!working);
    m_copyUnchanged->setEnabled(!working);

    const bool hasPlan = !m_plan.root.isEmpty() && m_plan.error.isEmpty() && !m_plan.cancelled;
    m_view.show(!m_directory.isEmpty(), working, hasPlan);
    m_view.options->setModified(m_source->currentIndex() != 0 || !m_filter->text().trimmed().isEmpty() || m_newlines->currentIndex() != 0
                                || m_bomPolicy->currentIndex() != 0 || !m_copyUnchanged->isChecked());
    int readyCount = 0, convertCount = 0, repairedCount = 0, otherCount = 0;
    for (const auto& e : m_plan.entries) {
        if (e.directory) continue;
        if (e.state == BatchFileState::Ready) {
            ++readyCount;
            if (e.convert) ++convertCount;
            if (e.hasRepair()) ++repairedCount;
        } else {
            ++otherCount;
        }
    }
    m_selectAll->setEnabled(!working && hasPlan && readyCount > 0);
    m_selectRepaired->setEnabled(!working && hasPlan && repairedCount > 0);
    m_deselectAll->setEnabled(!working && hasPlan && convertCount > 0);
    m_view.save->setEnabled(!working && hasPlan && validationError.isEmpty());

    m_view.path->setFullText(m_directory);
    QString status;
    m_view.summary->setText(hasPlan
        ? tr("%1 selected to convert (%2 repaired) · %3 text · %4 other").arg(convertCount).arg(repairedCount).arg(readyCount).arg(otherCount)
        : QString());

    if (m_scanning) {
        const int done = m_scanProgress ? m_scanProgress->processed.load() : 0;
        const int total = m_scanProgress ? m_scanProgress->total.load() : 0;
        const double mib = m_scanProgress ? static_cast<double>(m_scanProgress->bytes.load()) / (1024.0 * 1024.0) : 0.0;
        status = tr("Scanning and analyzing files locally: %1 / %2 entries (%3 MiB)…").arg(done).arg(total).arg(mib, 0, 'f', 1);
        m_view.progress->setVisible(true);
        m_view.progress->setRange(0, std::max(1, total));
        m_view.progress->setValue(done);
    } else if (m_exporting) {
        const int done = m_exportProgress ? m_exportProgress->processed.load() : 0;
        const int total = m_exportProgress ? m_exportProgress->total.load() : 0;
        const double mib = m_exportProgress ? static_cast<double>(m_exportProgress->bytes.load()) / (1024.0 * 1024.0) : 0.0;
        status = tr("Verifying and writing converted copy: %1 / %2 entries (%3 MiB)…").arg(done).arg(total).arg(mib, 0, 'f', 1);
        m_view.progress->setVisible(true);
        m_view.progress->setRange(0, std::max(1, total));
        m_view.progress->setValue(done);
    } else {
        m_view.progress->hide();
        if (!m_exportResult.error.isEmpty()) {
            status = m_exportResult.error + (m_exportResult.outputCreated
                ? tr(" Partial output remains at %1; choose a new destination for another attempt.").arg(m_exportResult.destination)
                : QString());
        } else if (m_exportResult.success) {
            status = tr("Created directory copy: %1 (%2 converted, %3 copied verbatim, %4 skipped). Source files were preserved.")
                .arg(m_exportResult.destination).arg(m_exportResult.convertedFiles).arg(m_exportResult.copiedFiles).arg(m_exportResult.skippedFiles);
        } else if (!m_plan.error.isEmpty()) {
            status = m_plan.error;
        } else if (m_plan.cancelled) {
            status = tr("Scan cancelled; no complete plan is available.");
        } else if (hasPlan) {
            status = tr("Scanned %1 entries (%2 MiB). Review selected files and candidates before exporting.")
                .arg(m_plan.entries.size()).arg(static_cast<double>(m_plan.totalBytes) / (1024.0 * 1024.0), 0, 'f', 1);
        } else {
            status = tr("Choose or drop a directory. Files are analyzed locally; source files are never modified.");
        }
    }

    const bool selected = m_selected >= 0 && m_selected < m_plan.entries.size();
    const BatchEntry* entry = selected ? &m_plan.entries[m_selected] : nullptr;
    m_view.frame->setStatus(status);
    for (int i = 0; i < 5; ++i) {
        const bool available = entry && entry->state == BatchFileState::Ready && i < entry->candidates.size();
        m_view.setCandidate(i, available, available && entry->selectedCandidate == i, !working, available ? candidateLabel(entry->candidates[i]) : QString(),
                            !available ? QString() : entry->candidates[i].reversible ? tr("Exact inverse verified") : tr("Partial or lossy"), available ? entry->candidates[i].score : -1);
    }

    if (!entry) {
        m_preview->clear();
        m_view.details->clear();
        return;
    }
    const auto* cand = entry->currentCandidate();
    m_preview->setPlainText(cand ? cand->preview : QString());
    QStringList details{
        tr("Relative path: %1").arg(entry->relativePath),
        tr("Status: %1 · Action: %2").arg(stateLabel(*entry), actionLabel(*entry)),
    };
    if (!entry->directory) details << tr("File size: %1").arg(formatSize(entry->size));
    if (entry->bomEncoding) details << tr("Source BOM: %1").arg(EncodingConverter::name(*entry->bomEncoding));
    if (entry->preferredEncoding) details << tr("Byte evidence prefers %1.").arg(EncodingConverter::name(*entry->preferredEncoding));
    if (cand) {
        QStringList aliases;
        for (const auto e : cand->aliases) aliases << EncodingConverter::name(e);
        if (!aliases.isEmpty()) details << tr("Equivalent encodings: %1").arg(aliases.join(QStringLiteral(", ")));
        details << tr("Decoded characters: %1 · Score: %2 / 100 · Inverse verified: %3")
            .arg(cand->characterCount).arg(cand->score, 0, 'f', 1).arg(cand->reversible ? tr("Yes") : tr("No; partial or lossy"));
        if (cand->lossy) details << tr("Lossy GBK recovery: lost bytes are marked as □ and cannot be uniquely restored locally.");
        if (cand->characterCount > cand->preview.size())
            details << tr("Preview shows the first %1 characters. Export writes the complete file.").arg(cand->preview.size());
    }
    if (entry->inverseRepairSkipped)
        details << tr("For files larger than 1 MiB, only direct encoding detection was performed.");
    details << tr("All batch processing stays offline. Source files are verified by SHA-256 before and after export.");
    m_view.details->setPlainText(details.join('\n'));
}

void BatchFileRecoveryPage::dragEnterEvent(QDragEnterEvent* event) {
    if (!droppedDirectory(event->mimeData()).isEmpty()) event->acceptProposedAction();
}

void BatchFileRecoveryPage::dropEvent(QDropEvent* event) {
    const auto path = droppedDirectory(event->mimeData());
    if (path.isEmpty()) return;
    event->acceptProposedAction();
    scanDirectory(path);
}

void BatchFileRecoveryPage::retranslate() {
    m_view.zoneText->setText(tr("Drop a folder here. Encodings are detected and mojibake in its text files is repaired; you review the result, then a converted copy of the folder is created.")
        + '\n' + tr("Limits: 1,000 entries, 32 levels, 256 MiB, 10 MiB per text file. Links are not followed."));
    m_view.list.title->setText(tr("Files"));
    m_view.entry.title->setText(tr("Selected file"));
    m_view.options->setTitle(tr("Scan and export options"));
    ui::setButtonText(m_view.open, tr("Choose directory"));
    m_view.other->setText(tr("Choose another"));
    m_view.rescan->setText(tr("Scan again"));
    m_view.cancel->setText(tr("Cancel"));
    m_sourceLabel->setText(tr("Source encoding"));
    m_source->setItemText(0, tr("Automatic comparison"));
    m_filterLabel->setText(tr("Extensions"));
    m_filter->setPlaceholderText(tr("e.g. txt, md, csv (empty = all text files)"));
    m_selectAll->setText(tr("Select all text"));
    m_selectRepaired->setText(tr("Select repaired only"));
    m_deselectAll->setText(tr("Deselect all"));
    m_view.model->setHorizontalHeaderLabels({tr("File / Folder"), tr("Detected encoding / repair"), tr("Action"), tr("Size")});
    m_preview->setPlaceholderText(tr("Select a scanned text file to inspect its decoded preview."));
    m_outputLabel->setText(tr("Output encoding"));
    m_newlineLabel->setText(tr("Output newlines"));
    m_newlines->setItemText(0, tr("Preserve original"));
    m_newlines->setItemText(1, QStringLiteral("LF"));
    m_newlines->setItemText(2, QStringLiteral("CRLF"));
    m_bomLabel->setText(tr("BOM"));
    m_bomPolicy->setItemText(0, tr("Preserve source BOM"));
    m_bomPolicy->setItemText(1, tr("No BOM"));
    m_bomPolicy->setItemText(2, tr("Write BOM"));
    m_copyUnchanged->setText(tr("Copy non-converted files verbatim"));
    ui::setButtonText(m_view.save, tr("Create converted directory copy…"));
    refreshRows();
    refresh();
}

void BatchFileRecoveryPage::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) retranslate();
}
