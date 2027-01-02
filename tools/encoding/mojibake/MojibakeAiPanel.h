#pragma once
#include "ToolFrame.h"
#include <QObject>
#include <QString>
#include <QStringList>
#include <memory>
class AppSettings;
class ElaComboBox;
class ElaPushButton;
class QAction;
class QLabel;
class QPushButton;
class QWidget;
class MojibakeAi;
struct WorkspaceCandidate;
namespace mojibake { struct LossyRecovery; }
namespace ui { class FunProgressBar; class MoreOptions; class ToolFrame; }

// The AI part of a recovery page, shared by MojibakePage and TextFileRecoveryPage:
// one button for the next sensible step, a menu with every step, what a step sends
// and costs, status and progress in the bar, and the settings folded away.
class MojibakeAiPanel : public QObject {
    Q_OBJECT
public:
    struct State {
        bool analyzing = false;
        bool canSuggest = false;
        std::shared_ptr<const mojibake::LossyRecovery> lossy;
        QString limit;             // why there can be no suggestion although there are results
        bool editing = false;      // the results are out of view
        bool localNews = false;    // the page's own status is newer than that of the AI
    };

    // Adds its buttons, notices and progress to the bar of frame.
    MojibakeAiPanel(const QString& objectPrefix, ui::ToolFrame* frame, QWidget* dialogParent,
                    MojibakeAi* ai, AppSettings* settings, QObject* parent = nullptr);

    [[nodiscard]] ui::MoreOptions* options() const;
    void update(const State& state);
    void retranslate();
    // Whether an AI step is the main button now; otherwise the page shows its own.
    [[nodiscard]] bool leads() const { return m_lead != nullptr; }
    WorkspaceCandidate card() const;
    WorkspaceCandidate guessCard() const;
    // What our own comparisons say about models and reasoning.
    static void showModelAdvice(QWidget* parent);

signals:
    void analyzeRequested();

private:
    void syncReasoningCombo(const QStringList& options, const QString& selected, const QString& recommended);
    QString hint(const State& state, int chunks, const QString& reasoningNote) const;

    QWidget* m_dialogParent;
    MojibakeAi* m_ai;
    AppSettings* m_settings;
    ui::ToolFrame* m_frame;
    // The steps: in the menu, and one of them on the main button.
    QAction *m_analyze, *m_guess, *m_polish, *m_review, *m_received, *m_report;
    QAction* m_lead = nullptr;
    ElaPushButton* m_main;
    QPushButton *m_menu, *m_cancel, *m_advice, *m_adviceBar;
    ui::MoreOptions* m_options;
    ElaComboBox *m_mode, *m_attempts, *m_reasoning;
    QLabel *m_notice, *m_hint, *m_guessHint, *m_status, *m_live;
    ui::FunProgressBar* m_progress;
    QStringList m_reasoningOptions;
    QString m_recommended;
    State m_lastState;
};
