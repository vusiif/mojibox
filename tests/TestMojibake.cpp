#include <QTest>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QStringConverter>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "MojibakeAnalyzer.h"
#include "CandidateGenerator.h"
#include "CandidateScorer.h"
#include "ByteEncodingAnalyzer.h"
using namespace mojibake;
namespace {
class TestMojibake : public QObject {
    Q_OBJECT
private slots:
    void converters();
    void qualityScores();
    void recoveryDataset();
    void preservesNormal();
    void damagedAndLimits();
    void mixedText();
    void damagedChineseParagraph();
    void performance();
    void commonCharacterScoring();
    void questionMarkLoss();
    void noBomCjkUtf16NotBinary();
    void damagedUtf8AsCp1252();
    void damagedUtf8AsEastAsianLegacy();
    void mixedLineTextRepair();
    void htmlAndJsonEscapeRecovery();
    void escapeFalsePositiveGuards();
    void windowsLossMarkersAndSpecialBytes();
    void partialLegacyDoubleByteRecovery();
    void duplicateCodesAndCp949();
    void koreanRankingAndSpacedChineseGuard();
    void extendedCodecsRecovery();
    void koi8rDetectionAndCyrillicGuards();
    void russianUtf8AsEastAsianCodecs();
    void big5AsEucKrBeatsLatin1Salad();
    void acronymsAndUnitsStayUnchanged();
};
void TestMojibake::commonCharacterScoring() {
    // Generic UTF-8-as-GBK damage, not only phrases the scorer happens to know.
    const auto damage = [](const QString& text, const Encoding source, const Encoding wrong) {
        const auto bytes = EncodingConverter::encode(text, source);
        return bytes ? EncodingConverter::decode(*bytes, wrong) : std::nullopt;
    };
    for (const auto& text : {QString("测试成功"), QString("文件已保存到桌面"), QString("你好")}) {
        const auto input = damage(text, Encoding::Utf8, Encoding::Gbk);
        QVERIFY2(input, qPrintable(text)); // The UTF-8 bytes of these phrases are valid GBK.
        const auto result = MojibakeAnalyzer::analyze(*input);
        QVERIFY2(result.likelyMojibake, qPrintable(*input));
        QCOMPARE(result.candidates.first().text, text);
    }
    // Legacy bytes read as Latin-1: the native codec beats cross-codec noise such as 脛茫潞脙.
    const QList<std::pair<QString, Encoding>> legacy{{"你好", Encoding::Gbk}, {"中文測試", Encoding::Big5},
                                                    {"こんにちは", Encoding::ShiftJis}, {"파일을 저장했습니다.", Encoding::EucKr}};
    for (const auto& [text, codec] : legacy) {
        const auto input = damage(text, codec, Encoding::Latin1);
        QVERIFY2(input, qPrintable(text));
        QCOMPARE(MojibakeAnalyzer::analyze(*input).candidates.first().text, text);
    }
    QCOMPARE(CandidateScorer::rareCharacters("你好，世界"), 0);
    QVERIFY(CandidateScorer::rareCharacters(QString::fromUtf8("娴嬭瘯鎴愬姛")) >= 4); // 测试成功 read as GBK
    // A GBK file is reported as GBK, not as Latin-1 plus a repair to the same text.
    for (const auto& [text, codec] : QList<std::pair<QString, Encoding>>{{"你好，这是文件内容。", Encoding::Gbk}, {"中文測試，繁體字的文件內容。", Encoding::Big5}}) {
        const auto file = ByteEncodingAnalyzer::analyze(*EncodingConverter::encode(text, codec));
        QVERIFY(!file.candidates.isEmpty());
        QCOMPARE(file.candidates.first().text, text);
        QCOMPARE(file.candidates.first().encoding, codec);
        QVERIFY(file.candidates.first().repairPath.isEmpty());
    }
    QVERIFY(CandidateScorer::rareCharacters(QString::fromUtf8("ﾄ羲ﾃ")) >= 2);    // Halfwidth kana debris.
    // Rare but genuine names stay as typed.
    const auto names = MojibakeAnalyzer::analyze("张鑫和王淼都参加了这次比赛。");
    QVERIFY(!names.likelyMojibake); QCOMPARE(names.candidates.first().text, QString("张鑫和王淼都参加了这次比赛。"));
}
void TestMojibake::questionMarkLoss() {
    for (const auto& text : {QString("??"), QString("文件??.txt"), QString("用户???登录"), QString("?? ??")})
        QVERIFY2(MojibakeAnalyzer::lossyQuestionMarks(text), qPrintable(text));
    for (const auto& text : {QString("What??"), QString("真的吗??"), QString("Really?! Yes?? OK"), QString("单个?问号")})
        QVERIFY2(!MojibakeAnalyzer::lossyQuestionMarks(text), qPrintable(text));
}
void TestMojibake::noBomCjkUtf16NotBinary() {
    // Pure CJK text whose UTF-16 code units have many low bytes in 0x01..0x1F and zero 0x00 high bytes.
    const QString text = QStringLiteral("丁七上下不与世业东中，丁七上下不与世业东中，你好世界，这是一个没有字节顺序标记的纯中文文本。");
    for (const Encoding enc : {Encoding::Utf16LE, Encoding::Utf16BE}) {
        const auto bytes = EncodingConverter::encode(text, enc);
        QVERIFY(bytes.has_value());
        const auto result = ByteEncodingAnalyzer::analyze(*bytes);
        QVERIFY2(!result.probablyBinary, qPrintable(EncodingConverter::name(enc)));
        QVERIFY2(!result.candidates.isEmpty(), qPrintable(EncodingConverter::name(enc)));
        QCOMPARE(result.candidates.first().encoding, enc);
        QCOMPARE(result.candidates.first().text, text);
    }
}
void TestMojibake::converters() {
    qInfo() << "Qt native codecs:" << QStringConverter::availableCodecs();
    const auto available = EncodingConverter::supported();
    for (const auto e : available) qInfo() << "Tool codec:" << EncodingConverter::name(e);
    QVERIFY(available.contains(Encoding::Utf8));
    QVERIFY(available.contains(Encoding::Latin1));
#ifdef Q_OS_WIN
    for (auto e : {Encoding::Windows1252, Encoding::Gbk, Encoding::Gb18030, Encoding::Big5, Encoding::ShiftJis, Encoding::EucKr})
        QVERIFY2(available.contains(e), qPrintable(EncodingConverter::name(e)));
#endif
    QCOMPARE(*EncodingConverter::encode("你好", Encoding::Utf8), QByteArray::fromHex("e4bda0e5a5bd"));
    QCOMPARE(*EncodingConverter::encode("你好", Encoding::Gbk), QByteArray::fromHex("c4e3bac3"));
    QCOMPARE(*EncodingConverter::encode("中文", Encoding::Big5), QByteArray::fromHex("a4a4a4e5"));
    QCOMPARE(*EncodingConverter::encode("こんにちは", Encoding::ShiftJis), QByteArray::fromHex("82b182f182c982bf82cd"));
    QCOMPARE(*EncodingConverter::encode("안녕", Encoding::EucKr), QByteArray::fromHex("bec8b3e7"));
    QVERIFY(!EncodingConverter::encode("你好", Encoding::Latin1));
    QVERIFY(!EncodingConverter::encode("😀", Encoding::Gbk));
    QVERIFY(!EncodingConverter::decode(QByteArray::fromHex("e4bd"), Encoding::Utf8));
    QVERIFY(!EncodingConverter::decode(QByteArray::fromHex("81"), Encoding::Gbk));
    QVERIFY(!EncodingConverter::decode(QByteArray::fromHex("c0af"), Encoding::Utf8));
    QVERIFY(!EncodingConverter::encode(QString(QChar(0xd800)), Encoding::Utf8));
    const QString binary = QString::fromUtf8("A\0B", 3);
    QCOMPARE(*EncodingConverter::decode(*EncodingConverter::encode(binary, Encoding::Utf8), Encoding::Utf8), binary);
    QCOMPARE(*EncodingConverter::decode(QByteArray(""), Encoding::Utf8), QString(""));
    QCOMPARE(*EncodingConverter::encode("😀", Encoding::Gb18030), QByteArray::fromHex("9439fc36"));
}
void TestMojibake::qualityScores() {
    const auto shortSample = QString("ä½ å¥½ ").repeated(10);
    const auto longSample = QString("ä½ å¥½ ").repeated(100);
    QCOMPARE(CandidateScorer::score({.text = shortSample, .path = {}}), CandidateScorer::score({.text = longSample, .path = {}}));
    const Candidate complete{.text = "你好世界", .path = {{.encodeAs = Encoding::Gbk, .decodeAs = Encoding::Utf8}}};
    Candidate partial{.text = "你好�世界", .path = {{.encodeAs = Encoding::Gbk, .decodeAs = Encoding::Utf8, .segmented = false, .partial = true}}};
    partial.reversible = false;
    QVERIFY(CandidateScorer::score(complete) > CandidateScorer::score(partial));
    for (const auto damaged = MojibakeAnalyzer::analyze("浣犲ソ�"); const auto& c : damaged.candidates) {
        QVERIFY(c.score >= 0 && c.score <= 100);
    }
    QVERIFY(CandidateScorer::score({.text = QString(1000, QChar(0xfffd)), .path = {}}) >= 0);
}
void TestMojibake::recoveryDataset() {
    QFile file(QString(TEST_DATA_DIR) + "/mojibake_cases.json");
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto dataset = QJsonDocument::fromJson(file.readAll()).array();
    QVERIFY(dataset.size() >= 8);
    auto encoding = [](const QString& name) {
        for (const auto e : EncodingConverter::supported()) if (EncodingConverter::name(e) == name) return e;
        return Encoding::Utf8;
    };
    for (const auto& value : dataset) {
        const auto item = value.toObject();
        const auto original = item["original"].toString();
        const auto source = encoding(item["source"].toString());
        const auto wrong = encoding(item["wrong"].toString());
        QString input = original;
        const int layers = item["layers"].toInt(1);
        for (int i = 0; i < layers; ++i) {
            const auto bytes = EncodingConverter::encode(input, source);
            QVERIFY2(bytes.has_value(), qPrintable(item["name"].toString()));
            const auto decoded = EncodingConverter::decode(*bytes, wrong);
            QVERIFY2(decoded.has_value(), qPrintable(item["name"].toString()));
            input = *decoded;
        }
        if (item.contains("mojibake")) QCOMPARE(input, item["mojibake"].toString());
        const auto result = MojibakeAnalyzer::analyze(input);
        qInfo().noquote() << item["name"].toString() << "input:" << input;
        for (const auto& c : result.candidates) qInfo().noquote() << c.score << c.text;
        QVERIFY(!result.candidates.isEmpty());
        QVERIFY2(std::ranges::any_of(result.candidates, [&](const auto& c) { return c.text == original; }),
                 qPrintable("Missing candidate: " + item["name"].toString()));
        if (item["top"].toBool()) QCOMPARE(result.candidates.first().text, original);
        QSet<QString> seen;
        for (const auto& c : result.candidates) {
            QVERIFY(!seen.contains(c.text)); seen.insert(c.text);
            QVERIFY(c.path.size() <= 2);
            if (!c.reversible) continue;
            QString restored = c.text;
            for (auto it = c.path.crbegin(); it != c.path.crend(); ++it) {
                const auto inverse = CandidateGenerator::transform(restored, {.encodeAs = it->decodeAs, .decodeAs = it->encodeAs});
                QVERIFY(inverse.has_value()); restored = *inverse;
            }
            QCOMPARE(restored, input);
        }
    }
}
void TestMojibake::preservesNormal() {
    for (const auto& text : {QString("Hello World"), QString("你好世界"), QString("正常的中文文本。"),
                             QString("日本語 こんにちは"), QString("繁體中文測試"), QString("안녕하세요"),
                             QString("café naïve Straße São Paulo"), QString("😀🧮 ∑ π ± 中文 English\n\t")}) {
        const auto result = MojibakeAnalyzer::analyze(text);
        QVERIFY(!result.likelyMojibake);
        QCOMPARE(result.candidates.first().text, text);
    }
}
void TestMojibake::damagedAndLimits() {
    for (const auto& text : {QString("你好�"), QString("??"), QString("浣犲ソ�")}) {
        const auto result = MojibakeAnalyzer::analyze(text);
        QVERIFY(result.possibleLoss);
        QCOMPARE(result.confidence, Confidence::Unknown);
    }
    QVERIFY(MojibakeAnalyzer::analyze(QString(MojibakeAnalyzer::MaxInputBytes + 1, 'a')).tooLarge);
    const auto cancelled = std::make_shared<std::atomic_bool>(true);
    QVERIFY(MojibakeAnalyzer::analyze("ä½ å¥½", cancelled).cancelled);
    QVERIFY(MojibakeAnalyzer::analyze("").candidates.isEmpty());
}
void TestMojibake::mixedText() {
    const auto result = MojibakeAnalyzer::analyze("正常前缀：ä½ å¥½\nEnglish");
    QCOMPARE(result.candidates.first().text, QString("正常前缀：你好\nEnglish"));
    QVERIFY(result.likelyMojibake);
}
void TestMojibake::performance() {
    for (const int bytes : {32, 1024, 100 * 1024, 1024 * 1024}) {
        QElapsedTimer timer; timer.start();
        const auto result = MojibakeAnalyzer::analyze(QString(bytes, 'a'));
        QCOMPARE(result.candidates.first().text, QString(bytes, 'a'));
        QVERIFY(result.generated <= 100);
        qInfo() << "ASCII bytes" << bytes << "elapsed ms" << timer.elapsed();
    }
    QElapsedTimer timer; timer.start();
    const auto result = MojibakeAnalyzer::analyze(QString("ä½ å¥½ ").repeated(16000));
    QVERIFY(result.generated <= 100);
    qInfo() << "large mojibake elapsed ms" << timer.elapsed() << "candidates" << result.generated;
    // Common-character lookups run for every candidate; keep large CJK input bounded too.
    timer.restart();
    const auto chinese = MojibakeAnalyzer::analyze(QString("明天早上八点开会，记得带上电脑。").repeated(20000));
    QVERIFY(!chinese.likelyMojibake); QVERIFY(chinese.generated <= 100);
    qInfo() << "large Chinese elapsed ms" << timer.elapsed() << "candidates" << chinese.generated;
}
void TestMojibake::damagedChineseParagraph() {
    const QString input = "璇峰皬缁勮礋璐ｄ汉鍦ㄧ兢鍐呮眹鎶ュ綋鍓嶉」鐩繘搴︿互鍙婇亣鍒扮殑闂锛屾柟渚挎寚瀵艰�佸笀鎺屾彙椤圭洰鎯呭喌銆佸強鏃剁粰鍑烘寚瀵煎缓璁�傜鍚勪綅椤圭洰鎺ㄨ繘椤哄埄";
    const auto result = MojibakeAnalyzer::analyze(input);
    QVERIFY(!result.candidates.isEmpty());
    const auto& best = result.candidates.first();
    // Both lost 0x80 bytes (老 = E8 80 81, 。 = E3 80 82) have 2 surviving UTF-8 bytes
    // and are reconstructed offline using byte constraints + ZhWordLm, while remaining
    // explicitly marked partial / non-reversible with possibleLoss.
    QCOMPARE(best.text, QString("请小组负责人在群内汇报当前项目进度以及遇到的问题，方便指导老师掌握项目情况、及时给出指导建议。祝各位项目推进顺利"));
    QVERIFY(!best.reversible);
    QVERIFY(result.likelyMojibake);
    QVERIFY(result.possibleLoss);
    QCOMPARE(result.confidence, Confidence::Unknown);
    for (const QString& readable : {QString("请小组负责人在群内汇报当前项目进度。�"),
                                    QString("正常文本�仍然可读�不该被改成替换字符。")}) {
        const auto unchanged = MojibakeAnalyzer::analyze(readable);
        QCOMPARE(unchanged.candidates.first().text, readable);
        QVERIFY(!unchanged.likelyMojibake);
    }
}
void TestMojibake::damagedUtf8AsCp1252() {
    // UTF-8 Chinese text read lossily as Windows-1252 (e.g. Python cp1252 replace)
    // turns undefined bytes (0x81, 0x8D, 0x8F, 0x90, 0x9D) into U+FFFD, while line 2
    // has none and would succeed under strict segmented decoding alone.
    QStringDecoder cp1252("Windows-1252", QStringConverter::Flag::Stateless);
    QVERIFY(cp1252.isValid());
    QString input = cp1252(QByteArray("球栅阵列封装工艺与故障分析\n第一章 引言"));
    for (QChar& ch : input)
        if (ch == QChar(0x81) || ch == QChar(0x8d) || ch == QChar(0x8f) || ch == QChar(0x90) || ch == QChar(0x9d))
            ch = QChar(0xfffd);
    QVERIFY(input.contains(QChar(0xfffd)));
    const auto result = MojibakeAnalyzer::analyze(input);
    QVERIFY(!result.candidates.isEmpty());
    const auto& best = result.candidates.first();
    QCOMPARE(best.text, QStringLiteral("球栅阵列封装工艺与故障分析\n第一章 引言"));
    QVERIFY(!best.reversible);
    QVERIFY(result.likelyMojibake);
    QVERIFY(result.possibleLoss);
    QCOMPARE(result.confidence, Confidence::Unknown);
}
void TestMojibake::damagedUtf8AsEastAsianLegacy() {
    // UTF-8 text read lossily as Big5, Shift-JIS, or EUC-KR produces U+FFFD holes;
    // partialUtf8 must recover the readable sections (and surviving-byte holes) for all three.
    struct Case { const char* codec; QString truth; QString expectedSubstr; int minPercent; };
    const QList<Case> cases{
        {"Big5", QString::fromUtf8("繁體中文編碼測試段落，驗證局部恢復與殘存位元組回補。"), QString::fromUtf8("編碼測試"), 45},
        {"Shift_JIS", QString::fromUtf8("日本語の文字化け修復テスト文章です。失われたバイトも復元します。"), QString::fromUtf8("文章です。"), 70},
        {"windows-949", QString::fromUtf8("한국어 인코딩 복구 테스트 문장입니다. 손상된 부분을 확인합니다."), QString::fromUtf8("복구"), 30},
    };
    for (const auto& c : cases) {
        QStringDecoder dec(c.codec, QStringConverter::Flag::Stateless);
        QVERIFY2(dec.isValid(), c.codec);
        const QString garbled = dec(c.truth.toUtf8());
        QVERIFY2(garbled.contains(QChar(0xfffd)), c.codec);
        const auto result = MojibakeAnalyzer::analyze(garbled);
        QVERIFY2(!result.candidates.isEmpty(), c.codec);
        QVERIFY2(result.likelyMojibake,
                 qPrintable(QString("%1: top=%2 score=%3 origScore=%4")
                     .arg(c.codec, result.candidates.first().text)
                     .arg(result.candidates.first().score)
                     .arg(CandidateScorer::score(Candidate{.text = garbled, .path = {}}))));
        QVERIFY2(!result.candidates.first().reversible, c.codec);
        QVERIFY2(result.possibleLoss, c.codec);
        QVERIFY2(result.candidates.first().text.contains(c.expectedSubstr),
                 qPrintable(QString("%1: got %2").arg(c.codec, result.candidates.first().text)));
        int matched = 0, nonAscii = 0;
        for (const QChar ch : c.truth) {
            if (ch.unicode() >= 0x80) {
                ++nonAscii;
                if (result.candidates.first().text.contains(ch)) ++matched;
            }
        }
        QVERIFY2(matched * 100 >= nonAscii * c.minPercent,
                 qPrintable(QString("%1: matched %2/%3 -> %4").arg(c.codec).arg(matched).arg(nonAscii).arg(result.candidates.first().text)));
    }
}
void TestMojibake::mixedLineTextRepair() {
    // Line 1: clean Chinese (must stay locked verbatim)
    // Line 2: UTF-8 read as GBK
    // Line 3: UTF-8 read as Latin-1
    const QString clean1 = QString::fromUtf8("正常中文标题，不能被破坏");
    const QString target2 = QString::fromUtf8("文件已保存到桌面");
    const QString target3 = QString::fromUtf8("这是误按西欧编码读取的段落");
    const auto garbled2 = EncodingConverter::decode(target2.toUtf8(), Encoding::Gbk);
    const auto garbled3 = EncodingConverter::decode(target3.toUtf8(), Encoding::Latin1);
    QVERIFY(garbled2 && garbled3);

    const QString input = clean1 + "\r\n" + *garbled2 + "\n" + *garbled3;
    const auto result = MojibakeAnalyzer::analyze(input);
    QVERIFY(!result.candidates.isEmpty());
    QVERIFY(result.likelyMojibake);
    QCOMPARE(result.candidates.first().text, clean1 + "\r\n" + target2 + "\n" + target3);
    QVERIFY(!result.candidates.first().reversible);
}
void TestMojibake::htmlAndJsonEscapeRecovery() {
    // 1. Single-layer hex & decimal HTML numeric entities (including non-BMP emoji).
    {
        const QString input = QStringLiteral("&#x4F60;&#x597D;&#xFF0C;&#x4E16;&#x754C;&#x1F600;");
        const auto res = MojibakeAnalyzer::analyze(input);
        QVERIFY(res.likelyMojibake);
        QCOMPARE(res.confidence, Confidence::High);
        QCOMPARE(res.candidates.first().text, QString::fromUtf8("你好，世界😀"));
        QVERIFY(res.candidates.first().reversible);
        QCOMPARE(res.candidates.first().path.size(), 1);
        QCOMPARE(res.candidates.first().path.first().escape, EscapeKind::HtmlEntity);
    }
    {
        const QString input = QStringLiteral("&#20320;&#22909;&#19990;&#30028;");
        const auto res = MojibakeAnalyzer::analyze(input);
        QVERIFY(res.likelyMojibake);
        QCOMPARE(res.candidates.first().text, QString::fromUtf8("你好世界"));
        QVERIFY(res.candidates.first().reversible);
    }
    // 2. Double-encoded HTML entities (numeric + named).
    {
        const QString input = QStringLiteral("&amp;#x7403;&amp;#x6805;&amp;#xFF08;Ratio &gt; 0.66&amp;#xFF09;&quot;OK&quot;");
        const auto res = MojibakeAnalyzer::analyze(input);
        QVERIFY(res.likelyMojibake);
        QCOMPARE(res.confidence, Confidence::High);
        QCOMPARE(res.candidates.first().text, QString::fromUtf8("球栅（Ratio > 0.66）\"OK\""));
        QVERIFY(res.candidates.first().reversible);
        QCOMPARE(res.candidates.first().path.size(), 2);
        QCOMPARE(res.candidates.first().path[0].escape, EscapeKind::HtmlEntity);
        QCOMPARE(res.candidates.first().path[1].escape, EscapeKind::HtmlEntity);
    }
    // 3. JSON Unicode escape string body (with \r\n, \", and UTF-16 surrogate pair).
    {
        const QString input = QStringLiteral(R"(\u4f60\u597d\u4e16\u754c\r\n\u201c\u6d4b\u8bd5\u201d \"ok\" \ud83d\ude00)");
        const auto res = MojibakeAnalyzer::analyze(input);
        QVERIFY(res.likelyMojibake);
        QCOMPARE(res.confidence, Confidence::High);
        QCOMPARE(res.candidates.first().text, QString::fromUtf8("你好世界\r\n“测试” \"ok\" 😀"));
        QVERIFY(res.candidates.first().reversible);
        QCOMPARE(res.candidates.first().path.size(), 1);
        QCOMPARE(res.candidates.first().path.first().escape, EscapeKind::JsonUnicode);
    }
    // 4. Structured JSON container with escaped CJK: unescape \uXXXX while preserving JSON syntax (\n, \\, \").
    {
        const QString input = QStringLiteral(R"({"msg": "\u4f60\u597d\u4e16\u754c\n\u6d4b\u8bd5", "path": "C:\\a\\b"})");
        const auto res = MojibakeAnalyzer::analyze(input);
        QVERIFY(res.likelyMojibake);
        const QString expected = QString::fromUtf8(R"({"msg": "你好世界\n测试", "path": "C:\\a\\b"})");
        QCOMPARE(res.candidates.first().text, expected);
        QVERIFY(res.candidates.first().reversible);
        QJsonParseError err;
        const auto doc = QJsonDocument::fromJson(res.candidates.first().text.toUtf8(), &err);
        QCOMPARE(err.error, QJsonParseError::NoError);
        QVERIFY(doc.isObject());
        QCOMPARE(doc.object().value("msg").toString(), QString::fromUtf8("你好世界\n测试"));
    }
    // 5. File analyzer path (UTF-8 / ASCII file containing HTML or JSON escapes).
    {
        const QByteArray fileBytes = QByteArrayLiteral("&#x6587;&#x4EF6;&#x6D4B;&#x8BD5;");
        const auto fileRes = ByteEncodingAnalyzer::analyze(fileBytes);
        QVERIFY(!fileRes.candidates.isEmpty());
        QCOMPARE(fileRes.candidates.first().text, QString::fromUtf8("文件测试"));
        QVERIFY(fileRes.candidates.first().reversible);
        QCOMPARE(fileRes.candidates.first().repairPath.size(), 1);
        QCOMPARE(fileRes.candidates.first().repairPath.first().escape, EscapeKind::HtmlEntity);
    }
}
void TestMojibake::escapeFalsePositiveGuards() {
    // Ordinary HTML markup, normal JSON, escaped backslashes, and URL query strings must stay untouched.
    const QList<QString> untouched{
        QStringLiteral("<div class=\"box\"><p>Hello &amp; welcome &lt;user&gt; &copy; &#169; 2026</p></div>"),
        QStringLiteral("<a href=\"https://example.com/?a=1&amp;b=2\">Link &rarr; &#160;</a>"),
        QStringLiteral(R"({"name": "Alice", "msg": "line1\nline2", "path": "C:\\Users\\demo", "xss": "\u003cscript\u003e"})"),
        QStringLiteral(R"(\\u4f60\\u597d\\u4e16\\u754c)"),
        QStringLiteral("https://example.com/search?a=1&copy=2&reg=3&amp=4"),
        QStringLiteral("Tom &amp; Jerry"),
    };
    for (const auto& text : untouched) {
        const auto res = MojibakeAnalyzer::analyze(text);
        QVERIFY2(!res.likelyMojibake, qPrintable(text));
        QCOMPARE(res.candidates.first().text, text);
    }
    // HTML markup with dense CJK numeric entities: decode CJK entities while keeping HTML syntax entities intact.
    {
        const QString html = QStringLiteral("<p>&#x4F60;&#x597D;&#x4E16;&#x754C; &amp; a &lt; b</p>");
        const auto res = MojibakeAnalyzer::analyze(html);
        QVERIFY(res.likelyMojibake);
        QCOMPARE(res.candidates.first().text, QString::fromUtf8("<p>你好世界 &amp; a &lt; b</p>"));
    }
    // Anti-over-decoding: double-escaped HTML syntax stops after peeling one layer to &lt;script&gt;.
    {
        const QString dbl = QStringLiteral("&amp;lt;script&amp;gt;");
        const auto res = MojibakeAnalyzer::analyze(dbl);
        QVERIFY(res.likelyMojibake);
        QCOMPARE(res.candidates.first().text, QStringLiteral("&lt;script&gt;"));
    }
}
void TestMojibake::windowsLossMarkersAndSpecialBytes() {
    // 1. UTF-8 read by Windows CP932: '・' (U+30FB) loss marker + U+0080 single byte ('开' = E5 BC 80).
    {
        const QString garbled = QString::fromUtf8("譏主､ｩ譌ｩ荳雁・轤ｹ蠑") + QChar(0x0080)
                              + QString::fromUtf8("莨夲ｼ瑚ｮｰ蠕怜ｸｦ荳顔鳩閼代") + QChar(0x0080)
                              + QString::fromUtf8("・");
        const auto res = MojibakeAnalyzer::analyze(garbled);
        QVERIFY(res.likelyMojibake);
        QVERIFY(res.possibleLoss);
        QCOMPARE(res.confidence, Confidence::Unknown);
        const auto& top = res.candidates.first();
        QVERIFY(!top.reversible);
        QVERIFY(std::ranges::any_of(top.path, [](const Transformation& t) { return t.partial; }));
        QVERIFY2(top.text.contains(QString::fromUtf8("明天早上")), qPrintable(top.text));
        QVERIFY2(top.text.contains(QString::fromUtf8("开会，记得带上电脑")), qPrintable(top.text));
        QVERIFY2(!top.text.endsWith('E'), qPrintable(top.text));
    }
    // 2. Same input after copy/paste strips invisible U+0080 control characters: surviving characters still recover.
    {
        const QString stripped = QString::fromUtf8("譏主､ｩ譌ｩ荳雁・轤ｹ蠑莨夲ｼ瑚ｮｰ蠕怜ｸｦ荳顔鳩閼代・");
        const auto res = MojibakeAnalyzer::analyze(stripped);
        QVERIFY(res.likelyMojibake);
        QVERIFY(res.possibleLoss);
        QVERIFY2(res.candidates.first().text.contains(QString::fromUtf8("明天早上")), qPrintable(res.candidates.first().text));
        QVERIFY2(res.candidates.first().text.contains(QString::fromUtf8("记得带上电脑")), qPrintable(res.candidates.first().text));
    }
    // 3. UTF-8 read by Windows CP950 (Big5): '?' loss markers + PUA + U+0080.
    {
        const QString garbled = QStringLiteral("?") + QChar(0xe394) + QString::fromUtf8("予?拐??恍??")
                              + QChar(0xf55e) + QString::fromUtf8("?嚗") + QChar(0xf5fd)
                              + QString::fromUtf8("?敺") + QChar(0xe919) + QString::fromUtf8("葆銝")
                              + QChar(0xf4c4) + QChar(0xeb63) + QString::fromUtf8("?艾")
                              + QChar(0x0080) + QStringLiteral("?");
        const auto res = MojibakeAnalyzer::analyze(garbled);
        QVERIFY(res.likelyMojibake);
        QVERIFY(res.possibleLoss);
        QVERIFY(!res.candidates.first().reversible);
        QVERIFY2(res.candidates.first().text.contains(QString::fromUtf8("天")), qPrintable(res.candidates.first().text));
        QVERIFY2(res.candidates.first().text.contains(QString::fromUtf8("得帶上電")), qPrintable(res.candidates.first().text));
    }
    // 4. Clean text containing '?', '??', '・', halfwidth kana, Japanese, Korean, Russian must stay untouched.
    for (const auto& clean : {
             QString::fromUtf8("ファイル・フォルダの設定を確認しますか?"),
             QString::fromUtf8("システム・アップデート完了"),
             QString::fromUtf8("真的吗?? 这也太离谱了吧?"),
             QString::fromUtf8("テスト・ページ (Test?)"),
             QString::fromUtf8("ﾌｧｲﾙ名を確認?"),
             QString::fromUtf8("Привет, как дела? Всё хорошо!"),
             QString::fromUtf8("내일 회의는 몇 시에 시작하나요?"),
         }) {
        const auto res = MojibakeAnalyzer::analyze(clean);
        QVERIFY2(!res.likelyMojibake, qPrintable(clean + " -> " + res.candidates.first().text));
        QCOMPARE(res.candidates.first().text, clean);
    }
}
void TestMojibake::partialLegacyDoubleByteRecovery() {
    // 1. GBK read by Windows CP932 with '・' loss marker (misaligned double-byte stream).
    {
        const QString garbled = QString::fromUtf8("ﾃ") + QChar(0xe5af)
                              + QString::fromUtf8("・酲ﾏｰﾋｵ譱ｪｻ皀ｬｼﾇｵﾃｴ") + QChar(0xe668)
                              + QString::fromUtf8("ﾏｵ酘ﾔ｡｣");
        const auto res = MojibakeAnalyzer::analyze(garbled);
        QVERIFY(res.likelyMojibake);
        QVERIFY(res.possibleLoss);
        const auto& top = res.candidates.first();
        QVERIFY(!top.reversible);
        QVERIFY(std::ranges::any_of(top.path, [](const Transformation& t) { return t.partial && t.decodeAs == Encoding::Gbk; }));
        QVERIFY2(top.text.contains(QString::fromUtf8("上八点开会，记得带上电脑。")), qPrintable(top.text));
        QVERIFY2(!top.text.contains(QChar('E')), qPrintable(top.text));
    }
    // 2. Shift-JIS read by browser Big5 decoder with U+FFFD loss marker.
    {
        const QString garbled = QString() + QChar(0xe855) + QChar(0xe6ba) + QChar(0xefbf) + QChar(0xf42d)
                              + QChar(0xf4fd) + QChar(0xefc0) + QChar(0xf5f4) + QChar(0xe4f7) + QChar(0xe3ca)
                              + QChar(0xfffd) + QChar(0xef9c) + QChar(0xefda) + QChar(0xe33f) + QChar(0xefcf)
                              + QChar(0xefdb) + QChar(0xefcf) + QChar(0xefaa) + QChar(0xeeba);
        const auto res = MojibakeAnalyzer::analyze(garbled);
        QVERIFY(res.likelyMojibake);
        QVERIFY(res.possibleLoss);
        const auto& top = res.candidates.first();
        QVERIFY(!top.reversible);
        QVERIFY(std::ranges::any_of(top.path, [](const Transformation& t) { return t.partial && t.decodeAs == Encoding::ShiftJis; }));
        QVERIFY2(top.text.contains(QString::fromUtf8("明日の会議は午前十")), qPrintable(top.text));
        QVERIFY2(top.text.contains(QString::fromUtf8("から始まります。")), qPrintable(top.text));
    }
    // 3. Big5 read by Shift-JIS with '・' loss marker.
    {
        const QString garbled = QString::fromUtf8("･ｿｦbｸ・J｡Aｽﾐｵyｭﾔ｡K｡K");
        const auto res = MojibakeAnalyzer::analyze(garbled);
        QVERIFY(res.likelyMojibake);
        QVERIFY(res.possibleLoss);
        const auto& top = res.candidates.first();
        QVERIFY(!top.reversible);
        QVERIFY2(top.text.contains(QString::fromUtf8("正在")), qPrintable(top.text));
        QVERIFY2(top.text.contains(QString::fromUtf8("，請稍候……")), qPrintable(top.text));
    }
}
void TestMojibake::duplicateCodesAndCp949() {
    // 1. EUC-KR uses CP949 (windows-949): extended Hangul 0x81 0x41 -> U+AC02 ('갂') round-trips cleanly.
    {
        const QByteArray cp949Bytes = QByteArray::fromHex("8141");
        const auto decoded = EncodingConverter::decode(cp949Bytes, Encoding::EucKr);
        QVERIFY(decoded.has_value());
        QCOMPARE(*decoded, QString(QChar(0xac02)));
        const auto encoded = EncodingConverter::encode(*decoded, Encoding::EucKr);
        QVERIFY(encoded.has_value());
        QCOMPARE(*encoded, cp949Bytes);
    }
    // 2. Shift-JIS (CP932) duplicate codes (EDxx / EExx / FAxx / 87xx) must not silently corrupt text.
    //    Build garbled text by decoding original bytes with Shift_JIS (preserving EDxx -> duplicate char).
    auto decodeRaw = [](const QByteArray& bytes, const char* codec) {
        QStringDecoder dec(codec, QStringConverter::Flag::Stateless);
        return dec(bytes);
    };
    const QList<std::pair<QString, Encoding>> dupCases{
        {QString::fromUtf8("这份报告需要在周五之前提交给经理审核。"), Encoding::Gbk},
        {QString::fromUtf8("春节期间高铁票非常紧张，最好提前一个月预订。"), Encoding::Gbk},
        {QString::fromUtf8("印表機沒紙了，麻煩幫忙加一下。"), Encoding::Big5},
    };
    for (const auto& [truth, srcEnc] : dupCases) {
        const auto raw = EncodingConverter::encode(truth, srcEnc);
        QVERIFY2(raw.has_value(), qPrintable(truth));
        const QString garbled = decodeRaw(*raw, "Shift_JIS");
        QVERIFY2(!garbled.contains(QChar(0xfffd)), qPrintable(truth));
        const auto res = MojibakeAnalyzer::analyze(garbled);
        QVERIFY2(res.likelyMojibake, qPrintable(truth));
        QCOMPARE(res.candidates.first().text, truth);
        // Non-canonical duplicate byte resolution must not claim strict reversibility.
        QVERIFY2(!res.candidates.first().reversible, qPrintable(truth));
    }
    // 2b. Combined loss (U+001A) + CP932 duplicate code ('项目' vs '消嗫') in partialLegacy.
    {
        const QString truth = QString::fromUtf8("项目进度比预期慢了一周，需要调整计划。");
        const auto raw = EncodingConverter::encode(truth, Encoding::Gbk);
        QVERIFY(raw.has_value());
        const QString garbled = decodeRaw(*raw, "Shift_JIS");
        const auto res = MojibakeAnalyzer::analyze(garbled);
        QVERIFY(res.likelyMojibake);
        QVERIFY2(res.candidates.first().text.contains(QString::fromUtf8("项目进度比预期")), qPrintable(res.candidates.first().text));
        QVERIFY2(!res.candidates.first().text.contains(QString::fromUtf8("消嗫")), qPrintable(res.candidates.first().text));
        QVERIFY(!res.candidates.first().reversible);
    }
    // 3. Normal EncodingConverter::encode output for standard file saving remains canonical.
    {
        const auto sjisApprox = EncodingConverter::encode(QString(QChar(0x2252)), Encoding::ShiftJis); // ≒
        QVERIFY(sjisApprox.has_value());
        QCOMPARE(*sjisApprox, QByteArray::fromHex("81e0"));
    }
}
void TestMojibake::koreanRankingAndSpacedChineseGuard() {
    // 1. Spaced Korean read as GBK must rank the original Korean first.
    for (const auto& truth : {
             QString::fromUtf8("잠시 후에 다시 시도해 주세요."),
             QString::fromUtf8("내일 회의는 오전 열 시에 시작합니다."),
             QString::fromUtf8("인쇄가 완료되었습니다."),
             QString::fromUtf8("파일을 저장했습니다."),
         }) {
        const auto raw = EncodingConverter::encode(truth, Encoding::EucKr);
        QVERIFY(raw.has_value());
        const auto garbled = EncodingConverter::decode(*raw, Encoding::Gbk);
        QVERIFY(garbled.has_value());
        const auto res = MojibakeAnalyzer::analyze(*garbled);
        QVERIFY2(res.likelyMojibake, qPrintable(truth));
        QCOMPARE(res.candidates.first().text, truth);
    }
    // 2. Korean read as Big5 (including single-word greetings) must rank Korean over pseudo-GBK hanzi.
    for (const auto& truth : {QString::fromUtf8("안녕하세요"), QString::fromUtf8("감사합니다")}) {
        const auto raw = EncodingConverter::encode(truth, Encoding::EucKr);
        QVERIFY(raw.has_value());
        const auto garbled = EncodingConverter::decode(*raw, Encoding::Big5);
        QVERIFY(garbled.has_value());
        const auto res = MojibakeAnalyzer::analyze(*garbled);
        QVERIFY2(res.likelyMojibake, qPrintable(truth));
        QCOMPARE(res.candidates.first().text, truth);
    }
    // 3. Genuine spaced Chinese must never be misrepaired into random Hangul.
    for (const auto& clean : {
             QString::fromUtf8("北京 上海 广州 深圳"),
             QString::fromUtf8("第一章 引言 第二章 概述"),
             QString::fromUtf8("你好 世界 明天 见"),
         }) {
        const auto res = MojibakeAnalyzer::analyze(clean);
        QVERIFY2(!res.likelyMojibake, qPrintable(clean + " -> " + res.candidates.first().text));
        QCOMPARE(res.candidates.first().text, clean);
    }
}
void TestMojibake::extendedCodecsRecovery() {
    auto garble = [](const QString& truth, const Encoding src, const Encoding wrong) -> QString {
        const auto bytes = EncodingConverter::encode(truth, src);
        if (!bytes) return {};
        QStringDecoder dec(wrong == Encoding::Latin1 ? "ISO-8859-1"
            : wrong == Encoding::ShiftJis ? "Shift_JIS"
            : wrong == Encoding::EucKr ? "windows-949"
            : wrong == Encoding::EucJp ? "EUC-JP"
            : wrong == Encoding::Windows1251 ? "windows-1251"
            : wrong == Encoding::Koi8R ? "KOI8-R"
            : wrong == Encoding::Cp866 ? "IBM866"
            : wrong == Encoding::Cp437 ? "IBM437"
            : EncodingConverter::name(wrong).toUtf8().constData(),
            QStringConverter::Flag::Stateless);
        return dec(*bytes);
    };
    struct Case { QString truth; Encoding src, wrong; };
    const QList<Case> exactCases{
        {QString::fromUtf8("明日の会議は午前十時から始まります。"), Encoding::EucJp, Encoding::Windows1252},
        {QString::fromUtf8("Привет, как дела?"), Encoding::Windows1251, Encoding::Windows1252},
        {QString::fromUtf8("Неверное имя пользователя или пароль."), Encoding::Koi8R, Encoding::Windows1251},
        {QString::fromUtf8("Завтра в девять утра состоится совещание."), Encoding::Cp866, Encoding::Windows1251},
        {QString::fromUtf8("Неверное имя пользователя или пароль."), Encoding::Utf8, Encoding::Windows1251},
        {QString::fromUtf8("文件已保存到桌面"), Encoding::Gbk, Encoding::Cp437},
        {QString::fromUtf8("明日の会議は午前十時から始まります。"), Encoding::ShiftJis, Encoding::Cp437},
    };
    for (const auto& c : exactCases) {
        const QString bad = garble(c.truth, c.src, c.wrong);
        QVERIFY2(!bad.isEmpty() && bad != c.truth, qPrintable(c.truth));
        const auto res = MojibakeAnalyzer::analyze(bad);
        QVERIFY2(res.likelyMojibake, qPrintable(c.truth + " | bad=" + bad));
        QCOMPARE(res.candidates.first().text, c.truth);
    }
    // Clean ASCII file tree with box-drawing characters and clean Russian/Ukrainian must stay untouched.
    for (const auto& clean : {
             QString::fromUtf8("project/\n├── src/\n│   └── main.cpp\n└── README.md"),
             QString::fromUtf8("Файл успешно сохранён на рабочем столе."),
             QString::fromUtf8("Привіт, як справи? Український текст."),
             QString::fromUtf8("10 µm ± 0.5 π ≈ 3.14"),
         }) {
        const auto res = MojibakeAnalyzer::analyze(clean);
        QVERIFY2(!res.likelyMojibake, qPrintable(clean + " -> " + res.candidates.first().text));
        QCOMPARE(res.candidates.first().text, clean);
    }
}
void TestMojibake::koi8rDetectionAndCyrillicGuards() {
    auto garbleKoi8rAsCp1251 = [](const QString& truth) -> QString {
        const auto bytes = EncodingConverter::encode(truth, Encoding::Koi8R);
        if (!bytes) return {};
        QStringDecoder dec("windows-1251", QStringConverter::Flag::Stateless);
        return dec(*bytes);
    };
    for (const auto& truth : {
             QString::fromUtf8("В выходные мы планируем прогуляться по парку и сфотографировать закат."),
             QString::fromUtf8("Перестроение индекса базы данных займет примерно двадцать минут."),
             QString::fromUtf8("Соберите чеки и авансовый отчет и передайте их в бухгалтерию."),
             QString::fromUtf8("Поезд задерживается из-за сбоя сигнализации, выходите заранее."),
         }) {
        const QString bad = garbleKoi8rAsCp1251(truth);
        QVERIFY2(!bad.isEmpty() && bad != truth, qPrintable(truth));
        const auto res = MojibakeAnalyzer::analyze(bad);
        QVERIFY2(res.likelyMojibake, qPrintable(truth + " | bad=" + bad));
        QCOMPARE(res.candidates.first().text, truth);
    }
    // Normal Russian ALL-CAPS titles, acronyms, abbreviations, short words, and Ukrainian must stay untouched.
    for (const auto& clean : {
             QString::fromUtf8("ВНИМАНИЕ! ВХОД ВОСПРЕЩЁН"),
             QString::fromUtf8("МГУ, СССР, ГОСТ 12345-78"),
             QString::fromUtf8("т.е. и т.д."),
             QString::fromUtf8("Да."),
             QString::fromUtf8("Нет"),
             QString::fromUtf8("Привіт, як справи? Їжак їсть яблуко."),
         }) {
        const auto res = MojibakeAnalyzer::analyze(clean);
        QVERIFY2(!res.likelyMojibake, qPrintable(clean + " -> " + res.candidates.first().text));
        QCOMPARE(res.candidates.first().text, clean);
    }
}
void TestMojibake::russianUtf8AsEastAsianCodecs() {
#ifdef Q_OS_WIN
    auto winDecode = [](const QByteArray& raw, const unsigned int cp) -> QString {
        if (raw.isEmpty()) return {};
        const int n = MultiByteToWideChar(cp, 0, raw.constData(), static_cast<int>(raw.size()), nullptr, 0);
        QString out(n, Qt::Uninitialized);
        MultiByteToWideChar(cp, 0, raw.constData(), static_cast<int>(raw.size()), reinterpret_cast<wchar_t*>(out.data()), n);
        return out;
    };
    const QStringList sentences{
        QString::fromUtf8("Вчера вечером я потерял зонт в метро."),
        QString::fromUtf8("Библиотека закрывается в восемь часов."),
    };
    struct Target { unsigned int cp; const char* codec; double minRatio; };
    const QList<Target> targets{
        {932u, "Shift_JIS", 0.70},
        {950u, "Big5", 0.60},
        {949u, "windows-949", 0.60},
        {936u, "GBK", 0.99},
    };
    auto charMatchRatio = [](const QString& a, const QString& b) {
        const int n = a.size(), m = b.size();
        QVector<int> prev(m + 1, 0), cur(m + 1, 0);
        for (int i = 1; i <= n; ++i) {
            for (int j = 1; j <= m; ++j)
                cur[j] = (a[i - 1] == b[j - 1]) ? prev[j - 1] + 1 : std::max(prev[j], cur[j - 1]);
            prev.swap(cur);
        }
        return n > 0 ? static_cast<double>(prev[m]) / n : 1.0;
    };
    for (const auto& t : targets) {
        for (const QString& truth : sentences) {
            const QByteArray raw = truth.toUtf8();
            const QString winBad = winDecode(raw, t.cp);
            const auto winRes = MojibakeAnalyzer::analyze(winBad);
            QVERIFY2(winRes.likelyMojibake, qPrintable(QString("win %1: %2").arg(t.codec, truth)));
            const double winRatio = charMatchRatio(truth, winRes.candidates.first().text);
            QVERIFY2(winRatio >= t.minRatio,
                qPrintable(QString("win %1 ratio %2 < %3 | got: %4").arg(t.codec).arg(winRatio).arg(t.minRatio).arg(winRes.candidates.first().text)));
            QStringDecoder dec(t.codec, QStringConverter::Flag::Stateless);
            QVERIFY(dec.isValid());
            const QString fffdBad = dec(raw);
            const auto fffdRes = MojibakeAnalyzer::analyze(fffdBad);
            QVERIFY2(fffdRes.likelyMojibake, qPrintable(QString("fffd %1: %2").arg(t.codec, truth)));
            const double fffdRatio = charMatchRatio(truth, fffdRes.candidates.first().text);
            QVERIFY2(fffdRatio >= t.minRatio,
                qPrintable(QString("fffd %1 ratio %2 < %3 | got: %4").arg(t.codec).arg(fffdRatio).arg(t.minRatio).arg(fffdRes.candidates.first().text)));
        }
    }
#endif
}
void TestMojibake::acronymsAndUnitsStayUnchanged() {
    for (const char* text : {"ФСБ, МВД, ВДНХ, ЦСКА", "СМС от ВТБ", "ГИБДД, МЧС, ФНС, ФСИН", "ЖКХ: ТСЖ и УК", "ГОСТ, ТУ, СНиП",
                             "СНиП и СанПиН", "ФСБ: ВСТРЕЧА ВЫСШИХ ЧИНОВ", "НАПРЯЖЕНИЕ 110 кВ", "Мощность 5 кВт, 10 кВт и 20 кВт",
                             "Расход 5 кВт·ч/м²", "При 20°С", "㎡ ㎏ ℃", "房间面积120㎡，层高3m", "体重65㎏", "每㎡售价三万元"}) {
        const auto clean = QString::fromUtf8(text);
        const auto result = MojibakeAnalyzer::analyze(clean);
        QVERIFY2(!result.likelyMojibake, qPrintable(clean + " -> " + result.candidates.first().text));
        QCOMPARE(result.candidates.first().text, clean);
    }
    // The same rules must still see KOI8-R read as Windows-1251.
    QStringDecoder decoder("windows-1251", QStringConverter::Flag::Stateless);
    for (const char* text : {"Он купил молоко и хлеб.", "Поезд опоздал на два часа.", "В саду цветут яблони и груши."}) {
        const auto truth = QString::fromUtf8(text);
        const QString damaged = decoder(*EncodingConverter::encode(truth, Encoding::Koi8R));
        QCOMPARE(MojibakeAnalyzer::analyze(damaged).candidates.first().text, truth);
    }
}
void TestMojibake::big5AsEucKrBeatsLatin1Salad() {
#ifdef Q_OS_WIN
    const QString truth = QString::fromUtf8("颳風下雨的時候，貓總躲在書架後面。");
    const auto raw = EncodingConverter::encode(truth, Encoding::Big5);
    QVERIFY(raw.has_value());
    const int n = MultiByteToWideChar(949u, 0, raw->constData(), static_cast<int>(raw->size()), nullptr, 0);
    QString bad(n, Qt::Uninitialized);
    MultiByteToWideChar(949u, 0, raw->constData(), static_cast<int>(raw->size()), reinterpret_cast<wchar_t*>(bad.data()), n);
    const auto res = MojibakeAnalyzer::analyze(bad);
    QVERIFY(res.likelyMojibake);
    QVERIFY2(!res.candidates.first().path.isEmpty() && res.candidates.first().path.last().decodeAs == Encoding::Big5,
        qPrintable("got: " + res.candidates.first().text));
    QVERIFY(res.candidates.first().text.contains(QString::fromUtf8("下雨的")));
    QVERIFY(res.candidates.first().text.contains(QString::fromUtf8("躲在")));
#endif
}
}  // namespace
QTEST_GUILESS_MAIN(TestMojibake)
#include "TestMojibake.moc"
