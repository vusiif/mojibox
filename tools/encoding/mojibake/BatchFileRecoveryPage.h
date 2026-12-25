#pragma once
#include "BatchFileRecovery.h"
#include "PlanView.h"
#include <QFutureWatcher>
#include <QTimer>
#include <QWidget>
class ElaCheckBox;
class ElaComboBox;
class ElaLineEdit;
class ElaPlainTextEdit;
class QLabel;
class QPushButton;
class QStandardItem;
class BatchFileRecoveryPage : public QWidget {
    Q_OBJECT
public:
    explicit BatchFileRecoveryPage(QWidget* parent = nullptr);
    ~BatchFileRecoveryPage() override;
    bool exporting() const { return m_exporting; }
    void scanDirectory(const QString& path);
    void exportCopy(const QString& destination);
protected:
    void changeEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
private:
    void retranslate();
    void chooseDirectory();
    void rebuildTree();
    void refreshRows();
    void refresh();
    void selectEntry(int index);
    void setSelectedCandidate(int candidateIndex);
    void setBulkSelection(bool selectAll, bool repairedOnly);
    bool busy() const;
    std::optional<mojibake::Encoding> forcedEncoding() const;
    mojibake::BatchExportOptions exportOptions() const;
    QString candidateLabel(const mojibake::BatchCandidateSummary& candidate) const;
    QString stateLabel(const mojibake::BatchEntry& entry) const;
    QString actionLabel(const mojibake::BatchEntry& entry) const;

    PlanView m_view;
    QLabel *m_sourceLabel, *m_filterLabel, *m_outputLabel, *m_newlineLabel, *m_bomLabel;
    QPushButton *m_selectAll, *m_selectRepaired, *m_deselectAll;
    ElaComboBox *m_source, *m_output, *m_newlines, *m_bomPolicy;
    ElaLineEdit* m_filter;
    ElaCheckBox* m_copyUnchanged;
    ElaPlainTextEdit* m_preview;
    QList<QStandardItem*> m_rows;
    mojibake::BatchPlan m_plan;
    mojibake::BatchExportResult m_exportResult;
    int m_selected = -1;
    QString m_directory;
    mojibake::Cancellation m_cancelToken;
    mojibake::BatchProgressPtr m_scanProgress;
    mojibake::BatchProgressPtr m_exportProgress;
    QFutureWatcher<mojibake::BatchPlan> m_scan;
    QFutureWatcher<mojibake::BatchExportResult> m_exportWatcher;
    bool m_scanning = false, m_exporting = false, m_updatingModel = false;
    QTimer m_timer;
};
