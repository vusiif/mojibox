#pragma once

#include "tool/ToolPage.h"
#include "PhantomTypes.h"
#include "LatestJob.h"
#include "PictureControls.h"
#include "ToolFrame.h"
#include <QImage>
#include <functional>
#include <optional>

class ElaPushButton;
class QTimer;

namespace phantom {

class PhantomPreviewCanvas;

class PhantomTankPage : public ToolPage {
    Q_OBJECT

public:
    explicit PhantomTankPage(QWidget* parent = nullptr);
    ~PhantomTankPage() override = default;

    void onDeactivated() override;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private slots:
    void chooseSurfaceImage();
    void chooseHiddenImage();
    void swapImages();
    void generatePhantom();
    void savePhantomImage();
    void copyToClipboard();
    void onAutoOptimizeClicked();
    void onFadeTimerTick();

private:
    enum Background { White, Black, Grid, Fade };

    void retranslate() override;
    void refreshSlots();
    void updateActions();
    void showBackground(int background);
    void loadImage(const QString& path, bool hidden);
    void settingChanged();
    void refreshHint();
    void showResult(const PhantomResult& result);
    void applyTune(const MirageTuneParams& tune);
    // The picture is there or on its way, and follows changes.
    bool following() const { return !m_phantomImg.isNull() || m_job.busy(); }
    // Makes the newest picture first when it is not there yet.
    bool waitFor(std::function<void()> action);

    ui::ToolFrame* m_frame{nullptr};
    ui::Pane m_effect;
    image_common::PictureSlot m_surface;
    image_common::PictureSlot m_hidden;
    QPushButton* m_swapBtn{nullptr};

    image_common::Choice m_mode, m_align, m_size;
    ui::MoreOptions* m_more{nullptr};
    image_common::SliderRow m_whiteMin, m_blackMax, m_surfaceBri, m_surfaceCon, m_hiddenBri, m_hiddenCon;
    QPushButton* m_autoTuneBtn{nullptr};

    PhantomPreviewCanvas* m_previewCanvas{nullptr};
    ui::Segmented* m_background{nullptr};
    QWidget* m_bgRow{nullptr};
    QLabel* m_bgLabel{nullptr};
    ElaSlider* m_bgSlider{nullptr};

    ElaPushButton* m_generateBtn{nullptr};
    ElaPushButton* m_saveBtn{nullptr};
    QPushButton* m_copyBtn{nullptr};

    QImage m_surfaceImg;
    QImage m_hiddenImg;
    QImage m_phantomImg;

    QTimer* m_fadeTimer{nullptr};
    // Waits for the settings to rest before making the picture again.
    QTimer* m_updateTimer{nullptr};
    int m_fadeDirection{3};
    std::function<void()> m_then;  // to save or copy, once the picture is ready
    image_common::LatestJob<PhantomResult> m_job;
    image_common::LatestJob<std::optional<MirageTuneParams>> m_tuneJob;
};

} // namespace phantom
