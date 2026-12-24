#include "ObfuscationPage.h"
#include "ImageIoHelpers.h"
#include "ImagePreviewHelpers.h"
#include "ImageObfuscator.h"

#include <ElaPushButton.h>
#include <ElaDoubleSpinBox.h>
#include <ElaLineEdit.h>

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QPainter>
#include <QRandomGenerator>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace obfuscation {

namespace {
constexpr qint64 SyncThresholdPixels = 65536;
} // namespace

class ObfuscationPreviewCanvas : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(obfuscation::ObfuscationPreviewCanvas)

public:
    void retranslate() {
        setAccessibleDescription(tr("Obfuscated or restored image will be previewed here"));
        update();
    }

    explicit ObfuscationPreviewCanvas(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumHeight(240);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        ui::onThemeChanged(this, [this] { update(); });
    }

    void setImage(const QImage& img) {
        m_image = img;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);

        const QRect r = rect();
        p.save();
        p.setClipPath(image_common::previewFramePath(r));
        image_common::paintCheckerboard(p, r, 12);

        if (!m_image.isNull()) {
            const QSize scaledSize = m_image.size().scaled(r.size() - QSize(16, 16), Qt::KeepAspectRatio);
            const int px = (r.width() - scaledSize.width()) / 2;
            const int py = (r.height() - scaledSize.height()) / 2;
            const QRect imgRect(px, py, scaledSize.width(), scaledSize.height());
            p.drawImage(imgRect, m_image);
        } else {
            p.setPen(ui::activePalette().textSecondary);
            p.drawText(r.adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap,
                       accessibleDescription());
        }
        p.restore();

        image_common::paintPreviewFrame(p, r, /*fillWell=*/false, /*useStrongBorder=*/false);
    }

private:
    QImage m_image;
};

ObfuscationPage::ObfuscationPage(QWidget* parent) : ToolPage(parent) {
    setObjectName("obfuscationPage");
    setAcceptDrops(true);
    m_frame = new ui::ToolFrame(this);
    m_frame->status()->setObjectName("obfuscationStatus");
    m_frame->status()->setTextFormat(Qt::PlainText);

    // Left: the picture, the method and its key.
    m_source = ui::makePane(m_frame->content());
    m_pasteBtn = ui::flatButton(m_source.widget, "obfuscationPaste", ElaIconType::Paste);
    m_source.header->addWidget(m_pasteBtn);
    m_slot = image_common::makePictureSlot(m_source.widget, "obfuscationBrowse", 144);
    m_source.body->addWidget(m_slot.button);
    m_method = image_common::addChoice(m_source.body, m_source.widget, "obfuscationAlgorithm", {
        static_cast<int>(ScrambleAlgorithm::Tomato), static_cast<int>(ScrambleAlgorithm::Block), static_cast<int>(ScrambleAlgorithm::RowPixel),
        static_cast<int>(ScrambleAlgorithm::PerPixel), static_cast<int>(ScrambleAlgorithm::PicEncryptRow),
        static_cast<int>(ScrambleAlgorithm::PicEncryptRowColumn), static_cast<int>(ScrambleAlgorithm::LcgShuffle)});
    m_methodNote = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_source.widget);
    m_methodNote->setWordWrap(true);
    m_source.body->addWidget(m_methodNote);
    m_keyLabel = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_source.widget);
    m_source.body->addWidget(m_keyLabel);
    auto* keyRow = new QHBoxLayout;
    keyRow->setSpacing(4);
    m_numericKey = new ElaDoubleSpinBox(m_source.widget);
    m_numericKey->setObjectName("obfuscationNumericKey");
    m_numericKey->setDecimals(4);
    m_numericKey->setRange(0.0001, 100.0);
    m_numericKey->setValue(1.0);
    // The widest value ("100.0000") plus the step arrows must fit, or the last digit is cut.
    m_numericKey->setMinimumWidth(m_numericKey->fontMetrics().horizontalAdvance("100.0000") + 96);
    m_textKey = new ElaLineEdit(m_source.widget);
    m_textKey->setObjectName("obfuscationStringKey");
    m_textKey->setText("0.666");
    m_randomKeyBtn = ui::flatButton(m_source.widget, "obfuscationRandomKey", ElaIconType::Dice);
    m_resetKeyBtn = ui::flatButton(m_source.widget, "obfuscationResetKey");
    keyRow->addWidget(m_numericKey);
    keyRow->addWidget(m_textKey, 1);
    keyRow->addWidget(m_randomKeyBtn);
    keyRow->addWidget(m_resetKeyBtn);
    keyRow->addStretch();
    m_source.body->addLayout(keyRow);
    m_source.body->addStretch();

    m_result = ui::makePane(m_frame->content());
    m_copyBtn = ui::flatButton(m_result.widget, "obfuscationCopy", ElaIconType::Copy);
    m_saveBtn = ui::flatButton(m_result.widget, "obfuscationSave", ElaIconType::FloppyDisk);
    m_result.header->addWidget(m_copyBtn);
    m_result.header->addWidget(m_saveBtn);
    m_previewCanvas = new ObfuscationPreviewCanvas(m_result.widget);
    m_previewCanvas->setObjectName("obfuscationResultCanvas");
    m_result.body->addWidget(m_previewCanvas, 1);
    m_frame->addSplit(m_source.widget, m_result.widget, 2, 3)->setObjectName("obfuscationWorkspace");

    m_restoreBtn = new ElaPushButton(this);
    m_restoreBtn->setObjectName("obfuscationRestore");
    m_obfuscateBtn = new ElaPushButton(this);
    m_obfuscateBtn->setObjectName("obfuscationRun");
    ui::primaryButton(m_obfuscateBtn);
    m_frame->addFooterButton(m_restoreBtn);
    m_frame->addFooterButton(m_obfuscateBtn);

    connect(m_slot.button, &QPushButton::clicked, this, &ObfuscationPage::chooseImage);
    connect(m_pasteBtn, &QPushButton::clicked, this, &ObfuscationPage::pasteFromClipboard);
    connect(m_method.combo, &ElaComboBox::currentIndexChanged, this, [this] {
        showAlgorithm();
        // Each numeric key has its own range. A password stays the same for all methods.
        if (usesNumericKey()) resetKey();
    });
    connect(m_resetKeyBtn, &QPushButton::clicked, this, &ObfuscationPage::resetKey);
    connect(m_randomKeyBtn, &QPushButton::clicked, this, &ObfuscationPage::generateRandomKey);
    connect(m_obfuscateBtn, &ElaPushButton::clicked, this, [this] { isBusy() ? cancelProcessing() : startProcessing(false); });
    connect(m_restoreBtn, &ElaPushButton::clicked, this, [this] { startProcessing(true); });
    connect(m_saveBtn, &QPushButton::clicked, this, &ObfuscationPage::saveResultImage);
    connect(m_copyBtn, &QPushButton::clicked, this, &ObfuscationPage::copyToClipboard);

    m_processWatcher = new QFutureWatcher<ObfuscationResult>(this);
    connect(m_processWatcher, &QFutureWatcher<ObfuscationResult>::finished, this, [this] {
        if (m_pendingRevision == m_processRevision) applyObfuscationResult(m_processWatcher->result(), m_pendingIsRestore);
        updateActions();
    });

    retranslate();
    updateActions();
}

ObfuscationPage::~ObfuscationPage() {
    if (m_cancelToken) {
        m_cancelToken->store(true, std::memory_order_relaxed);
    }
    if (m_processWatcher) {
        m_processWatcher->disconnect(this);
        if (m_processWatcher->isRunning()) {
            m_processWatcher->waitForFinished();
        }
    }
}

void ObfuscationPage::retranslate() {
    m_previewCanvas->retranslate();
    m_frame->setTitle(tr("Image Obfuscation"), tr("Scrambles a picture so that it can be restored later with the same method and key. Save the result without loss: a picture that was compressed again cannot be restored cleanly. A picture can also be dropped on this page."));
    m_source.title->setText(tr("Picture"));
    m_result.title->setText(tr("Result"));
    m_pasteBtn->setText(tr("Paste"));
    m_method.label->setText(tr("Method"));
    m_method.combo->setItemText(0, tr("Tomato (Gilbert curve)"));
    m_method.combo->setItemText(1, tr("Blocks"));
    m_method.combo->setItemText(2, tr("Pixels within each row"));
    m_method.combo->setItemText(3, tr("Every pixel"));
    m_method.combo->setItemText(4, tr("PicEncrypt rows"));
    m_method.combo->setItemText(5, tr("PicEncrypt rows and columns"));
    m_method.combo->setItemText(6, tr("Fast shuffle (LCG)"));
    m_resetKeyBtn->setText(tr("Default"));
    m_randomKeyBtn->setText(tr("Random"));
    ui::setButtonText(m_restoreBtn, tr("Restore"));
    m_saveBtn->setText(tr("Save PNG..."));
    m_copyBtn->setText(tr("Copy"));
    refreshSource();
    showAlgorithm();
    updateActions();
}

ScrambleAlgorithm ObfuscationPage::algorithm() const {
    return static_cast<ScrambleAlgorithm>(m_method.combo->currentData().toInt());
}

bool ObfuscationPage::usesNumericKey() const {
    const auto current = algorithm();
    return current == ScrambleAlgorithm::Tomato || current == ScrambleAlgorithm::PicEncryptRow || current == ScrambleAlgorithm::PicEncryptRowColumn;
}

void ObfuscationPage::showAlgorithm() {
    const bool numeric = usesNumericKey();
    QString key = tr("Password");
    QString note;
    switch (algorithm()) {
    case ScrambleAlgorithm::Tomato:
        key = tr("Multiplier");
        note = tr("Moves the pixels along a space-filling curve. Works with other tomato scramblers.");
        break;
    case ScrambleAlgorithm::Block:
        note = tr("Cuts the picture into 32 × 32 blocks and mixes them.");
        break;
    case ScrambleAlgorithm::RowPixel:
        note = tr("Mixes the pixels within each row, which leaves stripes.");
        break;
    case ScrambleAlgorithm::PerPixel:
        note = tr("Mixes all pixels, which leaves fine noise.");
        break;
    case ScrambleAlgorithm::PicEncryptRow:
        key = tr("Key between 0 and 1");
        note = tr("Works with the row mode of PicEncrypt on Android.");
        break;
    case ScrambleAlgorithm::PicEncryptRowColumn:
        key = tr("Key between 0 and 1");
        note = tr("Mixes rows first and columns afterwards.");
        break;
    case ScrambleAlgorithm::LcgShuffle:
        note = tr("Mixes all pixels quickly, for very large pictures.");
        break;
    }
    m_keyLabel->setText(key);
    m_methodNote->setText(note);
    m_numericKey->setVisible(numeric);
    m_textKey->setVisible(!numeric);
    m_randomKeyBtn->setVisible(!numeric);
}

void ObfuscationPage::resetKey() {
    switch (algorithm()) {
    case ScrambleAlgorithm::Tomato:
        m_numericKey->setRange(0.0001, 100.0);
        m_numericKey->setSingleStep(0.1);
        m_numericKey->setValue(1.0);
        break;
    case ScrambleAlgorithm::PicEncryptRow:
    case ScrambleAlgorithm::PicEncryptRowColumn:
        m_numericKey->setRange(0.0001, 0.9999);
        m_numericKey->setSingleStep(0.01);
        m_numericKey->setValue(0.666);
        break;
    default:
        m_textKey->setText("0.666");
        break;
    }
}

void ObfuscationPage::generateRandomKey() {
    const QString chars = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnpqrstuvwxyz23456789";
    QString key;
    key.reserve(8);
    for (int i = 0; i < 8; ++i) {
        int idx = QRandomGenerator::global()->bounded(chars.length());
        key.append(chars.at(idx));
    }
    m_textKey->setText(key);
}

void ObfuscationPage::chooseImage() {
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Select Image"), QString(),
        tr("Images (*.png *.jpg *.jpeg *.webp *.bmp)"));
    if (!file.isEmpty()) loadImage(file);
}

void ObfuscationPage::pasteFromClipboard() {
    const QImage img = QApplication::clipboard()->image();
    if (img.isNull()) m_frame->setStatus(tr("No image found in clipboard."), ui::Tone::Danger);
    else setImage(img, tr("From Clipboard"));
}

void ObfuscationPage::loadImage(const QString& path) {
    QString err;
    const QImage img = image_common::loadImageWithCap(path, &err);
    if (img.isNull()) m_frame->setStatus(tr("Failed to load image: %1").arg(err), ui::Tone::Danger);
    else setImage(img, QFileInfo(path).fileName());
}

void ObfuscationPage::setImage(const QImage& img, const QString& sourceInfo) {
    cancelProcessing();
    m_sourceImg = img;
    m_sourceInfo = sourceInfo;
    // The previous result belongs to another picture.
    m_resultImg = {};
    m_previewCanvas->setImage({});
    m_frame->setStatus({});
    refreshSource();
    updateActions();
}

void ObfuscationPage::refreshSource() {
    const bool empty = m_sourceImg.isNull();
    m_slot.show(m_sourceImg, empty ? QString() : tr("%1x%2 px").arg(m_sourceImg.width()).arg(m_sourceImg.height()),
                tr("Choose a picture or drop one here"), m_sourceInfo);
    if (empty) m_slot.button->setAccessibleName(tr("Choose a picture or drop one here"));
}

void ObfuscationPage::updateActions() {
    const bool busy = isBusy();
    const bool made = !m_resultImg.isNull() && !busy;
    m_restoreBtn->setEnabled(!busy && !m_sourceImg.isNull());
    m_obfuscateBtn->setEnabled(busy || !m_sourceImg.isNull());
    ui::setButtonText(m_obfuscateBtn, busy ? tr("Cancel") : tr("Scramble"));
    for (auto* button : {m_saveBtn, m_copyBtn}) {
        button->setVisible(made);
        button->setEnabled(made);
    }
}

bool ObfuscationPage::isBusy() const {
    return m_processWatcher && m_processWatcher->isRunning() && m_pendingRevision == m_processRevision;
}

void ObfuscationPage::cancelProcessing() {
    const bool busy = isBusy();
    ++m_processRevision;
    if (m_cancelToken) m_cancelToken->store(true, std::memory_order_relaxed);
    if (busy) m_frame->setStatus(tr("Cancelled."));
    updateActions();
}

ScrambleOptions ObfuscationPage::currentOptions() const {
    ScrambleOptions opt;
    opt.algorithm = algorithm();
    opt.doubleKey = m_numericKey->value();
    opt.stringKey = m_textKey->text().trimmed();
    if (opt.stringKey.isEmpty()) {
        opt.stringKey = "0.666";
    }
    opt.blockCount = 32;
    return opt;
}

void ObfuscationPage::startProcessing(const bool restore) {
    if (m_sourceImg.isNull()) return;

    cancelProcessing();
    const auto options = currentOptions();
    m_frame->setStatus(restore ? tr("Restoring image...") : tr("Scrambling image..."));

    const QImage source = m_sourceImg;
    const auto run = [source, options, restore](const std::atomic_bool* token) {
        return restore ? ImageObfuscator::deobfuscate(source, options, token) : ImageObfuscator::obfuscate(source, options, token);
    };
    if (static_cast<qint64>(source.width()) * source.height() <= SyncThresholdPixels) {
        applyObfuscationResult(run(nullptr), restore);
        updateActions();
        return;
    }

    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    m_pendingRevision = m_processRevision;
    m_pendingIsRestore = restore;
    m_processWatcher->setFuture(QtConcurrent::run([run, token = m_cancelToken] { return run(token.get()); }));
    updateActions();
}

void ObfuscationPage::applyObfuscationResult(const ObfuscationResult& res, const bool restore) {
    // A failed run must not leave the previous picture to be saved as if it were this one.
    m_resultImg = res.success ? res.resultImage : QImage();
    m_previewCanvas->setImage(m_resultImg);
    if (!res.success) {
        m_frame->setStatus((restore ? tr("Restoration failed: %1") : tr("Scramble failed: %1")).arg(res.errorMessage), ui::Tone::Danger);
        return;
    }
    const auto entropy = QString::number(res.metrics.entropy, 'f', 2);
    const auto correlation = QString::number(res.metrics.correlation, 'f', 3);
    if (restore) m_frame->setStatus(tr("Restored in %1 ms · entropy %2 bits · correlation %3").arg(res.elapsedMs).arg(entropy, correlation), ui::Tone::Success);
    else m_frame->setStatus(tr("Scrambled in %1 ms · rating %2% · entropy %3 bits · correlation %4")
                                .arg(res.elapsedMs).arg(QString::number(res.metrics.scrambleScore, 'f', 1), entropy, correlation), ui::Tone::Success);
}

void ObfuscationPage::saveResultImage() {
    if (m_resultImg.isNull()) return;

    const QString dest = QFileDialog::getSaveFileName(
        this, tr("Save Lossless PNG"), "obfuscated.png",
        tr("PNG Images (*.png)"), nullptr, QFileDialog::DontConfirmOverwrite);

    if (dest.isEmpty()) return;

    switch (image_common::saveImageNewOnly(m_resultImg, dest, "PNG")) {
    case image_common::SaveStatus::AlreadyExists:
        m_frame->setStatus(tr("File already exists. Aborted to avoid accidental overwrite: %1").arg(dest), ui::Tone::Danger);
        break;
    case image_common::SaveStatus::Saved:
        m_frame->setStatus(tr("Saved successfully to: %1").arg(dest), ui::Tone::Success);
        break;
    case image_common::SaveStatus::Failed:
        m_frame->setStatus(tr("Failed to save image."), ui::Tone::Danger);
        break;
    }
}

void ObfuscationPage::copyToClipboard() {
    if (m_resultImg.isNull()) return;
    if (image_common::copyImage(m_resultImg)) m_frame->setStatus(tr("Image copied to clipboard!"), ui::Tone::Success);
    else m_frame->setStatus(tr("Another program is using the clipboard. Try again."), ui::Tone::Danger);
}

void ObfuscationPage::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void ObfuscationPage::dropEvent(QDropEvent* event) {
    if (const auto paths = image_common::localFiles(event->mimeData()); !paths.isEmpty()) loadImage(paths.first());
}

} // namespace obfuscation
