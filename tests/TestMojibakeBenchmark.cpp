// Measures mojibake recovery on generated cases rather than hand-picked samples.
// Every sentence in data/mojibake_benchmark.json is encoded with one codec and
// wrongly decoded with another; the analyzer must rank the original first.
// Results are written to mojibake-benchmark.txt in the working directory.
#include <QTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringConverter>
#include <QTextStream>
#include <algorithm>
#include <vector>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "ByteEncodingAnalyzer.h"
#include "EncodingConverter.h"
#include "MojibakeAnalyzer.h"
using namespace mojibake;
namespace {
struct Sentence { QString language, text; };
struct Tally {
    int total = 0, top1 = 0, top5 = 0;
    QStringList misses;
    double rate() const { return total ? static_cast<double>(top1) / total : 1.0; }
};
struct Mismatch { Encoding source, wrong; int layers = 1; };
QString pairName(const Mismatch& m) {
    return QStringLiteral("%1 read as %2%3").arg(EncodingConverter::name(m.source), EncodingConverter::name(m.wrong),
                                                m.layers > 1 ? QStringLiteral(" x%1").arg(m.layers) : QString());
}
// Text is only encoded with codecs that are really used for its language: Chinese
// stored as EUC-KR hanja or Japanese stored as GBK kana would inflate the
// numbers with histories that do not occur.
bool realistic(const Encoding source, const QString& language, const QString& text) {
    if (language == "mixed") {
        // Mixed lines carry their own script: only pair them with that script's codecs.
        const auto has = [&text](const char32_t from, const char32_t to) {
            const auto ucs = text.toUcs4();
            return std::ranges::any_of(ucs, [=](const char32_t u) { return u >= from && u <= to; });
        };
        const bool kana = has(0x3041, 0x30ff), hangul = has(0xac00, 0xd7a3);
        switch (source) {
        case Encoding::Gbk: case Encoding::Gb18030: case Encoding::Big5: return !kana && !hangul;
        case Encoding::ShiftJis: return kana;
        case Encoding::EucKr: return hangul;
        case Encoding::Latin1: case Encoding::Windows1252: return false;
        default: return true;
        }
    }
    switch (source) {
    case Encoding::Gbk: case Encoding::Gb18030: return language == "zh_Hans" || language == "zh_Hant" || language == "en";
    case Encoding::Big5: return language == "zh_Hant" || language == "en";
    case Encoding::ShiftJis: return language == "ja" || language == "en";
    case Encoding::EucKr: return language == "ko" || language == "en";
    case Encoding::Latin1: case Encoding::Windows1252: return language == "en";
    default: return true;
    }
}
std::optional<QString> damage(QString text, const Mismatch& m) {
    for (int i = 0; i < m.layers; ++i) {
        const auto bytes = EncodingConverter::encode(text, m.source);
        if (!bytes) return {};
        const auto decoded = EncodingConverter::decode(*bytes, m.wrong);
        if (!decoded) return {};
        text = *decoded;
    }
    return text;
}
int lcsLength(const QString& a, const QString& b) {
    std::vector<int> row(static_cast<size_t>(b.size()) + 1, 0);
    for (qsizetype i = 1; i <= a.size(); ++i) {
        int diag = 0;
        for (qsizetype j = 1; j <= b.size(); ++j) {
            const int up = row[static_cast<size_t>(j)];
            row[static_cast<size_t>(j)] = (a[i - 1] == b[j - 1]) ? diag + 1
                : std::max(row[static_cast<size_t>(j)], row[static_cast<size_t>(j - 1)]);
            diag = up;
        }
    }
    return row[static_cast<size_t>(b.size())];
}
QString lossyDecodeQt(const QByteArray& bytes, const Encoding wrong) {
    const QString codec = wrong == Encoding::Latin1 ? QStringLiteral("ISO-8859-1")
        : wrong == Encoding::ShiftJis ? QStringLiteral("Shift_JIS")
        : wrong == Encoding::EucKr ? QStringLiteral("windows-949")
        : EncodingConverter::name(wrong);
    QStringDecoder dec(codec, QStringConverter::Flag::Stateless);
    return dec(bytes);
}
#ifdef Q_OS_WIN
QString lossyDecodeWin(const QByteArray& bytes, const Encoding wrong) {
    UINT cp = 65001;
    switch (wrong) {
    case Encoding::Gbk: case Encoding::Gb18030: cp = 936; break;
    case Encoding::Big5: cp = 950; break;
    case Encoding::ShiftJis: cp = 932; break;
    case Encoding::EucKr: cp = 949; break;
    case Encoding::Windows1252: cp = 1252; break;
    case Encoding::Latin1: cp = 28591; break;
    default: cp = 65001; break;
    }
    const int n = MultiByteToWideChar(cp, 0, bytes.constData(), static_cast<int>(bytes.size()), nullptr, 0);
    if (n <= 0) return {};
    QString out(n, Qt::Uninitialized);
    MultiByteToWideChar(cp, 0, bytes.constData(), static_cast<int>(bytes.size()),
                        reinterpret_cast<LPWSTR>(out.data()), n);
    return out;
}
#endif
class TestMojibakeBenchmark : public QObject {
    Q_OBJECT
    QList<Sentence> m_sentences;
    QFile m_report;
    QTextStream m_out;
    void line(const QString& text) { m_out << text << '\n'; m_out.flush(); qInfo().noquote() << text; }
    Tally summarize(const QString& title, const QMap<QString, Tally>& tallies) {
        line(QString()); line("## " + title);
        Tally all;
        for (auto it = tallies.cbegin(); it != tallies.cend(); ++it) {
            const auto& t = it.value();
            all.total += t.total; all.top1 += t.top1; all.top5 += t.top5;
            line(QStringLiteral("%1  top1 %2/%3 (%4%)  top5 %5/%3").arg(it.key(), -34).arg(t.top1, 3).arg(t.total, 3)
                     .arg(100.0 * t.rate(), 5, 'f', 1).arg(t.top5, 3));
            for (const auto& miss : t.misses.mid(0, 4)) line("    miss: " + miss);
        }
        line(QStringLiteral("TOTAL  top1 %1/%2 (%3%)  top5 %4/%2").arg(all.top1).arg(all.total).arg(100.0 * all.rate(), 0, 'f', 1).arg(all.top5));
        return all;
    }
    // Regression floors, set a little below the 2026-11-08 results (clean 100%,
    // text 95.4%, files 99.6%; before common-character scoring: 61.3% and 58.9%).
    // Raise them when recovery improves; never lower them to make a change pass.
    static void floor(const Tally& all, const double minimum, const char* what) {
        QVERIFY2(all.rate() >= minimum, qPrintable(QStringLiteral("%1: %2% is below the %3% floor").arg(what).arg(100.0 * all.rate(), 0, 'f', 1).arg(100.0 * minimum)));
    }
private slots:
    void initTestCase() {
        QFile file(QString(TEST_DATA_DIR) + "/mojibake_benchmark.json");
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto root = QJsonDocument::fromJson(file.readAll()).object();
        for (const auto& language : {"zh_Hans", "zh_Hant", "ja", "ko", "en", "mixed"})
            for (const auto& value : root.value(language).toArray()) m_sentences.append({.language = language, .text = value.toString()});
        QVERIFY(m_sentences.size() >= 80);
        m_report.setFileName("mojibake-benchmark.txt");
        QVERIFY(m_report.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
        m_out.setDevice(&m_report); m_out.setEncoding(QStringConverter::Utf8);
        line(QStringLiteral("# Mojibake benchmark (%1 sentences)").arg(m_sentences.size()));
    }
    void cleanTextIsKept() {
        // Correct text, including rare characters and accents, must be left alone.
        QMap<QString, Tally> tallies;
        for (const auto& [language, text] : m_sentences) {
            auto& t = tallies[language];
            const auto result = MojibakeAnalyzer::analyze(text);
            ++t.total;
            if (!result.likelyMojibake && result.candidates.first().text == text) { ++t.top1; ++t.top5; }
            else t.misses.append(text + "  ->  " + result.candidates.first().text);
        }
        const auto all = summarize("Clean text kept unchanged", tallies);
        QCOMPARE(all.top1, all.total); // Never "repair" correct text.
        // Extra guard sentences with '?', '??', '・', halfwidth kana, CJK, Korean, Russian, and spaced Chinese.
        for (const auto& extra : {
                 QString::fromUtf8("ファイル・フォルダの設定?"),
                 QString::fromUtf8("本当に大丈夫ですか??"),
                 QString::fromUtf8("半角ｶﾀｶﾅと・記号のテスト"),
                 QString::fromUtf8("北京 上海 广州 深圳"),
                 QString::fromUtf8("Привет, как дела? Файл сохранён."),
                 QString::fromUtf8("내일 회의는 몇 시에 시작하나요?"),
             }) {
            const auto result = MojibakeAnalyzer::analyze(extra);
            QVERIFY2(!result.likelyMojibake && result.candidates.first().text == extra,
                     qPrintable(extra + " -> " + result.candidates.first().text));
        }
    }
    void damagedTextRecovery() {
        // Measures realistic lossy/damaged decoding without skipping non-round-trip sentences.
        struct Case { Encoding src, wrong; QString lang; double minWin, minFffd; };
        const QList<Case> cases{
            {Encoding::Utf8, Encoding::Big5, "zh_Hans", 0.45, 0.47},
            {Encoding::Utf8, Encoding::Big5, "zh_Hant", 0.48, 0.49},
            {Encoding::Utf8, Encoding::Big5, "ja", 0.22, 0.24},
            {Encoding::Utf8, Encoding::ShiftJis, "zh_Hans", 0.72, 0.70},
            {Encoding::Utf8, Encoding::ShiftJis, "zh_Hant", 0.72, 0.70},
            {Encoding::Utf8, Encoding::ShiftJis, "ja", 0.82, 0.80},
            {Encoding::Gbk, Encoding::ShiftJis, "zh_Hans", 0.78, 0.76},
            {Encoding::Big5, Encoding::ShiftJis, "zh_Hant", 0.90, 0.88},
            {Encoding::ShiftJis, Encoding::Big5, "ja", 0.88, 0.88},
            {Encoding::EucKr, Encoding::Gbk, "ko", 0.90, 0.90},
            {Encoding::Utf8, Encoding::Gbk, "zh_Hans", 0.86, 0.86},
            {Encoding::Gbk, Encoding::EucKr, "zh_Hans", 0.85, 0.85},
            {Encoding::Big5, Encoding::EucKr, "zh_Hant", 0.80, 0.80},
            {Encoding::ShiftJis, Encoding::EucKr, "ja", 0.90, 0.90},
        };
        line(QString());
        line("## Lossy / non-round-trip character recovery (top-1)");
        for (const auto& c : cases) {
            auto runDecoder = [&](const char* mode, auto decodeFn, const double minRate) {
                qint64 matchedChars = 0, totalChars = 0;
                for (const auto& [language, text] : m_sentences) {
                    if (language != c.lang) continue;
                    const auto raw = EncodingConverter::encode(text, c.src);
                    if (!raw) continue;
                    const QString bad = decodeFn(*raw, c.wrong);
                    if (bad.isEmpty() || bad == text) continue;
                    const auto res = MojibakeAnalyzer::analyze(bad);
                    const QString top = res.candidates.isEmpty() ? bad : res.candidates.first().text;
                    matchedChars += lcsLength(text, top);
                    totalChars += text.size();
                }
                QVERIFY(totalChars > 0);
                const double rate = static_cast<double>(matchedChars) / static_cast<double>(totalChars);
                line(QStringLiteral("%1 -> %2 (%3, %4)  chars %5%")
                         .arg(EncodingConverter::name(c.src), -9).arg(EncodingConverter::name(c.wrong), -9)
                         .arg(c.lang, -7).arg(mode, -7).arg(100.0 * rate, 5, 'f', 1));
                QVERIFY2(rate >= minRate,
                         qPrintable(QStringLiteral("%1->%2 %3 (%4): %5% < %6%")
                             .arg(EncodingConverter::name(c.src), EncodingConverter::name(c.wrong), c.lang, mode)
                             .arg(100.0 * rate, 0, 'f', 1).arg(100.0 * minRate, 0, 'f', 1)));
            };
#ifdef Q_OS_WIN
            runDecoder("win", lossyDecodeWin, c.minWin);
#endif
            runDecoder("fffd", lossyDecodeQt, c.minFffd);
        }
    }
    void textRecovery() {
        const QList<Mismatch> mismatches{
            {.source = Encoding::Utf8, .wrong = Encoding::Gbk}, {.source = Encoding::Utf8, .wrong = Encoding::Latin1}, {.source = Encoding::Utf8, .wrong = Encoding::Windows1252},
            {.source = Encoding::Utf8, .wrong = Encoding::Big5}, {.source = Encoding::Utf8, .wrong = Encoding::ShiftJis}, {.source = Encoding::Utf8, .wrong = Encoding::EucKr},
            {.source = Encoding::Gbk, .wrong = Encoding::Latin1}, {.source = Encoding::Gbk, .wrong = Encoding::Windows1252}, {.source = Encoding::Big5, .wrong = Encoding::Latin1},
            {.source = Encoding::ShiftJis, .wrong = Encoding::Latin1}, {.source = Encoding::EucKr, .wrong = Encoding::Latin1},
            {.source = Encoding::Gbk, .wrong = Encoding::Big5}, {.source = Encoding::Big5, .wrong = Encoding::Gbk},
            {.source = Encoding::Utf8, .wrong = Encoding::Gbk, .layers = 2}, {.source = Encoding::Utf8, .wrong = Encoding::Windows1252, .layers = 2},
        };
        QMap<QString, Tally> tallies;
        for (const auto& m : mismatches) {
            auto& t = tallies[pairName(m)];
            for (const auto& [language, text] : m_sentences) {
                if (!realistic(m.source, language, text)) continue;
                const auto input = damage(text, m);
                if (!input || *input == text) continue; // Not representable, or the mismatch changes nothing.
                const auto result = MojibakeAnalyzer::analyze(*input);
                ++t.total;
                int rank = 0;
                for (int i = 0; i < result.candidates.size(); ++i) if (result.candidates[i].text == text) { rank = i + 1; break; }
                if (rank == 1) ++t.top1; else t.misses.append(QStringLiteral("%1 -> %2 (rank %3)").arg(text, result.candidates.first().text).arg(rank));
                if (rank >= 1) ++t.top5;
            }
        }
        const auto all = summarize("Damaged text recovered as the first candidate", tallies);
        floor(all, 0.93, "text recovery");
        QCOMPARE(all.top5, all.total); // The original must always be among the five candidates.
    }
    void fileDetection() {
        QMap<QString, Tally> tallies;
        const auto check = [&](const QString& key, const QString& text, const Encoding e) {
            const auto bytes = EncodingConverter::encode(text, e);
            if (!bytes) return;
            auto& t = tallies[key];
            const auto result = ByteEncodingAnalyzer::analyze(*bytes);
            ++t.total;
            const bool first = !result.candidates.isEmpty() && result.candidates.first().text == text;
            const bool listed = std::ranges::any_of(result.candidates, [&](const auto& c) { return c.text == text; });
            if (first) ++t.top1; else t.misses.append(text.left(24) + "  ->  " + (result.candidates.isEmpty() ? QString("(none)") : result.candidates.first().text.left(24)));
            if (listed) ++t.top5;
        };
        for (const QList encodings{Encoding::Utf8, Encoding::Gbk, Encoding::Big5, Encoding::ShiftJis, Encoding::EucKr, Encoding::Windows1252};
             const auto e : encodings) {
            // Single lines are realistic for short notes; paragraphs for ordinary files.
            for (const auto& [language, text] : m_sentences)
                if (text.size() >= 6 && realistic(e, language, text)) check(EncodingConverter::name(e) + " line", text, e);
            QMap<QString, QStringList> paragraphs;
            for (const auto& [language, text] : m_sentences) if (realistic(e, language, text)) paragraphs[language].append(text);
            for (const auto& lines : paragraphs) check(EncodingConverter::name(e) + " paragraph", lines.join('\n'), e);
        }
        const auto all = summarize("Text files decoded with the right encoding first", tallies);
        floor(all, 0.97, "file detection");
    }
};
}  // namespace
QTEST_GUILESS_MAIN(TestMojibakeBenchmark)
#include "TestMojibakeBenchmark.moc"
