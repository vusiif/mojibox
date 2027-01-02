#include "MojibakeAiPanel.h"
#include "DialogButtons.h"
#include "LossyGbkRecovery.h"
#include "LossyRepairSession.h"
#include "MojibakeAi.h"
#include "MojibakePage.h"
#include "RecoveryWorkspace.h"
#include "ToolFrame.h"
#include "WrapLayout.h"
#include "fun_progress/FunProgressBar.h"
#include "ai/AiService.h"
#include "services/AppSettings.h"
#include "AiReport.h"
#include <ElaComboBox.h>
#include <ElaPushButton.h>
#include <QAction>
#include <QDialog>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>

MojibakeAiPanel::MojibakeAiPanel(const QString& objectPrefix, ui::ToolFrame* frame, QWidget* dialogParent,
                                 MojibakeAi* ai, AppSettings* settings, QObject* parent)
    : QObject(parent), m_dialogParent(dialogParent), m_ai(ai), m_settings(settings), m_frame(frame) {
    auto* content = frame->content();
    const auto name = [&objectPrefix](const char* suffix) { return objectPrefix + QLatin1String(suffix); };
    const auto label = [&name](const char* suffix, const int size, QWidget* host) {
        auto* l = ui::label({}, size, ui::Tone::Secondary, host);
        l->setObjectName(name(suffix));
        l->setTextFormat(Qt::PlainText);
        return l;
    };

    // The bar: progress and what a step sends above, the buttons below.
    m_notice = label("AiNotice", ui::kNoteSize, dialogParent);
    m_notice->hide();
    frame->addProgress(m_notice);
    m_progress = new ui::FunProgressBar(dialogParent);
    m_progress->setObjectName(name("AiProgress"));
    m_progress->setTextVisible(false);
    m_progress->hide();
    frame->addProgress(m_progress);
    m_status = label("AiStatus", ui::kBodySize, dialogParent);
    m_status->hide();
    frame->addStatusLine(m_status);
    m_live = label("AiLive", ui::kNoteSize, dialogParent);
    m_live->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_live->setMinimumHeight(2 * m_live->fontMetrics().lineSpacing());  // the page must not jump as the note grows
    m_live->hide();
    frame->addStatusLine(m_live);
    m_menu = ui::menuButton(dialogParent, qPrintable(name("AiMenu")));
    m_cancel = ui::flatButton(dialogParent, qPrintable(name("AiCancel")), ElaIconType::None, ui::FlatKind::Outline);
    m_adviceBar = ui::flatButton(dialogParent, qPrintable(name("AiAdviceBar")));  // choosing comes before setting up
    m_main = new ElaPushButton(dialogParent);
    m_main->setObjectName(name("AiMain"));
    ui::primaryButton(m_main);
    for (auto* button : std::initializer_list<QWidget*>{m_adviceBar, m_menu, m_cancel, m_main}) { button->hide(); frame->addFooterButton(button); }

    const auto step = [this, &name](const char* suffix) {
        auto* action = m_menu->menu()->addAction(QString());
        action->setObjectName(name(suffix));
        action->setParent(this);
        return action;
    };
    m_analyze = step("AiAnalyze");
    m_polish = step("AiPolish");
    m_review = step("AiReview");
    m_guess = step("AiGuess");
    m_received = step("AiReceived");
    m_report = step("AiReport");
    for (auto* action : {m_polish, m_review, m_guess, m_received, m_report}) action->setVisible(false);

    // The settings: none of them has to be touched for a first try.
    m_options = new ui::MoreOptions(content);
    m_options->setObjectName(name("AiOptions"));
    m_options->setFloating();
    m_options->hide();
    auto* box = m_options->box();
    m_mode = new ElaComboBox(box);
    m_mode->setObjectName(name("AiMode"));
    m_mode->addItem({}, static_cast<int>(MojibakeAi::RefinementMode::WholeSection));
    m_mode->addItem({}, static_cast<int>(MojibakeAi::RefinementMode::MarkedUnits));
    m_mode->setCurrentIndex(0);
    m_ai->setRefinementMode(MojibakeAi::RefinementMode::WholeSection);
    m_attempts = new ElaComboBox(box);
    m_attempts->setObjectName(name("AiAttempts"));
    m_attempts->addItem({}, 1);
    for (const int times : MojibakeAi::VoteChoices) m_attempts->addItem({}, times);
    m_attempts->setCurrentIndex(0);  // voting costs several times as much: never without being asked
    m_reasoning = new ElaComboBox(box);
    m_reasoning->setObjectName(name("AiReasoning"));
    auto* choices = new ui::WrapLayout;
    choices->setContentsMargins(-6, 0, 0, 0);  // the combo boxes keep that much room for a shadow
    for (auto* combo : {m_mode, m_attempts, m_reasoning}) { combo->hide(); choices->addWidget(combo); }
    m_advice = ui::flatButton(box, qPrintable(name("AiAdvice")), ElaIconType::None, ui::FlatKind::Outline);
    choices->addWidget(m_advice);
    m_hint = label("AiHint", ui::kNoteSize, box);
    m_guessHint = label("AiGuessHint", ui::kNoteSize, box);
    m_guessHint->hide();
    auto* rows = new QVBoxLayout(box);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(8);
    rows->addLayout(choices);
    rows->addWidget(m_hint);
    rows->addWidget(m_guessHint);

    connect(m_main, &ElaPushButton::clicked, this, [this] { if (m_lead) m_lead->trigger(); });
    for (auto* button : {m_advice, m_adviceBar}) connect(button, &QPushButton::clicked, this, [this] { showModelAdvice(m_dialogParent); });
    connect(m_analyze, &QAction::triggered, this, &MojibakeAiPanel::analyzeRequested);
    connect(m_mode, &QComboBox::currentIndexChanged, this, [this](const int idx) {
        if (idx < 0 || m_ai->busy()) return;
        m_ai->setRefinementMode(static_cast<MojibakeAi::RefinementMode>(m_mode->itemData(idx).toInt()));
        update(m_lastState);
    });
    connect(m_attempts, &QComboBox::currentIndexChanged, this, [this](const int idx) {
        if (idx < 0 || m_ai->busy()) return;
        m_ai->setAttempts(m_attempts->itemData(idx).toInt());
        update(m_lastState);
    });
    connect(m_reasoning, &QComboBox::currentIndexChanged, this, [this](const int idx) {
        if (idx < 0 || m_ai->busy()) return;
        m_ai->setReasoningOption(m_reasoning->itemData(idx).toString());
        update(m_lastState);
    });
    connect(m_review, &QAction::triggered, this, [this] { MojibakePage::requestReadableContext(m_dialogParent, m_ai); });
    connect(m_polish, &QAction::triggered, m_ai, &MojibakeAi::polish);
    connect(m_guess, &QAction::triggered, m_ai, &MojibakeAi::guess);
    connect(m_cancel, &QPushButton::clicked, m_ai, &MojibakeAi::cancel);
    connect(m_received, &QAction::triggered, this, [this] { MojibakePage::showReceivedOutput(m_dialogParent, m_ai); });
    connect(m_report, &QAction::triggered, this, &ui::openAiReport);
}

ui::MoreOptions* MojibakeAiPanel::options() const { return m_options; }

WorkspaceCandidate MojibakeAiPanel::card() const {
    WorkspaceCandidate ai;
    if (m_ai->hasResult()) {
        ai.title = m_ai->refined() ? MojibakePage::tr("AI refined text") : MojibakePage::tr("AI suggestion");
        ai.badge = "AI";
        ai.text = m_ai->displayText();
        ai.evidence = m_ai->displayEvidence();
        ai.note = m_ai->lostCountNote();
        ai.subtitle = m_ai->hasDraft() ? MojibakePage::tr("Being written; not checked yet")
                    : m_ai->refined() ? MojibakePage::tr("Checked against the surviving bytes")
                                      : MojibakePage::tr("Semantic guess, not byte-verified");
    }
    return ai;
}

WorkspaceCandidate MojibakeAiPanel::guessCard() const {
    WorkspaceCandidate guess;
    guess.title = MojibakePage::tr("AI deep guess");
    guess.badge = MojibakePage::tr("Not original"); guess.accentBadge = false;
    guess.subtitle = MojibakePage::tr("Readable wording made up by AI; gives the same garbled text");
    guess.text = m_ai->guessText();
    guess.evidence = m_ai->shownGuessEvidence();
    guess.note = m_ai->lostCountNote();
    return guess;
}

void MojibakeAiPanel::showModelAdvice(QWidget* parent) {
    QDialog dialog(parent);
    dialog.setObjectName("aiModelAdvice");
    if (parent && parent->testAttribute(Qt::WA_DontShowOnScreen)) dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.setWindowTitle(tr("How to choose a model"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(12);
    const auto add = [&](const QString& text, const int size, const ui::Tone tone) {
        auto* l = ui::label(text, size, tone, &dialog);
        l->setWordWrap(true);
        layout->addWidget(l);
        return l;
    };
    for (const auto& line : {
             tr("Stronger models usually restore more. Models of the ChatGPT, Claude or Gemini class usually do better than the ones below, at a higher price."),
             tr("Start with low reasoning. It did better than none on deepseek-flash. On DeepSeek and Kimi, higher levels restored hardly more than low, but took longer and cost more. Qwen flash did better without reasoning, so the app turns it off there."),
             tr("Some lightweight models think without ever answering. Turn reasoning down or off then, or use another model."),
             tr("A character that lost all its bytes is a guess with any model. Check those yourself; how confident the model says it is does not tell you much.")})
        add(QStringLiteral("•  ") + line, ui::kBodySize, ui::Tone::Primary)->setTextFormat(Qt::PlainText);
    add(tr("Low-cost models we compared"), ui::kSectionSize, ui::Tone::Primary);
    const QList<QStringList> rows{
        {tr("Model"), tr("Correct"), tr("Lost, now correct"), tr("Time"), tr("Cost"), tr("Verdict")},
        {QStringLiteral("kimi-k3.2-flash"), "59%", "24%", tr("%1 s").arg(19), "¥0.02", tr("First choice")},
        {QStringLiteral("deepseek-flash"), "58%", "23%", tr("%1 min").arg(3), "¥0.15", tr("As good, but slower")},
        {QStringLiteral("qwen3.8-flash"), "56%", "20%", tr("%1 s").arg(32), "¥0.01", tr("Good, and cheap")},
        {QStringLiteral("mimo-v2.6-flash"), "49%", "10%", tr("%1 s").arg(86), "¥0.01", tr("Not recommended")},
        {tr("Without AI"), "43%", "0%", "–", "–", {}}};
    QString html = QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"5\">");
    for (qsizetype r = 0; r < rows.size(); ++r) {
        html += QStringLiteral("<tr>");
        for (const auto& cell : rows[r]) html += (r ? QStringLiteral("<td>%1</td>") : QStringLiteral("<th align=\"left\">%1</th>")).arg(cell.toHtmlEscaped());
        html += QStringLiteral("</tr>");
    }
    auto* table = add(html + QStringLiteral("</table>"), ui::kBodySize, ui::Tone::Primary);
    table->setObjectName("aiModelAdviceTable");
    table->setTextFormat(Qt::RichText);
    add(tr("Averages per article: six Chinese articles of about %1 characters, three runs each, December 2026. Kimi and DeepSeek with low reasoning, Qwen and MiMo with reasoning off. Requests one after another; the app sends three at a time. DeepSeek costs twice as much at peak hours. Your text may turn out differently.").arg(3800),
        ui::kNoteSize, ui::Tone::Secondary)->setTextFormat(Qt::PlainText);
    layout->addLayout(dialogButtons(&dialog, nullptr, MojibakePage::tr("Close")));
    dialog.resize(640, layout->totalHeightForWidth(640));  // wrapped lines: the size hint is for another width
    dialog.exec();
}

void MojibakeAiPanel::syncReasoningCombo(const QStringList& options, const QString& selected, const QString& recommended) {
    const QSignalBlocker blocker(m_reasoning);
    if (m_reasoningOptions != options || m_recommended != recommended) {
        m_reasoningOptions = options; m_recommended = recommended;
        m_reasoning->clear();
        for (const auto& option : options) {
            m_reasoning->addItem((option == recommended ? tr("Reasoning: %1 (recommended)") : tr("Reasoning: %1")).arg(ai::AiService::reasoningOptionLabel(option)), option);
        }
    }
    if (!options.isEmpty()) {
        m_reasoning->setCurrentIndex(std::max(0, m_reasoning->findData(selected)));
    }
}

QString MojibakeAiPanel::hint(const State& state, const int chunks, const QString& reasoningNote) const {
    if (!m_ai->configured()) return MojibakePage::tr("Configure the AI API address and model in Settings first. Local analysis does not upload text.");
    QStringList lines;
    if (!state.lossy) {
        lines << (state.limit.isEmpty() ? MojibakePage::tr("AI analysis sends the text and its local candidates. Its suggestion may contain inferred characters.") : state.limit);
        if (state.canSuggest && !reasoningNote.isEmpty()) lines << reasoningNote;
        return lines.join('\n');
    }
    lines << (m_ai->refinementMode() == MojibakeAi::RefinementMode::WholeSection
        ? MojibakePage::tr("AI refinement sends the raw damaged text in %n section(s) to %1, three at a time, then realigns each reply to surviving bytes; this may take a while and cost API fees.", nullptr, chunks).arg(m_ai->target())
        : MojibakePage::tr("AI refinement sends the marked local draft in %n chunk(s) to %1, three at a time. Each reply is checked against the surviving bytes; this may take a while and cost API fees.", nullptr, chunks).arg(m_ai->target()));
    if (m_ai->attempts() > 1)
        lines << MojibakePage::tr("Voting asks for each section %1 times, for about %1 times the requests and tokens. A character that lost all its bytes is filled only if at least %2 replies agree; otherwise it stays □. The stronger the green, the more replies agree. In our tests with kimi-k3.2-flash, asking 1, 3, 5 and 10 times got about 59%, 60%, 63% and 65% of all characters right, and filled about 52%, 10%, 20% and 18% of the lost ones wrongly. More votes do not make a weak model a good one.").arg(m_ai->attempts()).arg(mojibake::votesForLost(m_ai->attempts()));
    lines << m_ai->consumptionEstimate(state.lossy);
    if (!reasoningNote.isEmpty()) lines << reasoningNote;
    if (const auto warning = MojibakeAi::heavyDamageWarning(*state.lossy); !warning.isEmpty())
        lines << warning << MojibakeAi::modelExpectation(m_ai->effectiveConfiguration(), m_ai->refinementMode());
    return lines.join('\n');
}

void MojibakeAiPanel::update(const State& state) {
    m_lastState = state;
    // A repair opened from the history brings its own settings along.
    for (const auto& [combo, value] : {std::pair(m_mode, static_cast<int>(m_ai->refinementMode())), std::pair(m_attempts, m_ai->chosenAttempts())})
        if (const int at = combo->findData(value); at >= 0 && at != combo->currentIndex()) { const QSignalBlocker blocker(combo); combo->setCurrentIndex(at); }
    const bool configured = m_ai->configured();
    const bool busy = m_ai->busy();
    const bool lossyTop = state.lossy != nullptr;
    const bool ready = configured && !state.analyzing;
    // Going on with a repair sends only what is not finished.
    const bool goingOn = lossyTop && m_ai->local() == state.lossy && m_ai->refinementIncomplete();
    const int chunks = goingOn ? m_ai->sectionsNeeded() - m_ai->sectionsDone() : lossyTop ? m_ai->cachedChunkCount(state.lossy) : 0;
    const auto config = m_ai->effectiveConfiguration();
    const auto reasoningOptions = configured ? ai::AiService::reasoningEfforts(config) : QStringList{};
    const auto selectedReasoning = configured ? ai::AiService::effectiveReasoningOption(config) : QString();
    const auto reasoningNote = configured ? MojibakeAi::reasoningHint(config) : QString();

    m_analyze->setText(lossyTop ? MojibakePage::tr("AI refinement (%n chunk(s))", nullptr, chunks)
                                : MojibakePage::tr("AI deep analysis"));
    m_analyze->setEnabled(ready && !busy && (lossyTop ? chunks > 0 : state.canSuggest));
    m_polish->setText(MojibakePage::tr("Residual polish (%n section(s))", nullptr, lossyTop ? m_ai->polishCount() : 0));
    m_polish->setVisible(ready && lossyTop && m_ai->canPolish());
    m_review->setText(MojibakePage::tr("Review with readable context…"));
    m_review->setVisible(ready && lossyTop && m_ai->canReview());
    const bool guessable = ready && lossyTop && m_ai->canGuess();
    m_guess->setText(m_ai->guessCount() ? MojibakePage::tr("AI deep guess (%n □)", nullptr, m_ai->guessCount()) : MojibakePage::tr("AI deep guess"));
    m_guess->setVisible(guessable);
    m_received->setText(MojibakePage::tr("Received AI output"));
    m_received->setVisible(!m_ai->receivedText().isEmpty());
    m_report->setText(ui::aiReportText());
    m_report->setVisible(m_ai->hasResult());

    // The next step for damaged text: refine it, then offer to fill what is left.
    const bool offered = (state.canSuggest || lossyTop || !state.limit.isEmpty()) && !state.analyzing && !state.editing;
    m_lead = nullptr;
    if (offered && lossyTop && !busy) {
        if (m_analyze->isEnabled() && (!m_ai->hasResult() || m_ai->refinementIncomplete())) m_lead = m_analyze;
        else if (guessable && m_ai->guessCount() && !m_ai->hasGuess()) m_lead = m_guess;
    }
    if (m_lead) ui::setButtonText(m_main, m_lead->text());
    m_main->setVisible(m_lead);
    const bool other = m_polish->isVisible() || m_review->isVisible() || m_guess->isVisible() || m_received->isVisible() || m_report->isVisible();
    m_menu->setVisible(offered && configured && (busy ? m_received->isVisible() : m_lead != m_analyze || other));
    m_cancel->setVisible(busy);
    m_adviceBar->setVisible(offered && lossyTop && !configured);

    QString notice;
    if (offered && !busy) {
        if (!configured) notice = lossyTop ? MojibakePage::tr("AI can fill lost characters from context. Set the API address and model in Settings first; local analysis never uploads text.") : QString();
        else if (m_lead == m_analyze) notice = MojibakePage::tr("AI refinement sends the damaged text to %1 (about %2 requests) and costs API fees.").arg(m_ai->target()).arg(chunks * m_ai->attempts());
        else if (m_lead == m_guess) notice = MojibakePage::tr("The deep guess sends the refined text to %1 in up to %2 requests and costs API fees. It makes up wording for what is left, only so that the text can be read; that is not the original.").arg(m_ai->target()).arg(m_ai->guessSections() * MojibakeAi::GuessRequests);
        else notice = state.limit.isEmpty() ? MojibakePage::tr("The steps in the AI menu send the text to %1 and cost API fees.").arg(m_ai->target()) : state.limit;
    }
    m_notice->setText(notice);
    m_notice->setVisible(!notice.isEmpty());

    m_options->setVisible(offered && configured && (lossyTop || !reasoningOptions.isEmpty()));
    m_mode->setVisible(lossyTop);
    m_attempts->setVisible(lossyTop && m_ai->refinementMode() == MojibakeAi::RefinementMode::WholeSection);
    syncReasoningCombo(reasoningOptions, selectedReasoning, configured ? MojibakeAi::recommendedReasoning(config) : QString());
    m_reasoning->setVisible(!reasoningOptions.isEmpty());
    m_reasoning->setToolTip(reasoningNote);
    for (auto* combo : {m_mode, m_attempts, m_reasoning}) combo->setEnabled(!busy && !state.analyzing);
    m_options->setModified(m_mode->currentIndex() != 0 || m_ai->attempts() != 1);
    m_hint->setText(hint(state, chunks, reasoningNote));
    m_guessHint->setVisible(guessable);
    if (guessable)
        m_guessHint->setText(MojibakePage::tr("AI deep guess lets %1 make up wording for the remaining □ and replace guessed characters that read wrongly, so that the text can be read. Characters whose bytes survived never change. Only wording that gives the same garbled text is used, and it appears as a separate result; it is not the original. It sends the refined text in %2 part(s), each in up to %3 requests, and costs API fees.")
            .arg(m_ai->target()).arg(m_ai->guessSections()).arg(MojibakeAi::GuessRequests));

    // One status at a time: that of the AI from its start until the page has news of its own.
    const bool aiStatus = !m_ai->status().isEmpty() && !state.localNews;
    m_status->setText(m_ai->status());
    m_status->setVisible(aiStatus);
    m_frame->status()->setVisible(!aiStatus);
    m_live->setText(m_ai->liveNote());
    m_live->setVisible(busy);
    m_progress->setVisible(busy && m_ai->refined());
    m_progress->setRange(0, std::max(1, m_ai->progressMaximum()));
    m_progress->setValue(m_ai->progress());
}

void MojibakeAiPanel::retranslate() {
    m_menu->setText(MojibakePage::tr("AI steps"));
    m_cancel->setText(MojibakePage::tr("Cancel AI"));
    m_options->setTitle(MojibakePage::tr("AI options"));
    for (auto* button : {m_advice, m_adviceBar}) button->setText(tr("How to choose a model"));
    m_mode->setItemText(0, MojibakePage::tr("Whole-section alignment (recommended)"));
    m_mode->setItemText(1, MojibakePage::tr("Span-by-span fills (legacy)"));
    m_attempts->setItemText(0, MojibakePage::tr("Ask once"));
    for (int i = 1; i < m_attempts->count(); ++i) m_attempts->setItemText(i, MojibakePage::tr("Ask %1 times and vote").arg(m_attempts->itemData(i).toInt()));
    m_reasoningOptions.clear();
}
