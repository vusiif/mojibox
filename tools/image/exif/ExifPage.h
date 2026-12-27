#pragma once
#include "tool/ToolPage.h"
#include "ExifTypes.h"
#include "LatestJob.h"
#include "ToolFrame.h"

#include <QImage>
#include <QList>
#include <QTimer>
#include <atomic>
#include <memory>

class ElaLineEdit;
class ElaPushButton;
class QFormLayout;
class QLabel;
class QTableWidget;
namespace ui { class FunProgressBar; }

namespace exif_tool {

class ExifPage : public ToolPage {
    Q_OBJECT
public:
    explicit ExifPage(QWidget* parent = nullptr);
    ~ExifPage() override;
    QList<Unfinished> unfinished() const override;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private slots:
    void onBrowseSingleImage();
    void onOpenMap();
    void onStripSingleImage();
    void onFilterRawTags(const QString& keyword);

    void onAddBatchFiles();
    void onClearBatch();
    void onBrowseBatchDir();
    void onRunBatchStrip();

private:
    enum Mode { Single, Batch };
    // One line of the summary. It is hidden while the picture does not have the value.
    struct Fact {
        QLabel* name = nullptr;
        QLabel* value = nullptr;
    };
    enum FactId { File, Location, Altitude, GpsTime, Device, Lens, Exposure, Software, Taken, Digitized, Modified, FactCount };
    struct BatchRow {
        QString path;
        bool hasGps = false;
        enum class Status { Ready, Stripped, Failed } status = Status::Ready;
        qint64 savedBytes = 0;
    };

    void setupSingleMode(QVBoxLayout* layout);
    void setupBatchMode(QVBoxLayout* layout);
    void retranslate() override;
    void inspect(const QString& path);
    struct Inspected {
        ExifMetadata meta;
        QImage preview;
    };
    void showInspected(const Inspected& inspected);
    void refreshFacts();
    void refreshBatch();
    void refreshFooter();
    void addBatchFiles(const QStringList& paths);
    void showAdded(const QList<ExifMetadata>& found);
    void showStripped(const StripResult& result);
    void showBatchResults(const QList<StripResult>& results);
    bool writing() const { return m_stripJob.busy() || m_batchJob.busy(); }

    ui::ToolFrame* m_frame = nullptr;

    // One picture
    ElaLineEdit* m_pathEdit = nullptr;
    QPushButton* m_browseBtn = nullptr;
    QFrame* m_dropHint = nullptr;
    QLabel* m_dropText = nullptr;
    QWidget* m_details = nullptr;
    QLabel* m_previewImage = nullptr;
    QFormLayout* m_factForm = nullptr;
    Fact m_facts[FactCount];
    QWidget* m_gpsActions = nullptr;
    QPushButton* m_copyGpsBtn = nullptr;
    QPushButton* m_openMapBtn = nullptr;
    ui::Pane m_raw;
    ElaLineEdit* m_rawFilterEdit = nullptr;
    QTableWidget* m_rawTable = nullptr;
    ElaPushButton* m_stripSingleBtn = nullptr;
    ExifMetadata m_currentMeta;

    // Many pictures
    ui::Pane m_batch;
    QPushButton* m_addBatchBtn = nullptr;
    QPushButton* m_clearBatchBtn = nullptr;
    QFrame* m_batchDropHint = nullptr;
    QLabel* m_batchDropText = nullptr;
    QTableWidget* m_batchTable = nullptr;
    QLabel* m_batchDirLabel = nullptr;
    ElaLineEdit* m_batchOutputDirEdit = nullptr;
    QPushButton* m_browseBatchDirBtn = nullptr;
    ElaPushButton* m_runBatchBtn = nullptr;
    QList<BatchRow> m_batchRows;
    // How many pictures the last run cleaned, or -1 when the list changed since.
    int m_batchLastSuccessCount = -1;

    QPushButton* m_cancelBtn = nullptr;
    ui::FunProgressBar* m_progress = nullptr;
    QTimer m_progressPoll;
    QStringList m_toAdd;  // being read for the list
    QString m_stripPath;
    std::shared_ptr<std::atomic_bool> m_cancel;
    std::shared_ptr<std::atomic_int> m_handled;
    image_common::LatestJob<Inspected> m_inspectJob;
    image_common::LatestJob<QList<ExifMetadata>> m_addJob;
    image_common::LatestJob<StripResult> m_stripJob;
    image_common::LatestJob<QList<StripResult>> m_batchJob;
};

} // namespace exif_tool
