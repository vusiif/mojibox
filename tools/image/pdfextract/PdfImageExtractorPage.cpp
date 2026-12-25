#include "PdfImageExtractorPage.h"
#include "PdfImageExtractor.h"
#include "../common/ImagePreviewHelpers.h"

#include <ElaCheckBox.h>
#include <ElaPushButton.h>
#include <ElaLineEdit.h>
#include <ElaSpinBox.h>
#include "fun_progress/FunProgressBar.h"

#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QFileInfo>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFrame>
#include <QMimeData>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QtAlgorithms>
#include <algorithm>
#include <utility>
#include <QtConcurrentRun>

namespace pdfextract {

namespace {

class ImageCardWidget : public QWidget {
    Q_OBJECT
public:
    static constexpr int Width = 164;

    ImageCardWidget(const ImageEntry& entry,
                    const std::function<void(bool)>& onToggled,
                    const std::function<void()>& onCopyRequested,
                    QWidget* parent = nullptr)
        : QWidget(parent), m_onToggled(onToggled), m_onCopyRequested(onCopyRequested) {
        setObjectName("pdfImageCard");
        setFixedWidth(Width);
        setContextMenuPolicy(Qt::CustomContextMenu);

        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        auto* frame = new QFrame(this);
        ui::styleCard(frame);
        outer->addWidget(frame);

        auto* layout = new QVBoxLayout(frame);
        layout->setContentsMargins(8, 8, 8, 8);
        layout->setSpacing(4);

        // Header with Checkbox and Page Badge
        auto* headerLayout = new QHBoxLayout;
        m_checkBox = new ElaCheckBox(frame);
        m_checkBox->setAccessibleName(tr("P.%1").arg(entry.pageNumber));
        m_checkBox->setChecked(entry.selected);
        connect(m_checkBox, &ElaCheckBox::toggled, this, [this](bool checked) {
            if (m_onToggled) m_onToggled(checked);
        });

        auto* pageLabel = ui::label(tr("P.%1").arg(entry.pageNumber), 9, ui::Tone::Secondary, frame);

        headerLayout->addWidget(m_checkBox);
        headerLayout->addStretch();
        headerLayout->addWidget(pageLabel);
        layout->addLayout(headerLayout);

        // Thumbnail Preview
        auto* thumbnail = new QLabel(frame);
        thumbnail->setFixedSize(144, 108);
        thumbnail->setAlignment(Qt::AlignCenter);
        image_common::styleThumbnailPreview(thumbnail);

        if (!entry.thumbnail.isNull()) {
            thumbnail->setPixmap(QPixmap::fromImage(
                entry.thumbnail.scaled(140, 104, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        } else {
            thumbnail->setText(tr("No Preview"));
        }
        layout->addWidget(thumbnail, 0, Qt::AlignCenter);

        // Dimensions and Format info
        auto* infoLabel = ui::label(QStringLiteral("%1 × %2  %3")
                                         .arg(entry.width)
                                         .arg(entry.height)
                                         .arg(entry.formatName),
                                     9, ui::Tone::Primary, frame);
        infoLabel->setAlignment(Qt::AlignCenter);
        infoLabel->setWordWrap(true);
        layout->addWidget(infoLabel);

        connect(this, &QWidget::customContextMenuRequested, this, &ImageCardWidget::showContextMenu);
    }

    void setSelectedState(bool selected) {
        const QSignalBlocker blocker(m_checkBox);
        m_checkBox->setChecked(selected);
    }

private slots:
    void showContextMenu(const QPoint& pos) {
        QMenu menu(this);
        auto* copyAction = menu.addAction(tr("Copy Full Image to Clipboard"));
        connect(copyAction, &QAction::triggered, this, [this] {
            if (m_onCopyRequested) m_onCopyRequested();
        });
        menu.exec(mapToGlobal(pos));
    }

private:
    ElaCheckBox* m_checkBox = nullptr;
    std::function<void(bool)> m_onToggled;
    std::function<void()> m_onCopyRequested;
};

} // namespace

PdfImageExtractorPage::PdfImageExtractorPage(QWidget* parent)
    : ToolPage(parent) {
    setObjectName("pdfImageExtractorPage");
    setAcceptDrops(true);

    m_frame = new ui::ToolFrame(this);
    auto* content = m_frame->content();
    m_pathLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, content);
    m_pathLabel->setWordWrap(false);
    m_pathEdit = new ElaLineEdit(content);
    m_pathEdit->setObjectName("pdfPathEdit");
    m_browseBtn = ui::flatButton(content, "pdfBrowseBtn", ElaIconType::FolderOpen);
    auto* input = new QHBoxLayout;
    input->setSpacing(8);
    input->addWidget(m_pathLabel);
    input->addWidget(m_pathEdit, 1);
    input->addWidget(m_browseBtn);
    m_frame->body()->addLayout(input);
    m_minDimLabel = ui::label({}, ui::kBodySize, ui::Tone::Primary, content);
    m_minDimLabel->setWordWrap(false);
    m_minDimSpin = new ElaSpinBox(content);
    m_minDimSpin->setRange(1, 4096);
    m_minDimSpin->setValue(32);
    m_minDimSpin->setSuffix(QStringLiteral(" px"));
    m_minDimLabel->setBuddy(m_minDimSpin);
    auto* filter = new QHBoxLayout;
    filter->setSpacing(8);
    filter->addWidget(m_minDimLabel);
    filter->addWidget(m_minDimSpin);
    filter->addStretch();
    m_frame->body()->addLayout(filter);

    m_images = ui::makePane(content);
    m_selectAllBtn = ui::flatButton(m_images.widget, "pdfSelectAllBtn");
    m_selectNoneBtn = ui::flatButton(m_images.widget, "pdfSelectNoneBtn");
    m_invertSelectBtn = ui::flatButton(m_images.widget, "pdfInvertBtn");
    m_clearBtn = ui::flatButton(m_images.widget, "pdfClearBtn");
    for (auto* button : {m_selectAllBtn, m_selectNoneBtn, m_invertSelectBtn, m_clearBtn}) m_images.header->addWidget(button);
    m_empty = new QFrame(m_images.widget);
    m_empty->setProperty("tbDropZone", true);
    m_empty->setMinimumHeight(140);
    auto* emptyLayout = new QVBoxLayout(m_empty);
    m_emptyLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_empty);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    emptyLayout->addWidget(m_emptyLabel);
    m_images.body->addWidget(m_empty, 1);
    m_gridContainer = new QWidget(m_images.widget);
    m_gridLayout = new QGridLayout(m_gridContainer);
    m_gridLayout->setObjectName("pdfGalleryLayout");
    m_gridLayout->setContentsMargins(0, 0, 0, 0);
    m_gridLayout->setSpacing(12);
    m_gridLayout->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_images.body->addWidget(m_gridContainer, 1);
    m_frame->body()->addWidget(m_images.widget, 1);
    m_galleryViewport = findChild<QScrollArea*>(QString(), Qt::FindDirectChildrenOnly)->viewport();
    m_galleryViewport->installEventFilter(this);

    m_progressBar = new ui::FunProgressBar(this);
    m_progressBar->hide();
    m_frame->addProgress(m_progressBar);
    m_frame->status()->setTextFormat(Qt::PlainText);
    m_frame->status()->setObjectName("pdfStatusLabel");
    m_cancelBtn = ui::flatButton(this, "pdfCancelBtn", ElaIconType::None, ui::FlatKind::Outline);
    m_scanBtn = new ElaPushButton(this);
    m_scanBtn->setObjectName("pdfScanBtn");
    ui::primaryButton(m_scanBtn);
    m_exportBtn = new ElaPushButton(this);
    m_exportBtn->setObjectName("pdfExportBtn");
    ui::primaryButton(m_exportBtn);
    m_frame->addFooterButton(m_cancelBtn);
    m_frame->addFooterButton(m_scanBtn);
    m_frame->addFooterButton(m_exportBtn);

    connect(m_pathEdit, &ElaLineEdit::textChanged, this, &PdfImageExtractorPage::refreshControls);
    connect(m_minDimSpin, &ElaSpinBox::valueChanged, this, &PdfImageExtractorPage::refreshControls);
    connect(m_browseBtn, &QPushButton::clicked, this, &PdfImageExtractorPage::chooseFile);
    connect(m_scanBtn, &ElaPushButton::clicked, this, &PdfImageExtractorPage::startScan);
    connect(m_cancelBtn, &QPushButton::clicked, this, &PdfImageExtractorPage::cancelOperation);
    connect(m_clearBtn, &QPushButton::clicked, this, &PdfImageExtractorPage::clearAll);
    connect(m_selectAllBtn, &QPushButton::clicked, this, [this] { selectAll(true); });
    connect(m_selectNoneBtn, &QPushButton::clicked, this, [this] { selectAll(false); });
    connect(m_invertSelectBtn, &QPushButton::clicked, this, &PdfImageExtractorPage::invertSelection);
    connect(m_exportBtn, &ElaPushButton::clicked, this, &PdfImageExtractorPage::exportSelected);

    connect(&m_scanWatcher, &QFutureWatcher<ScanResult>::finished, this, &PdfImageExtractorPage::onScanFinished);
    connect(&m_exportWatcher, &QFutureWatcher<ExtractionResult>::finished, this, &PdfImageExtractorPage::onExportFinished);
    connect(&m_copyWatcher, &QFutureWatcher<CopyResult>::finished, this, &PdfImageExtractorPage::onCopyFinished);

    retranslate();
}

PdfImageExtractorPage::~PdfImageExtractorPage() {
    cancelOperation();
    m_scanWatcher.waitForFinished();
    m_exportWatcher.waitForFinished();
    m_copyWatcher.waitForFinished();
}

QList<ToolPage::Unfinished> PdfImageExtractorPage::unfinished() const {
    if (m_isExporting) return {{tr("Pictures are still being exported. The export will stop halfway; those already written stay."), true}};
    return {};
}

void PdfImageExtractorPage::onDeactivated() {
    cancelOperation();
}

void PdfImageExtractorPage::retranslate() {
    m_frame->setTitle(tr("PDF Image Extractor"), tr("Finds the pictures embedded in a PDF and saves them in their original resolution. Right-click a picture to copy it. A PDF can also be dropped on this page."));
    m_pathLabel->setText(tr("PDF file"));
    m_pathEdit->setPlaceholderText(tr("Select or drop a PDF file here..."));
    m_browseBtn->setText(tr("Browse..."));
    m_minDimLabel->setText(tr("Skip pictures smaller than"));
    m_images.title->setText(tr("Pictures"));
    m_emptyLabel->setText(tr("The pictures of the PDF appear here"));
    m_selectAllBtn->setText(tr("Select All"));
    m_selectNoneBtn->setText(tr("Select None"));
    m_invertSelectBtn->setText(tr("Invert selection"));
    m_clearBtn->setText(tr("Clear"));
    m_cancelBtn->setText(tr("Cancel"));
    ui::setButtonText(m_scanBtn, tr("Scan Images"));
    refreshControls();
}

void PdfImageExtractorPage::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        const auto urls = event->mimeData()->urls();
        if (!urls.isEmpty() && urls.first().toLocalFile().endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive)) {
            event->acceptProposedAction();
        }
    }
}

void PdfImageExtractorPage::dropEvent(QDropEvent* event) {
    const auto urls = event->mimeData()->urls();
    if (!urls.isEmpty()) {
        const QString path = urls.first().toLocalFile();
        if (path.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive)) {
            m_pathEdit->setText(path);
            startScan();
            event->acceptProposedAction();
        }
    }
}

bool PdfImageExtractorPage::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_galleryViewport && event->type() == QEvent::Resize) {
        layoutGallery(static_cast<QResizeEvent*>(event)->size().width());
    }
    return ToolPage::eventFilter(watched, event);
}

void PdfImageExtractorPage::chooseFile() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Select PDF File"), {}, tr("PDF Documents (*.pdf)"));
    if (!path.isEmpty()) {
        m_pathEdit->setText(path);
        startScan();
    }
}

void PdfImageExtractorPage::startScan() {
    const QString path = m_pathEdit->text().trimmed();
    if (path.isEmpty() || !QFile::exists(path)) {
        m_frame->setStatus(tr("Please select a valid PDF file."), ui::Tone::Danger);
        return;
    }

    if (m_isScanning || m_isExporting) return;

    // Clear previous results before creating the new cancellation token.
    clearAll();
    m_currentPdfPath = path;
    m_scannedMinimum = m_minDimSpin->value();
    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    m_isScanning = true;

    m_pathEdit->setText(path);

    m_progressBar->setVisible(true);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_frame->setStatus(tr("Analyzing PDF pages and extracting image streams..."));
    refreshControls();

    ScanOptions options;
    options.minWidth = m_minDimSpin->value();
    options.minHeight = m_minDimSpin->value();

    const auto cancelToken = m_cancelToken;
    const quint64 opGen = ++m_operationGeneration;
    QPointer<PdfImageExtractorPage> self(this);
    ProgressCallback progress = [self, opGen, cancelToken](int current, int total, const QString& status) {
        if (cancelToken && cancelToken->load()) return;
        QMetaObject::invokeMethod(self, [self, opGen, current, total, status]() {
            if (!self || self->m_operationGeneration != opGen || !self->m_isScanning) return;
            if (total > 0) {
                self->m_progressBar->setRange(0, total);
                self->m_progressBar->setValue(current);
            }
            if (!status.isEmpty()) {
                self->m_frame->setStatus(status);
            }
        }, Qt::QueuedConnection);
    };

    auto future = QtConcurrent::run([path, options, cancelToken, progress] {
        return PdfImageExtractor::scan(path, options, cancelToken, progress);
    });
    m_scanWatcher.setFuture(future);
}

void PdfImageExtractorPage::cancelOperation() {
    ++m_operationGeneration;
    ++m_copyGeneration;
    if (m_cancelToken) {
        m_cancelToken->store(true);
    }
    if (m_copyCancelToken) {
        m_copyCancelToken->store(true);
    }
}

void PdfImageExtractorPage::clearAll() {
    cancelOperation();
    m_scanResult = {};
    m_exportResult = {};
    m_frame->setStatus({});
    m_progressBar->setVisible(false);

    clearGrid();

    refreshControls();
}

void PdfImageExtractorPage::selectAll(bool select) {
    for (auto& img : m_scanResult.images) {
        img.selected = select;
    }
    for (auto* card : m_imageCards) {
        static_cast<ImageCardWidget*>(card)->setSelectedState(select);
    }
    updateSelectedCount();
}

void PdfImageExtractorPage::invertSelection() {
    for (auto& img : m_scanResult.images) {
        img.selected = !img.selected;
    }
    for (qsizetype i = 0; i < m_imageCards.size(); ++i) {
        static_cast<ImageCardWidget*>(m_imageCards[i])->setSelectedState(m_scanResult.images[i].selected);
    }
    updateSelectedCount();
}

void PdfImageExtractorPage::updateSelectedCount() {
    const auto selected = std::ranges::count_if(m_scanResult.images, &ImageEntry::selected);
    m_exportBtn->setEnabled(selected > 0);
    ui::setButtonText(m_exportBtn, tr("Export Selected (%1)...").arg(selected));
}

void PdfImageExtractorPage::onScanFinished() {
    ++m_operationGeneration;
    m_isScanning = false;
    m_progressBar->setVisible(false);

    m_scanResult = m_scanWatcher.result();
    if (m_scanResult.cancelled) {
        m_scanResult.images.clear();
        m_frame->setStatus(tr("Scan cancelled."));
    } else if (!m_scanResult.success()) {
        m_scanResult.images.clear();
        m_frame->setStatus(tr("Scan failed: %1").arg(m_scanResult.error), ui::Tone::Danger);
    } else {
        if (m_scanResult.truncated) {
            m_frame->setStatus(
                tr("Scan complete (truncated to limit). Images %1 · Pages %2")
                    .arg(m_scanResult.images.size())
                    .arg(m_scanResult.pageCount));
        } else {
            m_frame->setStatus(
                tr("Scan complete. Images %1 · Pages %2")
                    .arg(m_scanResult.images.size())
                    .arg(m_scanResult.pageCount));
        }
        rebuildGrid();
    }

    refreshControls();
    updateSelectedCount();
}

void PdfImageExtractorPage::rebuildGrid() {
    clearGrid();
    for (int i = 0; i < m_scanResult.images.size(); ++i) {
        const auto& entry = m_scanResult.images[i];
        const int index = i;

        auto* card = new ImageCardWidget(
            entry,
            [this, index](bool checked) {
                if (index < m_scanResult.images.size()) {
                    m_scanResult.images[index].selected = checked;
                    updateSelectedCount();
                }
            },
            [this, page = entry.pageNumber, object = entry.objectIndex] {
                copyFullImageAsync(page, object);
            },
            m_gridContainer);

        m_imageCards.append(card);
    }
    layoutGallery(m_galleryViewport->width());
}

void PdfImageExtractorPage::clearGrid() {
    const auto cards = std::exchange(m_imageCards, {});
    m_gridColumns = 0;
    qDeleteAll(cards);
}

void PdfImageExtractorPage::layoutGallery(int viewportWidth) {
    if (m_imageCards.isEmpty()) return;
    const int spacing = m_gridLayout->spacing();
    const int width = viewportWidth - 2 * ui::activeDensity().margin;
    const int columns = std::clamp((width + spacing) / (ImageCardWidget::Width + spacing), 1, 8);
    if (columns == m_gridColumns) return;

    m_gridColumns = columns;
    for (auto* card : m_imageCards) {
        m_gridLayout->removeWidget(card);
    }
    for (int i = 0; i < m_imageCards.size(); ++i) {
        m_gridLayout->addWidget(m_imageCards[i], i / columns, i % columns);
    }
}

void PdfImageExtractorPage::copyFullImageAsync(int pageNumber, int objectIndex) {
    if (m_currentPdfPath.isEmpty()) return;
    if (m_copyCancelToken) {
        m_copyCancelToken->store(true);
    }
    const quint64 gen = ++m_copyGeneration;
    m_copyCancelToken = std::make_shared<std::atomic_bool>(false);
    const auto cancelToken = m_copyCancelToken;
    const QString path = m_currentPdfPath;

    m_frame->setStatus(tr("Extracting full image from page %1...").arg(pageNumber));
    auto future = QtConcurrent::run([path, pageNumber, objectIndex, cancelToken, gen] {
        CopyResult res;
        res.pageNumber = pageNumber;
        res.generation = gen;
        res.image = PdfImageExtractor::extractFullImage(path, pageNumber, objectIndex, cancelToken);
        res.cancelled = cancelToken && cancelToken->load();
        return res;
    });
    m_copyWatcher.setFuture(future);
}

void PdfImageExtractorPage::onCopyFinished() {
    const CopyResult res = m_copyWatcher.result();
    if (res.generation != m_copyGeneration || res.cancelled) {
        return;
    }
    if (!res.image.isNull()) {
        QApplication::clipboard()->setImage(res.image);
        m_frame->setStatus(tr("Image from page %1 copied to clipboard.").arg(res.pageNumber), ui::Tone::Success);
    } else {
        m_frame->setStatus(tr("Failed to extract image from page %1.").arg(res.pageNumber), ui::Tone::Danger);
    }
}

void PdfImageExtractorPage::exportSelected() {
    if (m_isScanning || m_isExporting || m_scanResult.images.isEmpty()) return;

    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Select Destination Folder for Exported Images"));
    if (dir.isEmpty()) return;

    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    m_isExporting = true;
    m_progressBar->setVisible(true);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_frame->setStatus(tr("Exporting images..."));
    refreshControls();

    const QString path = m_currentPdfPath;
    const QList<ImageEntry> images = m_scanResult.images;
    const auto cancelToken = m_cancelToken;
    const quint64 opGen = ++m_operationGeneration;
    QPointer<PdfImageExtractorPage> self(this);
    ProgressCallback progress = [self, opGen, cancelToken](int current, int total, const QString& status) {
        if (cancelToken && cancelToken->load()) return;
        QMetaObject::invokeMethod(self, [self, opGen, current, total, status]() {
            if (!self || self->m_operationGeneration != opGen || !self->m_isExporting) return;
            if (total > 0) {
                self->m_progressBar->setRange(0, total);
                self->m_progressBar->setValue(current);
            }
            if (!status.isEmpty()) {
                self->m_frame->setStatus(status);
            }
        }, Qt::QueuedConnection);
    };

    auto future = QtConcurrent::run([path, images, dir, cancelToken, progress] {
        return PdfImageExtractor::exportImages(path, images, dir, cancelToken, progress);
    });
    m_exportWatcher.setFuture(future);
}

void PdfImageExtractorPage::onExportFinished() {
    ++m_operationGeneration;
    m_isExporting = false;
    m_progressBar->setVisible(false);

    m_exportResult = m_exportWatcher.result();
    if (m_exportResult.cancelled) {
        m_frame->setStatus(tr("Export cancelled. Partial images may have been saved."));
    } else if (!m_exportResult.success()) {
        m_frame->setStatus(tr("Export completed with errors: %1 saved, %2 failed.")
                                   .arg(m_exportResult.exportedCount)
                                   .arg(m_exportResult.failedCount), ui::Tone::Danger);
    } else {
        m_frame->setStatus(
            tr("Export succeeded! %1 images successfully saved to %2")
                .arg(m_exportResult.exportedCount)
                .arg(m_exportResult.targetDir), ui::Tone::Success);
    }

    refreshControls();
    updateSelectedCount();
}

void PdfImageExtractorPage::refreshControls() {
    const bool busy = m_isScanning || m_isExporting;
    const bool found = !m_scanResult.images.isEmpty();
    const bool current = found && m_pathEdit->text().trimmed() == m_currentPdfPath && m_minDimSpin->value() == m_scannedMinimum;
    m_browseBtn->setEnabled(!busy);
    m_pathEdit->setReadOnly(busy);
    m_minDimSpin->setEnabled(!busy);
    for (auto* button : {m_selectAllBtn, m_selectNoneBtn, m_invertSelectBtn, m_clearBtn}) button->setVisible(found && !busy);
    m_empty->setVisible(!found);
    m_gridContainer->setVisible(found);
    m_cancelBtn->setVisible(busy);
    m_scanBtn->setVisible(!busy && !current);
    m_scanBtn->setEnabled(!m_pathEdit->text().trimmed().isEmpty());
    m_exportBtn->setVisible(!busy && current);
    updateSelectedCount();
}

} // namespace pdfextract

#include "PdfImageExtractorPage.moc"
