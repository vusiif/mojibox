#include "ExifPage.h"
#include "ExifEngine.h"
#include "ImageIoHelpers.h"
#include "ImagePreviewHelpers.h"
#include "PictureControls.h"
#include "fun_progress/FunProgressBar.h"

#include <ElaLineEdit.h>
#include <ElaPushButton.h>

#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

namespace exif_tool {

namespace {

QString formatBytes(qint64 bytes) {
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    if (bytes < 1024 * 1024 * 1024) return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
    return QString("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

QFrame* makeDropHint(QWidget* parent, QLabel*& text) {
    auto* frame = new QFrame(parent);
    frame->setProperty("tbDropZone", true);
    frame->setMinimumHeight(140);
    auto* layout = new QVBoxLayout(frame);
    text = ui::label({}, ui::kBodySize, ui::Tone::Secondary, frame);
    text->setAlignment(Qt::AlignCenter);
    text->setWordWrap(true);
    layout->addWidget(text);
    return frame;
}

} // namespace

ExifPage::ExifPage(QWidget* parent)
    : ToolPage(parent),
      m_inspectJob(this, [this](const Inspected& inspected) { showInspected(inspected); }),
      m_addJob(this, [this](const QList<ExifMetadata>& found) { showAdded(found); }),
      m_stripJob(this, [this](const StripResult& result) { showStripped(result); }),
      m_batchJob(this, [this](const QList<StripResult>& results) { showBatchResults(results); })
{
    setObjectName("exifPage");
    setAcceptDrops(true);
    m_frame = new ui::ToolFrame(this);
    m_frame->status()->setTextFormat(Qt::PlainText);

    setupSingleMode(m_frame->addMode("exifSingleMode"));
    setupBatchMode(m_frame->addMode("exifBatchMode"));

    const auto action = [this](const char* name) {
        auto* button = new ElaPushButton(this);
        button->setObjectName(name);
        ui::primaryButton(button);
        m_frame->addFooterButton(button);
        return button;
    };
    m_progress = new ui::FunProgressBar(this);
    m_progress->setObjectName("exifProgress");
    m_progress->setTextVisible(false);
    m_progress->hide();
    m_frame->addProgress(m_progress);
    m_cancelBtn = ui::flatButton(this, "exifCancel", ElaIconType::None, ui::FlatKind::Outline);
    m_frame->addFooterButton(m_cancelBtn);
    connect(m_cancelBtn, &QPushButton::clicked, this, [this] { if (m_cancel) m_cancel->store(true); });
    m_progressPoll.setInterval(150);
    connect(&m_progressPoll, &QTimer::timeout, this, [this] { m_progress->setValue(m_handled->load()); });
    m_stripSingleBtn = action("exifStripSingleBtn");
    m_runBatchBtn = action("exifRunBatchBtn");
    connect(m_stripSingleBtn, &ElaPushButton::clicked, this, &ExifPage::onStripSingleImage);
    connect(m_runBatchBtn, &ElaPushButton::clicked, this, &ExifPage::onRunBatchStrip);
    m_frame->onModeChanged = [this](int) { refreshFooter(); };

    retranslate();
    refreshFooter();
}

ExifPage::~ExifPage()
{
    if (m_cancel) m_cancel->store(true);  // the jobs wait for the picture at hand
}

QList<ToolPage::Unfinished> ExifPage::unfinished() const
{
    if (!writing()) return {};
    return {{tr("Clean copies are still being written. Closing finishes the picture at hand and leaves out the rest."), true}};
}

void ExifPage::setupSingleMode(QVBoxLayout* layout)
{
    auto* content = m_frame->content();
    auto* fileRow = new QHBoxLayout;
    fileRow->setSpacing(8);
    m_pathEdit = new ElaLineEdit(content);
    m_pathEdit->setObjectName("exifPathEdit");
    m_pathEdit->setReadOnly(true);
    m_browseBtn = ui::flatButton(content, "exifBrowseBtn", ElaIconType::FolderOpen);
    fileRow->addWidget(m_pathEdit, 1);
    fileRow->addWidget(m_browseBtn);
    layout->addLayout(fileRow);
    m_dropHint = makeDropHint(content, m_dropText);
    layout->addWidget(m_dropHint, 1);

    m_details = new QWidget(content);
    auto* details = new QVBoxLayout(m_details);
    details->setContentsMargins(0, 0, 0, 0);
    details->setSpacing(12);

    m_previewImage = new QLabel(m_details);
    m_previewImage->setObjectName("exifPreviewImage");
    m_previewImage->setAlignment(Qt::AlignCenter);
    m_previewImage->setFixedHeight(184);
    m_previewImage->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    image_common::styleThumbnailPreview(m_previewImage);
    auto* previewBox = new QWidget(m_details);
    auto* previewLayout = new QVBoxLayout(previewBox);
    previewLayout->setContentsMargins(0, 0, 0, 0);
    previewLayout->addWidget(m_previewImage);
    previewLayout->addStretch();

    auto* factBox = new QWidget(m_details);
    m_factForm = ui::makeForm();
    m_factForm->setContentsMargins(0, 0, 0, 0);
    factBox->setLayout(m_factForm);
    for (int id = 0; id < FactCount; ++id) {
        auto& fact = m_facts[id];
        fact.name = ui::label({}, ui::kBodySize, ui::Tone::Secondary, factBox);
        fact.value = ui::valueLabel(factBox);
        fact.value->setTextFormat(Qt::PlainText);
        fact.value->setWordWrap(true);
        m_factForm->addRow(fact.name, fact.value);
        if (id != Location) continue;
        m_gpsActions = new QWidget(factBox);
        auto* row = new QHBoxLayout(m_gpsActions);
        row->setContentsMargins(0, 0, 0, 0);
        m_copyGpsBtn = ui::flatButton(m_gpsActions, "exifCopyGps", ElaIconType::Copy, ui::FlatKind::Outline);
        m_openMapBtn = ui::flatButton(m_gpsActions, "exifOpenMap", ElaIconType::LocationDot, ui::FlatKind::Outline);
        row->addWidget(m_copyGpsBtn);
        row->addWidget(m_openMapBtn);
        row->addStretch();
        m_factForm->addRow(QString(), m_gpsActions);
    }
    m_frame->addSplit(details, {{previewBox, 2}, {factBox, 3}}, 0);

    m_raw = ui::makePane(m_details);
    m_rawFilterEdit = new ElaLineEdit(m_raw.widget);
    m_rawFilterEdit->setObjectName("exifRawFilter");
    m_rawFilterEdit->setMinimumWidth(120);
    m_rawFilterEdit->setMaximumWidth(240);
    m_raw.header->addWidget(m_rawFilterEdit);
    m_rawTable = new QTableWidget(0, 2, m_raw.widget);
    m_rawTable->setObjectName("exifRawTable");
    ui::styleTableWidget(m_rawTable);
    m_rawTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_rawTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_rawTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_rawTable->setMinimumHeight(160);
    m_raw.body->addWidget(m_rawTable, 1);
    details->addWidget(m_raw.widget, 1);
    m_details->hide();
    layout->addWidget(m_details, 1);

    connect(m_browseBtn, &QPushButton::clicked, this, &ExifPage::onBrowseSingleImage);
    connect(m_copyGpsBtn, &QPushButton::clicked, this, [this] { m_frame->copy(m_currentMeta.gps.formattedCoordinates()); });
    connect(m_openMapBtn, &QPushButton::clicked, this, &ExifPage::onOpenMap);
    connect(m_rawFilterEdit, &ElaLineEdit::textChanged, this, &ExifPage::onFilterRawTags);
}

void ExifPage::setupBatchMode(QVBoxLayout* layout)
{
    m_batch = ui::makePane(m_frame->content());
    m_addBatchBtn = ui::flatButton(m_batch.widget, "exifAddBatch", ElaIconType::Plus);
    m_clearBatchBtn = ui::flatButton(m_batch.widget, "exifClearBatch");
    m_batch.header->addWidget(m_addBatchBtn);
    m_batch.header->addWidget(m_clearBatchBtn);
    m_batchDropHint = makeDropHint(m_batch.widget, m_batchDropText);
    m_batch.body->addWidget(m_batchDropHint, 1);
    m_batchTable = new QTableWidget(0, 6, m_batch.widget);
    m_batchTable->setObjectName("exifBatchTable");
    ui::styleTableWidget(m_batchTable);
    m_batchTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_batchTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_batchTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_batchTable->horizontalHeader()->setMinimumSectionSize(60);
    m_batchTable->setMinimumHeight(160);
    m_batchTable->hide();
    m_batch.body->addWidget(m_batchTable, 1);
    layout->addWidget(m_batch.widget, 1);

    auto* destinationRow = new QHBoxLayout;
    destinationRow->setSpacing(8);
    m_batchDirLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_frame->content());
    m_batchOutputDirEdit = new ElaLineEdit(m_frame->content());
    m_batchOutputDirEdit->setObjectName("exifBatchOutputDirEdit");
    m_batchOutputDirEdit->setReadOnly(true);
    m_batchOutputDirEdit->setClearButtonEnabled(true);
    m_browseBatchDirBtn = ui::flatButton(m_frame->content(), "exifBatchBrowse", ElaIconType::FolderOpen);
    destinationRow->addWidget(m_batchDirLabel);
    destinationRow->addWidget(m_batchOutputDirEdit, 1);
    destinationRow->addWidget(m_browseBatchDirBtn);
    layout->addLayout(destinationRow);

    connect(m_addBatchBtn, &QPushButton::clicked, this, &ExifPage::onAddBatchFiles);
    connect(m_clearBatchBtn, &QPushButton::clicked, this, &ExifPage::onClearBatch);
    connect(m_browseBatchDirBtn, &QPushButton::clicked, this, &ExifPage::onBrowseBatchDir);
}

void ExifPage::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void ExifPage::dropEvent(QDropEvent* event)
{
    const auto paths = image_common::localFiles(event->mimeData());
    if (paths.isEmpty()) return;

    if (m_frame->currentMode() == Batch || paths.size() > 1) {
        m_frame->setCurrentMode(Batch);
        addBatchFiles(paths);
    } else {
        inspect(paths.first());
    }
    event->acceptProposedAction();
}

void ExifPage::onBrowseSingleImage()
{
    const QString filter = tr("Images (*.jpg *.jpeg *.png *.webp *.tif *.tiff);;All Files (*.*)");
    if (const QString path = QFileDialog::getOpenFileName(this, tr("Select Image to Inspect"), QString(), filter); !path.isEmpty()) inspect(path);
}

void ExifPage::inspect(const QString& path)
{
    m_pathEdit->setText(path);
    m_currentMeta = {};
    m_details->hide();
    // Decoded at preview size, so a large photo is not held in memory.
    m_inspectJob.run([path] { return Inspected{ExifEngine::parse(path), image_common::loadScaledImage(path, QSize(300, 176))}; });
    refreshFooter();
}

void ExifPage::showInspected(const Inspected& inspected)
{
    m_currentMeta = inspected.meta;
    m_dropHint->setVisible(!m_currentMeta.isValid);
    m_details->setVisible(m_currentMeta.isValid);
    refreshFooter();
    if (!m_currentMeta.isValid) {
        m_frame->setStatus(tr("This file cannot be read as a picture."), ui::Tone::Danger);
        return;
    }

    m_previewImage->setPixmap(QPixmap::fromImage(inspected.preview));
    refreshFacts();
    m_rawFilterEdit->clear();
    onFilterRawTags(QString());
}

void ExifPage::refreshFacts()
{
    if (!m_currentMeta.isValid) return;
    const auto& meta = m_currentMeta;
    if (m_previewImage->pixmap().isNull()) m_previewImage->setText(tr("No Preview Available"));

    QStringList exposure;
    for (const auto& value : {meta.camera.exposureTime, meta.camera.fNumber, meta.camera.iso, meta.camera.focalLength})
        if (!value.isEmpty()) exposure << value;
    const auto show = [this](const FactId id, const QString& value) {
        m_facts[id].value->setText(value);
        m_factForm->setRowVisible(m_facts[id].value, !value.isEmpty());
    };
    show(File, QString("%1  ·  %2 × %3  ·  %4").arg(meta.fileFormat).arg(meta.width).arg(meta.height).arg(formatBytes(meta.fileSizeBytes)));
    show(Location, meta.gps.hasGps ? meta.gps.formattedCoordinates() : tr("Not in this picture"));
    ui::setTone(m_facts[Location].value, meta.gps.hasGps ? ui::Tone::Danger : ui::Tone::Success);
    m_factForm->setRowVisible(m_gpsActions, meta.gps.hasGps);
    show(Altitude, meta.gps.hasGps && meta.gps.hasAltitude ? tr("%1 m").arg(meta.gps.altitude, 0, 'f', 1) : QString());
    show(GpsTime, meta.gps.hasGps ? meta.gps.timestamp : QString());
    show(Device, meta.camera.deviceDescription());
    show(Lens, meta.camera.lensModel);
    show(Exposure, exposure.join("  ·  "));
    show(Software, meta.camera.software);
    show(Taken, meta.timestamps.dateTimeOriginal);
    show(Digitized, meta.timestamps.dateTimeDigitized);
    show(Modified, meta.timestamps.dateTime);
}

void ExifPage::onFilterRawTags(const QString& keyword)
{
    m_rawTable->setRowCount(0);
    const QString wanted = keyword.trimmed();
    for (auto it = m_currentMeta.rawTags.constBegin(); it != m_currentMeta.rawTags.constEnd(); ++it) {
        if (!it.key().contains(wanted, Qt::CaseInsensitive) && !it.value().contains(wanted, Qt::CaseInsensitive)) continue;
        const int row = m_rawTable->rowCount();
        m_rawTable->insertRow(row);
        auto* name = new QTableWidgetItem(it.key());
        name->setFont(ui::monoFont(ui::kNoteSize, true));
        m_rawTable->setItem(row, 0, name);
        m_rawTable->setItem(row, 1, new QTableWidgetItem(it.value()));
    }
}

void ExifPage::onOpenMap()
{
    if (m_currentMeta.gps.hasGps) QDesktopServices::openUrl(QUrl(m_currentMeta.gps.mapsUrl()));
}

void ExifPage::onStripSingleImage()
{
    if (m_currentMeta.filePath.isEmpty() || writing()) return;

    const QFileInfo source(m_currentMeta.filePath);
    const QString defaultOut = source.dir().filePath(source.completeBaseName() + "_clean." + source.suffix());
    const QString savePath = QFileDialog::getSaveFileName(this, tr("Save a copy without metadata"), defaultOut,
        QString("Images (*.%1);;All Files (*.*)").arg(source.suffix()), nullptr, QFileDialog::DontConfirmOverwrite);
    if (savePath.isEmpty()) return;

    m_stripPath = savePath;
    m_stripJob.run([from = m_currentMeta.filePath, savePath] { return ExifEngine::strip(from, savePath); });
    refreshFooter();
}

void ExifPage::showStripped(const StripResult& res)
{
    refreshFooter();
    if (res.success) m_frame->setStatus(tr("Saved to %1, %2 smaller").arg(m_stripPath, formatBytes(res.originalBytes - res.strippedBytes)), ui::Tone::Success);
    else m_frame->setStatus(tr("Metadata could not be removed: %1").arg(res.errorMessage), ui::Tone::Danger);
}

void ExifPage::onAddBatchFiles()
{
    const QString filter = tr("Images (*.jpg *.jpeg *.png *.webp *.tif *.tiff);;All Files (*.*)");
    addBatchFiles(QFileDialog::getOpenFileNames(this, tr("Select pictures to clean"), QString(), filter));
}

void ExifPage::addBatchFiles(const QStringList& paths)
{
    if (m_batchJob.busy()) return;  // its results go by the rows of the list
    for (const auto& path : paths)
        if (!path.isEmpty() && !m_toAdd.contains(path) && std::ranges::none_of(m_batchRows, [&path](const BatchRow& row) { return row.path == path; }))
            m_toAdd << path;
    if (m_toAdd.isEmpty()) return;
    // Pictures added in the meantime are read together with the ones before.
    m_addJob.run([paths = m_toAdd] {
        QList<ExifMetadata> found;
        for (const auto& path : paths) found << ExifEngine::parse(path);
        return found;
    });
    refreshFooter();
}

void ExifPage::showAdded(const QList<ExifMetadata>& found)
{
    const auto paths = std::exchange(m_toAdd, {});
    for (qsizetype i = 0; i < paths.size() && i < found.size(); ++i) {
        const auto& path = paths[i];
        const auto& meta = found[i];
        const auto device = meta.camera.deviceDescription();
        const int row = m_batchTable->rowCount();
        m_batchTable->insertRow(row);
        int column = 0;
        for (const auto& text : {QFileInfo(path).fileName(), meta.fileFormat, formatBytes(meta.fileSizeBytes), QString(), device.isEmpty() ? QString("-") : device, QString()})
            m_batchTable->setItem(row, column++, new QTableWidgetItem(text));
        m_batchTable->item(row, 0)->setToolTip(ui::plainToolTip(path));
        m_batchRows.append({.path = path, .hasGps = meta.gps.hasGps});
        m_batchLastSuccessCount = -1;
    }
    refreshBatch();
    refreshFooter();
}

void ExifPage::onClearBatch()
{
    m_addJob.drop();
    m_toAdd.clear();
    m_batchRows.clear();
    m_batchLastSuccessCount = -1;
    m_batchTable->setRowCount(0);
    refreshBatch();
    refreshFooter();
}

void ExifPage::onBrowseBatchDir()
{
    if (const QString dir = QFileDialog::getExistingDirectory(this, tr("Choose Batch Output Directory")); !dir.isEmpty()) m_batchOutputDirEdit->setText(dir);
}

void ExifPage::onRunBatchStrip()
{
    if (m_batchRows.isEmpty() || m_addJob.busy() || writing()) return;

    QStringList paths;
    for (const auto& row : m_batchRows) paths << row.path;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_handled = std::make_shared<std::atomic_int>(0);
    m_progress->setRange(0, static_cast<int>(paths.size()));
    m_progress->setValue(0);
    m_progressPoll.start();
    m_batchJob.run([paths, dir = m_batchOutputDirEdit->text().trimmed(), cancel = m_cancel, handled = m_handled] {
        return ExifEngine::batchStrip(paths, dir, cancel.get(), handled.get());
    });
    refreshFooter();
}

void ExifPage::showBatchResults(const QList<StripResult>& results)
{
    m_progressPoll.stop();
    m_batchLastSuccessCount = 0;
    for (int row = 0; row < results.size() && row < m_batchRows.size(); ++row) {
        const auto& res = results.at(row);
        if (res.success) ++m_batchLastSuccessCount;
        m_batchRows[row].status = res.success ? BatchRow::Status::Stripped : BatchRow::Status::Failed;
        m_batchRows[row].savedBytes = res.success ? res.originalBytes - res.strippedBytes : 0;
        m_batchTable->item(row, 5)->setToolTip(ui::plainToolTip(res.success ? res.outputPath : res.errorMessage));
    }
    refreshBatch();
    refreshFooter();
}

void ExifPage::refreshBatch()
{
    const bool any = !m_batchRows.isEmpty();
    m_batchDropHint->setVisible(!any);
    m_batchTable->setVisible(any);
    m_clearBatchBtn->setVisible(any);
    for (int row = 0; row < m_batchRows.size() && row < m_batchTable->rowCount(); ++row) {
        const auto& state = m_batchRows.at(row);
        m_batchTable->item(row, 3)->setText(state.hasGps ? tr("Yes") : tr("No"));
        m_batchTable->item(row, 5)->setText(state.status == BatchRow::Status::Ready ? tr("Ready")
            : state.status == BatchRow::Status::Failed ? tr("Failed") : tr("Cleaned, %1 smaller").arg(formatBytes(state.savedBytes)));
    }
}

void ExifPage::refreshFooter()
{
    const bool batch = m_frame->currentMode() == Batch;
    const bool cleaning = m_batchJob.busy();
    m_stripSingleBtn->setVisible(!batch);
    m_stripSingleBtn->setEnabled(m_currentMeta.isValid && !writing());
    m_runBatchBtn->setVisible(batch && !cleaning);
    m_runBatchBtn->setEnabled(!m_batchRows.isEmpty() && !m_addJob.busy() && !writing());
    m_cancelBtn->setVisible(cleaning);
    m_progress->setVisible(cleaning);
    m_addBatchBtn->setEnabled(!cleaning);
    m_clearBatchBtn->setEnabled(!cleaning);
    if (writing()) m_frame->setStatus(tr("Writing the clean copies..."));
    else if (batch ? m_addJob.busy() : m_inspectJob.busy()) m_frame->setStatus(tr("Reading the pictures..."));
    else if (!batch || m_batchRows.isEmpty()) m_frame->setStatus({});
    else if (m_batchLastSuccessCount < 0) m_frame->setStatus(tr("%1 pictures").arg(m_batchRows.size()));
    else m_frame->setStatus(tr("%1 of %2 pictures cleaned").arg(m_batchLastSuccessCount).arg(m_batchRows.size()),
                            m_batchLastSuccessCount == m_batchRows.size() ? ui::Tone::Success : ui::Tone::Danger);
}

void ExifPage::retranslate()
{
    m_frame->setTitle(tr("Image Metadata"), tr("Shows the camera data, dates and place stored in a picture, and saves copies without them. The picture itself is not compressed again and the original stays as it is."));
    m_frame->setModeText(Single, tr("One picture"));
    m_frame->setModeText(Batch, tr("Many pictures"));

    m_pathEdit->setPlaceholderText(tr("Choose a picture or drop one here"));
    m_browseBtn->setText(tr("Browse..."));
    m_dropText->setText(tr("Drop a JPEG, PNG, WebP or TIFF picture here"));
    const QString names[FactCount]{tr("File"), tr("Place"), tr("Altitude"), tr("Satellite time"), tr("Device"), tr("Lens"),
                                   tr("Exposure"), tr("Software"), tr("Taken"), tr("Digitized"), tr("Modified")};
    for (int id = 0; id < FactCount; ++id) m_facts[id].name->setText(names[id]);
    m_copyGpsBtn->setText(tr("Copy"));
    m_openMapBtn->setText(tr("Open in Google Maps"));
    m_openMapBtn->setToolTip(tr("Opens the browser and sends these coordinates to Google."));
    m_raw.title->setText(tr("All metadata"));
    m_rawFilterEdit->setPlaceholderText(tr("Filter metadata tags..."));
    m_rawTable->setHorizontalHeaderLabels({tr("Tag Name"), tr("Tag Value")});
    ui::setButtonText(m_stripSingleBtn, tr("Save Clean Copy..."));

    m_batch.title->setText(tr("Pictures"));
    m_addBatchBtn->setText(tr("Add Images..."));
    m_clearBatchBtn->setText(tr("Clear"));
    m_cancelBtn->setText(tr("Cancel"));
    m_batchDropText->setText(tr("Drop pictures here"));
    m_batchDirLabel->setText(tr("Save to"));
    m_batchOutputDirEdit->setPlaceholderText(tr("Default: Same folder with _clean suffix"));
    m_browseBatchDirBtn->setText(tr("Browse..."));
    m_batchTable->setHorizontalHeaderLabels({tr("File Name"), tr("Format"), tr("Size"), tr("Has a place"), tr("Device"), tr("Status")});
    ui::setButtonText(m_runBatchBtn, tr("Save Clean Copies"));

    refreshFacts();
    refreshBatch();
    refreshFooter();
}

} // namespace exif_tool
