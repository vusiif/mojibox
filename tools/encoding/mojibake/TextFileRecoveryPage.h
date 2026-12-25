#pragma once
#include <QWidget>
#include <QFutureWatcher>
#include <QTimer>
#include <atomic>
#include <memory>
#include "FoundSourceDialog.h"
#include "RecoveryOperation.h"
class AppSettings;
class ElaPushButton;
class ElaPlainTextEdit;
class ElaComboBox;
class ElaCheckBox;
class ElidedLabel;
namespace ui { class FunProgressBar; class MoreOptions; class ToolFrame; }
class QFrame;
class QLabel;
class QPushButton;
class DiagnosticReportWidget;
class RecoveryWorkspace;
class MojibakeAi;
class MojibakeAiPanel;
class TextFileRecoveryPage : public QWidget {
    Q_OBJECT
public:
    explicit TextFileRecoveryPage(QWidget* parent = nullptr, AppSettings* settings = nullptr);
    ~TextFileRecoveryPage() override;
    void openFile(const QString& path);
    void exportCopy(const QString& destination);
    QString fileName() const;
    bool aiBusy() const;
    bool hasUnsavedAiResult() const;
protected:
    void changeEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
private:
    void retranslate();
    void refresh();
    void refreshCards();
    void showSelection();
    void updateSave();
    void arrange();
    void chooseFile();
    void chooseCopy();
    void requestAi();
    void requestFoundSource();
    void aiChanged();
    void updateAiControls();
    bool lossyTop() const;
    std::optional<mojibake::Encoding> forcedEncoding() const;
    mojibake::Encoding outputEncoding() const;
    ui::ToolFrame* m_frame;
    QFrame* m_dropZone;
    QWidget* m_fileLine;
    ElidedLabel* m_pathLabel;
    QLabel *m_description, *m_sourceLabel, *m_outputLabel, *m_newlineLabel;
    QPushButton *m_other, *m_analyze, *m_cancel, *m_saveSmall, *m_foundSource, *m_detailsToggle;
    ElaPushButton *m_open, *m_save;  // one of them is the main button
    ui::MoreOptions* m_options;
    ElaComboBox *m_source, *m_output, *m_newlines;
    ElaCheckBox* m_bom;
    ElaPlainTextEdit* m_details;
    ui::FunProgressBar* m_progress;
    RecoveryWorkspace* m_workspace;
    DiagnosticReportWidget* m_report;
    MojibakeAi* m_ai;
    MojibakeAiPanel* m_aiPanel;
    QFutureWatcher<mojibake::FileResult> m_analysis;
    QFutureWatcher<mojibake::SaveResult> m_export;
    // Until the result is taken over. QFutureWatcher::isRunning() ends earlier, when
    // the worker is done but its result has not reached the page yet.
    bool m_analyzing = false, m_exporting = false;
    mojibake::Cancellation m_cancelToken;
    std::shared_ptr<std::atomic_int> m_analysisProgress;
    QTimer m_progressPoll;
    mojibake::FileResult m_result;
    QString m_path, m_savedPath, m_pendingDestination, m_saveError;
    QString m_pendingAiText;  // the AI text in the copy being written
    std::optional<FoundSource> m_found;
    quint64 m_aiRevision = 0, m_aiDraftRevision = 0, m_guessRevision = 0;
    bool m_resetOutput = true;
    AppSettings* m_settings;
};
