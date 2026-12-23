// The deep guess: a readable text instead of a faithful one. See MojibakeAi::guess().
#include "MojibakeAi.h"
#include "ai/AiService.h"
#include "services/AppSettings.h"
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QtConcurrentRun>
#include <algorithm>
using namespace mojibake;
namespace {
constexpr qsizetype GuessBefore = 300, GuessAfter = 150;  // read-only text sent on each side
constexpr int KeptHints = 6, FittingHints = 3;
bool lost(const LossyRecovery& r, const qsizetype i) { return static_cast<CharEvidence>(r.evidence.at(i)) == CharEvidence::Unknown; }
int lostCount(const LossyRecovery& r) { return static_cast<int>(r.evidence.count(static_cast<char>(CharEvidence::Unknown))); }
// A run of lost characters must stay one line of visible characters.
bool usable(const QString& fill) {
    return std::ranges::none_of(fill, [](const QChar c) {
        return c.isSpace() || c == QChar(LossyGbkRecovery::UnknownMark) || c == QChar(0xfffd) || c.unicode() < 0x80;
    });
}
struct Filled {
    std::shared_ptr<const LossyRecovery> text;  // null if nothing changed or the replay failed
    QHash<qsizetype, MojibakeAi::GuessHint> hints;
    int byModel = 0, byWordModel = 0, left = 0;
};
// Uses the first alternative of each gap that fits. In the last round, a gap whose
// alternatives all failed takes the fitting text closest to them.
Filled fillGaps(const LossyRecovery& base, const qsizetype begin, const qsizetype end, const QHash<int, QStringList>& fills,
                QHash<qsizetype, MojibakeAi::GuessHint> hints, const bool last) {
    Filled out;
    auto r = base;
    const auto gaps = MojibakeAi::guessGaps(r, begin, end);
    for (qsizetype k = 0; k < gaps.size(); ++k) {
        const auto at = gaps[k].textBegin;
        const auto length = gaps[k].textEnd - at;
        auto& hint = hints[at];
        bool done = false;
        for (const auto& fill : fills.value(static_cast<int>(k + 1))) {
            if (fill.size() != length || !usable(fill)) continue;
            if (LossyGbkRecovery::replaceRun(r, at, fill, MojibakeAi::GuessMark)) { done = true; break; }
            if (!hint.rejected.contains(fill)) hint.rejected.prepend(fill);
        }
        if (done) { out.byModel += static_cast<int>(length); hints.remove(at); continue; }
        // Never invent from the word model alone: without any answer the gap stays open.
        if (hint.rejected.isEmpty()) { out.left += static_cast<int>(length); continue; }
        while (hint.rejected.size() > KeptHints) hint.rejected.removeLast();
        hint.fitting.clear();
        auto near = LossyGbkRecovery::candidates(r, at, gaps[k].textEnd, last ? 1 : FittingHints, 64, hint.rejected);
        // A long gap in text damaged with one mark per broken sequence may need a wide search, which takes about a second.
        if (last && near.isEmpty()) near = LossyGbkRecovery::candidates(r, at, gaps[k].textEnd, 1, 1024, hint.rejected);
        if (last && !near.isEmpty() && usable(near.first().text) && LossyGbkRecovery::replaceRun(r, at, near.first().text, MojibakeAi::GuessMark)) {
            for (qsizetype i = 0; i < length; ++i) {
                const bool wanted = std::ranges::any_of(hint.rejected, [&](const QString& fill) { return fill[i] == r.text[at + i]; });
                ++(wanted ? out.byModel : out.byWordModel);
            }
            hints.remove(at);
            continue;
        }
        for (const auto& c : near) hint.fitting << c.text;
        out.left += static_cast<int>(length);
    }
    if (out.byModel + out.byWordModel > 0) {
        // fits() checked each gap in its surroundings; this is the promise made to the user.
        if (LossyGbkRecovery::lossyUtf8(r.bytes, r.replacement) == r.source) out.text = std::make_shared<const LossyRecovery>(std::move(r));
        else { out = {}; out.left = 1; return out; }
    }
    out.hints = std::move(hints);
    return out;
}
}
QList<RepairUnit> MojibakeAi::guessGaps(const LossyRecovery& r, const qsizetype textBegin, const qsizetype textEnd) {
    QList<RepairUnit> gaps;
    for (qsizetype i = textBegin; i < textEnd; ++i) {
        if (!lost(r, i)) continue;
        RepairUnit gap{.textBegin = i};
        while (i < textEnd && lost(r, i)) ++i;
        gap.textEnd = i;
        gap.minLength = gap.maxLength = static_cast<int>(gap.textEnd - gap.textBegin);
        gaps.append(gap);
    }
    return gaps;
}
std::vector<MojibakeAi::GuessSection> MojibakeAi::planGuess(const LossyRecovery& r) {
    std::vector<GuessSection> sections;
    qsizetype begin = 0;
    int gaps = 0;
    const auto size = std::min(r.text.size(), r.evidence.size());
    for (qsizetype i = 0; i < size; ++i) {
        const bool gap = lost(r, i), open = gap && i + 1 < size && lost(r, i + 1);
        gaps += gap && !open;
        if (open) continue;  // never cut a gap
        const auto c = r.text[i];
        const auto length = i + 1 - begin;
        const bool full = length >= GuessCharacters || gaps >= GuessGaps;
        const bool overfull = length >= 2 * GuessCharacters || gaps >= 3 * GuessGaps / 2;
        const bool sentence = !gap && QStringView(u"。！？；").contains(c);
        const bool paragraph = c == u'\n';
        if (i + 1 < size && !(full && (paragraph || (sentence && (length >= 3 * GuessCharacters / 2 || gaps >= 5 * GuessGaps / 4)))) && !overfull) continue;
        if (gaps) sections.push_back({.textBegin = begin, .textEnd = i + 1});
        begin = i + 1; gaps = 0;
    }
    return sections;
}
QJsonObject MojibakeAi::guessRequest(const LossyRecovery& r, const qsizetype textBegin, const qsizetype textEnd,
                                     const QHash<qsizetype, GuessHint>& hints, const QStringList& glossary) {
    QString text;
    QJsonArray list;
    auto at = textBegin;
    const auto gaps = guessGaps(r, textBegin, textEnd);
    for (qsizetype k = 0; k < gaps.size(); ++k) {
        const auto& gap = gaps[k];
        text += r.text.mid(at, gap.textBegin - at) + QStringLiteral("⟦%1:").arg(k + 1)
              + QString(gap.textEnd - gap.textBegin, QChar(LossyGbkRecovery::UnknownMark)) + QStringLiteral("⟧");
        at = gap.textEnd;
        QJsonObject entry{{"id", QString::number(k + 1)}, {"length", gap.maxLength}};
        if (const auto hint = hints.constFind(gap.textBegin); hint != hints.cend()) {
            if (!hint->rejected.isEmpty()) entry.insert("rejected", QJsonArray::fromStringList(hint->rejected));
            if (!hint->fitting.isEmpty()) entry.insert("fitting", QJsonArray::fromStringList(hint->fitting));
        }
        list.append(entry);
    }
    text += r.text.mid(at, textEnd - at);
    const auto before = std::max<qsizetype>(0, textBegin - GuessBefore);
    return {{"task", "lossy_gbk_guess"}, {"text", text}, {"gaps", list}, {"before", r.text.mid(before, textBegin - before)},
            {"after", r.text.mid(textEnd, GuessAfter)}, {"glossary", QJsonArray::fromStringList(glossary)}};
}
QHash<int, QStringList> MojibakeAi::parseGuesses(const QJsonObject& o) {
    QHash<int, QStringList> parsed;
    const auto fills = o.value("fills").toObject();
    for (auto it = fills.begin(); it != fills.end(); ++it) {
        bool ok = false;
        const int id = it.key().toInt(&ok);
        if (!ok) continue;
        QStringList alternatives;
        if (it.value().isString()) alternatives << it.value().toString();
        for (const auto& value : it.value().toArray()) if (value.isString() && alternatives.size() < 8) alternatives << value.toString();
        if (!alternatives.isEmpty()) parsed.insert(id, alternatives);
    }
    return parsed;
}
ai::Request MojibakeAi::buildGuessRequest(const QJsonObject& context, const QString& localeOrLanguage) {
    return {
        .systemPrompt = promptForContext(context, localeOrLanguage),
        .payload = context,
        .boundedThinking = true,
        .allowOutputLimited = true,
        .acceptsReply = [](const QJsonObject& json, bool) { return !parseGuesses(json).isEmpty(); }
    };
}
int MojibakeAi::guessCount() const {
    if (!m_refining || !hasResult()) return 0;
    // An interrupted guess goes on where it stopped; a complete one starts over.
    if (m_guess && m_guessBase == m_revision) if (const int left = lostCount(*m_guess)) return left;
    return static_cast<int>(m_evidence.count(static_cast<char>(CharEvidence::Unknown)));
}
void MojibakeAi::guess() {
    if (!configured() || !canGuess()) return;
    if (!m_guess || m_guessBase != m_revision || !lostCount(*m_guess)) {
        const auto base = recovery();
        if (!base) { m_status = tr("Deep guess is not possible: the current text does not reproduce the damaged text."); emit changed(); return; }
        m_guess = base; m_guessBase = m_revision; ++m_guessRevision;
        m_guessTotal = lostCount(*base);
        m_guessFilled = m_guessLocal = 0;
    }
    ++m_generation;
    m_verifying = 0;
    m_guessQueue = planGuess(*m_guess);
    m_guessNext = 0; m_guessSplits = 0; m_requests = 0;
    m_guessStatus.clear(); m_received.clear();
    m_guessing = m_busy = true;
    m_elapsed.start(); m_ticker.start();
    dispatchGuess();
}
void MojibakeAi::dispatchGuess() {
    if (!m_guessing) return;
    if (m_running.front() >= 0 || m_verifying > 0 || m_services.front()->isBusy()) { updateStatus(); emit changed(); return; }
    if (m_guessNext >= static_cast<int>(m_guessQueue.size())) { finishGuess(tr("Deep guess finished.")); return; }
    if (m_requests >= MaxRequestsPerRun) {
        finishGuess(tr("Deep guess paused after %1 requests in one run.").arg(MaxRequestsPerRun));
        return;
    }
    // One part after another: what was invented so far is the context of the next part.
    auto& section = m_guessQueue[m_guessNext];
    ++section.rounds; ++m_requests;
    const auto request = guessRequest(*m_guess, section.textBegin, section.textEnd, section.hints, m_context ? m_glossary : QStringList{});
    const auto generation = m_generation;
    m_running.front() = m_guessNext;
    const auto config = effectiveConfiguration();
    m_requestConfigurations.front() = config;
    m_requestConfigurations.front().apiKey.clear();
    m_services.front()->analyze(config, buildGuessRequest(request, m_settings->locale()));
    if (generation == m_generation && m_guessing) { updateStatus(); emit changed(); }
}
void MojibakeAi::applyGuess(const QHash<int, QStringList>& fills) {
    if (!m_guessing || !m_guess || m_guessNext >= static_cast<int>(m_guessQueue.size())) return;
    const auto section = m_guessQueue[m_guessNext];
    const bool last = section.rounds >= GuessRounds;
    ++m_verifying;
    auto* watcher = new QFutureWatcher<Filled>(this);
    connect(watcher, &QFutureWatcher<Filled>::finished, this, [this, watcher, last, generation = m_generation] {
        watcher->deleteLater();
        if (generation != m_generation || !m_guessing) return;
        --m_verifying;
        const auto filled = watcher->result();
        if (filled.text) {
            m_guess = filled.text; ++m_guessRevision;
            m_guessFilled += filled.byModel; m_guessLocal += filled.byWordModel;
        }
        if (last || !filled.left) ++m_guessNext;
        else m_guessQueue[m_guessNext].hints = filled.hints;
        updateStatus(); emit changed();
        QMetaObject::invokeMethod(this, [this, generation] {
            if (generation == m_generation) dispatchGuess();
        }, Qt::QueuedConnection);
    });
    watcher->setFuture(QtConcurrent::run([base = m_guess, section, fills, last] {
        return fillGaps(*base, section.textBegin, section.textEnd, fills, section.hints, last);
    }));
    updateStatus(); emit changed();
}
void MojibakeAi::failGuess(const bool outputLimited, const QString& error) {
    auto& section = m_guessQueue[m_guessNext];
    const auto gaps = guessGaps(*m_guess, section.textBegin, section.textEnd);
    if (!outputLimited || gaps.size() < 2 || m_guessSplits >= MaxAutomaticSplits) {
        finishGuess(tr("Deep guess stopped: %1").arg(error));
        return;
    }
    ++m_guessSplits;
    GuessSection rest = section;
    section.rounds = rest.rounds = 0;
    section.textEnd = rest.textBegin = gaps[gaps.size() / 2].textBegin;
    m_guessQueue.insert(m_guessQueue.begin() + m_guessNext + 1, std::move(rest));
    QMetaObject::invokeMethod(this, [this, generation = m_generation] {
        if (generation == m_generation) dispatchGuess();
    }, Qt::QueuedConnection);
}
void MojibakeAi::finishGuess(const QString& status) {
    ++m_generation;
    m_verifying = 0;
    m_guessing = m_busy = false;
    m_running.front() = -1;
    m_services.front()->cancel();
    m_ticker.stop();
    m_guessQueue.clear();
    const int left = m_guess ? lostCount(*m_guess) : 0;
    m_guessStatus = status + ' ' + tr("%1 of %2 lost characters are filled.").arg(m_guessTotal - left).arg(m_guessTotal);
    if (left) m_guessStatus += ' ' + tr("Click “AI deep guess” again to continue with the rest.");
    // Nothing was filled: a card with the same text as the refined one would only confuse.
    if (m_guessTotal == left) { m_guess.reset(); ++m_guessRevision; }
    m_status = m_guessStatus;
    emit changed();
}
QStringList MojibakeAi::guessExplanation() const {
    QStringList lines;
    if (!m_guess) return lines;
    lines << tr("The model made up wording for characters whose bytes are gone, so that the text can be read. It is not the original wording; use the AI refined text when accuracy matters.");
    lines << tr("Garbling this text again gives exactly the damaged text you started from, but so would many other texts.");
    lines << tr("Of %1 lost characters, %2 were worded by the model and %3 chosen by the local word model because no wording of the model fitted; %4 are still open.")
                 .arg(m_guessTotal).arg(m_guessFilled).arg(m_guessLocal).arg(lostCount(*m_guess));
    lines << tr("All other characters are the same as in the text the guess started from.");
    if (m_guessBase != m_revision) lines << tr("The AI refined text has changed since. Run the deep guess again to start from the new one.");
    if (!m_guessStatus.isEmpty()) lines << m_guessStatus;
    return lines;
}
