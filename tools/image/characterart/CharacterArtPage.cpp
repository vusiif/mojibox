#include "CharacterArtPage.h"
#include "../common/ImagePreviewHelpers.h"
#include "fun_progress/FunProgressBar.h"
#include "services/AppSettings.h"
#include "AiReport.h"
#include <ElaCheckBox.h>
#include <ElaPushButton.h>
#include <ElaSpinBox.h>
#include <ElaDoubleSpinBox.h>
#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include <ElaScrollArea.h>
#include <QBuffer>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QPainter>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QtConcurrentRun>

class ArtCanvas : public QWidget {
public:
    explicit ArtCanvas(QWidget* parent = nullptr) : QWidget(parent) {
        ui::onThemeChanged(this, [this] { update(); });
    }
    void setImage(const QImage& image) { m_image = image; updateSize(); }
    void setZoom(const int percent) { m_zoom = percent / 100.0; updateSize(); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        const auto pal = ui::activePalette();
        painter.fillRect(rect(), m_image.isNull() ? pal.wellBg : pal.surfaceBg);
        if (!m_image.isNull()) {
            painter.setRenderHint(QPainter::SmoothPixmapTransform, m_zoom < 1);
            painter.scale(m_zoom, m_zoom);
            painter.drawImage(0, 0, m_image);
        }
    }
private:
    void updateSize() { setFixedSize(m_image.isNull() ? QSize(1, 1) : QSize(qRound(m_image.width() * m_zoom), qRound(m_image.height() * m_zoom))); update(); }
    QImage m_image; double m_zoom = 1;
};
using namespace characterart;

CharacterArtPage::CharacterArtPage(QWidget* parent, AppSettings* settings)
    : ToolPage(parent), m_settings(settings), m_ai(new CharacterArtAi(settings, this)), m_font(loadFont()) {
    setObjectName("characterArtPage");
    m_copyWriter = [](const QString& text) { auto* clipboard = QApplication::clipboard(); clipboard->setText(text); return clipboard->ownsClipboard(); };
    setAcceptDrops(true);
    m_frame = new ui::ToolFrame(this);
    m_frame->status()->setObjectName("artStatus");
    m_frame->status()->setTextFormat(Qt::PlainText);

    // Left: the picture and what it is drawn with.
    m_input = ui::makePane(m_frame->content());
    auto* box = m_input.widget;
    m_clear = ui::flatButton(box, "artClear");
    m_input.header->addWidget(m_clear);
    m_slot = image_common::makePictureSlot(box, "artOpen");
    m_input.body->addWidget(m_slot.button);

    const auto combo = [](QWidget* parent, const char* name) {
        auto* field = new ElaComboBox(parent);
        field->setObjectName(name);
        // Long names must not widen the narrow column.
        field->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        field->setMinimumContentsLength(10);
        return field;
    };
    const auto check = [](QWidget* parent, const char* name, const bool on) {
        auto* field = new ElaCheckBox(parent);
        field->setObjectName(name);
        field->setChecked(on);
        return field;
    };
    const auto number = [](QWidget* parent, const char* name, const double low, const double high, const double step, const double value) {
        auto* field = new ElaDoubleSpinBox(parent);
        field->setObjectName(name);
        field->setRange(low, high);
        field->setSingleStep(step);
        field->setValue(value);
        return field;
    };
    m_form = ui::makeForm();
    const auto add = [](QFormLayout* form, QWidget* parent, QLabel*& name, QWidget* field) {
        name = ui::label({}, ui::kBodySize, ui::Tone::Secondary, parent);
        form->addRow(name, field);
    };
    m_mode = combo(box, "artMode");
    for (const auto* mode : {"classic", "silhouette", "poetic", "ai"}) m_mode->addItem(QString(), QString(mode));
    add(m_form, box, m_modeLabel, m_mode);
    m_columns = new ElaSpinBox(box);
    m_columns->setObjectName("artColumns");
    m_columns->setRange(10, MaxColumns);
    m_columns->setValue(m_classicColumns);
    add(m_form, box, m_columnsLabel, m_columns);

    m_palette = combo(box, "artPalette");
    for (const auto& palette : m_font.palettes) m_palette->addItem({}, palette.id);
    m_palette->addItem(QString(), QStringLiteral("custom"));
    add(m_form, box, m_paletteLabel, m_palette);
    m_custom = new ElaLineEdit(box);
    m_custom->setObjectName("artCustomCharacters");
    m_custom->setMaxLength(2048);
    m_lastDefaultCustom = tr("春夏秋冬山水风月");
    m_custom->setText(m_lastDefaultCustom);
    add(m_form, box, m_customLabel, m_custom);
    m_includeSpace = check(box, "artIncludeSpace", true);
    m_form->addRow(m_includeSpace);

    m_silhouetteText = new ElaPlainTextEdit(box);
    m_silhouetteText->setObjectName("artSilhouetteText");
    m_silhouetteText->setFixedHeight(88);
    m_lastDefaultSilhouette = tr("春风吹过山谷，云影落在清溪之上。远峰如墨，近树含烟，岁月静静流淌在字里行间。");
    m_silhouetteText->setPlainText(m_lastDefaultSilhouette);
    add(m_form, box, m_silhouetteLabel, m_silhouetteText);
    m_repeatText = check(box, "artRepeatText", true);
    m_form->addRow(m_repeatText);

    m_fluency = number(box, "artFluency", 0, 1, .1, .5);
    add(m_form, box, m_fluencyLabel, m_fluency);
    m_allowPunct = check(box, "artAllowPunct", true);
    m_form->addRow(m_allowPunct);

    m_aiTheme = new ElaLineEdit(box);
    m_aiTheme->setObjectName("artAiTheme");
    m_aiTheme->setMaxLength(CharacterArtAi::MaxThemeUnits);
    add(m_form, box, m_aiThemeLabel, m_aiTheme);
    m_aiVision = ui::flatButton(box, "artAiVision", ElaIconType::Sparkles, ui::FlatKind::Outline);
    m_form->addRow(m_aiVision);
    m_aiStyle = combo(box, "artAiStyle");
    for (const auto* style : {"prose", "poem", "classical", "casual"}) m_aiStyle->addItem(QString(), QString(style));
    add(m_form, box, m_aiStyleLabel, m_aiStyle);
    m_aiHint = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, box);
    m_aiHint->setObjectName("artAiHint");
    m_aiHint->setWordWrap(true);
    m_aiHint->setTextFormat(Qt::PlainText);
    m_form->addRow(m_aiHint);
    m_aiReport = ui::aiReportButton(box, "artAiReport");
    m_form->addRow(m_aiReport);
    m_input.body->addLayout(m_form);

    m_more = new ui::MoreOptions(box);
    auto* more = m_more->box();
    m_moreForm = ui::makeForm();
    more->setLayout(m_moreForm);
    m_brightness = number(more, "artBrightness", -1, 1, .1, 0);
    add(m_moreForm, more, m_brightnessLabel, m_brightness);
    m_contrast = number(more, "artContrast", 0, 3, .1, 1);
    add(m_moreForm, more, m_contrastLabel, m_contrast);
    m_invert = check(more, "artInvert", false);
    m_moreForm->addRow(m_invert);
    m_denoise = check(more, "artDenoise", true);
    m_moreForm->addRow(m_denoise);
    m_autoThreshold = check(more, "artAutoThreshold", true);
    m_moreForm->addRow(m_autoThreshold);
    m_blankThreshold = number(more, "artBlankThreshold", .05, .98, .05, .85);
    add(m_moreForm, more, m_thresholdLabel, m_blankThreshold);
    m_input.body->addWidget(m_more);
    m_input.body->addStretch();

    // Right: the drawing in its original size.
    m_output = ui::makePane(m_frame->content());
    m_copy = ui::flatButton(m_output.widget, "artCopy", ElaIconType::Copy);
    m_txt = ui::flatButton(m_output.widget, "artSaveText", ElaIconType::FloppyDisk);
    m_png = ui::flatButton(m_output.widget, "artSavePng", ElaIconType::Image);
    for (auto* button : {m_copy, m_txt, m_png}) m_output.header->addWidget(button);
    m_preview = new ElaScrollArea(m_output.widget);
    m_preview->setObjectName("artPreview");
    m_preview->setFrameShape(QFrame::NoFrame);
    m_preview->setMinimumHeight(240);
    m_preview->setWidgetResizable(false);
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_preview->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    const auto stylePreviewArea = [preview = m_preview] {
        const auto pal = ui::activePalette();
        const auto metrics = ui::activeMetrics();
        preview->setStyleSheet(QStringLiteral(
                                   "#artPreview { background-color: %1; border: %2px solid %3; border-radius: %4px; }")
                                   .arg(pal.wellBg.name(QColor::HexArgb))
                                   .arg(std::max(1, metrics.borderWidth))
                                   .arg(pal.border.name(QColor::HexArgb))
                                   .arg(std::max(0, metrics.radiusMd)));
        if (auto* vp = preview->viewport()) {
            vp->setStyleSheet(QStringLiteral("background-color: %1;").arg(pal.wellBg.name(QColor::HexArgb)));
        }
    };
    stylePreviewArea();
    ui::onThemeChanged(m_preview, stylePreviewArea);
    m_canvas = new ArtCanvas(m_preview);
    m_preview->installEventFilter(this);
    m_preview->setWidget(m_canvas);
    m_canvas->setImage({});
    m_output.body->addWidget(m_preview, 1);
    m_zoomRow = new QWidget(m_output.widget);
    auto* zoomLayout = new QHBoxLayout(m_zoomRow);
    zoomLayout->setContentsMargins(0, 0, 0, 0);
    m_zoomLabel = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_zoomRow);
    m_zoom = new ElaSpinBox(m_zoomRow);
    m_zoom->setObjectName("artZoom");
    m_zoom->setRange(25, 200);
    m_zoom->setSingleStep(25);
    m_zoom->setValue(100);
    m_zoom->setSuffix("%");
    zoomLayout->addWidget(m_zoomLabel);
    zoomLayout->addWidget(m_zoom);
    zoomLayout->addStretch();
    m_output.body->addWidget(m_zoomRow);
    m_frame->addSplit(box, m_output.widget, 2, 3);

    m_aiPolish = new ElaPushButton(this);
    m_aiPolish->setObjectName("artAiPolish");
    m_stop = new ElaPushButton(this);
    m_stop->setObjectName("artCancel");
    m_generate = new ElaPushButton(this);
    m_generate->setObjectName("artGenerate");
    ui::primaryButton(m_generate);
    for (auto* button : {m_aiPolish, m_stop, m_generate}) m_frame->addFooterButton(button);
    m_progress = new ui::FunProgressBar(this);
    m_progress->setObjectName(QStringLiteral("characterArtProgress"));
    m_progress->setRange(0, 0);
    m_progress->hide();
    m_frame->addProgress(m_progress);

    connect(m_slot.button, &QPushButton::clicked, this, [this] { if (const auto path = QFileDialog::getOpenFileName(this, tr("Open image"), {}, tr("Images (*.png *.jpg *.jpeg)")); !path.isEmpty()) openImage(path); });
    connect(m_generate, &ElaPushButton::clicked, this, &CharacterArtPage::generate);
    connect(m_aiPolish, &ElaPushButton::clicked, this, [this] {
        if (!m_ai || !m_ai->canPolish() || isBusy()) return;
        m_message.clear();
        m_aiProgress.clear();
        m_ai->startPolish();
        refresh();
    });
    connect(m_aiVision, &QPushButton::clicked, this, [this] {
        if (!m_ai || isBusy() || m_source.isNull()) return;
        invalidate();
        m_ai->recognizeTheme(m_source);
        refresh();
    });
    connect(m_stop, &ElaPushButton::clicked, this, [this] { invalidate(); say(tr("Generation cancelled.")); });
    connect(m_clear, &QPushButton::clicked, this, [this] { invalidate(); m_source = {}; m_path.clear(); refreshSource(); refresh(); });
    connect(m_mode, &QComboBox::currentIndexChanged, this, [this] { updateModeState(); });
    connect(m_columns, qOverload<int>(&QSpinBox::valueChanged), this, [this](const int value) {
        if (isReadableMode()) m_readableColumns = value;
        else m_classicColumns = value;
        invalidate();
    });
    connect(m_palette, &QComboBox::currentIndexChanged, this, [this] { updateCustom(); });
    connect(m_custom, &QLineEdit::textChanged, this, [this] { updateCustom(); });
    connect(m_includeSpace, &ElaCheckBox::toggled, this, [this] { updateCustom(); });
    connect(m_autoThreshold, &ElaCheckBox::toggled, this, [this] { invalidate(); });
    connect(m_blankThreshold, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &CharacterArtPage::invalidate);
    connect(m_denoise, &ElaCheckBox::toggled, this, &CharacterArtPage::invalidate);
    connect(m_repeatText, &ElaCheckBox::toggled, this, &CharacterArtPage::invalidate);
    connect(m_silhouetteText, &QPlainTextEdit::textChanged, this, [this] {
        m_silhouetteError.clear();
        m_silhouetteUnsupported.clear();
        invalidate();
    });
    connect(m_fluency, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &CharacterArtPage::invalidate);
    connect(m_allowPunct, &ElaCheckBox::toggled, this, &CharacterArtPage::invalidate);
    connect(m_aiTheme, &QLineEdit::textChanged, this, [this] { invalidate(); });
    connect(m_aiStyle, &QComboBox::currentIndexChanged, this, [this] { invalidate(); });
    connect(m_brightness, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &CharacterArtPage::invalidate);
    connect(m_contrast, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &CharacterArtPage::invalidate);
    connect(m_invert, &ElaCheckBox::toggled, this, &CharacterArtPage::invalidate);
    connect(m_zoom, qOverload<int>(&QSpinBox::valueChanged), this, [this](const int value) { m_zoomChosen = true; m_canvas->setZoom(value); });
    connect(m_copy, &QPushButton::clicked, this, [this] { if (m_result.success()) { const bool ok = m_copyWriter(m_result.text); if (ok) m_keptText = m_result.text; say(ok ? tr("Text copied.") : tr("Another program is using the clipboard. Try again."), ok ? ui::Tone::Success : ui::Tone::Danger); } });
    connect(m_txt, &QPushButton::clicked, this, [this] { if (const auto path = QFileDialog::getSaveFileName(this, tr("Save TXT"), "character-art.txt", tr("Text files (*.txt)"), nullptr, QFileDialog::DontConfirmOverwrite); !path.isEmpty()) saveText(path); });
    connect(m_png, &QPushButton::clicked, this, [this] { if (const auto path = QFileDialog::getSaveFileName(this, tr("Export PNG"), "character-art.png", tr("PNG images (*.png)"), nullptr, QFileDialog::DontConfirmOverwrite); !path.isEmpty()) savePng(path); });

    if (m_settings) {
        connect(m_settings, &AppSettings::aiConfigurationChanged, this, [this] { invalidate(); });
    }
    connect(m_ai, &CharacterArtAi::progressChanged, this, [this](const QString& text) {
        m_aiProgress = text;
        refresh();
    });
    connect(m_ai, &CharacterArtAi::themeRecognized, this, [this](const AiThemeSuggestion& suggestion) {
        m_aiProgress.clear();
        {
            const QSignalBlocker blockTheme(m_aiTheme);
            m_aiTheme->setText(suggestion.theme);
        }
        const int styleIdx = m_aiStyle->findData(suggestion.style);
        if (styleIdx >= 0) {
            const QSignalBlocker blockStyle(m_aiStyle);
            m_aiStyle->setCurrentIndex(styleIdx);
        }
        say(tr("AI recognized theme: %1. Edit if needed, then click Generate.")
                .arg(suggestion.summary.isEmpty() ? suggestion.theme : suggestion.summary), ui::Tone::Success);
    });
    connect(m_ai, &CharacterArtAi::completed, this, [this](const AiArtResult& aiRes) {
        m_aiProgress.clear();
        m_aiStats = aiRes;
        m_result = aiRes.art;
        m_message = m_result.error;
        if (m_result.success()) {
            m_rendered = characterart::render(m_result, m_resultFont);
            if (m_rendered.isNull()) {
                m_result = {};
                m_aiStats.reset();
                m_message = tr("Could not render the character art.");
            }
            showDrawing();
        }
        refresh();
    });
    connect(m_ai, &CharacterArtAi::failed, this, [this](const QString& error) {
        m_aiProgress.clear();
        say(error, ui::Tone::Danger);
    });
    connect(m_ai, &CharacterArtAi::cancelled, this, [this] {
        m_aiProgress.clear();
        say(tr("Generation cancelled."));
    });

    connect(&m_worker, &QFutureWatcher<Work>::finished, this, [this] {
        if (m_submitted != m_revision) { refresh(); return; }
        if (const auto work = m_worker.result(); work.loading) {
            m_source = work.loaded.image; m_message = work.loaded.error;
            if (m_source.isNull()) m_path.clear();
            refreshSource();
        } else if (work.aiGrid) {
            if (!work.aiGrid->valid()) {
                m_message = work.aiGrid->error;
            } else {
                m_ai->startDraft(*work.aiGrid, m_font, m_lexicon, m_pendingAiOptions);
            }
        } else {
            m_silhouetteStats = work.silhouette;
            m_poeticStats = work.poetic;
            if (work.poetic) m_result = work.poetic->art;
            else if (work.silhouette) m_result = work.silhouette->art;
            else m_result = work.result;
            m_message = m_result.error;
            if (m_result.success()) {
                m_rendered = characterart::render(m_result, m_resultFont);
                if (m_rendered.isNull()) {
                    m_result = {};
                    m_silhouetteStats.reset();
                    m_poeticStats.reset();
                    m_message = tr("Could not render the character art.");
                }
                showDrawing();
            }
        }
        refresh();
    });
    retranslate();
    updateModeState();
}

bool CharacterArtPage::isSilhouetteMode() const {
    return m_mode && m_mode->currentData().toString() == QLatin1String("silhouette");
}

bool CharacterArtPage::isPoeticMode() const {
    return m_mode && m_mode->currentData().toString() == QLatin1String("poetic");
}

bool CharacterArtPage::isAiMode() const {
    return m_mode && m_mode->currentData().toString() == QLatin1String("ai");
}

bool CharacterArtPage::isReadableMode() const {
    return isSilhouetteMode() || isPoeticMode() || isAiMode();
}

bool CharacterArtPage::isBusy() const {
    return m_worker.isRunning() || (m_ai && m_ai->isBusy());
}

void CharacterArtPage::updateModeState() {
    m_silhouetteError.clear();
    m_silhouetteUnsupported.clear();
    const bool readable = isReadableMode();
    const bool silhouette = isSilhouetteMode();
    const bool poetic = isPoeticMode();
    const bool aiMode = isAiMode();
    {
        const QSignalBlocker block(m_columns);
        if (readable) {
            m_columns->setRange(MinReadableColumns, MaxReadableColumns);
            m_columns->setValue(m_readableColumns);
        } else {
            m_columns->setRange(10, MaxColumns);
            m_columns->setValue(m_classicColumns);
        }
    }
    m_form->setRowVisible(m_palette, !readable);
    m_moreForm->setRowVisible(m_autoThreshold, readable);
    m_moreForm->setRowVisible(m_blankThreshold, readable);
    m_moreForm->setRowVisible(m_denoise, readable);
    m_form->setRowVisible(m_repeatText, silhouette);
    m_form->setRowVisible(m_silhouetteText, silhouette);
    m_form->setRowVisible(m_fluency, poetic);
    m_form->setRowVisible(m_allowPunct, poetic);
    m_form->setRowVisible(m_aiTheme, aiMode);
    m_form->setRowVisible(m_aiVision, aiMode);
    m_form->setRowVisible(m_aiReport, aiMode);
    m_form->setRowVisible(m_aiStyle, aiMode);
    m_form->setRowVisible(m_aiHint, aiMode);
    updateCustom();
}

void CharacterArtPage::updateCustom() {
    invalidate(); m_customError.clear(); m_customUnsupported.clear();
    const bool readable = isReadableMode();
    const bool custom = !readable && m_palette->currentData().toString() == "custom";
    m_form->setRowVisible(m_custom, custom);
    m_form->setRowVisible(m_includeSpace, custom);
    if (readable) {
        m_resultFont = m_font;
        m_resultFont.cell = m_font.fullCell();
    } else if (custom) {
        const auto calibrated = calibrateCustom(m_font, m_custom->text(), m_includeSpace->isChecked());
        m_customUnsupported = calibrated.unsupported;
        m_customError = calibrated.unsupported.isEmpty() ? calibrated.error : QStringLiteral("unsupported");
        m_resultFont = calibrated.font;
        if (calibrated.success()) { m_resultFont.palettes = {calibrated.palette}; }
    } else {
        m_resultFont = m_font;
    }
    refresh();
}

CharacterArtPage::~CharacterArtPage() {
    if (m_cancel) m_cancel->store(true);
    if (m_ai) { m_ai->disconnect(this); m_ai->reset(); }
    m_worker.disconnect(this);
    if (m_worker.isRunning()) m_worker.waitForFinished();
}

QList<ToolPage::Unfinished> CharacterArtPage::unfinished() const {
    if (m_ai && m_ai->isBusy()) return {{tr("The AI is still working and its drawing will be lost."), true}};
    if (m_aiStats && m_result.success() && m_result.text != m_keptText) return {{tr("The AI drawing was not copied or saved and will be lost.")}};
    return {};
}

void CharacterArtPage::onDeactivated() { if (isBusy()) invalidate(); }

void CharacterArtPage::invalidate() {
    ++m_revision;
    if (m_cancel) m_cancel->store(true);
    if (m_ai) m_ai->reset();
    m_aiProgress.clear();
    m_result = {};
    m_silhouetteStats.reset();
    m_poeticStats.reset();
    m_aiStats.reset();
    m_rendered = {};
    m_canvas->setImage({});
    m_message.clear();
    m_messageTone = ui::Tone::Danger;
    refresh();
}

// Results of a run speak for themselves; m_message only ever holds what went wrong, unless said here.
void CharacterArtPage::say(const QString& message, const ui::Tone tone) {
    m_message = message;
    m_messageTone = tone;
    refresh();
}

// Until the user picks a zoom, a drawing is made small enough to be seen whole.
void CharacterArtPage::showDrawing() {
    m_canvas->setImage(m_rendered);
    fitDrawing();
}

bool CharacterArtPage::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_preview && event->type() == QEvent::Resize) fitDrawing();
    return ToolPage::eventFilter(watched, event);
}

void CharacterArtPage::fitDrawing() {
    if (m_zoomChosen || m_rendered.isNull()) return;
    // The zoom field appears below the first drawing and takes some of the height.
    const int below = m_zoomRow->isHidden() ? m_zoomRow->sizeHint().height() + 12 : 0;
    const auto room = m_preview->size() - QSize(8, 8 + below);
    const int fit = qBound(m_zoom->minimum(), qMin(100 * room.width() / m_rendered.width(), 100 * room.height() / m_rendered.height()), 100);
    const QSignalBlocker blocker(m_zoom);
    m_zoom->setValue(fit);
    m_canvas->setZoom(fit);
}

void CharacterArtPage::openImage(const QString& path) {
    if (isBusy() || !m_font.valid()) return;
    invalidate(); m_source = {}; m_path = path; refreshSource(); m_submitted = m_revision;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_worker.setFuture(QtConcurrent::run([path] { Work work; work.loading = true; work.loaded = loadImage(path); return work; }));
    refresh();
}

void CharacterArtPage::generate() {
    if (m_source.isNull() || isBusy() || !m_font.valid()) return;
    if (isSilhouetteMode()) {
        m_silhouetteError.clear();
        m_silhouetteUnsupported.clear();
        const auto normalized = normalizeSimplifiedText(m_font, m_silhouetteText->toPlainText());
        if (!normalized.valid()) {
            invalidate();
            m_silhouetteUnsupported = normalized.unsupported;
            m_silhouetteError = normalized.unsupported.isEmpty() ? normalized.error : QStringLiteral("unsupported");
            refresh();
            return;
        }
        invalidate();
        m_submitted = m_revision;
        m_cancel = std::make_shared<std::atomic_bool>(false);
        const LayoutOptions layoutOptions{
            .columns = m_columns->value(),
            .brightness = m_brightness->value(),
            .contrast = m_contrast->value(),
            .inverted = m_invert->isChecked(),
            .autoThreshold = m_autoThreshold->isChecked(),
            .blankThreshold = m_blankThreshold->value(),
            .denoise = m_denoise->isChecked()
        };
        const SilhouetteOptions silhouetteOptions{
            .repeatText = m_repeatText->isChecked(),
            .avoidLeadingPunct = true
        };
        const auto source = m_source;
        const auto fullCell = m_font.fullCell();
        const auto cancel = m_cancel;
        m_worker.setFuture(QtConcurrent::run([source, layoutOptions, silhouetteOptions, normalized, fullCell, cancel] {
            Work work;
            const auto grid = buildReadableGrid(source, layoutOptions, fullCell, cancel);
            work.silhouette = generateSilhouette(grid, normalized, silhouetteOptions);
            return work;
        }));
        refresh();
        return;
    }

    if (isPoeticMode()) {
        if (!m_lexicon) {
            m_lexicon = std::make_shared<DensityLexicon>(buildDensityLexicon(m_font));
        }
        if (!m_lexicon->valid()) {
            invalidate();
            m_message = m_lexicon->error;
            refresh();
            return;
        }
        invalidate();
        m_submitted = m_revision;
        m_cancel = std::make_shared<std::atomic_bool>(false);
        const LayoutOptions layoutOptions{
            .columns = m_columns->value(),
            .brightness = m_brightness->value(),
            .contrast = m_contrast->value(),
            .inverted = m_invert->isChecked(),
            .autoThreshold = m_autoThreshold->isChecked(),
            .blankThreshold = m_blankThreshold->value(),
            .denoise = m_denoise->isChecked()
        };
        const OfflineWordOptions wordOptions{
            .fluency = m_fluency->value(),
            .repeatPenalty = 0.8,
            .allowPunctuation = m_allowPunct->isChecked()
        };
        const auto source = m_source;
        const auto fullCell = m_font.fullCell();
        const auto lexicon = m_lexicon;
        const auto cancel = m_cancel;
        m_worker.setFuture(QtConcurrent::run([source, layoutOptions, wordOptions, lexicon, fullCell, cancel] {
            Work work;
            const auto grid = buildReadableGrid(source, layoutOptions, fullCell, cancel);
            work.poetic = generateOfflineWordArt(grid, *lexicon, wordOptions, cancel);
            return work;
        }));
        refresh();
        return;
    }

    if (isAiMode()) {
        if (!m_ai || !m_ai->configured()) {
            invalidate();
            m_message = tr("Configure the AI API address and model in Settings before using AI readable art.");
            refresh();
            return;
        }
        const QString theme = m_aiTheme->text().trimmed();
        if (theme.isEmpty()) {
            invalidate();
            m_message = tr("Enter a theme or keywords for AI generation.");
            refresh();
            return;
        }
        if (!m_lexicon) {
            m_lexicon = std::make_shared<DensityLexicon>(buildDensityLexicon(m_font));
        }
        if (!m_lexicon->valid()) {
            invalidate();
            m_message = m_lexicon->error;
            refresh();
            return;
        }
        invalidate();
        m_submitted = m_revision;
        m_cancel = std::make_shared<std::atomic_bool>(false);
        m_pendingAiOptions = AiArtOptions{.theme = theme, .style = m_aiStyle->currentData().toString()};
        const LayoutOptions layoutOptions{
            .columns = m_columns->value(),
            .brightness = m_brightness->value(),
            .contrast = m_contrast->value(),
            .inverted = m_invert->isChecked(),
            .autoThreshold = m_autoThreshold->isChecked(),
            .blankThreshold = m_blankThreshold->value(),
            .denoise = m_denoise->isChecked()
        };
        const auto source = m_source;
        const auto fullCell = m_font.fullCell();
        const auto cancel = m_cancel;
        m_worker.setFuture(QtConcurrent::run([source, layoutOptions, fullCell, cancel] {
            Work work;
            work.aiGrid = buildReadableGrid(source, layoutOptions, fullCell, cancel);
            return work;
        }));
        refresh();
        return;
    }

    if (!m_customError.isEmpty()) return;
    invalidate(); m_submitted = m_revision; m_cancel = std::make_shared<std::atomic_bool>(false);
    const Options options{.columns = m_columns->value(), .brightness = m_brightness->value(), .contrast = m_contrast->value(), .inverted = m_invert->isChecked()};
    const bool custom = m_palette->currentData().toString() == "custom";
    const auto source = m_source;
    const auto palette = custom ? m_resultFont.palettes.first() : m_font.palettes[m_palette->currentIndex()];
    const auto cell = m_resultFont.cell;
    const auto cancel = m_cancel;
    m_worker.setFuture(QtConcurrent::run([source, options, palette, cell, cancel] { Work work; work.result = characterart::generate(source, options, palette, cell, cancel); return work; }));
    refresh();
}

bool CharacterArtPage::report(const QString& path, const QByteArray& bytes) {
    QString error;
    const bool ok = saveNewFile(path, bytes, error);
    if (ok) m_keptText = m_result.text;
    say(ok ? tr("Saved successfully to: %1").arg(path) : error, ok ? ui::Tone::Success : ui::Tone::Danger);
    return ok;
}

bool CharacterArtPage::saveText(const QString& path) {
    if (!m_result.success()) return false;
    return report(path, m_result.text.toUtf8());
}

bool CharacterArtPage::savePng(const QString& path) {
    if (!m_result.success() || m_rendered.isNull()) return false;
    QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly);
    if (!m_rendered.save(&buffer, "PNG")) { say(tr("Could not encode PNG."), ui::Tone::Danger); return false; }
    return report(path, bytes);
}

void CharacterArtPage::refresh() {
    const bool busy = isBusy();
    if (m_progress) m_progress->setVisible(busy);
    const bool readable = isReadableMode();
    const bool silhouette = isSilhouetteMode();
    const bool poetic = isPoeticMode();
    const bool aiMode = isAiMode();
    const bool aiReady = m_ai && m_ai->configured();
    const bool canGenerate = !busy && !m_source.isNull() && m_font.valid() &&
                             (silhouette ? !m_silhouetteText->toPlainText().trimmed().isEmpty()
                                         : (poetic ? true
                                                   : (aiMode ? (aiReady && !m_aiTheme->text().trimmed().isEmpty())
                                                             : m_customError.isEmpty())));
    m_slot.button->setEnabled(!busy && m_font.valid());
    m_generate->setVisible(!busy);
    m_generate->setEnabled(canGenerate);
    const bool showPolish = aiMode && m_ai && m_ai->canPolish();
    m_aiPolish->setVisible(showPolish);
    m_aiPolish->setEnabled(showPolish && !busy);
    if (showPolish) m_aiPolish->setText(tr("Polish shading (%1)").arg(m_ai->polishCandidateCount()));
    m_stop->setVisible(busy);
    m_stop->setEnabled(busy);
    // Parameter edits must not invalidate a pending image load and lose the selection.
    const bool loading = m_worker.isRunning() && m_source.isNull();
    for (auto* field : {static_cast<QWidget*>(m_mode), static_cast<QWidget*>(m_columns), static_cast<QWidget*>(m_palette),
                        static_cast<QWidget*>(m_brightness), static_cast<QWidget*>(m_contrast), static_cast<QWidget*>(m_invert),
                        static_cast<QWidget*>(m_autoThreshold), static_cast<QWidget*>(m_denoise), static_cast<QWidget*>(m_repeatText),
                        static_cast<QWidget*>(m_silhouetteText), static_cast<QWidget*>(m_fluency), static_cast<QWidget*>(m_allowPunct),
                        static_cast<QWidget*>(m_aiTheme), static_cast<QWidget*>(m_aiStyle)}) {
        field->setEnabled(!loading);
    }
    m_aiVision->setEnabled(!busy && !m_source.isNull() && m_font.valid() && aiReady);
    m_blankThreshold->setEnabled(!loading && !m_autoThreshold->isChecked());
    m_custom->setEnabled(!loading);
    m_includeSpace->setEnabled(!loading);
    const bool made = !busy && m_result.success();
    for (auto* b : {m_copy, m_txt, m_png}) {
        b->setEnabled(made);
        b->setVisible(made);
    }
    m_zoomRow->setVisible(made);
    m_clear->setVisible(busy || !m_path.isEmpty());
    m_more->setModified(m_brightness->value() != 0 || m_contrast->value() != 1 || m_invert->isChecked()
                        || (readable && (!m_denoise->isChecked() || !m_autoThreshold->isChecked())));

    m_aiHint->setText(aiReady
        ? tr("AI drafting sends only your theme and span density profiles to %1 (no image pixels). Clicking “Recognize theme from image” uploads a compressed thumbnail (≤512 px, ≤128 KiB).").arg(m_ai->targetSummary())
        : tr("Configure the AI API address and model in Settings → AI API. Offline modes work without AI."));

    QString message;
    auto tone = ui::Tone::Danger;
    if (!m_font.valid()) message = m_font.error;
    else if (!readable && !m_customUnsupported.isEmpty()) message = tr("Sarasa Fixed SC cannot render these grapheme clusters in the fixed grid: %1").arg(m_customUnsupported.join(" "));
    else if (!readable && !m_customError.isEmpty()) message = m_customError;
    else if (silhouette && !m_silhouetteUnsupported.isEmpty()) message = tr("Silhouette mode only accepts Simplified Chinese and full-width punctuation in Sarasa Fixed SC. Unsupported: %1").arg(m_silhouetteUnsupported.join(" "));
    else if (silhouette && !m_silhouetteError.isEmpty()) message = m_silhouetteError;
    else if (busy) {
        message = m_aiProgress.isEmpty() ? tr("Working...") : m_aiProgress;
        tone = ui::Tone::Secondary;
    } else if (!m_message.isEmpty()) {
        message = m_message;
        tone = m_messageTone;
    } else if (m_result.success()) {
        message = resultSummary();
        tone = ui::Tone::Success;
    } else {
        message = m_source.isNull() ? tr("Choose a picture first") : QString();
        tone = ui::Tone::Secondary;
    }
    m_frame->setStatus(QCoreApplication::translate("CharacterArtErrors", message.toUtf8().constData()), tone);
}

QString CharacterArtPage::resultSummary() const {
    if (m_aiStats) {
        QString detail = tr("Generated %1 × %2 AI readable art (%3/%4 AI spans, density MAE %5, r=%6).")
                             .arg(m_result.columns)
                             .arg(m_result.rows)
                             .arg(m_aiStats->aiSpans)
                             .arg(m_aiStats->totalSpans)
                             .arg(m_aiStats->meanAbsError, 0, 'f', 3)
                             .arg(m_aiStats->correlation, 0, 'f', 2);
        if (m_aiStats->polishedSpans > 0) {
            detail += ' ' + tr("Pass 2 improved %1 spans.").arg(m_aiStats->polishedSpans);
        } else if (m_aiStats->fallbackSpans > 0) {
            detail += ' ' + tr("%1 spans used offline fallback.").arg(m_aiStats->fallbackSpans);
        }
        return detail;
    }
    if (m_poeticStats) {
        const int multiPct = m_poeticStats->foregroundCells > 0
                                 ? qRound(100.0 * m_poeticStats->multiCharCells / m_poeticStats->foregroundCells)
                                 : 0;
        return tr("Generated %1 × %2 offline word mosaic (%3 foreground cells, %4 words, %5% multi-char, density MAE %6, r=%7).")
                      .arg(m_result.columns)
                      .arg(m_result.rows)
                      .arg(m_poeticStats->foregroundCells)
                      .arg(m_poeticStats->wordCount)
                      .arg(multiPct)
                      .arg(m_poeticStats->meanAbsError, 0, 'f', 3)
                      .arg(m_poeticStats->correlation, 0, 'f', 2);
    }
    if (m_silhouetteStats) {
        QString detail = tr("Generated %1 × %2 full-width grid (%3/%4 foreground cells filled, blank threshold %5).")
                             .arg(m_result.columns)
                             .arg(m_result.rows)
                             .arg(m_silhouetteStats->filledCells)
                             .arg(m_silhouetteStats->foregroundCells)
                             .arg(m_silhouetteStats->usedThreshold, 0, 'f', 2);
        if (m_silhouetteStats->repeated) detail += ' ' + tr("Source text was repeated to fill the silhouette.");
        else if (m_silhouetteStats->truncated) detail += ' ' + tr("Remaining source text did not fit and was truncated.");
        return detail;
    }
    return tr("%1 columns × %2 rows").arg(m_result.columns).arg(m_result.rows);
}

void CharacterArtPage::refreshSource() {
    const bool empty = m_source.isNull();
    m_slot.show(m_source, empty ? QString() : tr("%1x%2 px").arg(m_source.width()).arg(m_source.height()),
                tr("Choose a picture or drop one here"), QFileInfo(m_path).fileName());
    if (empty) m_slot.button->setAccessibleName(tr("Choose a picture or drop one here"));
}

void CharacterArtPage::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void CharacterArtPage::dropEvent(QDropEvent* event) {
    if (const auto paths = image_common::localFiles(event->mimeData()); !paths.isEmpty()) openImage(paths.first());
}

void CharacterArtPage::retranslate() {
    m_frame->setTitle(tr("Character Art Generator"), tr("Draws a picture with characters. Only the AI mode sends anything over the network. Copied text may look different in another font; the PNG keeps the look of the preview. A PNG or JPEG can also be dropped on this page."));
    m_input.title->setText(tr("Picture"));
    m_output.title->setText(tr("Result"));
    refreshSource();
    ui::setButtonText(m_generate, tr("Generate"));
    ui::setButtonText(m_stop, tr("Cancel"));
    m_clear->setText(tr("Clear"));
    m_copy->setText(tr("Copy"));
    m_txt->setText(tr("Save TXT..."));
    m_png->setText(tr("Save PNG..."));
    m_modeLabel->setText(tr("Mode"));
    if (m_mode->count() > 0) m_mode->setItemText(0, tr("Characters"));
    if (m_mode->count() > 1) m_mode->setItemText(1, tr("Fill the shape with a text"));
    if (m_mode->count() > 2) m_mode->setItemText(2, tr("Words by brightness"));
    if (m_mode->count() > 3) m_mode->setItemText(3, tr("Text written by AI"));
    m_columnsLabel->setText(tr("Columns")); m_paletteLabel->setText(tr("Character set"));
    m_brightnessLabel->setText(tr("Brightness")); m_contrastLabel->setText(tr("Contrast")); m_zoomLabel->setText(tr("Zoom")); m_invert->setText(tr("Invert"));
    if (m_palette->count() > 0) m_palette->setItemText(0, tr("Basic"));
    if (m_palette->count() > 1) m_palette->setItemText(1, tr("Dense"));
    if (m_palette->count() > 2) m_palette->setItemText(2, tr("Custom"));
    m_customLabel->setText(tr("Custom characters")); m_includeSpace->setText(tr("Include blank space"));
    m_custom->setToolTip(tr("Up to 128 distinct grapheme clusters. Density is calibrated automatically; narrow glyphs are padded in TXT to match the fixed grid."));
    m_autoThreshold->setText(tr("Auto blank threshold"));
    m_thresholdLabel->setText(tr("Blank threshold"));
    m_denoise->setText(tr("Smooth isolated specks"));
    m_repeatText->setText(tr("Repeat text to fill silhouette"));
    m_silhouetteLabel->setText(tr("Silhouette text"));
    m_silhouetteText->setPlaceholderText(tr("Enter Simplified Chinese text (ASCII punctuation is converted to full-width automatically)."));
    m_fluencyLabel->setText(tr("Word fluency"));
    m_fluency->setToolTip(tr("0.0 maximizes pixel density fidelity; 1.0 prefers multi-character idioms and common phrases."));
    m_allowPunct->setText(tr("Insert full-width punctuation in light areas"));
    m_aiThemeLabel->setText(tr("Theme / keywords"));
    m_aiTheme->setPlaceholderText(tr("e.g. Autumn night cat, misty mountain rain, neon street"));
    ui::retranslateAiReport(m_aiReport);
    m_aiVision->setText(tr("Recognize theme from image"));
    m_aiVision->setToolTip(tr("Explicitly upload a compressed thumbnail (≤512 px, ≤128 KiB) to a vision-capable model to fill the theme and style."));
    m_aiStyleLabel->setText(tr("Writing style"));
    if (m_aiStyle->count() > 0) m_aiStyle->setItemText(0, tr("Modern prose"));
    if (m_aiStyle->count() > 1) m_aiStyle->setItemText(1, tr("Modern poetry"));
    if (m_aiStyle->count() > 2) m_aiStyle->setItemText(2, tr("Classical literary"));
    if (m_aiStyle->count() > 3) m_aiStyle->setItemText(3, tr("Light essay"));

    const QString newDefaultCustom = tr("春夏秋冬山水风月");
    if (m_custom && m_custom->text() == m_lastDefaultCustom && m_lastDefaultCustom != newDefaultCustom) {
        const QSignalBlocker blocker(m_custom);
        m_custom->setText(newDefaultCustom);
    }
    m_lastDefaultCustom = newDefaultCustom;

    const QString newDefaultSilhouette = tr("春风吹过山谷，云影落在清溪之上。远峰如墨，近树含烟，岁月静静流淌在字里行间。");
    if (m_silhouetteText && m_silhouetteText->toPlainText() == m_lastDefaultSilhouette && m_lastDefaultSilhouette != newDefaultSilhouette) {
        const QSignalBlocker blocker(m_silhouetteText);
        m_silhouetteText->setPlainText(newDefaultSilhouette);
    }
    m_lastDefaultSilhouette = newDefaultSilhouette;
    refresh();
}
