#pragma once
#include "FilenameRecovery.h"
#include "PlanView.h"
#include <QWidget>
#include <QFutureWatcher>
#include <QTimer>
class ElaComboBox;
class ElaLineEdit;
class QLabel;
class QPushButton;
class QStandardItem;
class DiagnosticReportWidget;
class FilenameRecoveryPage : public QWidget {
    Q_OBJECT
public:
    explicit FilenameRecoveryPage(QWidget* parent = nullptr);
    ~FilenameRecoveryPage() override;
    bool exporting() const { return m_copying; }
    void scanDirectory(const QString& path);
    void exportCopy(const QString& path);
protected:
    void changeEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
private:
    void retranslate();
    void chooseDirectory();
    void refresh();
    void rebuildTree();
    void refreshPlan();
    void selectEntry(int index);
    void setName(const QString& name);
    bool busy() const;
    PlanView m_view;
    QLabel *m_nameLabel, *m_folderEncLabel;
    QPushButton *m_apply, *m_original, *m_applyRecommended, *m_restoreOriginals, *m_applyFolderEncoding;
    ElaComboBox* m_folderEncoding;
    ElaLineEdit* m_name;
    DiagnosticReportWidget* m_report;
    QList<QStandardItem*> m_rows;
    mojibake::NamePlan m_plan;
    mojibake::NameCopyResult m_copyResult;
    int m_selected = -1;
    QString m_directory;
    mojibake::Cancellation m_cancelToken;
    mojibake::NameProgressPtr m_progress;
    QFutureWatcher<mojibake::NamePlan> m_scan;
    QFutureWatcher<mojibake::NameCopyResult> m_copy;
    bool m_scanning = false, m_copying = false;  // until the finished handler ran
    QTimer m_timer;
};
