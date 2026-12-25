#pragma once
#include "PlanView.h"
#include "ZipArchiveRecovery.h"
#include <QFutureWatcher>
#include <QTimer>
#include <QWidget>

class ElaComboBox;
class ElaLineEdit;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QPushButton;
class QStandardItem;

class ZipArchiveRecoveryPage : public QWidget {
    Q_OBJECT
public:
    explicit ZipArchiveRecoveryPage(QWidget* parent = nullptr);
    ~ZipArchiveRecoveryPage() override;
    bool exporting() const { return m_extracting; }
    void openArchive(const QString& path);
    void extractTo(const QString& destination);

protected:
    void changeEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void retranslate();
    void chooseArchive();
    void rebuildTree();
    void refreshPlan();
    void refresh();
    void selectEntry(int index);
    void setName(const QString& name, int candidateIndex = -1);
    bool busy() const;
    QString encodingLabel(const mojibake::ZipEntry& entry) const;

    PlanView m_view;
    QLabel *m_nameLabel, *m_folderEncLabel;
    QPushButton *m_applyRecommended, *m_applyFolderEncoding, *m_applyName, *m_resetName;
    ElaComboBox* m_folderEncoding;
    ElaLineEdit* m_name;
    QList<QStandardItem*> m_rows;

    mojibake::ZipPlan m_plan;
    mojibake::ZipExtractResult m_extractResult;
    int m_selected = -1;
    QString m_archivePath;
    mojibake::Cancellation m_cancelToken;
    mojibake::ZipProgressPtr m_scanProgress;
    mojibake::ZipProgressPtr m_extractProgress;
    QFutureWatcher<mojibake::ZipPlan> m_scan;
    QFutureWatcher<mojibake::ZipExtractResult> m_extract;
    bool m_scanning = false;
    bool m_extracting = false;
    QTimer m_timer;
};
