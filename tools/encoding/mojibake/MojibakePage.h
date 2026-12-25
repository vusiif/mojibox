#pragma once
#include "tool/ToolPage.h"
#include "FoundSourceDialog.h"
#include "MojibakeCandidate.h"
#include "RepairHistory.h"
#include "ToolFrame.h"
#include <QFutureWatcher>
#include <QTimer>
#include <atomic>
#include <functional>
#include <memory>
class AppSettings;
class ElaPlainTextEdit;
class ElaPushButton;
class ElidedLabel;
namespace ui { class FunProgressBar; class Segmented; class ToolFrame; }
class QMimeData;
class QPushButton;
class QStackedWidget;
class DiagnosticReportWidget;
class RecoveryWorkspace;
class MojibakeAi;
class MojibakeAiPanel;
class RepairKeeper;
class TextFileRecoveryPage;
class BatchFileRecoveryPage;
class FilenameRecoveryPage;
class ZipArchiveRecoveryPage;
struct WorkspaceCandidate;
class MojibakePage : public ToolPage {
    Q_OBJECT
public:
    explicit MojibakePage(QWidget* parent = nullptr, AppSettings* settings = nullptr);
    ~MojibakePage() override;
    // Same seam as TextStylePage/CharacterArtPage: tests replace the system
    // clipboard, which other applications (clipboard managers, IMEs) may hold.
    void setClipboardWriter(std::function<bool(const QString&)> writer) { m_clipboardWriter = std::move(writer); }
    // Words for a candidate card; shared with the file page.
    static WorkspaceCandidate describe(const mojibake::Candidate& candidate, bool recommended);
    static QStringList processLines(const mojibake::Candidate& candidate, int examined, bool limited);
    static void showReceivedOutput(QWidget* parent, MojibakeAi* ai);
    static void requestReadableContext(QWidget* parent, MojibakeAi* ai);
    bool eventFilter(QObject* watched, QEvent* event) override;
    QList<Unfinished> unfinished() const override;
protected:
    void retranslate() override;
private:
    QWidget* makeTextPage();
    void analyze();
    void showResult();
    void showSelection();
    void updateCopy();
    void copyResult();
    void arrange();  // the input alone, or one line of it above the results
    void invalidate();
    void requestAi();
    void requestFoundSource();
    void aiChanged();
    void updateAiControls();
    void refreshCards();
    void selectMode(int index);
    void openHistory();
    void openRecord(const RepairRecord& record, const QString& note = {});
    bool openDroppedFile(const QMimeData* mime);
    QString inputText() const;
    QString selectedText() const;
    QStackedWidget* m_pages;
    TextFileRecoveryPage* m_filePage;
    BatchFileRecoveryPage* m_batchPage;
    FilenameRecoveryPage* m_namePage;
    ZipArchiveRecoveryPage* m_zipPage;
    ui::ToolFrame *m_frame, *m_textFrame = nullptr;
    ui::Segmented* m_modes;
    ui::Pane m_inputPane;
    QWidget* m_sourceLine = nullptr;
    QLabel* m_sourceLabel = nullptr;
    ElidedLabel* m_source = nullptr;
    ElaPlainTextEdit *m_input = nullptr, *m_process = nullptr;
    QPushButton *m_paste = nullptr, *m_clear = nullptr, *m_edit = nullptr, *m_cancel = nullptr;
    QPushButton *m_copySmall = nullptr, *m_foundSource = nullptr, *m_details = nullptr;
    ElaPushButton *m_analyze = nullptr, *m_back = nullptr, *m_copy = nullptr;  // one of them is the main button
    ui::FunProgressBar* m_progress = nullptr;
    RecoveryWorkspace* m_workspace = nullptr;
    DiagnosticReportWidget* m_report = nullptr;
    MojibakeAi* m_ai;
    MojibakeAiPanel* m_aiPanel = nullptr;
    RepairHistory* m_history;
    RepairKeeper* m_keeper;
    std::optional<RepairRecord> m_reopen;  // a suggestion that waits for the local analysis
    QPushButton* m_historyButton = nullptr;
    QFutureWatcher<mojibake::Result> m_watcher;
    mojibake::Cancellation m_cancellation;
    std::shared_ptr<std::atomic_int> m_analysisProgress;
    QTimer m_progressPoll;
    mojibake::Result m_result;
    QString m_submitted;
    QString m_note;  // about an entry of the history, instead of the usual status
    std::optional<FoundSource> m_found;
    // Until the result is taken over. QFutureWatcher::isRunning() ends earlier, when
    // the worker is done but its result has not reached the page yet.
    bool m_analyzing = false;
    bool m_stale = false, m_copied = false, m_editing = false;
    quint64 m_aiRevision = 0, m_aiDraftRevision = 0, m_guessRevision = 0;
    std::function<bool(const QString&)> m_clipboardWriter;
    AppSettings* m_settings;
};
