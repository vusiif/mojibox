#include "CandidateGenerator.h"
#include "CandidateScorer.h"
#include "EscapeRecovery.h"
#include "LossyGbkRecovery.h"
#include "MojibakeAnalyzer.h"
#include "text/ZhWordLm.h"
#include <QSet>
#include <QRegularExpression>
#include <QStringConverter>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
namespace mojibake {
namespace {
struct WordLmHolder {
    toolbox::text::ZhWordTrie trie;
    bool loaded = false;
    WordLmHolder() { loaded = toolbox::text::loadZhWordTrie(trie); }
    quint32 lookup(const QChar* chars, const int len) const {
        if (!loaded || len <= 0) return 0;
        quint32 node = 0;
        for (int i = 0; i < len; ++i) {
            const quint16 target = chars[i].unicode();
            const quint32 begin = trie.firstChild[node];
            const quint32 end = begin + trie.childCount[node];
            const auto it = std::lower_bound(trie.nodeChar.begin() + begin, trie.nodeChar.begin() + end, target);
            if (it == trie.nodeChar.begin() + end || *it != target) return 0;
            node = static_cast<quint32>(it - trie.nodeChar.begin());
        }
        return trie.frequency[node];
    }
};
const WordLmHolder& wordLm() {
    static const WordLmHolder holder;
    return holder;
}

const std::array<bool, 128 * 256>& gbkValidPairs() {
    static const std::array<bool, 128 * 256> table = [] {
        std::array<bool, 128 * 256> t{};
        QStringDecoder dec(QStringLiteral("GBK"), QStringConverter::Flag::Stateless);
        if (!dec.isValid()) return t;
        for (int b0 = 0x81; b0 <= 0xfe; ++b0) {
            for (int b1 = 0x40; b1 <= 0xfe; ++b1) {
                if (b1 == 0x7f) continue;
                const char pair[2] = {static_cast<char>(b0), static_cast<char>(b1)};
                const QString s = dec.decode(QByteArrayView(pair, 2));
                if (dec.hasError()) {
                    dec = QStringDecoder(QStringLiteral("GBK"), QStringConverter::Flag::Stateless);
                } else if (s.size() == 1 && s[0] != QChar(0xfffd)) {
                    t[(b0 - 0x80) * 256 + b1] = true;
                }
            }
        }
        return t;
    }();
    return table;
}

bool causesGbkError(const unsigned char lead, const int nextSlot) {
    if (lead == 0x80 || lead == 0xff) return true;
    if (lead < 0x80) return false;
    if (nextSlot < 0) return true; // End of stream or followed by another hole.
    if (nextSlot < 0x40 || nextSlot == 0x7f || nextSlot == 0xff) return true;
    return !gbkValidPairs()[(lead - 0x80) * 256 + nextSlot];
}

bool isCommonCjkPunct(const char32_t u) {
    switch (u) {
    case 0x3001: case 0x3002: case 0x300a: case 0x300b: case 0x300c: case 0x300d:
    case 0x300e: case 0x300f: case 0x3010: case 0x3011: case 0x2014: case 0x2018:
    case 0x2019: case 0x201c: case 0x201d: case 0x2026: case 0x00b7: case 0xff01:
    case 0xff08: case 0xff09: case 0xff0c: case 0xff1a: case 0xff1b: case 0xff1f:
        return true;
    default: return false;
    }
}

bool isValidUtf8Seq(const unsigned char* b, const int len, char32_t& cp) {
    if (len == 1) {
        if (b[0] >= 0x80) return false;
        cp = b[0];
        return true;
    }
    if (len == 2) {
        if (b[0] < 0xc2 || b[0] > 0xdf || (b[1] & 0xc0) != 0x80) return false;
        cp = ((b[0] & 0x1fu) << 6) | (b[1] & 0x3fu);
        return cp >= 0xa0;
    }
    if (len == 3) {
        if (b[0] < 0xe0 || b[0] > 0xef || (b[1] & 0xc0) != 0x80 || (b[2] & 0xc0) != 0x80) return false;
        if (b[0] == 0xe0 && b[1] < 0xa0) return false;
        if (b[0] == 0xed && b[1] >= 0xa0) return false;
        cp = ((b[0] & 0x0fu) << 12) | ((b[1] & 0x3fu) << 6) | (b[2] & 0x3fu);
        return cp != 0xfffd && !(cp >= 0xe000 && cp <= 0xf8ff);
    }
    if (len == 4) {
        if (b[0] < 0xf0 || b[0] > 0xf4 || (b[1] & 0xc0) != 0x80 || (b[2] & 0xc0) != 0x80 || (b[3] & 0xc0) != 0x80) return false;
        if (b[0] == 0xf0 && b[1] < 0x90) return false;
        if (b[0] == 0xf4 && b[1] > 0x8f) return false;
        cp = ((b[0] & 0x07u) << 18) | ((b[1] & 0x3fu) << 12) | ((b[2] & 0x3fu) << 6) | (b[3] & 0x3fu);
        return cp <= 0x10ffffu;
    }
    return false;
}

struct HoleCand {
    QString text;
    double prior = 0.0;
};

struct HoleToken {
    QString exact;
    QList<HoleCand> cands;
    bool isHole = false;
    bool isUnrecoveredHole = false;
    bool isAmbiguousQuestion = false;
};

constexpr int SlotHole = -1;
constexpr int SlotSjisSub = -2;
constexpr int SlotQuestion = -3;
constexpr int SlotSjisDot = -4;

// Windows MultiByteToWideChar maps a few unassigned single bytes to deterministic
// C1/PUA code points without losing the byte value. Qt's encoders reject several
// of these (Shift-JIS 0x80/0xA0/0xFD-0xFF, EUC-KR 0xFF).
int windowsSingleByte(const Encoding from, const char16_t u) {
    switch (from) {
    case Encoding::Gbk:
    case Encoding::Gb18030:
        return u == 0xf8f5 ? 0xff : -1;
    case Encoding::Big5:
        if (u == 0x0080) return 0x80;
        if (u == 0xf8f8) return 0xff;
        return -1;
    case Encoding::EucKr:
        if (u == 0x0080) return 0x80;
        if (u == 0xf8f7) return 0xff;
        return -1;
    case Encoding::ShiftJis:
        if (u == 0x0080) return 0x80;
        if (u == 0xf8f0) return 0xa0;
        if (u == 0xf8f1) return 0xfd;
        if (u == 0xf8f2) return 0xfe;
        if (u == 0xf8f3) return 0xff;
        return -1;
    case Encoding::Windows1251:
        return u == 0x0098 ? 0x98 : -1;
    default:
        return -1;
    }
}

QString legacyCodecName(const Encoding from) {
    if (from == Encoding::Latin1) return QStringLiteral("ISO-8859-1");
    if (from == Encoding::ShiftJis) return QStringLiteral("Shift_JIS");
    if (from == Encoding::EucKr) return QStringLiteral("windows-949");
    if (from == Encoding::EucJp) return QStringLiteral("EUC-JP");
    if (from == Encoding::Windows1251) return QStringLiteral("windows-1251");
    if (from == Encoding::Koi8R) return QStringLiteral("KOI8-R");
    if (from == Encoding::Cp866) return QStringLiteral("IBM866");
    if (from == Encoding::Cp437) return QStringLiteral("IBM437");
    return EncodingConverter::name(from);
}

// Legacy double-byte tables (Shift-JIS / CP932 has 398 NEC/IBM duplicate codes;
// Big5 has 10) map multiple distinct 2-byte codes to the same Unicode character.
// EncodingConverter::encode() always writes one canonical code, which can silently
// corrupt bytes in the original encoding. This table records all valid 2-byte codes
// for duplicate characters so recovery can pick the bytes that decode cleanly.
struct DuplicateCodeTable {
    std::array<bool, 65536> isDup{};
    QHash<char16_t, QList<quint16>> alternatives;
};

DuplicateCodeTable buildDuplicateCodeTable(const Encoding enc) {
    DuplicateCodeTable table;
    if (enc != Encoding::ShiftJis && enc != Encoding::Big5) return table;
    const QString codec = legacyCodecName(enc);
    QStringDecoder dec(codec, QStringConverter::Flag::Stateless);
    if (!dec.isValid()) return table;
    QHash<char16_t, QList<quint16>> all;
    for (int b0 = 0x81; b0 <= 0xfe; ++b0) {
        if (enc == Encoding::ShiftJis && ((b0 >= 0xa0 && b0 <= 0xdf) || b0 >= 0xfd)) continue;
        for (int b1 = 0x40; b1 <= 0xfe; ++b1) {
            if (b1 == 0x7f) continue;
            if (enc == Encoding::Big5 && (b1 >= 0x7f && b1 <= 0xa0)) continue;
            const char raw[2] = {static_cast<char>(b0), static_cast<char>(b1)};
            const QString s = dec.decode(QByteArrayView(raw, 2));
            if (dec.hasError()) {
                dec = QStringDecoder(codec, QStringConverter::Flag::Stateless);
                continue;
            }
            if (s.size() != 1) continue;
            const char16_t ch = s[0].unicode();
            if (ch < 0x80 || ch == 0xfffd) continue;
            all[ch].append(static_cast<quint16>((b0 << 8) | b1));
        }
    }
    for (auto it = all.cbegin(); it != all.cend(); ++it) {
        if (it.value().size() >= 2) {
            table.isDup[it.key()] = true;
            table.alternatives.insert(it.key(), it.value());
        }
    }
    return table;
}

const DuplicateCodeTable& duplicateCodeTable(const Encoding enc) {
    static const DuplicateCodeTable empty;
    static const DuplicateCodeTable sjis = buildDuplicateCodeTable(Encoding::ShiftJis);
    static const DuplicateCodeTable big5 = buildDuplicateCodeTable(Encoding::Big5);
    if (enc == Encoding::ShiftJis) return sjis;
    if (enc == Encoding::Big5) return big5;
    return empty;
}

bool hasDuplicateCodeChars(const QString& text, const Encoding enc) {
    if (enc != Encoding::ShiftJis && enc != Encoding::Big5) return false;
    const auto& table = duplicateCodeTable(enc);
    for (const QChar c : text) {
        if (table.isDup[c.unicode()]) return true;
    }
    return false;
}

// Re-encodes text into `from` bytes when Qt rejects Windows-specific single-byte
// PUA/C1 code points (e.g. U+0080, U+F8F0..F8F3 in CP932, U+F8F7 in CP949).
// Returns empty if no Windows special character was present or any other character fails.
std::optional<QByteArray> encodeWithWindowsSingles(const QString& text, const Encoding from) {
    if (from != Encoding::ShiftJis && from != Encoding::EucKr && from != Encoding::Big5 &&
        from != Encoding::Gbk && from != Encoding::Gb18030 && from != Encoding::Windows1251) return {};
    bool hasSpecial = false;
    for (const QChar c : text) {
        if (windowsSingleByte(from, c.unicode()) >= 0) { hasSpecial = true; break; }
    }
    if (!hasSpecial) return {};
    const QString codec = legacyCodecName(from);
    QStringEncoder encoder(codec, QStringConverter::Flag::Stateless);
    QStringDecoder decoder(codec, QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
    if (!encoder.isValid() || !decoder.isValid()) return {};
    QByteArray out;
    out.reserve(text.size() * 2);
    for (qsizetype i = 0; i < text.size(); ++i) {
        const auto len = text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate() ? 2 : 1;
        const QStringView ch(text.constData() + i, len);
        i += len - 1;
        if (len == 1) {
            if (const int sb = windowsSingleByte(from, ch[0].unicode()); sb >= 0) {
                out.append(static_cast<char>(sb));
                continue;
            }
        }
        if (!ch.isValidUtf16()) return {};
        const QByteArray b = encoder(ch);
        if (encoder.hasError()) return {};
        const QString restored = decoder(b);
        if (decoder.hasError() || restored != ch) return {};
        out.append(b);
    }
    return out;
}

int effectiveAnomalies(const Candidate& c) {
    const bool isPartial = std::ranges::any_of(c.path, [](const Transformation& step) { return step.partial; });
    return isPartial ? std::max(0, c.anomalies - 7 * static_cast<int>(c.text.count(QChar(0xfffd)))) : c.anomalies;
}

double candidateUnigramPrior(const QString& s, const char32_t cp, const bool hasKana, const bool hasHangul, const double physicsBonus) {
    double sc = physicsBonus;
    if (isCommonCjkPunct(cp)) {
        sc += 9.5;
    } else if (cp >= 0x3041 && cp <= 0x30ff) {
        sc += hasKana ? 6.0 : -3.5;
    } else if (cp >= 0xac00 && cp <= 0xd7a3) {
        sc += hasHangul ? 6.0 : -4.0;
    } else if (cp >= 0x00a0 && cp <= 0x024f) {
        sc += 2.0;
    } else if (s.size() == 1) {
        const quint32 freq = wordLm().lookup(s.constData(), 1);
        if (freq > 0) sc += std::log(static_cast<double>(freq) + 1.0);
        else if (CandidateScorer::rareCharacters(s) == 0) sc += 0.5;
    }
    if (CandidateScorer::rareCharacters(s) > 0) sc -= 8.5;
    return sc;
}

void resolveHoleCluster(std::vector<HoleToken>& tokens, const int start, const int end) {
    // Viterbi DP over [start, end) where each position is either fixed (1 choice) or a hole (<= 16 choices).
    // State at boundary p is simply best score up to p; words of length 1..4 enumerate combinations across holes in [p-len, p).
    const int n = end - start;
    if (n <= 0) return;
    constexpr double NegInf = -1e18;
    std::vector<double> dp(static_cast<size_t>(n + 1), NegInf);
    struct StepBack { int prev = -1; std::array<int, 4> choice{}; int len = 0; };
    std::vector<StepBack> back(static_cast<size_t>(n + 1));
    dp[0] = 0.0;

    const auto& lm = wordLm();
    for (int i = 0; i < n; ++i) {
        if (dp[static_cast<size_t>(i)] <= NegInf / 2) continue;
        const int maxLen = std::min(4, n - i);

        // Recursive enumeration over 1..maxLen positions (almost all are exact 1-choice; holes pruned to <= 16).
        QChar wordBuf[4];
        std::array<int, 4> curChoice{};
        auto dfs = [&](auto&& self, const int offset, const double priorSum, const int holeCount) -> void {
            if (offset > 0) {
                double score = dp[static_cast<size_t>(i)] + priorSum;
                if (offset >= 2) {
                    const quint32 wf = lm.lookup(wordBuf, offset);
                    if (wf == 0) {
                        // Only score multi-char spans that exist in ZhWordTrie.
                        goto extend;
                    }
                    score += static_cast<double>(offset) * 3.0 + std::log(static_cast<double>(wf) + 1.0);
                }
                if (score > dp[static_cast<size_t>(i + offset)]) {
                    dp[static_cast<size_t>(i + offset)] = score;
                    back[static_cast<size_t>(i + offset)] = {i, curChoice, offset};
                }
            }
        extend:
            if (offset >= maxLen) return;
            const auto& tok = tokens[static_cast<size_t>(start + i + offset)];
            if (!tok.isHole) {
                if (tok.exact.size() != 1) {
                    // Non-BMP or multi-codeunit literal: only allow as length-1 token.
                    if (offset == 0) {
                        curChoice[0] = -1;
                        if (dp[static_cast<size_t>(i)] > dp[static_cast<size_t>(i + 1)]) {
                            dp[static_cast<size_t>(i + 1)] = dp[static_cast<size_t>(i)];
                            back[static_cast<size_t>(i + 1)] = {i, curChoice, 1};
                        }
                    }
                    return;
                }
                wordBuf[offset] = tok.exact[0];
                curChoice[offset] = -1;
                self(self, offset + 1, priorSum, holeCount);
            } else {
                // Keep search bounded when multiple holes appear in the same 4-char window.
                const int limit = holeCount >= 1 ? std::min<int>(static_cast<int>(tok.cands.size()), 6)
                                                 : static_cast<int>(tok.cands.size());
                for (int c = 0; c < limit; ++c) {
                    const auto& cand = tok.cands[c];
                    if (cand.text.size() != 1) {
                        if (offset == 0) {
                            curChoice[0] = c;
                            const double sc = dp[static_cast<size_t>(i)] + cand.prior;
                            if (sc > dp[static_cast<size_t>(i + 1)]) {
                                dp[static_cast<size_t>(i + 1)] = sc;
                                back[static_cast<size_t>(i + 1)] = {i, curChoice, 1};
                            }
                        }
                        continue;
                    }
                    wordBuf[offset] = cand.text[0];
                    curChoice[offset] = c;
                    self(self, offset + 1, priorSum + cand.prior, holeCount + 1);
                }
            }
        };
        dfs(dfs, 0, 0.0, 0);
    }

    int pos = n;
    while (pos > 0) {
        const auto& b = back[static_cast<size_t>(pos)];
        if (b.prev < 0 || b.len <= 0) break;
        for (int k = 0; k < b.len; ++k) {
            auto& tok = tokens[static_cast<size_t>(start + b.prev + k)];
            if (tok.isHole && b.choice[k] >= 0 && b.choice[k] < tok.cands.size()) {
                tok.exact = tok.cands[b.choice[k]].text;
            }
        }
        pos = b.prev;
    }
    for (int p = start; p < end; ++p) {
        auto& tok = tokens[static_cast<size_t>(p)];
        if (tok.isHole && tok.exact.isEmpty() && !tok.cands.isEmpty()) tok.exact = tok.cands.first().text;
    }
}

void resolveAllHoleTokens(std::vector<HoleToken>& tokens) {
    const int n = static_cast<int>(tokens.size());
    int i = 0;
    while (i < n) {
        if (!tokens[static_cast<size_t>(i)].isHole) { ++i; continue; }
        int clusterStart = std::max(0, i - 3);
        int lastHole = i;
        int j = i + 1;
        while (j < n && j - lastHole <= 4 && j - clusterStart < 48) {
            if (tokens[static_cast<size_t>(j)].isHole) lastHole = j;
            ++j;
        }
        const int clusterEnd = std::min(n, lastHole + 4);
        resolveHoleCluster(tokens, clusterStart, clusterEnd);
        i = lastHole + 1;
    }
}

// Reconstruct bytes up to each damaged character, with exact hole recovery for
// Windows-1252's 5 undefined bytes and surviving-byte UTF-8 hole recovery for
// East Asian legacy codecs (GBK, GB18030, Big5, Shift-JIS, EUC-KR).
std::optional<QString> partialUtf8(const QString& text, const Encoding from, const Cancellation& cancel = {}) {
    const QString fromCodec = legacyCodecName(from);
    QStringEncoder fromEncoder(fromCodec, QStringConverter::Flag::Stateless);
    QStringDecoder fromDecoder(fromCodec, QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
    if (!fromEncoder.isValid() || !fromDecoder.isValid()) return {};

    const bool isCp1252 = (from == Encoding::Windows1252);
    const bool isGbkFamily = (from == Encoding::Gbk || from == Encoding::Gb18030);
    const bool isCjkLegacy = isGbkFamily || from == Encoding::Big5 || from == Encoding::ShiftJis
                          || from == Encoding::EucKr || from == Encoding::EucJp;
    const bool allowZhHoleFill = isGbkFamily;
    const bool hasWinQuestionLoss = (from == Encoding::Gbk || from == Encoding::Gb18030 ||
                                     from == Encoding::Big5 || from == Encoding::EucKr);
    const bool hasWinSjisDotLoss = (from == Encoding::ShiftJis);

    const int inputAnomalies = CandidateScorer::anomalies(text);
    // Clean CJK text with a few stray U+FFFD marks has zero non-FFFD anomalies and zero script penalty;
    // re-encoding it as a CJK legacy codec would destroy readable text into random 2-byte UTF-8 debris.
    if (isCjkLegacy) {
        const int nonFffdAnom = inputAnomalies - 8 * static_cast<int>(text.count(QChar(0xfffd)));
        if (nonFffdAnom <= 0 && CandidateScorer::scriptPenalty(text, {}) <= 0.0) return {};
    }

    std::vector<HoleToken> tokens;
    tokens.reserve(static_cast<size_t>(text.size()));
    std::vector<int> byteSlots;
    qsizetype validDecodedCount = 0, collapsedInvalid = 0, exactNonAscii = 0;
    qsizetype exactCyrillic = 0, exactCyrillicLower = 0, exactCyrillicVowels = 0, exactOther2Byte = 0;
    bool hasKana = false, hasHangul = false;
    bool sawExplicitLoss = false;
    auto pushUnrecoveredHole = [&] {
        if (!tokens.empty() && tokens.back().isUnrecoveredHole) return;
        tokens.push_back({.exact = QString(QChar(0xfffd)), .isUnrecoveredHole = true});
        ++collapsedInvalid;
    };

    auto flushSlots = [&] {
        if (byteSlots.empty()) return;
        const size_t n = byteSlots.size();
        const size_t baseTokenIndex = tokens.size();

        if (isCp1252) {
            static constexpr std::array<unsigned char, 5> Cp1252Lost{0x81, 0x8d, 0x8f, 0x90, 0x9d};
            size_t i = 0;
            while (i < n) {
                const int s0 = byteSlots[i];
                if (s0 >= 0 && s0 < 0x80) {
                    tokens.push_back({.exact = QString(QChar(s0))});
                    ++validDecodedCount;
                    ++i;
                    continue;
                }
                int seqLen = 0;
                if (s0 >= 0xc2 && s0 <= 0xdf) seqLen = 2;
                else if (s0 >= 0xe0 && s0 <= 0xef) seqLen = 3;
                else if (s0 >= 0xf0 && s0 <= 0xf4) seqLen = 4;

                if (seqLen > 0 && i + static_cast<size_t>(seqLen) <= n) {
                    bool okCont = true;
                    int holes = 0;
                    for (int k = 1; k < seqLen; ++k) {
                        const int sk = byteSlots[i + static_cast<size_t>(k)];
                        if (sk == -1) ++holes;
                        else if (sk < 0x80 || sk > 0xbf) { okCont = false; break; }
                    }
                    if (okCont && holes == 0) {
                        unsigned char buf[4];
                        for (int k = 0; k < seqLen; ++k) buf[k] = static_cast<unsigned char>(byteSlots[i + static_cast<size_t>(k)]);
                        char32_t cp = 0;
                        if (isValidUtf8Seq(buf, seqLen, cp)) {
                            const QString s = QString::fromUcs4(&cp, 1);
                            tokens.push_back({.exact = s});
                            ++validDecodedCount;
                            if (cp >= 0x80) ++exactNonAscii;
                            if (cp >= 0x3041 && cp <= 0x30ff) hasKana = true;
                            if (cp >= 0xac00 && cp <= 0xd7a3) hasHangul = true;
                            i += static_cast<size_t>(seqLen);
                            continue;
                        }
                    } else if (okCont && holes > 0 && holes <= 3) {
                        QList<std::pair<QString, char32_t>> rawCands;
                        unsigned char buf[4];
                        buf[0] = static_cast<unsigned char>(s0);
                        auto enumHoles = [&](auto&& self, const int k) -> void {
                            if (k == seqLen) {
                                char32_t cp = 0;
                                if (isValidUtf8Seq(buf, seqLen, cp)) rawCands.append({QString::fromUcs4(&cp, 1), cp});
                                return;
                            }
                            const int sk = byteSlots[i + static_cast<size_t>(k)];
                            if (sk == -1) {
                                for (const unsigned char candByte : Cp1252Lost) {
                                    buf[k] = candByte;
                                    self(self, k + 1);
                                }
                            } else {
                                buf[k] = static_cast<unsigned char>(sk);
                                self(self, k + 1);
                            }
                        };
                        enumHoles(enumHoles, 1);
                        if (!rawCands.isEmpty()) {
                            HoleToken tok;
                            tok.isHole = true;
                            for (const auto& [str, cp] : rawCands) tok.cands.append({str, static_cast<double>(cp)});
                            tokens.push_back(std::move(tok));
                            ++validDecodedCount;
                            i += static_cast<size_t>(seqLen);
                            continue;
                        }
                    }
                }
                pushUnrecoveredHole();
                ++i;
            }
        } else {
            const auto isUtf8HoleSlot = [](const int slot) {
                return slot == SlotHole || slot == SlotQuestion;
            };
            const auto isUtf8Cont = [](const int slot) {
                return slot >= 0x80 && slot <= 0xbf;
            };
            size_t i = 0;
            while (i < n) {
                const int s0 = byteSlots[i];
                if (s0 >= 0 && s0 < 0x80) {
                    tokens.push_back({.exact = QString(QChar(s0))});
                    ++validDecodedCount;
                    ++i;
                    continue;
                }
                if (s0 == SlotQuestion) {
                    // Decide whether '?' is a Windows loss marker or a literal ASCII '?' (0x3F).
                    const bool prevBroken = !tokens.empty() && tokens.back().isUnrecoveredHole;
                    const bool nextIsCont = (i + 1 < n) && isUtf8Cont(byteSlots[i + 1]);
                    const bool nextIsQ = (i + 1 < n) && byteSlots[i + 1] == SlotQuestion;
                    // Run of "??" unless emphatic punctuation at end of a word.
                    bool qRunLoss = false;
                    if (nextIsQ) {
                        size_t qEnd = i;
                        while (qEnd < n && byteSlots[qEnd] == SlotQuestion) ++qEnd;
                        const bool afterWord = !tokens.empty() && !tokens.back().exact.isEmpty() && tokens.back().exact.back().isLetterOrNumber();
                        const bool closes = qEnd == n || (byteSlots[qEnd] >= 0 && byteSlots[qEnd] < 0x80 && QChar(byteSlots[qEnd]).isSpace());
                        qRunLoss = !(afterWord && closes);
                    }
                    // Allow GBK [-1, b1, b2] hole fill when '?' immediately precedes two UTF-8 continuation bytes.
                    if (allowZhHoleFill && i + 2 < n && isUtf8Cont(byteSlots[i + 1]) && isUtf8Cont(byteSlots[i + 2])) {
                        // Fall through to section 2 below where s0 is treated as a hole.
                    } else if (prevBroken || nextIsCont || qRunLoss) {
                        sawExplicitLoss = true;
                        pushUnrecoveredHole();
                        ++i;
                        continue;
                    } else {
                        // Temporarily keep as literal '?' and revisit if surrounding loss evidence appears.
                        tokens.push_back({.exact = QStringLiteral("?"), .isAmbiguousQuestion = true});
                        ++validDecodedCount;
                        ++i;
                        continue;
                    }
                }
                if (s0 == SlotSjisDot) {
                    // In Shift-JIS -> UTF-8, a leading '・' (81 45) cannot start a valid UTF-8 sequence.
                    sawExplicitLoss = true;
                    pushUnrecoveredHole();
                    ++i;
                    continue;
                }
                // 1. Exact intact UTF-8 sequence (no holes).
                int seqLen = 0;
                if (s0 >= 0xc2 && s0 <= 0xdf) seqLen = 2;
                else if (s0 >= 0xe0 && s0 <= 0xef) seqLen = 3;
                else if (s0 >= 0xf0 && s0 <= 0xf4) seqLen = 4;

                if (seqLen > 0 && i + static_cast<size_t>(seqLen) <= n) {
                    bool allBytes = true;
                    unsigned char buf[4];
                    for (int k = 0; k < seqLen; ++k) {
                        const int sk = byteSlots[i + static_cast<size_t>(k)];
                        if (sk < 0) { allBytes = false; break; }
                        buf[k] = static_cast<unsigned char>(sk);
                    }
                    char32_t cp = 0;
                    if (allBytes && isValidUtf8Seq(buf, seqLen, cp)) {
                        const QString decodedChar = QString::fromUcs4(&cp, 1);
                        tokens.push_back({.exact = decodedChar});
                        ++validDecodedCount;
                        // For CJK legacy codecs, normal GBK/Big5 hanzi bytes (0xC2..0xDF + 0x80..0xBF)
                        // frequently collide with 2-byte UTF-8 Latin/Cyrillic characters by coincidence;
                        // count 3/4-byte common characters directly and track 2-byte Cyrillic separately
                        // so genuine Russian/Ukrainian UTF-8 damaged by Shift-JIS/Big5/EUC-KR still recovers.
                        const bool credibleNonAscii = !isCjkLegacy || seqLen >= 3;
                        if (cp >= 0x80 && credibleNonAscii && CandidateScorer::rareCharacters(decodedChar) == 0) ++exactNonAscii;
                        if (isCjkLegacy && seqLen == 2) {
                            const bool isModernCyr = (cp >= 0x0410 && cp <= 0x044f) || cp == 0x0401 || cp == 0x0451 ||
                                cp == 0x0404 || cp == 0x0454 || cp == 0x0406 || cp == 0x0456 ||
                                cp == 0x0407 || cp == 0x0457 || cp == 0x0490 || cp == 0x0491;
                            if (isModernCyr) {
                                ++exactCyrillic;
                                if ((cp >= 0x0430 && cp <= 0x044f) || cp == 0x0451 || cp == 0x0454 ||
                                    cp == 0x0456 || cp == 0x0457 || cp == 0x0491) ++exactCyrillicLower;
                                switch (cp) {
                                case 0x0410: case 0x0415: case 0x0401: case 0x0418: case 0x041e:
                                case 0x0423: case 0x042b: case 0x042d: case 0x042e: case 0x042f:
                                case 0x0404: case 0x0406: case 0x0407:
                                case 0x0430: case 0x0435: case 0x0451: case 0x0438: case 0x043e:
                                case 0x0443: case 0x044b: case 0x044d: case 0x044e: case 0x044f:
                                case 0x0454: case 0x0456: case 0x0457:
                                    ++exactCyrillicVowels;
                                    break;
                                default: break;
                                }
                            } else if (cp >= 0x80) {
                                ++exactOther2Byte;
                            }
                        }
                        if (cp >= 0x3041 && cp <= 0x30ff) hasKana = true;
                        if (cp >= 0xac00 && cp <= 0xd7a3) hasHangul = true;
                        i += static_cast<size_t>(seqLen);
                        continue;
                    }
                    // 1a. Literal Shift-JIS '・' (81 45) completing the final continuation byte 0x81
                    //     immediately before ASCII alphanumerics (e.g. "...老English").
                    if (from == Encoding::ShiftJis && !allBytes && byteSlots[i + static_cast<size_t>(seqLen - 1)] == SlotSjisDot) {
                        bool prefixOk = true;
                        for (int k = 0; k < seqLen - 1; ++k) {
                            const int sk = byteSlots[i + static_cast<size_t>(k)];
                            if (sk < 0) { prefixOk = false; break; }
                            buf[k] = static_cast<unsigned char>(sk);
                        }
                        const int afterDot = (i + static_cast<size_t>(seqLen) < n) ? byteSlots[i + static_cast<size_t>(seqLen)] : -1;
                        const bool followedByAsciiWord = afterDot >= 0 && afterDot < 0x80 && QChar(afterDot).isLetterOrNumber();
                        if (prefixOk && followedByAsciiWord) {
                            buf[seqLen - 1] = 0x81;
                            char32_t dotCp = 0;
                            if (isValidUtf8Seq(buf, seqLen, dotCp)) {
                                const QString s = QString::fromUcs4(&dotCp, 1);
                                if (CandidateScorer::rareCharacters(s) == 0) {
                                    tokens.push_back({.exact = s});
                                    tokens.push_back({.exact = QStringLiteral("E")});
                                    validDecodedCount += 2;
                                    if (dotCp >= 0x80) ++exactNonAscii;
                                    if (dotCp >= 0x3041 && dotCp <= 0x30ff) hasKana = true;
                                    if (dotCp >= 0xac00 && dotCp <= 0xd7a3) hasHangul = true;
                                    i += static_cast<size_t>(seqLen);
                                    continue;
                                }
                            }
                        }
                    }
                    // 1b. Shift_JIS unassigned single bytes (0x80, 0xA0) mapped by ICU to U+007F (-2).
                    if (from == Encoding::ShiftJis && !allBytes) {
                        static constexpr std::array<unsigned char, 2> SjisLost{0x80, 0xa0};
                        bool okSjisHole = true;
                        int sjisHoles = 0;
                        for (int k = 1; k < seqLen; ++k) {
                            const int sk = byteSlots[i + static_cast<size_t>(k)];
                            if (sk == SlotSjisSub) ++sjisHoles;
                            else if (sk < 0x80 || sk > 0xbf) { okSjisHole = false; break; }
                        }
                        if (okSjisHole && sjisHoles > 0) {
                            QList<QString> rawCands;
                            buf[0] = static_cast<unsigned char>(s0);
                            auto enumSjis = [&](auto&& self, const int k) -> void {
                                if (k == seqLen) {
                                    char32_t outCp = 0;
                                    if (isValidUtf8Seq(buf, seqLen, outCp)) rawCands.append(QString::fromUcs4(&outCp, 1));
                                    return;
                                }
                                const int sk = byteSlots[i + static_cast<size_t>(k)];
                                if (sk == SlotSjisSub) {
                                    for (const unsigned char candByte : SjisLost) {
                                        buf[k] = candByte;
                                        self(self, k + 1);
                                    }
                                } else {
                                    buf[k] = static_cast<unsigned char>(sk);
                                    self(self, k + 1);
                                }
                            };
                            enumSjis(enumSjis, 1);
                            if (!rawCands.isEmpty()) {
                                HoleToken tok;
                                tok.isHole = true;
                                for (const auto& str : rawCands) tok.cands.append({str, 0.0});
                                tokens.push_back(std::move(tok));
                                ++validDecodedCount;
                                i += static_cast<size_t>(seqLen);
                                continue;
                            }
                        }
                    }
                }

                // 2. GBK/GB18030 surviving-byte single-byte UTF-8 hole recovery:
                //    [b0, b1, -1], [b0, -1, b2], [-1, b1, b2], or 2-byte [b0, -1].
                //    Restricted to GBK/GB18030 where GBK pair-error physics and ZhWordLm apply;
                //    Big5/Shift-JIS/EUC-KR keep damaged regions as honest U+FFFD rather than fabricating guesses.
                if (allowZhHoleFill) {
                    auto addCandIfValid = [&](QList<std::tuple<QString, char32_t, double>>& out,
                                              const unsigned char* buf, const int len, const double physBonus) {
                        char32_t cp = 0;
                        if (isValidUtf8Seq(buf, len, cp)) out.append({QString::fromUcs4(&cp, 1), cp, physBonus});
                    };
                    QList<std::tuple<QString, char32_t, double>> rawCands;
                    size_t advance = 0;

                    if (s0 >= 0xe0 && s0 <= 0xef && i + 2 < n && isUtf8Cont(byteSlots[i + 1]) && isUtf8HoleSlot(byteSlots[i + 2])) {
                        // Pattern [b0, b1, -1]: missing b2 in 0x80..0xBF
                        const int nextSlot = (i + 3 < n) ? byteSlots[i + 3] : -1;
                        unsigned char buf[3] = {static_cast<unsigned char>(s0), static_cast<unsigned char>(byteSlots[i + 1]), 0};
                        for (int b2 = 0x80; b2 <= 0xbf; ++b2) {
                            buf[2] = static_cast<unsigned char>(b2);
                            const double phys = (isGbkFamily && causesGbkError(buf[2], nextSlot)) ? 3.5 : 0.0;
                            addCandIfValid(rawCands, buf, 3, phys);
                        }
                        advance = 3;
                    } else if (s0 >= 0xe0 && s0 <= 0xef && i + 2 < n && isUtf8HoleSlot(byteSlots[i + 1]) && isUtf8Cont(byteSlots[i + 2])) {
                        // Pattern [b0, -1, b2]: missing b1 in 0x80..0xBF
                        unsigned char buf[3] = {static_cast<unsigned char>(s0), 0, static_cast<unsigned char>(byteSlots[i + 2])};
                        for (int b1 = 0x80; b1 <= 0xbf; ++b1) {
                            buf[1] = static_cast<unsigned char>(b1);
                            const double phys = (isGbkFamily && causesGbkError(buf[1], byteSlots[i + 2])) ? 4.0 : 0.0;
                            addCandIfValid(rawCands, buf, 3, phys);
                        }
                        advance = 3;
                    } else if (isUtf8HoleSlot(s0) && i + 2 < n && isUtf8Cont(byteSlots[i + 1]) && isUtf8Cont(byteSlots[i + 2])) {
                        // Pattern [-1, b1, b2]: missing b0 in 0xE0..0xEF
                        unsigned char buf[3] = {0, static_cast<unsigned char>(byteSlots[i + 1]), static_cast<unsigned char>(byteSlots[i + 2])};
                        for (int b0 = 0xe0; b0 <= 0xef; ++b0) {
                            buf[0] = static_cast<unsigned char>(b0);
                            const double phys = (isGbkFamily && causesGbkError(buf[0], byteSlots[i + 1])) ? 3.5 : 0.0;
                            addCandIfValid(rawCands, buf, 3, phys);
                        }
                        advance = 3;
                    } else if (s0 >= 0xc2 && s0 <= 0xdf && i + 1 < n && isUtf8HoleSlot(byteSlots[i + 1])) {
                        // Pattern [b0, -1]: 2-byte UTF-8 missing b1 in 0x80..0xBF
                        const int nextSlot = (i + 2 < n) ? byteSlots[i + 2] : -1;
                        unsigned char buf[2] = {static_cast<unsigned char>(s0), 0};
                        for (int b1 = 0x80; b1 <= 0xbf; ++b1) {
                            buf[1] = static_cast<unsigned char>(b1);
                            const double phys = (isGbkFamily && causesGbkError(buf[1], nextSlot)) ? 3.0 : 0.0;
                            addCandIfValid(rawCands, buf, 2, phys);
                        }
                        advance = 2;
                    }

                    if (advance > 0 && !rawCands.isEmpty()) {
                        sawExplicitLoss = true;
                        HoleToken tok;
                        tok.isHole = true;
                        for (const auto& [str, cp, phys] : rawCands) {
                            tok.cands.append({str, phys});
                        }
                        tokens.push_back(std::move(tok));
                        ++validDecodedCount;
                        i += advance;
                        continue;
                    }
                }

                pushUnrecoveredHole();
                ++i;
            }
        }

        // Compute unigram priors now that hasKana/hasHangul are known for this run, and prune each hole to top 16.
        for (size_t t = baseTokenIndex; t < tokens.size(); ++t) {
            auto& tok = tokens[t];
            if (!tok.isHole) continue;
            for (auto& cand : tok.cands) {
                const auto ucs = cand.text.toUcs4();
                const char32_t cp = ucs.isEmpty() ? 0 : ucs.first();
                const double phys = isCp1252 ? 0.0 : cand.prior;
                cand.prior = candidateUnigramPrior(cand.text, cp, hasKana, hasHangul, phys);
            }
            std::ranges::stable_sort(tok.cands, [](const HoleCand& a, const HoleCand& b) { return a.prior > b.prior; });
            if (tok.cands.size() > 16) tok.cands.resize(16);
        }

        byteSlots.clear();
    };

    for (qsizetype i = 0; i < text.size(); ++i) {
        if (i % 256 == 0 && cancel && cancel->load()) return {};
        const auto length = text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate() ? 2 : 1;
        const QStringView character(text.constData() + i, length);
        i += length - 1;
        if (length == 1 && character[0] == QChar(0xfffd)) {
            sawExplicitLoss = true;
            byteSlots.push_back(SlotHole);
            continue;
        }
        if (length == 1 && character[0] == QChar(0x001a)) {
            // ICU's IBM legacy converters (ibm-943 Shift_JIS, ibm-949 EUC-KR, ibm-950 Big5)
            // emit U+001A (SUB) for unassigned single bytes; in Shift_JIS those are specifically 0x80/0xA0.
            sawExplicitLoss = true;
            byteSlots.push_back(from == Encoding::ShiftJis ? SlotSjisSub : SlotHole);
            continue;
        }
        if (length == 1 && hasWinQuestionLoss && character[0] == QChar('?')) {
            byteSlots.push_back(SlotQuestion);
            continue;
        }
        if (length == 1 && hasWinSjisDotLoss && character[0] == QChar(0x30fb)) {
            byteSlots.push_back(SlotSjisDot);
            continue;
        }
        if (length == 1) {
            if (const int sb = windowsSingleByte(from, character[0].unicode()); sb >= 0) {
                byteSlots.push_back(sb);
                continue;
            }
        }
        bool encoded = false;
        if (character.isValidUtf16()) {
            const QByteArray bytes = fromEncoder(character);
            if (fromEncoder.hasError()) {
                fromEncoder = QStringEncoder(fromCodec, QStringConverter::Flag::Stateless);
            } else {
                const QString restored = fromDecoder(bytes);
                if (fromDecoder.hasError()) {
                    fromDecoder = QStringDecoder(fromCodec, QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
                } else if (restored == character) {
                    for (const char b : bytes) byteSlots.push_back(static_cast<unsigned char>(b));
                    encoded = true;
                }
            }
        }
        if (!encoded) {
            flushSlots();
            tokens.push_back({.exact = character.toString()});
        }
    }
    flushSlots();

    // If this string clearly suffered Windows '?' loss, convert stray '?' tokens
    // sitting directly between non-ASCII characters into honest U+FFFD holes as well.
    if (hasWinQuestionLoss && (sawExplicitLoss || collapsedInvalid > 0)) {
        const auto isNonAsciiTok = [](const HoleToken& tok) {
            return !tok.exact.isEmpty() && tok.exact[0].unicode() >= 0x80 && tok.exact[0] != QChar(0xfffd);
        };
        for (size_t t = 0; t < tokens.size(); ++t) {
            if (!tokens[t].isAmbiguousQuestion) continue;
            const bool leftNonAscii = t > 0 && isNonAsciiTok(tokens[t - 1]);
            const bool rightNonAscii = t + 1 < tokens.size() && isNonAsciiTok(tokens[t + 1]);
            if (leftNonAscii && rightNonAscii) {
                tokens[t].exact = QString(QChar(0xfffd));
                tokens[t].isUnrecoveredHole = true;
                tokens[t].isAmbiguousQuestion = false;
                if (validDecodedCount > 0) --validDecodedCount;
                ++collapsedInvalid;
            }
        }
    }

    // Require genuine intact non-ASCII UTF-8 evidence before filling holes or returning a result.
    // For CJK legacy codecs, compare holes against recovered credible non-ASCII characters directly
    // so ASCII whitespace/newlines cannot mask massive destruction of readable text.
    if (isCjkLegacy && exactCyrillic >= 3 && exactCyrillic >= exactOther2Byte * 2 &&
        exactCyrillicVowels >= 1 && exactCyrillicVowels * 100 >= exactCyrillic * 15 &&
        (exactCyrillicLower > 0 || (exactCyrillic >= 6 && exactOther2Byte == 0))) {
        exactNonAscii += exactCyrillic;
    }
    const qsizetype effectiveTotal = validDecodedCount + collapsedInvalid;
    if (exactNonAscii < 2) return {};
    if (isCjkLegacy) {
        if (collapsedInvalid > exactNonAscii * 2) return {};
    } else if (collapsedInvalid * 2 > effectiveTotal && !(exactNonAscii >= 3 && collapsedInvalid <= exactNonAscii * 2)) {
        return {};
    }

    resolveAllHoleTokens(tokens);

    QString result;
    result.reserve(text.size());
    for (const auto& tok : tokens) result += tok.exact;

    // Adjacent replacement characters describe one unknown region; do not
    // imply how many original characters it contained.
    result.replace(QRegularExpression("\\x{FFFD}+"), QString(QChar(0xfffd)));
    // Only offer a partial recovery when there is measurable evidence of repair
    // using the same yardstick (U+FFFD counted as 1 on both sides).
    const int inputBaseAnom = std::max(0, inputAnomalies - 7 * static_cast<int>(text.count(QChar(0xfffd))));
    const int resultBaseAnom = std::max(0, CandidateScorer::anomalies(result) - 7 * static_cast<int>(result.count(QChar(0xfffd))));
    const bool improved = resultBaseAnom < inputBaseAnom ||
        (resultBaseAnom == inputBaseAnom && CandidateScorer::scriptPenalty(result, Encoding::Utf8) + 1.0 <= CandidateScorer::scriptPenalty(text, {}));
    if (result == text || !improved) return {};
    return result;
}

bool isPartialLegacyTarget(const Encoding e) {
    return e == Encoding::Gbk || e == Encoding::Gb18030 || e == Encoding::Big5 ||
           e == Encoding::ShiftJis || e == Encoding::EucKr || e == Encoding::EucJp;
}
bool isCyrillicCodec(const Encoding e) {
    return e == Encoding::Windows1251 || e == Encoding::Koi8R || e == Encoding::Cp866;
}

// Fast check (scans up to 512 chars) requiring genuine Russian/Cyrillic prose features
// before accepting a single-byte Cyrillic decode (prevents candidate explosion and false positives).
bool isPlausibleCyrillicText(const QString& text) {
    const qsizetype limit = std::min<qsizetype>(text.size(), 512);
    int ruUp = 0, ruLo = 0, ruVowel = 0, nonRuCyr = 0, boxOrSym = 0, weirdCase = 0, spaces = 0;
    auto isUp = [](const char16_t u) { return (u >= 0x0410 && u <= 0x042f) || u == 0x0401; };
    auto isLo = [](const char16_t u) { return (u >= 0x0430 && u <= 0x044f) || u == 0x0451; };
    auto isVowel = [](const char16_t u) {
        switch (u) {
        case 0x0410: case 0x0415: case 0x0401: case 0x0418: case 0x041e:
        case 0x0423: case 0x042b: case 0x042d: case 0x042e: case 0x042f:
        case 0x0430: case 0x0435: case 0x0451: case 0x0438: case 0x043e:
        case 0x0443: case 0x044b: case 0x044d: case 0x044e: case 0x044f:
            return true;
        default: return false;
        }
    };
    for (qsizetype i = 0; i < limit; ++i) {
        const char16_t u = text[i].unicode();
        if (isUp(u)) { ++ruUp; if (isVowel(u)) ++ruVowel; }
        else if (isLo(u)) { ++ruLo; if (isVowel(u)) ++ruVowel; }
        else if (u >= 0x0400 && u <= 0x04ff) ++nonRuCyr;
        else if ((u >= 0x2500 && u <= 0x259f) || u == 0x25a0 || (u >= 0x00a1 && u <= 0x00bf && u != 0x00ab && u != 0x00bb) || u == 0x00ad) ++boxOrSym;
        else if (u == ' ') ++spaces;
        if (i + 1 < limit && isLo(u) && isUp(text[i + 1].unicode())) ++weirdCase;
    }
    const int ruTotal = ruUp + ruLo;
    if (ruTotal < 4) return false;
    if (weirdCase > 0 || boxOrSym > 0) return false;
    if (nonRuCyr * 4 > ruTotal) return false;
    if (ruLo > 0 && ruUp > ruLo) return false;
    if (ruVowel * 100 < ruTotal * 20 || ruVowel * 100 > ruTotal * 70) return false;
    if (ruTotal >= 14 && spaces == 0) return false;
    return true;
}

bool hasJapaneseKana(const QString& text) {
    const qsizetype limit = std::min<qsizetype>(text.size(), 1024);
    for (qsizetype i = 0; i < limit; ++i) {
        const char16_t u = text[i].unicode();
        if (u >= 0x3041 && u <= 0x30fa) return true;
    }
    return false;
}

struct LegacyDecodeTable {
    std::array<char16_t, 256> single{};
    std::array<float, 256> singleScore{};
    std::array<char16_t, 128 * 256> pair{};
    std::array<float, 128 * 256> pairScore{};
    bool valid = false;
};

LegacyDecodeTable buildLegacyDecodeTable(const Encoding to) {
    LegacyDecodeTable t;
    const Encoding base = (to == Encoding::Gb18030) ? Encoding::Gbk : to;
    const QString codec = legacyCodecName(base);
    QStringDecoder dec(codec, QStringConverter::Flag::Stateless);
    if (!dec.isValid()) return t;

    for (int b = 0; b < 0x80; ++b) {
        if (b == '\n' || b == '\r' || b == '\t' || (b >= 0x20 && b <= 0x7e)) {
            t.single[b] = static_cast<char16_t>(b);
            t.singleScore[b] = 1.2f;
        }
    }
    if (base == Encoding::ShiftJis) {
        for (int b = 0xa1; b <= 0xdf; ++b) {
            t.single[b] = static_cast<char16_t>(0xff61 + (b - 0xa1));
            t.singleScore[b] = -1.5f;
        }
    }

    for (int b0 = 0x81; b0 <= 0xfe; ++b0) {
        if (base == Encoding::ShiftJis && ((b0 >= 0xa0 && b0 <= 0xdf) || b0 >= 0xfd)) continue;
        if (base == Encoding::EucJp && b0 != 0x8e && b0 < 0xa1) continue;
        for (int b1 = 0x40; b1 <= 0xfe; ++b1) {
            if (b1 == 0x7f) continue;
            if (base == Encoding::Big5 && (b1 >= 0x7f && b1 <= 0xa0)) continue;
            if (base == Encoding::EucJp && b1 < 0xa1) continue;
            if (base == Encoding::EucJp && b0 == 0x8e && b1 > 0xdf) continue;
            const char raw[2] = {static_cast<char>(b0), static_cast<char>(b1)};
            const QString s = dec.decode(QByteArrayView(raw, 2));
            if (dec.hasError()) {
                dec = QStringDecoder(codec, QStringConverter::Flag::Stateless);
                continue;
            }
            if (s.size() != 1) continue;
            const char16_t ch = s[0].unicode();
            if (ch == 0xfffd || ch < 0x80 || (ch >= 0x7f && ch < 0xa0) || (ch >= 0xe000 && ch <= 0xf8ff)) continue;
            const size_t idx = static_cast<size_t>((b0 - 0x80) * 256 + b1);
            t.pair[idx] = ch;

            float sc = 0.0f;
            const bool isPunct = isCommonCjkPunct(ch) || (ch >= 0x3000 && ch <= 0x3017)
                || ch == 0x30fc || ch == 0x30fb || (ch >= 0xff01 && ch <= 0xff1f);
            const bool isKana = ch >= 0x3041 && ch <= 0x30fa;
            const bool isHangul = ch >= 0xac00 && ch <= 0xd7a3;
            const bool isHan = (ch >= 0x3400 && ch <= 0x4dbf) || (ch >= 0x4e00 && ch <= 0x9fff)
                || (ch >= 0xf900 && ch <= 0xfaff);
            const bool isRare = CandidateScorer::rareCharacters(s) > 0;

            if (isPunct) {
                sc = (base == Encoding::EucKr && (ch == 0x3001 || ch == 0x3002 || ch == 0xff0c || ch == 0xff1b)) ? 0.0f : 4.5f;
            } else if (base == Encoding::Gbk) {
                const bool gbL1 = b0 >= 0xb0 && b0 <= 0xd7 && b1 >= 0xa1 && b1 <= 0xfe && (b0 < 0xd7 || b1 <= 0xf9);
                if (gbL1) sc = 4.8f;
                else if (isKana) sc = -1.0f;
                else if (!isRare && isHan) sc = 1.2f;
                else if (!isRare) sc = 1.0f;
                else sc = -3.5f;
            } else if (base == Encoding::Big5) {
                const bool big5L1 = b0 >= 0xa4 && b0 <= 0xc6 && (b0 < 0xc6 || b1 <= 0x7e);
                if (big5L1) sc = 4.8f;
                else if (isKana) sc = -1.5f;
                else if (!isRare && isHan) sc = 1.2f;
                else if (!isRare) sc = 1.0f;
                else sc = -3.5f;
            } else if (base == Encoding::ShiftJis) {
                const bool jisL1 = b0 >= 0x88 && b0 <= 0x98 && (b0 > 0x88 || b1 >= 0x9f) && (b0 < 0x98 || b1 <= 0x72);
                if (isKana) sc = 5.2f;
                else if (jisL1) sc = 4.5f;
                else if (!isRare && isHan) sc = 1.0f;
                else if (!isRare) sc = 1.0f;
                else sc = -3.5f;
            } else if (base == Encoding::EucJp) {
                const bool jisL1 = b0 >= 0xb0 && b0 <= 0xcf && b1 >= 0xa1 && b1 <= 0xfe && (b0 < 0xcf || b1 <= 0xd3);
                if (b0 == 0x8e) sc = -1.5f;
                else if (isKana) sc = 5.2f;
                else if (jisL1) sc = 4.5f;
                else if (!isRare && isHan) sc = 1.0f;
                else if (!isRare) sc = 1.0f;
                else sc = -3.5f;
            } else if (base == Encoding::EucKr) {
                const bool ksHangul = b0 >= 0xb0 && b0 <= 0xc8 && b1 >= 0xa1 && b1 <= 0xfe;
                if (ksHangul) sc = 5.2f;
                else if (isHangul) sc = 1.5f;
                else if (isHan) sc = -1.5f;
                else if (!isRare) sc = 1.0f;
                else sc = -4.0f;
            }
            t.pairScore[idx] = sc;
        }
    }
    t.valid = true;
    return t;
}

const LegacyDecodeTable& legacyDecodeTable(const Encoding to) {
    static const LegacyDecodeTable gbk = buildLegacyDecodeTable(Encoding::Gbk);
    static const LegacyDecodeTable big5 = buildLegacyDecodeTable(Encoding::Big5);
    static const LegacyDecodeTable sjis = buildLegacyDecodeTable(Encoding::ShiftJis);
    static const LegacyDecodeTable euckr = buildLegacyDecodeTable(Encoding::EucKr);
    static const LegacyDecodeTable eucjp = buildLegacyDecodeTable(Encoding::EucJp);
    switch (to) {
    case Encoding::Big5: return big5;
    case Encoding::ShiftJis: return sjis;
    case Encoding::EucKr: return euckr;
    case Encoding::EucJp: return eucjp;
    default: return gbk;
    }
}

// Reconstructs a double-byte legacy encoding (GBK/Big5/Shift-JIS/EUC-KR) from text
// that suffered loss when wrongly read as `from`, using a 2-state Viterbi DP over
// byte slots to realign across lost bytes and disambiguate '?' / '・' markers.
std::optional<QString> partialLegacy(const QString& text, const Encoding from, const Encoding to, const Cancellation& cancel = {}) {
    if (!isPartialLegacyTarget(to) || from == to) return {};
    const auto& table = legacyDecodeTable(to);
    if (!table.valid) return {};

    const QString fromCodec = legacyCodecName(from);
    QStringEncoder fromEncoder(fromCodec, QStringConverter::Flag::Stateless);
    QStringDecoder fromDecoder(fromCodec, QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
    if (!fromEncoder.isValid() || !fromDecoder.isValid()) return {};

    const int inputAnomalies = CandidateScorer::anomalies(text);
    const int nonFffdAnom = inputAnomalies - 8 * static_cast<int>(text.count(QChar(0xfffd)));
    if (nonFffdAnom <= 0) return {};

    const bool hasWinQuestionLoss = (from == Encoding::Gbk || from == Encoding::Gb18030 ||
                                     from == Encoding::Big5 || from == Encoding::EucKr);
    const bool hasWinSjisDotLoss = (from == Encoding::ShiftJis);

    QString result;
    result.reserve(text.size());
    std::vector<int> byteSlots;
    struct DupSlot { size_t slotPos = 0; QList<quint16> alts; };
    std::vector<DupSlot> dupSlots;
    const bool checkDups = (from == Encoding::ShiftJis || from == Encoding::Big5);
    const auto& dupTable = duplicateCodeTable(from);
    qsizetype nativeCommonCount = 0;
    qsizetype rareOutCount = 0;
    qsizetype holeCount = 0;

    auto scoreWindowWithDp = [&](const std::vector<int>& slotVec, const size_t winBeg, const size_t winEnd) -> double {
        const size_t len = winEnd - winBeg;
        constexpr float NegInf = -1e30f;
        std::vector<std::array<float, 2>> dp(len + 1, {NegInf, NegInf});
        struct Back { int prev = -1; uint8_t prevHole = 0; char16_t ch = 0; };
        std::vector<std::array<Back, 2>> back(len + 1);
        dp[0][0] = 0.0f;
        for (size_t i = 0; i < len; ++i) {
            const int s0 = slotVec[winBeg + i];
            for (uint8_t h = 0; h < 2; ++h) {
                const float cur = dp[i][h];
                if (cur <= NegInf / 2) continue;
                if (s0 >= 0) {
                    if (s0 >= 0x80 && i + 1 < len && slotVec[winBeg + i + 1] >= 0) {
                        const size_t idx = static_cast<size_t>((s0 - 0x80) * 256 + slotVec[winBeg + i + 1]);
                        if (const char16_t ch = table.pair[idx]; ch != 0) {
                            const float sc = cur + table.pairScore[idx];
                            if (sc > dp[i + 2][0]) { dp[i + 2][0] = sc; back[i + 2][0] = {static_cast<int>(i), h, ch}; }
                        }
                    }
                    if (const char16_t ch = table.single[static_cast<size_t>(s0)]; ch != 0) {
                        const float sc = cur + table.singleScore[static_cast<size_t>(s0)];
                        if (sc > dp[i + 1][0]) { dp[i + 1][0] = sc; back[i + 1][0] = {static_cast<int>(i), h, ch}; }
                    }
                    const float skipCost = cur + ((h == 1) ? -2.2f : -5.5f);
                    if (skipCost > dp[i + 1][1]) { dp[i + 1][1] = skipCost; back[i + 1][1] = {static_cast<int>(i), h, 0}; }
                } else {
                    const float holeCost = cur + ((h == 1) ? -0.3f : -3.0f);
                    if (holeCost > dp[i + 1][1]) { dp[i + 1][1] = holeCost; back[i + 1][1] = {static_cast<int>(i), h, 0}; }
                }
            }
        }
        uint8_t curH = dp[len][0] >= dp[len][1] ? 0 : 1;
        double total = dp[len][curH];
        if (total <= NegInf / 2) return total;
        if (to == Encoding::Gbk || to == Encoding::Gb18030 || to == Encoding::Big5) {
            QString decoded;
            size_t p = len;
            while (p > 0) {
                const auto& b = back[p][curH];
                if (b.prev < 0) break;
                if (b.ch != 0) decoded += QChar(b.ch);
                p = static_cast<size_t>(b.prev);
                curH = b.prevHole;
            }
            std::ranges::reverse(decoded);
            const auto& lm = wordLm();
            for (qsizetype k = 0; k < decoded.size(); ++k) {
                if (const quint32 f1 = lm.lookup(decoded.constData() + k, 1); f1 > 0)
                    total += 0.35 * std::log(static_cast<double>(f1) + 1.0);
                if (k + 2 <= decoded.size())
                    if (const quint32 f2 = lm.lookup(decoded.constData() + k, 2); f2 > 0)
                        total += 3.0 + std::log(static_cast<double>(f2) + 1.0);
                if (k + 3 <= decoded.size())
                    if (const quint32 f3 = lm.lookup(decoded.constData() + k, 3); f3 > 0)
                        total += 4.5 + std::log(static_cast<double>(f3) + 1.0);
            }
        }
        return total;
    };

    auto resolveDupSlots = [&] {
        if (dupSlots.empty()) return;
        size_t c = 0;
        while (c < dupSlots.size()) {
            size_t cEnd = c + 1;
            while (cEnd < dupSlots.size() && cEnd - c < 6 &&
                   dupSlots[cEnd].slotPos - dupSlots[cEnd - 1].slotPos <= 8) {
                ++cEnd;
            }
            const size_t winBeg = dupSlots[c].slotPos > 8 ? dupSlots[c].slotPos - 8 : 0;
            const size_t winEnd = std::min(byteSlots.size(), dupSlots[cEnd - 1].slotPos + 10);
            double bestSc = -1e30;
            std::vector<quint16> bestChoice(cEnd - c, 0);
            std::vector<quint16> curChoice(cEnd - c, 0);
            auto dfs = [&](auto&& self, const size_t k) -> void {
                if (k == cEnd - c) {
                    const double sc = scoreWindowWithDp(byteSlots, winBeg, winEnd);
                    if (sc > bestSc) { bestSc = sc; bestChoice = curChoice; }
                    return;
                }
                const auto& ds = dupSlots[c + k];
                for (const quint16 code : ds.alts) {
                    byteSlots[ds.slotPos] = static_cast<unsigned char>(code >> 8);
                    byteSlots[ds.slotPos + 1] = static_cast<unsigned char>(code & 0xff);
                    curChoice[k] = code;
                    self(self, k + 1);
                }
            };
            dfs(dfs, 0);
            for (size_t k = 0; k < cEnd - c; ++k) {
                const auto& ds = dupSlots[c + k];
                byteSlots[ds.slotPos] = static_cast<unsigned char>(bestChoice[k] >> 8);
                byteSlots[ds.slotPos + 1] = static_cast<unsigned char>(bestChoice[k] & 0xff);
            }
            c = cEnd;
        }
        dupSlots.clear();
    };

    auto flushSlots = [&] {
        if (byteSlots.empty()) { dupSlots.clear(); return; }
        resolveDupSlots();
        const size_t n = byteSlots.size();
        constexpr float NegInf = -1e30f;
        struct Back {
            int prev = -1;
            uint8_t prevHole = 0;
            uint8_t kind = 0; // 0=hole(emit FFFD if !prevHole), 1=1 char, 2=2 chars
            char16_t ch1 = 0;
            char16_t ch2 = 0;
            float charScore = 0.0f;
        };
        std::vector<std::array<float, 2>> dp(n + 1, {NegInf, NegInf});
        std::vector<std::array<Back, 2>> back(n + 1);
        dp[0][0] = 0.0f;

        auto relax = [&](const size_t nextPos, const uint8_t nextHole, const float sc, const Back& b) {
            if (sc > dp[nextPos][nextHole]) {
                dp[nextPos][nextHole] = sc;
                back[nextPos][nextHole] = b;
            }
        };

        for (size_t i = 0; i < n; ++i) {
            const int s0 = byteSlots[i];
            for (uint8_t h = 0; h < 2; ++h) {
                const float cur = dp[i][h];
                if (cur <= NegInf / 2) continue;

                if (s0 >= 0) {
                    // 1. Double-byte character in target codec.
                    if (s0 >= 0x80 && i + 1 < n && byteSlots[i + 1] >= 0) {
                        const size_t idx = static_cast<size_t>((s0 - 0x80) * 256 + byteSlots[i + 1]);
                        if (const char16_t ch = table.pair[idx]; ch != 0) {
                            const float sc = table.pairScore[idx];
                            relax(i + 2, 0, cur + sc, {static_cast<int>(i), h, 1, ch, 0, sc});
                        }
                    }
                    // 2. Double-byte spanning a literal Shift-JIS '・' (81 45): [s0, 0x81] + 'E',
                    //    only when it forms a common character directly before an ASCII word.
                    if (s0 >= 0x80 && i + 1 < n && byteSlots[i + 1] == SlotSjisDot) {
                        const int afterDot = (i + 2 < n) ? byteSlots[i + 2] : -1;
                        const bool followedByAsciiWord = afterDot >= 0 && afterDot < 0x80 && QChar(afterDot).isLetterOrNumber();
                        if (followedByAsciiWord) {
                            const size_t idx = static_cast<size_t>((s0 - 0x80) * 256 + 0x81);
                            if (const char16_t ch = table.pair[idx]; ch != 0 && table.pairScore[idx] >= 3.5f) {
                                const float sc = table.pairScore[idx] + 1.2f;
                                relax(i + 2, 0, cur + sc, {static_cast<int>(i), h, 2, ch, u'E', table.pairScore[idx]});
                            }
                        }
                    }
                    // 3. Single-byte character (ASCII, or Shift-JIS halfwidth kana).
                    if (const char16_t ch = table.single[static_cast<size_t>(s0)]; ch != 0) {
                        const float sc = table.singleScore[static_cast<size_t>(s0)];
                        relax(i + 1, 0, cur + sc, {static_cast<int>(i), h, 1, ch, 0, sc});
                    }
                    // 4. Skip one orphaned byte to realign (cheap if continuing an active hole, costly to start one).
                    const float skipCost = (h == 1) ? -2.2f : -5.5f;
                    relax(i + 1, 1, cur + skipCost, {static_cast<int>(i), h, 0, 0, 0, 0.0f});
                } else if (s0 == SlotHole || s0 == SlotSjisSub) {
                    const float holeCost = (h == 1) ? -0.3f : -3.0f;
                    relax(i + 1, 1, cur + holeCost, {static_cast<int>(i), h, 0, 0, 0, 0.0f});
                    // ICU Shift-JIS U+001A represents 0x80 or 0xA0.
                    if (s0 == SlotSjisSub && i + 1 < n && byteSlots[i + 1] >= 0) {
                        for (const int b : {0x80, 0xa0}) {
                            const size_t idx = static_cast<size_t>((b - 0x80) * 256 + byteSlots[i + 1]);
                            if (const char16_t ch = table.pair[idx]; ch != 0) {
                                const float sc = table.pairScore[idx] - 0.5f;
                                relax(i + 2, 0, cur + sc, {static_cast<int>(i), h, 1, ch, 0, table.pairScore[idx]});
                            }
                        }
                    }
                } else if (s0 == SlotQuestion) {
                    const bool prevHigh = i > 0 && (byteSlots[i - 1] >= 0x80 || byteSlots[i - 1] < 0);
                    const bool nextHigh = i + 1 < n && (byteSlots[i + 1] >= 0x80 || byteSlots[i + 1] < 0);
                    const bool qRun = (i > 0 && byteSlots[i - 1] == SlotQuestion) || (i + 1 < n && byteSlots[i + 1] == SlotQuestion);
                    const bool betweenNonAscii = prevHigh && nextHigh;
                    // Option A: literal '?'
                    const float litScore = (betweenNonAscii || qRun) ? -2.0f : 1.0f;
                    relax(i + 1, 0, cur + litScore, {static_cast<int>(i), h, 1, u'?', 0, 1.0f});
                    // Option B: Windows loss hole
                    const float holeCost = (h == 1) ? -0.3f : ((betweenNonAscii || qRun) ? -0.5f : -2.0f);
                    relax(i + 1, 1, cur + holeCost, {static_cast<int>(i), h, 0, 0, 0, 0.0f});
                } else if (s0 == SlotSjisDot) {
                    // Option A: literal Shift-JIS '・' (81 45)
                    const size_t idx = static_cast<size_t>((0x81 - 0x80) * 256 + 0x45);
                    if (const char16_t ch = table.pair[idx]; ch != 0) {
                        const float sc = table.pairScore[idx];
                        relax(i + 1, 0, cur + sc, {static_cast<int>(i), h, 1, ch, 0, sc});
                    }
                    // Option B: Windows CP932 loss hole
                    const float holeCost = (h == 1) ? -0.3f : -2.0f;
                    relax(i + 1, 1, cur + holeCost, {static_cast<int>(i), h, 0, 0, 0, 0.0f});
                }
            }
        }

        uint8_t curHole = (dp[n][0] >= dp[n][1]) ? 0 : 1;
        if (dp[n][curHole] <= NegInf / 2) {
            byteSlots.clear();
            return;
        }
        std::vector<char16_t> outChars;
        outChars.reserve(n);
        size_t pos = n;
        while (pos > 0) {
            const auto& b = back[pos][curHole];
            if (b.prev < 0) break;
            if (b.kind == 2) {
                outChars.push_back(b.ch2);
                outChars.push_back(b.ch1);
                if (b.charScore >= 3.5f) ++nativeCommonCount;
                else if (b.charScore < 0.0f) ++rareOutCount;
            } else if (b.kind == 1) {
                outChars.push_back(b.ch1);
                if (b.ch1 >= 0x80) {
                    if (b.charScore >= 3.5f) ++nativeCommonCount;
                    else if (b.charScore < 0.0f) ++rareOutCount;
                }
            } else {
                if (b.prevHole == 0) {
                    outChars.push_back(0xfffd);
                    ++holeCount;
                }
            }
            pos = static_cast<size_t>(b.prev);
            curHole = b.prevHole;
        }
        for (auto it = outChars.rbegin(); it != outChars.rend(); ++it) result += QChar(*it);
        byteSlots.clear();
    };

    for (qsizetype i = 0; i < text.size(); ++i) {
        if ((i & 255) == 0 && cancel && cancel->load()) return {};
        const auto length = text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate() ? 2 : 1;
        const QStringView character(text.constData() + i, length);
        i += length - 1;
        // Newlines are unambiguous boundaries in all supported legacy encodings; flush to keep DP windows small.
        if (length == 1 && (character[0] == '\n' || character[0] == '\r')) {
            flushSlots();
            result += character[0];
            continue;
        }
        if (length == 1 && character[0] == QChar(0xfffd)) {
            byteSlots.push_back(SlotHole);
            continue;
        }
        if (length == 1 && character[0] == QChar(0x001a)) {
            byteSlots.push_back(from == Encoding::ShiftJis ? SlotSjisSub : SlotHole);
            continue;
        }
        if (length == 1 && hasWinQuestionLoss && character[0] == QChar('?')) {
            byteSlots.push_back(SlotQuestion);
            continue;
        }
        if (length == 1 && hasWinSjisDotLoss && character[0] == QChar(0x30fb)) {
            byteSlots.push_back(SlotSjisDot);
            continue;
        }
        if (length == 1) {
            if (const int sb = windowsSingleByte(from, character[0].unicode()); sb >= 0) {
                byteSlots.push_back(sb);
                continue;
            }
        }
        bool encoded = false;
        if (character.isValidUtf16()) {
            const QByteArray bytes = fromEncoder(character);
            if (fromEncoder.hasError()) {
                fromEncoder = QStringEncoder(fromCodec, QStringConverter::Flag::Stateless);
            } else {
                const QString restored = fromDecoder(bytes);
                if (fromDecoder.hasError()) {
                    fromDecoder = QStringDecoder(fromCodec, QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
                } else if (restored == character) {
                    if (checkDups && length == 1 && bytes.size() == 2 && dupTable.isDup[character[0].unicode()]) {
                        dupSlots.push_back({byteSlots.size(), dupTable.alternatives.value(character[0].unicode())});
                    }
                    for (const char b : bytes) byteSlots.push_back(static_cast<unsigned char>(b));
                    encoded = true;
                }
            }
        }
        if (!encoded) {
            flushSlots();
            result += character.toString();
        }
    }
    flushSlots();

    if (nativeCommonCount < 2) return {};
    if (holeCount > nativeCommonCount * 2) return {};
    if (rareOutCount * 2 > nativeCommonCount) return {};

    result.replace(QRegularExpression("\\x{FFFD}+"), QString(QChar(0xfffd)));
    const int inputBaseAnom = std::max(0, inputAnomalies - 7 * static_cast<int>(text.count(QChar(0xfffd))));
    const int resultBaseAnom = std::max(0, CandidateScorer::anomalies(result) - 7 * static_cast<int>(result.count(QChar(0xfffd))));
    if (result == text || resultBaseAnom >= inputBaseAnom) return {};
    return result;
}

// Reconstructs single-byte Cyrillic text (Windows-1251 / KOI8-R / CP866) when
// it was read through a double-byte CJK codec with Windows '?' / '・' / U+FFFD loss.
std::optional<QString> partialCyrillic(const QString& text, const Encoding from, const Encoding to, const Cancellation& cancel = {}) {
    if (!isCyrillicCodec(to) || from == to) return {};
    const QString fromCodec = legacyCodecName(from);
    const QString toCodec = legacyCodecName(to);
    QStringEncoder fromEnc(fromCodec, QStringConverter::Flag::Stateless);
    QStringDecoder fromDec(fromCodec, QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
    QStringDecoder toDec(toCodec, QStringConverter::Flag::Stateless);
    if (!fromEnc.isValid() || !fromDec.isValid() || !toDec.isValid()) return {};

    const int inputAnomalies = CandidateScorer::anomalies(text);
    const int nonFffdAnom = inputAnomalies - 8 * static_cast<int>(text.count(QChar(0xfffd)));
    if (nonFffdAnom <= 0) return {};

    const bool hasWinQuestionLoss = (from == Encoding::Gbk || from == Encoding::Gb18030 ||
                                     from == Encoding::Big5 || from == Encoding::EucKr);
    const bool hasWinSjisDotLoss = (from == Encoding::ShiftJis);

    QString result;
    result.reserve(text.size() * 2);
    qsizetype ruLower = 0, ruUpper = 0, nonRuCyr = 0, holeCount = 0;

    auto decodeByte = [&](const unsigned char b) {
        if (b < 0x80) {
            result += QChar(b);
            return;
        }
        const char raw = static_cast<char>(b);
        const QString s = toDec.decode(QByteArrayView(&raw, 1));
        if (toDec.hasError()) {
            toDec = QStringDecoder(toCodec, QStringConverter::Flag::Stateless);
            result += QChar(0xfffd);
            ++holeCount;
            return;
        }
        if (s.size() == 1) {
            const char16_t u = s[0].unicode();
            if ((u >= 0x0430 && u <= 0x044f) || u == 0x0451) ++ruLower;
            else if ((u >= 0x0410 && u <= 0x042f) || u == 0x0401) ++ruUpper;
            else if (u >= 0x0400 && u <= 0x04ff) ++nonRuCyr;
            result += s;
        }
    };

    for (qsizetype i = 0; i < text.size(); ++i) {
        if ((i & 255) == 0 && cancel && cancel->load()) return {};
        const auto len = text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate() ? 2 : 1;
        const QStringView ch(text.constData() + i, len);
        i += len - 1;
        if (len == 1 && (ch[0] == QChar(0xfffd) || ch[0] == QChar(0x001a) ||
                         (hasWinSjisDotLoss && ch[0] == QChar(0x30fb)))) {
            result += QChar(0xfffd);
            ++holeCount;
            continue;
        }
        if (len == 1 && hasWinQuestionLoss && ch[0] == QChar('?')) {
            const bool endsSentence = (i + 1 == text.size() || text[i + 1] == '\n' || text[i + 1] == '\r')
                && i > 0 && text[i - 1].unicode() < 0x80;
            if (endsSentence) {
                result += QChar('?');
            } else {
                result += QChar(0xfffd);
                ++holeCount;
            }
            continue;
        }
        if (len == 1) {
            if (const int sb = windowsSingleByte(from, ch[0].unicode()); sb >= 0) {
                decodeByte(static_cast<unsigned char>(sb));
                continue;
            }
        }
        if (ch.isValidUtf16()) {
            const QByteArray b = fromEnc(ch);
            if (fromEnc.hasError()) {
                fromEnc = QStringEncoder(fromCodec, QStringConverter::Flag::Stateless);
                result += ch.toString();
            } else {
                const QString restored = fromDec(b);
                if (fromDec.hasError()) {
                    fromDec = QStringDecoder(fromCodec, QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
                    result += ch.toString();
                } else if (restored == ch) {
                    for (const char byte : b) decodeByte(static_cast<unsigned char>(byte));
                } else {
                    result += ch.toString();
                }
            }
        } else {
            result += ch.toString();
        }
    }

    const qsizetype ruTotal = ruLower + ruUpper;
    if (ruTotal < 4 || ruLower < ruUpper || nonRuCyr * 4 > ruTotal || holeCount > ruTotal) return {};
    result.replace(QRegularExpression("\\x{FFFD}+"), QString(QChar(0xfffd)));
    const int inputBaseAnom = std::max(0, inputAnomalies - 7 * static_cast<int>(text.count(QChar(0xfffd))));
    const int resultBaseAnom = std::max(0, CandidateScorer::anomalies(result) - 7 * static_cast<int>(result.count(QChar(0xfffd))));
    if (result == text || resultBaseAnom >= inputBaseAnom) return {};
    return result;
}

// Reconstructs surviving characters when UTF-16LE/BE bytes were read lossily as UTF-8
// (producing NUL bytes alongside U+FFFD and surviving ASCII/2-byte UTF-8 byte runs).
std::optional<QString> partialUtf16(const QString& text, const Encoding to, const Cancellation& cancel = {}) {
    if (to != Encoding::Utf16LE && to != Encoding::Utf16BE) return {};
    if (!text.contains(QChar(0)) || !text.contains(QChar(0xfffd))) return {};
    const bool little = (to == Encoding::Utf16LE);

    const int inputAnomalies = CandidateScorer::anomalies(text);
    std::vector<int> byteSlots;
    byteSlots.reserve(static_cast<size_t>(text.size()) * 2);
    int nulCount = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if ((i & 255) == 0 && cancel && cancel->load()) return {};
        const char16_t u = text[i].unicode();
        if (u == 0xfffd) {
            byteSlots.push_back(SlotHole);
            continue;
        }
        if (u == 0) ++nulCount;
        const auto len = text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate() ? 2 : 1;
        const QByteArray utf8 = QStringView(text.constData() + i, len).toUtf8();
        i += len - 1;
        for (const char b : utf8) byteSlots.push_back(static_cast<unsigned char>(b));
    }
    if (nulCount < 2 || byteSlots.size() < 4) return {};

    // Solve in bounded chunks (split at clear UTF-16 newline anchors when present) via 2-state DP.
    QString result;
    result.reserve(text.size());
    qsizetype goodChars = 0, holeCount = 0;

    auto decodeChunk = [&](const size_t beg, const size_t end) {
        const size_t n = end - beg;
        if (n == 0) return;
        constexpr float NegInf = -1e30f;
        struct Back { int prev = -1; uint8_t prevHole = 0; char16_t ch = 0; bool isHole = false; bool isGood = false; };
        std::vector<std::array<float, 2>> dp(n + 1, {NegInf, NegInf});
        std::vector<std::array<Back, 2>> back(n + 1);
        dp[0][0] = 0.0f;

        for (size_t i = 0; i < n; ++i) {
            const int s0 = byteSlots[beg + i];
            for (uint8_t h = 0; h < 2; ++h) {
                const float cur = dp[i][h];
                if (cur <= NegInf / 2) continue;
                if (s0 >= 0 && i + 1 < n && byteSlots[beg + i + 1] >= 0) {
                    const int s1 = byteSlots[beg + i + 1];
                    const char16_t u = little
                        ? static_cast<char16_t>(s0 | (s1 << 8))
                        : static_cast<char16_t>((s0 << 8) | s1);
                    const bool isAsciiPrint = u == '\n' || u == '\r' || u == '\t' || (u >= 0x20 && u <= 0x7e);
                    const bool isPunct = isCommonCjkPunct(u) || (u >= 0x3000 && u <= 0x3017) || (u >= 0xff01 && u <= 0xff1f);
                    const bool isCjk = (u >= 0x3400 && u <= 0x9fff) || (u >= 0x3041 && u <= 0x30ff) || (u >= 0xac00 && u <= 0xd7a3);
                    if (isAsciiPrint || isPunct || isCjk) {
                        float sc = 0.0f;
                        bool good = false;
                        if (isAsciiPrint) { sc = 4.5f; good = true; }
                        else if (isPunct) { sc = 4.5f; good = true; }
                        else {
                            const QString chStr(1, QChar(u));
                            if (CandidateScorer::rareCharacters(chStr) == 0) { sc = 4.5f; good = true; }
                            else sc = -1.0f;
                        }
                        if (cur + sc > dp[i + 2][0]) {
                            dp[i + 2][0] = cur + sc;
                            back[i + 2][0] = {static_cast<int>(i), h, u, false, good};
                        }
                    }
                }
                const float holeCost = (s0 < 0) ? (h == 1 ? -0.3f : -2.5f) : (h == 1 ? -1.8f : -5.0f);
                if (cur + holeCost > dp[i + 1][1]) {
                    dp[i + 1][1] = cur + holeCost;
                    back[i + 1][1] = {static_cast<int>(i), h, 0, true, false};
                }
            }
        }
        uint8_t curH = dp[n][0] >= dp[n][1] ? 0 : 1;
        if (dp[n][curH] <= NegInf / 2) return;
        std::vector<char16_t> out;
        out.reserve(n / 2 + 1);
        size_t pos = n;
        while (pos > 0) {
            const auto& b = back[pos][curH];
            if (b.prev < 0) break;
            if (b.isHole) {
                if (b.prevHole == 0) { out.push_back(0xfffd); ++holeCount; }
            } else {
                out.push_back(b.ch);
                if (b.isGood) ++goodChars;
            }
            pos = static_cast<size_t>(b.prev);
            curH = b.prevHole;
        }
        for (auto it = out.rbegin(); it != out.rend(); ++it) result += QChar(*it);
    };

    constexpr size_t ChunkLimit = 4096;
    size_t start = 0;
    for (size_t i = 0; i < byteSlots.size(); ++i) {
        if ((i & 255) == 0 && cancel && cancel->load()) return {};
        const bool nlAnchor = i + 1 < byteSlots.size() &&
            ((little && byteSlots[i] == '\n' && byteSlots[i + 1] == 0) ||
             (!little && byteSlots[i] == 0 && byteSlots[i + 1] == '\n'));
        if (nlAnchor && i + 2 - start >= 256) {
            decodeChunk(start, i + 2);
            start = i + 2;
            ++i;
        } else if (i - start >= ChunkLimit && byteSlots[i] == SlotHole) {
            decodeChunk(start, i + 1);
            start = i + 1;
        }
    }
    decodeChunk(start, byteSlots.size());

    if (goodChars < 4 || holeCount > goodChars * 2) return {};
    result.replace(QRegularExpression("\\x{FFFD}+"), QString(QChar(0xfffd)));
    const int inputBaseAnom = std::max(0, inputAnomalies - 7 * static_cast<int>(text.count(QChar(0xfffd))));
    const int resultBaseAnom = std::max(0, CandidateScorer::anomalies(result) - 7 * static_cast<int>(result.count(QChar(0xfffd))));
    if (result == text || resultBaseAnom >= inputBaseAnom) return {};
    return result;
}

struct DupResolvedResult {
    QString text;
    bool usedNonCanonical = false;
    bool ambiguous = false;
};

// Scores a decoded window for duplicate-code disambiguation (e.g. Shift-JIS NEC/IBM
// duplicate codes EDxx vs FAxx, or Big5 A2xx vs F9xx).
double scoreDupWindow(const QByteArrayView bytes, const QString& decoded, const Encoding to) {
    double score = 0.0;
    for (const QChar c : decoded) {
        const auto u = c.unicode();
        if (u == 0xfffd) score -= 25.0;
        else if (u >= 0xe000 && u <= 0xf8ff) score -= 14.0;
        else if ((u < 32 && c != '\n' && c != '\r' && c != '\t') || (u >= 0x7f && u < 0xa0)) score -= 15.0;
        else score += 1.5;
    }
    score -= 10.0 * CandidateScorer::rareCharacters(decoded);
    score -= 4.0 * CandidateScorer::scriptPenalty(decoded, to);

    if (isPartialLegacyTarget(to)) {
        const auto& table = legacyDecodeTable(to);
        const auto* raw = reinterpret_cast<const unsigned char*>(bytes.data());
        for (qsizetype i = 0; i < bytes.size();) {
            if (raw[i] < 0x80 || (to == Encoding::ShiftJis && raw[i] >= 0xa1 && raw[i] <= 0xdf)) {
                score += table.singleScore[raw[i]];
                ++i;
            } else if (i + 1 < bytes.size()) {
                score += table.pairScore[static_cast<size_t>((raw[i] - 0x80) * 256 + raw[i + 1])];
                i += 2;
            } else {
                ++i;
            }
        }
    }
    if (to == Encoding::Gbk || to == Encoding::Gb18030 || to == Encoding::Big5 || to == Encoding::Utf8) {
        const auto& lm = wordLm();
        for (qsizetype k = 0; k < decoded.size(); ++k) {
            if (const quint32 f1 = lm.lookup(decoded.constData() + k, 1); f1 > 0)
                score += 0.35 * std::log(static_cast<double>(f1) + 1.0);
            if (k + 2 <= decoded.size())
                if (const quint32 f2 = lm.lookup(decoded.constData() + k, 2); f2 > 0)
                    score += 3.0 + std::log(static_cast<double>(f2) + 1.0);
            if (k + 3 <= decoded.size())
                if (const quint32 f3 = lm.lookup(decoded.constData() + k, 3); f3 > 0)
                    score += 4.5 + std::log(static_cast<double>(f3) + 1.0);
        }
    }
    return score;
}

// When `text` contains duplicate-code characters in `from` (Shift-JIS / Big5),
// tests all valid 2-byte codes for each cluster of duplicates and selects the
// combination that decodes most cleanly in `to`. Marks `usedNonCanonical` when
// a non-canonical code beats Qt's default encoding, and `ambiguous` when another
// valid reading scores almost as well.
std::optional<DupResolvedResult> resolveDuplicateCodes(const QString& text, const QByteArray& baseBytes,
                                                       const Encoding from, const Encoding to) {
    if (from != Encoding::ShiftJis && from != Encoding::Big5) return {};
    if (to != Encoding::Utf8 && !isPartialLegacyTarget(to)) return {};
    const auto& dupTable = duplicateCodeTable(from);

    // Map each duplicate character in `text` to its exact 2-byte offset in `baseBytes`.
    struct DupPos { qsizetype byteOffset = 0; quint16 canonical = 0; QList<quint16> alts; };
    QList<DupPos> dups;
    const QString fromCodec = legacyCodecName(from);
    QStringEncoder fromEnc(fromCodec, QStringConverter::Flag::Stateless);
    if (!fromEnc.isValid()) return {};
    qsizetype bytePos = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const auto len = text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate() ? 2 : 1;
        const QStringView ch(text.constData() + i, len);
        i += len - 1;
        if (len == 1 && windowsSingleByte(from, ch[0].unicode()) >= 0) {
            ++bytePos;
            continue;
        }
        const QByteArray b = fromEnc(ch);
        if (fromEnc.hasError()) return {};
        if (len == 1 && b.size() == 2 && dupTable.isDup[ch[0].unicode()] && bytePos + 2 <= baseBytes.size()) {
            const quint16 canon = (static_cast<quint16>(static_cast<unsigned char>(baseBytes[bytePos])) << 8)
                                | static_cast<unsigned char>(baseBytes[bytePos + 1]);
            dups.append({bytePos, canon, dupTable.alternatives.value(ch[0].unicode())});
        }
        bytePos += b.size();
    }
    if (dups.isEmpty() || bytePos != baseBytes.size()) return {};

    // Find safe character boundaries in `baseBytes` when decoding as `to` (for long inputs).
    QByteArray resolved = baseBytes;
    const QString toCodec = legacyCodecName(to);
    QStringDecoder toDec(toCodec, QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
    if (!toDec.isValid()) return {};

    auto decodeWindow = [&](const QByteArrayView view) -> std::optional<QString> {
        const QString s = toDec.decode(view);
        if (toDec.hasError()) {
            toDec = QStringDecoder(toCodec, QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
            return {};
        }
        if (!s.isValidUtf16()) return {};
        return s;
    };

    // Precompute valid character start offsets in `baseBytes` for aligning long-text windows.
    std::vector<qsizetype> charBounds;
    if (baseBytes.size() > 128) {
        const auto* raw = reinterpret_cast<const unsigned char*>(baseBytes.constData());
        const qsizetype n = baseBytes.size();
        for (qsizetype p = 0; p < n;) {
            charBounds.push_back(p);
            if (to == Encoding::Utf8) {
                if (raw[p] < 0x80) ++p;
                else if (raw[p] >= 0xc2 && raw[p] <= 0xdf && p + 2 <= n) p += 2;
                else if (raw[p] >= 0xe0 && raw[p] <= 0xef && p + 3 <= n) p += 3;
                else if (raw[p] >= 0xf0 && raw[p] <= 0xf4 && p + 4 <= n) p += 4;
                else ++p;
            } else {
                if (raw[p] < 0x80 || (to == Encoding::ShiftJis && raw[p] >= 0xa1 && raw[p] <= 0xdf)) ++p;
                else if (p + 2 <= n) p += 2;
                else ++p;
            }
        }
        charBounds.push_back(n);
    }

    bool usedNonCanonical = false;
    bool ambiguous = false;
    qsizetype c = 0;
    while (c < dups.size()) {
        qsizetype cEnd = c + 1;
        while (cEnd < dups.size() && cEnd - c < 6 &&
               dups[cEnd].byteOffset - dups[cEnd - 1].byteOffset <= 10) {
            ++cEnd;
        }
        qsizetype winBeg = 0;
        qsizetype winEnd = resolved.size();
        if (resolved.size() > 128 && !charBounds.empty()) {
            const qsizetype firstOff = dups[c].byteOffset;
            const qsizetype lastOff = dups[cEnd - 1].byteOffset + 2;
            auto itBeg = std::upper_bound(charBounds.begin(), charBounds.end(), std::max<qsizetype>(0, firstOff - 8));
            if (itBeg != charBounds.begin()) --itBeg;
            winBeg = *itBeg;
            auto itEnd = std::lower_bound(charBounds.begin(), charBounds.end(), std::min<qsizetype>(resolved.size(), lastOff + 8));
            winEnd = (itEnd != charBounds.end()) ? *itEnd : resolved.size();
        }

        double bestScore = -1e30;
        double secondScore = -1e30;
        QList<quint16> bestCodes(cEnd - c, 0);
        QList<quint16> curCodes(cEnd - c, 0);
        bool anyValid = false;

        auto dfs = [&](auto&& self, const qsizetype k) -> void {
            if (k == cEnd - c) {
                const QByteArrayView view(resolved.constData() + winBeg, winEnd - winBeg);
                const auto dec = decodeWindow(view);
                if (!dec) return;
                const double sc = scoreDupWindow(view, *dec, to);
                anyValid = true;
                if (sc > bestScore) {
                    secondScore = bestScore;
                    bestScore = sc;
                    bestCodes = curCodes;
                } else if (sc > secondScore) {
                    secondScore = sc;
                }
                return;
            }
            const auto& d = dups[c + k];
            for (const quint16 code : d.alts) {
                resolved[d.byteOffset] = static_cast<char>(code >> 8);
                resolved[d.byteOffset + 1] = static_cast<char>(code & 0xff);
                curCodes[k] = code;
                self(self, k + 1);
            }
        };
        dfs(dfs, 0);

        if (!anyValid) {
            // Restore canonical bytes for this cluster if no combination decoded cleanly.
            for (qsizetype k = 0; k < cEnd - c; ++k) {
                const auto& d = dups[c + k];
                resolved[d.byteOffset] = static_cast<char>(d.canonical >> 8);
                resolved[d.byteOffset + 1] = static_cast<char>(d.canonical & 0xff);
            }
            return {};
        }
        for (qsizetype k = 0; k < cEnd - c; ++k) {
            const auto& d = dups[c + k];
            resolved[d.byteOffset] = static_cast<char>(bestCodes[k] >> 8);
            resolved[d.byteOffset + 1] = static_cast<char>(bestCodes[k] & 0xff);
            if (bestCodes[k] != d.canonical) usedNonCanonical = true;
        }
        if (secondScore > -1e29 && bestScore - secondScore < 2.5) ambiguous = true;
        c = cEnd;
    }

    const auto fullDecoded = decodeWindow(resolved);
    if (!fullDecoded) return {};
    return DupResolvedResult{.text = *fullDecoded, .usedNonCanonical = usedNonCanonical, .ambiguous = ambiguous};
}
QList<Candidate> generateSingle(const QString& text, const Cancellation& cancel, bool& limited) {
    Candidate original{.text = text, .path = {}};
    original.score = CandidateScorer::score(original);
    original.anomalies = CandidateScorer::anomalies(text);
    QList<Candidate> all{original}, frontier{original};
    QSet seen{text};
    // UTF-16/32 byte detection belongs to the file analyzer. Adding them to
    // Unicode-string inversion would manufacture unrelated wide-codec text.
    const auto encodings = EncodingConverter::supported(false);
    for (int depth = 0; depth < 2; ++depth) {
        QList<Candidate> next;
        for (const auto& parent : frontier) {
            if (std::ranges::any_of(parent.path, [](const auto& step) { return step.partial; })) continue;
            for (const auto kind : {EscapeKind::HtmlEntity, EscapeKind::JsonUnicode}) {
                if (cancel && cancel->load()) return all;
                if (kind == EscapeKind::HtmlEntity && !parent.text.contains(u'&')) continue;
                if (kind == EscapeKind::JsonUnicode && !parent.text.contains(QStringView(u"\\u"))) continue;
                const auto decoded = EscapeRecovery::decode(parent.text, kind);
                if (!decoded || seen.contains(decoded->text)) continue;
                Candidate candidate{.text = decoded->text, .path = parent.path};
                candidate.path.append(Transformation{.encodeAs = Encoding::Utf8, .decodeAs = Encoding::Utf8, .escape = kind});
                candidate.anomalies = CandidateScorer::anomalies(candidate.text);
                if (candidate.anomalies >= parent.anomalies) continue;
                candidate.reversible = decoded->reversible && parent.reversible;
                candidate.score = CandidateScorer::score(candidate);
                seen.insert(candidate.text);
                next.append(candidate);
                all.append(candidate);
                if (all.size() >= 100) { limited = true; return all; }
            }
            qsizetype cjk = 0;
            bool hasNonAscii = false, hasCjkAny = false, hasHalfwidthKana = false, hasPua = false, hasCyrillic = false, hasCp437Cue = false;
            bool hasFffd = false, hasSub = false, hasQuestion = false, hasSjisDot = false, hasNul = false;
            for (const QChar ch : parent.text) {
                const auto u = ch.unicode();
                if (u >= 0x80) hasNonAscii = true;
                if (u == 0x30fb) hasSjisDot = true;
                if (u >= 0x3400 && u <= 0x9fff) { ++cjk; hasCjkAny = true; }
                else if ((u >= 0x3041 && u <= 0x30ff) || (u >= 0xac00 && u <= 0xd7a3)) hasCjkAny = true;
                else if (u >= 0xff61 && u <= 0xff9f) hasHalfwidthKana = true;
                else if (u >= 0xe000 && u <= 0xf8ff) hasPua = true;
                else if (u >= 0x0400 && u <= 0x04ff) hasCyrillic = true;
                else if ((u >= 0x2500 && u <= 0x259f) || u == 0x25a0 || (u >= 0x0391 && u <= 0x03c9) || u == 0x00b5) hasCp437Cue = true;
                else if (u == 0xfffd) hasFffd = true;
                else if (u == 0x001a) hasSub = true;
                else if (u == '?') hasQuestion = true;
                else if (u == 0) hasNul = true;
            }
            // Pure ASCII text is identical in every supported 8-bit/MBCS encoding;
            // skip the codec matrix completely (escape recovery already ran above).
            if (!hasNonAscii) continue;
            if (parent.path.isEmpty() && hasNul && hasFffd) {
                for (const Encoding wideTo : {Encoding::Utf16LE, Encoding::Utf16BE}) {
                    if (cancel && cancel->load()) return all;
                    if (const auto wideText = partialUtf16(parent.text, wideTo, cancel)) {
                        if (!seen.contains(*wideText)) {
                            Candidate candidate{.text = *wideText, .path = {Transformation{.encodeAs = Encoding::Utf8, .decodeAs = wideTo, .segmented = false, .partial = true}}};
                            candidate.anomalies = CandidateScorer::anomalies(candidate.text);
                            candidate.reversible = false;
                            candidate.score = CandidateScorer::score(candidate);
                            seen.insert(candidate.text);
                            all.append(candidate);
                            if (all.size() >= 100) { limited = true; return all; }
                        }
                    }
                }
            }
            for (auto from : encodings) {
                if (cancel && cancel->load()) return all;
                // Skip impossible/untenable extended source codecs up front to avoid O(N) failed encodes
                // and false EUC-JP re-encodings of Shift-JIS halfwidth-katakana debris.
                if (isCyrillicCodec(from) && (hasCjkAny || !hasCyrillic)) continue;
                if (from == Encoding::Cp437 && (hasCjkAny || hasCyrillic || !hasCp437Cue)) continue;
                if (from == Encoding::EucJp && (hasHalfwidthKana || !hasCjkAny)) continue;
                if (!parent.path.isEmpty() && (isCyrillicCodec(from) || from == Encoding::Cp437 || from == Encoding::EucJp)) continue;
                // Encoding predominantly CJK text as UTF-8 and reading it as
                // a legacy codec creates fresh mojibake, rather than repairs it.
                // Likewise, re-encoding U+FFFD as UTF-8 (EF BF BD) into a legacy codec
                // merely fabricates 锟斤拷 / ï¿½ / 占쏙옙 debris.
                if (from == Encoding::Utf8 && (cjk > parent.text.size() / 2 || hasFffd)) continue;
                // A -> B followed immediately by B' -> C (where B and B' share the same byte
                // space, such as Latin-1/Windows-1252 or GBK/GB18030) merely re-encodes the
                // same bytes (bypassing A's duplicate-code resolution) instead of repairing another layer.
                if (!parent.path.isEmpty() && parent.path.last().escape == EscapeKind::None) {
                    const Encoding prevTo = parent.path.last().decodeAs;
                    const bool sameFamily = (from == prevTo)
                        || ((from == Encoding::Latin1 || from == Encoding::Windows1252) &&
                            (prevTo == Encoding::Latin1 || prevTo == Encoding::Windows1252))
                        || ((from == Encoding::Gbk || from == Encoding::Gb18030) &&
                            (prevTo == Encoding::Gbk || prevTo == Encoding::Gb18030));
                    if (sameFamily) continue;
                }
                const bool prevWasSingleByte = !parent.path.isEmpty() &&
                    (parent.path.last().decodeAs == Encoding::Latin1 || parent.path.last().decodeAs == Encoding::Windows1252);
                const bool hasWinMarkerForFrom =
                    (from == Encoding::ShiftJis && hasSjisDot) ||
                    ((from == Encoding::Gbk || from == Encoding::Gb18030 ||
                      from == Encoding::Big5 || from == Encoding::EucKr) && hasQuestion);
                const auto strictBytes = EncodingConverter::encode(parent.text, from);
                const bool usedWinSingles = !strictBytes.has_value();
                const auto bytes = strictBytes ? strictBytes : encodeWithWindowsSingles(parent.text, from);
                const bool parentHasDups = bytes && hasDuplicateCodeChars(parent.text, from);
                for (auto to : encodings) {
                    if (cancel && cancel->load()) return all;
                    if (from == to) continue;
                    // CP437 is only a DOS/ZIP wrong-decoder (`from`), never a repair target (`to`).
                    if (to == Encoding::Cp437) continue;
                    // Keep extended targets restricted to depth 0 so multi-step beams stay fast and clean.
                    if (!parent.path.isEmpty() && (isCyrillicCodec(to) || to == Encoding::EucJp)) continue;
                    // Fast prefix check for Cyrillic single-byte and EUC-JP targets on large inputs.
                    if (bytes && bytes->size() > 512) {
                        if (isCyrillicCodec(to)) {
                            const auto sample = EncodingConverter::decode(bytes->left(512), to);
                            if (!sample || !isPlausibleCyrillicText(*sample)) continue;
                        } else if (to == Encoding::EucJp) {
                            QStringDecoder sampleDec(QStringLiteral("EUC-JP"), QStringConverter::Flag::Stateless);
                            const QString sample = sampleDec(bytes->left(512));
                            if (!hasJapaneseKana(sample)) continue;
                        }
                    }
                    // Re-encoding single-byte mojibake (e.g. Big5->CP1252) as UTF-8 and decoding as
                    // a CJK legacy codec fabricates unrelated common hanzi ("氓陇漏") rather than repairing it.
                    if (prevWasSingleByte && from == Encoding::Utf8 &&
                        (to == Encoding::Gbk || to == Encoding::Gb18030 || to == Encoding::Big5 ||
                         to == Encoding::ShiftJis || to == Encoding::EucKr || to == Encoding::EucJp)) continue;
                    // A single-byte rendering of CJK bytes can hide damage
                    // markers while destroying the readable text.
                    if (cjk > parent.text.size() / 2 && (to == Encoding::Latin1 || to == Encoding::Windows1252)) continue;
                    // GB18030 writes characters outside GBK as four-byte codes of
                    // digits and 0x81-0x84; reading those as a single-byte codec
                    // yields clean-looking noise ("ƒ2î8"), never a plausible history.
                    if (from == Encoding::Gb18030 && (to == Encoding::Latin1 || to == Encoding::Windows1252 || isCyrillicCodec(to))) continue;
                    if (from == Encoding::Utf8 && isCyrillicCodec(to)) continue;
                    auto consider = [&](const Transformation& candidateStep, const QString& candidateText, const bool forceIrreversible = false) -> bool {
                        if (seen.contains(candidateText)) return false;
                        Candidate candidate{.text = candidateText, .path = parent.path};
                        candidate.path.append(candidateStep);
                        candidate.anomalies = CandidateScorer::anomalies(candidate.text);
                        if (candidateStep.partial) {
                            const int candBase = std::max(0, candidate.anomalies - 7 * static_cast<int>(candidate.text.count(QChar(0xfffd))));
                            const int parentBase = std::max(0, parent.anomalies - 7 * static_cast<int>(parent.text.count(QChar(0xfffd))));
                            if (candBase >= parentBase) return false;
                        } else if (candidate.anomalies > parent.anomalies) {
                            return false;
                        }
                        // Every whole-string step is exact. For segmented repairs,
                        // invert with a whole-string encode/decode and verify equality.
                        if (candidateStep.segmented) {
                            const auto inverse = CandidateGenerator::transform(candidate.text, {.encodeAs = to, .decodeAs = from});
                            // Mixed-script inverses need to preserve the unchanged runs.
                            // If not provable, retain candidate with an honest flag.
                            candidate.reversible = inverse && *inverse == parent.text;
                        }
                        candidate.reversible = candidate.reversible && parent.reversible && !forceIrreversible;
                        if (candidateStep.partial) candidate.reversible = false;
                        candidate.score = CandidateScorer::score(candidate);
                        seen.insert(candidate.text);
                        // Partial candidates are never expanded further, so keep them out of the
                        // frontier beam to avoid evicting multi-step exact intermediates.
                        if (!candidateStep.partial) next.append(candidate);
                        all.append(candidate);
                        if (all.size() >= 100) { limited = true; return true; }
                        return false;
                    };
                    Transformation step{.encodeAs = from, .decodeAs = to};
                    bool forceDupIrreversible = false;
                    std::optional<QString> transformed;
                    if (parentHasDups) {
                        if (const auto resolved = resolveDuplicateCodes(parent.text, *bytes, from, to)) {
                            transformed = resolved->text;
                            forceDupIrreversible = resolved->usedNonCanonical || resolved->ambiguous;
                        }
                    }
                    if (!transformed && bytes) {
                        transformed = EncodingConverter::decode(*bytes, to);
                    }
                    // Gate single-byte Cyrillic targets and EUC-JP on genuine script evidence so
                    // they cannot flood the 100-candidate budget or hijack CJK/Western decodings.
                    if (transformed && isCyrillicCodec(to) && !isPlausibleCyrillicText(*transformed)) {
                        transformed.reset();
                    }
                    if (transformed && to == Encoding::EucJp && !hasJapaneseKana(*transformed)) {
                        transformed.reset();
                    }
                    // When Shift-JIS text contains Windows replacement dot '・' (U+30FB, bytes 81 45),
                    // re-encoding it as 81 45 can accidentally complete a 3-byte UTF-8 sequence ending in
                    // 0x81 (e.g. '。' E3 80 82 -> '、E' E3 80 81 45). Reject such spurious exact decodes
                    // unless the trailing 'E' actually starts an ASCII alphanumeric word, and let partialUtf8 handle it.
                    bool spuriousSjisDotExact = false;
                    if (transformed && from == Encoding::ShiftJis && to == Encoding::Utf8 && hasSjisDot) {
                        for (qsizetype k = 0; k < parent.text.size(); ++k) {
                            if (parent.text[k] != QChar(0x30fb)) continue;
                            const bool nextAsciiWord = k + 1 < parent.text.size() && parent.text[k + 1].unicode() < 0x80 && parent.text[k + 1].isLetterOrNumber();
                            if (!nextAsciiWord) { spuriousSjisDotExact = true; break; }
                        }
                        if (spuriousSjisDotExact) transformed.reset();
                    }
                    if (!transformed && !spuriousSjisDotExact && to == Encoding::Utf8 && (from == Encoding::Latin1 || from == Encoding::Windows1252)) {
                        step.segmented = true;
                        transformed = CandidateGenerator::transform(parent.text, step);
                    }
                    bool tryPartial = !transformed;
                    if (transformed) {
                        if (consider(step, *transformed, (usedWinSingles || forceDupIrreversible) && !step.segmented)) return all;
                        // A segmented Latin-1/Windows-1252 pass can fix one clean line while
                        // leaving paragraphs split by U+FFFD (such as CP1252's 5 undefined bytes)
                        // untouched; also try partial recovery when a Windows marker ('?'/'・')
                        // happened to decode cleanly into misaligned/anomalous text.
                        tryPartial = (step.segmented || (hasWinMarkerForFrom && (isPartialLegacyTarget(to) || isCyrillicCodec(to))))
                                  && CandidateScorer::anomalies(*transformed) > 0;
                    }
                    const bool allowPartialAtDepth = parent.path.isEmpty() || parent.path.last().decodeAs == Encoding::Utf8;
                    const bool isCjkFrom = (from == Encoding::Gbk || from == Encoding::Gb18030 ||
                         from == Encoding::Big5 || from == Encoding::ShiftJis || from == Encoding::EucKr ||
                         from == Encoding::EucJp);
                    const bool validPartialFrom = isCjkFrom || from == Encoding::Windows1252 || from == Encoding::Latin1
                         || isCyrillicCodec(from) || from == Encoding::Cp437;
                    const bool hasExplicitLoss = hasFffd || hasSub || hasWinMarkerForFrom;
                    // Avoid running expensive per-char partialUtf8 / partialLegacy scans for CJK source codecs
                    // on text that has neither explicit loss markers nor any CJK/kana/PUA characters (e.g. pure Latin-1).
                    const bool plausiblePartialFrom = !isCjkFrom || hasCjkAny || hasHalfwidthKana || hasPua || hasExplicitLoss;
                    if (tryPartial && plausiblePartialFrom && allowPartialAtDepth && to == Encoding::Utf8 && validPartialFrom && parent.anomalies > 0) {
                        Transformation partialStep{.encodeAs = from, .decodeAs = to, .segmented = false, .partial = true};
                        if (const auto partialText = partialUtf8(parent.text, from, cancel))
                            if (consider(partialStep, *partialText)) return all;
                    }
                    const bool hasDamageCue = hasExplicitLoss || (!strictBytes && plausiblePartialFrom && (hasCjkAny || hasHalfwidthKana || hasPua || hasCp437Cue || hasCyrillic));
                    if (tryPartial && hasDamageCue && parent.path.isEmpty() && validPartialFrom && parent.anomalies > 0 &&
                        (to == Encoding::Gbk || to == Encoding::Big5 || to == Encoding::ShiftJis ||
                         to == Encoding::EucKr || to == Encoding::EucJp)) {
                        Transformation partialStep{.encodeAs = from, .decodeAs = to, .segmented = false, .partial = true};
                        if (const auto partialText = partialLegacy(parent.text, from, to, cancel)) {
                            if (to != Encoding::EucJp || hasJapaneseKana(*partialText)) {
                                if (consider(partialStep, *partialText)) return all;
                            }
                        }
                    }
                    if (tryPartial && hasDamageCue && parent.path.isEmpty() && isCyrillicCodec(to) &&
                        (from == Encoding::Gbk || from == Encoding::Gb18030 || from == Encoding::Big5 ||
                         from == Encoding::ShiftJis || from == Encoding::EucKr) &&
                        parent.anomalies > 0) {
                        Transformation partialStep{.encodeAs = from, .decodeAs = to, .segmented = false, .partial = true};
                        if (const auto partialText = partialCyrillic(parent.text, from, to, cancel)) {
                            if (isPlausibleCyrillicText(*partialText)) {
                                if (consider(partialStep, *partialText)) return all;
                            }
                        }
                    }
                }
            }
        }
        std::ranges::stable_sort(next, [](const auto& a, const auto& b) { return a.score > b.score; });
        if (next.size() > 12) { next = next.mid(0, 12); limited = true; }
        frontier = next;
        if (frontier.isEmpty()) break;
    }
    return all;
}

std::optional<Candidate> tryMixedLineRepair(const QString& text, const int originalAnomalies, const int bestWholeEffAnomalies, const double bestWholeScore, const Cancellation& cancel) {
    if (originalAnomalies <= 0 || bestWholeEffAnomalies <= 0 || !text.contains('\n')) return {};
    constexpr int MaxMixedLines = 2000;

    QString combined;
    combined.reserve(text.size());
    QList<Transformation> distinctSteps;
    QList<int> stepCounts;
    int repairedLines = 0;
    int lineCount = 0;
    bool anyPartial = false;

    auto addStep = [&](Transformation step) {
        step.segmented = true;
        for (int i = 0; i < distinctSteps.size(); ++i) {
            const auto& existing = distinctSteps[i];
            if (existing.encodeAs == step.encodeAs && existing.decodeAs == step.decodeAs &&
                existing.partial == step.partial && existing.escape == step.escape) {
                ++stepCounts[i];
                return;
            }
        }
        if (distinctSteps.size() < 3) {
            distinctSteps.append(step);
            stepCounts.append(1);
        }
    };

    qsizetype pos = 0;
    while (pos < text.size()) {
        if (cancel && cancel->load()) return {};
        if (++lineCount > MaxMixedLines) return {};
        const qsizetype nl = text.indexOf('\n', pos);
        qsizetype bodyEnd = (nl >= 0) ? nl : text.size();
        QString ending;
        if (nl >= 0) {
            if (bodyEnd > pos && text[bodyEnd - 1] == '\r') {
                --bodyEnd;
                ending = QStringLiteral("\r\n");
            } else {
                ending = QStringLiteral("\n");
            }
        }
        const QString line = text.mid(pos, bodyEnd - pos);
        pos = (nl >= 0) ? nl + 1 : text.size();

        const int lineAnom = CandidateScorer::anomalies(line);
        const int nonFffdAnom = lineAnom - 8 * static_cast<int>(line.count(QChar(0xfffd)));
        if (lineAnom < 2 || nonFffdAnom < 2 || line.isEmpty()) {
            combined += line;
            combined += ending;
            continue;
        }

        const bool lineHasLoss = line.contains(QChar(0xfffd)) || MojibakeAnalyzer::lossyQuestionMarks(line);
        if (lineHasLoss && LossyGbkRecovery::applicable(line)) {
            const auto rec = LossyGbkRecovery::recover(line, cancel);
            if (rec.cancelled || (cancel && cancel->load())) return {};
            if (rec.success && rec.exact + rec.partial > 0) {
                combined += rec.text;
                ++repairedLines;
                anyPartial = true;
                addStep(Transformation{.encodeAs = Encoding::Utf8, .decodeAs = Encoding::Gbk, .segmented = true, .partial = true, .lossy = true});
                combined += ending;
                continue;
            }
        }
        bool subLimited = false;
        auto lineCandidates = generateSingle(line, cancel, subLimited);
        if (cancel && cancel->load()) return {};
        std::ranges::stable_sort(lineCandidates, [](const auto& a, const auto& b) { return a.score > b.score; });

        const double lineOrigScore = CandidateScorer::score(Candidate{.text = line, .path = {}});
        const Candidate* chosen = nullptr;
        for (const auto& c : lineCandidates) {
            if (c.path.isEmpty() || c.text == line) continue;
            // Never allow a non-partial conversion to re-encode U+FFFD / lossy '?' into bogus legacy characters.
            const bool candPartial = std::ranges::any_of(c.path, [](const Transformation& st) { return st.partial; });
            if (lineHasLoss && !candPartial) continue;
            if (effectiveAnomalies(c) >= lineAnom) continue;
            const bool decodesToUtf8 = c.path.last().decodeAs == Encoding::Utf8;
            const bool highDensityMojibake = lineAnom >= 4 && lineAnom * 5 >= line.size();
            if (decodesToUtf8) {
                if (c.score >= lineOrigScore + 8.0 || (candPartial && c.score > lineOrigScore + 4.0)
                    || (c.anomalies == 0 && lineAnom >= 3 && c.score > lineOrigScore)) {
                    chosen = &c;
                    break;
                }
            } else if (highDensityMojibake && c.score >= lineOrigScore + 15.0) {
                chosen = &c;
                break;
            }
        }
        if (chosen) {
            combined += chosen->text;
            ++repairedLines;
            for (const auto& st : chosen->path) {
                anyPartial = anyPartial || st.partial;
                addStep(st);
            }
        } else {
            combined += line;
        }
        combined += ending;
    }

    if (repairedLines == 0 || distinctSteps.isEmpty() || combined == text) return {};

    // Place the majority transformation step last so CandidateScorer reflects
    // the dominant target encoding (never letting a minority UTF-8 line dodge
    // the legacy penalty on a legacy-repaired document).
    int dominantIdx = 0;
    for (int i = 1; i < stepCounts.size(); ++i) {
        if (stepCounts[i] > stepCounts[dominantIdx]) dominantIdx = i;
    }
    if (dominantIdx != distinctSteps.size() - 1) {
        std::swap(distinctSteps[dominantIdx], distinctSteps.last());
    }

    Candidate mixed;
    mixed.text = std::move(combined);
    mixed.path = std::move(distinctSteps);
    mixed.anomalies = CandidateScorer::anomalies(mixed.text);
    mixed.reversible = false;
    if (anyPartial) mixed.path.last().partial = true;
    mixed.score = CandidateScorer::score(mixed);
    const double originalScore = CandidateScorer::score(Candidate{.text = text, .path = {}});
    const int mixedEff = effectiveAnomalies(mixed);
    if (mixed.anomalies >= originalAnomalies && mixedEff >= originalAnomalies) return {};
    if (anyPartial) {
        if (mixedEff * 2 >= originalAnomalies || mixed.score <= originalScore + 2.0) return {};
    } else if (mixed.score < originalScore + 8.0) {
        return {};
    }
    if (mixedEff > bestWholeEffAnomalies && mixed.score <= bestWholeScore) return {};
    if (mixedEff == bestWholeEffAnomalies && mixed.score <= bestWholeScore + 1.0) return {};
    return mixed;
}
}
std::optional<QString> CandidateGenerator::transform(const QString& text, const Transformation& step) {
    if (step.escape != EscapeKind::None) {
        const auto decoded = EscapeRecovery::decode(text, step.escape);
        return decoded ? std::optional<QString>(decoded->text) : std::nullopt;
    }
    if (step.partial) {
        if (step.decodeAs == Encoding::Utf8) return partialUtf8(text, step.encodeAs);
        if (step.decodeAs == Encoding::Utf16LE || step.decodeAs == Encoding::Utf16BE) return partialUtf16(text, step.decodeAs);
        if (isCyrillicCodec(step.decodeAs)) return partialCyrillic(text, step.encodeAs, step.decodeAs);
        return partialLegacy(text, step.encodeAs, step.decodeAs);
    }
    if (!step.segmented) {
        const auto bytes = EncodingConverter::encode(text, step.encodeAs);
        if (!bytes) return {};
        return EncodingConverter::decode(*bytes, step.decodeAs);
    }
    // Preserve other scripts verbatim; repair complete representable Western runs.
    static const QRegularExpression runs("[\\x{0000}-\\x{00FF}\\x{0152}\\x{0153}\\x{0160}\\x{0161}\\x{0178}\\x{017D}\\x{017E}\\x{0192}\\x{02C6}\\x{02DC}\\x{2013}-\\x{2022}\\x{2026}\\x{2030}\\x{2039}\\x{203A}\\x{20AC}\\x{2122}]+");
    auto matches = runs.globalMatch(text);
    QString result;
    qsizetype previous = 0;
    bool changed = false;
    while (matches.hasNext()) {
        const auto match = matches.next();
        result += text.mid(previous, match.capturedStart() - previous);
        const auto original = match.captured();
        const auto bytes = EncodingConverter::encode(original, step.encodeAs);
        if (const auto decoded = bytes ? EncodingConverter::decode(*bytes, step.decodeAs) : std::nullopt; decoded && *decoded != original) {
            result += *decoded; changed = true;
        }
        else result += original;
        previous = match.capturedEnd();
    }
    result += text.mid(previous);
    if (!changed) return {};
    return result;
}
QList<Candidate> CandidateGenerator::generate(const QString& text, const Cancellation& cancel, bool& limited) {
    auto all = generateSingle(text, cancel, limited);
    if (cancel && cancel->load()) return all;
    const int originalAnom = all.isEmpty() ? 0 : all.first().anomalies;
    int bestEffAnom = originalAnom;
    double bestScore = all.isEmpty() ? 0.0 : all.first().score;
    for (const auto& c : all) {
        bestEffAnom = std::min(bestEffAnom, effectiveAnomalies(c));
        bestScore = std::max(bestScore, c.score);
    }
    if (auto mixed = tryMixedLineRepair(text, originalAnom, bestEffAnom, bestScore, cancel)) {
        if (std::ranges::none_of(all, [&](const auto& c) { return c.text == mixed->text; }))
            all.append(std::move(*mixed));
    }
    return all;
}
}
