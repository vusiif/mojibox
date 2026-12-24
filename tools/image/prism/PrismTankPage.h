#pragma once

#include "tool/ToolPage.h"
#include "PictureControls.h"
#include "PrismTypes.h"
#include "ToolFrame.h"
#include <QImage>

class ElaPushButton;
class QTimer;

namespace prism {

class PrismPreviewCanvas;

class PrismTankPage : public ToolPage {
    Q_OBJECT

public:
    explicit PrismTankPage(QWidget* parent = nullptr);
    ~PrismTankPage() override = default;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private slots:
    void swapImages();
    void generatePrism();
    void savePrismImage();
    void copyToClipboard();

private:
    enum View { Whole, OnlyA, OnlyB };

    void retranslate() override;
    [[nodiscard]] QString choosePicture(const QString& title);
    bool loadImage(const QString& path, bool second);
    // Shows a finished picture from elsewhere, to look for the two inside it.
    void inspectImage(const QString& path);
    void refreshSlots();
    void updateActions();
    void refreshStatus();
    void settingChanged();
    void updateReveal();

    ui::ToolFrame* m_frame{nullptr};
    ui::Pane m_effect;
    image_common::PictureSlot m_slotA, m_slotB;
    QPushButton* m_swapBtn{nullptr};

    image_common::Choice m_mode, m_pitch, m_align;
    QWidget* m_blend{nullptr};
    image_common::SliderRow m_blur, m_weight;
    ui::MoreOptions* m_more{nullptr};

    PrismPreviewCanvas* m_previewCanvas{nullptr};
    QPushButton* m_openBtn{nullptr};
    QPushButton* m_copyBtn{nullptr};
    ui::Segmented* m_view{nullptr};
    QWidget* m_viewBox{nullptr};
    image_common::SliderRow m_zoom, m_phase, m_contrast, m_gamma;
    ui::MoreOptions* m_lens{nullptr};
    QPushButton* m_invertBtn{nullptr};
    QPushButton* m_thresholdBtn{nullptr};

    ElaPushButton* m_generateBtn{nullptr};
    ElaPushButton* m_saveBtn{nullptr};

    QImage m_imageA;
    QImage m_imageB;
    QImage m_prismImg;
    bool m_inspecting{false};
    // Waits for the settings to rest before making the picture again.
    QTimer* m_updateTimer{nullptr};
};

} // namespace prism
