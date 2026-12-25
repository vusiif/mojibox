#pragma once
#include "tool/ToolPage.h"
#include "PdfExtractorTypes.h"
#include "ToolFrame.h"
#include <QFutureWatcher>
#include <QImage>
#include <memory>
#include <atomic>

class ElaPushButton;
class ElaLineEdit;
class ElaSpinBox;
namespace ui { class FunProgressBar; }
class QLabel;
class QFrame;
class QGridLayout;
class QPushButton;

namespace pdfextract {

class PdfImageExtractorPage : public ToolPage {
    Q_OBJECT
public:
    explicit PdfImageExtractorPage(QWidget* parent = nullptr);
    ~PdfImageExtractorPage() override;

    void onDeactivated() override;
    QList<Unfinished> unfinished() const override;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void chooseFile();
    void startScan();
    void cancelOperation();
    void clearAll();
    void selectAll(bool select);
    void invertSelection();
    void exportSelected();
    void onScanFinished();
    void onExportFinished();
    void onCopyFinished();

private:
    struct CopyResult {
        QImage image;
        int pageNumber = 0;
        quint64 generation = 0;
        bool cancelled = false;
    };

    void retranslate() override;
    void refreshControls();
    void rebuildGrid();
    void clearGrid();
    void layoutGallery(int viewportWidth);
    void updateSelectedCount();
    void copyFullImageAsync(int pageNumber, int objectIndex);

    ui::ToolFrame* m_frame = nullptr;
    QLabel* m_pathLabel = nullptr;
    ElaLineEdit* m_pathEdit = nullptr;
    QPushButton* m_browseBtn = nullptr;
    QLabel* m_minDimLabel = nullptr;
    ElaSpinBox* m_minDimSpin = nullptr;

    ui::Pane m_images;
    QPushButton* m_selectAllBtn = nullptr;
    QPushButton* m_selectNoneBtn = nullptr;
    QPushButton* m_invertSelectBtn = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QFrame* m_empty = nullptr;
    QLabel* m_emptyLabel = nullptr;
    QWidget* m_gridContainer = nullptr;
    QWidget* m_galleryViewport = nullptr;
    QGridLayout* m_gridLayout = nullptr;
    QList<QWidget*> m_imageCards;
    int m_gridColumns = 0;

    // The footer offers one of them: export while the images match the input, otherwise scan.
    ElaPushButton* m_scanBtn = nullptr;
    ElaPushButton* m_exportBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    ui::FunProgressBar* m_progressBar = nullptr;

    // State & Async
    QString m_currentPdfPath;
    int m_scannedMinimum = 0;
    ScanResult m_scanResult;
    ExtractionResult m_exportResult;
    Cancellation m_cancelToken;
    Cancellation m_copyCancelToken;
    quint64 m_operationGeneration = 0;
    quint64 m_copyGeneration = 0;
    bool m_isScanning = false;
    bool m_isExporting = false;

    QFutureWatcher<ScanResult> m_scanWatcher;
    QFutureWatcher<ExtractionResult> m_exportWatcher;
    QFutureWatcher<CopyResult> m_copyWatcher;
};

} // namespace pdfextract
