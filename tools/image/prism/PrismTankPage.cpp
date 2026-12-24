#include "PrismTankPage.h"
#include "ImageIoHelpers.h"
#include "ImagePreviewHelpers.h"
#include "PrismTank.h"

#include <ElaPushButton.h>

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QPainter>
#include <QTimer>
#include <QVBoxLayout>

namespace prism {

class PrismPreviewCanvas : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(prism::PrismPreviewCanvas)

public:
    void retranslate() {
        setAccessibleDescription(tr("Generated Prism Tank preview will appear here"));
        update();
    }

    explicit PrismPreviewCanvas(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumHeight(240);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        ui::onThemeChanged(this, [this] { update(); });
    }

    void setImage(const QImage& img) {
        m_image = img;
        m_cacheDirty = true;
        update();
    }

    void setGratingConfig(const GratingOverlayConfig& cfg) {
        m_grating = cfg;
        m_cacheDirty = true;
        update();
    }

    void setContrastConfig(const ContrastRevealerConfig& cfg) {
        m_contrastCfg = cfg;
        m_cacheDirty = true;
        update();
    }

    void setZoom(int zoomPercent) {
        m_zoom = std::clamp(zoomPercent, 10, 200) / 100.0;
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
        p.fillRect(r, ui::activePalette().wellBg);

        ensureCache();
        if (!m_cachedDisplay.isNull()) {
            const QSize baseSize = m_cachedDisplay.size().scaled(r.size() - QSize(16, 16), Qt::KeepAspectRatio);
            const int zw = std::max(1, static_cast<int>(std::round(baseSize.width() * m_zoom)));
            const int zh = std::max(1, static_cast<int>(std::round(baseSize.height() * m_zoom)));

            const int px = (r.width() - zw) / 2;
            const int py = (r.height() - zh) / 2;
            const QRect imgRect(px, py, zw, zh);

            p.drawImage(imgRect, m_cachedDisplay);
        } else {
            p.setPen(ui::activePalette().textSecondary);
            p.drawText(r.adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap,
                       accessibleDescription());
        }
        p.restore();

        image_common::paintPreviewFrame(p, r, /*fillWell=*/false, /*useStrongBorder=*/false);
    }

private:
    void ensureCache() {
        if (!m_cacheDirty) {
            return;
        }
        m_cacheDirty = false;
        if (m_image.isNull()) {
            m_cachedDisplay = {};
            return;
        }
        QImage displayed = m_image;
        if (m_grating.enabled) {
            displayed = PrismTank::applyGratingMask(displayed, m_grating);
        }
        if (m_contrastCfg.enabled) {
            displayed = PrismTank::applyContrastRevealer(displayed, m_contrastCfg);
        }
        m_cachedDisplay = displayed;
    }

    QImage m_image;
    QImage m_cachedDisplay;
    bool m_cacheDirty{true};
    GratingOverlayConfig m_grating;
    ContrastRevealerConfig m_contrastCfg;
    double m_zoom{1.0};
};

PrismTankPage::PrismTankPage(QWidget* parent) : ToolPage(parent) {
    setObjectName("prismTankPage");
    setAcceptDrops(true);
    m_frame = new ui::ToolFrame(this);
    const auto pixels = [](const int v) { return QString("%1 px").arg(v); };
    const auto percent = [](const int v) { return QString("%1%").arg(v); };

    // Left: the two pictures and how they are woven together.
    auto* sources = new QWidget(m_frame->content());
    auto* sourcesLayout = new QVBoxLayout(sources);
    sourcesLayout->setContentsMargins(0, 0, 0, 0);
    sourcesLayout->setSpacing(8);
    auto* slotRow = new QHBoxLayout;
    slotRow->setSpacing(4);
    m_slotA = image_common::makePictureSlot(sources, "prismA");
    m_slotB = image_common::makePictureSlot(sources, "prismB");
    m_swapBtn = ui::flatButton(sources, "prismSwap", ElaIconType::RightLeft);
    slotRow->addWidget(m_slotA.button, 1);
    slotRow->addWidget(m_swapBtn);
    slotRow->addWidget(m_slotB.button, 1);
    sourcesLayout->addLayout(slotRow);
    m_mode = image_common::addChoice(sourcesLayout, sources, "prismMode", {0, 1, 2, 3});
    m_blend = new QWidget(sources);
    auto* blendGrid = image_common::makeSliderGrid();
    blendGrid->setContentsMargins(0, 0, 0, 0);
    m_blend->setLayout(blendGrid);
    m_blur = image_common::addSlider(blendGrid, m_blend, "prismBlur", 2, 30, 8, pixels);
    m_weight = image_common::addSlider(blendGrid, m_blend, "prismWeight", 10, 90, 50, percent);
    m_blend->hide();
    sourcesLayout->addWidget(m_blend);

    m_more = new ui::MoreOptions(sources);
    auto* moreLayout = new QVBoxLayout(m_more->box());
    moreLayout->setContentsMargins(0, 0, 0, 0);
    moreLayout->setSpacing(6);
    m_pitch = image_common::addChoice(moreLayout, m_more->box(), "prismPitch", {1, 2, 3, 4});
    m_align = image_common::addChoice(moreLayout, m_more->box(), "prismFit", {0, 1, 2});
    sourcesLayout->addWidget(m_more);
    sourcesLayout->addStretch();

    // Right: the result, and the ways to bring out one of its pictures.
    m_effect = ui::makePane(m_frame->content());
    m_view = new ui::Segmented(m_effect.widget);
    for (const auto* name : {"prismWhole", "prismOnlyA", "prismOnlyB"}) m_view->add(name);
    m_openBtn = ui::flatButton(m_effect.widget, "prismInspect", ElaIconType::FolderOpen);
    m_copyBtn = ui::flatButton(m_effect.widget, "prismCopy", ElaIconType::Copy);
    m_effect.header->addWidget(m_openBtn);
    m_effect.header->addWidget(m_copyBtn);
    m_previewCanvas = new PrismPreviewCanvas(m_effect.widget);
    m_previewCanvas->setObjectName("prismCanvas");
    m_effect.body->addWidget(m_previewCanvas, 1);

    m_viewBox = new QWidget(m_effect.widget);
    auto* viewLayout = new QVBoxLayout(m_viewBox);
    viewLayout->setContentsMargins(0, 0, 0, 0);
    viewLayout->setSpacing(6);
    viewLayout->addWidget(m_view, 0, Qt::AlignLeft);
    auto* viewGrid = image_common::makeSliderGrid();
    m_phase = image_common::addSlider(viewGrid, m_viewBox, "prismPhase", 0, 1, 0, pixels);
    m_zoom = image_common::addSlider(viewGrid, m_viewBox, "prismZoom", 10, 200, 100, percent);
    viewLayout->addLayout(viewGrid);
    m_lens = new ui::MoreOptions(m_effect.widget);
    auto* lensLayout = new QVBoxLayout(m_lens->box());
    lensLayout->setContentsMargins(0, 0, 0, 0);
    lensLayout->setSpacing(6);
    auto* lensGrid = image_common::makeSliderGrid();
    m_contrast = image_common::addSlider(lensGrid, m_lens->box(), "prismContrast", -100, 100, 0);
    m_gamma = image_common::addSlider(lensGrid, m_lens->box(), "prismGamma", 1, 50, 10, [](const int v) { return QString::number(v / 10.0, 'f', 1); });
    lensLayout->addLayout(lensGrid);
    auto* lensRow = new QHBoxLayout;
    m_invertBtn = ui::flatButton(m_lens->box(), "prismInvert", ElaIconType::None, ui::FlatKind::Outline);
    m_thresholdBtn = ui::flatButton(m_lens->box(), "prismThreshold", ElaIconType::None, ui::FlatKind::Outline);
    for (auto* button : {m_invertBtn, m_thresholdBtn}) {
        button->setCheckable(true);
        lensRow->addWidget(button);
        connect(button, &QPushButton::toggled, this, &PrismTankPage::updateReveal);
    }
    lensRow->addStretch();
    lensLayout->addLayout(lensRow);
    m_lens->placeButton(m_effect.header, m_effect.header->indexOf(m_openBtn));
    m_effect.body->insertWidget(1, m_lens);
    m_lens->hide();
    m_viewBox->hide();
    m_effect.body->addWidget(m_viewBox);
    m_frame->addSplit(sources, m_effect.widget, 2, 3)->setObjectName("prismWorkspace");

    m_generateBtn = new ElaPushButton(this);
    m_generateBtn->setObjectName("prismGenerate");
    m_saveBtn = new ElaPushButton(this);
    m_saveBtn->setObjectName("prismSave");
    for (auto* button : {m_generateBtn, m_saveBtn}) {
        ui::primaryButton(button);
        m_frame->addFooterButton(button);
    }

    m_updateTimer = new QTimer(this);
    m_updateTimer->setSingleShot(true);
    m_updateTimer->setInterval(200);
    connect(m_updateTimer, &QTimer::timeout, this, [this] {
        // Large pictures take a moment, so a slider is not followed while it is held.
        if (m_blur.slider->isSliderDown() || m_weight.slider->isSliderDown()) m_updateTimer->start();
        else generatePrism();
    });

    connect(m_slotA.button, &QPushButton::clicked, this, [this] {
        if (const auto path = choosePicture(tr("Select Image A")); !path.isEmpty()) loadImage(path, false);
    });
    connect(m_slotB.button, &QPushButton::clicked, this, [this] {
        if (const auto path = choosePicture(tr("Select Image B")); !path.isEmpty()) loadImage(path, true);
    });
    connect(m_openBtn, &QPushButton::clicked, this, [this] {
        if (const auto path = choosePicture(tr("Open a finished picture")); !path.isEmpty()) inspectImage(path);
    });
    connect(m_swapBtn, &QPushButton::clicked, this, &PrismTankPage::swapImages);
    connect(m_generateBtn, &ElaPushButton::clicked, this, &PrismTankPage::generatePrism);
    connect(m_saveBtn, &ElaPushButton::clicked, this, &PrismTankPage::savePrismImage);
    connect(m_copyBtn, &QPushButton::clicked, this, &PrismTankPage::copyToClipboard);
    for (auto* combo : {m_mode.combo, m_pitch.combo, m_align.combo}) connect(combo, &ElaComboBox::currentIndexChanged, this, &PrismTankPage::settingChanged);
    for (auto* slider : {m_blur.slider, m_weight.slider}) connect(slider, &ElaSlider::valueChanged, this, &PrismTankPage::settingChanged);

    m_view->onChanged = [this](const int view) {
        // The slits stand on the pixels of A; one slit further they stand on those of B.
        m_phase.slider->setValue(view == OnlyB ? m_pitch.combo->currentData().toInt() : 0);
        updateReveal();
    };
    for (auto* slider : {m_phase.slider, m_contrast.slider, m_gamma.slider}) connect(slider, &ElaSlider::valueChanged, this, &PrismTankPage::updateReveal);
    connect(m_zoom.slider, &ElaSlider::valueChanged, this, [this](const int v) { m_previewCanvas->setZoom(v); });

    retranslate();
    settingChanged();
    updateActions();
}

void PrismTankPage::retranslate() {
    m_previewCanvas->retranslate();
    m_frame->setTitle(tr("Prism Tank"), tr("Weaves two pictures into one. Slits over the result, or strong contrast, bring out each of them; the near and far mode shows B close up and A when the picture is small. The pictures stay on this computer."));
    refreshSlots();
    m_swapBtn->setToolTip(tr("Swap"));
    m_swapBtn->setAccessibleName(tr("Swap"));

    m_mode.label->setText(tr("Method"));
    m_mode.combo->setItemText(0, tr("Checkerboard"));
    m_mode.combo->setItemText(1, tr("Vertical stripes"));
    m_mode.combo->setItemText(2, tr("Horizontal stripes"));
    m_mode.combo->setItemText(3, tr("Near and far"));
    m_blur.label->setText(tr("Blur of A"));
    m_weight.label->setText(tr("Weight of B"));
    m_pitch.label->setText(tr("Width of the squares or stripes"));
    for (int i = 0; i < m_pitch.combo->count(); ++i) m_pitch.combo->setItemText(i, tr("%1 pixels").arg(i + 1));
    m_align.label->setText(tr("Fit"));
    m_align.combo->setItemText(0, tr("Keep Aspect Ratio (Fit)"));
    m_align.combo->setItemText(1, tr("Crop Center (Fill)"));
    m_align.combo->setItemText(2, tr("Stretch to Fill"));

    m_effect.title->setText(tr("Effect"));
    m_view->setText(Whole, tr("Whole"));
    m_view->setText(OnlyA, tr("Only A"));
    m_view->setText(OnlyB, tr("Only B"));
    m_openBtn->setText(tr("Check a picture..."));
    m_openBtn->setToolTip(tr("Open a finished picture and look for the two inside it. The method and width on the left must match."));
    m_copyBtn->setText(tr("Copy"));
    m_phase.label->setText(tr("Shift the slits"));
    m_zoom.label->setText(tr("Zoom"));
    m_contrast.label->setText(tr("Contrast"));
    m_gamma.label->setText(tr("Lighten dark parts"));
    m_invertBtn->setText(tr("Invert"));
    m_thresholdBtn->setText(tr("Only black and white"));
    ui::setButtonText(m_generateBtn, tr("Generate"));
    ui::setButtonText(m_saveBtn, tr("Save Image..."));
    refreshStatus();
}

void PrismTankPage::refreshSlots() {
    const auto refresh = [this](const image_common::PictureSlot& slot, const QImage& image, const QString& caption) {
        slot.show(image, caption, tr("Choose..."), image.isNull() ? tr("Choose a picture or drop one here")
                                                                  : tr("%1x%2 px").arg(image.width()).arg(image.height()));
    };
    refresh(m_slotA, m_imageA, tr("Picture A"));
    refresh(m_slotB, m_imageB, tr("Picture B"));
}

void PrismTankPage::updateActions() {
    const bool shown = !m_prismImg.isNull();
    const bool made = shown && !m_inspecting;
    m_swapBtn->setVisible(!m_imageA.isNull() || !m_imageB.isNull());
    m_copyBtn->setVisible(made);
    m_viewBox->setVisible(shown);
    m_lens->setVisible(shown);
    m_generateBtn->setVisible(!made);
    m_generateBtn->setEnabled(!m_imageA.isNull() && !m_imageB.isNull());
    m_saveBtn->setVisible(made);
    refreshStatus();
}

void PrismTankPage::refreshStatus() {
    if (m_inspecting) m_frame->setStatus(tr("%1x%2 px, opened to check").arg(m_prismImg.width()).arg(m_prismImg.height()));
    else if (!m_prismImg.isNull()) m_frame->setStatus(tr("%1x%2 px, follows your changes").arg(m_prismImg.width()).arg(m_prismImg.height()));
    else m_frame->setStatus(m_imageA.isNull() || m_imageB.isNull() ? tr("Choose two pictures first") : QString());
}

void PrismTankPage::settingChanged() {
    const bool blend = m_mode.combo->currentIndex() == 3;
    m_blend->setVisible(blend);
    m_more->setModified(m_pitch.combo->currentIndex() > 0 || m_align.combo->currentIndex() > 0);
    const int pitch = m_pitch.combo->currentData().toInt();
    m_phase.slider->setMaximum(std::max(1, pitch * 2 - 1));
    // Slits cannot tell the pictures apart when they were blended.
    if (blend) m_view->setCurrent(Whole);
    m_view->setVisible(!blend);
    if (m_view->current() == OnlyB) m_phase.slider->setValue(pitch);
    updateReveal();
    if (!m_prismImg.isNull() && !m_inspecting) m_updateTimer->start();
}

void PrismTankPage::updateReveal() {
    GratingOverlayConfig slits;
    slits.enabled = m_view->current() != Whole;
    slits.gratingType = static_cast<SynthesisMode>(m_mode.combo->currentData().toInt());
    slits.pitch = m_pitch.combo->currentData().toInt();
    slits.offset = m_phase.slider->value();
    slits.maskColor = Qt::black;
    m_previewCanvas->setGratingConfig(slits);
    m_phase.setVisible(slits.enabled);

    ContrastRevealerConfig lens;
    lens.enabled = m_contrast.modified() || m_gamma.modified() || m_invertBtn->isChecked() || m_thresholdBtn->isChecked();
    lens.contrast = m_contrast.slider->value();
    lens.gamma = m_gamma.slider->value() / 10.0;
    lens.invert = m_invertBtn->isChecked();
    lens.threshold = m_thresholdBtn->isChecked();
    lens.thresholdVal = 128;
    m_previewCanvas->setContrastConfig(lens);
    m_lens->setModified(lens.enabled);
}

QString PrismTankPage::choosePicture(const QString& title) {
    return QFileDialog::getOpenFileName(this, title, QString(), tr("Images (*.png *.jpg *.jpeg *.webp *.bmp)"));
}

bool PrismTankPage::loadImage(const QString& path, const bool second) {
    QString err;
    const QImage img = image_common::loadImageWithCap(path, &err);
    if (img.isNull()) {
        m_frame->setStatus((second ? tr("Failed to load Image B: %1") : tr("Failed to load Image A: %1")).arg(err), ui::Tone::Danger);
        return false;
    }
    const bool made = !m_prismImg.isNull() && !m_inspecting;
    (second ? m_imageB : m_imageA) = img;
    refreshSlots();
    updateActions();
    if (made) generatePrism();
    return true;
}

void PrismTankPage::inspectImage(const QString& path) {
    QString err;
    const QImage img = image_common::loadImageWithCap(path, &err);
    if (img.isNull()) {
        m_frame->setStatus(tr("Failed to load image: %1").arg(err), ui::Tone::Danger);
        return;
    }
    m_updateTimer->stop();
    m_prismImg = img;
    m_inspecting = true;
    m_previewCanvas->setImage(m_prismImg);
    updateActions();
}

void PrismTankPage::swapImages() {
    std::swap(m_imageA, m_imageB);
    refreshSlots();
    updateActions();
    if (!m_prismImg.isNull() && !m_inspecting) generatePrism();
}

void PrismTankPage::generatePrism() {
    m_updateTimer->stop();
    if (m_imageA.isNull() || m_imageB.isNull()) return;

    PrismOptions opts;
    opts.mode = static_cast<SynthesisMode>(m_mode.combo->currentData().toInt());
    opts.pitch = m_pitch.combo->currentData().toInt();
    opts.alignMode = static_cast<AlignMode>(m_align.combo->currentData().toInt());
    opts.blurRadius = m_blur.slider->value();
    opts.blendWeight = m_weight.slider->value() / 100.0;

    const auto result = PrismTank::generate(m_imageA, m_imageB, opts);
    // A failed run must not leave the previous picture to be saved as if it were this one.
    m_prismImg = result.success ? result.resultImage : QImage();
    m_inspecting = false;
    m_previewCanvas->setImage(m_prismImg);
    updateReveal();
    updateActions();
    if (!result.success) m_frame->setStatus(tr("Generation failed: %1").arg(result.errorMessage), ui::Tone::Danger);
}

void PrismTankPage::savePrismImage() {
    // Changes still waiting for the timer belong in the saved picture.
    if (m_updateTimer->isActive()) generatePrism();
    if (m_prismImg.isNull()) return;

    const QString dest = QFileDialog::getSaveFileName(
        this, tr("Save Prism Tank Image"), "prism_tank.png",
        tr("PNG Images (*.png);;JPEG Images (*.jpg)"),
        nullptr, QFileDialog::DontConfirmOverwrite);

    if (dest.isEmpty()) return;

    switch (image_common::saveImageNewOnly(m_prismImg, dest)) {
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

void PrismTankPage::copyToClipboard() {
    if (m_updateTimer->isActive()) generatePrism();
    if (m_prismImg.isNull()) return;
    if (image_common::copyImage(m_prismImg)) m_frame->setStatus(tr("Image copied to clipboard!"), ui::Tone::Success);
    else m_frame->setStatus(tr("Another program is using the clipboard. Try again."), ui::Tone::Danger);
}

void PrismTankPage::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void PrismTankPage::dropEvent(QDropEvent* event) {
    const auto paths = image_common::localFiles(event->mimeData());
    if (paths.isEmpty()) return;

    bool loaded = false;
    if (paths.size() == 1) {
        // A single picture goes to the slot it is dropped on, otherwise to the empty one, otherwise it is checked.
        const auto position = event->position().toPoint();
        const bool onA = m_slotA.contains(this, position);
        const bool onB = m_slotB.contains(this, position);
        if (!onA && !onB && !m_imageA.isNull() && !m_imageB.isNull()) {
            inspectImage(paths.first());
            return;
        }
        loaded = loadImage(paths.first(), onB || (!onA && !m_imageA.isNull()));
    } else {
        for (int i = 0; i < 2; ++i) loaded = loadImage(paths.at(i), i == 1) || loaded;
    }
    if (loaded && !m_imageA.isNull() && !m_imageB.isNull() && (m_prismImg.isNull() || m_inspecting)) generatePrism();
}

} // namespace prism
