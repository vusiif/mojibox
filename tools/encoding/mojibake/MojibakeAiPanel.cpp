#include "MojibakeAiPanel.h"
#include "LossyGbkRecovery.h"
#include "MojibakeAi.h"
#include "MojibakePage.h"
#include "RecoveryWorkspace.h"
#include "UiTheme.h"
#include "fun_progress/FunProgressBar.h"
#include "ai/AiService.h"
#include "services/AppSettings.h"
#include <ElaComboBox.h>
#include <ElaPushButton.h>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>

MojibakeAiPanel::MojibakeAiPanel(const QString& objectPrefix, QWidget* hostCard, QWidget* dialogParent,
                                 MojibakeAi* ai, AppSettings* settings, QObject* parent)
    : QObject(parent), m_dialogParent(dialogParent), m_ai(ai), m_settings(settings) {
    const auto button = [hostCard, &objectPrefix](const char* suffix) {
        auto* b = new ElaPushButton(hostCard);
        b->setObjectName(objectPrefix + QLatin1String(suffix));
        return b;
    };
    m_analyze = button("AiAnalyze");
    m_mode = new ElaComboBox(hostCard);
    m_mode->setObjectName(objectPrefix + QLatin1String("AiMode"));
    m_mode->addItem({}, static_cast<int>(MojibakeAi::RefinementMode::WholeSection));
    m_mode->addItem({}, static_cast<int>(MojibakeAi::RefinementMode::MarkedUnits));
    m_mode->setCurrentIndex(0);
    m_mode->hide();
    m_ai->setRefinementMode(MojibakeAi::RefinementMode::WholeSection);

    m_attempts = new ElaComboBox(hostCard);
    m_attempts->setObjectName(objectPrefix + QLatin1String("AiAttempts"));
    m_attempts->addItem({}, 1);
    m_attempts->addItem({}, MojibakeAi::VoteAttempts);
    m_attempts->setCurrentIndex(0);  // voting costs several times as much: never without being asked
    m_attempts->hide();

    m_reasoning = new ElaComboBox(hostCard);
    m_reasoning->setObjectName(objectPrefix + QLatin1String("AiReasoning"));
    m_reasoning->hide();

    m_polish = button("AiPolish");
    m_polish->hide();
    m_review = button("AiReview");
    m_review->hide();
    m_guess = button("AiGuess");
    m_guess->hide();
    m_cancel = button("AiCancel");
    m_cancel->hide();
    m_received = button("AiReceived");
    m_received->hide();

    m_hint = ui::label({}, 9, ui::Tone::Secondary, hostCard);
    m_hint->setObjectName(objectPrefix + QLatin1String("AiHint"));
    m_guessHint = ui::label({}, 9, ui::Tone::Secondary, hostCard);
    m_guessHint->setObjectName(objectPrefix + QLatin1String("AiGuessHint"));
    m_guessHint->hide();
    m_status = ui::label({}, 10, ui::Tone::Secondary, hostCard);
    m_status->setObjectName(objectPrefix + QLatin1String("AiStatus"));
    m_live = ui::label({}, 9, ui::Tone::Secondary, hostCard);
    m_live->setObjectName(objectPrefix + QLatin1String("AiLive"));
    m_live->setTextFormat(Qt::PlainText); m_live->setWordWrap(true); m_live->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_live->setMinimumHeight(2 * m_live->fontMetrics().lineSpacing());  // the page must not jump as the note grows
    m_live->hide();
    m_progress = new ui::FunProgressBar(hostCard);
    m_progress->setObjectName(objectPrefix + QLatin1String("AiProgress"));
    m_progress->setTextVisible(false);
    m_progress->hide();

    connect(m_analyze, &ElaPushButton::clicked, this, &MojibakeAiPanel::analyzeRequested);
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
    connect(m_review, &ElaPushButton::clicked, this, [this] { MojibakePage::requestReadableContext(m_dialogParent, m_ai); });
    connect(m_polish, &ElaPushButton::clicked, m_ai, &MojibakeAi::polish);
    connect(m_guess, &ElaPushButton::clicked, m_ai, &MojibakeAi::guess);
    connect(m_cancel, &ElaPushButton::clicked, m_ai, &MojibakeAi::cancel);
    connect(m_received, &ElaPushButton::clicked, this, [this] { MojibakePage::showReceivedOutput(m_dialogParent, m_ai); });
    if (m_settings) {
        connect(m_settings, &AppSettings::aiConfigurationChanged, this, [this] { m_ai->reset(); });
    }
}

void MojibakeAiPanel::addActions(QLayout* layout) {
    layout->addWidget(m_analyze);
    layout->addWidget(m_mode);
    layout->addWidget(m_attempts);
    layout->addWidget(m_reasoning);
    layout->addWidget(m_cancel);
    layout->addWidget(m_received);
    layout->addWidget(m_polish);
    layout->addWidget(m_review);
    layout->addWidget(m_guess);
}

void MojibakeAiPanel::addFeedback(QVBoxLayout* layout) {
    layout->addWidget(m_hint);
    layout->addWidget(m_guessHint);
    layout->addWidget(m_status);
    layout->addWidget(m_progress);
    layout->addWidget(m_live);
}

WorkspaceCandidate MojibakeAiPanel::card() const {
    WorkspaceCandidate ai;
    if (m_ai->hasResult()) {
        ai.title = m_ai->refined() ? MojibakePage::tr("AI refined text") : MojibakePage::tr("AI suggestion");
        ai.badge = "AI";
        ai.text = m_ai->displayText();
        ai.evidence = m_ai->displayEvidence();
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
    guess.evidence = m_ai->guessEvidence();
    return guess;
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

void MojibakeAiPanel::update(const State& state) {
    m_lastState = state;
    const bool configured = m_ai->configured();
    const bool busy = m_ai->busy();
    const bool lossyTop = state.lossy != nullptr;
    const int chunks = lossyTop ? m_ai->cachedChunkCount(state.lossy) : 0;
    const auto config = m_ai->effectiveConfiguration();
    const auto reasoningOptions = configured ? ai::AiService::reasoningEfforts(config) : QStringList{};
    const auto selectedReasoning = configured ? ai::AiService::effectiveReasoningOption(config) : QString();
    const auto reasoningNote = configured ? MojibakeAi::reasoningHint(config) : QString();

    m_analyze->setText(lossyTop ? MojibakePage::tr("AI refinement (%n chunk(s))", nullptr, chunks)
                                : MojibakePage::tr("AI deep analysis"));
    m_analyze->setEnabled(configured && !busy && !state.analyzing && (lossyTop ? chunks > 0 : state.canSuggest));

    m_mode->setVisible(lossyTop && !state.analyzing);
    m_mode->setEnabled(!busy && !state.analyzing);

    m_attempts->setVisible(lossyTop && !state.analyzing && m_ai->refinementMode() == MojibakeAi::RefinementMode::WholeSection);
    m_attempts->setEnabled(!busy && !state.analyzing);

    syncReasoningCombo(reasoningOptions, selectedReasoning, configured ? MojibakeAi::recommendedReasoning(config) : QString());
    m_reasoning->setVisible(configured && !state.analyzing && !reasoningOptions.isEmpty());
    m_reasoning->setEnabled(!busy && !state.analyzing);
    m_reasoning->setToolTip(reasoningNote);

    const int polishChunks = lossyTop ? m_ai->polishCount() : 0;
    m_polish->setText(MojibakePage::tr("Residual polish (%n section(s))", nullptr, polishChunks));
    m_polish->setVisible(configured && lossyTop && !state.analyzing && m_ai->canPolish());
    m_review->setText(MojibakePage::tr("Review with readable context…"));
    m_review->setVisible(configured && lossyTop && !state.analyzing && m_ai->canReview());
    const bool guessable = configured && lossyTop && !state.analyzing && m_ai->canGuess();
    m_guess->setText(m_ai->guessCount() ? MojibakePage::tr("AI deep guess (%n □)", nullptr, m_ai->guessCount()) : MojibakePage::tr("AI deep guess"));
    m_guess->setVisible(guessable);
    m_guessHint->setVisible(guessable);
    if (guessable)
        m_guessHint->setText(MojibakePage::tr("AI deep guess lets %1 make up wording for the remaining □ and replace guessed characters that read wrongly, so that the text can be read. Characters whose bytes survived never change. Only wording that gives the same garbled text is used, and it appears as a separate result; it is not the original. It sends the refined text in %2 part(s), each in up to %3 requests, and costs API fees.")
            .arg(m_ai->target()).arg(m_ai->guessSections()).arg(MojibakeAi::GuessRounds));
    m_cancel->setVisible(busy);
    m_received->setText(MojibakePage::tr("Received AI output"));
    m_received->setVisible(!m_ai->receivedText().isEmpty());

    if (!configured) {
        m_hint->setText(MojibakePage::tr("Configure the AI API address and model in Settings first. Local analysis does not upload text."));
    } else if (lossyTop) {
        QString hint = m_ai->refinementMode() == MojibakeAi::RefinementMode::WholeSection
            ? MojibakePage::tr("AI refinement sends the raw damaged text in %n section(s) to %1, three at a time, then realigns each reply to surviving bytes; this may take a while and cost API fees.", nullptr, chunks).arg(m_ai->target())
            : MojibakePage::tr("AI refinement sends the marked local draft in %n chunk(s) to %1, three at a time. Each reply is checked against the surviving bytes; this may take a while and cost API fees.", nullptr, chunks).arg(m_ai->target());
        if (m_ai->attempts() > 1)
            hint += '\n' + MojibakePage::tr("Voting asks for each section %1 times, for about %1 times the requests and tokens. A character that lost all its bytes is filled only if at least two replies agree; otherwise it stays □. In our December 2026 tests with deepseek-flash (low reasoning) this left about 70% fewer wrong fills than asking once, while about as many characters were right overall.").arg(m_ai->attempts());
        hint += '\n' + m_ai->consumptionEstimate(state.lossy);
        if (!reasoningNote.isEmpty()) hint += '\n' + reasoningNote;
        if (const auto warning = MojibakeAi::heavyDamageWarning(*state.lossy); !warning.isEmpty())
            hint += '\n' + warning + '\n' + MojibakeAi::modelExpectation(config, m_ai->refinementMode());
        m_hint->setText(hint);
    } else {
        QString hint = state.nonLossyHint;
        if (state.canSuggest && !reasoningNote.isEmpty()) hint += '\n' + reasoningNote;
        m_hint->setText(hint);
    }

    m_status->setText(m_ai->status());
    m_status->setVisible(!m_ai->status().isEmpty());
    m_live->setText(m_ai->liveNote());
    m_live->setVisible(busy);
    m_progress->setVisible(busy && m_ai->refined());
    m_progress->setRange(0, std::max(1, m_ai->progressMaximum()));
    m_progress->setValue(m_ai->progress());
}

void MojibakeAiPanel::retranslate() {
    m_cancel->setText(MojibakePage::tr("Cancel AI"));
    m_mode->setItemText(0, MojibakePage::tr("Whole-section alignment (recommended)"));
    m_mode->setItemText(1, MojibakePage::tr("Span-by-span fills (legacy)"));
    m_attempts->setItemText(0, MojibakePage::tr("Ask once"));
    m_attempts->setItemText(1, MojibakePage::tr("Ask %1 times and vote").arg(MojibakeAi::VoteAttempts));
    m_reasoningOptions.clear();
}
