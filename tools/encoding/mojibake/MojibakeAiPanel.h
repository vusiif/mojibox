#pragma once
#include <QObject>
#include <QString>
#include <QStringList>
#include <memory>
class AppSettings;
class ElaComboBox;
class ElaPushButton;
namespace ui { class FunProgressBar; }
class QLayout;
class QLabel;
class QVBoxLayout;
class QWidget;
class MojibakeAi;
struct WorkspaceCandidate;
namespace mojibake { struct LossyRecovery; }

// Shared AI action controls, refinement/reasoning selectors, hints, status and
// progress bar used by both MojibakePage and TextFileRecoveryPage.
class MojibakeAiPanel : public QObject {
    Q_OBJECT
public:
    struct State {
        bool analyzing = false;
        bool canSuggest = false;
        std::shared_ptr<const mojibake::LossyRecovery> lossy;
        QString nonLossyHint;
    };

    MojibakeAiPanel(const QString& objectPrefix, QWidget* hostCard, QWidget* dialogParent,
                    MojibakeAi* ai, AppSettings* settings, QObject* parent = nullptr);

    void addActions(QLayout* layout);
    void addFeedback(QVBoxLayout* layout);
    void update(const State& state);
    void retranslate();
    WorkspaceCandidate card() const;
    WorkspaceCandidate guessCard() const;

signals:
    void analyzeRequested();

private:
    void syncReasoningCombo(const QStringList& options, const QString& selected, const QString& recommended);

    QWidget* m_dialogParent;
    MojibakeAi* m_ai;
    AppSettings* m_settings;
    ElaPushButton* m_analyze;
    ElaComboBox* m_mode;
    ElaComboBox* m_attempts;
    ElaComboBox* m_reasoning;
    ElaPushButton* m_polish;
    ElaPushButton* m_review;
    ElaPushButton* m_guess;
    ElaPushButton* m_cancel;
    ElaPushButton* m_received;
    QLabel* m_hint;
    QLabel* m_guessHint;
    QLabel* m_status;
    QLabel* m_live;
    ui::FunProgressBar* m_progress;
    QStringList m_reasoningOptions;
    QString m_recommended;
    State m_lastState;
};
