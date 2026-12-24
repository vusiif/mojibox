#pragma once
#include <ElaPushButton.h>
#include <ElaPlainTextEdit.h>
#include <QList>
#include <QWidget>
#include <optional>
class ElaScrollArea;
class QHBoxLayout;
class QLabel;
class QButtonGroup;
class QVBoxLayout;
class EvidenceHighlighter;
// One entry of the candidate list shared by the text and file recovery pages.
struct WorkspaceCandidate {
    QString title;     // what happened, in words ("UTF-8 read as GBK")
    QString badge;     // "Recommended", "Original", "AI" or empty
    bool accentBadge = true;  // primary-coloured badge; false for a neutral one
    QString subtitle;  // evidence summary
    QString text;
    QByteArray evidence;  // optional per-QChar mojibake::CharEvidence or EvidenceView::FoundMark
    double score = -1;    // < 0 hides the score bar
    QString note;         // added to the line that counts the kinds of characters
};
// A checkable card: title and badge, one-line evidence summary and, if there is a
// text, a preview of it with a score bar.
class CandidateCard : public ElaPushButton {
    Q_OBJECT
public:
    explicit CandidateCard(QWidget* parent = nullptr);
    void setContent(const WorkspaceCandidate& content);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {120, sizeHint().height()}; }  // the texts are elided
protected:
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
private:
    WorkspaceCandidate m_content;
    bool m_hover = false;
};
// Read-only preview that colours characters by how much byte evidence backs them.
class EvidenceView : public ElaPlainTextEdit {
    Q_OBJECT
public:
    // Display only: a character without all its bytes, supplied by a text the user found.
    static constexpr char FoundMark = 'S';
    // Display only: written by an AI reply that is still arriving, so not checked yet (MojibakeAi::DraftMark).
    static constexpr char DraftMark = 'D';
    // Display only: invented by the AI deep guess (MojibakeAi::GuessMark).
    static constexpr char GuessMark = 'I';
    // Display only: both bytes survived but may belong to two characters (LossyGbkRecovery::DoubtMark).
    static constexpr char DoubtMark = 'Q';
    explicit EvidenceView(QWidget* parent = nullptr);
    // Shows at most limit characters; returns the number shown. Text of the same
    // shape is changed in place, so scrolling and selection survive.
    qsizetype show(const QString& text, const QByteArray& evidence, qsizetype limit);
    static QColor color(char evidence, bool dark);
private:
    EvidenceHighlighter* m_highlighter;
};
class RecoveryWorkspace : public QWidget {
    Q_OBJECT
public:
    static constexpr int LocalSlots = 5, AiSlot = LocalSlots, FoundSlot = LocalSlots + 1, GuessSlot = LocalSlots + 2, Slots = LocalSlots + 3;
    // Card object names: <prefix>Candidate1..5, <prefix>AiCandidate, <prefix>FoundCandidate and <prefix>GuessCandidate.
    RecoveryWorkspace(const QString& prefix, const QString& previewName, QWidget* parent = nullptr);
    // Local candidates fill slots 1-5; an optional AI result, a result completed
    // from a found original and an AI deep guess take the extra cards at the top.
    void setCandidates(const QList<WorkspaceCandidate>& local, const WorkspaceCandidate* ai, const WorkspaceCandidate* found = nullptr,
                       const WorkspaceCandidate* guess = nullptr);
    // -1 = nothing, 0..4 = local, AiSlot, FoundSlot or GuessSlot.
    int selected() const { return m_selected; }
    void select(int index);
    EvidenceView* preview() const { return m_preview; }
    void setPreviewLimit(const qsizetype limit) { m_limit = limit; }
    qsizetype shownCharacters() const { return m_shown; }
    // The line above the preview, for what can be done with the text.
    QHBoxLayout* actions() const { return m_actions; }
    // Shown in place of the text while showDetails(true).
    void setDetails(QWidget* details);
    void showDetails(bool on);
    ElaPushButton* card(int index) const;
signals:
    void selectionChanged(int index);
protected:
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
private:
    const WorkspaceCandidate* candidate(int index) const;  // null if that slot is empty
    void showSelected();
    void retranslate();
    QList<WorkspaceCandidate> m_local;
    std::optional<WorkspaceCandidate> m_ai, m_found, m_guess;
    QList<CandidateCard*> m_cards;  // LocalSlots local cards, then the AI, the found and the guess card
    QButtonGroup* m_group;
    EvidenceView* m_preview;
    QWidget *m_list, *m_reading, *m_details = nullptr;
    ElaScrollArea* m_scroll;
    QVBoxLayout* m_column;
    QHBoxLayout* m_actions;
    QLabel *m_listTitle, *m_previewTitle, *m_legend, *m_stats;
    int m_selected = -1, m_lastShown = -1;
    qsizetype m_limit = 32768, m_shown = 0;
};
