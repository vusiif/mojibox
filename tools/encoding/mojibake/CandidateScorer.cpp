#include "CandidateScorer.h"
#include "EscapeRecovery.h"
#include "text/ZhWordLm.h"
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <algorithm>
namespace mojibake {
namespace {
struct ScorerWordLm {
    toolbox::text::ZhWordTrie trie;
    bool loaded = false;
    ScorerWordLm() { loaded = toolbox::text::loadZhWordTrie(trie); }
    bool hasBigram(const char16_t a, const char16_t b) const {
        if (!loaded) return false;
        quint32 node = 0;
        for (const quint16 target : {static_cast<quint16>(a), static_cast<quint16>(b)}) {
            const quint32 begin = trie.firstChild[node];
            const quint32 end = begin + trie.childCount[node];
            const auto it = std::lower_bound(trie.nodeChar.begin() + begin, trie.nodeChar.begin() + end, target);
            if (it == trie.nodeChar.begin() + end || *it != target) return false;
            node = static_cast<quint32>(it - trie.nodeChar.begin());
        }
        return trie.frequency[node] > 0;
    }
};
const ScorerWordLm& scorerWordLm() {
    static const ScorerWordLm lm;
    return lm;
}
// Top ~45 high-frequency Korean grammatical particles, verb endings, and common
// syllables. Genuine Korean prose hits this set on ~35-65% of syllables, whereas
// Chinese/Japanese bytes misdecoded as EUC-KR/CP949 hit it near 0%.
bool isCommonKoreanSyllable(const char32_t u) {
    switch (u) {
    case 0xc774: case 0xb2e4: case 0xb294: case 0xc740: case 0xc744: case 0xb97c: // 이 다 는 은 을 를
    case 0xc5d0: case 0xc758: case 0xd558: case 0xd55c: case 0xd574: case 0xace0: // 에 의 하 한 해 고
    case 0xc9c0: case 0xae30: case 0xc2dc: case 0xc11c: case 0xb3c4: case 0xb85c: // 지 기 시 서 도 로
    case 0xc5b4: case 0xc544: case 0xac00: case 0xb098: case 0xc0ac: case 0xc790: // 어 아 가 나 사 자
    case 0xc815: case 0xc778: case 0xc2a4: case 0xc694: case 0xc2b5: case 0xb2c8: // 정 인 스 요 습 니
    case 0xd569: case 0xc785: case 0xc218: case 0xadf8: case 0xac83: case 0xc788: // 합 입 수 그 것 있
    case 0xc5c6: case 0xc548: case 0xb155: case 0xac10: case 0xb9ac: case 0xb77c: // 없 안 녕 감 리 라
    case 0xb9cc: case 0xb370: case 0xc6b0:                                        // 만 데 우
        return true;
    default:
        return false;
    }
}
// Characters that ordinary CJK text is made of, derived from the codecs' own
// frequency-ordered first levels: GB2312 level 1 (3755 hanzi), Big5 level 1
// (5401 common traditional hanzi), JIS X 0208 level 1 (2965 kanji) and the 2350
// KS X 1001 hangul syllables. Mojibake produced by reading bytes with the wrong
// codec lands mostly outside these sets (for example in GBK's extension rows,
// whose trail bytes are UTF-8 continuation bytes). No external word list is used.
QSet<char32_t> buildCommon() {
    QSet<char32_t> set;
    const auto add = [&set](const char* codec, const int leadFrom, const int leadTo, auto trailOk, auto pairOk) {
        QStringDecoder decoder(codec, QStringConverter::Flag::Stateless);
        for (int lead = leadFrom; lead <= leadTo; ++lead)
            for (int trail = 0x40; trail <= 0xfe; ++trail) {
                if (!trailOk(trail) || !pairOk(lead, trail)) continue;
                const char bytes[2] = {static_cast<char>(lead), static_cast<char>(trail)};
                const QString text = decoder.decode(QByteArrayView(bytes, 2));
                if (decoder.hasError()) { decoder.resetState(); continue; }
                if (text.size() == 1 && text[0] != QChar(0xfffd) && text[0].unicode() >= 0x80) set.insert(text[0].unicode());
            }
    };
    const auto any = [](int, int) { return true; };
    const auto high = [](const int t) { return t >= 0xa1 && t <= 0xfe; };
    add("GBK", 0xb0, 0xd7, high, [](const int lead, const int trail) { return lead < 0xd7 || trail <= 0xf9; });
    add("Big5", 0xa4, 0xc6, [](const int t) { return (t >= 0x40 && t <= 0x7e) || (t >= 0xa1 && t <= 0xfe); },
        [](const int lead, const int trail) { return lead < 0xc6 || trail <= 0x7e; });
    add("Shift_JIS", 0x88, 0x98, [](const int t) { return (t >= 0x40 && t <= 0x7e) || (t >= 0x80 && t <= 0xfc); },
        [](const int lead, const int trail) { return (lead > 0x88 || trail >= 0x9f) && (lead < 0x98 || trail <= 0x72); });
    add("EUC-KR", 0xb0, 0xc8, high, any);
    return set;
}
const QSet<char32_t>& commonCharacters() {
    static const QSet<char32_t> set = buildCommon(); // Thread-safe one-time initialization.
    return set;
}
bool isHan(const char32_t u) {
    return (u >= 0x3400 && u <= 0x4dbf) || (u >= 0x4e00 && u <= 0x9fff) || (u >= 0xf900 && u <= 0xfaff) || (u >= 0x20000 && u <= 0x3134f);
}
bool isKana(const char32_t u) { return u >= 0x3041 && u <= 0x30ff; }
bool isRuUpper(const char32_t u) { return (u >= 0x0410 && u <= 0x042f) || u == 0x0401; }
bool isRuLower(const char32_t u) { return (u >= 0x0430 && u <= 0x044f) || u == 0x0451; }
bool isCyrillic(const char32_t u) { return u >= 0x0400 && u <= 0x04ff; }
bool isRuVowel(const char32_t u) {
    switch (u) {
    case 0x0410: case 0x0415: case 0x0401: case 0x0418: case 0x041e:
    case 0x0423: case 0x042b: case 0x042d: case 0x042e: case 0x042f:
    case 0x0430: case 0x0435: case 0x0451: case 0x0438: case 0x043e:
    case 0x0443: case 0x044b: case 0x044d: case 0x044e: case 0x044f:
        return true;
    default:
        return false;
    }
}
bool isBoxDrawing(const char32_t u) { return (u >= 0x2500 && u <= 0x259f) || u == 0x25a0; }
bool isGreekLetter(const char32_t u) { return (u >= 0x0391 && u <= 0x03c9) || u == 0x00b5; }
bool isLatin1Symbol(const char32_t u) { return (u >= 0x00a1 && u <= 0x00bf) && u != 0x00b5 && u != 0x00ab && u != 0x00bb; }
}
int CandidateScorer::rareCharacters(const QString& text) {
    const auto& common = commonCharacters();
    int count = 0;
    // Walk code points in place: this runs for every candidate of inputs up to 10 MiB.
    for (qsizetype i = 0; i < text.size(); ++i) {
        char32_t u = text[i].unicode();
        if (u < 0x3000) continue;
        if (QChar::isHighSurrogate(u) && i + 1 < text.size() && text[i + 1].isLowSurrogate())
            u = QChar::surrogateToUcs4(static_cast<char16_t>(u), text[++i].unicode());
        // Halfwidth katakana and compatibility jamo are almost always codec debris in modern prose.
        if ((u >= 0xff61 && u <= 0xff9f) || (u >= 0x3131 && u <= 0x318e)) ++count;
        else if (u >= 0x3300 && u <= 0x33ff) {
            // One unit symbol (㎡ ㎏) after a number or on its own is normal; inside a word or next
            // to another one it is debris.
            const auto isUnit = [&](const qsizetype k) { return k >= 0 && k < text.size() && text[k].unicode() >= 0x3300 && text[k].unicode() <= 0x33ff; };
            if (isUnit(i - 1) || isUnit(i + 1) || (i > 0 && text[i - 1].unicode() >= 0x80 && text[i - 1].isLetter())) ++count;
        } else if ((isHan(u) || (u >= 0xac00 && u <= 0xd7a3)) && !common.contains(u)) ++count;
    }
    return count;
}
int CandidateScorer::anomalies(const QString& text) {
    int count = 0;
    int puaOrC1 = 0, swappedPairs = 0, strayMarks = 0, unitMarks = 0;
    bool swappedWord = false;
    const qsizetype n = text.size();
    for (qsizetype i = 0; i < n; ++i) {
        const auto c = text[i];
        const auto u = c.unicode();
        if (u == 0xfffd) count += 8;
        else if (u >= 0xe000 && u <= 0xf8ff) { ++count; ++puaOrC1; }
        else if ((u < 32 && c != '\n' && c != '\r' && c != '\t') || (u >= 0x7f && u < 0xa0)) { count += 3; ++puaOrC1; }

        if (u >= 0x80 && i + 1 < n) {
            const auto v = text[i + 1].unicode();
            if (v >= 0x80) {
                // Lowercase Cyrillic before uppercase, and Cyrillic touching Latin-1 symbols, are typical of
                // UTF-8, KOI8-R or CP866 read as Windows-1251. A few also occur in real units and
                // acronyms (кВт·ч, м², СанПиН), so those are only counted below when there are more.
                if (isRuLower(u) && isRuUpper(v)) {
                    const bool start = i == 0 || !isCyrillic(text[i - 1].unicode());
                    const bool upperFollows = i + 2 < n && isRuUpper(text[i + 2].unicode());
                    const bool unitPrefix = start && !upperFollows && (u == 0x043a || u == 0x043c || u == 0x0433);  // к м г
                    if (!unitPrefix) ++swappedPairs;
                    swappedWord = swappedWord || (start && upperFollows);
                }
                const auto unitMark = [](const char16_t m) { return m == 0x00b0 || m == 0x00b2 || m == 0x00b3 || m == 0x00b7; };
                // Also the marks that Windows-1251 has at 0x80..0x9F and that never touch a letter: ‚ † ‡ € ‰ ‹ ›
                const auto mark = [](const char16_t m) {
                    return m == 0x00ad || isLatin1Symbol(m) || m == 0x201a || m == 0x2020 || m == 0x2021 || m == 0x20ac
                        || m == 0x2030 || m == 0x2039 || m == 0x203a;
                };
                if ((isCyrillic(u) && mark(v)) || (mark(u) && isCyrillic(v))) ++(unitMark(u) || unitMark(v) ? unitMarks : strayMarks);
                // Box-drawing/block characters directly touching non-ASCII letters/symbols (CP437 / KOI8-R debris,
                // never firing on ASCII file trees such as "├── src").
                if ((isBoxDrawing(u) && !isBoxDrawing(v)) ||
                    (!isBoxDrawing(u) && isBoxDrawing(v))) count += 2;
                // Greek letters directly touching Latin-1 accented letters or symbols (CP437 UTF-8 debris).
                if ((isGreekLetter(u) && ((v >= 0x00c0 && v <= 0x00ff) || (v >= 0x00a1 && v <= 0x00bf && v != 0x00b5))) ||
                    (((u >= 0x00c0 && u <= 0x00ff) || (u >= 0x00a1 && u <= 0x00bf && u != 0x00b5)) && isGreekLetter(v))) count += 2;
            }
        }
    }
    if (swappedWord || swappedPairs > 4 || strayMarks > 0 || unitMarks > 3)
        count += 2 * (swappedPairs + strayMarks + unitMarks);
    // When encoding debris (PUA / C1 control characters) is already present, '?' marks
    // adjacent to PUA/C1 or in non-emphatic '??' runs are Windows code-page loss markers.
    if (puaOrC1 > 0) {
        const auto isDebris = [](const QChar c) {
            const auto u = c.unicode();
            return (u >= 0xe000 && u <= 0xf8ff) || (u >= 0x7f && u < 0xa0);
        };
        for (qsizetype i = 0; i < text.size(); ++i) {
            if (text[i] != '?') continue;
            qsizetype end = i;
            while (end < text.size() && text[end] == '?') ++end;
            const bool touchesDebris = (i > 0 && isDebris(text[i - 1])) || (end < text.size() && isDebris(text[end]));
            if (end - i >= 2) {
                const bool afterWord = i > 0 && text[i - 1].isLetterOrNumber();
                const bool closes = end == text.size() || text[end].isSpace();
                if (!(afterWord && closes) || touchesDebris) count += 2 * static_cast<int>(end - i);
            } else if (touchesDebris) {
                count += 2;
            }
            i = end - 1;
        }
    }
    // Multi-character evidence, not a blanket penalty for accented/CJK letters:
    // a UTF-8 lead byte followed by a continuation byte as read by Latin-1 or
    // Windows-1252 (whose 0x80-0x9F row is listed explicitly), UTF-8 CJK punctuation
    // read as GBK/Shift-JIS, the classic GBK rendering of replacement characters,
    // and runs of Latin-1 symbols or three or more accented letters in a row, which
    // real European words do not contain.
    static const QRegularExpression patterns(QString::fromUtf8(
        "[\\x{00C2}-\\x{00F4}][\\x{0080}-\\x{00BF}\\x{20AC}\\x{201A}\\x{0192}\\x{201E}\\x{2026}\\x{2020}\\x{2021}"
        "\\x{02C6}\\x{2030}\\x{0160}\\x{2039}\\x{0152}\\x{017D}\\x{2018}\\x{2019}\\x{201C}\\x{201D}\\x{2022}\\x{2013}"
        "\\x{2014}\\x{02DC}\\x{2122}\\x{0161}\\x{203A}\\x{0153}\\x{017E}\\x{0178}]"
        "|銆[傘備]|鈥[檚滙]|縺[薙繧]|锟斤拷|[\\x{00A0}-\\x{00BF}]{2,}|[\\x{00C0}-\\x{00FF}]{3,}"));
    auto matches = patterns.globalMatch(text);
    while (matches.hasNext()) { matches.next(); ++count; }
    return count + rareCharacters(text) + EscapeRecovery::anomalies(text);
}
double CandidateScorer::score(const Candidate& candidate, const std::optional<Encoding> plainCodec) {
    double bad = anomalies(candidate.text);
    const bool partial = std::ranges::any_of(candidate.path, [](const auto& step) { return step.partial; });
    // A marked hole in a partial repair is expected missing information, not
    // eight new encoding errors. Keep a separate penalty for incomplete repair.
    if (partial) bad -= 7.5 * candidate.text.count(QChar(0xfffd));
    if (!candidate.path.isEmpty()) bad += scriptPenalty(candidate.text, candidate.path.last().decodeAs);
    else bad += scriptPenalty(candidate.text, plainCodec);
    // Normalize by length: repeating a paragraph must not make its quality
    // arbitrarily negative. This is a quality index, never a probability.
    const double length = std::max<qsizetype>(8, candidate.text.size());
    double value = 100.0 / (1.0 + 4.0 * bad / length);
    value -= 1.5 * candidate.path.size();
    // Equally clean legacy decodings often produce unrelated CJK glyphs.
    // Keep the UTF-8 prior explicit, below the anomaly and damage penalties.
    if (!candidate.path.isEmpty()) {
        if (const auto codec = candidate.path.last().decodeAs; codec != Encoding::Utf8) {
            double prior = legacyPrior(codec);
            // Unmistakable hiragana/katakana runs in clean Japanese decodings outrank
            // coincidental pure-Hanzi tie-breaks in Chinese codecs (e.g. EUC-JP vs Big5).
            if ((codec == Encoding::ShiftJis || codec == Encoding::EucJp) && bad <= 0.5) {
                int kana = 0;
                for (const QChar c : candidate.text)
                    if (c.unicode() >= 0x3041 && c.unicode() <= 0x30fa) ++kana;
                if (kana >= 3) prior = std::min(prior, 0.2);
            }
            value -= 6.0 + prior;
        }
    }
    if (partial) value -= 15.0;
    else if (!candidate.reversible) value -= 2.0;
    return std::clamp(value, 0.0, 100.0);
}
double CandidateScorer::scriptPenalty(const QString& text, const std::optional<Encoding> codec) {
    const auto ucs = text.toUcs4();
    double bad = 0;
    // Script that the codec is not normally used for: kana from Chinese codecs,
    // hanja from EUC-KR. Each such character is weak evidence of a wrong reading.
    const bool isCjkCodec = codec == Encoding::Gbk || codec == Encoding::Gb18030 || codec == Encoding::Big5
                         || codec == Encoding::ShiftJis || codec == Encoding::EucKr || codec == Encoding::EucJp;
    if (isCjkCodec) {
        // Unrecovered Windows '?' loss markers sitting directly between non-ASCII characters
        // (e.g. Big5->GBK leaving '?' intact inside garbled CJK).
        for (qsizetype i = 1; i + 1 < ucs.size(); ++i) {
            if (ucs[i] == U'?' && ucs[i - 1] >= 0x80 && ucs[i + 1] >= 0x80) bad += 1.5;
        }
    }
    if (codec == Encoding::Gbk || codec == Encoding::Gb18030 || codec == Encoding::Big5)
        bad += 0.5 * std::ranges::count_if(ucs, isKana);
    else if (codec == Encoding::EucJp) {
        const auto kana = std::ranges::count_if(ucs, isKana);
        const auto han = std::ranges::count_if(ucs, isHan);
        if (kana == 0 && han >= 2) bad += 1.5 * static_cast<double>(han);
    } else if (codec == Encoding::EucKr) {
        bad += 0.5 * std::ranges::count_if(ucs, isHan);
        // Korean uses ASCII punctuation and spaces between words; Chinese fullwidth
        // punctuation (，。、；：“”《》) or long unspaced Hangul runs are strong signs
        // of Chinese/Japanese bytes misdecoded as EUC-KR.
        int hangulRun = 0;
        for (const char32_t u : ucs) {
            if (u >= 0xac00 && u <= 0xd7a3) {
                ++hangulRun;
                if (hangulRun > 7 && (hangulRun - 7) % 3 == 1) bad += 0.5;
            } else {
                hangulRun = 0;
                if (u == 0x3001 || u == 0x3002 || u == 0xff0c || u == 0xff1b || u == 0x300a || u == 0x300b) bad += 0.5;
            }
        }
    } else if (codec == Encoding::Latin1 || codec == Encoding::Windows1252) {
        // Real Western European text is predominantly basic ASCII letters (a-z);
        // CJK/UTF-8 bytes read as Latin-1/Windows-1252 produce dense non-ASCII runs
        // with more accented letters/symbols than basic ASCII letters.
        int asciiLetters = 0, nonAscii = 0, latin1Symbols = 0, lowQuotes = 0;
        for (const char32_t u : ucs) {
            if (u == 0x201e) ++lowQuotes;
            if ((u >= U'A' && u <= U'Z') || (u >= U'a' && u <= U'z')) ++asciiLetters;
            else if (u >= 0x80) {
                ++nonAscii;
                if (isLatin1Symbol(u)) ++latin1Symbols;
            }
        }
        if (nonAscii >= 4 && nonAscii > asciiLetters)
            bad += 0.5 * (nonAscii - asciiLetters) + 1.0 * latin1Symbols;
        // Cyrillic in Shift-JIS is 0x84 and one more byte: „P„‚„y„r„u„„
        if (lowQuotes >= 4 && lowQuotes * 3 >= nonAscii + asciiLetters) bad += 1.0 * lowQuotes;
    } else if (codec == Encoding::Windows1251 || codec == Encoding::Koi8R || codec == Encoding::Cp866) {
        // Single-byte Cyrillic codecs can decode arbitrary byte streams; require
        // genuine Cyrillic prose features (predominantly lowercase Russian letters,
        // normal vowel balance, word spacing, no box-drawing/symbol salad).
        auto isRareRu = [](const char32_t u) {
            switch (u) {
            case 0x0424: case 0x0444: // Ф ф
            case 0x0429: case 0x0449: // Щ щ
            case 0x042a: case 0x044a: // Ъ ъ
            case 0x042d: case 0x044d: // Э э
            case 0x042e: case 0x044e: // Ю ю
            case 0x0416: case 0x0436: // Ж ж
            case 0x0426: case 0x0446: // Ц ц
            case 0x0428: case 0x0448: // Ш ш
                return true;
            default: return false;
            }
        };
        int ruUp = 0, ruLo = 0, ruVowel = 0, ruRare = 0, nonRuCyr = 0, boxCount = 0, symCount = 0, spaces = 0, weirdCase = 0;
        int wordLen = 0, wordVowels = 0, vowellessWords = 0, consRun = 0, badConsRuns = 0;
        auto finishWord = [&] {
            if (wordLen >= 3 && wordVowels == 0) ++vowellessWords;
            wordLen = 0; wordVowels = 0; consRun = 0;
        };
        for (qsizetype i = 0; i < ucs.size(); ++i) {
            const char32_t u = ucs[i];
            if (isRuUpper(u) || isRuLower(u)) {
                if (isRuUpper(u)) ++ruUp; else ++ruLo;
                if (isRareRu(u)) ++ruRare;
                ++wordLen;
                if (isRuVowel(u)) { ++ruVowel; ++wordVowels; consRun = 0; }
                else if (u != 0x042c && u != 0x044c && u != 0x042a && u != 0x044a) {
                    if (++consRun == 4) ++badConsRuns;
                }
            } else {
                finishWord();
                if (isCyrillic(u)) ++nonRuCyr;
                else if (isBoxDrawing(u)) ++boxCount;
                else if (isLatin1Symbol(u) || u == 0x00ad || (u >= 0x2013 && u <= 0x203a)) ++symCount;
                else if (u == U' ') ++spaces;
            }
            if (i + 1 < ucs.size() && isRuLower(u) && isRuUpper(ucs[i + 1])) ++weirdCase;
        }
        finishWord();
        const int ruTotal = ruUp + ruLo;
        if (ruTotal < 3) bad += 6.0;
        bad += 1.5 * boxCount + 1.5 * symCount + 2.0 * weirdCase + 0.8 * nonRuCyr;
        bad += 0.25 * ruRare + 1.0 * vowellessWords + 0.75 * badConsRuns;
        if (ruTotal >= 4 && ruUp > ruLo * 2 && ruLo > 0) bad += 0.5 * ruUp;
        if (ruTotal >= 5 && (ruVowel * 100 < ruTotal * 15 || ruVowel * 100 > ruTotal * 75)) bad += 0.5 * ruTotal;
        if (ruTotal >= 12 && spaces == 0) bad += 0.4 * ruTotal;
    } else if (!codec) {
        // KOI8-R read as Windows-1251 swaps upper and lower case (рЕТЕУФТПЕОЙЕ) and scrambles the
        // letters. Ordinary lowercase or capitalised words (СМС от банка, г. Тверь) show that the case
        // is right, and acronyms (ФСБ, ВДНХ, ЦСКА) have no vowels either, so only long words are judged
        // by their vowels.
        int ruUp = 0, ruLo = 0, ruVowel = 0, swappedPairs = 0, swappedWords = 0, naturalWords = 0;
        int vowelless = 0, badConsRuns = 0, longLetters = 0, longVowels = 0;
        for (qsizetype i = 0; i < ucs.size();) {
            qsizetype end = i;
            int lower = 0, vowels = 0, consRun = 0;
            bool capitalised = false;
            for (; end < ucs.size() && (isRuUpper(ucs[end]) || isRuLower(ucs[end])); ++end) {
                const char32_t u = ucs[end];
                if (isRuLower(u)) ++lower;
                if (end > i && isRuUpper(ucs[end - 1]) && isRuLower(u)) capitalised = true;
                if (end > i && isRuLower(ucs[end - 1]) && isRuUpper(u)) ++swappedPairs;
                if (isRuVowel(u)) { ++vowels; consRun = 0; }
                else if (u != 0x042c && u != 0x044c && u != 0x042a && u != 0x044a && ++consRun == 4) ++badConsRuns;
            }
            const int length = static_cast<int>(end - i);
            if (length == 0) { ++i; continue; }
            ruLo += lower; ruUp += length - lower; ruVowel += vowels;
            if (capitalised || (length >= 2 && lower == length)) ++naturalWords;
            if (length >= 3 && isRuLower(ucs[i]) && lower == 1) ++swappedWords;
            if (length >= 3 && vowels == 0) ++vowelless;
            if (length >= 6) { longLetters += length; longVowels += vowels; }
            i = end;
        }
        const int ruTotal = ruUp + ruLo;
        const bool mostlyUpper = ruTotal >= 6 && ruUp > ruLo * 2;
        const bool swappedCase = swappedPairs > naturalWords
            && (swappedWords > 0 || swappedPairs > 1 || ruVowel * 100 < ruTotal * 25);
        const bool scrambled = naturalWords == 0 && longLetters >= 12 && longVowels * 100 < longLetters * 20
            && vowelless + badConsRuns >= 1;
        if (mostlyUpper && (swappedCase || scrambled))
            bad += 0.4 * ruUp + 1.0 * vowelless + 0.75 * badConsRuns + 1.5 * swappedPairs;
    } else if (codec == Encoding::Cp437) {
        int nonAscii = 0;
        for (const char32_t u : ucs) if (u >= 0x80) ++nonAscii;
        bad += 8.0 + 0.5 * nonAscii;
    }
    // Random CJK bytes misdecoded as EUC-KR/CP949 land in arbitrary Hangul syllables
    // with virtually zero common Korean grammatical particles/endings.
    if (!codec || codec == Encoding::EucKr) {
        int hangulTotal = 0, commonKo = 0;
        for (const char32_t u : ucs) {
            if (u >= 0xac00 && u <= 0xd7a3) {
                ++hangulTotal;
                if (isCommonKoreanSyllable(u)) ++commonKo;
            }
        }
        if (hangulTotal >= 4 && commonKo * 8 < hangulTotal) bad += 0.5 * hangulTotal;
    }
    // Chinese and Japanese do not separate words with spaces; Han-space-Han is
    // typical of Korean byte runs read as a Chinese codec. Also detect 5+ Han runs
    // that form zero Chinese bigrams (e.g. Korean words misdecoded as GBK).
    int hanCount = 0, hanSpaceHan = 0, bigramChecks = 0;
    bool hasZhBigram = false;
    const auto& lm = scorerWordLm();
    for (qsizetype i = 0; i < ucs.size(); ++i) {
        if (isHan(ucs[i])) {
            ++hanCount;
            if (i + 2 < ucs.size() && ucs[i + 1] == U' ' && isHan(ucs[i + 2])) ++hanSpaceHan;
            if (!hasZhBigram && bigramChecks < 256 && i + 1 < ucs.size() && isHan(ucs[i + 1]) &&
                ucs[i] <= 0xffff && ucs[i + 1] <= 0xffff) {
                ++bigramChecks;
                if (lm.hasBigram(static_cast<char16_t>(ucs[i]), static_cast<char16_t>(ucs[i + 1])))
                    hasZhBigram = true;
            }
        }
    }
    bad += 0.5 * hanSpaceHan;
    if ((codec == Encoding::Gbk || codec == Encoding::Gb18030) && hanCount >= 5 && !hasZhBigram) {
        bad += 0.5;
    }
    // When spaced Han runs form zero Chinese bigrams (typical of Korean read as GBK,
    // unlike genuine spaced Chinese such as "北京 上海 广州"), strengthen the evidence.
    if (!codec && hanSpaceHan >= 1 && hanCount >= 6 && !hasZhBigram) {
        bad += 0.5 * hanSpaceHan + 0.5;
    }
    return bad;
}
double CandidateScorer::legacyPrior(const Encoding codec) {
    // Tie-break between legacy codecs whose decodings are equally clean, such as
    // a two-character GBK word that is also valid Big5. Simplified Chinese is the
    // primary audience; the gaps are smaller than one rare character's penalty.
    switch (codec) {
    case Encoding::Gbk: return 0.0;
    case Encoding::Gb18030: return 0.1;
    case Encoding::Big5: return 0.3;
    case Encoding::ShiftJis: return 0.4;
    case Encoding::EucKr: return 0.5;
    case Encoding::EucJp: return 0.55;
    case Encoding::Windows1251: return 0.60;
    case Encoding::Koi8R: return 0.65;
    case Encoding::Cp866: return 0.70;
    case Encoding::Cp437: return 0.90;
    default: return 0.6;
    }
}
}
