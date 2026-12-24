#pragma once
#include "tool/ToolPage.h"
#include "TreeTypes.h"
#include "ToolFrame.h"
#include <QFutureWatcher>
#include <QTimer>
#include <atomic>
#include <cstdint>
#include <memory>

class ElaLineEdit;
class ElaPushButton;
class ElaPlainTextEdit;
class ElaCheckBox;
class ElaComboBox;
class ElaSlider;
class QLabel;
class QPushButton;

namespace tree_generator {

class TreePage : public ToolPage {
    Q_OBJECT
public:
    explicit TreePage(QWidget* parent = nullptr);
    ~TreePage() override;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private slots:
    void onBrowsePath();
    void onGenerateTree();
    void onCopyResult();
    void onSaveToFile();
    void onClear();

private:
    enum class StatsState {
        Empty,
        SelectFolder,
        Scanning,
        Error,
        Ready,
        Cancelled,
        Exported,
        ExportOpenError,
        ExportWriteError
    };

    void retranslate() override;
    void refreshOptions();
    void refreshButtons();
    void cancelScan();
    void updateStatsLabel();
    TreeOptions buildOptions() const;

    ui::ToolFrame* m_frame = nullptr;
    QLabel* m_pathLabel = nullptr;
    ElaLineEdit* m_pathEdit = nullptr;
    QPushButton* m_browseBtn = nullptr;
    QLabel* m_depthLabel = nullptr;
    ElaSlider* m_depthSlider = nullptr;
    QLabel* m_depthValueLabel = nullptr;
    QLabel* m_formatLabel = nullptr;
    ElaComboBox* m_formatCombo = nullptr;

    ui::MoreOptions* m_more = nullptr;
    ElaCheckBox* m_chkIgnoreCommon = nullptr;
    ElaCheckBox* m_chkGitignore = nullptr;
    ElaCheckBox* m_chkDirsOnly = nullptr;
    ElaCheckBox* m_chkShowHidden = nullptr;
    ElaCheckBox* m_chkShowSize = nullptr;
    ElaCheckBox* m_chkShowIcons = nullptr;
    QLabel* m_customFilterLabel = nullptr;
    ElaLineEdit* m_customExcludeEdit = nullptr;
    ElaLineEdit* m_customIncludeEdit = nullptr;

    ui::Pane m_resultPane;
    ElaPlainTextEdit* m_resultText = nullptr;
    QPushButton* m_copyBtn = nullptr;
    QPushButton* m_saveBtn = nullptr;
    QPushButton* m_clearBtn = nullptr;
    ElaPushButton* m_generateBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;

    // Another option scans again once there is a result to replace.
    QTimer m_rescan;
    QFutureWatcher<TreeResult> m_watcher;
    std::shared_ptr<std::atomic_bool> m_cancelToken;
    uint64_t m_revision = 0;
    uint64_t m_submittedRevision = 0;
    bool m_hasResult = false;
    StatsState m_statsState = StatsState::Empty;
    TreeResult m_lastResult;
    QString m_lastErrorMessage;
};

} // namespace tree_generator
