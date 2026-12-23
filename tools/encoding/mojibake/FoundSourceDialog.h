#pragma once
#include "LossySourceMatch.h"
#include <QDialog>
#include <QFutureWatcher>
#include <QTimer>
#include <memory>
#include <optional>
class MojibakeAi;
class QLabel;
class QPlainTextEdit;
class QPushButton;
struct WorkspaceCandidate;
// What the user pasted and how it fitted the damaged text.
struct FoundSource {
    QString pasted;
    std::shared_ptr<const mojibake::SourceMatch> match;
    bool overAi = false;  // put into the AI result rather than the local one
};
// Lets the user paste an original they found and shows, before anything is
// used, how much of it fits the surviving bytes. Everything stays on this computer.
class FoundSourceDialog : public QDialog {
    Q_OBJECT
public:
    // One visible difference per this many filled characters or fewer, and not just
    // one or two, suggests another version. In corpus tests a source with 2% of its
    // characters changed showed one per 44 (1% of the fills wrong), one with 10% one per 10 (6% wrong).
    static constexpr int DifferentVersion = 20, FewDifferences = 2;
    FoundSourceDialog(std::shared_ptr<const mojibake::LossyRecovery> base, bool overAi, const QString& pasted, QWidget* parent);
    ~FoundSourceDialog() override;
    FoundSource result() const { return m_result; }
    // Opens the dialog for the AI result if it is wanted and complete, otherwise for local.
    static std::optional<FoundSource> ask(QWidget* parent, const std::shared_ptr<const mojibake::LossyRecovery>& local,
                                          const MojibakeAi* ai, const QString& pasted);
    static WorkspaceCandidate card(const FoundSource& found);
    static QStringList explanation(const FoundSource& found);
private:
    void check();
    void show(const mojibake::SourceMatch& match);
    static QStringList summary(const mojibake::SourceMatch& match);
    std::shared_ptr<const mojibake::LossyRecovery> m_base;
    FoundSource m_result;
    QString m_checking;
    QPlainTextEdit* m_text;
    QLabel* m_status;
    QPushButton* m_use;
    QTimer m_delay;
    mojibake::Cancellation m_cancel;
    QFutureWatcher<mojibake::SourceMatch> m_watcher;
};
