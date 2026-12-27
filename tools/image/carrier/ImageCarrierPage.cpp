#include "ImageCarrierPage.h"
#include "ImageCarrier.h"
#include "ImageIoHelpers.h"
#include "ImagePreviewHelpers.h"

#include <ElaPushButton.h>
#include <ElaLineEdit.h>

#include <QApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>

namespace carrier {

namespace {

QString formatBytes(qint64 bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    if (bytes < 1024 * 1024 * 1024) return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
    return QStringLiteral("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

void showPreview(QLabel* preview, const QString& path) {
    const QPixmap pix = image_common::loadScaledPreview(path, preview->size());
    if (!pix.isNull()) {
        preview->setPixmap(pix);
    } else {
        preview->clear();
    }
    preview->setVisible(!pix.isNull());
}

} // namespace

ImageCarrierPage::ImageCarrierPage(QWidget* parent)
    : ToolPage(parent),
      m_analysisJob(this, [this](const Analysis& analysis) { showAnalysis(analysis); }),
      m_writeJob(this, [this](const WriteOutcome& outcome) { showWritten(outcome); }) {
    setObjectName("imageCarrierPage");
    setAcceptDrops(true);

    m_frame = new ui::ToolFrame(this);
    auto* content = m_frame->content();
    const auto preview = [](QWidget* parent, const char* name) {
        auto* label = new QLabel(parent);
        label->setObjectName(name);
        label->setFixedSize(240, 160);
        label->setAlignment(Qt::AlignCenter);
        image_common::styleThumbnailPreview(label);
        label->hide();
        return label;
    };
    const auto filePane = [content](ui::Pane& pane, ElaLineEdit*& edit, QPushButton*& browse, const char* name) {
        pane = ui::makePane(content);
        browse = ui::flatButton(pane.widget, "carrierBrowse", ElaIconType::FolderOpen);
        pane.header->addWidget(browse);
        edit = new ElaLineEdit(pane.widget);
        edit->setObjectName(name);
        pane.body->addWidget(edit);
    };

    auto* pack = m_frame->addMode("carrierPackMode");
    filePane(m_coverPane, m_coverEdit, m_coverBrowseBtn, "carrierCover");
    m_coverPreview = preview(m_coverPane.widget, "carrierCoverPreview");
    m_coverPane.body->addWidget(m_coverPreview, 0, Qt::AlignLeft);
    m_coverPane.body->addStretch();
    filePane(m_payloadPane, m_payloadEdit, m_payloadBrowseBtn, "carrierPayload");
    m_payloadInfoLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_payloadPane.widget);
    m_payloadInfoLabel->setTextFormat(Qt::PlainText);
    m_payloadInfoLabel->hide();
    m_payloadPane.body->addWidget(m_payloadInfoLabel);
    m_payloadPane.body->addStretch();
    m_frame->addSplit(pack, {{m_coverPane.widget, 1}, {m_payloadPane.widget, 1}});

    auto* unpack = m_frame->addMode("carrierUnpackMode");
    filePane(m_inspectPane, m_inspectEdit, m_inspectBrowseBtn, "carrierInspect");
    m_inspectResult = new QWidget(m_inspectPane.widget);
    auto* resultRow = new QHBoxLayout(m_inspectResult);
    resultRow->setContentsMargins(0, 6, 0, 0);
    resultRow->setSpacing(16);
    m_inspectPreview = preview(m_inspectResult, "carrierInspectPreview");
    resultRow->addWidget(m_inspectPreview, 0, Qt::AlignTop);
    auto* facts = new QVBoxLayout;
    facts->setSpacing(8);
    m_analysisSummaryLabel = ui::label({}, ui::kSectionSize, ui::Tone::Primary, m_inspectResult);
    m_analysisSummaryLabel->setObjectName("carrierAnalysisSummary");
    m_imageInfoLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_inspectResult);
    m_payloadInfoUnpackLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_inspectResult);
    for (auto* label : {m_analysisSummaryLabel, m_payloadInfoUnpackLabel, m_imageInfoLabel}) {
        label->setTextFormat(Qt::PlainText);
        facts->addWidget(label);
    }
    facts->addStretch();
    resultRow->addLayout(facts, 1);
    m_inspectPane.body->addWidget(m_inspectResult);
    m_inspectPane.body->addStretch();
    unpack->addWidget(m_inspectPane.widget, 1);

    m_frame->status()->setTextFormat(Qt::PlainText);
    const auto action = [this](const char* name) {
        auto* button = new ElaPushButton(this);
        button->setObjectName(name);
        return button;
    };
    m_extractCleanImageBtn = action("carrierExtractImage");
    m_extractPayloadBtn = action("carrierExtractPayload");
    m_packBtn = action("carrierPack");
    ui::primaryButton(m_extractPayloadBtn);
    ui::primaryButton(m_packBtn);
    m_packBtn->setEnabled(false);
    for (auto* button : {m_extractCleanImageBtn, m_extractPayloadBtn, m_packBtn}) m_frame->addFooterButton(button);
    m_frame->onModeChanged = [this](int) {
        m_frame->setStatus({});
        refreshFooter();
    };

    connect(m_coverBrowseBtn, &QPushButton::clicked, this, &ImageCarrierPage::chooseCoverImage);
    connect(m_payloadBrowseBtn, &QPushButton::clicked, this, &ImageCarrierPage::choosePayloadFile);
    connect(m_packBtn, &ElaPushButton::clicked, this, &ImageCarrierPage::packCarrier);

    connect(m_inspectBrowseBtn, &QPushButton::clicked, this, &ImageCarrierPage::chooseInspectFile);
    connect(m_extractPayloadBtn, &ElaPushButton::clicked, this, &ImageCarrierPage::extractPayloadAction);
    connect(m_extractCleanImageBtn, &ElaPushButton::clicked, this, &ImageCarrierPage::extractCleanImageAction);

    connect(m_coverEdit, &ElaLineEdit::textChanged, this, [this] {
        m_coverPreview->hide();
        m_frame->setStatus({});
        updatePackButtonState();
    });
    connect(m_coverEdit, &ElaLineEdit::editingFinished, this, [this] {
        showPreview(m_coverPreview, m_coverEdit->text().trimmed());
    });
    connect(m_payloadEdit, &ElaLineEdit::textChanged, this, [this] {
        updatePackButtonState();
        m_frame->setStatus({});
        const QFileInfo file(m_payloadEdit->text().trimmed());
        m_payloadInfoLabel->setVisible(file.isFile());
        if (file.isFile()) m_payloadInfoLabel->setText(tr("File: %1 (%2)").arg(file.fileName(), formatBytes(file.size())));
    });
    connect(m_inspectEdit, &ElaLineEdit::textChanged, this, &ImageCarrierPage::clearAll);
    connect(m_inspectEdit, &ElaLineEdit::editingFinished, this, [this] {
        const auto path = m_inspectEdit->text().trimmed();
        if (!path.isEmpty() && path != m_inspectedPath) inspectFile(path);
    });

    clearAll();
    retranslate();
}

void ImageCarrierPage::retranslate() {
    m_frame->setTitle(tr("Image Carrier"), tr("Appends a file to a picture: the result still opens as a picture, and programs such as 7-Zip open the file inside. Check a picture to see whether it carries something. Files can also be dropped on this page."));
    m_frame->setModeText(Pack, tr("Create"));
    m_frame->setModeText(Unpack, tr("Extract"));
    m_coverPane.title->setText(tr("Cover image"));
    m_payloadPane.title->setText(tr("Attachment"));
    m_inspectPane.title->setText(tr("Picture to check"));
    m_coverEdit->setPlaceholderText(tr("Choose or drop an image"));
    m_payloadEdit->setPlaceholderText(tr("Choose or drop a file"));
    m_inspectEdit->setPlaceholderText(tr("Choose or drop a carrier"));
    for (auto* button : {m_coverBrowseBtn, m_payloadBrowseBtn, m_inspectBrowseBtn}) button->setText(tr("Browse..."));
    ui::setButtonText(m_packBtn, tr("Create Carrier Image..."));
    ui::setButtonText(m_extractPayloadBtn, tr("Extract Attachment..."));
    ui::setButtonText(m_extractCleanImageBtn, tr("Save Image Only..."));
}

void ImageCarrierPage::refreshFooter() {
    const bool unpack = m_frame->currentMode() == Unpack;
    m_packBtn->setVisible(!unpack);
    m_extractPayloadBtn->setVisible(unpack);
    m_extractPayloadBtn->setEnabled(m_currentAnalysis.hasHiddenPayload && !m_writeJob.busy());
    m_extractCleanImageBtn->setEnabled(!m_writeJob.busy());
    m_extractCleanImageBtn->setVisible(unpack && m_currentAnalysis.hasHiddenPayload);
}

void ImageCarrierPage::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void ImageCarrierPage::dropEvent(QDropEvent* event) {
    const auto urls = event->mimeData()->urls();
    if (urls.isEmpty()) return;

    if (m_frame->currentMode() == Pack) {
        for (const auto& url : urls) addToPack(url.toLocalFile());
    } else if (const auto path = urls.first().toLocalFile(); !path.isEmpty()) {
        inspectFile(path);
    }
    event->acceptProposedAction();
}

// Pictures become the cover, anything else the attachment.
void ImageCarrierPage::addToPack(const QString& path) {
    if (path.isEmpty()) return;
    const QStringList pictures{"png", "jpg", "jpeg", "webp", "gif"};
    if (pictures.contains(QFileInfo(path).suffix(), Qt::CaseInsensitive)) {
        m_coverEdit->setText(path);
        showPreview(m_coverPreview, path);
    } else {
        m_payloadEdit->setText(path);
    }
}

void ImageCarrierPage::chooseCoverImage() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Select Cover Image"), {}, tr("Images (*.png *.jpg *.jpeg *.webp *.gif)"));
    if (!path.isEmpty()) {
        m_coverEdit->setText(path);
        showPreview(m_coverPreview, path);
    }
}

void ImageCarrierPage::choosePayloadFile() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Select File to Hide"), {}, tr("All Files (*.*)"));
    if (!path.isEmpty()) {
        m_payloadEdit->setText(path);
    }
}

void ImageCarrierPage::updatePackButtonState() {
    const bool valid = QFileInfo(m_coverEdit->text().trimmed()).isFile() &&
                       QFileInfo(m_payloadEdit->text().trimmed()).isFile();
    m_packBtn->setEnabled(valid && !m_writeJob.busy());
}

void ImageCarrierPage::packCarrier() {
    const QString coverPath = m_coverEdit->text().trimmed();
    const QString payloadPath = m_payloadEdit->text().trimmed();

    const QFileInfo coverInfo(coverPath);
    const QString defaultOut = QStringLiteral("%1_carrier.%2")
                                   .arg(coverInfo.completeBaseName())
                                   .arg(coverInfo.suffix());

    const QString outPath = QFileDialog::getSaveFileName(
        this, tr("Save Carrier Image"), defaultOut,
        tr("Images (*.%1)").arg(coverInfo.suffix()), nullptr, QFileDialog::DontConfirmOverwrite);

    if (outPath.isEmpty()) return;

    PackOptions opt;
    opt.imagePath = coverPath;
    opt.payloadPath = payloadPath;
    opt.outputPath = outPath;

    write(Output::Carrier, outPath, [opt] {
        const auto res = ImageCarrier::pack(opt);
        return WriteOutcome{res.success, res.error, static_cast<qint64>(res.totalBytes)};
    });
}

void ImageCarrierPage::write(const Output output, const QString& path, std::function<WriteOutcome()> work) {
    if (m_writeJob.busy()) return;
    m_output = output;
    m_outputPath = path;
    m_writeJob.run(std::move(work));
    m_frame->setStatus(tr("Writing the file..."));
    updatePackButtonState();
    refreshFooter();
}

void ImageCarrierPage::showWritten(const WriteOutcome& outcome) {
    updatePackButtonState();
    refreshFooter();
    if (!outcome.ok) {
        m_frame->setStatus((m_output == Output::Carrier ? tr("Failed to create carrier image: %1") : tr("Extraction failed: %1")).arg(outcome.error), ui::Tone::Danger);
        return;
    }
    switch (m_output) {
    case Output::Carrier: m_frame->setStatus(tr("Successfully created carrier image! Saved to: %1 (%2)").arg(m_outputPath, formatBytes(outcome.bytes)), ui::Tone::Success); break;
    case Output::Payload: m_frame->setStatus(tr("Hidden payload successfully extracted to: %1").arg(m_outputPath), ui::Tone::Success); break;
    case Output::Picture: m_frame->setStatus(tr("Clean image successfully saved to: %1").arg(m_outputPath), ui::Tone::Success); break;
    }
}

QList<ToolPage::Unfinished> ImageCarrierPage::unfinished() const {
    if (!m_writeJob.busy()) return {};
    return {{tr("%1 is still being written. Closing waits until it is done, which can take a while for a large file.").arg(QFileInfo(m_outputPath).fileName()), true}};
}

void ImageCarrierPage::chooseInspectFile() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Select Image to Inspect"), {}, tr("Images (*.png *.jpg *.jpeg *.webp *.gif)"));
    if (!path.isEmpty()) {
        inspectFile(path);
    }
}

void ImageCarrierPage::inspectFile(const QString& path) {
    clearAll();
    m_inspectEdit->setText(path);

    m_inspectedPath = path;
    m_frame->setStatus(tr("Checking the picture..."));
    m_analysisJob.run([path, size = m_inspectPreview->size()] {
        return Analysis{ImageCarrier::analyze(path), image_common::loadScaledImage(path, size)};
    });
}

void ImageCarrierPage::showAnalysis(const Analysis& analysis) {
    m_currentAnalysis = analysis.result;
    m_inspectPreview->setPixmap(QPixmap::fromImage(analysis.preview));
    m_inspectPreview->setVisible(!analysis.preview.isNull());
    if (!m_writeJob.busy() && m_frame->currentMode() == Unpack) m_frame->setStatus({});
    m_inspectResult->show();
    if (!m_currentAnalysis.success()) {
        ui::setTone(m_analysisSummaryLabel, ui::Tone::Danger);
        m_analysisSummaryLabel->setText(tr("Analysis Error: %1").arg(m_currentAnalysis.error));
        return;
    }

    m_imageInfoLabel->show();
    m_imageInfoLabel->setText(
        tr("Picture: %1, %2\nWhole file: %3")
            .arg(m_currentAnalysis.boundary.formatName,
                 formatBytes(m_currentAnalysis.boundary.imageBytes),
                 formatBytes(m_currentAnalysis.totalFileSize)));

    if (m_currentAnalysis.hasHiddenPayload) {
        ui::setTone(m_analysisSummaryLabel, ui::Tone::Primary);
        m_analysisSummaryLabel->setText(tr("This picture carries an attachment"));
        m_payloadInfoUnpackLabel->setText(
            tr("Type: %1\nSize: %3\nStarts at byte %2")
                .arg(m_currentAnalysis.payloadTypeName)
                .arg(m_currentAnalysis.payloadOffset)
                .arg(formatBytes(m_currentAnalysis.payloadBytes)));
    } else {
        ui::setTone(m_analysisSummaryLabel, ui::Tone::Success);
        m_analysisSummaryLabel->setText(tr("An ordinary picture without an attachment"));
    }
    m_payloadInfoUnpackLabel->setVisible(m_currentAnalysis.hasHiddenPayload);
    refreshFooter();
}

void ImageCarrierPage::extractPayloadAction() {
    if (!m_currentAnalysis.success() || !m_currentAnalysis.hasHiddenPayload) return;

    const QFileInfo fi(m_currentAnalysis.filePath);
    const QString defaultName = QStringLiteral("%1_extracted%2")
                                    .arg(fi.completeBaseName(), m_currentAnalysis.suggestedExtension);

    const QString dest = QFileDialog::getSaveFileName(
        this, tr("Save Extracted Payload"), defaultName, tr("All Files (*.*)"),
        nullptr, QFileDialog::DontConfirmOverwrite);

    if (dest.isEmpty()) return;

    write(Output::Payload, dest, [from = m_currentAnalysis.filePath, dest] {
        WriteOutcome outcome;
        outcome.ok = ImageCarrier::extractPayload(from, dest, outcome.error);
        return outcome;
    });
}

void ImageCarrierPage::extractCleanImageAction() {
    if (!m_currentAnalysis.success()) return;

    const QFileInfo fi(m_currentAnalysis.filePath);
    const QString defaultName = QStringLiteral("%1_clean.%2")
                                    .arg(fi.completeBaseName(), fi.suffix());

    const QString dest = QFileDialog::getSaveFileName(
        this, tr("Save Clean Image"), defaultName, tr("Images (*.%1)").arg(fi.suffix()),
        nullptr, QFileDialog::DontConfirmOverwrite);

    if (dest.isEmpty()) return;

    write(Output::Picture, dest, [from = m_currentAnalysis.filePath, dest] {
        WriteOutcome outcome;
        outcome.ok = ImageCarrier::extractCleanImage(from, dest, outcome.error);
        return outcome;
    });
}

void ImageCarrierPage::clearAll() {
    m_analysisJob.drop();
    m_inspectedPath.clear();
    m_currentAnalysis = {};
    m_inspectResult->hide();
    m_inspectPreview->clear();
    m_inspectPreview->hide();
    m_analysisSummaryLabel->clear();
    m_imageInfoLabel->clear();
    m_imageInfoLabel->hide();
    m_payloadInfoUnpackLabel->clear();
    m_payloadInfoUnpackLabel->hide();
    if (m_frame->currentMode() == Unpack) m_frame->setStatus({});
    refreshFooter();
}

} // namespace carrier
