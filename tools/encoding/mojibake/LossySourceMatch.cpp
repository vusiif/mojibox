#include "LossySourceMatch.h"
#include "LossyGbkInternal.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <unordered_map>
#include <vector>

namespace mojibake {
using namespace detail;
namespace {
constexpr char32_t Lost = 0xfffd;
constexpr char32_t Foreign = 0xffffffff;  // a character GBK text cannot hold: matches nothing
// A seed is this many equal tokens, at least two of them surviving non-ASCII characters.
constexpr int SeedLength = 5, SeedStrong = 2;
// Occurrences of one seed that are followed, so that repetitive text stays affordable.
constexpr size_t SeedLimit = 256;
// Information (bits) in the surviving characters of a stretch: enough to stand
// alone, or next to an adopted stretch. Any value from 20 to 50 gave the same
// result on eleven documents; unrelated text was never adopted.
constexpr double AloneBits = 40, BesideBits = 14;
constexpr int BesideGap = 40, BesideDrift = 12, BesideOverlap = 2;
// Two stretches claiming the same place are both doubtful unless one is clearly longer.
constexpr double Comparable = 0.7;

bool strong(const char32_t c) { return c != Lost && c != Foreign && c >= 0x80; }

// Characters with their GBK bytes, and the tokens those bytes decode to.
struct Decoded {
    QString text;
    QByteArray bytes;
    std::vector<char32_t> tokens;
    std::vector<qsizetype> tokenByte;  // first byte of each token, then the total
    std::vector<qsizetype> charByte;   // first byte of each character, then the total
    std::vector<int> charAtToken;      // the character starting exactly where a token starts, or -1; one more for the end

    void decode(const bool perByte) {
        const auto* b = reinterpret_cast<const quint8*>(bytes.constData());
        const qsizetype n = bytes.size();
        tokens.reserve(n); tokenByte.reserve(n + 1);
        for (qsizetype i = 0; i < n;) {
            const int need = b[i] < 0x80 ? 0 : trailCount(b[i]);
            int k = 1;
            while (k <= need && i + k < n && continues(b + i, k, b[i + k])) ++k;
            if (need >= 0 && k == need + 1) {
                char32_t c = need == 0 ? b[i] : b[i] & (0x3f >> need);
                for (int j = 1; j < k; ++j) c = c << 6 | (b[i + j] & 0x3f);
                tokens.push_back(c); tokenByte.push_back(i);
            } else {
                for (int j = 0; j < (perByte ? k : 1); ++j) { tokens.push_back(Lost); tokenByte.push_back(i + j); }
            }
            i += k;
        }
        tokenByte.push_back(n);
        charAtToken.assign(tokens.size() + 1, -1);
        size_t c = 0;
        for (size_t t = 0; t < tokenByte.size(); ++t) {
            while (c < charByte.size() && charByte[c] < tokenByte[t]) ++c;
            if (c < charByte.size() && charByte[c] == tokenByte[t]) charAtToken[t] = static_cast<int>(c);
        }
    }
};
Decoded encodeFound(const QString& found, const bool perByte) {
    const auto& t = tables();
    Decoded d;
    d.text = found;
    d.bytes.reserve(found.size() * 2);
    d.charByte.reserve(found.size() + 1);
    std::vector<qsizetype> foreign;
    for (const QChar q : found) {
        const char16_t c = q.unicode();
        d.charByte.push_back(d.bytes.size());
        if (c > 0 && c < 0x80) { d.bytes += static_cast<char>(c); continue; }
        // □ would read as a lost character in the reconstruction.
        const quint16 pair = c == LossyGbkRecovery::UnknownMark ? 0 : t.bytesOf[c];
        if (c == 0 || !pair) { foreign.push_back(d.bytes.size()); d.bytes += '\0'; continue; }
        d.bytes += static_cast<char>(pair >> 8);
        d.bytes += static_cast<char>(pair & 0xff);
    }
    d.charByte.push_back(d.bytes.size());
    d.decode(perByte);
    // An ASCII byte is always a token of its own.
    for (const auto at : foreign) d.tokens[std::ranges::lower_bound(d.tokenByte, at) - d.tokenByte.begin()] = Foreign;
    return d;
}
struct Run { qsizetype damaged, found, length; double bits; };

std::vector<Run> sharedRuns(const std::vector<char32_t>& d, const std::vector<char32_t>& s, const Cancellation& cancel) {
    std::unordered_map<char32_t, int> count;
    for (const auto c : d) ++count[c];
    const auto bits = [&](const char32_t c) {
        if (c == Lost) return 0.0;
        const double b = -std::log2((count[c] + 1.0) / (static_cast<double>(d.size()) + 1.0));
        return c < 0x80 ? std::min(b, 4.0) : b;
    };
    const auto n = static_cast<qsizetype>(d.size()), m = static_cast<qsizetype>(s.size());
    const auto seed = [](const std::vector<char32_t>& v, const qsizetype at, quint64& hash) {
        int known = 0;
        hash = 1469598103934665603ull;
        for (int k = 0; k < SeedLength; ++k) {
            const auto c = v[at + k];
            if (c == Foreign) return false;
            known += strong(c);
            hash = (hash ^ c) * 1099511628211ull;
        }
        return known >= SeedStrong;
    };
    std::unordered_map<quint64, std::vector<qsizetype>> index;
    quint64 hash = 0;
    // Only seeds that occur in the damaged text are worth storing.
    for (qsizetype i = 0; i + SeedLength <= n; ++i) if (seed(d, i, hash)) index[hash];
    for (qsizetype j = 0; j + SeedLength <= m; ++j) {
        if ((j & 0xffff) == 0 && cancel && cancel->load()) return {};
        if (!seed(s, j, hash)) continue;
        if (const auto it = index.find(hash); it != index.end() && it->second.size() < SeedLimit) it->second.push_back(j);
    }
    std::unordered_map<qsizetype, qsizetype> reached;  // diagonal -> end of the last run on it
    std::vector<Run> found;
    for (qsizetype i = 0; i + SeedLength <= n; ++i) {
        if ((i & 0xfff) == 0 && cancel && cancel->load()) return {};
        if (!seed(d, i, hash)) continue;
        for (const auto j : index[hash]) {
            if (const auto it = reached.find(i - j); it != reached.end() && it->second > i) continue;
            if (!std::equal(d.begin() + i, d.begin() + i + SeedLength, s.begin() + j)) continue;
            qsizetype a = i, b = j, e = i + SeedLength, f = j + SeedLength;
            while (a > 0 && b > 0 && d[a - 1] == s[b - 1]) { --a; --b; }
            while (e < n && f < m && d[e] == s[f]) { ++e; ++f; }
            reached[i - j] = e;
            // Lost bytes meet lost bytes by chance, so nothing outside the outermost
            // surviving characters is shown to match, except where both texts end.
            if (a > 0 || b > 0) while (a < e && d[a] == Lost) { ++a; ++b; }
            if (e < n || f < m) while (e > a && d[e - 1] == Lost) --e;
            double sum = 0;
            for (auto k = a; k < e; ++k) sum += bits(d[k]);
            if (sum >= BesideBits) found.push_back({a, b, e - a, sum});
        }
    }
    const auto middle = std::partition(found.begin(), found.end(), [](const Run& r) { return r.bits >= AloneBits; });
    std::vector<Run> weak(middle, found.end());
    found.erase(middle, found.end());
    // An accepted run may bring in weaker neighbours, and those theirs.
    for (size_t g = 0; g < found.size(); ++g) {
        if (cancel && cancel->load()) return {};
        const Run near = found[g];
        std::erase_if(weak, [&](const Run& r) {
            const bool after = r.damaged >= near.damaged;
            const Run &left = after ? near : r, &right = after ? r : near;
            const auto gapDamaged = right.damaged - left.damaged - left.length, gapFound = right.found - left.found - left.length;
            const auto beside = [](const qsizetype gap) { return gap >= -BesideOverlap && gap <= BesideGap; };
            if (!beside(gapDamaged) || !beside(gapFound) || std::abs(gapDamaged - gapFound) > BesideDrift) return false;
            found.push_back(r);
            return true;
        });
    }
    std::ranges::stable_sort(found, [](const Run& a, const Run& b) { return a.bits > b.bits; });
    return found;
}
// Tokens [begin, end) of the damaged text, matched by the found text at begin + shift.
struct Piece { qsizetype begin, end, shift; };

// Whether the bytes of right from token r would continue a sequence that the bytes
// of left before token l leave open. Then the two must not be put side by side:
// both decode to replacement characters alone but may give a character together.
bool combines(const Decoded& left, const qsizetype l, const Decoded& right, const qsizetype r) {
    const auto end = left.tokenByte[l], at = right.tokenByte[r];
    if (at >= right.bytes.size()) return false;
    const auto* b = reinterpret_cast<const quint8*>(left.bytes.constData());
    for (int length = 1; length <= 3 && length <= end; ++length) {
        const auto* open = b + end - length;
        const int need = *open < 0x80 ? 0 : trailCount(*open);
        if (need < 0) continue;  // a continuation byte or never valid: the lead may be further left
        if (length > need) return false;
        for (int k = 1; k < length; ++k) if (!continues(open, k, open[k])) return false;
        return continues(open, length, static_cast<quint8>(right.bytes[at]));
    }
    return false;
}
std::vector<Piece> choosePieces(const std::vector<Run>& runs, const Decoded& local, const Decoded& found) {
    const auto n = local.tokens.size();
    std::vector<int> owner(n, -1);
    std::vector<char> disputed(n, 0);
    for (int r = 0; r < static_cast<int>(runs.size()); ++r) {
        const auto& run = runs[r];
        for (qsizetype k = 0; k < run.length; ++k) {
            const auto at = static_cast<size_t>(run.damaged + k);
            if (owner[at] < 0) { owner[at] = r; continue; }
            if (local.tokens[at] != Lost || run.bits < Comparable * runs[owner[at]].bits) continue;
            const auto& first = runs[owner[at]];
            const auto bytesAt = [&](const qsizetype token) {
                return QByteArrayView(found.bytes).sliced(found.tokenByte[token], found.tokenByte[token + 1] - found.tokenByte[token]);
            };
            if (bytesAt(run.found + k) != bytesAt(first.found + static_cast<qsizetype>(at) - first.damaged)) disputed[at] = 1;
        }
    }
    std::vector<Piece> pieces;
    for (size_t i = 0; i < n;) {
        if (owner[i] < 0 || disputed[i]) { ++i; continue; }
        size_t e = i + 1;
        while (e < n && owner[e] == owner[i] && !disputed[e]) ++e;
        const auto shift = runs[owner[i]].found - runs[owner[i]].damaged;
        // Cut at character boundaries of both texts where the bytes on either side stay apart.
        auto a = static_cast<qsizetype>(i), b = static_cast<qsizetype>(e);
        const auto boundary = [&](const qsizetype t) { return local.charAtToken[t] >= 0 && found.charAtToken[t + shift] >= 0; };
        const auto joins = [&](const qsizetype t) {
            if (!pieces.empty() && pieces.back().end == t) return combines(found, t + pieces.back().shift, found, t + shift);
            return combines(local, t, found, t + shift);
        };
        while (a < b && (!boundary(a) || joins(a))) ++a;
        while (b > a && (!boundary(b) || combines(found, b + shift, local, b))) --b;
        if (a < b) pieces.push_back({a, b, shift});
        i = e;
    }
    return pieces;
}
SourceMatch splice(const LossyRecovery& base, const std::vector<qsizetype>& offsets, const Decoded& local, const Decoded& found, const std::vector<Piece>& pieces) {
    SourceMatch out;
    auto& r = out.recovery;
    r = base;
    r.text.clear(); r.evidence.clear(); r.bytes.clear();
    // Text position of every damaged token at which a character starts, to carry the spans over.
    std::vector<qsizetype> textAt(local.tokens.size() + 1, -1);
    const auto keep = [&](const qsizetype begin, const qsizetype end) {
        const int from = local.charAtToken[begin], to = local.charAtToken[end];
        for (auto t = begin; t < end; ++t) if (local.charAtToken[t] >= 0) textAt[t] = r.text.size() + local.charAtToken[t] - from;
        r.text += QStringView(base.text).sliced(from, to - from);
        r.evidence += base.evidence.sliced(from, to - from);
        r.bytes += base.bytes.sliced(local.charByte[from], local.charByte[to] - local.charByte[from]);
    };
    qsizetype done = 0;
    for (const auto& [begin, end, shift] : pieces) {
        keep(done, begin);
        const qsizetype textBegin = r.text.size();
        const int from = found.charAtToken[begin + shift], to = found.charAtToken[end + shift];
        for (auto t = begin; t < end; ++t) if (const int c = found.charAtToken[t + shift]; c >= 0) textAt[t] = textBegin + c - from;
        auto token = begin + shift;
        for (int c = from; c < to; ++c) {
            // Bytes of this character that lie in surviving tokens.
            const auto first = found.charByte[c], last = found.charByte[c + 1];
            qsizetype alive = 0;
            while (found.tokenByte[token + 1] <= first) ++token;
            for (auto t = token; t < end + shift && found.tokenByte[t] < last; ++t)
                if (found.tokens[t] != Lost) alive += std::min(last, found.tokenByte[t + 1]) - std::max(first, found.tokenByte[t]);
            const auto e = alive == last - first ? CharEvidence::Exact : alive ? CharEvidence::Partial : CharEvidence::Guided;
            out.filled += e == CharEvidence::Guided;
            r.evidence += static_cast<char>(e);
        }
        r.text += QStringView(found.text).sliced(from, to - from);
        r.bytes += found.bytes.sliced(found.charByte[from], found.charByte[to] - found.charByte[from]);
        out.adopted.append({.damagedBegin = offsets[begin], .damagedEnd = offsets[end], .textBegin = textBegin, .textEnd = r.text.size()});
        done = end;
    }
    const auto total = static_cast<qsizetype>(local.tokens.size());
    keep(done, total);
    textAt[total] = r.text.size();
    // Spans keep their damaged ranges; those whose border now falls inside a character are joined.
    r.spans.clear();
    LossySpan open{};
    for (const auto& s : base.spans) {
        const auto token = std::ranges::lower_bound(offsets, s.damagedEnd) - offsets.begin();
        if (textAt[token] < 0) continue;
        open.damagedEnd = s.damagedEnd; open.textEnd = textAt[token];
        r.spans.append(open);
        open = {.damagedBegin = open.damagedEnd, .damagedEnd = 0, .textBegin = open.textEnd, .textEnd = 0};
    }
    r.count();
    out.success = true;
    return out;
}
}  // namespace

QString LossySourceMatch::normalised(const QString& found, const bool crlf) {
    static const QString half = QStringLiteral(",:;?!()"), full = QStringLiteral("，：；？！（）");
    const auto chinese = [](const QChar q) {
        const auto c = q.unicode();
        return isHan(c) || (c >= 0x3000 && c <= 0x303f) || (c >= 0xff00 && c <= 0xffef) || c == 0x201c || c == 0x201d;
    };
    QStringList lines;
    for (auto line : found.split(u'\n')) {
        line.remove(u'\r');
        if (line.trimmed().isEmpty()) continue;
        bool opened = false;
        for (auto& c : line) if (c == u'"') { c = QChar(opened ? 0x201d : 0x201c); opened = !opened; }
        // The second pass reaches punctuation that stands next to other punctuation.
        for (int pass = 0; pass < 2; ++pass)
            for (qsizetype i = 0; i < line.size(); ++i)
                if (const auto k = half.indexOf(line[i]); k >= 0 && ((i > 0 && chinese(line[i - 1])) || (i + 1 < line.size() && chinese(line[i + 1])))) line[i] = full[k];
        lines.append(line);
    }
    return lines.join(crlf ? QStringLiteral("\r\n") : QStringLiteral("\n"));
}

SourceMatch LossySourceMatch::apply(const LossyRecovery& recovery, const QString& found, const Cancellation& cancel) {
    SourceMatch none;
    none.recovery = recovery;
    if (!recovery.success || recovery.source.isEmpty() || recovery.evidence.size() != recovery.text.size()) return none;
    const bool perByte = recovery.replacement == Utf8Replacement::PerByte;
    Decoded local;
    local.text = recovery.text;
    local.bytes = recovery.bytes;
    qsizetype at = 0;
    for (const QChar c : recovery.text) { local.charByte.push_back(at); at += c.unicode() < 0x80 ? 1 : 2; }
    local.charByte.push_back(at);
    if (at != local.bytes.size()) return none;
    local.decode(perByte);
    std::vector<Token> tokens; std::vector<qsizetype> offsets;
    if (!tokenize(recovery.source, tokens, offsets) || tokens.size() != local.tokens.size() || LossyGbkRecovery::lossyUtf8(local.bytes, recovery.replacement) != recovery.source) return none;
    none.success = true;

    QString all = found;
    if (const auto web = normalised(found, recovery.source.count(u'\r') * 2 > recovery.source.count(u'\n')); web != found) all += QStringLiteral("\n\n") + web;
    const auto text = encodeFound(all, perByte);
    const auto runs = sharedRuns(local.tokens, text.tokens, cancel);
    if (cancel && cancel->load()) { none.cancelled = true; none.success = false; return none; }
    const auto pieces = choosePieces(runs, local, text);
    if (pieces.empty()) return none;
    auto out = splice(recovery, offsets, local, text, pieces);
    if (LossyGbkRecovery::lossyUtf8(out.recovery.bytes, recovery.replacement) != recovery.source) return none;
    for (size_t k = 1; k < pieces.size(); ++k) {
        const auto &a = pieces[k - 1], &b = pieces[k];
        const auto gap = b.begin - a.end, foundGap = gap + b.shift - a.shift;
        // Touching pieces can also come from the two copies of the found text, which is no difference.
        out.differences += (gap > 0 && gap <= BesideGap) || (gap == 0 && foundGap > 0 && foundGap <= BesideGap);
    }
    return out;
}
namespace {
// A phrase is offered only if it reads like Chinese, and clearly better than its
// bytes paired one byte off. On nine texts and 42 excerpts of them this kept
// 506 of 635 right phrases and none of the 6 misread ones; a misread phrase in
// quotes would find nothing.
constexpr double FluentPhrase = -9, PairingMargin = 1;
// Average log probability of a character of text in the word model, which may start or stop inside a word.
double fluency(const QString& text) {
    const auto& t = tables();
    std::vector<std::pair<quint32, double>> states{{Root, 0.0}};
    for (const auto c : text) {
        std::vector<std::pair<quint32, double>> after;
        for (const auto& [state, score] : states)
            transitions(t, state, c.unicode(), [&](const double p, const quint32 to) {
                const auto it = std::ranges::find(after, to, &std::pair<quint32, double>::first);
                if (it == after.end()) after.push_back({to, score + p});
                else it->second = std::max(it->second, score + p);
            });
        states = std::move(after);
    }
    double best = -1e9;
    for (const auto& s : states) best = std::max(best, s.second);
    return best / static_cast<double>(text.size());
}
// How much better a run of GBK byte pairs reads than the same bytes paired one
// byte later. Infinite if they cannot be paired like that.
double pairingMargin(const QString& phrase, const QByteArrayView bytes) {
    QString shifted;
    for (qsizetype i = 1; i + 1 < bytes.size(); i += 2) {
        const auto c = tables().gbkChar(static_cast<quint8>(bytes[i]), static_cast<quint8>(bytes[i + 1]));
        if (!c) return std::numeric_limits<double>::infinity();
        shifted += QChar(c);
    }
    return fluency(phrase) - fluency(shifted);
}
}
QStringList LossySourceMatch::searchPhrases(const LossyRecovery& recovery, const int limit) {
    // Characters found in any text say little about this one.
    static const QString common = QStringLiteral("的一是不了在有和为之其与这那就也而但或及到时中上下");
    struct Phrase { QString text; int weight = 0; };
    // Without the number of lost bytes a surviving run may have been paired one byte off.
    const bool pairingOpen = recovery.replacement == Utf8Replacement::MaximalSubpart;
    qsizetype byteAt = 0;
    std::vector<Phrase> phrases;
    const auto& text = recovery.text;
    if (recovery.evidence.size() != text.size()) return {};
    for (qsizetype i = 0; i < text.size();) {
        auto end = i;
        int weight = 0;
        for (; end < text.size() && text[end] >= QChar(0x4e00) && text[end] <= QChar(0x9fff) && static_cast<CharEvidence>(recovery.evidence[end]) == CharEvidence::Exact; ++end)
            weight += common.contains(text[end]) ? 1 : 2;
        const auto next = std::max(end, i + 1);
        if (end - i >= 2) {
            const auto phrase = text.mid(i, end - i);
            const auto bytes = QByteArrayView(recovery.bytes).sliced(byteAt, 2 * (end - i));
            if (!pairingOpen || (fluency(phrase) >= FluentPhrase && pairingMargin(phrase, bytes) >= PairingMargin)) phrases.push_back({phrase, weight});
        }
        for (; i < next; ++i) byteAt += text[i].unicode() < 0x80 ? 1 : 2;
    }
    std::ranges::stable_sort(phrases, std::greater{}, &Phrase::weight);
    QStringList chosen;
    for (const auto& phrase : phrases) {
        if (chosen.size() >= limit) break;
        // A part of a chosen phrase adds nothing to it.
        if (std::ranges::none_of(chosen, [&](const QString& c) { return c.contains(phrase.text); })) chosen << phrase.text;
    }
    return chosen;
}
}
