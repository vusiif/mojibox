#include "LossyGbkInternal.h"

#include <QHash>
#include <QSet>
#include <algorithm>
#include <iterator>
#include <numeric>
#include <ranges>

namespace mojibake {
using namespace detail;
namespace {
// Word model states, with their scores, after reading s on from live; an unknown mark ends the word before it.
using States = std::vector<std::pair<quint32, double>>;
States readOn(const Tables& t, States live, const QStringView s) {
    States next;
    for (const QChar q : s) {
        next.clear();
        const auto keep = [&](double score, quint32 state) {
            for (auto& [st, sc] : next) if (st == state) { sc = std::max(sc, score); return; }
            next.emplace_back(state, score);
        };
        for (const auto& [state, score] : live) {
            if (q.unicode() == LossyGbkRecovery::UnknownMark) keep(score + endWord(t, state), Root);
            else transitions(t, state, q.unicode(), [&](const double lp, const quint32 n) { keep(score + lp, n); });
        }
        live.swap(next);
    }
    return live;
}
// Word model score of a short text.
double windowScore(const Tables& t, const QStringView s) {
    double best = -1e300;
    for (const auto& [state, score] : readOn(t, {{Root, 0.0}}, s)) best = std::max(best, score + endWord(t, state));
    return best;
}
qsizetype byteOffset(const QString& text, const qsizetype index) {
    qsizetype at = 0;
    for (qsizetype i = 0; i < index; ++i) at += text[i].unicode() < 0x80 ? 1 : 2;
    return at;
}
// The damage around a run of characters without all their bytes: the lossy
// decoding of the reconstruction's bytes a few bytes either side, the decoder
// state where the run starts, and the bytes after it. Other bytes in the
// window are the reconstruction's own, so a fill that reproduces this window
// reproduces the whole damaged text (UTF-8 resynchronises within three bytes).
struct RunWindow {
    std::vector<Token> tokens;
    Cursor start;
    QByteArray suffix;
    qsizetype at = 0;  // byte offset of the run
    bool perByte = false, ok = false;
};
// byteBegin: where textBegin is in r.bytes, if the caller knows.
RunWindow runWindow(const LossyRecovery& r, const qsizetype textBegin, const qsizetype textEnd, const bool any = false, const qsizetype byteBegin = -1) {
    RunWindow w;
    if (textBegin < 0 || textBegin >= textEnd || textEnd > r.text.size() || textEnd > r.evidence.size()) return w;
    for (qsizetype i = textBegin; i < textEnd && !any; ++i)
        if (static_cast<CharEvidence>(r.evidence.at(i)) == CharEvidence::Exact) return w;  // only lossy characters, two bytes each
    w.at = byteBegin >= 0 ? byteBegin : byteOffset(r.text, textBegin);
    const qsizetype atEnd = w.at + byteOffset(r.text.mid(textBegin, textEnd - textBegin), textEnd - textBegin);
    if (atEnd > r.bytes.size()) return w;
    constexpr qsizetype Margin = 6;
    const qsizetype from = std::max<qsizetype>(0, w.at - Margin), to = std::min(r.bytes.size(), atEnd + Margin);
    std::vector<qsizetype> offsets;
    if (!tokenize(LossyGbkRecovery::lossyUtf8(r.bytes.mid(from, to - from), r.replacement), w.tokens, offsets)) return w;
    w.perByte = r.replacement == Utf8Replacement::PerByte;
    const int end = static_cast<int>(w.tokens.size());
    for (qsizetype k = from; k < w.at; ++k)
        if (!feed(w.start, static_cast<quint8>(r.bytes[k]), w.tokens.data(), end, w.perByte)) return w;
    w.suffix = r.bytes.mid(atEnd, to - atEnd);
    w.ok = true;
    return w;
}
// Whether the bytes fed into c, then the window's suffix, reproduce the window exactly.
bool finish(const RunWindow& w, Cursor c) {
    const int end = static_cast<int>(w.tokens.size());
    for (const char b : w.suffix) if (!feed(c, static_cast<quint8>(b), w.tokens.data(), end, w.perByte)) return false;
    if (c.pending.length) {  // the window ends as a text does: pending bytes become replacement characters
        const int replaced = w.perByte ? c.pending.length : 1;
        for (int k = 0; k < replaced; ++k) if (c.token + k >= end || w.tokens[c.token + k].length != 0) return false;
        c.token += replaced;
    }
    return c.token == end;
}
QString alternativesAt(const LossyRecovery& r, const qsizetype index, const qsizetype at, const int limit) {
    if (limit <= 0 || index >= r.text.size() || static_cast<CharEvidence>(r.evidence.at(index)) != CharEvidence::Partial || at + 2 > r.bytes.size()) return {};
    const auto& t = tables();
    const auto w = runWindow(r, index, index + 1, false, at);
    if (!w.ok) return {};
    const int end = static_cast<int>(w.tokens.size());
    const qsizetype contextFrom = std::max<qsizetype>(0, index - 4), contextTo = std::min(r.text.size(), index + 5);
    QString context = r.text.mid(contextFrom, contextTo - contextFrom);
    const auto lead = static_cast<quint8>(r.bytes[at]), trail = static_cast<quint8>(r.bytes[at + 1]);
    std::vector<std::pair<double, char16_t>> ranked;
    // The surviving byte is the lead or the trail; try every character sharing either and let the damage decide.
    for (const auto* list : {&t.byLead[lead], &t.byTrail[trail]})
        for (const auto& c : *list) {
            Cursor cursor = w.start;
            if (!feed(cursor, c.bytes[0], w.tokens.data(), end, w.perByte) || !feed(cursor, c.bytes[1], w.tokens.data(), end, w.perByte) || !finish(w, cursor)) continue;
            // The unknown mark is a GBK character too, but as an option it would read as a lost character.
            if (c.ch == LossyGbkRecovery::UnknownMark || std::ranges::any_of(ranked, [&](const auto& p) { return p.second == c.ch; })) continue;
            context[index - contextFrom] = QChar(c.ch);
            ranked.emplace_back(windowScore(t, context), c.ch);
        }
    std::ranges::sort(ranked, std::greater());
    // The search chose its character with the whole span as context; it leads.
    QString out = r.text[index];
    for (const auto ch : ranked | std::views::values) { if (out.size() >= limit) break; if (ch != r.text[index].unicode()) out += QChar(ch); }
    return out;
}
}
QString LossyGbkRecovery::alternatives(const LossyRecovery& r, const qsizetype index, const int limit) {
    return index < 0 || index >= r.text.size() ? QString() : alternativesAt(r, index, byteOffset(r.text, index), limit);
}
QString LossyGbkRecovery::markup(const LossyRecovery& r, const qsizetype textBegin, const qsizetype textEnd, const int options) {
    QString out;
    qsizetype at = options > 0 ? byteOffset(r.text, textBegin) : 0;
    for (qsizetype i = textBegin; i < textEnd && i < r.text.size(); ++i) {
        if (const auto e = static_cast<CharEvidence>(r.evidence.at(i)); e == CharEvidence::Partial) {
            QString choices = options > 0 ? alternativesAt(r, i, at, options) : QString();
            if (choices.isEmpty()) choices = r.text[i];
            out += QChar(0x3014);
            for (qsizetype k = 0; k < choices.size(); ++k) { if (k) out += u'|'; out += choices[k]; }
            out += QChar(0x3015);
        } else out += r.text[i];
        at += r.text[i].unicode() < 0x80 ? 1 : 2;
    }
    return out;
}
QStringList LossyGbkRecovery::glossary(const LossyRecovery& r, const int maxCharacters) {
    // Units are one Han character or one ASCII word or number. Terms are runs of
    // up to MaxUnits units in which every byte survived.
    constexpr int MaxUnits = 6, Shortlist = 200;
    QHash<QString, int> counts;
    QStringList units;
    bool asciiOpen = false;
    const auto flush = [&] {
        for (qsizetype i = 0; i < units.size(); ++i) {
            QString term;
            for (qsizetype n = 0; n < MaxUnits && i + n < units.size(); ++n) {
                term += units[i + n];
                if (term.size() >= 2) ++counts[term];  // a lone Han character or letter says nothing
            }
        }
        units.clear(); asciiOpen = false;
    };
    for (qsizetype i = 0; i < r.text.size() && i < r.evidence.size(); ++i) {
        const QChar c = r.text[i];
        const bool exact = static_cast<CharEvidence>(r.evidence.at(i)) == CharEvidence::Exact;
        if (const bool ascii = c.unicode() < 0x80 && c.isLetterOrNumber(); exact && ascii) {
            if (asciiOpen) units.last() += c; else units.append(QString(c));
            asciiOpen = true;
        } else if (exact && c.script() == QChar::Script_Han) { units.append(QString(c)); asciiOpen = false; }
        else flush();
    }
    flush();
    struct Term { QString text; int count; };
    std::vector<Term> terms;
    // Two Han characters recur by chance across word boundaries (的财, 值实): ask for a third sighting.
    const auto enough = [](const QString& term, const int count) {
        const bool pair = term.size() == 2 && std::ranges::any_of(term, [](const QChar c) { return c.unicode() >= 0x80; });
        return count >= (pair ? 3 : 2);
    };
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) if (enough(it.key(), it.value())) terms.push_back({it.key(), it.value()});
    const auto weight = [](const Term& t) { return static_cast<qsizetype>(t.count) * t.text.size(); };
    const auto byWeight = [&](const Term& a, const Term& b) { return weight(a) != weight(b) ? weight(a) > weight(b) : a.text < b.text; };
    std::ranges::sort(terms, byWeight);
    if (terms.size() > Shortlist) terms.resize(Shortlist);
    // A term that only ever occurs inside a longer one adds nothing.
    std::ranges::stable_sort(terms, [](const Term& a, const Term& b) { return a.text.size() > b.text.size(); });
    std::vector<Term> kept;
    for (const auto& t : terms)
        if (std::ranges::none_of(kept, [&](const Term& k) { return k.count >= t.count && k.text.contains(t.text); })) kept.push_back(t);
    std::ranges::sort(kept, byWeight);
    QStringList out;
    qsizetype used = 0;
    for (const auto& t : kept) {
        if (used + t.text.size() > maxCharacters) continue;
        out.append(t.text); used += t.text.size() + 1;
    }
    return out;
}
QList<LossySpan> LossyGbkRecovery::independentSpans(const LossyRecovery& r, const int maxUnitCharacters) {
    if (r.bytes.isEmpty() || lossyUtf8(r.bytes, r.replacement) != r.source) return r.spans;
    const auto units = repairUnits(r, 0, r.text.size(), maxUnitCharacters);
    struct Boundary { qsizetype text = 0, byte = 0, source = -1; };
    QList<Boundary> boundaries{{0, 0, 0}};
    for (const auto& unit : units) {
        if (boundaries.last().text != unit.textBegin) boundaries.append({unit.textBegin});
        boundaries.append({unit.textEnd});
    }
    if (boundaries.last().text != r.text.size()) boundaries.append({r.text.size()});
    qsizetype atText = 0, atByte = 0;
    for (auto& boundary : boundaries) {
        while (atText < boundary.text) atByte += r.text[atText++].unicode() < 0x80 ? 1 : 2;
        boundary.byte = atByte;
    }
    if (atByte != r.bytes.size()) return r.spans;
    // Same decoder boundaries as lossyUtf8(), in linear time. Per-byte invalid
    // prefixes may be split between replacement bytes; maximal-subpart
    // prefixes and valid UTF-8 codepoints must stay together.
    const auto* bytes = reinterpret_cast<const quint8*>(r.bytes.data());
    qsizetype sourceAt = 0, next = 1;
    for (qsizetype i = 0; i < r.bytes.size();) {
        int width = 1, characters = 1;
        bool individualReplacements = false;
        if (bytes[i] >= 0x80) {
            const int need = trailCount(bytes[i]);
            if (need >= 0) {
                while (width <= need && i + width < r.bytes.size() && continues(bytes + i, width, bytes[i + width])) ++width;
                if (width == need + 1) characters = need == 3 ? 2 : 1;
                else {
                    individualReplacements = r.replacement == Utf8Replacement::PerByte;
                    characters = individualReplacements ? width : 1;
                }
            } else individualReplacements = true;
        }
        while (next < boundaries.size() && boundaries[next].byte <= i + width) {
            auto& boundary = boundaries[next++];
            if (boundary.byte == i + width) boundary.source = sourceAt + characters;
            else if (individualReplacements) boundary.source = sourceAt + boundary.byte - i;
        }
        sourceAt += characters; i += width;
    }
    if (sourceAt != r.source.size() || boundaries.last().source != sourceAt) return r.spans;
    QList<LossySpan> result;
    Boundary previous = boundaries.first();
    for (const auto& boundary : boundaries) {
        if (boundary.source < 0 || boundary.text == previous.text) continue;
        result.append({previous.source, boundary.source, previous.text, boundary.text});
        previous = boundary;
    }
    return result;
}
QList<RepairUnit> LossyGbkRecovery::repairUnits(const LossyRecovery& r, const qsizetype textBegin, qsizetype textEnd, const int maxCharacters) {
    QList<RepairUnit> units;
    textEnd = std::min({textEnd, r.text.size(), r.evidence.size()});
    const auto exact = [&r](const qsizetype i) { return static_cast<CharEvidence>(r.evidence.at(i)) == CharEvidence::Exact; };
    for (qsizetype i = std::max<qsizetype>(0, textBegin); i < textEnd;) {
        if (exact(i)) { ++i; continue; }
        RepairUnit unit{.textBegin = i};
        int unknown = 0;
        for (; i < textEnd && i - unit.textBegin < std::max(1, maxCharacters) && !exact(i); ++i)
            unknown += static_cast<CharEvidence>(r.evidence.at(i)) == CharEvidence::Unknown;
        unit.textEnd = i;
        // One U+FFFD per maximal subpart hides one to three bytes: the local count of
        // lost characters may be off by about one in two. Per-byte damage is exact.
        const int length = static_cast<int>(unit.textEnd - unit.textBegin);
        const int slack = r.replacement == Utf8Replacement::PerByte ? 0 : (unknown + 1) / 2;
        unit.minLength = std::max(1, length - slack);
        unit.maxLength = length + slack;
        units.append(unit);
    }
    return units;
}
QString LossyGbkRecovery::unitMarkup(const LossyRecovery& r, const qsizetype textBegin, const qsizetype textEnd,
                                     const QList<RepairUnit>& units, const int options) {
    QString out;
    qsizetype at = textBegin;
    for (qsizetype k = 0; k < units.size(); ++k) {
        const auto& unit = units[k];
        out += markup(r, at, unit.textBegin);
        out += QChar(0x27e6) + QString::number(k + 1) + u':' + markup(r, unit.textBegin, unit.textEnd, options) + QChar(0x27e7);
        at = unit.textEnd;
    }
    return out + markup(r, at, textEnd);
}
QString LossyGbkRecovery::unitGuide(const LossyRecovery& r, const qsizetype textBegin, const qsizetype textEnd,
                                    const QList<RepairUnit>& units, const QHash<int, QString>& fills, int* rejected) {
    QString out;
    qsizetype at = textBegin;
    for (qsizetype k = 0; k < units.size(); ++k) {
        const auto& unit = units[k];
        out += markup(r, at, unit.textBegin);
        const auto fill = fills.value(static_cast<int>(k + 1));
        const bool fits = !fill.isEmpty() && fill.size() >= unit.minLength && fill.size() <= unit.maxLength
                       && !fill.contains(QChar(0x27e6)) && !fill.contains(QChar(0x27e7)) && !fill.contains(u'\n');
        if (fits) out += fill;
        else {
            if (!fill.isEmpty() && rejected) ++*rejected;
            out += markup(r, unit.textBegin, unit.textEnd);
        }
        at = unit.textEnd;
    }
    return out + markup(r, at, textEnd);
}
namespace {
// Characters tried where no byte survived: the likeliest word starts and punctuation.
const std::vector<Choice>& lostPool() {
    static const std::vector<Choice> pool = [] {
        const auto& t = tables();
        std::vector<Choice> out;
        constexpr size_t Starts = 800;
        if (t.model)
            for (quint32 c = 0; c < t.childCount[0] && out.size() < Starts; ++c)
                if (const char16_t ch = t.nodeChar[t.byMass[t.firstChild[0] + c]]; t.bytesOf[ch] && ch != LossyGbkRecovery::UnknownMark)
                    out.push_back(pair(t.bytesOf[ch], ch));
        for (const char16_t ch : u"，。、！？：；“”‘’（）《》—…")
            if (ch && t.bytesOf[ch]) out.push_back(pair(t.bytesOf[ch], ch));
        return out;
    }();
    return pool;
}
// Whether the window is reproduced with fill, of characters with two bytes, in place of the run.
bool reproduces(const RunWindow& w, const QString& fill) {
    if (!w.ok) return false;
    const auto& t = tables();
    const int end = static_cast<int>(w.tokens.size());
    Cursor c = w.start;
    for (const QChar q : fill) {
        const auto bytes = t.bytesOf[q.unicode()];
        if (!bytes || !feed(c, static_cast<quint8>(bytes >> 8), w.tokens.data(), end, w.perByte)
            || !feed(c, static_cast<quint8>(bytes), w.tokens.data(), end, w.perByte)) return false;
    }
    return finish(w, c);
}
}
bool LossyGbkRecovery::fits(const LossyRecovery& r, const qsizetype textBegin, const qsizetype textEnd, const QString& fill) {
    return fill.size() == textEnd - textBegin && reproduces(runWindow(r, textBegin, textEnd), fill);
}
bool LossyGbkRecovery::replaceSpan(LossyRecovery& r, const qsizetype textBegin, const qsizetype textEnd, const QString& fill, const char evidence) {
    if (fill.isEmpty()) return false;
    const auto w = runWindow(r, textBegin, textEnd, true);
    if (!reproduces(w, fill)) return false;
    const auto& t = tables();
    QByteArray bytes;
    for (const QChar c : fill) { const auto b = t.bytesOf[c.unicode()]; bytes += static_cast<char>(b >> 8); bytes += static_cast<char>(b & 0xff); }
    r.bytes.replace(w.at, byteOffset(r.text.mid(textBegin, textEnd - textBegin), textEnd - textBegin), bytes);
    r.text.replace(textBegin, textEnd - textBegin, fill);
    r.evidence.replace(textBegin, textEnd - textBegin, QByteArray(fill.size(), evidence));
    r.guessed.clear();
    const auto grown = fill.size() - (textEnd - textBegin);
    for (auto& span : r.spans) {
        if (span.textBegin >= textEnd) span.textBegin += grown;
        if (span.textEnd >= textEnd) span.textEnd += grown;
    }
    return true;
}
bool LossyGbkRecovery::replaceRun(LossyRecovery& r, const qsizetype textBegin, const QString& fill, const char evidence) {
    if (!fits(r, textBegin, textBegin + fill.size(), fill)) return false;
    const auto& t = tables();
    auto at = byteOffset(r.text, textBegin);
    for (qsizetype i = 0; i < fill.size(); ++i) {
        const auto bytes = t.bytesOf[fill[i].unicode()];
        r.text[textBegin + i] = fill[i];
        r.evidence[textBegin + i] = evidence;
        r.bytes[at++] = static_cast<char>(bytes >> 8);
        r.bytes[at++] = static_cast<char>(bytes & 0xff);
    }
    return true;
}
QList<SpanCandidate> LossyGbkRecovery::candidates(const LossyRecovery& r, const qsizetype textBegin, const qsizetype textEnd, const int limit, const int beam,
                                                  const QStringList& preferred) {
    const auto w = runWindow(r, textBegin, textEnd);
    if (!w.ok || limit <= 0 || beam <= 0) return {};
    const auto& t = tables();
    const int end = static_cast<int>(w.tokens.size());
    // text: which of the texts written so far; readings of one text can differ in the word they are in.
    struct Hyp { double score; quint32 lm; Cursor cursor; int text; };
    struct Text { int parent; char16_t ch; };
    struct Next { double score; quint32 lm; int from, option; };
    struct Option { char16_t ch; Cursor to; double bonus; };
    // Readings at the same position can go on with the same characters: check those only once.
    struct OptionSet { quint32 key = 0; int token = 0; int begin = 0, end = 0; };
    std::vector<Hyp> live, chosen;
    std::vector<Next> next;
    std::vector<Text> texts{{-1, 0}};
    std::vector<Option> options;
    std::vector<OptionSet> sets;
    // A few characters of context on either side score the run's words; they need not start a word.
    constexpr qsizetype Context = 6;
    const qsizetype left = std::max<qsizetype>(0, textBegin - Context);
    for (const auto& [state, score] : readOn(t, {{Root, 0.0}}, QStringView(r.text).mid(left, textBegin - left)))
        live.push_back({.score = score, .lm = state, .cursor = w.start, .text = 0});
    for (qsizetype i = textBegin; i < textEnd; ++i) {
        next.clear(); options.clear(); sets.clear();
        const bool last = i + 1 == textEnd;
        const auto at = w.at + 2 * (i - textBegin);
        QString wanted;
        for (const auto& p : preferred) if (p.size() == textEnd - textBegin && !wanted.contains(p[i - textBegin])) wanted += p[i - textBegin];
        const auto add = [&](const Cursor& from, const Choice& c) {
            if (c.ch == LossyGbkRecovery::UnknownMark) return;
            Cursor cursor = from;
            if (!feed(cursor, c.bytes[0], w.tokens.data(), end, w.perByte) || !feed(cursor, c.bytes[1], w.tokens.data(), end, w.perByte)
                || !viable(cursor, w.tokens.data(), end, w.perByte) || (last && !finish(w, cursor))) return;
            // Worth more than any word model preference; earlier texts lead.
            const auto rank = wanted.indexOf(QChar(c.ch));
            options.push_back({.ch = c.ch, .to = cursor, .bonus = rank < 0 ? 0.0 : 25.0 - static_cast<double>(rank)});
        };
        const bool partial = static_cast<CharEvidence>(r.evidence.at(i)) == CharEvidence::Partial;
        const auto optionsAt = [&](const Cursor& from) {
            const auto key = from.pending.key();
            for (const auto& s : sets) if (s.key == key && s.token == from.token) return s;
            OptionSet s{.key = key, .token = from.token, .begin = static_cast<int>(options.size())};
            for (const QChar q : wanted) if (const auto bytes = t.bytesOf[q.unicode()]) add(from, pair(bytes, q.unicode()));
            if (partial) {
                // One byte survived, as the lead or the trail: the reconstruction holds it either way.
                for (const auto& c : t.byLead[static_cast<quint8>(r.bytes[at])]) add(from, c);
                for (const auto& c : t.byTrail[static_cast<quint8>(r.bytes[at + 1])]) add(from, c);
            } else for (const auto& c : lostPool()) add(from, c);
            s.end = static_cast<int>(options.size());
            sets.push_back(s);
            return s;
        };
        for (int from = 0; from < static_cast<int>(live.size()); ++from) {
            const auto& h = live[from];
            const auto take = [&](const int option) {
                const auto& o = options[option];
                transitions(t, h.lm, o.ch, [&](const double lp, const quint32 state) { next.push_back({.score = h.score + lp + o.bonus, .lm = state, .from = from, .option = option}); });
            };
            const auto set = optionsAt(h.cursor);
            for (int k = set.begin; k < set.end; ++k) take(k);
            if (partial || h.lm == Root) continue;
            constexpr int Continue = 64;
            const auto first = t.byMass.begin() + t.firstChild[h.lm];
            for (auto it = first, stop = first + std::min<int>(Continue, t.childCount[h.lm]); it != stop; ++it)
                if (const char16_t ch = t.nodeChar[*it]; t.bytesOf[ch])
                    if (const auto known = options.size(); add(h.cursor, pair(t.bytesOf[ch], ch)), options.size() > known) take(static_cast<int>(known));
        }
        // Only the best few are needed in order; the earlier one leads on a tie.
        std::vector<int> order(next.size());
        std::iota(order.begin(), order.end(), 0);
        const auto worse = [&](const int a, const int b) { return next[a].score != next[b].score ? next[a].score < next[b].score : a > b; };
        std::ranges::make_heap(order, worse);
        chosen.clear();
        QHash<std::pair<int, char16_t>, int> textOf;
        QSet<std::pair<int, quint32>> seen;
        while (!order.empty() && chosen.size() < static_cast<size_t>(beam)) {
            std::ranges::pop_heap(order, worse);
            const auto& n = next[order.back()];
            order.pop_back();
            const auto& o = options[n.option];
            const std::pair written{live[n.from].text, o.ch};
            auto text = textOf.constFind(written);
            if (text == textOf.cend()) { text = textOf.insert(written, static_cast<int>(texts.size())); texts.push_back({written.first, o.ch}); }
            if (const std::pair state{*text, n.lm}; !seen.contains(state)) {
                seen.insert(state);
                chosen.push_back({.score = n.score, .lm = n.lm, .cursor = o.to, .text = *text});
            }
        }
        live.swap(chosen);
        if (live.empty()) return {};
    }
    const auto textAt = [&](int k) {
        QString out(textEnd - textBegin, Qt::Uninitialized);
        for (auto i = out.size(); i-- > 0; k = texts[k].parent) out[i] = QChar(texts[k].ch);
        return out;
    };
    const qsizetype right = std::min(r.text.size(), textEnd + Context);
    QHash<QString, double> best;
    for (const auto& h : live) {
        const auto text = textAt(h.text);
        double s = -1e300;
        for (const auto& [state, score] : readOn(t, {{h.lm, h.score}}, QStringView(r.text).mid(textEnd, right - textEnd)))
            s = std::max(s, score + endWord(t, state));
        if (const auto it = best.constFind(text); it == best.cend() || *it < s) best.insert(text, s);
    }
    QList<SpanCandidate> out;
    for (auto it = best.cbegin(); it != best.cend(); ++it) out.append({.text = it.key(), .score = it.value()});
    std::ranges::sort(out, [](const SpanCandidate& a, const SpanCandidate& b) { return a.score != b.score ? a.score > b.score : a.text < b.text; });
    if (out.size() > limit) out.resize(limit);
    return out;
}
namespace {
QString blankSlice(const LossyRecovery& r, const qsizetype sliceBegin, const qsizetype sliceEnd) {
    QString out(sliceEnd - sliceBegin, QChar(LossyGbkRecovery::UnknownMark));
    for (qsizetype k = 0; k < out.size(); ++k) {
        const QChar c = r.text[sliceBegin + k];
        if (c == u'\n' || c == u'\r' || static_cast<CharEvidence>(r.evidence.at(sliceBegin + k)) == CharEvidence::Exact) out[k] = c;
    }
    return out;
}
QString alignSlice(const LossyRecovery& r, const qsizetype sliceBegin, const qsizetype sliceEnd, const qsizetype startByte, const QStringView hyp, const int depth = 0) {
    const qsizetype n = sliceEnd - sliceBegin, m = hyp.size();
    if (n <= 0) return {};
    if (m <= 0) return blankSlice(r, sliceBegin, sliceEnd);
    // Bound DP table memory (~2 MB max for backpointers). When a whole-document fallback
    // exceeds MaxCells, divide recursively around a central Exact anchor so alignment never degrades.
    constexpr qsizetype MaxCells = 2'000'000;
    if ((n + 1) * (m + 1) > MaxCells) {
        if (n <= 1 || m <= 1 || depth >= 16) return blankSlice(r, sliceBegin, sliceEnd);
        const qsizetype midLo = sliceBegin + n / 4, midHi = sliceBegin + (3 * n) / 4;
        qsizetype bestBeg = -1, bestLen = 0, bestHypPos = -1;
        qsizetype runBeg = -1;
        auto considerRun = [&](const qsizetype beg, const qsizetype end) {
            const qsizetype len = end - beg;
            if (len < 4 || len < bestLen) return;
            const QStringView needle = QStringView(r.text).mid(beg, len);
            const qsizetype expected = (m * (beg - sliceBegin)) / std::max<qsizetype>(1, n);
            qsizetype closest = -1, closestDist = std::numeric_limits<qsizetype>::max();
            for (qsizetype pos = hyp.indexOf(needle, 0); pos >= 0; pos = hyp.indexOf(needle, pos + 1)) {
                const qsizetype dist = std::abs(pos - expected);
                if (dist < closestDist) { closestDist = dist; closest = pos; }
            }
            if (closest >= 0 && closestDist <= std::max<qsizetype>(m / 3, 64)) {
                bestBeg = beg; bestLen = len; bestHypPos = closest;
            }
        };
        for (qsizetype i = midLo; i < midHi; ++i) {
            if (static_cast<CharEvidence>(r.evidence.at(i)) == CharEvidence::Exact && r.text[i] != u'\n' && r.text[i] != u'\r') {
                if (runBeg < 0) runBeg = i;
            } else if (runBeg >= 0) {
                considerRun(runBeg, i);
                runBeg = -1;
            }
        }
        if (runBeg >= 0) considerRun(runBeg, midHi);
        if (bestBeg >= 0 && bestLen >= 4) {
            const qsizetype anchorEnd = bestBeg + bestLen;
            const qsizetype rightByte = startByte + byteOffset(r.text.mid(sliceBegin, anchorEnd - sliceBegin), anchorEnd - sliceBegin);
            return alignSlice(r, sliceBegin, bestBeg, startByte, hyp.left(bestHypPos), depth + 1)
                 + r.text.mid(bestBeg, bestLen)
                 + alignSlice(r, anchorEnd, sliceEnd, rightByte, hyp.mid(bestHypPos + bestLen), depth + 1);
        }
        const qsizetype splitLoc = sliceBegin + n / 2;
        const qsizetype splitHyp = m / 2;
        const qsizetype rightByte = startByte + byteOffset(r.text.mid(sliceBegin, splitLoc - sliceBegin), splitLoc - sliceBegin);
        return alignSlice(r, sliceBegin, splitLoc, startByte, hyp.left(splitHyp), depth + 1)
             + alignSlice(r, splitLoc, sliceEnd, rightByte, hyp.mid(splitHyp), depth + 1);
    }

    const auto& t = tables();
    std::vector<quint8> kinds(static_cast<size_t>(n), 0); // 0=exact, 1=partial, 2=unknown
    std::vector<quint8> leads(static_cast<size_t>(n), 0), trails(static_cast<size_t>(n), 0);
    qsizetype at = startByte;
    for (qsizetype k = 0; k < n; ++k) {
        const auto pos = sliceBegin + k;
        const auto e = static_cast<CharEvidence>(r.evidence.at(pos));
        const qsizetype width = r.text[pos].unicode() < 0x80 ? 1 : 2;
        if (e == CharEvidence::Unknown || r.text[pos] == QChar(LossyGbkRecovery::UnknownMark)) {
            kinds[static_cast<size_t>(k)] = 2;
        } else if (e == CharEvidence::Partial && width == 2 && at + 2 <= r.bytes.size()) {
            kinds[static_cast<size_t>(k)] = 1;
            leads[static_cast<size_t>(k)] = static_cast<quint8>(r.bytes[at]);
            trails[static_cast<size_t>(k)] = static_cast<quint8>(r.bytes[at + 1]);
        } else {
            kinds[static_cast<size_t>(k)] = 0;
        }
        at += width;
    }

    const size_t cols = static_cast<size_t>(m + 1);
    constexpr float NegInf = -1e9f;
    constexpr float GapOpen = 0.6f;
    constexpr float SkipHyp = 1.2f;
    // 3-state Gotoh affine-gap DP: M (0=diag), U (1=skip local -> □), L (2=skip hyp).
    // Packing predecessor state per cell into 1 byte: bits 0..1 = M prev, 2..3 = U prev, 4..5 = L prev.
    std::vector<float> prevM(cols, NegInf), prevU(cols, NegInf), prevL(cols, NegInf);
    std::vector<float> currM(cols, NegInf), currU(cols, NegInf), currL(cols, NegInf);
    std::vector<quint8> back(static_cast<size_t>(n + 1) * cols, 0);
    prevM[0] = 0.0f;
    for (qsizetype j = 1; j <= m; ++j) {
        const size_t jj = static_cast<size_t>(j);
        const float fromM = prevM[jj - 1] - GapOpen - SkipHyp;
        const float fromL = prevL[jj - 1] - SkipHyp;
        if (fromM >= fromL) { prevL[jj] = fromM; back[jj] = 0u << 4; }
        else { prevL[jj] = fromL; back[jj] = 2u << 4; }
    }
    for (qsizetype i = 1; i <= n; ++i) {
        const size_t k = static_cast<size_t>(i - 1);
        const quint8 kd = kinds[k];
        const char16_t lc = r.text[sliceBegin + i - 1].unicode();
        const quint8 ld = leads[k], tr = trails[k];
        const float skipLoc = kd == 0 ? 3.0f : (kd == 1 ? 1.5f : 0.6f);
        const size_t rowOff = static_cast<size_t>(i) * cols;
        currM[0] = NegInf;
        currL[0] = NegInf;
        {
            const float fromM = prevM[0] - GapOpen - skipLoc;
            const float fromU = prevU[0] - skipLoc;
            if (fromM >= fromU) { currU[0] = fromM; back[rowOff] = 0u << 2; }
            else { currU[0] = fromU; back[rowOff] = 1u << 2; }
        }
        for (qsizetype j = 1; j <= m; ++j) {
            const size_t jj = static_cast<size_t>(j);
            const char16_t hc = hyp[j - 1].unicode();
            const bool locBreak = lc == u'\n' || lc == u'\r';
            const bool hypBreak = hc == u'\n' || hc == u'\r';
            float diag = 0.4f;
            // Line breaks are unambiguous physical boundaries: never pair one with a normal character.
            if (locBreak || hypBreak) {
                diag = lc == hc ? 6.0f : -1e6f;
            } else if (kd == 0) {
                diag = hc == lc ? 6.0f : -3.0f;
            } else if (kd == 1) {
                if (hc == lc) diag = 3.5f;
                else {
                    const quint16 gb = t.bytesOf[hc];
                    diag = (gb != 0 && ((gb >> 8) == ld || (gb & 0xff) == tr)) ? 3.2f : -1.8f;
                }
            }
            // M(i, j): from (i-1, j-1)
            float bestM = prevM[jj - 1]; quint8 pm = 0;
            if (prevU[jj - 1] > bestM) { bestM = prevU[jj - 1]; pm = 1; }
            if (prevL[jj - 1] > bestM) { bestM = prevL[jj - 1]; pm = 2; }
            currM[jj] = bestM + diag;

            // U(i, j): skip local char from (i-1, j)
            float bestU = prevU[jj] - skipLoc; quint8 pu = 1;
            if (const float fromM = prevM[jj] - GapOpen - skipLoc; fromM > bestU) { bestU = fromM; pu = 0; }
            if (const float fromL = prevL[jj] - GapOpen - skipLoc; fromL > bestU) { bestU = fromL; pu = 2; }
            currU[jj] = bestU;

            // L(i, j): skip hyp char from (i, j-1)
            float bestL = currL[jj - 1] - SkipHyp; quint8 pl = 2;
            if (const float fromM = currM[jj - 1] - GapOpen - SkipHyp; fromM > bestL) { bestL = fromM; pl = 0; }
            if (const float fromU = currU[jj - 1] - GapOpen - SkipHyp; fromU > bestL) { bestL = fromU; pl = 1; }
            currL[jj] = bestL;

            back[rowOff + jj] = static_cast<quint8>(pm | (pu << 2) | (pl << 4));
        }
        prevM.swap(currM);
        prevU.swap(currU);
        prevL.swap(currL);
    }

    QString aligned(n, QChar(LossyGbkRecovery::UnknownMark));
    qsizetype i = n, j = m;
    quint8 state = 0;
    float bestEnd = prevM[static_cast<size_t>(m)];
    if (prevU[static_cast<size_t>(m)] > bestEnd) { bestEnd = prevU[static_cast<size_t>(m)]; state = 1; }
    if (prevL[static_cast<size_t>(m)] > bestEnd) { state = 2; }
    while (i > 0 || j > 0) {
        const quint8 packed = back[static_cast<size_t>(i) * cols + static_cast<size_t>(j)];
        if (i > 0 && j > 0 && state == 0) {
            const QChar lc = r.text[sliceBegin + i - 1], hc = hyp[j - 1];
            if (lc == u'\n' || lc == u'\r') aligned[i - 1] = lc;
            else aligned[i - 1] = (hc == u'\n' || hc == u'\r') ? QChar(LossyGbkRecovery::UnknownMark) : hc;
            state = packed & 3u;
            --i; --j;
        } else if (i > 0 && (j == 0 || state == 1)) {
            const QChar lc = r.text[sliceBegin + i - 1];
            aligned[i - 1] = (kinds[static_cast<size_t>(i - 1)] == 0 || lc == u'\n' || lc == u'\r') ? lc : QChar(LossyGbkRecovery::UnknownMark);
            state = (packed >> 2) & 3u;
            --i;
        } else {
            state = (packed >> 4) & 3u;
            --j;
        }
    }
    return aligned;
}
struct ParaSig {
    int len = 0;
    std::vector<char16_t> chars;
    std::vector<quint32> bigrams;
};
template <typename T>
int sortedOverlap(const std::vector<T>& a, const std::vector<T>& b) {
    int hits = 0;
    for (size_t i = 0, j = 0; i < a.size() && j < b.size();) {
        if (a[i] == b[j]) { ++hits; ++i; ++j; }
        else if (a[i] < b[j]) ++i;
        else ++j;
    }
    return hits;
}
template <typename T>
std::vector<T> mergeSorted(const std::vector<T>& a, const std::vector<T>& b) {
    std::vector<T> out;
    out.reserve(a.size() + b.size());
    std::merge(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out));
    return out;
}
float paraMatchScore(const ParaSig& loc, const ParaSig& hyp) {
    const int uni = sortedOverlap(loc.chars, hyp.chars);
    const int bi = sortedOverlap(loc.bigrams, hyp.bigrams);
    const int miss = static_cast<int>(loc.chars.size()) - uni;
    return 2.0f * static_cast<float>(uni) + 4.0f * static_cast<float>(bi)
         - 0.5f * static_cast<float>(miss) - 0.12f * static_cast<float>(std::abs(loc.len - hyp.len));
}
}
QString LossyGbkRecovery::paragraphGuide(const LossyRecovery& r, const qsizetype textBegin, const qsizetype textEnd, const QString& line) {
    constexpr QChar Indent(0x3000);
    auto body = line.trimmed();
    const auto lead = std::min(QStringView(line).left(line.indexOf(body)).count(Indent), textEnd - textBegin);
    body.replace(Indent, QChar(UnknownMark));  // inside a line it means "cannot read this", as in guided()
    // GBK writes an ideographic space as A1 A1, which UTF-8 never keeps: a
    // paragraph indented in the original starts with characters that lost both bytes.
    for (qsizetype i = textBegin; i < textBegin + lead; ++i)
        if (r.text[i] != Indent && static_cast<CharEvidence>(r.evidence.at(i)) != CharEvidence::Unknown) return body;
    return QString(lead, Indent) + body;
}
QString LossyGbkRecovery::alignGuide(const LossyRecovery& r, qsizetype textBegin, qsizetype textEnd, const QString& guide) {
    textBegin = std::clamp<qsizetype>(textBegin, 0, r.text.size());
    textEnd = std::clamp<qsizetype>(textEnd, textBegin, r.text.size());
    if (textBegin >= textEnd || guide.isEmpty() || r.evidence.size() != r.text.size()) return guide;
    const qsizetype baseByte = byteOffset(r.text, textBegin);

    // Split along '\n' paragraphs (independent GBK + UTF-8 boundaries) when non-empty paragraph counts agree.
    struct Para { qsizetype begin, bodyEnd, end, byteBegin; bool nonEmpty; };
    QList<Para> locParas;
    qsizetype atByte = baseByte, pStart = textBegin, pByte = baseByte;
    auto pushPara = [&](const qsizetype pEnd) {
        const qsizetype bodyEnd = (pEnd > pStart && r.text[pEnd - 1] == u'\r') ? pEnd - 1 : pEnd;
        const bool nonEmpty = !QStringView(r.text).mid(pStart, bodyEnd - pStart).trimmed().isEmpty();
        locParas.append({pStart, bodyEnd, pEnd, pByte, nonEmpty});
    };
    for (qsizetype i = textBegin; i < textEnd; ++i) {
        const QChar c = r.text[i];
        const qsizetype w = c.unicode() < 0x80 ? 1 : 2;
        if (c == u'\n') {
            pushPara(i);
            atByte += w; pStart = i + 1; pByte = atByte;
        } else {
            atByte += w;
        }
    }
    pushPara(textEnd);

    QStringList hypNonEmpty;
    for (const auto& line : guide.split(u'\n')) {
        auto clean = line;
        clean.remove(u'\r');
        if (!clean.trimmed().isEmpty()) hypNonEmpty.append(clean);
    }
    const qsizetype locNonEmpty = std::ranges::count_if(locParas, [](const Para& p) { return p.nonEmpty; });
    if (locParas.size() > 1 && locNonEmpty > 0 && locNonEmpty == hypNonEmpty.size()) {
        QString out;
        out.reserve(textEnd - textBegin);
        qsizetype hIdx = 0;
        for (qsizetype k = 0; k < locParas.size(); ++k) {
            if (k) out += u'\n';
            const auto& p = locParas[k];
            if (!p.nonEmpty) {
                out += r.text.mid(p.begin, p.end - p.begin);
                continue;
            }
            out += alignSlice(r, p.begin, p.bodyEnd, p.byteBegin, paragraphGuide(r, p.begin, p.bodyEnd, hypNonEmpty[hIdx++]));
            if (p.bodyEnd < p.end) out += r.text.mid(p.bodyEnd, p.end - p.bodyEnd);
        }
        return out;
    }
    // When paragraph counts differ (e.g. the reply split or merged a paragraph), align
    // non-empty paragraphs first using surviving Exact characters and bigrams so that
    // line boundaries stay intact and guided() still solves each line independently.
    if (locParas.size() > 1 && locNonEmpty > 0 && !hypNonEmpty.isEmpty()
        && static_cast<size_t>(locNonEmpty) * static_cast<size_t>(hypNonEmpty.size()) <= 200'000) {
        std::vector<qsizetype> locNe;
        locNe.reserve(static_cast<size_t>(locNonEmpty));
        std::vector<ParaSig> locSigs;
        locSigs.reserve(static_cast<size_t>(locNonEmpty));
        for (qsizetype k = 0; k < locParas.size(); ++k) {
            if (!locParas[k].nonEmpty) continue;
            locNe.push_back(k);
            ParaSig sig;
            sig.len = static_cast<int>(locParas[k].bodyEnd - locParas[k].begin);
            char16_t prev = 0;
            bool prevExact = false;
            for (qsizetype i = locParas[k].begin; i < locParas[k].bodyEnd; ++i) {
                const QChar q = r.text[i];
                const bool ok = static_cast<CharEvidence>(r.evidence.at(i)) == CharEvidence::Exact && !q.isSpace();
                if (ok) {
                    sig.chars.push_back(q.unicode());
                    if (prevExact) sig.bigrams.push_back(static_cast<quint32>(prev) << 16 | q.unicode());
                    prev = q.unicode();
                }
                prevExact = ok;
            }
            std::ranges::sort(sig.chars);
            std::ranges::sort(sig.bigrams);
            locSigs.push_back(std::move(sig));
        }
        const size_t P = locSigs.size(), Q = static_cast<size_t>(hypNonEmpty.size());
        std::vector<ParaSig> hypSigs(Q);
        for (size_t b = 0; b < Q; ++b) {
            const auto trimmed = hypNonEmpty[static_cast<qsizetype>(b)].trimmed();
            auto& sig = hypSigs[b];
            sig.len = static_cast<int>(trimmed.size());
            char16_t prev = 0;
            bool prevOk = false;
            for (const QChar q : trimmed) {
                const bool ok = !q.isSpace();
                if (ok) {
                    sig.chars.push_back(q.unicode());
                    if (prevOk) sig.bigrams.push_back(static_cast<quint32>(prev) << 16 | q.unicode());
                    prev = q.unicode();
                }
                prevOk = ok;
            }
            std::ranges::sort(sig.chars);
            std::ranges::sort(sig.bigrams);
        }
        std::vector<ParaSig> locPairSigs(P > 1 ? P - 1 : 0);
        for (size_t a = 0; a + 1 < P; ++a)
            locPairSigs[a] = {.len = locSigs[a].len + locSigs[a + 1].len,
                              .chars = mergeSorted(locSigs[a].chars, locSigs[a + 1].chars),
                              .bigrams = mergeSorted(locSigs[a].bigrams, locSigs[a + 1].bigrams)};
        std::vector<ParaSig> hypPairSigs(Q > 1 ? Q - 1 : 0);
        for (size_t b = 0; b + 1 < Q; ++b)
            hypPairSigs[b] = {.len = hypSigs[b].len + hypSigs[b + 1].len,
                              .chars = mergeSorted(hypSigs[b].chars, hypSigs[b + 1].chars),
                              .bigrams = mergeSorted(hypSigs[b].bigrams, hypSigs[b + 1].bigrams)};
        const size_t cols = Q + 1;
        std::vector<float> dp((P + 1) * cols, -1e9f);
        // 0: 1-1, 1: 1-0 (skip loc), 2: 0-1 (skip hyp), 3: 1-2 (split), 4: 2-1 (merge)
        std::vector<quint8> move((P + 1) * cols, 0);
        dp[0] = 0.0f;
        for (size_t j = 1; j <= Q; ++j) {
            dp[j] = dp[j - 1] - (4.0f + 0.10f * static_cast<float>(hypSigs[j - 1].len));
            move[j] = 2;
        }
        for (size_t i = 1; i <= P; ++i) {
            dp[i * cols] = dp[(i - 1) * cols] - (4.0f + 0.10f * static_cast<float>(locSigs[i - 1].len));
            move[i * cols] = 1;
            for (size_t j = 1; j <= Q; ++j) {
                float best = dp[(i - 1) * cols + (j - 1)] + paraMatchScore(locSigs[i - 1], hypSigs[j - 1]);
                quint8 bm = 0;
                const float skipLoc = dp[(i - 1) * cols + j] - (4.0f + 0.10f * static_cast<float>(locSigs[i - 1].len));
                if (skipLoc > best) { best = skipLoc; bm = 1; }
                const float skipHyp = dp[i * cols + (j - 1)] - (4.0f + 0.10f * static_cast<float>(hypSigs[j - 1].len));
                if (skipHyp > best) { best = skipHyp; bm = 2; }
                if (j >= 2) {
                    const float split = dp[(i - 1) * cols + (j - 2)] + paraMatchScore(locSigs[i - 1], hypPairSigs[j - 2]) - 2.0f;
                    if (split > best) { best = split; bm = 3; }
                }
                if (i >= 2) {
                    const float merge = dp[(i - 2) * cols + (j - 1)] + paraMatchScore(locPairSigs[i - 2], hypSigs[j - 1]) - 2.0f;
                    if (merge > best) { best = merge; bm = 4; }
                }
                dp[i * cols + j] = best;
                move[i * cols + j] = bm;
            }
        }
        struct ParaOp { size_t locFrom, locTo, hypFrom, hypTo; };
        std::vector<ParaOp> ops;
        for (size_t i = P, j = Q; i > 0 || j > 0;) {
            const quint8 m = move[i * cols + j];
            if (m == 0) { ops.push_back({i - 1, i, j - 1, j}); --i; --j; }
            else if (m == 1) { ops.push_back({i - 1, i, j, j}); --i; }
            else if (m == 2) { --j; }
            else if (m == 3) { ops.push_back({i - 1, i, j - 2, j}); --i; j -= 2; }
            else { ops.push_back({i - 2, i, j - 1, j}); i -= 2; --j; }
        }
        std::ranges::reverse(ops);
        QString out;
        out.reserve(textEnd - textBegin);
        qsizetype nextPara = 0;
        const auto emitEmptyUpTo = [&](const qsizetype target) {
            for (; nextPara < target; ++nextPara) {
                if (nextPara) out += u'\n';
                const auto& p = locParas[nextPara];
                out += r.text.mid(p.begin, p.end - p.begin);
            }
        };
        for (const auto& op : ops) {
            const qsizetype firstIdx = locNe[op.locFrom];
            const qsizetype lastIdx = locNe[op.locTo - 1];
            emitEmptyUpTo(firstIdx);
            if (firstIdx) out += u'\n';
            const auto& first = locParas[firstIdx];
            const auto& last = locParas[lastIdx];
            if (op.hypFrom == op.hypTo) {
                out += blankSlice(r, first.begin, last.bodyEnd);
            } else if (op.locTo - op.locFrom == 1) {
                QString joined = hypNonEmpty[static_cast<qsizetype>(op.hypFrom)];
                if (op.hypTo - op.hypFrom == 2) joined += hypNonEmpty[static_cast<qsizetype>(op.hypFrom + 1)].trimmed();
                out += alignSlice(r, first.begin, first.bodyEnd, first.byteBegin, paragraphGuide(r, first.begin, first.bodyEnd, joined));
            } else {
                const QString& hypLine = hypNonEmpty[static_cast<qsizetype>(op.hypFrom)];
                out += alignSlice(r, first.begin, last.bodyEnd, first.byteBegin, paragraphGuide(r, first.begin, last.bodyEnd, hypLine));
            }
            if (last.bodyEnd < last.end) out += r.text.mid(last.bodyEnd, last.end - last.bodyEnd);
            nextPara = lastIdx + 1;
        }
        emitEmptyUpTo(locParas.size());
        return out;
    }
    QString cleanGuide = guide;
    cleanGuide.remove(u'\r');
    return alignSlice(r, textBegin, textEnd, baseByte, cleanGuide);
}
}
