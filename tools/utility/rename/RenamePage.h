#pragma once
#include "tool/ToolPage.h"
#include "RenameTypes.h"
#include "ToolFrame.h"

#include <QFutureWatcher>
#include <QList>
#include <QStringList>
#include <atomic>
#include <memory>

class ElaPushButton;
class ElaLineEdit;
class ElaSpinBox;
class ElaComboBox;
class ElaCheckBox;
class QAction;
class QPushButton;
class QTableWidget;
class QTableWidgetItem;
class QTimer;
namespace ui { class FunProgressBar; }

namespace batch_rename {

class RenamePage : public ToolPage {
    Q_OBJECT
public:
    explicit RenamePage(QWidget* parent = nullptr);
    ~RenamePage() override;
    QList<Unfinished> unfinished() const override;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private slots:
    void onAddFilesClicked();
    void onAddFolderClicked();
    void onClearClicked();
    void onRemoveSelectedClicked();
    void onMoveUpClicked();
    void onMoveDownClicked();
    void onRuleChanged();
    void onExecuteClicked();
    void onCancelClicked();
    void onUndoClicked();

private:
    struct ExecutionOutcome {
        QList<FileRenameItem> items;
        RenameBatchResult result;
    };
    struct ScanOutcome {
        QStringList files;
        bool truncated = false;
    };
    struct PreviewOutcome {
        quint64 revision = 0;
        QList<FileRenameItem> items;
    };
    // Shown instead of the usual status once the table is up to date.
    struct Notice {
        QString text;
        ui::Tone tone = ui::Tone::Secondary;
    };

    void setupUi();
    void retranslate() override;
    void showRule();
    void updateOptionsHint();
    void addFilesToList(const QStringList& paths, bool truncated = false);
    void startDirectoryScan(const QStringList& dirs, const QStringList& directFiles = {});
    void setBusy(bool busy, const QString& statusText = {});
    void refreshPreview(const Notice& notice = {});
    void startPreview();
    void finishUndo();
    void updateTableDisplay();
    void refreshTableColors();
    void updateFileActions();
    RenameRule currentRule() const;

    ui::ToolFrame* m_frame = nullptr;

    // One row of controls per rule; the segments choose which one is shown.
    ui::Segmented* m_rules = nullptr;
    QList<QWidget*> m_ruleRows;
    QList<QWidget*> m_optionRows;
    ui::MoreOptions* m_more = nullptr;
    QList<QLabel*> m_numberLabels;

    // Replace & Regex
    ElaLineEdit* m_findEdit = nullptr;
    ElaLineEdit* m_replaceEdit = nullptr;
    ElaCheckBox* m_caseSensitiveCheck = nullptr;
    ElaCheckBox* m_regexCheck = nullptr;
    ElaCheckBox* m_applyExtCheck = nullptr;

    // Insert
    ElaLineEdit* m_prefixEdit = nullptr;
    ElaLineEdit* m_suffixEdit = nullptr;

    // Numbering
    ElaSpinBox* m_startSpinBox = nullptr;
    ElaSpinBox* m_stepSpinBox = nullptr;
    ElaSpinBox* m_digitsSpinBox = nullptr;
    ElaComboBox* m_numberPosCombo = nullptr;
    ElaLineEdit* m_numberSeparatorEdit = nullptr;

    // Change Case
    ElaComboBox* m_caseTypeCombo = nullptr;
    ElaComboBox* m_caseScopeCombo = nullptr;

    // File list
    ui::Pane m_list;
    QPushButton* m_addBtn = nullptr;
    QAction* m_addFilesAction = nullptr;
    QAction* m_addFolderAction = nullptr;
    QPushButton* m_removeSelectedBtn = nullptr;
    QPushButton* m_moveUpBtn = nullptr;
    QPushButton* m_moveDownBtn = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QFrame* m_dropZone = nullptr;
    QLabel* m_dropLabel = nullptr;
    QPushButton* m_chooseBtn = nullptr;
    QTableWidget* m_previewTable = nullptr;

    ElaPushButton* m_executeBtn = nullptr;
    ElaPushButton* m_cancelBtn = nullptr;
    QPushButton* m_undoBtn = nullptr;
    ui::FunProgressBar* m_progressBar = nullptr;

    // Data state
    QStringList m_filePaths;
    QList<FileRenameItem> m_previewItems;
    QList<RenameHistoryEntry> m_lastHistory;
    QFutureWatcher<ScanOutcome>* m_scanWatcher = nullptr;
    QFutureWatcher<PreviewOutcome>* m_previewWatcher = nullptr;
    QFutureWatcher<RenameRollbackResult>* m_undoWatcher = nullptr;
    QTimer* m_previewTimer = nullptr;
    quint64 m_previewRevision = 0;
    bool m_previewPending = false;  // the table does not show the current files and rule yet
    Notice m_notice;
    QFutureWatcher<ExecutionOutcome>* m_execWatcher = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelToken;
    bool m_busy = false;
};

} // namespace batch_rename
