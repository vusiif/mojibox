#include "PhantomTankPage.h"
#include "ImageIoHelpers.h"
#include "ImagePreviewHelpers.h"
#include "PhantomTank.h"
#include "UiTheme.h"

#include <ElaPushButton.h>

#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QPainter>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QTimer>

namespace phantom {

class PhantomPreviewCanvas : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(phantom::PhantomPreviewCanvas)

public:
    void retranslate() {
        setAccessibleDescription(tr("Generated Phantom Tank preview will appear here"));
        update();
    }

    enum class BgMode {
        White,
        Black,
        Checkerboard,
        SliderValue
    };

    explicit PhantomPreviewCanvas(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumHeight(200);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        ui::onThemeChanged(this, [this] { update(); });
    }

    void setImage(const QImage& img) {
        m_image = img;
        update();
    }

    void setBgMode(BgMode mode) {
        m_bgMode = mode;
        update();
    }

    void setLuminance(int lum) {
        m_luminance = std::clamp(lum, 0, 255);
        if (m_bgMode == BgMode::SliderValue) {
            update();
        }
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);

        const QRect r = rect();
        if (m_image.isNull()) {
            // The backgrounds only mean something behind a picture; empty, the area follows the theme.
            image_common::paintPreviewFrame(p, r, /*fillWell=*/true, /*useStrongBorder=*/false);
            p.setPen(ui::activePalette().textSecondary);
            p.drawText(r.adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap, accessibleDescription());
            return;
        }

        // Literal backgrounds: they show what the finished picture does.
        p.save();
        p.setClipPath(image_common::previewFramePath(r));
        if (m_bgMode == BgMode::White) {
            p.fillRect(r, Qt::white);
        } else if (m_bgMode == BgMode::Black) {
            p.fillRect(r, Qt::black);
        } else if (m_bgMode == BgMode::SliderValue) {
            p.fillRect(r, QColor(m_luminance, m_luminance, m_luminance));
        } else {
            image_common::paintCheckerboard(p, r, 12);
        }

        const QSize scaledSize = m_image.size().scaled(r.size() - QSize(16, 16), Qt::KeepAspectRatio);
        const int px = (r.width() - scaledSize.width()) / 2;
        const int py = (r.height() - scaledSize.height()) / 2;
        p.drawImage(QRect(px, py, scaledSize.width(), scaledSize.height()), m_image);
        p.restore();

        // Outer themed border
        image_common::paintPreviewFrame(p, r, /*fillWell=*/false, /*useStrongBorder=*/false);
    }

private:
    QImage m_image;
    BgMode m_bgMode{BgMode::White};
    int m_luminance{255};
};

PhantomTankPage::PhantomTankPage(QWidget* parent)
    : ToolPage(parent), m_job(this, [this](const PhantomResult& result) { showResult(result); }),
      m_tuneJob(this, [this](const std::optional<MirageTuneParams>& tune) { if (tune) applyTune(*tune); updateActions(); }) {
    setObjectName("phantomTankPage");
    setAcceptDrops(true);
    m_frame = new ui::ToolFrame(this);

    // Left: the two pictures and the settings.
    auto* sources = new QWidget(m_frame->content());
    auto* sourcesLayout = new QVBoxLayout(sources);
    sourcesLayout->setContentsMargins(0, 0, 0, 0);
    sourcesLayout->setSpacing(8);
    auto* slotRow = new QHBoxLayout;
    slotRow->setSpacing(4);
    m_surface = image_common::makePictureSlot(sources, "phantomSurface");
    m_hidden = image_common::makePictureSlot(sources, "phantomHidden");
    m_swapBtn = ui::flatButton(sources, "phantomSwap", ElaIconType::RightLeft);
    slotRow->addWidget(m_surface.button, 1);
    slotRow->addWidget(m_swapBtn);
    slotRow->addWidget(m_hidden.button, 1);
    sourcesLayout->addLayout(slotRow);

    m_mode = image_common::addChoice(sourcesLayout, sources, "phantomMode", {0, 1, 2, 3});

    m_more = new ui::MoreOptions(sources);
    auto* box = m_more->box();
    auto* moreLayout = new QVBoxLayout(box);
    moreLayout->setContentsMargins(0, 0, 0, 0);
    moreLayout->setSpacing(6);
    auto* grid = image_common::makeSliderGrid();
    const auto setting = [&](image_common::SliderRow& target, const char* name, const int low, const int high, const int initial) {
        target = image_common::addSlider(grid, box, name, low, high, initial);
        connect(target.slider, &ElaSlider::valueChanged, this, [this] { settingChanged(); });
    };
    setting(m_whiteMin, "phantomWhiteMin", 30, 220, 128);
    setting(m_blackMax, "phantomBlackMax", 30, 220, 128);
    setting(m_surfaceBri, "phantomSurfaceBrightness", -50, 50, 0);
    setting(m_surfaceCon, "phantomSurfaceContrast", -50, 50, 0);
    setting(m_hiddenBri, "phantomHiddenBrightness", -50, 50, 0);
    setting(m_hiddenCon, "phantomHiddenContrast", -50, 50, 0);
    moreLayout->addLayout(grid);
    m_autoTuneBtn = ui::flatButton(box, "phantomAutoTune", ElaIconType::WandMagicSparkles, ui::FlatKind::Outline);
    moreLayout->addWidget(m_autoTuneBtn, 0, Qt::AlignLeft);
    m_align = image_common::addChoice(moreLayout, box, "phantomFit", {0, 1, 2});
    m_size = image_common::addChoice(moreLayout, box, "phantomSize", {static_cast<int>(SizeMode::SurfaceImageSize),
        static_cast<int>(SizeMode::HiddenImageSize), static_cast<int>(SizeMode::FitBoundingBox)});
    sourcesLayout->addWidget(m_more);
    sourcesLayout->addStretch();

    // Right: the result on different backgrounds.
    m_effect = ui::makePane(m_frame->content());
    m_background = new ui::Segmented(m_effect.widget);
    for (const auto* name : {"phantomWhite", "phantomBlack", "phantomGrid"}) m_background->add(name);
    auto* fade = m_background->add("phantomFade");
    m_copyBtn = ui::flatButton(m_effect.widget, "phantomCopy", ElaIconType::Copy);
    m_effect.header->addWidget(m_background);
    m_effect.header->addWidget(m_copyBtn);
    m_previewCanvas = new PhantomPreviewCanvas(m_effect.widget);
    m_previewCanvas->setObjectName("phantomCanvas");
    m_effect.body->addWidget(m_previewCanvas, 1);
    m_bgRow = new QWidget(m_effect.widget);
    auto* bgLayout = new QHBoxLayout(m_bgRow);
    bgLayout->setContentsMargins(0, 0, 0, 0);
    m_bgLabel = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_bgRow);
    m_bgLabel->setWordWrap(false);
    m_bgSlider = new ElaSlider(Qt::Horizontal, m_bgRow);
    m_bgSlider->setObjectName("phantomBackground");
    m_bgSlider->setRange(0, 255);
    m_bgSlider->setValue(255);
    bgLayout->addWidget(m_bgLabel);
    bgLayout->addWidget(m_bgSlider, 1);
    m_bgRow->hide();
    m_effect.body->addWidget(m_bgRow);
    m_frame->addSplit(sources, m_effect.widget, 2, 3)->setObjectName("phantomWorkspace");

    m_generateBtn = new ElaPushButton(this);
    m_generateBtn->setObjectName("phantomGenerate");
    ui::primaryButton(m_generateBtn);
    m_saveBtn = new ElaPushButton(this);
    m_saveBtn->setObjectName("phantomSave");
    ui::primaryButton(m_saveBtn);
    m_frame->addFooterButton(m_generateBtn);
    m_frame->addFooterButton(m_saveBtn);

    m_fadeTimer = new QTimer(this);
    m_fadeTimer->setInterval(25);
    connect(m_fadeTimer, &QTimer::timeout, this, &PhantomTankPage::onFadeTimerTick);
    m_updateTimer = new QTimer(this);
    m_updateTimer->setSingleShot(true);
    m_updateTimer->setInterval(200);
    connect(m_updateTimer, &QTimer::timeout, this, [this] {
        // Large pictures take a moment, so a slider is not followed while it is held.
        for (const auto* setting : {&m_whiteMin, &m_blackMax, &m_surfaceBri, &m_surfaceCon, &m_hiddenBri, &m_hiddenCon})
            if (setting->slider->isSliderDown()) { m_updateTimer->start(); return; }
        generatePhantom();
    });

    connect(m_surface.button, &QPushButton::clicked, this, &PhantomTankPage::chooseSurfaceImage);
    connect(m_hidden.button, &QPushButton::clicked, this, &PhantomTankPage::chooseHiddenImage);
    connect(m_swapBtn, &QPushButton::clicked, this, &PhantomTankPage::swapImages);
    connect(m_autoTuneBtn, &QPushButton::clicked, this, &PhantomTankPage::onAutoOptimizeClicked);
    connect(m_generateBtn, &ElaPushButton::clicked, this, &PhantomTankPage::generatePhantom);
    connect(m_saveBtn, &ElaPushButton::clicked, this, &PhantomTankPage::savePhantomImage);
    connect(m_copyBtn, &QPushButton::clicked, this, &PhantomTankPage::copyToClipboard);
    for (auto* combo : {m_mode.combo, m_align.combo, m_size.combo})
        connect(combo, &ElaComboBox::currentIndexChanged, this, &PhantomTankPage::settingChanged);

    m_background->onChanged = [this](const int background) { showBackground(background); };
    // Choosing the fade again restarts it after the user stopped it with the slider.
    connect(fade, &QPushButton::clicked, m_fadeTimer, qOverload<>(&QTimer::start));
    connect(m_bgSlider, &ElaSlider::sliderPressed, m_fadeTimer, &QTimer::stop);
    connect(m_bgSlider, &ElaSlider::valueChanged, m_previewCanvas, [this](const int v) { m_previewCanvas->setLuminance(v); });

    retranslate();
    updateActions();
}

void PhantomTankPage::refreshSlots() {
    const auto refresh = [this](const image_common::PictureSlot& slot, const QImage& image, const QString& caption) {
        slot.show(image, caption, tr("Choose..."), image.isNull() ? tr("Choose a picture or drop one here")
                                                                  : tr("%1x%2 px").arg(image.width()).arg(image.height()));
    };
    refresh(m_surface, m_surfaceImg, tr("Seen on white"));
    refresh(m_hidden, m_hiddenImg, tr("Seen on black"));
}

void PhantomTankPage::updateActions() {
    const bool ready = !m_surfaceImg.isNull() && !m_hiddenImg.isNull();
    const bool made = !m_phantomImg.isNull();
    m_swapBtn->setVisible(!m_surfaceImg.isNull() || !m_hiddenImg.isNull());
    m_autoTuneBtn->setEnabled(ready && !m_tuneJob.busy());
    m_background->setVisible(made);
    m_copyBtn->setVisible(made);
    m_generateBtn->setVisible(!made);
    m_generateBtn->setEnabled(ready && !m_job.busy());
    m_saveBtn->setVisible(made);
    refreshHint();
}

void PhantomTankPage::refreshHint() {
    if (m_job.busy() || m_tuneJob.busy()) m_frame->setStatus(tr("Making the picture..."));
    else if (!m_phantomImg.isNull())
        m_frame->setStatus(tr("%1x%2 px, follows your changes").arg(m_phantomImg.width()).arg(m_phantomImg.height()));
    else m_frame->setStatus(m_surfaceImg.isNull() || m_hiddenImg.isNull() ? tr("Choose two pictures first") : QString());
}

void PhantomTankPage::showBackground(const int background) {
    using BgMode = PhantomPreviewCanvas::BgMode;
    const bool fading = background == Fade;
    if (fading) {
        m_previewCanvas->setLuminance(m_bgSlider->value());
        m_fadeTimer->start();
    } else {
        m_fadeTimer->stop();
    }
    m_bgRow->setVisible(fading);
    m_previewCanvas->setBgMode(background == White ? BgMode::White : background == Black ? BgMode::Black
        : background == Grid ? BgMode::Checkerboard : BgMode::SliderValue);
}

void PhantomTankPage::settingChanged() {
    bool modified = m_align.combo->currentIndex() > 0 || m_size.combo->currentIndex() > 0;
    for (const auto* setting : {&m_whiteMin, &m_blackMax, &m_surfaceBri, &m_surfaceCon, &m_hiddenBri, &m_hiddenCon})
        modified = modified || setting->modified();
    m_more->setModified(modified);
    if (following()) m_updateTimer->start();
}

void PhantomTankPage::onDeactivated() {
    m_fadeTimer->stop();
}

void PhantomTankPage::retranslate() {
    m_previewCanvas->retranslate();
    m_frame->setTitle(tr("Phantom Tank"), tr("Makes a PNG that shows one picture on white and another on black. The pictures stay on this computer."));
    refreshSlots();
    m_swapBtn->setToolTip(tr("Swap"));
    m_swapBtn->setAccessibleName(tr("Swap"));

    m_mode.label->setText(tr("Colour"));
    m_mode.combo->setItemText(0, tr("Black and white (cleanest)"));
    m_mode.combo->setItemText(1, tr("Colour on white"));
    m_mode.combo->setItemText(2, tr("Colour on black"));
    m_mode.combo->setItemText(3, tr("Colour on both"));

    m_whiteMin.label->setText(tr("White: darkest"));
    m_blackMax.label->setText(tr("Black: brightest"));
    m_surfaceBri.label->setText(tr("White: brightness"));
    m_surfaceCon.label->setText(tr("White: contrast"));
    m_hiddenBri.label->setText(tr("Black: brightness"));
    m_hiddenCon.label->setText(tr("Black: contrast"));
    m_autoTuneBtn->setText(tr("Adjust automatically"));

    m_align.label->setText(tr("Fit"));
    m_align.combo->setItemText(0, tr("Keep Aspect Ratio (Fit)"));
    m_align.combo->setItemText(1, tr("Crop Center (Fill)"));
    m_align.combo->setItemText(2, tr("Stretch to Fill"));
    m_size.label->setText(tr("Output size"));
    m_size.combo->setItemText(0, tr("Same as the white picture"));
    m_size.combo->setItemText(1, tr("Same as the black picture"));
    m_size.combo->setItemText(2, tr("Large enough for both"));

    m_effect.title->setText(tr("Effect"));
    m_background->setText(White, tr("White"));
    m_background->setText(Black, tr("Black"));
    m_background->setText(Grid, tr("Grid"));
    m_background->setText(Fade, tr("Fade"));
    m_bgLabel->setText(tr("Background Brightness:"));
    m_copyBtn->setText(tr("Copy"));
    ui::setButtonText(m_generateBtn, tr("Generate"));
    ui::setButtonText(m_saveBtn, tr("Save As PNG..."));
    refreshHint();
}

void PhantomTankPage::chooseSurfaceImage() {
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Select Surface Image"), QString(),
        tr("Images (*.png *.jpg *.jpeg *.webp *.bmp)"));
    if (!file.isEmpty()) {
        loadImage(file, false);
    }
}

void PhantomTankPage::chooseHiddenImage() {
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Select Hidden Image"), QString(),
        tr("Images (*.png *.jpg *.jpeg *.webp *.bmp)"));
    if (!file.isEmpty()) {
        loadImage(file, true);
    }
}

void PhantomTankPage::loadImage(const QString& path, const bool hidden) {
    QString err;
    const QImage img = image_common::loadImageWithCap(path, &err);
    if (img.isNull()) {
        m_frame->setStatus((hidden ? tr("Failed to load hidden image: %1") : tr("Failed to load surface image: %1")).arg(err),
                           ui::Tone::Danger);
        return;
    }
    m_tuneJob.drop();  // it was for the pictures before
    (hidden ? m_hiddenImg : m_surfaceImg) = img;
    refreshSlots();
    updateActions();
    if (following()) generatePhantom();
}

void PhantomTankPage::swapImages() {
    m_tuneJob.drop();
    std::swap(m_surfaceImg, m_hiddenImg);
    refreshSlots();
    updateActions();
    if (following()) generatePhantom();
}

void PhantomTankPage::onAutoOptimizeClicked() {
    if (m_surfaceImg.isNull() || m_hiddenImg.isNull()) return;

    m_tuneJob.run([surface = m_surfaceImg, hidden = m_hiddenImg] { return std::optional(PhantomTank::autoOptimize(surface, hidden)); });
    updateActions();
}

void PhantomTankPage::applyTune(const MirageTuneParams& tune) {
    m_whiteMin.slider->setValue(tune.whiteMin);
    m_blackMax.slider->setValue(tune.blackMax);
    m_surfaceBri.slider->setValue(tune.surfaceBrightness);
    m_surfaceCon.slider->setValue(tune.surfaceContrast);
    m_hiddenBri.slider->setValue(tune.hiddenBrightness);
    m_hiddenCon.slider->setValue(tune.hiddenContrast);

    generatePhantom();
}

void PhantomTankPage::generatePhantom() {
    m_updateTimer->stop();
    if (m_surfaceImg.isNull() || m_hiddenImg.isNull()) return;

    PhantomOptions opts;
    opts.mode = static_cast<Mode>(m_mode.combo->currentData().toInt());
    opts.alignMode = static_cast<AlignMode>(m_align.combo->currentData().toInt());
    opts.sizeMode = static_cast<SizeMode>(m_size.combo->currentData().toInt());
    opts.whiteMin = m_whiteMin.slider->value();
    opts.blackMax = m_blackMax.slider->value();
    opts.surfaceBrightness = m_surfaceBri.slider->value();
    opts.surfaceContrast = m_surfaceCon.slider->value();
    opts.hiddenBrightness = m_hiddenBri.slider->value();
    opts.hiddenContrast = m_hiddenCon.slider->value();

    m_job.run([surface = m_surfaceImg, hidden = m_hiddenImg, opts] { return PhantomTank::generate(surface, hidden, opts); });
    updateActions();
}

void PhantomTankPage::showResult(const PhantomResult& result) {
    // A failed run must not leave the previous picture to be saved as if it were this one.
    m_phantomImg = result.success ? result.resultImage : QImage();
    m_previewCanvas->setImage(m_phantomImg);
    updateActions();
    const auto then = std::exchange(m_then, nullptr);
    if (!result.success) m_frame->setStatus(tr("Generation failed: %1").arg(result.errorMessage), ui::Tone::Danger);
    else if (then) then();
}

bool PhantomTankPage::waitFor(std::function<void()> action) {
    // Changes still waiting for the timer belong in the saved picture.
    if (m_updateTimer->isActive()) generatePhantom();
    if (!m_job.busy()) return false;
    m_then = std::move(action);
    return true;
}

void PhantomTankPage::savePhantomImage() {
    if (waitFor([this] { savePhantomImage(); }) || m_phantomImg.isNull()) return;

    const QString dest = QFileDialog::getSaveFileName(
        this, tr("Save Phantom Tank PNG"), "phantom_tank.png",
        tr("PNG Images (*.png)"), nullptr, QFileDialog::DontConfirmOverwrite);

    if (dest.isEmpty()) return;

    switch (image_common::saveImageNewOnly(m_phantomImg, dest, "PNG")) {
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

void PhantomTankPage::copyToClipboard() {
    if (waitFor([this] { copyToClipboard(); }) || m_phantomImg.isNull()) return;
    if (image_common::copyImage(m_phantomImg)) m_frame->setStatus(tr("Image copied to clipboard!"), ui::Tone::Success);
    else m_frame->setStatus(tr("Another program is using the clipboard. Try again."), ui::Tone::Danger);
}

void PhantomTankPage::onFadeTimerTick() {
    int cur = m_bgSlider->value();
    cur += m_fadeDirection;
    if (cur >= 255) {
        cur = 255;
        m_fadeDirection = -4;
    } else if (cur <= 0) {
        cur = 0;
        m_fadeDirection = 4;
    }
    m_bgSlider->setValue(cur);
}

void PhantomTankPage::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void PhantomTankPage::dropEvent(QDropEvent* event) {
    const auto paths = image_common::localFiles(event->mimeData());
    if (paths.isEmpty()) return;

    const bool wasMade = following();
    if (paths.size() == 1) {
        // A single picture goes to the slot it is dropped on, otherwise to the empty one.
        const auto position = event->position().toPoint();
        loadImage(paths.first(), m_hidden.contains(this, position) || (!m_surface.contains(this, position) && !m_surfaceImg.isNull()));
    } else {
        for (int i = 0; i < 2; ++i) loadImage(paths.at(i), i == 1);
    }
    if (!wasMade && !m_surfaceImg.isNull() && !m_hiddenImg.isNull()) generatePhantom();
}

} // namespace phantom
