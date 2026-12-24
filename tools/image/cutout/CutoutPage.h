#pragma once

#include "tool/ToolPage.h"
#include "CutoutEngine.h"
#include "PictureControls.h"
#include "ToolFrame.h"
#include <QFutureWatcher>
#include <atomic>
#include <memory>

class ElaCheckBox;
class ElaPushButton;
class QFrame;
class QTimer;

namespace cutout {

class CutoutCanvas;

class CutoutPage : public ToolPage {
    Q_OBJECT
public:
    explicit CutoutPage(QWidget* parent = nullptr);
    ~CutoutPage() override;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private slots:
    void openImage();
    void saveImage();
    void copyToClipboard();
    void processCutout();
    void onCanvasClicked(const QPoint& pt);
    void pickKeyColor();
    void pickBgColor();

private:
    enum class Preset { WhiteToTransparent, IdBlue, IdRed, GreenScreen };

    void retranslate() override;
    void applyPreset(Preset preset);
    void loadImageFromPath(const QString& path);
    void loadSample();
    void setImage(const QImage& image, const QString& name);
    void scheduleCutout();
    void updateSwatches();
    void refreshSource();
    void updateActions();

    ui::ToolFrame* m_frame{nullptr};
    ui::Pane m_source;
    ui::Pane m_result;
    QPushButton* m_presets{nullptr};
    image_common::PictureSlot m_slot;

    image_common::Choice m_mode, m_metric;
    QLabel* m_keyColorLabel{nullptr};
    QFrame* m_keyColorBox{nullptr};
    QPushButton* m_pickKeyBtn{nullptr};
    image_common::SliderRow m_tolerance, m_feather;
    QLabel* m_bgLabel{nullptr};
    ElaComboBox* m_bgCombo{nullptr};
    QFrame* m_bgColorBox{nullptr};
    ui::MoreOptions* m_more{nullptr};
    ElaCheckBox* m_invert{nullptr};

    CutoutCanvas* m_canvas{nullptr};
    QLabel* m_canvasHint{nullptr};
    QPushButton* m_sampleBtn{nullptr};
    QPushButton* m_copyBtn{nullptr};
    ElaPushButton* m_saveBtn{nullptr};

    QColor m_keyColor{Qt::white};
    QColor m_replacementColor{Qt::transparent};
    int m_lastBgIndex{0};
    QImage m_sourceImage;
    QString m_sourceName;
    QPoint m_seedPoint{0, 0};
    CutoutResult m_last;

    QTimer* m_debounceTimer{nullptr};
    QFutureWatcher<CutoutResult>* m_processWatcher{nullptr};
    std::shared_ptr<std::atomic_bool> m_cancelToken;
    // A result counts only when no newer run was started since.
    quint64 m_processRevision{0};
    quint64 m_pendingRevision{0};
};

} // namespace cutout
