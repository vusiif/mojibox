#pragma once
#include "tool/ToolPage.h"
#include "CarrierTypes.h"
#include "ToolFrame.h"

class ElaPushButton;
class ElaLineEdit;
class QLabel;
class QPushButton;

namespace carrier {

class ImageCarrierPage : public ToolPage {
    Q_OBJECT
public:
    explicit ImageCarrierPage(QWidget* parent = nullptr);
    ~ImageCarrierPage() override = default;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private slots:
    // Pack mode slots
    void chooseCoverImage();
    void choosePayloadFile();
    void packCarrier();

    // Unpack mode slots
    void chooseInspectFile();
    void inspectFile(const QString& path);
    void extractPayloadAction();
    void extractCleanImageAction();

    void clearAll();

private:
    void retranslate() override;
    void refreshFooter();
    void addToPack(const QString& path);
    void updatePackButtonState();

    enum Mode { Pack, Unpack };
    ui::ToolFrame* m_frame = nullptr;

    ui::Pane m_coverPane;
    ElaLineEdit* m_coverEdit = nullptr;
    QPushButton* m_coverBrowseBtn = nullptr;
    QLabel* m_coverPreview = nullptr;
    ui::Pane m_payloadPane;
    ElaLineEdit* m_payloadEdit = nullptr;
    QPushButton* m_payloadBrowseBtn = nullptr;
    QLabel* m_payloadInfoLabel = nullptr;
    ElaPushButton* m_packBtn = nullptr;

    ui::Pane m_inspectPane;
    ElaLineEdit* m_inspectEdit = nullptr;
    QPushButton* m_inspectBrowseBtn = nullptr;
    QWidget* m_inspectResult = nullptr;
    QLabel* m_inspectPreview = nullptr;
    QLabel* m_analysisSummaryLabel = nullptr;
    QLabel* m_imageInfoLabel = nullptr;
    QLabel* m_payloadInfoUnpackLabel = nullptr;
    ElaPushButton* m_extractPayloadBtn = nullptr;
    ElaPushButton* m_extractCleanImageBtn = nullptr;

    CarrierAnalysisResult m_currentAnalysis;
};

} // namespace carrier
