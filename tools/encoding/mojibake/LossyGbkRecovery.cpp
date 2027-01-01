#include "LossyGbkInternal.h"
#include "text/ZhWordLm.h"
#include <QFile>
#include <QHash>
#include <QSet>
#include <QStringDecoder>
#include <QThreadPool>
#include <QtConcurrentMap>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <numeric>
#include <ranges>
namespace mojibake {
namespace detail {
// ---------------------------------------------------------------- UTF-8 rules
// Bytes needed after a lead byte, or -1 if the byte cannot start a sequence.
int trailCount(const quint8 lead) {
    if (lead >= 0xc2 && lead <= 0xdf) return 1;
    if (lead >= 0xe0 && lead <= 0xef) return 2;
    if (lead >= 0xf0 && lead <= 0xf4) return 3;
    return -1;
}
// Whether b may follow the bytes already pending (maximal subpart rule).
bool continues(const quint8* pending, const int length, const quint8 b) {
    if (length == 1) {
        switch (pending[0]) {
        case 0xe0: return b >= 0xa0 && b <= 0xbf;
        case 0xed: return b >= 0x80 && b <= 0x9f;
        case 0xf0: return b >= 0x90 && b <= 0xbf;
        case 0xf4: return b >= 0x80 && b <= 0x8f;
        default: break;
        }
    }
    return b >= 0x80 && b <= 0xbf;
}
// Feeds one byte through a lossy UTF-8 decoder and checks each emitted token
// against the damaged text. Returns false on contradiction.
// perByte: the decoder writes one U+FFFD per byte of a broken sequence (Qt, .NET)
// instead of one per maximal subpart (WHATWG, Python, ICU).
bool feed(Cursor& c, const quint8 b, const Token* tokens, const int end, const bool perByte) {
    auto& p = c.pending;
    if (p.length) {
        if (continues(p.bytes.data(), p.length, b)) {
            p.bytes[p.length++] = b;
            if (p.length == trailCount(p.bytes[0]) + 1) {
                if (c.token >= end) return false;
                if (const auto& t = tokens[c.token]; t.length != p.length || std::memcmp(t.bytes.data(), p.bytes.data(), p.length) != 0) return false;
                ++c.token; p = {};
            }
            return true;
        }
        const int replaced = perByte ? p.length : 1;
        for (int k = 0; k < replaced; ++k) {
            if (c.token >= end || tokens[c.token].length != 0) return false;
            ++c.token;
        }
        p = {};
    }
    if (b < 0x80) {
        if (c.token >= end || tokens[c.token].length != 1 || tokens[c.token].bytes[0] != b) return false;
        ++c.token; return true;
    }
    if (trailCount(b) < 0) {
        if (c.token >= end || tokens[c.token].length != 0) return false;
        ++c.token; return true;
    }
    p.length = 1; p.bytes[0] = b; p.bytes[1] = p.bytes[2] = 0;
    return true;
}
// Pending bytes must still be able to become the next token (or fail into U+FFFD).
bool viable(const Cursor& c, const Token* tokens, const int end, const bool perByte) {
    if (!c.pending.length) return true;
    if (c.token >= end) return false;
    const auto& [length, bytes] = tokens[c.token];
    if (length == 0) {
        if (!perByte) return true;
        for (int k = 1; k < c.pending.length; ++k) if (c.token + k >= end || tokens[c.token + k].length != 0) return false;
        return true;
    }
    return length > c.pending.length && std::memcmp(bytes.data(), c.pending.bytes.data(), c.pending.length) == 0;
}
// ------------------------------------------------------------- static tables
// Share of a character's use as a word of its own beyond what the dictionary
// lists, so that a character which only appears inside longer words can still
// stand alone. A word may also end where the dictionary has no word, at a
// cost: names and new terms are missing from any dictionary.
constexpr double SingleCharacter = 0.05, UnlistedEnd = 1e-5;
bool loadModel(Tables& t) {
    const QByteArray data = toolbox::text::loadZhWordLmBytes();
    if (data.isEmpty()) return false;
    const auto* p = reinterpret_cast<const uchar*>(data.constData());
    if (data.size() < 12 || !data.startsWith("LTWT") || qFromLittleEndian<quint32>(p + 4) != 1) return false;
    const auto n = qFromLittleEndian<quint32>(p + 8);
    if (n < 2 || n >= 1u << 20 || data.size() != 12 + static_cast<qsizetype>(n) * 8) return false;
    t.nodeChar.resize(n); t.firstChild.resize(n); t.childCount.resize(n); t.depth.assign(n, 0);
    std::vector<double> frequency(n), mass(n);
    quint64 next = 1;
    for (quint32 k = 0; k < n; ++k) {
        const auto* r = p + 12 + static_cast<qsizetype>(k) * 8;
        t.nodeChar[k] = qFromLittleEndian<quint16>(r);
        frequency[k] = qFromLittleEndian<quint32>(r + 2);
        t.childCount[k] = qFromLittleEndian<quint16>(r + 6);
        t.firstChild[k] = static_cast<quint32>(next);
        next += t.childCount[k];
        if (next > n) return false;
        for (quint32 c = 0; c < t.childCount[k]; ++c) {
            const quint32 child = t.firstChild[k] + c;
            t.depth[child] = static_cast<quint8>(std::min(255, t.depth[k] + 1));
        }
    }
    if (next != n) return false;
    for (quint32 k = n; k-- > 0;) {
        mass[k] += frequency[k];
        for (quint32 c = 0; c < t.childCount[k]; ++c) mass[k] += mass[t.firstChild[k] + c];
    }
    // Children of one node are written sorted by character; anything else is a corrupt file.
    for (quint32 k = 0; k < n; ++k)
        for (quint32 c = 1; c < t.childCount[k]; ++c)
            if (t.nodeChar[t.firstChild[k] + c - 1] >= t.nodeChar[t.firstChild[k] + c]) return false;
    t.logMass.resize(n); t.logEnd.resize(n);
    double rootMass = 0;
    for (quint32 k = 1; k < n; ++k) {
        if (t.depth[k] == 1) { frequency[k] += SingleCharacter * mass[k]; mass[k] *= 1 + SingleCharacter; rootMass += mass[k]; }
        if (mass[k] <= 0) return false;
        t.logMass[k] = static_cast<float>(std::log(mass[k]));
        t.logEnd[k] = static_cast<float>(std::log(std::max(frequency[k] / mass[k], UnlistedEnd)));
    }
    t.logMass[0] = static_cast<float>(std::log(rootMass));
    t.oovStart = std::log(0.5) - t.logMass[0];
    t.byMass.resize(n);
    for (quint32 k = 0; k < n; ++k) {
        const auto first = t.byMass.begin() + t.firstChild[k], last = first + t.childCount[k];
        std::iota(first, last, t.firstChild[k]);
        std::sort(first, last, [&](const quint32 a, const quint32 b) { return mass[a] > mass[b]; });
    }
    for (quint32 c = 0; c < t.childCount[0]; ++c) t.rootChild[t.nodeChar[t.firstChild[0] + c]] = t.firstChild[0] + c;
    return true;
}
bool loadCharBigram(Tables& t) {
    const QByteArray data = toolbox::text::loadZhCharBigramBytes();
    if (data.size() < 28 || !data.startsWith("LTC2")) return false;
    const auto* p = reinterpret_cast<const uchar*>(data.constData());
    if (qFromLittleEndian<quint32>(p + 4) != 1) return false;
    const quint32 keyCount = qFromLittleEndian<quint32>(p + 8);
    const quint32 entryCount = qFromLittleEndian<quint32>(p + 12);
    const float qmin = qFromLittleEndian<float>(p + 16);
    const float qmax = qFromLittleEndian<float>(p + 20);
    const float backoff = qFromLittleEndian<float>(p + 24);
    if (!std::isfinite(qmin) || !std::isfinite(qmax) || !std::isfinite(backoff) || !(qmax > qmin)) return false;
    const qsizetype expectedSize = 28 + static_cast<qsizetype>(keyCount + 1) * 6 + static_cast<qsizetype>(entryCount) * 3;
    if (keyCount == 0 || entryCount == 0 || data.size() != expectedSize) return false;

    const uchar* keyPtr = p + 28;
    const uchar* entryPtr = keyPtr + static_cast<qsizetype>(keyCount + 1) * 6;
    const quint32 sentinelOffset = qFromLittleEndian<quint32>(keyPtr + static_cast<qsizetype>(keyCount) * 6 + 2);
    if (sentinelOffset != entryCount) return false;

    t.char2Start.assign(65536, 0);
    t.char2Count.assign(65536, 0);
    t.char2Next.resize(entryCount);
    t.char2Qpmi.resize(entryCount);

    quint32 prevKey = 0;
    quint32 prevOff = 0;
    for (quint32 k = 0; k < keyCount; ++k) {
        const quint16 ch = qFromLittleEndian<quint16>(keyPtr + static_cast<qsizetype>(k) * 6);
        const quint32 off = qFromLittleEndian<quint32>(keyPtr + static_cast<qsizetype>(k) * 6 + 2);
        const quint32 nextOff = qFromLittleEndian<quint32>(keyPtr + static_cast<qsizetype>(k + 1) * 6 + 2);
        if ((k > 0 && ch <= prevKey) || off < prevOff || nextOff < off || nextOff > entryCount || nextOff - off > 65535u) {
            t.char2Start.clear(); t.char2Count.clear(); t.char2Next.clear(); t.char2Qpmi.clear();
            return false;
        }
        t.char2Start[ch] = off;
        t.char2Count[ch] = static_cast<quint16>(nextOff - off);
        prevKey = ch;
        prevOff = nextOff;
    }
    for (quint32 k = 0; k < keyCount; ++k) {
        const quint16 ch = qFromLittleEndian<quint16>(keyPtr + static_cast<qsizetype>(k) * 6);
        const quint32 beg = t.char2Start[ch], end = beg + t.char2Count[ch];
        for (quint32 idx = beg; idx < end; ++idx) {
            const uchar* ep = entryPtr + static_cast<qsizetype>(idx) * 3;
            const char16_t nc = qFromLittleEndian<quint16>(ep);
            if (idx > beg && nc <= t.char2Next[idx - 1]) {
                t.char2Start.clear(); t.char2Count.clear(); t.char2Next.clear(); t.char2Qpmi.clear();
                return false;
            }
            t.char2Next[idx] = nc;
            t.char2Qpmi[idx] = ep[2];
        }
    }
    for (int q = 0; q < 256; ++q)
        t.char2Dequant[static_cast<size_t>(q)] = qmin + (static_cast<float>(q) / 255.0f) * (qmax - qmin);
    t.char2Backoff = backoff;
    t.char2Model = true;
    return true;
}
Tables build() {
    Tables t;
    QStringDecoder decoder("GBK", QStringConverter::Flag::Stateless);
    for (int lead = 0x81; lead <= 0xfe; ++lead)
        for (int trail = 0x40; trail <= 0xfe; ++trail) {
            if (trail == 0x7f) continue;
            const char pair[2] = {static_cast<char>(lead), static_cast<char>(trail)};
            const QString text = decoder.decode(QByteArrayView(pair, 2));
            if (decoder.hasError()) { decoder.resetState(); continue; }
            if (text.size() != 1 || text[0] == QChar(0xfffd) || text[0].unicode() < 0x80) continue;
            const char16_t ch = text[0].unicode();
            // Private-use (user-defined) rows are not text a person typed.
            if (ch >= 0xe000 && ch <= 0xf8ff) continue;
            t.gbk[lead - 0x80][trail - 0x40] = ch;
            if (!t.bytesOf[ch]) t.bytesOf[ch] = static_cast<quint16>(lead << 8 | trail);
            const Choice c{.bytes = {static_cast<quint8>(lead), static_cast<quint8>(trail)}, .length = 2, .ch = ch, .wild = false};
            t.byLead[lead].push_back(c); t.byTrail[trail].push_back(c);
        }
    t.model = loadModel(t);
    loadCharBigram(t);
    // Characters tried at a word boundary where no byte of the character
    // survived. Alone they are displayed as unknown and only shape the context
    // of their neighbours, so the most frequent word starts are enough; inside
    // a word the search also tries the likeliest continuations (expand).
    std::vector<char16_t> frequent;
    if (t.model)
        for (quint32 c = 0; c < t.childCount[0] && frequent.size() < 64; ++c)
            if (const char16_t ch = t.nodeChar[t.byMass[t.firstChild[0] + c]]; t.bytesOf[ch]) frequent.push_back(ch);
    for (char16_t ch : u"，。、！？：；“”") frequent.push_back(ch);
    for (const auto ch : frequent)
        if (const auto bytes = t.bytesOf[ch])
            t.unknownContext.push_back({.bytes = {static_cast<quint8>(bytes >> 8), static_cast<quint8>(bytes)}, .length = 2, .ch = ch, .wild = false});
    // One placeholder per pair of UTF-8 byte classes that some GBK character
    // occupies, so a rare character never makes the byte pattern unexplainable.
    constexpr std::array<std::pair<int, int>, 13> classes{{{0x80, 0x8f}, {0x90, 0x9f}, {0xa0, 0xbf}, {0xc0, 0xc1}, {0xc2, 0xdf},
        {0xe0, 0xe0}, {0xe1, 0xec}, {0xed, 0xed}, {0xee, 0xef}, {0xf0, 0xf0}, {0xf1, 0xf3}, {0xf4, 0xf4}, {0xf5, 0xff}}};
    for (const auto& [leadFrom, leadTo] : classes)
        for (const auto& [trailFrom, trailTo] : classes) {
            bool found = false;
            for (int lead = std::max(leadFrom, 0x81); lead <= std::min(leadTo, 0xfe) && !found; ++lead)
                for (int trail = trailFrom; trail <= std::min(trailTo, 0xfe) && !found; ++trail)
                    if (const auto ch = t.gbkChar(static_cast<quint8>(lead), static_cast<quint8>(trail))) {
                        t.unknownContext.push_back({.bytes = {static_cast<quint8>(lead), static_cast<quint8>(trail)}, .length = 2, .ch = ch, .wild = true});
                        found = true;
                    }
        }
    return t;
}
const Tables& tables() {
    static const Tables t = build();  // Thread-safe one-time initialization.
    return t;
}
// ------------------------------------------------------------- word model
double punctuation(const char16_t c) {
    switch (c) {
    case u'，': return 0.35; case u'。': return 0.2; case u'、': return 0.04; case u'“': case u'”': return 0.03;
    case u'！': case u'？': case u'：': return 0.02; case u'…': return 0.01; case u'；': case u'—': return 0.005;
    case u'‘': case u'’': case u'（': case u'）': case u'《': case u'》': return 0.003;
    case u'\n': return 0.05; case u' ': case u'\u3000': return 0.01;
    default: return c < 0x80 ? 0.002 : 0.0;
    }
}
bool isHan(const char16_t c) { return (c >= 0x4e00 && c <= 0x9fff) || (c >= 0x3400 && c <= 0x4dbf); }
double endWord(const Tables& t, const quint32 state) { return state == Root ? 0.0 : t.logEnd[state]; }
// Tokens of the damaged text plus the QChar offset of each token.
bool tokenize(const QString& text, std::vector<Token>& tokens, std::vector<qsizetype>& offsets) {
    tokens.reserve(text.size()); offsets.reserve(text.size() + 1);
    for (qsizetype i = 0; i < text.size(); ++i) {
        offsets.push_back(i);
        char32_t u = text[i].unicode();
        if (QChar::isHighSurrogate(u)) {
            if (i + 1 >= text.size() || !text[i + 1].isLowSurrogate()) return false;
            u = QChar::surrogateToUcs4(static_cast<char16_t>(u), text[++i].unicode());
        } else if (QChar::isLowSurrogate(u)) return false;
        Token t;
        if (u == 0xfffd) { tokens.push_back(t); continue; }
        if (u < 0x80) { t.length = 1; t.bytes[0] = static_cast<quint8>(u); }
        else if (u < 0x800) { t.length = 2; t.bytes = {static_cast<quint8>(0xc0 | u >> 6), static_cast<quint8>(0x80 | (u & 0x3f))}; }
        else if (u < 0x10000) { t.length = 3; t.bytes = {static_cast<quint8>(0xe0 | u >> 12), static_cast<quint8>(0x80 | (u >> 6 & 0x3f)), static_cast<quint8>(0x80 | (u & 0x3f))}; }
        else { t.length = 4; t.bytes = {static_cast<quint8>(0xf0 | u >> 18), static_cast<quint8>(0x80 | (u >> 12 & 0x3f)), static_cast<quint8>(0x80 | (u >> 6 & 0x3f)), static_cast<quint8>(0x80 | (u & 0x3f))}; }
        tokens.push_back(t);
    }
    offsets.push_back(text.size());
    return true;
}
} // namespace detail
using namespace detail;
namespace {
// ---------------------------------------------------------------- search
// A wider beam or margin did not change accuracy on the prose fixture; the
// model, not the search, limits quality. These values keep a 400 KB file to a few seconds.
constexpr int Beam = 8;
constexpr double PruneMargin = 12.0;
constexpr double GuideMatch = 9.0, GuideSkip = 3.0, GuideInsert = 1.5;
// Likeliest continuations of the current word tried where no byte survived.
constexpr int Continuations = 16;
struct Hyp {
    double score = 0; quint64 key = 0; int parent = -1; Cursor cursor; int guide = 0; quint32 lm = 0;
    Choice step; bool matched = false;
};
struct Node { int parent; Choice step; bool matched; };
// A reading on its way to a level. Hundreds arrive at each and few stay, so this holds only what
// Hyp cannot be made from again: the key and the level give the rest.
struct Arrival {
    double score; quint64 key; int parent, guide;
    std::array<quint8, 2> bytes; char16_t ch; quint8 length; bool wild, matched;
    // pending: 24 bits, model state: 20 bits (loadModel), guide position: 20 bits
    static quint64 keyOf(const Pending& pending, const quint32 lm, const int guide) {
        return static_cast<quint64>(pending.key()) | static_cast<quint64>(lm) << 24 | static_cast<quint64>(static_cast<quint32>(guide) & 0xfffff) << 44;
    }
    [[nodiscard]] Hyp at(const int level, const int begin) const {
        Hyp h{.score = score, .key = key, .parent = parent, .cursor = {}, .guide = guide, .lm = static_cast<quint32>(key >> 24 & 0xfffff),
              .step = {.bytes = bytes, .length = length, .ch = ch, .wild = wild}, .matched = matched};
        // Pending bytes are never zero.
        auto& p = h.cursor.pending;
        for (auto rest = static_cast<quint32>(key & 0xffffff); rest; rest >>= 8) p.bytes[p.length++] = static_cast<quint8>(rest);
        h.cursor.token = begin + (level - p.length) / 4;
        return h;
    }
};
Choice single(const quint8 b) { Choice c; c.bytes[0] = b; c.length = 1; c.ch = b; return c; }
struct SpanResult {
    QString text; QByteArray evidence, guessed, bytes; int guideRejected = 0; bool success = false; double score = -1e300;
    std::vector<std::pair<int, qsizetype>> pieces;  // (end token, end of text) of each independent span
};
// The memory a search works in, for the next search to use again: a text is thousands of short ones.
struct Workspace {
    static constexpr int Ring = 32;
    std::array<std::vector<Arrival>, Ring> buckets;
    std::vector<Hyp> kept;
    std::vector<Node> nodes;
    // A character that fits the damaged text at some position, where it leads, and the part
    // of its word model score that does not depend on the word before it.
    struct Option {
        Choice step; Cursor to;
        enum : quint8 { AfterEnd, Flat, Word, Placeholder } kind = AfterEnd;
        quint32 start = 0;  // the word that begins with it
        double score = 0;
    };
    // The readings kept at one level often continue at the same position, and most characters do
    // not fit there: look for those that do only once. The order is that of the search.
    struct OptionSet { quint32 key = 0; std::vector<Option> before, after; };
    std::vector<OptionSet> options;
};
// As many as the processor has, or fewer if the program limits its global thread pool.
int workerThreads() { return std::clamp(QThreadPool::globalInstance()->maxThreadCount(), 1, std::max(1, QThread::idealThreadCount())); }
// Lends each thread of one call a workspace of its own.
class Workspaces {
public:
    class Loan {
    public:
        explicit Loan(Workspaces& from) : from(from) {
            const std::lock_guard lock(from.mutex);
            if (from.idle.empty()) own = std::make_unique<Workspace>();
            else { own = std::move(from.idle.back()); from.idle.pop_back(); }
        }
        ~Loan() { const std::lock_guard lock(from.mutex); from.idle.push_back(std::move(own)); }
        Q_DISABLE_COPY_MOVE(Loan)
        operator Workspace&() const { return *own; }
    private:
        Workspaces& from;
        std::unique_ptr<Workspace> own;
    };
private:
    std::mutex mutex;
    std::vector<std::unique_ptr<Workspace>> idle;
};
class Search {
    using Option = Workspace::Option;
    using OptionSet = Workspace::OptionSet;
public:
    Search(Workspace& memory, const Tables& t, const std::vector<Token>& tokens, const int begin, const int end, const bool atTextEnd, const QString& guide, const bool perByte)
        : kept(memory.kept), nodes(memory.nodes), options(memory.options), buckets(memory.buckets), t(t), tokens(tokens.data()), begin(begin), end(end), atTextEnd(atTextEnd), perByte(perByte), guide(guide) {}
    // What a search went through at each level: its beam, the best score, and the state on
    // the path it chose in the end, if that has one there.
    struct Trace {
        struct State { double score = -1e300; quint64 key = 0; int level = -1; };
        std::vector<Hyp> kept;       // of all levels in order
        std::vector<size_t> starts;  // where each level begins, and the end
        std::vector<double> best;
        std::vector<State> chosen;
        double score = -1e300;
    };
    void record(Trace& to) { recording = &to; }
    // Leaves out the reading in which this byte of a token and the next one are one
    // character. Goes on from the trace of the same search without that restriction, and
    // gives up on what falls more than margin behind it. Only the score of the result is
    // meant to be used: the search ends where it is back on the traced path.
    void split(const int token, const int byte, const Trace& from, const double margin) {
        splitToken = token; splitByte = byte; resumed = &from; behind = margin;
    }
    SpanResult run(const Cancellation& cancel) {
        constexpr int Ring = Workspace::Ring;
        for (auto& b : buckets) b.clear();
        nodes.clear();
        std::array<double, Ring> best{}; best.fill(-1e300);
        const auto progress = [this](const Cursor& c) { return 4 * (c.token - begin) + c.pending.length; };
        const int last = 4 * (end - begin) + 3;
        double finalScore = -1e300; int finalNode = -1;
        // A character reaches at most two tokens and three pending bytes further.
        constexpr int Reach = 12;
        constexpr int Back = 2;  // states in a row; other readings may not have one at the first level
        const int resumeAt = resumed ? std::max(0, 4 * (splitToken - begin) - Reach) : 0;
        const int startLevel = std::max(0, resumeAt - Reach);
        if (startLevel == 0) {
            buckets[0].push_back({.score = 0.0, .key = 0, .parent = -1, .guide = 0, .bytes = {}, .ch = 0, .length = 0, .wild = false, .matched = false});
            best[0] = 0;
        }
        if (recording) { recording->kept.clear(); recording->starts.assign(static_cast<size_t>(last) + 2, 0); recording->best.assign(static_cast<size_t>(last) + 1, -1e300); recording->chosen.assign(static_cast<size_t>(last) + 1, {}); }
        std::vector<Trace::State> states;  // of each node, when recording
        int back = 0;
        for (int level = startLevel; level <= last; ++level) {
            if ((level & 255) == 0 && cancel && cancel->load()) return {};
            auto& bucket = buckets[level % Ring];
            if (recording) recording->starts[level + 1] = recording->starts[level];
            kept.clear();
            if (resumed && level < resumeAt) {
                kept.assign(resumed->kept.begin() + static_cast<ptrdiff_t>(resumed->starts[level]), resumed->kept.begin() + static_cast<ptrdiff_t>(resumed->starts[level + 1]));
                for (auto& h : kept) h.parent = -1;  // the nodes of the traced search are not here
            } else {
                if (resumed) std::erase_if(bucket, [floor = resumed->best[level] - behind](const Arrival& h) { return h.score < floor; });
                prune(bucket);
                for (const auto& h : bucket) kept.push_back(h.at(level, begin));
            }
            bucket.clear(); best[level % Ring] = -1e300;
            if (kept.empty()) continue;
            if (recording) { recording->kept.insert(recording->kept.end(), kept.begin(), kept.end()); recording->starts[level + 1] = recording->kept.size(); recording->best[level] = std::ranges::max(kept, {}, &Hyp::score).score; }
            if (resumed && resumed->chosen[level].level >= 0 && level >= 4 * (splitToken + 1 - begin)) {
                // From the same state on, the difference stays what it is now.
                const auto& mine = std::ranges::max(kept, {}, &Hyp::score); const auto& traced = resumed->chosen[level];
                back = mine.key == traced.key ? back + 1 : 0;
                if (back == Back) { SpanResult r; r.success = true; r.score = resumed->score - (traced.score - mine.score); return r; }
            }
            optionSets = 0;
            for (const auto& h : kept) {
                const int node = static_cast<int>(nodes.size());
                nodes.push_back({.parent = h.parent, .step = h.step, .matched = h.matched});
                if (recording) states.push_back({.score = h.score, .key = h.key, .level = level});
                const auto& [token, pending] = h.cursor;
                const double complete = h.score + endWord(t, h.lm);  // the last word ends with the span
                if (token == end && !pending.length) {
                    if (complete > finalScore) { finalScore = complete; finalNode = node; }
                    continue;
                }
                // At the end of the text a decoder reports pending bytes as replacement characters.
                if (atTextEnd && pending.length) {
                    const int replaced = perByte ? pending.length : 1;
                    bool flushed = token + replaced == end;
                    for (int k = token; flushed && k < end; ++k) flushed = tokens[k].length == 0;
                    if (flushed && complete > finalScore) { finalScore = complete; finalNode = node; }
                }
                expand(h, node, [&](const Cursor& cursor, const double score, const auto& make) {
                    const int to = progress(cursor);
                    if (to <= level || to > last) return;
                    auto& top = best[to % Ring];
                    if (score < top - PruneMargin) return;
                    top = std::max(top, score);
                    buckets[to % Ring].push_back(make());
                });
            }
        }
        if (recording) {
            recording->score = finalScore;
            for (int n = finalNode; n >= 0; n = nodes[n].parent) recording->chosen[states[n].level] = states[n];
        }
        if (finalNode < 0) return {};
        auto result = assemble(finalNode);
        result.score = finalScore;
        return result;
    }
private:
    std::vector<Hyp>& kept;
    std::vector<Node>& nodes;
    std::vector<OptionSet>& options;  // the first optionSets belong to the current level
    std::array<std::vector<Arrival>, Workspace::Ring>& buckets;
    const Tables& t;
    const Token* tokens;
    int begin, end, splitToken = -1, splitByte = 0;
    Trace* recording = nullptr;
    const Trace* resumed = nullptr;
    double behind = 0;
    bool atTextEnd, perByte;
    const QString& guide;
    size_t optionSets = 0;
    // Which characters may go on with the word being read: one bit for all that share their
    // low 12 bits. Few characters do, so this saves most look-ups in the word tree.
    std::array<quint64, 64> followers{};
    [[nodiscard]] bool follows(const char16_t ch) const { return followers[ch >> 6 & 63] >> (ch & 63) & 1; }
    static void prune(std::vector<Arrival>& bucket) {
        if (bucket.size() <= 1) return;
        // Cheap passes first: drop hopeless entries, then keep a few beams' worth before deduplication.
        double top = -1e300;
        for (const auto& h : bucket) top = std::max(top, h.score);
        std::erase_if(bucket, [top](const Arrival& h) { return h.score < top - PruneMargin; });
        constexpr auto better = [](const Arrival& a, const Arrival& b) { return a.score > b.score; };
        if (constexpr size_t Wide = 4 * static_cast<size_t>(Beam); bucket.size() > Wide) {
            std::ranges::nth_element(bucket, bucket.begin() + Wide, better);
            bucket.resize(Wide);
        }
        std::ranges::sort(bucket, [](const Arrival& a, const Arrival& b) { return a.key != b.key ? a.key < b.key : a.score > b.score; });
        bucket.erase(std::ranges::unique(bucket, [](const Arrival& a, const Arrival& b) { return a.key == b.key; }).begin(), bucket.end());
        if (bucket.size() > static_cast<size_t>(Beam)) {
            std::ranges::nth_element(bucket, bucket.begin() + Beam, better);
            bucket.resize(Beam);
        }
    }
    // Whether c fits at this position, and what comes of it.
    bool fit(const Cursor& from, const Choice& c, Option& o) const {
        Cursor cursor = from;
        return feed(cursor, c.bytes[0], tokens, end, perByte) && fitRest(cursor, c, o);
    }
    // The same after its first byte.
    bool fitRest(Cursor cursor, const Choice& c, Option& o) const {
        const bool starts = cursor.token == splitToken && cursor.pending.length == splitByte + 1;
        if (c.length > 1 && !feed(cursor, c.bytes[1], tokens, end, perByte)) return false;
        if (starts && ((cursor.token == splitToken && cursor.pending.length == splitByte + 2) || (cursor.token == splitToken + 1 && !cursor.pending.length))) return false;
        if (!viable(cursor, tokens, end, perByte)) return false;
        o.step = c; o.to = cursor; o.start = 0;
        static const double Rare = std::log(2e-5), Foreign = std::log(1e-7), Unmodelled = std::log(1e-4);
        if (c.wild) { o.kind = Option::Placeholder; o.score = Rare; }
        else if (const double p = punctuation(c.ch); p > 0) { o.kind = Option::AfterEnd; o.score = std::log(p); }
        else if (!isHan(c.ch)) { o.kind = Option::AfterEnd; o.score = Foreign; }
        else if (!t.model) { o.kind = Option::Flat; o.score = Unmodelled; }
        else {
            o.kind = Option::Word; o.start = t.rootChild[c.ch];
            o.score = o.start ? static_cast<double>(t.logMass[o.start]) : t.oovStart;
        }
        return true;
    }
    template <typename Sink> void take(const Hyp& h, const int node, const Option& o, Sink& sink) {
        const auto& c = o.step;
        const auto push = [&](const double s, const quint32 lm, const int g, const bool matched) {
            sink(o.to, s, [&] {
                return Arrival{.score = s, .key = Arrival::keyOf(o.to.pending, lm, g), .parent = node, .guide = g, .bytes = c.bytes, .ch = c.ch, .length = c.length, .wild = c.wild, .matched = matched};
            });
        };
        const int g = h.guide, size = static_cast<int>(guide.size());
        int match = -1;
        if (!guide.isEmpty() && !c.wild) {
            if (g < size && guide[g].unicode() == c.ch) match = 0;
            else if (g + 1 < size && guide[g + 1].unicode() == c.ch) match = 1;
            else if (g + 2 < size && guide[g + 2].unicode() == c.ch) match = 2;
        }
        const double ended = endWord(t, h.lm);
        // A character the guide asks for at the current position should not lose to an
        // unmatched punctuation mark or a rare-symbol penalty (Foreign / OOV), and an
        // unmatched lost character (which assemble() turns into UnknownMark) must not
        // form a fake dictionary word with its neighbours to outscore a real match.
        static const double GuidedFloor = std::log(0.003);
        const bool blockFakeWord = !guide.isEmpty() && match < 0 && o.kind == Option::Word
            && c.length == 2 && tokens[h.cursor.token].length == 0
            && !(o.to.token > h.cursor.token && tokens[o.to.token - 1].length > 0)
            && !(o.to.pending.length > 0 && o.to.token < end && tokens[o.to.token].length > 0)
            && (g >= size || guide[g].unicode() != LossyGbkRecovery::GuideGap);
        const auto withGuide = [&](const double score, const quint32 lm) {
            if (guide.isEmpty()) { push(score, lm, 0, false); return; }
            if (match >= 0) { push(score + GuideMatch - match * GuideSkip, lm, g + match + 1, true); return; }
            push(score, lm, std::min(g + 1, size), false);       // substitution
            push(score - GuideInsert, lm, g, false);              // insertion
        };
        // The cases of transitions().
        switch (o.kind) {
        // A placeholder stands for some rare character: it ends the current word and is a word of its own.
        case Option::Placeholder: withGuide(h.score + ended + o.score, Root); break;
        case Option::AfterEnd: withGuide(h.score + (ended + (match >= 0 ? std::max(o.score, GuidedFloor) : o.score)), Root); break;
        case Option::Flat: withGuide(h.score + o.score, Root); break;
        case Option::Word:
            if (!blockFakeWord && follows(c.ch))
                if (const auto m = t.child(h.lm, c.ch)) withGuide(h.score + (static_cast<double>(t.logMass[m]) - t.logMass[h.lm]), m);
            if (o.start) {
                const double startScore = o.score - t.logMass[Root];
                withGuide(h.score + (ended + (match == 0 ? std::max(startScore, GuidedFloor) : startScore)), blockFakeWord ? Root : o.start);
            } else withGuide(h.score + (ended + (match == 0 ? std::max(o.score, GuidedFloor) : o.score)), Root);
            break;
        }
    }
    const OptionSet& optionsAt(const Cursor& from) {
        // At one level the pending bytes decide the token as well.
        const auto key = from.pending.key();
        for (size_t k = 0; k < optionSets; ++k) if (options[k].key == key) return options[k];
        if (optionSets == options.size()) options.emplace_back();
        auto& set = options[optionSets++];
        set.key = key; set.before.clear(); set.after.clear();
        // Many characters share a first byte, and most of those bytes do not fit.
        enum : quint8 { Untried, Fails, Fits };
        std::array<quint8, 256> tried{};
        std::array<Cursor, 256> first;
        Option o;
        const auto add = [&](std::vector<Option>& to, const Choice& c) {
            const auto b = c.bytes[0];
            if (tried[b] == Untried) { first[b] = from; tried[b] = feed(first[b], b, tokens, end, perByte) ? Fits : Fails; }
            if (tried[b] == Fits && fitRest(first[b], c, o)) to.push_back(o);
        };
        const auto& [at, pending] = from;
        if (const auto& token = tokens[at]; token.length) {
            if (const quint8 f = token.bytes[pending.length]; f < 0x80) add(set.before, single(f));
            else for (const auto& candidate : t.byLead[f]) add(set.before, candidate);
            return set;
        }
        // In per-byte mode, flushing a 2- or 3-byte pending prefix consumes that many
        // replacement tokens before the next surviving ASCII or UTF-8 token. Keep the
        // unguided local search unchanged so recover() stays byte-identical.
        const int flush = !guide.isEmpty() && perByte && pending.length > 1 ? pending.length : 1;
        if (pending.length && at + flush < end && tokens[at + flush].length == 1) add(set.before, single(tokens[at + flush].bytes[0]));
        for (const auto& candidate : t.unknownContext) add(set.before, candidate);
        if (at + flush < end && tokens[at + flush].length) {
            const quint8 f = tokens[at + flush].bytes[0];
            for (const auto& candidate : t.byTrail[f]) add(set.after, candidate);
            for (const auto& candidate : t.byLead[f]) add(set.after, candidate);
        }
        if (at + flush + 1 < end && tokens[at + flush + 1].length)
            for (const auto& candidate : t.byTrail[tokens[at + flush + 1].bytes[0]]) add(set.after, candidate);
        return set;
    }
    template <typename Sink> void expand(const Hyp& h, const int node, Sink&& sink) {
        const int at = h.cursor.token;
        if (at >= end) return;
        const auto& set = optionsAt(h.cursor);
        followers.fill(0);
        if (h.lm != Root)
            for (auto k = t.firstChild[h.lm], stop = k + t.childCount[h.lm]; k < stop; ++k) followers[t.nodeChar[k] >> 6 & 63] |= quint64{1} << (t.nodeChar[k] & 63);
        for (const auto& o : set.before) take(h, node, o, sink);
        if (tokens[at].length) return;
        Option own;
        if (h.lm != Root) {
            const auto first = t.byMass.begin() + t.firstChild[h.lm];
            for (auto it = first, last = first + std::min<int>(Continuations, t.childCount[h.lm]); it != last; ++it) {
                const char16_t ch = t.nodeChar[*it];
                if (const auto bytes = t.bytesOf[ch]; bytes && fit(h.cursor, pair(bytes, ch), own)) take(h, node, own, sink);
            }
        }
        for (const auto& o : set.after) take(h, node, o, sink);
        for (int k = 0; k < 3 && h.guide + k < guide.size(); ++k) {
            const char16_t ch = guide[h.guide + k].unicode();
            if (const auto bytes = t.bytesOf[ch]; bytes && fit(h.cursor, pair(bytes, ch), own)) take(h, node, own, sink);
        }
    }
    [[nodiscard]] SpanResult assemble(const int node) const {
        std::vector<const Node*> path;
        for (int n = node; n >= 0 && nodes[n].step.length; n = nodes[n].parent) path.push_back(&nodes[n]);
        std::ranges::reverse(path);
        // Which generated bytes survived: those that form valid UTF-8 sequences.
        std::vector<quint8> bytes;
        for (const auto* n : path) for (int k = 0; k < n->step.length; ++k) bytes.push_back(n->step.bytes[k]);
        std::vector known(bytes.size(), false);
        for (size_t i = 0; i < bytes.size();) {
            const int need = bytes[i] < 0x80 ? 0 : trailCount(bytes[i]);
            if (need < 0) { ++i; continue; }
            size_t k = 1;
            while (static_cast<int>(k) <= need && i + k < bytes.size() && continues(&bytes[i], static_cast<int>(k), bytes[i + k])) ++k;
            if (static_cast<int>(k) == need + 1) { for (size_t q = 0; q < k; ++q) known[i + q] = true; i += k; }
            else i += std::max<size_t>(1, k);
        }
        SpanResult r; r.success = true;
        r.bytes = QByteArray(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
        size_t at = 0;
        for (const auto* n : path) {
            const auto& s = n->step;
            int survived = 0;
            for (int k = 0; k < s.length; ++k) survived += known[at + k];
            at += s.length;
            CharEvidence e;
            char16_t ch = s.ch;
            if (s.length == 1 || survived == 2) e = CharEvidence::Exact;
            else if (survived == 1) e = CharEvidence::Partial;
            else e = n->matched ? CharEvidence::Guided : CharEvidence::Unknown;
            if (s.wild && e != CharEvidence::Unknown) {
                // A placeholder whose bytes happen to survive is no longer a placeholder.
                ch = s.length == 2 ? t.gbkChar(s.bytes[0], s.bytes[1]) : s.ch;
                if (!ch || e == CharEvidence::Partial) { ch = LossyGbkRecovery::UnknownMark; e = CharEvidence::Unknown; }
            }
            if (e == CharEvidence::Unknown) ch = LossyGbkRecovery::UnknownMark;
            r.text += QChar(ch); r.evidence += static_cast<char>(e);
            r.guessed += static_cast<char>(e == CharEvidence::Partial && !n->matched);
        }
        if (!guide.isEmpty()) {
            int matched = 0;
            for (const auto* n : path) matched += n->matched;
            r.guideRejected = std::max(0, static_cast<int>(guide.size() - guide.count(QChar(LossyGbkRecovery::GuideGap))) - matched);
        }
        return r;
    }
};
// ASCII bytes below 0x40 are never GBK trail bytes and end any pending UTF-8
// sequence, so they split the text into spans that can be solved independently.
bool boundary(const Token& t) { return t.length == 1 && t.bytes[0] < 0x40; }
struct Job { int begin, end; bool atTextEnd; };
LossyRecovery combine(const std::vector<qsizetype>& offsets, const std::vector<Job>& jobs, const QList<SpanResult>& results) {
    LossyRecovery r;
    r.success = true;
    for (qsizetype k = 0; k < results.size(); ++k) {
        const auto& s = results[k];
        if (!s.success) { r.success = false; return r; }
        int tokenBegin = jobs[k].begin;
        qsizetype textBegin = 0;
        for (const auto& [tokenEnd, textEnd] : s.pieces) {
            r.spans.append({.damagedBegin = offsets[tokenBegin], .damagedEnd = offsets[tokenEnd], .textBegin = r.text.size() + textBegin, .textEnd = r.text.size() + textEnd});
            tokenBegin = tokenEnd; textBegin = textEnd;
        }
        r.text += s.text; r.evidence += s.evidence; r.guessed += s.guessed; r.bytes += s.bytes; r.guideRejected += s.guideRejected;
    }
    r.count();
    return r;
}
}
void LossyRecovery::count() {
    exact = static_cast<int>(evidence.count(static_cast<char>(CharEvidence::Exact)));
    partial = static_cast<int>(evidence.count(static_cast<char>(CharEvidence::Partial)));
    guided = static_cast<int>(std::ranges::count_if(evidence, [](const char e) { return filledByAi(static_cast<CharEvidence>(e)); }));
    unknown = static_cast<int>(evidence.count(static_cast<char>(CharEvidence::Unknown)));
}
bool LossyGbkRecovery::modelAvailable() { return tables().model; }
bool LossyGbkRecovery::applicable(const QString& damaged) {
    qsizetype replacement = 0, debris = 0, cjk = 0;
    // Bytes of the current run of non-ASCII text; every replacement mark stands for at least one.
    qsizetype runBytes = 0;
    qsizetype strayTrails = 0, plainLetters = 0;
    qsizetype wordSpaces = 0, survivors = 0, chineseLeads = 0, asciiStops = 0;
    const qsizetype n = damaged.size();
    const auto nonAsciiAt = [&](const qsizetype i) { return i >= 0 && i < n && damaged[i].unicode() >= 0x80; };
    for (qsizetype i = 0; i < n; ++i) {
        const auto u = damaged[i].unicode();
        if (u >= 0x80) {
            if (u == 0xfffd) ++replacement;
            else if (u < 0x800) {
                ++debris;
                ++survivors;
                // Two bytes that survived as one character. Hangul uses lead bytes B0..C8 only, so
                // C9..DF at the start of a run, or before a byte that cannot be a lead, is not Korean.
                const int first = 0xc0 | (u >> 6), second = 0x80 | (u & 0x3f);
                if (first >= 0xc9 && (runBytes == 0 || second <= 0xaf)) ++chineseLeads;
            } else if (u >= 0x3000 && u <= 0x9fff) ++cjk;
            runBytes += u == 0xfffd ? 1 : u < 0x800 ? 2 : damaged[i].isSurrogate() ? 2 : 3;
            continue;
        }
        const bool left = nonAsciiAt(i - 1), right = nonAsciiAt(i + 1);
        const bool lineEnd = i + 1 == n || damaged[i + 1] == '\n' || damaged[i + 1] == '\r';
        if (u >= 0x40 && u <= 0x7e && left && (right || lineEnd)) {
            // Common GBK characters are two high bytes, so a letter in Chinese text follows an even
            // number of them. After an odd number it is the second byte of a Big5 or Shift-JIS character.
            ++(runBytes % 2 ? strayTrails : plainLetters);
        } else if (u == ' ' && left && right) ++wordSpaces;
        else if ((u == '.' || u == ',' || u == '!' || u == '?') && left) ++asciiStops;
        runBytes = 0;
    }
    // A stray replacement character inside ordinary Chinese text is a hole, not this pattern.
    if (!(replacement >= 4 && replacement * 8 >= n && debris > cjk)) return false;
    const qsizetype tokens = replacement + debris;
    if (strayTrails >= 2 && strayTrails > plainLetters && strayTrails * 16 >= tokens) return false;
    // Spaces alone do not mean Korean: poems, name lists and tables have them too. Short texts
    // without evidence either way stay possible.
    if (wordSpaces >= 2 && wordSpaces * 16 >= tokens && chineseLeads == 0 && (asciiStops > 0 || survivors >= 12)) return false;
    return true;
}
namespace {
QList<qsizetype> findDoubtful(const LossyRecovery& r, const Cancellation& cancel);
void refinePartials(LossyRecovery& r, const Tables& t, const Cancellation& cancel);
}
LossyRecovery LossyGbkRecovery::recover(const QString& damaged, const Cancellation& cancel, const std::function<void(double)>& progress, const bool findDoubts) {
    std::vector<Token> tokens; std::vector<qsizetype> offsets;
    if (!tokenize(damaged, tokens, offsets)) return {};
    const auto& t = tables();
    // Group independent spans into jobs of a few thousand tokens for the thread pool.
    std::vector<Job> jobs;
    const int n = static_cast<int>(tokens.size());
    for (int start = 0, i = 0; i < n; ++i) {
        // The first job also decides the replacement convention and is solved twice: keep it short.
        if (const int size = jobs.empty() ? 512 : 2048; (boundary(tokens[i]) && i + 1 - start >= size) || i == n - 1) { jobs.push_back({.begin = start, .end = i + 1, .atTextEnd = i == n - 1}); start = i + 1; }
    }
    std::atomic<qint64> done{0};
    Workspaces workspaces;
    const auto solve = [&](const Job& job, const bool perByte) {
        // Solve each boundary-delimited span separately; the model context restarts there anyway.
        SpanResult combined; combined.success = true; combined.score = 0;
        const Workspaces::Loan memory(workspaces);
        for (int s = job.begin, i = job.begin; i < job.end; ++i) {
            if (!boundary(tokens[i]) && i != job.end - 1) continue;
            const QString none;
            Search search(memory, t, tokens, s, i + 1, job.atTextEnd && i == job.end - 1, none, perByte);
            const auto r = search.run(cancel);
            if (!r.success) { combined.success = false; return combined; }
            combined.text += r.text; combined.evidence += r.evidence; combined.bytes += r.bytes; combined.score += r.score;
            combined.pieces.emplace_back(i + 1, combined.text.size());
            s = i + 1;
        }
        return combined;
    };
    if (jobs.empty()) return {};
    // O(N) physical pre-check: between two ASCII < 0x40 boundaries (which can never
    // be GBK trail bytes), any span without 0x40..0x7F ASCII has an exact even byte
    // count under PerByte GBK. An odd byte sum proves MaximalSubpart immediately.
    // When every span is even, sum the log-likelihood penalty against MaximalSubpart
    // across distinct clean damaged spans: under MaximalSubpart each U+FFFD merges an
    // extra byte with probability ~0.035, so a span with r replacements has even parity
    // with probability 0.5 * (1 + (1 - 2*0.035)^r). Deduplicating spans prevents
    // repeated identical lines from inflating the evidence.
    bool physicallyPerByte = true;
    double parityLogPrior = 0.0;
    {
        constexpr double MergeRate = 0.035;
        QSet<QByteArray> seenSpans;
        QByteArray spanKey;
        int spanBytes = 0, spanReplacements = 0;
        bool hasHighAscii = false;
        const auto checkSpan = [&]() {
            if (spanReplacements > 0 && !hasHighAscii) {
                if ((spanBytes & 1) != 0) {
                    physicallyPerByte = false;
                } else if (!seenSpans.contains(spanKey)) {
                    seenSpans.insert(spanKey);
                    const double pEven = 0.5 * (1.0 + std::pow(1.0 - 2.0 * MergeRate, spanReplacements));
                    parityLogPrior += -std::log(pEven);
                }
            }
            spanBytes = 0; spanReplacements = 0; hasHighAscii = false; spanKey.clear();
        };
        for (const auto& tok : tokens) {
            if (boundary(tok)) {
                checkSpan();
            } else if (tok.length == 0) {
                ++spanBytes; ++spanReplacements;
                spanKey.append('\0');
            } else if (tok.length == 1 && tok.bytes[0] < 0x80) {
                ++spanBytes; hasHighAscii = true;
            } else {
                spanBytes += tok.length;
                spanKey.append(reinterpret_cast<const char*>(tok.bytes.data()), tok.length);
            }
        }
        checkSpan();
    }
    QThreadPool pool;
    pool.setMaxThreadCount(workerThreads());
    const auto runAll = [&](const bool perByte, const bool reportProgress) {
        done.store(0);
        return QtConcurrent::blockingMapped<QList<SpanResult>>(&pool, jobs.begin(), jobs.end(), [&](const Job& job) {
            auto r = solve(job, perByte);
            const auto total = done.fetch_add(job.end - job.begin) + (job.end - job.begin);
            if (reportProgress && progress) progress(static_cast<double>(total) / std::max(1, n));
            return r;
        });
    };
    const auto allSucceeded = [](const QList<SpanResult>& list) {
        return std::ranges::all_of(list, [](const SpanResult& s) { return s.success; });
    };
    const auto totalScore = [](const QList<SpanResult>& list) {
        double sum = 0.0;
        for (const auto& s : list) sum += s.score;
        return sum;
    };
    const auto totalBytes = [](const QList<SpanResult>& list) {
        qsizetype sum = 0;
        for (const auto& s : list) sum += s.bytes.size();
        return sum;
    };

    bool usePerByte = false;
    QList<SpanResult> results;
    if (physicallyPerByte) {
        auto perByteResults = runAll(true, true);
        if (cancel && cancel->load()) { LossyRecovery r; r.cancelled = true; return r; }
        if (allSucceeded(perByteResults)) {
            // If many distinct clean damaged spans all have even byte parity (p < 1e-4 under
            // MaximalSubpart), PerByte is physically proven; this also prevents rare GBK chars
            // with ASCII trail bytes (e.g. 長 = 0xE9 0x4C) from letting MaximalSubpart cheat.
            constexpr double DecisiveParityPrior = 9.2;
            if (parityLogPrior >= DecisiveParityPrior) {
                usePerByte = true;
                results = std::move(perByteResults);
            } else {
                // Short texts can happen to have an even number of merged bytes under
                // MaximalSubpart. Probe up to the first two jobs with both the per-byte
                // merge prior and the accumulated parity likelihood.
                const size_t probeCount = std::min<size_t>(jobs.size(), 2);
                const std::vector<Job> probeJobs(jobs.begin(), jobs.begin() + static_cast<ptrdiff_t>(probeCount));
                auto subpartProbe = QtConcurrent::blockingMapped<QList<SpanResult>>(&pool, probeJobs.begin(), probeJobs.end(), [&](const Job& job) {
                    return solve(job, false);
                });
                if (cancel && cancel->load()) { LossyRecovery r; r.cancelled = true; return r; }
                const QList<SpanResult> perByteProbe = perByteResults.mid(0, static_cast<qsizetype>(probeCount));
                constexpr double MergeLogPrior = 3.2;
                const qsizetype extraBytes = std::max<qsizetype>(0, totalBytes(subpartProbe) - totalBytes(perByteProbe));
                usePerByte = !allSucceeded(subpartProbe)
                          || totalScore(perByteProbe) >= totalScore(subpartProbe) - MergeLogPrior * static_cast<double>(extraBytes) - parityLogPrior;
                if (usePerByte) {
                    results = std::move(perByteResults);
                } else if (probeCount == jobs.size()) {
                    results = std::move(subpartProbe);
                } else {
                    results = runAll(false, true);
                    if (cancel && cancel->load()) { LossyRecovery r; r.cancelled = true; return r; }
                }
            }
        } else {
            results = runAll(false, true);
            if (cancel && cancel->load()) { LossyRecovery r; r.cancelled = true; return r; }
        }
    } else {
        results = runAll(false, true);
        if (cancel && cancel->load()) { LossyRecovery r; r.cancelled = true; return r; }
    }
    auto r = combine(offsets, jobs, results);
    r.replacement = usePerByte ? Utf8Replacement::PerByte : Utf8Replacement::MaximalSubpart;
    if (!r.success) return r;
    r.source = damaged;
    r.guessed.clear();  // there was no guide
    if (findDoubts) r.doubtful = findDoubtful(r, cancel);
    if (cancel && cancel->load()) { LossyRecovery stopped; stopped.cancelled = true; return stopped; }
    refinePartials(r, t, cancel);
    if (cancel && cancel->load()) { LossyRecovery stopped; stopped.cancelled = true; return stopped; }
    return r;
}
namespace {
// Where each byte of a reconstruction stands in the damaged text.
struct Layout {
    std::vector<qsizetype> byteOf;  // of each character, and the end
    std::vector<int> token, within;  // of each byte: its token, and which byte of the token it is
    std::vector<qsizetype> offsets;  // of each token in the damaged text, and the end
    std::vector<Token> tokens;
    bool ok = false;
};
Layout layoutOf(const LossyRecovery& r) {
    Layout l;
    if (r.evidence.size() != r.text.size() || !tokenize(r.source, l.tokens, l.offsets)) return l;
    l.byteOf.push_back(0);
    for (const QChar c : r.text) l.byteOf.push_back(l.byteOf.back() + (c.unicode() < 0x80 ? 1 : 2));
    const auto size = r.bytes.size();
    if (l.byteOf.back() != size) return l;
    const auto* b = reinterpret_cast<const quint8*>(r.bytes.constData());
    const bool perByte = r.replacement == Utf8Replacement::PerByte;
    int token = 0;
    for (qsizetype at = 0; at < size;) {
        const int need = b[at] < 0x80 ? 0 : trailCount(b[at]);
        int k = 1;
        while (k <= need && at + k < size && continues(b + at, k, b[at + k])) ++k;
        const bool apart = perByte && need > 0 && k != need + 1;
        for (int q = 0; q < k; ++q) { l.token.push_back(token + (apart ? q : 0)); l.within.push_back(apart ? 0 : q); }
        token += apart ? k : 1;
        at += k;
    }
    l.ok = token == static_cast<int>(l.tokens.size());
    return l;
}
// Where both bytes of a character survived in one letter of the damaged text.
bool inOneLetter(const LossyRecovery& r, const Layout& l, const qsizetype i) {
    if (static_cast<CharEvidence>(r.evidence.at(i)) != CharEvidence::Exact || r.text[i].unicode() < 0x80) return false;
    const auto at = static_cast<size_t>(l.byteOf[i]);
    return l.token[at] == l.token[at + 1] && l.tokens[l.token[at]].length;
}
// The best other reading of a letter may score this much less than the chosen one before the
// choice counts as safe. Measured on 13 documents: 4 % of the certain characters are below
// it, a third of those are wrong, and they are half of all wrong ones.
constexpr double DoubtMargin = 3.7;
constexpr double GiveUp = 5.0;
// Letters read as one character that could as well be the end of one and the start of the next.
QList<qsizetype> findDoubtful(const LossyRecovery& r, const Cancellation& cancel) {
    // With one mark per byte the number of lost bytes is known, so nothing can shift.
    if (r.replacement == Utf8Replacement::PerByte) return {};
    const auto l = layoutOf(r);
    if (!l.ok) return {};
    const auto n = r.text.size();
    const auto exact = [&](const qsizetype i) { return static_cast<CharEvidence>(r.evidence.at(i)) == CharEvidence::Exact; };
    // Characters whose reading cannot shift: ASCII, and two or more intact characters in a row.
    const auto solid = [&](const qsizetype i) {
        return exact(i) && (r.text[i].unicode() < 0x80 || (i > 0 && exact(i - 1)) || (i + 1 < n && exact(i + 1)));
    };
    const auto starts = [&](const qsizetype i) { return i == n || l.within[l.byteOf[i]] == 0; };
    struct Window { qsizetype begin, end; std::vector<qsizetype> asked; };
    std::vector<Window> windows;
    for (qsizetype i = 0; i < n; ++i) {
        if (solid(i) || !inOneLetter(r, l, i)) continue;
        if (!windows.empty() && i < windows.back().end) { windows.back().asked.push_back(i); continue; }
        auto a = i, z = i + 1;
        while (a > 0 && !solid(a - 1)) --a;
        while (z < n && !solid(z)) ++z;
        // Some of the intact characters around it are context for the word model.
        constexpr int Context = 6;
        for (int k = 0; k < Context && a > 0 && solid(a - 1) && r.text[a - 1].unicode() >= 0x80; ++k) --a;
        for (int k = 0; k < Context && z < n && solid(z) && r.text[z].unicode() >= 0x80; ++k) ++z;
        while (!starts(a)) --a;
        while (!starts(z)) ++z;
        windows.push_back({.begin = a, .end = z, .asked = {i}});
    }
    Workspaces workspaces;
    QThreadPool pool;
    pool.setMaxThreadCount(workerThreads());
    const auto found = QtConcurrent::blockingMapped<QList<QList<qsizetype>>>(&pool, windows.begin(), windows.end(), [&](const Window& w) {
        const QString none;
        const int from = l.token[l.byteOf[w.begin]], to = w.end == n ? static_cast<int>(l.tokens.size()) : l.token[l.byteOf[w.end]];
        const Workspaces::Loan memory(workspaces);
        Search::Trace trace;
        Search first(memory, tables(), l.tokens, from, to, w.end == n, none, false);
        first.record(trace);
        const auto chosen = first.run(cancel);
        QList<qsizetype> out;
        if (!chosen.success) return out;
        for (const auto i : w.asked) {
            const auto at = static_cast<size_t>(l.byteOf[i]);
            Search search(memory, tables(), l.tokens, from, to, w.end == n, none, false);
            search.split(l.token[at], l.within[at], trace, GiveUp);
            if (const auto other = search.run(cancel); other.success && chosen.score - other.score < DoubtMargin) out.append(l.offsets[l.token[at]]);
        }
        return out;
    });
    QList<qsizetype> all;
    for (const auto& part : found) all += part;
    return cancel && cancel->load() ? QList<qsizetype>() : all;
}
// Exact Viterbi + cross-word character 2-gram refinement over contiguous non-Unknown
// spans containing Partial (1-surviving-byte) characters. Removes Beam=8 right-context
// truncation and scores word boundaries using zh_char2.bin while verifying every edited
// span against lossyUtf8() so physical byte reproduction remains 100% invariant.
void refinePartials(LossyRecovery& r, const Tables& t, const Cancellation& cancel) {
    if (!r.success || !t.model || r.partial <= 0 || r.text.size() != r.evidence.size() || r.spans.isEmpty()) return;
    const qsizetype n = r.text.size();
    std::vector<qsizetype> byteOf(static_cast<size_t>(n) + 1, 0);
    for (qsizetype i = 0; i < n; ++i)
        byteOf[static_cast<size_t>(i) + 1] = byteOf[static_cast<size_t>(i)] + (r.text[i].unicode() < 0x80 ? 1 : 2);
    if (byteOf.back() != r.bytes.size()) return;

    const QByteArray origBytes = r.bytes;
    const auto* rawBytes = reinterpret_cast<const quint8*>(origBytes.constData());
    const qsizetype byteSize = origBytes.size();
    std::vector<quint8> known(static_cast<size_t>(byteSize), 0);
    for (qsizetype i = 0; i < byteSize;) {
        const int need = rawBytes[i] < 0x80 ? 0 : trailCount(rawBytes[i]);
        if (need < 0) { ++i; continue; }
        qsizetype k = 1;
        while (k <= need && i + k < byteSize && continues(rawBytes + i, static_cast<int>(k), rawBytes[i + k])) ++k;
        if (k == need + 1) {
            for (qsizetype q = 0; q < k; ++q) known[static_cast<size_t>(i + q)] = 1;
            i += k;
        } else {
            i += std::max<qsizetype>(1, k);
        }
    }

    // Collect disjoint windows of non-Unknown characters around Partial positions,
    // splitting on runs of >= 16 Exact characters while keeping up to 8 Exact chars of context.
    struct Window { qsizetype beg, end; };
    std::vector<Window> windows;
    constexpr qsizetype Context = 8;
    constexpr qsizetype SplitExact = 16;
    for (qsizetype i = 0; i < n;) {
        if (static_cast<CharEvidence>(r.evidence.at(i)) == CharEvidence::Unknown || r.text[i] == QChar(LossyGbkRecovery::UnknownMark)) {
            ++i; continue;
        }
        qsizetype j = i;
        bool hasPartial = false;
        while (j < n && static_cast<CharEvidence>(r.evidence.at(j)) != CharEvidence::Unknown && r.text[j] != QChar(LossyGbkRecovery::UnknownMark)) {
            if (static_cast<CharEvidence>(r.evidence.at(j)) == CharEvidence::Partial) hasPartial = true;
            ++j;
        }
        if (hasPartial) {
            qsizetype wBeg = i;
            qsizetype lastPartial = -1;
            for (qsizetype k = i; k < j; ++k) {
                if (static_cast<CharEvidence>(r.evidence.at(k)) == CharEvidence::Partial) {
                    if (lastPartial < 0) wBeg = std::max(i, k - Context);
                    lastPartial = k;
                } else if (lastPartial >= 0 && k - lastPartial >= SplitExact) {
                    windows.push_back({.beg = wBeg, .end = std::min(j, lastPartial + 1 + Context)});
                    lastPartial = -1;
                }
            }
            if (lastPartial >= 0) windows.push_back({.beg = wBeg, .end = std::min(j, lastPartial + 1 + Context)});
        }
        i = j;
    }
    if (windows.empty()) return;

    constexpr double Char2Weight = 0.7;
    constexpr size_t MaxPrevChars = 32;
    constexpr size_t MaxStates = 128;
    static const double ForeignScore = std::log(1e-7);

    struct Node { int parent; char16_t ch; };
    struct Live { double score; quint32 lm; char16_t prev; int node; };
    struct Arrival {
        double score; quint64 key; quint32 lm; char16_t prev; int parent; char16_t ch;
    };
    struct EndByPrev { char16_t prev; double score; int node; };

    std::vector<Node> nodes;
    std::vector<Live> live;
    std::vector<Arrival> arrivals;
    std::vector<EndByPrev> endByPrev;
    std::vector<char16_t> cands;
    std::vector<quint8> inCand(65536, 0);
    std::vector<char16_t> decoded;
    std::vector<std::pair<qsizetype, char16_t>> changed;

    for (const auto& [wBeg, wEnd] : windows) {
        if (cancel && cancel->load()) return;
        nodes.clear();
        nodes.push_back({.parent = -1, .ch = 0});
        live.clear();
        live.push_back({.score = 0.0, .lm = Root, .prev = 0, .node = 0});

        for (qsizetype pos = wBeg; pos < wEnd; ++pos) {
            cands.clear();
            const char16_t origCh = r.text[pos].unicode();
            const bool isPartial = static_cast<CharEvidence>(r.evidence.at(pos)) == CharEvidence::Partial;
            const qsizetype bAt = byteOf[static_cast<size_t>(pos)];
            if (isPartial && byteOf[static_cast<size_t>(pos) + 1] - bAt == 2
                && known[static_cast<size_t>(bAt)] != known[static_cast<size_t>(bAt) + 1]) {
                const bool leadKnown = known[static_cast<size_t>(bAt)] != 0;
                const bool perByte = r.replacement == Utf8Replacement::PerByte;
                const bool fixedRight = leadKnown && bAt + 2 < byteSize && !known[static_cast<size_t>(bAt + 2)]
                    && (pos + 1 >= n || static_cast<CharEvidence>(r.evidence.at(pos + 1)) != CharEvidence::Partial);
                const bool fixedLeft = !leadKnown && bAt > 0 && !known[static_cast<size_t>(bAt - 1)]
                    && (pos == 0 || static_cast<CharEvidence>(r.evidence.at(pos - 1)) != CharEvidence::Partial);
                const auto& pool = leadKnown ? t.byLead[rawBytes[bAt]] : t.byTrail[rawBytes[bAt + 1]];
                bool hasOrig = false;
                for (const auto& c : pool) {
                    if (c.ch == LossyGbkRecovery::UnknownMark) continue;
                    if (leadKnown) {
                        const quint8 tr = c.bytes[1];
                        if (tr < 0x80) continue;
                        if (fixedRight) {
                            const int need = trailCount(tr);
                            if (need > 0) {
                                // A 2-byte UTF-8 lead (0xC2..0xDF) before an Unknown slot would combine
                                // with both literal □ (0xA1 0xF5) and the ~60% of GBK characters starting
                                // with 0x81..0xBF, breaking deep-guess fills and garbled(text) invariance.
                                if (continues(&tr, 1, 0xA1) && (!perByte || need == 1)) continue;
                                if (continues(&tr, 1, rawBytes[bAt + 2])) {
                                    if (!perByte || need == 1) continue;
                                    if (need == 2 && bAt + 3 < byteSize && !known[static_cast<size_t>(bAt + 3)]) {
                                        const quint8 pair2[2] = {tr, rawBytes[bAt + 2]};
                                        if (continues(pair2, 2, rawBytes[bAt + 3])) continue;
                                    }
                                }
                            }
                        }
                    } else if (fixedLeft) {
                        const quint8 ld = c.bytes[0];
                        const quint8 prev1 = rawBytes[bAt - 1];
                        if (const int need1 = trailCount(prev1); need1 > 0 && continues(&prev1, 1, ld)) {
                            if (!perByte || need1 == 1) continue;
                        }
                        if (bAt >= 2 && !known[static_cast<size_t>(bAt - 2)]) {
                            const quint8 prev2 = rawBytes[bAt - 2];
                            if (trailCount(prev2) == 2 && continues(&prev2, 1, prev1)) {
                                const quint8 pair2[2] = {prev2, prev1};
                                if (continues(pair2, 2, ld)) continue;
                            }
                        }
                    }
                    cands.push_back(c.ch);
                    if (c.ch == origCh) hasOrig = true;
                }
                if (!hasOrig) cands.push_back(origCh);
            } else {
                cands.push_back(origCh);
            }

            // Group best word-end score by previous character.
            endByPrev.clear();
            for (const auto& st : live) {
                const double es = st.score + endWord(t, st.lm);
                endByPrev.push_back({.prev = st.prev, .score = es, .node = st.node});
            }
            std::ranges::sort(endByPrev, [](const EndByPrev& a, const EndByPrev& b) {
                return a.prev != b.prev ? a.prev < b.prev : a.score > b.score;
            });
            endByPrev.erase(std::ranges::unique(endByPrev, [](const EndByPrev& a, const EndByPrev& b) {
                return a.prev == b.prev;
            }).begin(), endByPrev.end());
            if (endByPrev.size() > MaxPrevChars) {
                std::ranges::nth_element(endByPrev, endByPrev.begin() + MaxPrevChars, [](const EndByPrev& a, const EndByPrev& b) {
                    return a.score != b.score ? a.score > b.score : a.prev < b.prev;
                });
                endByPrev.resize(MaxPrevChars);
            }

            arrivals.clear();
            for (const char16_t ch : cands) {
                inCand[ch] = 1;
                double startScore = 0.0;
                quint32 newLm = Root;
                if (const double p = punctuation(ch); p > 0.0) {
                    startScore = std::log(p);
                } else if (!isHan(ch)) {
                    startScore = ForeignScore;
                } else if (const quint32 rc = t.rootChild[ch]) {
                    startScore = static_cast<double>(t.logMass[rc]) - t.logMass[Root];
                    newLm = rc;
                } else {
                    startScore = t.oovStart;
                }
                double bestSc = -1e300;
                int bestParent = -1;
                for (const auto& ep : endByPrev) {
                    double sc = ep.score + startScore;
                    if (t.char2Model && ep.prev != 0) sc += Char2Weight * static_cast<double>(t.charBigramPmi(ep.prev, ch));
                    if (sc > bestSc) { bestSc = sc; bestParent = ep.node; }
                }
                if (bestParent >= 0) {
                    const quint64 key = (static_cast<quint64>(newLm) << 16) | ch;
                    arrivals.push_back({.score = bestSc, .key = key, .lm = newLm, .prev = ch, .parent = bestParent, .ch = ch});
                }
            }

            // Word continuations inside zh_wordlm trie.
            for (const auto& st : live) {
                if (st.lm == Root) continue;
                const quint16 cc = t.childCount[st.lm];
                if (!cc) continue;
                if (static_cast<size_t>(cc) <= cands.size() * 2) {
                    const quint32 first = t.firstChild[st.lm];
                    for (quint32 idx = first, stop = first + cc; idx < stop; ++idx) {
                        const char16_t ch = t.nodeChar[idx];
                        if (!inCand[ch]) continue;
                        const double sc = st.score + (static_cast<double>(t.logMass[idx]) - t.logMass[st.lm]);
                        const quint64 key = (static_cast<quint64>(idx) << 16) | ch;
                        arrivals.push_back({.score = sc, .key = key, .lm = idx, .prev = ch, .parent = st.node, .ch = ch});
                    }
                } else {
                    for (const char16_t ch : cands) {
                        if (!isHan(ch)) continue;
                        if (const quint32 m = t.child(st.lm, ch)) {
                            const double sc = st.score + (static_cast<double>(t.logMass[m]) - t.logMass[st.lm]);
                            const quint64 key = (static_cast<quint64>(m) << 16) | ch;
                            arrivals.push_back({.score = sc, .key = key, .lm = m, .prev = ch, .parent = st.node, .ch = ch});
                        }
                    }
                }
            }
            for (const char16_t ch : cands) inCand[ch] = 0;

            std::ranges::sort(arrivals, [](const Arrival& a, const Arrival& b) {
                return a.key != b.key ? a.key < b.key : a.score > b.score;
            });
            arrivals.erase(std::ranges::unique(arrivals, [](const Arrival& a, const Arrival& b) {
                return a.key == b.key;
            }).begin(), arrivals.end());
            if (arrivals.size() > MaxStates) {
                std::ranges::nth_element(arrivals, arrivals.begin() + MaxStates, [](const Arrival& a, const Arrival& b) {
                    return a.score != b.score ? a.score > b.score : a.key < b.key;
                });
                arrivals.resize(MaxStates);
            }

            live.clear();
            for (const auto& a : arrivals) {
                const int nid = static_cast<int>(nodes.size());
                nodes.push_back({.parent = a.parent, .ch = a.ch});
                live.push_back({.score = a.score, .lm = a.lm, .prev = a.prev, .node = nid});
            }
        }

        if (live.empty()) continue;
        double bestFinal = -1e300;
        int bestNode = -1;
        for (const auto& st : live) {
            const double es = st.score + endWord(t, st.lm);
            if (es > bestFinal) { bestFinal = es; bestNode = st.node; }
        }
        if (bestNode < 0) continue;

        const qsizetype wLen = wEnd - wBeg;
        decoded.resize(static_cast<size_t>(wLen));
        int cur = bestNode;
        for (qsizetype k = wLen; k-- > 0 && cur > 0;) {
            decoded[static_cast<size_t>(k)] = nodes[static_cast<size_t>(cur)].ch;
            cur = nodes[static_cast<size_t>(cur)].parent;
        }
        if (cur != 0) continue;

        changed.clear();
        for (qsizetype k = 0; k < wLen; ++k) {
            const qsizetype pos = wBeg + k;
            if (static_cast<CharEvidence>(r.evidence.at(pos)) != CharEvidence::Partial) continue;
            const char16_t ch = decoded[static_cast<size_t>(k)];
            if (ch != r.text[pos].unicode() && t.bytesOf[ch] != 0) changed.emplace_back(pos, ch);
        }
        if (changed.empty()) continue;

        // Validate against exact lossyUtf8() over the minimal covering span range in r.spans.
        const qsizetype firstPos = changed.front().first;
        const qsizetype lastPos = changed.back().first;
        auto itLo = std::ranges::upper_bound(r.spans, firstPos, {}, &LossySpan::textEnd);
        if (itLo == r.spans.end()) continue;
        auto itHi = std::ranges::upper_bound(r.spans, lastPos, {}, &LossySpan::textEnd);
        if (itHi == r.spans.end()) itHi = r.spans.end() - 1;
        const qsizetype sByteBeg = byteOf[static_cast<size_t>(itLo->textBegin)];
        const qsizetype sByteEnd = byteOf[static_cast<size_t>(itHi->textEnd)];
        const QStringView expectedDmg = QStringView(r.source).sliced(itLo->damagedBegin, itHi->damagedEnd - itLo->damagedBegin);

        QByteArray trial = r.bytes.mid(sByteBeg, sByteEnd - sByteBeg);
        for (const auto& [pos, ch] : changed) {
            const quint16 gb = t.bytesOf[ch];
            const qsizetype off = byteOf[static_cast<size_t>(pos)] - sByteBeg;
            trial[off] = static_cast<char>(gb >> 8);
            trial[off + 1] = static_cast<char>(gb & 0xff);
        }
        if (LossyGbkRecovery::lossyUtf8(trial, r.replacement) == expectedDmg) {
            for (const auto& [pos, ch] : changed) {
                const quint16 gb = t.bytesOf[ch];
                const qsizetype bAt = byteOf[static_cast<size_t>(pos)];
                r.text[pos] = QChar(ch);
                r.bytes[bAt] = static_cast<char>(gb >> 8);
                r.bytes[bAt + 1] = static_cast<char>(gb & 0xff);
            }
        }
    }
}
}
QByteArray LossyGbkRecovery::shownEvidence(const LossyRecovery& r) {
    auto marks = r.evidence;
    if (r.doubtful.isEmpty()) return marks;
    const auto l = layoutOf(r);
    if (!l.ok) return marks;
    for (qsizetype i = 0; i < marks.size(); ++i)
        if (inOneLetter(r, l, i) && std::ranges::binary_search(r.doubtful, l.offsets[l.token[l.byteOf[i]]])) marks[i] = DoubtMark;
    return marks;
}
LossyRecovery LossyGbkRecovery::guided(const QString& damaged, const QString& guide, Utf8Replacement replacement, const Cancellation& cancel) {
    std::vector<Token> tokens; std::vector<qsizetype> offsets;
    if (!tokenize(damaged, tokens, offsets) || tokens.empty()) return {};
    // Compare like with like: the guide is matched character by character. A
    // marker group the AI copied back counts as its first option, and an
    // unknown mark keeps its position without matching any character. So does an
    // ideographic space inside a line: weak replies write it for "cannot read this".
    // Only at the start of a line is it an indent.
    QString flatGuide; flatGuide.reserve(guide.size());
    bool inGroup = false, optionTaken = false, lineStart = true;
    for (auto c : guide) {
        if (c.isSurrogate()) continue;
        if (c == QChar(0x3014)) { inGroup = true; optionTaken = false; continue; }
        if (c == QChar(0x3015)) { inGroup = false; continue; }
        if (inGroup) { if (c == u'|') optionTaken = true; else if (!optionTaken) flatGuide += c; continue; }
        const bool wideSpace = c == QChar(0x3000);
        flatGuide += c == QChar(UnknownMark) || (wideSpace && !lineStart) ? QChar(GuideGap) : c;
        lineStart = c == u'\n' || (lineStart && wideSpace);
    }
    // Newlines (0x0A) are unambiguous single-byte boundaries in both GBK and UTF-8.
    // When damaged and flatGuide have matching line counts, solve each line independently
    // so length drift in MaximalSubpart mode cannot cascade across paragraphs.
    std::vector<int> tokNewlines;
    for (int i = 0; i < static_cast<int>(tokens.size()); ++i)
        if (tokens[i].length == 1 && tokens[i].bytes[0] == '\n') tokNewlines.push_back(i);
    std::vector<qsizetype> guideNewlines;
    for (qsizetype i = 0; i < flatGuide.size(); ++i)
        if (flatGuide[i] == u'\n') guideNewlines.push_back(i);

    if (!tokNewlines.empty() && tokNewlines.size() == guideNewlines.size()) {
        struct GuidedJob { Job job; QString segGuide; };
        std::vector<GuidedJob> gjobs;
        std::vector<Job> jobs;
        const int tokTotal = static_cast<int>(tokens.size());
        const size_t segCount = tokNewlines.size() + 1;
        gjobs.reserve(segCount);
        jobs.reserve(segCount);
        for (size_t k = 0; k < segCount; ++k) {
            const int tBeg = k == 0 ? 0 : tokNewlines[k - 1] + 1;
            const int tEnd = k < tokNewlines.size() ? tokNewlines[k] + 1 : tokTotal;
            if (tBeg >= tEnd) continue;
            const qsizetype gBeg = k == 0 ? 0 : guideNewlines[k - 1] + 1;
            const qsizetype gEnd = k < guideNewlines.size() ? guideNewlines[k] + 1 : flatGuide.size();
            const Job job{.begin = tBeg, .end = tEnd, .atTextEnd = tEnd == tokTotal};
            jobs.push_back(job);
            gjobs.push_back({.job = job, .segGuide = flatGuide.mid(gBeg, gEnd - gBeg)});
        }
        Workspaces workspaces;
        QThreadPool pool;
        pool.setMaxThreadCount(workerThreads());
        const bool perByte = replacement == Utf8Replacement::PerByte;
        auto results = QtConcurrent::blockingMapped<QList<SpanResult>>(&pool, gjobs.begin(), gjobs.end(), [&](const GuidedJob& gj) {
            const Workspaces::Loan memory(workspaces);
            Search search(memory, tables(), tokens, gj.job.begin, gj.job.end, gj.job.atTextEnd, gj.segGuide, perByte);
            auto r = search.run(cancel);
            if (r.success) r.pieces.emplace_back(gj.job.end, r.text.size());
            return r;
        });
        if (cancel && cancel->load()) { LossyRecovery result; result.cancelled = true; return result; }
        auto result = combine(offsets, jobs, results);
        result.replacement = replacement;
        if (result.success) result.source = damaged;
        return result;
    }

    Workspace memory;
    Search search(memory, tables(), tokens, 0, static_cast<int>(tokens.size()), true, flatGuide, replacement == Utf8Replacement::PerByte);
    auto r = search.run(cancel);
    if (cancel && cancel->load()) { LossyRecovery result; result.cancelled = true; return result; }
    r.pieces.emplace_back(static_cast<int>(tokens.size()), r.text.size());
    const std::vector<Job> jobs{{.begin = 0, .end = static_cast<int>(tokens.size()), .atTextEnd = true}};
    auto result = combine(offsets, jobs, {r});
    result.replacement = replacement;
    if (result.success) result.source = damaged;
    return result;
}
QString LossyGbkRecovery::lossyUtf8(const QByteArrayView bytes, const Utf8Replacement replacement) {
    QString out;
    const auto* b = reinterpret_cast<const quint8*>(bytes.data());
    const qsizetype n = bytes.size();
    for (qsizetype i = 0; i < n;) {
        if (b[i] < 0x80) { out += QChar(b[i]); ++i; continue; }
        const int need = trailCount(b[i]);
        if (need < 0) { out += QChar(0xfffd); ++i; continue; }
        int k = 1;
        while (k <= need && i + k < n && continues(b + i, k, b[i + k])) ++k;
        if (k == need + 1) out += QString::fromUtf8(reinterpret_cast<const char*>(b + i), k);
        else out += QString(replacement == Utf8Replacement::PerByte ? k : 1, QChar(0xfffd));
        i += k;
    }
    return out;
}
bool LossyGbkRecovery::consistent(const QString& candidate, const QString& damaged, const Utf8Replacement replacement) {
    QStringEncoder encoder("GBK", QStringConverter::Flag::Stateless);
    const QByteArray bytes = encoder(candidate);
    return !encoder.hasError() && lossyUtf8(bytes, replacement) == damaged;
}
}
