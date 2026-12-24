#pragma once

#include "tool/ToolPage.h"
#include "ObfuscationTypes.h"
#include "PictureControls.h"
#include "ToolFrame.h"
#include <QFutureWatcher>
#include <QImage>
#include <atomic>
#include <memory>

class ElaPushButton;
class ElaDoubleSpinBox;
class ElaLineEdit;

namespace obfuscation {

class ObfuscationPreviewCanvas;

class ObfuscationPage : public ToolPage {
    Q_OBJECT

public:
    explicit ObfuscationPage(QWidget* parent = nullptr);
    ~ObfuscationPage() override;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private slots:
    void chooseImage();
    void pasteFromClipboard();
    void saveResultImage();
    void copyToClipboard();
    void resetKey();
    void generateRandomKey();

private:
    void retranslate() override;
    void showAlgorithm();
    void updateActions();
    void refreshSource();
    void loadImage(const QString& path);
    void setImage(const QImage& img, const QString& sourceInfo);
    void startProcessing(bool restore);
    void cancelProcessing();
    void applyObfuscationResult(const ObfuscationResult& res, bool restore);
    [[nodiscard]] bool isBusy() const;
    [[nodiscard]] ScrambleAlgorithm algorithm() const;
    [[nodiscard]] bool usesNumericKey() const;
    [[nodiscard]] ScrambleOptions currentOptions() const;

    ui::ToolFrame* m_frame{nullptr};
    ui::Pane m_source;
    ui::Pane m_result;
    image_common::PictureSlot m_slot;
    QPushButton* m_pasteBtn{nullptr};

    image_common::Choice m_method;
    QLabel* m_methodNote{nullptr};
    QLabel* m_keyLabel{nullptr};
    ElaDoubleSpinBox* m_numericKey{nullptr};
    ElaLineEdit* m_textKey{nullptr};
    QPushButton* m_randomKeyBtn{nullptr};
    QPushButton* m_resetKeyBtn{nullptr};

    ObfuscationPreviewCanvas* m_previewCanvas{nullptr};
    QPushButton* m_saveBtn{nullptr};
    QPushButton* m_copyBtn{nullptr};
    ElaPushButton* m_restoreBtn{nullptr};
    ElaPushButton* m_obfuscateBtn{nullptr};

    QImage m_sourceImg;
    QString m_sourceInfo;
    QImage m_resultImg;

    QFutureWatcher<ObfuscationResult>* m_processWatcher{nullptr};
    std::shared_ptr<std::atomic_bool> m_cancelToken;
    // A result counts only when nothing newer was started or loaded since.
    quint64 m_processRevision{0};
    quint64 m_pendingRevision{0};
    bool m_pendingIsRestore{false};
};

} // namespace obfuscation
