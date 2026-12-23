#pragma once

#include "tool/ToolPage.h"
#include "PhantomTypes.h"
#include "ToolFrame.h"
#include <QImage>

class ElaPushButton;
class ElaComboBox;
class ElaSlider;
class QLabel;
class QPushButton;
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
    // A picture to pick: thumbnail and caption, clickable as a whole.
    struct Slot {
        QPushButton* button = nullptr;
        QLabel* preview = nullptr;
        QLabel* caption = nullptr;
    };
    struct Setting {
        QLabel* label = nullptr;
        ElaSlider* slider = nullptr;
        int initial = 0;
    };
    enum Background { White, Black, Grid, Fade };

    void retranslate() override;
    Slot makeSlot(QWidget* parent, const char* name);
    void refreshSlots();
    void updateActions();
    void showBackground(int background);
    void loadImage(const QString& path, bool hidden);
    void settingChanged();
    void refreshHint();

    ui::ToolFrame* m_frame{nullptr};
    ui::Pane m_effect;
    Slot m_surface;
    Slot m_hidden;
    QPushButton* m_swapBtn{nullptr};

    QLabel* m_modeLabel{nullptr};
    ElaComboBox* m_modeCombo{nullptr};
    ui::MoreOptions* m_more{nullptr};
    QLabel* m_alignLabel{nullptr};
    ElaComboBox* m_alignCombo{nullptr};
    QLabel* m_sizeLabel{nullptr};
    ElaComboBox* m_sizeCombo{nullptr};
    Setting m_whiteMin, m_blackMax, m_surfaceBri, m_surfaceCon, m_hiddenBri, m_hiddenCon;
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
};

} // namespace phantom
