// The deep guess: a readable text instead of a faithful one. See MojibakeAi::guess().
#include "MojibakeAi.h"
#include "ai/AiService.h"
#include "services/AppSettings.h"
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QtConcurrentRun>
#include <algorithm>
#include <cstdlib>
#include <numeric>
#include <utility>
using namespace mojibake;
namespace {
constexpr qsizetype GuessBefore = 300, GuessAfter = 150;  // read-only text sent on each side
constexpr int KeptHints = 6, FittingHints = 3;
constexpr int PossibleCharacters = 40;                      // listed per half-surviving character the model wants changed
constexpr qsizetype MostSuspects = 30;                      // listed per request
constexpr qsizetype SuspectBefore = 10, SuspectAfter = 8;   // text shown around a doubtful mark
constexpr qsizetype FixCharacters = 24, FixesPerReply = 40;
bool lost(const LossyRecovery& r, const qsizetype i) { return static_cast<CharEvidence>(r.evidence.at(i)) == CharEvidence::Unknown; }
bool certain(const LossyRecovery& r, const qsizetype i) { return static_cast<CharEvidence>(r.evidence.at(i)) == CharEvidence::Exact; }
// The same with LossyGbkRecovery::shownEvidence(), where a doubtful character is not certain.
bool firm(const QByteArray& marks, const qsizetype i) { return static_cast<CharEvidence>(marks.at(i)) == CharEvidence::Exact; }
int lostCount(const LossyRecovery& r) { return static_cast<int>(r.evidence.count(static_cast<char>(CharEvidence::Unknown))); }
// A run of lost characters must stay one line of visible characters.
bool usable(const QString& fill) {
    return std::ranges::none_of(fill, [](const QChar c) {
        return c.isSpace() || c == QChar(LossyGbkRecovery::UnknownMark) || c == QChar(0xfffd) || c.unicode() < 0x80;
    });
}
// Puts wording in place of characters that were guessed earlier. Characters whose
// bytes all survived must stay, unless they are doubtful; the others keep their mark where they do not change.
bool reword(LossyRecovery& r, const QByteArray& marks, const qsizetype at, const QString& wording) {
    auto next = r;
    for (qsizetype i = 0; i < wording.size(); ++i) {
        if (wording[i] == r.text[at + i]) continue;
        qsizetype last = i;
        for (qsizetype k = i; k < wording.size() && !firm(marks, at + k); ++k) if (wording[k] != r.text[at + k]) last = k;
        const auto part = wording.mid(i, last + 1 - i);
        if (firm(marks, at + i) || !usable(part) || !LossyGbkRecovery::replaceSpan(next, at + i, at + last + 1, part, MojibakeAi::GuessMark)) return false;
        for (qsizetype k = i; k <= last; ++k) if (wording[k] == r.text[at + k]) next.evidence[at + k] = r.evidence[at + k];
        i = last;
    }
    r = std::move(next);
    return true;
}
// Where a quoted passage stands: only if it is there once, without □ and with something to change.
qsizetype locate(const LossyRecovery& r, const QByteArray& marks, const qsizetype begin, const qsizetype end, const QString& quote) {
    qsizetype found = -1;
    for (auto at = r.text.indexOf(quote, begin); at >= 0 && at + quote.size() <= end; at = r.text.indexOf(quote, at + 1)) {
        bool open = false, all = true;
        for (qsizetype i = at; i < at + quote.size(); ++i) { open |= lost(r, i); all &= firm(marks, i); }
        if (open || all) continue;
        if (found >= 0) return -1;
        found = at;
    }
    return found;
}
// The gaps the model is asked about: every run of □, and the wordings it wanted to change but did not manage to.
QList<RepairUnit> slotsOf(const LossyRecovery& r, const qsizetype begin, const qsizetype end, const QHash<qsizetype, MojibakeAi::GuessHint>& hints) {
    auto all = MojibakeAi::guessGaps(r, begin, end);
    for (auto it = hints.cbegin(); it != hints.cend(); ++it)
        if (const auto n = it->length; n > 0 && it.key() >= begin && it.key() + n <= end)
            all.append({.textBegin = it.key(), .textEnd = it.key() + n, .minLength = n, .maxLength = n});
    std::ranges::sort(all, {}, &RepairUnit::textBegin);
    return all;
}
struct Filled {
    std::shared_ptr<const LossyRecovery> text;  // null if nothing changed or the replay failed
    QHash<qsizetype, MojibakeAi::GuessHint> hints;
    int byModel = 0, byWordModel = 0, changed = 0, left = 0;
    QList<MarkSuspect> suspects;
    qsizetype grown = 0;  // characters more than before: some fills have another length than their gap
};
// Uses the first alternative of each gap that fits. In the last round, a gap whose
// alternatives all failed takes the fitting text closest to them. Fixes go first, so that
// the gaps next to them are judged in the corrected text; one that does not fit is
// asked about again and finally dropped, which leaves the text as it was.
// Where the damage hid how many characters were lost, one more or fewer may fit too. By
// chance that hardly ever happens, so such a fill is worth at least as much as another.
Filled fillGaps(const LossyRecovery& base, const qsizetype begin, const qsizetype end, const QHash<int, QStringList>& fills,
                const QList<MojibakeAi::GuessFix>& fixes, QHash<qsizetype, MojibakeAi::GuessHint> hints, const bool last) {
    Filled out;
    auto r = base;
    const auto gaps = slotsOf(r, begin, end, hints);
    const auto asked = hints;
    const auto marks = LossyGbkRecovery::shownEvidence(base);
    // Changes of length wait until the end, so that all positions stay those of base.
    const bool elastic = base.replacement == Utf8Replacement::MaximalSubpart;
    struct Change { qsizetype at, length; QString text; };
    QList<Change> changes;
    const auto otherLength = [elastic](const qsizetype wanted, const qsizetype given) { return elastic && given > 0 && std::abs(given - wanted) == 1; };
    const auto put = [&](const qsizetype at, const qsizetype length, const QString& text) {
        if (!usable(text)) return false;
        auto trial = r;
        if (!LossyGbkRecovery::replaceSpan(trial, at, at + length, text, MojibakeAi::GuessMark)) return false;
        changes.append({at, length, text});
        return true;
    };
    // Uses the first wording that fits, or keeps the failed ones for the next request.
    const auto change = [&](const qsizetype at, const qsizetype length, const QStringList& wordings) {
        auto hint = hints.take(at);
        for (const auto& wording : wordings) {
            if (wording.size() != length) continue;
            if (reword(r, marks, at, wording)) return;
            if (!hint.rejected.contains(wording)) hint.rejected.prepend(wording);
        }
        if (last || wordings.isEmpty() || hint.rejected.isEmpty()) return;
        while (hint.rejected.size() > KeptHints) hint.rejected.removeLast();
        hint.length = static_cast<int>(length);
        hint.fitting.clear();
        for (const auto& c : LossyGbkRecovery::candidates(r, at, at + length, FittingHints, 64, hint.rejected)) hint.fitting << c.text;
        hints.insert(at, hint);
        ++out.left;
    };
    for (qsizetype k = 0; k < gaps.size(); ++k)
        if (asked.value(gaps[k].textBegin).length > 0) change(gaps[k].textBegin, gaps[k].textEnd - gaps[k].textBegin, fills.value(static_cast<int>(k + 1)));
    for (const auto& fix : fixes) {
        // The quote refers to the text the model saw.
        const auto quoted = locate(base, marks, begin, end, fix.from);
        if (quoted < 0) continue;
        const auto size = fix.from.size();
        QStringList valid;
        auto first = size, stop = qsizetype{0};  // the part of the quote that any wording changes
        for (const auto& wording : fix.to) {
            if (otherLength(size, wording.size())) {
                // What is left after the common start and end is the change; it needs a character on both sides.
                qsizetype head = 0, tail = 0;
                const auto shorter = std::min(size, wording.size()) - 1;
                while (head < shorter && fix.from[head] == wording[head]) ++head;
                while (tail < shorter - head && fix.from[size - 1 - tail] == wording[wording.size() - 1 - tail]) ++tail;
                const auto at = quoted + head, length = size - head - tail;
                bool free = r.text.mid(at, length) == base.text.mid(at, length);
                for (auto i = at; i < at + length; ++i) free &= !firm(marks, i);
                for (const auto& c : changes) free &= c.at + c.length <= at || c.at >= at + length;
                for (const auto* list : {&asked, &std::as_const(hints)})
                    for (auto it = list->cbegin(); it != list->cend(); ++it) free &= it.key() + std::max(it->length, 0) <= at || it.key() >= at + length;
                if (free && put(at, length, wording.mid(head, wording.size() - head - tail))) { valid.clear(); break; }
                continue;
            }
            if (wording.size() != size) continue;
            auto from = size, to = qsizetype{0};
            bool allowed = true;
            for (qsizetype i = 0; i < size; ++i) if (wording[i] != fix.from[i]) { allowed &= !firm(marks, quoted + i); from = std::min(from, i); to = i + 1; }
            if (!allowed || !to) continue;
            valid << wording; first = std::min(first, from); stop = std::max(stop, to);
        }
        if (valid.isEmpty()) continue;
        // Ask again about the whole run of guessed characters, as the word may be wrong as a whole.
        while (first > 0 && !firm(marks, quoted + first - 1)) --first;
        while (stop < size && !firm(marks, quoted + stop)) ++stop;
        const auto at = quoted + first, to = quoted + stop;
        if (to - at > FixCharacters || std::ranges::any_of(changes, [&](const Change& c) { return c.at < to && c.at + c.length > at; })) continue;
        const auto overlaps = [&](const auto& hint, const qsizetype from) { return hint.length > 0 && from < to && from + hint.length > at; };
        bool taken = false;
        for (auto it = asked.cbegin(); it != asked.cend(); ++it) taken |= overlaps(*it, it.key());
        for (auto it = hints.cbegin(); it != hints.cend(); ++it) taken |= overlaps(*it, it.key());
        if (taken) continue;
        QStringList wordings;
        for (const auto& wording : valid) wordings << wording.mid(first, stop - first);
        change(at, to - at, wordings);
    }
    for (qsizetype i = begin; i < end; ++i)
        out.changed += !lost(base, i) && base.evidence[i] != MojibakeAi::GuessMark && r.text[i] != base.text[i];
    const bool reworded = r.text != base.text;
    for (qsizetype k = 0; k < gaps.size(); ++k) {
        const auto at = gaps[k].textBegin;
        const auto length = gaps[k].textEnd - at;
        if (!lost(base, at)) continue;
        auto& hint = hints[at];
        bool done = false;
        for (const auto& fill : fills.value(static_cast<int>(k + 1))) {
            if (otherLength(length, fill.size()) && put(at, length, fill)) { done = true; break; }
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
    std::ranges::sort(changes, std::greater(), &Change::at);
    for (const auto& c : changes) {
        // Fills next to it came later; what no longer fits stays as it was.
        if (LossyGbkRecovery::replaceSpan(r, c.at, c.at + c.length, c.text, MojibakeAi::GuessMark)) {
            const auto grown = c.text.size() - c.length;
            out.grown += grown;
            if (!lost(base, c.at)) out.changed += static_cast<int>(c.text.size());
            QHash<qsizetype, MojibakeAi::GuessHint> moved;
            for (auto it = hints.cbegin(); it != hints.cend(); ++it) moved.insert(it.key() > c.at ? it.key() + grown : it.key(), it.value());
            hints = std::move(moved);
        } else if (lost(base, c.at)) { out.byModel -= static_cast<int>(c.length); out.left += static_cast<int>(c.length); }
    }
    if (reworded || !changes.isEmpty() || out.byModel + out.byWordModel > 0) {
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
    bool open = false;  // something in this part is not certain
    const auto size = std::min(r.text.size(), r.evidence.size());
    for (qsizetype i = 0; i < size; ++i) {
        const bool gap = lost(r, i), goesOn = gap && i + 1 < size && lost(r, i + 1);
        gaps += gap && !goesOn;
        open |= !certain(r, i);
        if (goesOn) continue;  // never cut a gap
        const auto c = r.text[i];
        const auto length = i + 1 - begin;
        const bool full = length >= GuessCharacters || gaps >= GuessGaps;
        const bool overfull = length >= 2 * GuessCharacters || gaps >= 3 * GuessGaps / 2;
        const bool sentence = !gap && QStringView(u"。！？；").contains(c);
        const bool paragraph = c == u'\n';
        if (i + 1 < size && !(full && (paragraph || (sentence && (length >= 3 * GuessCharacters / 2 || gaps >= 5 * GuessGaps / 4)))) && !overfull) continue;
        if (open) sections.push_back({.textBegin = begin, .textEnd = i + 1});
        begin = i + 1; gaps = 0; open = false;
    }
    return sections;
}
QJsonObject MojibakeAi::guessRequest(const LossyRecovery& r, const qsizetype textBegin, const qsizetype textEnd,
                                     const QHash<qsizetype, GuessHint>& hints, const QStringList& glossary) {
    QString text;
    QJsonArray list;
    auto at = textBegin;
    const auto gaps = slotsOf(r, textBegin, textEnd, hints);
    const auto marks = LossyGbkRecovery::shownEvidence(r);
    for (qsizetype k = 0; k < gaps.size(); ++k) {
        const auto& gap = gaps[k];
        const auto current = r.text.mid(gap.textBegin, gap.textEnd - gap.textBegin);
        text += r.text.mid(at, gap.textBegin - at) + QStringLiteral("⟦%1:").arg(k + 1)
              + current + QStringLiteral("⟧");
        at = gap.textEnd;
        QJsonObject entry{{"id", QString::number(k + 1)}, {"length", gap.maxLength}};
        if (const auto hint = hints.constFind(gap.textBegin); hint != hints.cend()) {
            if (!hint->rejected.isEmpty()) entry.insert("rejected", QJsonArray::fromStringList(hint->rejected));
            if (!hint->fitting.isEmpty()) entry.insert("fitting", QJsonArray::fromStringList(hint->fitting));
            if (hint->length > 0) {
                QJsonArray possible;
                for (auto i = gap.textBegin; i < gap.textEnd; ++i)
                    possible.append(firm(marks, i) ? QString(r.text[i]) : LossyGbkRecovery::alternatives(r, i, PossibleCharacters));
                entry.insert("possible", possible);
            }
        }
        list.append(entry);
    }
    text += r.text.mid(at, textEnd - at);
    const auto before = std::max<qsizetype>(0, textBegin - GuessBefore);
    return {{"task", "lossy_gbk_guess"}, {"text", text}, {"gaps", list}, {"lost_count_exact", r.replacement == Utf8Replacement::PerByte}, {"before", r.text.mid(before, textBegin - before)},
            {"after", r.text.mid(textEnd, GuessAfter)}, {"glossary", QJsonArray::fromStringList(glossary)}};
}
QJsonObject MojibakeAi::proofRequest(const LossyRecovery& r, const qsizetype textBegin, const qsizetype textEnd, const QList<MarkSuspect>& suspects) {
    const auto marks = LossyGbkRecovery::shownEvidence(r);
    const auto around = [&](const qsizetype at, const QString& shown) {
        const auto from = std::max(textBegin, at - SuspectBefore);
        return (r.text.mid(from, at - from) + shown + r.text.mid(at + 1, std::min(textEnd, at + 1 + SuspectAfter) - at - 1)).replace(u'\n', u' ');
    };
    QJsonArray list;
    for (const auto& s : suspects.first(std::min(suspects.size(), MostSuspects))) {
        QJsonObject entry{{"where", around(s.at, QStringLiteral("⟦%1⟧").arg(s.mark))}};
        switch (s.kind) {
        case MarkSuspect::Kind::NoPartner: entry.insert("problem", QStringLiteral("%1 has no matching %2").arg(s.mark, s.missing)); break;
        case MarkSuspect::Kind::Doubled: entry.insert("problem", QStringLiteral("two punctuation marks in a row")); break;
        case MarkSuspect::Kind::LineStart: entry.insert("problem", QStringLiteral("a paragraph cannot begin with this mark")); break;
        }
        entry.insert("fixed", firm(marks, s.at));
        if (!firm(marks, s.at)) entry.insert("possible", LossyGbkRecovery::alternatives(r, s.at, PossibleCharacters));
        if (!s.places.isEmpty()) {
            QJsonArray places;
            for (const auto at : s.places) places.append(around(at, QStringLiteral("⟦%1⟧").arg(r.text[at])));
            entry.insert("places", places);
        }
        list.append(entry);
    }
    const auto before = std::max<qsizetype>(0, textBegin - GuessBefore);
    return {{"task", "lossy_gbk_proof"}, {"text", r.text.mid(textBegin, textEnd - textBegin)}, {"suspects", list},
            {"before", r.text.mid(before, textBegin - before)}, {"after", r.text.mid(textEnd, GuessAfter)}};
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
QList<MojibakeAi::GuessFix> MojibakeAi::parseGuessFixes(const QJsonObject& o) {
    QList<GuessFix> parsed;
    for (const auto& value : o.value("fixes").toArray()) {
        const auto entry = value.toObject();
        GuessFix fix{.from = entry.value("from").toString(), .to = {}};
        const auto to = entry.value("to");
        if (to.isString()) fix.to << to.toString();
        for (const auto& wording : to.toArray()) if (wording.isString() && fix.to.size() < 8) fix.to << wording.toString();
        if (!fix.from.isEmpty() && !fix.to.isEmpty() && parsed.size() < FixesPerReply) parsed.append(fix);
    }
    return parsed;
}
ai::Request MojibakeAi::buildGuessRequest(const QJsonObject& context, const QString& localeOrLanguage) {
    return {
        .systemPrompt = promptForContext(context, localeOrLanguage),
        .payload = context,
        .boundedThinking = true,
        .allowOutputLimited = true,
        // Without gaps, a reply that finds nothing to fix is complete.
        .acceptsReply = [gapless = context.value("gaps").toArray().isEmpty()](const QJsonObject& json, bool) {
            return !parseGuesses(json).isEmpty() || !parseGuessFixes(json).isEmpty() || (gapless && json.value("fixes").isArray());
        }
    };
}
int MojibakeAi::guessCount() const {
    if (!m_refining || !hasResult()) return 0;
    // An interrupted guess goes on where it stopped; a complete one starts over.
    if (m_guess && m_guessBase == m_revision) {
        const int left = lostCount(*m_guess);
        if (left || !m_guessUnread.isEmpty()) return left;
    }
    return static_cast<int>(m_evidence.count(static_cast<char>(CharEvidence::Unknown)));
}
void MojibakeAi::guess() {
    if (!configured() || !canGuess()) return;
    if (!m_guess || m_guessBase != m_revision || (m_guessChecked >= m_guess->text.size() && m_guessUnread.isEmpty() && !lostCount(*m_guess))) {
        const auto base = recovery();
        if (!base) { m_status = tr("Deep guess is not possible: the current text does not reproduce the damaged text."); emit changed(); return; }
        m_guess = base; m_guessBase = m_revision; ++m_guessRevision;
        m_guessTotal = lostCount(*base);
        m_guessFilled = m_guessLocal = m_guessChanged = 0; m_guessChecked = 0; m_guessUnread.clear();
    }
    ++m_generation;
    m_verifying = 0;
    m_guessQueue = planGuess(*m_guess);
    // Going on: parts that were read before are asked about again only if they still have gaps.
    // Filled ones whose second reading was cut short get only that.
    const auto unread = std::exchange(m_guessUnread, {});
    std::erase_if(m_guessQueue, [&](GuessSection& part) {
        if (part.textEnd > m_guessChecked || !guessGaps(*m_guess, part.textBegin, part.textEnd).isEmpty()) return false;
        if (std::ranges::none_of(unread, [&](const qsizetype at) { return at >= part.textBegin && at < part.textEnd; })) return true;
        part.suspects = MarkCheck::suspects(*m_guess, part.textBegin, part.textEnd);
        if (!part.suspects.isEmpty()) m_guessUnread << part.textBegin;
        return part.suspects.isEmpty();
    });
    m_guessNext = 0; m_guessSplits = 0; m_requests = 0;
    m_guessStatus.clear(); m_received.clear();
    m_guessing = m_busy = true;
    m_elapsed.start(); m_ticker.start();
    dispatchGuess();
}
void MojibakeAi::dispatchGuess() {
    if (!m_guessing) return;
    if (m_running.front() >= 0 || m_verifying > 0 || m_services.front()->isBusy()) { updateStatus(); emit changed(); return; }
    if (m_guessNext >= static_cast<int>(m_guessQueue.size())) { m_guessChecked = m_guess->text.size(); finishGuess(tr("Deep guess finished.")); return; }
    if (m_requests >= MaxRequestsPerRun) {
        finishGuess(tr("Deep guess paused after %1 requests in one run.").arg(MaxRequestsPerRun));
        return;
    }
    // One part after another: what was invented so far is the context of the next part.
    auto& section = m_guessQueue[m_guessNext];
    ++section.rounds; ++m_requests;
    const auto request = section.suspects.isEmpty()
        ? guessRequest(*m_guess, section.textBegin, section.textEnd, section.hints, m_context ? m_glossary : QStringList{})
        : proofRequest(*m_guess, section.textBegin, section.textEnd, section.suspects);
    const auto generation = m_generation;
    m_running.front() = m_guessNext;
    const auto config = effectiveConfiguration();
    m_requestConfigurations.front() = config;
    m_requestConfigurations.front().apiKey.clear();
    m_services.front()->analyze(config, buildGuessRequest(request, m_settings->locale()));
    if (generation == m_generation && m_guessing) { updateStatus(); emit changed(); }
}
void MojibakeAi::applyGuess(const QJsonObject& reply) {
    if (!m_guessing || !m_guess || m_guessNext >= static_cast<int>(m_guessQueue.size())) return;
    const auto section = m_guessQueue[m_guessNext];
    const bool proof = !section.suspects.isEmpty();
    const bool last = proof || section.rounds >= GuessRounds;
    ++m_verifying;
    auto* watcher = new QFutureWatcher<Filled>(this);
    connect(watcher, &QFutureWatcher<Filled>::finished, this, [this, watcher, proof, last, generation = m_generation] {
        watcher->deleteLater();
        if (generation != m_generation || !m_guessing) return;
        --m_verifying;
        const auto filled = watcher->result();
        if (filled.text) {
            m_guess = filled.text; ++m_guessRevision;
            // The text after this part moved.
            if (m_guessChecked >= m_guessQueue[m_guessNext].textEnd) m_guessChecked += filled.grown;
            m_guessQueue[m_guessNext].textEnd += filled.grown;
            for (auto& at : m_guessUnread) if (at > m_guessQueue[m_guessNext].textBegin) at += filled.grown;
            for (auto k = static_cast<size_t>(m_guessNext) + 1; k < m_guessQueue.size(); ++k) { m_guessQueue[k].textBegin += filled.grown; m_guessQueue[k].textEnd += filled.grown; }
            m_guessFilled += filled.byModel; m_guessLocal += filled.byWordModel; m_guessChanged += filled.changed;
        }
        ++m_work;
        if (last || !filled.left) {
            auto& part = m_guessQueue[m_guessNext];
            m_guessChecked = std::max(m_guessChecked, part.textEnd);
            // The model saw the gaps, not what its answers look like together.
            if (!proof && !filled.suspects.isEmpty()) {
                part.hints.clear(); part.suspects = filled.suspects;
                m_guessUnread << part.textBegin;
            } else { m_guessUnread.removeOne(part.textBegin); ++m_guessNext; }
        } else m_guessQueue[m_guessNext].hints = filled.hints;
        updateStatus(); emit changed();
        QMetaObject::invokeMethod(this, [this, generation] {
            if (generation == m_generation) dispatchGuess();
        }, Qt::QueuedConnection);
    });
    watcher->setFuture(QtConcurrent::run([base = m_guess, section, fills = proof ? QHash<int, QStringList>{} : parseGuesses(reply), fixes = parseGuessFixes(reply), last] {
        auto filled = fillGaps(*base, section.textBegin, section.textEnd, fills, fixes, section.hints, last);
        if (last || !filled.left) filled.suspects = MarkCheck::suspects(filled.text ? *filled.text : *base, section.textBegin, section.textEnd + filled.grown);
        // Corrections that leave more to complain about than there was are none.
        if (filled.suspects.size() > section.suspects.size() && !section.suspects.isEmpty()) filled = {};
        return filled;
    }));
    updateStatus(); emit changed();
}
void MojibakeAi::failGuess(const bool outputLimited, const QString& error) {
    auto& section = m_guessQueue[m_guessNext];
    if (outputLimited && !section.suspects.isEmpty()) {
        // Its gaps are done; a reading that got too long is not worth another request.
        m_guessUnread.removeOne(section.textBegin);
        ++m_guessNext;
        QMetaObject::invokeMethod(this, [this, generation = m_generation] {
            if (generation == m_generation) dispatchGuess();
        }, Qt::QueuedConnection);
        return;
    }
    const auto gaps = guessGaps(*m_guess, section.textBegin, section.textEnd);
    // Cut before a gap, or in the middle where there are none to share out.
    auto cut = gaps.size() < 2 ? std::midpoint(section.textBegin, section.textEnd) : gaps[gaps.size() / 2].textBegin;
    while (cut > section.textBegin && lost(*m_guess, cut) && lost(*m_guess, cut - 1)) --cut;
    if (!outputLimited || cut - section.textBegin < 1 || (gaps.size() < 2 && section.textEnd - section.textBegin < GuessCharacters / 4)
        || m_guessSplits >= MaxAutomaticSplits) {
        finishGuess(tr("Deep guess stopped: %1").arg(error));
        return;
    }
    ++m_guessSplits;
    GuessSection rest = section;
    section.rounds = rest.rounds = 0;
    section.textEnd = rest.textBegin = cut;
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
    if (m_guessChanged) m_guessStatus += ' ' + tr("%1 characters guessed earlier were changed.").arg(m_guessChanged);
    if (left || !m_guessUnread.isEmpty() || (m_guess && m_guessChecked < m_guess->text.size())) m_guessStatus += ' ' + tr("Click “AI deep guess” again to continue with the rest.");
    // Nothing was filled: a card with the same text as the refined one would only confuse.
    if (m_guessTotal == left && !m_guessChanged) { m_guess.reset(); ++m_guessRevision; }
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
    if (m_guessChanged) lines << tr("%1 characters that had been guessed before, from one surviving byte or by the AI refinement, were changed because the model found that they read wrongly.").arg(m_guessChanged);
    lines << tr("All other characters are the same as in the text the guess started from.");
    if (m_guess->replacement == Utf8Replacement::MaximalSubpart)
        lines << tr("The number of lost characters is an estimate, so a gap may have been filled with one character more or fewer where the bytes allow it.");
    if (m_guessBase != m_revision) lines << tr("The AI refined text has changed since. Run the deep guess again to start from the new one.");
    if (!m_guessStatus.isEmpty()) lines << m_guessStatus;
    return lines;
}
