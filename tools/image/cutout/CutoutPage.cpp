#include "CutoutPage.h"
#include "ImageIoHelpers.h"
#include "ImagePreviewHelpers.h"

#include <ElaCheckBox.h>
#include <ElaPushButton.h>

#include <QColorDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace cutout {

class CutoutCanvas : public QWidget {
    Q_OBJECT
public:
    explicit CutoutCanvas(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumHeight(240);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        ui::onThemeChanged(this, [this] { update(); });
    }

    void setImage(const QImage& img) {
        m_image = img;
        setCursor(img.isNull() ? Qt::ArrowCursor : Qt::CrossCursor);
        update();
    }

signals:
    void canvasClicked(const QPoint& imgPoint);

protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (m_image.isNull() || event->button() != Qt::LeftButton) return;

        QRect targetRect = calculateTargetRect();
        if (targetRect.contains(event->pos())) {
            double scaleX = static_cast<double>(m_image.width()) / targetRect.width();
            double scaleY = static_cast<double>(m_image.height()) / targetRect.height();
            int imgX = std::clamp(static_cast<int>((event->pos().x() - targetRect.x()) * scaleX), 0, m_image.width() - 1);
            int imgY = std::clamp(static_cast<int>((event->pos().y() - targetRect.y()) * scaleY), 0, m_image.height() - 1);
            emit canvasClicked(QPoint(imgX, imgY));
        }
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRect r = rect();
        p.save();
        p.setClipPath(image_common::previewFramePath(r));
        image_common::paintCheckerboard(p, r, 12);

        if (m_image.isNull()) {
            p.setPen(ui::activePalette().textSecondary);
            p.drawText(r.adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap,
                       tr("Choose or drop a picture, then click its background here"));
        } else {
            QRect targetRect = calculateTargetRect();
            p.drawImage(targetRect, m_image);
        }
        p.restore();

        image_common::paintPreviewFrame(p, r, /*fillWell=*/false, /*useStrongBorder=*/false);
    }

private:
    QRect calculateTargetRect() const {
        if (m_image.isNull()) return rect();
        QSize scaled = m_image.size().scaled(size().shrunkBy(QMargins(8, 8, 8, 8)), Qt::KeepAspectRatio);
        int x = (width() - scaled.width()) / 2;
        int y = (height() - scaled.height()) / 2;
        return QRect(x, y, scaled.width(), scaled.height());
    }

    QImage m_image;
};

CutoutPage::CutoutPage(QWidget* parent) : ToolPage(parent) {
    setObjectName("cutoutPage");
    setAcceptDrops(true);
    m_frame = new ui::ToolFrame(this);

    // Left: the picture and what counts as its background.
    m_source = ui::makePane(m_frame->content());
    m_presets = ui::menuButton(m_source.widget, "cutoutPresets");
    for (const auto preset : {Preset::WhiteToTransparent, Preset::IdBlue, Preset::IdRed, Preset::GreenScreen})
        connect(m_presets->menu()->addAction(QString()), &QAction::triggered, this, [this, preset] { applyPreset(preset); });
    m_source.header->addWidget(m_presets);
    m_slot = image_common::makePictureSlot(m_source.widget, "cutoutOpen");
    m_source.body->addWidget(m_slot.button);

    const auto colour = [this](QHBoxLayout* row, QFrame*& swatch) {
        swatch = new QFrame(m_source.widget);
        swatch->setFixedSize(24, 24);
        row->addWidget(swatch);
    };
    m_mode = image_common::addChoice(m_source.body, m_source.widget, "cutoutMode",
                                     {static_cast<int>(CutoutMode::ConnectedFloodFill), static_cast<int>(CutoutMode::GlobalChroma)});
    auto* keyRow = new QHBoxLayout;
    keyRow->setSpacing(8);
    m_keyColorLabel = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_source.widget);
    keyRow->addWidget(m_keyColorLabel);
    colour(keyRow, m_keyColorBox);
    m_pickKeyBtn = ui::flatButton(m_source.widget, "cutoutPickColour", ElaIconType::EyeDropper);
    keyRow->addWidget(m_pickKeyBtn);
    keyRow->addStretch();
    m_source.body->addLayout(keyRow);
    auto* grid = image_common::makeSliderGrid();
    m_tolerance = image_common::addSlider(grid, m_source.widget, "cutoutTolerance", 0, 100, 25);
    m_source.body->addLayout(grid);

    m_bgLabel = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_source.widget);
    m_source.body->addWidget(m_bgLabel);
    auto* bgRow = new QHBoxLayout;
    bgRow->setSpacing(8);
    m_bgCombo = new ElaComboBox(m_source.widget);
    m_bgCombo->setObjectName("cutoutBackground");
    m_bgCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_bgCombo->setMinimumContentsLength(10);
    for (const auto* data : {"transparent", "#438EDB", "#D91E18", "#FFFFFF", "custom"}) m_bgCombo->addItem(QString(), QString(data));
    bgRow->addWidget(m_bgCombo, 1);
    colour(bgRow, m_bgColorBox);
    m_source.body->addLayout(bgRow);

    m_more = new ui::MoreOptions(m_source.widget);
    auto* moreLayout = new QVBoxLayout(m_more->box());
    moreLayout->setContentsMargins(0, 0, 0, 0);
    moreLayout->setSpacing(6);
    auto* moreGrid = image_common::makeSliderGrid();
    m_feather = image_common::addSlider(moreGrid, m_more->box(), "cutoutFeather", 0, 10, 2, [](const int v) { return QString("%1 px").arg(v); });
    moreLayout->addLayout(moreGrid);
    m_metric = image_common::addChoice(moreLayout, m_more->box(), "cutoutMetric",
        {static_cast<int>(ColorMetric::CieLab), static_cast<int>(ColorMetric::PerceptualRgb), static_cast<int>(ColorMetric::EuclideanRgb)});
    m_invert = new ElaCheckBox(m_more->box());
    m_invert->setObjectName("cutoutInvert");
    moreLayout->addWidget(m_invert);
    m_source.body->addWidget(m_more);
    m_source.body->addStretch();

    m_result = ui::makePane(m_frame->content());
    m_sampleBtn = ui::flatButton(m_result.widget, "cutoutSample");
    m_copyBtn = ui::flatButton(m_result.widget, "cutoutCopy", ElaIconType::Copy);
    m_result.header->addWidget(m_sampleBtn);
    m_result.header->addWidget(m_copyBtn);
    m_canvas = new CutoutCanvas(m_result.widget);
    m_canvas->setObjectName("cutoutCanvas");
    m_result.body->addWidget(m_canvas, 1);
    m_canvasHint = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_result.widget);
    m_canvasHint->setWordWrap(true);
    m_result.body->addWidget(m_canvasHint);
    m_frame->addSplit(m_source.widget, m_result.widget, 2, 3)->setObjectName("cutoutWorkspace");

    m_saveBtn = new ElaPushButton(this);
    m_saveBtn->setObjectName("cutoutSave");
    ui::primaryButton(m_saveBtn);
    m_frame->addFooterButton(m_saveBtn);

    m_debounceTimer = new QTimer(this);
    m_debounceTimer->setSingleShot(true);
    m_debounceTimer->setInterval(100);
    connect(m_debounceTimer, &QTimer::timeout, this, &CutoutPage::processCutout);
    m_processWatcher = new QFutureWatcher<CutoutResult>(this);
    connect(m_processWatcher, &QFutureWatcher<CutoutResult>::finished, this, [this] {
        if (m_pendingRevision != m_processRevision) return;
        m_last = m_processWatcher->result();
        // The canvas goes on showing the picture, so that another background colour can be picked.
        m_canvas->setImage(m_last.resultImage.isNull() ? m_sourceImage : m_last.resultImage);
        updateActions();
    });

    connect(m_slot.button, &QPushButton::clicked, this, &CutoutPage::openImage);
    connect(m_sampleBtn, &QPushButton::clicked, this, &CutoutPage::loadSample);
    connect(m_saveBtn, &ElaPushButton::clicked, this, &CutoutPage::saveImage);
    connect(m_copyBtn, &QPushButton::clicked, this, &CutoutPage::copyToClipboard);
    connect(m_pickKeyBtn, &QPushButton::clicked, this, &CutoutPage::pickKeyColor);
    connect(m_canvas, &CutoutCanvas::canvasClicked, this, &CutoutPage::onCanvasClicked);
    for (auto* combo : {m_mode.combo, m_metric.combo}) connect(combo, &ElaComboBox::currentIndexChanged, this, &CutoutPage::scheduleCutout);
    for (auto* slider : {m_tolerance.slider, m_feather.slider}) connect(slider, &ElaSlider::valueChanged, this, &CutoutPage::scheduleCutout);
    connect(m_invert, &ElaCheckBox::toggled, this, &CutoutPage::scheduleCutout);
    connect(m_bgCombo, &ElaComboBox::currentIndexChanged, this, [this](const int index) {
        const QString data = m_bgCombo->currentData().toString();
        if (data == "custom") {
            pickBgColor();
            return;
        }
        m_lastBgIndex = index;
        m_replacementColor = data == "transparent" ? QColor(Qt::transparent) : QColor(data);
        updateSwatches();
        scheduleCutout();
    });

    ui::onThemeChanged(this, [this] { updateSwatches(); });
    updateSwatches();
    retranslate();
}

CutoutPage::~CutoutPage() {
    m_debounceTimer->stop();
    if (m_cancelToken) {
        m_cancelToken->store(true, std::memory_order_relaxed);
    }
    m_processWatcher->disconnect(this);
    if (m_processWatcher->isRunning()) {
        m_processWatcher->waitForFinished();
    }
}

void CutoutPage::retranslate() {
    m_frame->setTitle(tr("Smart Cutout & Chroma Key"), tr("Removes a background of one colour, such as a white wall or a green screen, and can put another colour in its place. Everything happens on this computer. A picture can also be dropped on this page."));
    m_source.title->setText(tr("Picture"));
    m_result.title->setText(tr("Result"));
    m_presets->setText(tr("Presets"));
    const auto presets = m_presets->menu()->actions();
    presets.at(0)->setText(tr("White to Transparent"));
    presets.at(1)->setText(tr("ID to Blue"));
    presets.at(2)->setText(tr("ID to Red"));
    presets.at(3)->setText(tr("Green Screen"));

    m_mode.label->setText(tr("Remove"));
    m_mode.combo->setItemText(0, tr("Connected area"));
    m_mode.combo->setItemText(1, tr("This colour everywhere"));
    m_keyColorLabel->setText(tr("Background colour"));
    m_pickKeyBtn->setText(tr("Pick Color..."));
    m_tolerance.label->setText(tr("Tolerance"));
    m_bgLabel->setText(tr("Replace with"));
    m_bgCombo->setItemText(0, tr("Transparent"));
    m_bgCombo->setItemText(1, tr("ID Photo Blue (#438EDB)"));
    m_bgCombo->setItemText(2, tr("ID Photo Red (#D91E18)"));
    m_bgCombo->setItemText(3, tr("Solid White (#FFFFFF)"));
    m_bgCombo->setItemText(4, tr("Custom Color..."));
    m_feather.label->setText(tr("Soft edge"));
    m_metric.label->setText(tr("Compare colours by"));
    m_metric.combo->setItemText(0, tr("Appearance (CIELAB)"));
    m_metric.combo->setItemText(1, tr("Weighted RGB"));
    m_metric.combo->setItemText(2, tr("Plain RGB"));
    m_invert->setText(tr("Remove everything else instead"));

    m_sampleBtn->setText(tr("Try an example"));
    m_copyBtn->setText(tr("Copy"));
    m_canvasHint->setText(tr("Click the background in the picture to choose its colour."));
    ui::setButtonText(m_saveBtn, tr("Save Image..."));
    refreshSource();
    updateActions();
}

void CutoutPage::refreshSource() {
    const bool empty = m_sourceImage.isNull();
    m_slot.show(m_sourceImage, empty ? QString() : tr("%1x%2 px").arg(m_sourceImage.width()).arg(m_sourceImage.height()),
                tr("Choose a picture or drop one here"), m_sourceName);
    if (empty) m_slot.button->setAccessibleName(tr("Choose a picture or drop one here"));
}

void CutoutPage::updateActions() {
    const bool empty = m_sourceImage.isNull();
    const bool pending = m_debounceTimer->isActive() || (m_processWatcher->isRunning() && m_pendingRevision == m_processRevision);
    const bool made = !m_last.resultImage.isNull();
    m_sampleBtn->setVisible(empty);
    m_canvasHint->setVisible(!empty);
    m_copyBtn->setVisible(made);
    // What is shown must be what is saved.
    m_copyBtn->setEnabled(made && !pending);
    m_saveBtn->setEnabled(made && !pending);
    m_more->setModified(m_feather.modified() || m_metric.combo->currentIndex() > 0 || m_invert->isChecked());

    if (empty) m_frame->setStatus({});
    else if (pending) m_frame->setStatus(tr("Processing cutout..."));
    else if (made) m_frame->setStatus(tr("Removed %1 pixels (%2%) from %3x%4 image")
                                          .arg(m_last.removedPixels)
                                          .arg(QString::number(m_last.removedPercentage, 'f', 1))
                                          .arg(m_sourceImage.width())
                                          .arg(m_sourceImage.height()));
    else m_frame->setStatus(m_last.summary, ui::Tone::Danger);
}

void CutoutPage::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void CutoutPage::dropEvent(QDropEvent* event) {
    if (const auto paths = image_common::localFiles(event->mimeData()); !paths.isEmpty()) loadImageFromPath(paths.first());
}

void CutoutPage::openImage() {
    const QString path = QFileDialog::getOpenFileName(this, tr("Open Image for Cutout"), "", tr("Images (*.png *.jpg *.jpeg *.bmp *.webp)"));
    if (!path.isEmpty()) loadImageFromPath(path);
}

void CutoutPage::loadImageFromPath(const QString& path) {
    QString err;
    const QImage img = image_common::loadImageWithCap(path, &err);
    if (img.isNull()) m_frame->setStatus(tr("Failed to load image: %1").arg(err), ui::Tone::Danger);
    else setImage(img, QFileInfo(path).fileName());
}

void CutoutPage::loadSample() {
    QImage demo(400, 300, QImage::Format_ARGB32);
    demo.fill(Qt::white);
    {
        QPainter p(&demo);
        p.setRenderHint(QPainter::Antialiasing);
        // Outer blue circle
        p.setBrush(QColor(67, 142, 219));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPoint(200, 150), 90, 90);
        // Inner white circle (to test magic wand protection!)
        p.setBrush(Qt::white);
        p.drawEllipse(QPoint(200, 150), 40, 40);
        // Center red dot
        p.setBrush(QColor(217, 30, 24));
        p.drawEllipse(QPoint(200, 150), 18, 18);
    }
    setImage(demo, {});
}

void CutoutPage::setImage(const QImage& image, const QString& name) {
    m_sourceImage = image;
    m_sourceName = name;
    m_last = {};
    m_seedPoint = QPoint(0, 0);
    m_keyColor = image.pixelColor(0, 0);
    m_canvas->setImage(image);
    updateSwatches();
    refreshSource();
    processCutout();
}

void CutoutPage::saveImage() {
    if (m_last.resultImage.isNull()) return;

    const QString path = QFileDialog::getSaveFileName(
        this, tr("Save Cutout Image"), "cutout_result.png",
        tr("PNG Image (*.png);;JPEG Image (*.jpg)"), nullptr, QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty()) return;

    switch (image_common::saveImageNewOnly(m_last.resultImage, path)) {
    case image_common::SaveStatus::AlreadyExists:
        m_frame->setStatus(tr("File already exists. Aborted to avoid accidental overwrite: %1").arg(path), ui::Tone::Danger);
        break;
    case image_common::SaveStatus::Saved:
        m_frame->setStatus(tr("Saved successfully to: %1").arg(path), ui::Tone::Success);
        break;
    case image_common::SaveStatus::Failed:
        m_frame->setStatus(tr("Failed to save image: %1").arg(path), ui::Tone::Danger);
        break;
    }
}

void CutoutPage::copyToClipboard() {
    if (m_last.resultImage.isNull()) return;
    if (image_common::copyImage(m_last.resultImage)) m_frame->setStatus(tr("Image copied to clipboard!"), ui::Tone::Success);
    else m_frame->setStatus(tr("Another program is using the clipboard. Try again."), ui::Tone::Danger);
}

void CutoutPage::onCanvasClicked(const QPoint& pt) {
    if (!m_sourceImage.rect().contains(pt)) return;
    m_seedPoint = pt;
    m_keyColor = m_sourceImage.pixelColor(pt);
    updateSwatches();
    processCutout();
}

void CutoutPage::pickKeyColor() {
    const QColor c = QColorDialog::getColor(m_keyColor, this, tr("Select Key Color to Remove"));
    if (!c.isValid()) return;
    m_keyColor = c;
    updateSwatches();
    processCutout();
}

void CutoutPage::pickBgColor() {
    const QColor initial = (m_replacementColor.alpha() > 0) ? m_replacementColor : QColor(Qt::blue);
    const QColor c = QColorDialog::getColor(initial, this, tr("Select Background Replacement Color"));
    if (c.isValid()) {
        m_replacementColor = c;
        m_lastBgIndex = m_bgCombo->currentIndex();
        updateSwatches();
        processCutout();
    } else {
        const QSignalBlocker blocker(m_bgCombo);
        m_bgCombo->setCurrentIndex(m_lastBgIndex);
    }
}

void CutoutPage::updateSwatches() {
    image_common::applyColorSwatchStyle(m_keyColorBox, m_keyColor);
    image_common::applyColorSwatchStyle(m_bgColorBox, m_replacementColor);
}

void CutoutPage::applyPreset(const Preset preset) {
    const bool green = preset == Preset::GreenScreen;
    m_keyColor = green ? QColor(0, 255, 0) : QColor(Qt::white);
    if (green) m_mode.combo->setCurrentIndex(1);
    m_tolerance.slider->setValue(green ? 35 : preset == Preset::WhiteToTransparent ? 25 : 28);
    m_feather.slider->setValue(green ? 3 : 2);
    m_bgCombo->setCurrentIndex(preset == Preset::IdBlue ? 1 : preset == Preset::IdRed ? 2 : 0);
    updateSwatches();
    processCutout();
}

void CutoutPage::scheduleCutout() {
    if (!m_sourceImage.isNull()) m_debounceTimer->start();
    updateActions();
}

void CutoutPage::processCutout() {
    m_debounceTimer->stop();
    if (m_sourceImage.isNull()) {
        updateActions();
        return;
    }

    CutoutOptions opts;
    opts.keyColor = m_keyColor;
    opts.mode = static_cast<CutoutMode>(m_mode.combo->currentData().toInt());
    opts.metric = static_cast<ColorMetric>(m_metric.combo->currentData().toInt());
    opts.tolerance = m_tolerance.slider->value();
    opts.featherRadius = m_feather.slider->value();
    opts.seedPoint = m_seedPoint;
    opts.invert = m_invert->isChecked();
    opts.replacementBgColor = m_replacementColor;

    if (m_cancelToken) m_cancelToken->store(true, std::memory_order_relaxed);
    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    m_pendingRevision = ++m_processRevision;
    m_processWatcher->setFuture(QtConcurrent::run([source = m_sourceImage, opts, token = m_cancelToken] {
        return CutoutEngine::process(source, opts, token.get());
    }));
    updateActions();
}

} // namespace cutout

#include "CutoutPage.moc"
