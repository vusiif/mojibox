#include <QTest>
#include <QFile>
#include <QElapsedTimer>
#include <QStringConverter>
#include "LossyGbkRecovery.h"
#include "LossyRepairSession.h"
#include "LossySourceMatch.h"
#include "MojibakeAnalyzer.h"
#include "ByteEncodingAnalyzer.h"
#include "text/ZhWordLm.h"
using namespace mojibake;
namespace {
QString readFixture(const QString& name) {
    QFile file(QStringLiteral(TEST_DATA_DIR "/") + name);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(file.readAll());
}
QByteArray gbk(const QString& text) {
    QStringEncoder encoder("GBK", QStringConverter::Flag::Stateless);
    return encoder(text);
}
// GBK text read as UTF-8 with replacement characters, the damage seen in real files.
QString damage(const QString& text) { return LossyGbkRecovery::lossyUtf8(gbk(text)); }
// Longest common subsequence over the longer length: a fair score when a
// recovery inserts or drops a character where the byte count is ambiguous.
double positional(const QString& a, const QString& b) {
    std::vector row(b.size() + 1, 0);
    for (qsizetype i = 1; i <= a.size(); ++i) {
        int diagonal = 0;
        for (qsizetype j = 1; j <= b.size(); ++j) {
            const int up = row[j];
            row[j] = a[i - 1] == b[j - 1] ? diagonal + 1 : std::max(row[j], row[j - 1]);
            diagonal = up;
        }
    }
    return static_cast<double>(row[b.size()]) / static_cast<double>(std::max<qsizetype>(1, std::max(a.size(), b.size())));
}
class TestLossyGbk : public QObject {
    Q_OBJECT
private slots:
    void decoderFollowsMaximalSubparts();
    void modelLoads();
    void charBigramModelLoadsAndRefinesPartials();
    void detectsPattern();
    void spacedAndLetteredChineseIsRebuilt();
    void recoversProse();
    void recoversEssay();
    void guideIsVerified();
    void guidedAcceptsRareAndSymbolCharacters();
    void glossaryIsByteProven();
    void repairUnitsCoverDamage();
    void fitsAndCandidates();
    void fillsOfAnotherLength();
    void marksDoubtfulLetters();
    void doubtfulMarksNotMissedOnResumeWrap();
    void repairSessionChecksEdits();
    void repairSessionSearchFits();
    void combinesAttemptsByVote();
    void votesIgnoreLocalGuesses();
    void votesAcrossLengths();
    void detectsReplacementConvention();
    void analyzerOffersCandidate();
    void fileAnalysis();
    void largeInput();
    void alignGuideRecoversLengthDrift();
    void alignGuideKeepsLinesWhenParagraphCountDiffers();
    void alignGuideConsolidatesGapsWithAffinePenalty();
    void guidedIsolatesParagraphsInMaximalSubpart();
    void alignGuideHandlesCrlfAndLargeFallback();
    void paragraphIndentsSurvive();
    void foundSourceFillsWhatFits();
    void foundSourceIsNotTrustedBlindly();
    void foundSourceFromWebCopy();
    void searchPhrasesAreCertain();
};
void TestLossyGbk::decoderFollowsMaximalSubparts() {
    // Unicode 6.0+ recommended practice: one U+FFFD per maximal subpart.
    QCOMPARE(LossyGbkRecovery::lossyUtf8(QByteArray::fromHex("e3ba41")), QString(QChar(0xfffd)) + "A");
    QCOMPARE(LossyGbkRecovery::lossyUtf8(QByteArray::fromHex("b6aa")), QString(2, QChar(0xfffd)));
    QCOMPARE(LossyGbkRecovery::lossyUtf8(QByteArray::fromHex("cfa2")), QString(QChar(0x03e2)));
    QCOMPARE(LossyGbkRecovery::lossyUtf8(QByteArray::fromHex("f1b9b220")), QString(QChar(0xfffd)) + " ");
    QCOMPARE(LossyGbkRecovery::lossyUtf8(QByteArray::fromHex("e080")), QString(2, QChar(0xfffd)));
    // Qt writes one U+FFFD per byte of a broken sequence instead.
    const auto bytes = gbk("信息丢失，你好！");
    QStringDecoder utf8(QStringConverter::Utf8, QStringConverter::Flag::Stateless);
    QCOMPARE(LossyGbkRecovery::lossyUtf8(bytes, Utf8Replacement::PerByte), QString(utf8(bytes)));
    QVERIFY(LossyGbkRecovery::lossyUtf8(bytes) != QString(utf8(bytes)));
}
void TestLossyGbk::modelLoads() { QVERIFY(LossyGbkRecovery::modelAvailable()); }
void TestLossyGbk::charBigramModelLoadsAndRefinesPartials() {
    const QByteArray char2 = toolbox::text::loadZhCharBigramBytes();
    QVERIFY(char2.size() > 28);
    QVERIFY(char2.startsWith("LTC2"));

    // Exact Viterbi + cross-word char 2-gram refinement recovers right-context
    // Partial words ("标准", "严格", "异常", "判断") that Beam=8 previously pruned,
    // while keeping both r.bytes and literal-□ r.text physically consistent with damaged.
    const QString s1 = QStringLiteral("这套评分标准非常严格，发现异常情况必须立即上报处理。");
    const QString s2 = QStringLiteral("经过反复对比分析，大家一致认为这个判断更加准确可靠。");
    for (const auto mode : {Utf8Replacement::PerByte, Utf8Replacement::MaximalSubpart}) {
        for (const QString& truth : {s1, s2}) {
            const QString damaged = LossyGbkRecovery::lossyUtf8(gbk(truth), mode);
            const auto r = LossyGbkRecovery::recover(damaged);
            QVERIFY(r.success);
            QCOMPARE(LossyGbkRecovery::lossyUtf8(r.bytes, r.replacement), damaged);
            if (mode == Utf8Replacement::PerByte) {
                QCOMPARE(r.text.size(), truth.size());
                QCOMPARE(LossyGbkRecovery::lossyUtf8(gbk(r.text), r.replacement), damaged);
            }
        }
    }
    const auto r1 = LossyGbkRecovery::recover(LossyGbkRecovery::lossyUtf8(gbk(s1), Utf8Replacement::PerByte));
    QVERIFY2(r1.text.contains(QStringLiteral("标准")), qPrintable(r1.text));
    QVERIFY2(r1.text.contains(QStringLiteral("严格")), qPrintable(r1.text));
    QVERIFY2(r1.text.contains(QStringLiteral("异常")), qPrintable(r1.text));
    const auto r2 = LossyGbkRecovery::recover(LossyGbkRecovery::lossyUtf8(gbk(s2), Utf8Replacement::PerByte));
    QVERIFY2(r2.text.contains(QStringLiteral("判断")), qPrintable(r2.text));
}
void TestLossyGbk::spacedAndLetteredChineseIsRebuilt() {
    // Spaces and single letters between damaged runs also occur in Chinese, not only in Korean and Big5.
    for (const char* text : {"张三 李四 王五 赵六 钱七 孙八", "雨停了 街灯亮了 你还没回来", "姓名 性别 年龄 电话 住址",
                             "日期 项目 金额 备注\n周一 午饭 二十 现金\n周二 打车 三十 微信", "红豆 绿豆 黄豆 黑豆 各半斤",
                             "买了A股和B股，又卖掉了C轮的份额。", "第一题选A，第二题选B，第三题选D。", "从A点走到B点，再从B点走到C点。",
                             "他穿着T恤去K歌，唱了一首P过的歌。"}) {
        const auto truth = QString::fromUtf8(text);
        for (const auto mode : {Utf8Replacement::MaximalSubpart, Utf8Replacement::PerByte}) {
            const auto damaged = LossyGbkRecovery::lossyUtf8(gbk(truth), mode);
            QVERIFY2(LossyGbkRecovery::applicable(damaged), text);
            const auto result = MojibakeAnalyzer::analyze(damaged);
            QVERIFY2(result.likelyMojibake && result.possibleLoss, text);
            // AI refinement starts from this reconstruction.
            QVERIFY2(result.candidates.first().lossy != nullptr, text);
        }
    }
}
void TestLossyGbk::detectsPattern() {
    QVERIFY(LossyGbkRecovery::applicable(damage(readFixture("lossy_gbk_prose.txt"))));
    QVERIFY(!LossyGbkRecovery::applicable("正常的中文文本。"));
    QVERIFY(!LossyGbkRecovery::applicable("请小组负责人在群内汇报，方便指导�师掌握情况�祝顺利"));
    QVERIFY(!LossyGbkRecovery::applicable("café naïve Straße"));
    QVERIFY(LossyGbkRecovery::applicable(damage(readFixture("lossy_gbk_essay.txt"))));
    // Big5, Shift-JIS, and EUC-KR read as UTF-8 must not be misclassified as GBK.
    auto encodeAs = [](const QString& text, const char* codec) -> QByteArray {
        QStringEncoder enc(codec, QStringConverter::Flag::Stateless);
        return enc(text);
    };
    const QString big5Damaged = LossyGbkRecovery::lossyUtf8(encodeAs(
        QString::fromUtf8("明天早上八點開會，記得帶上電腦。這份報告需要在週五之前提交給經理審核。"), "Big5"));
    const QString sjisDamaged = LossyGbkRecovery::lossyUtf8(encodeAs(
        QString::fromUtf8("明日の会議は午前十時から始まります。しばらくしてからもう一度お試しください。"), "Shift_JIS"));
    const QString euckrDamaged = LossyGbkRecovery::lossyUtf8(encodeAs(
        QString::fromUtf8("잠시 후에 다시 시도해 주세요. 내일 회의는 오전 열 시에 시작합니다."), "windows-949"));
    for (const QString& nonGbk : {big5Damaged, sjisDamaged, euckrDamaged}) {
        QVERIFY(!LossyGbkRecovery::applicable(nonGbk));
        const auto res = MojibakeAnalyzer::analyze(nonGbk);
        QVERIFY(res.possibleLoss);
        QVERIFY(!res.likelyMojibake);
        QVERIFY(!res.candidates.first().lossy);
    }
}
void TestLossyGbk::recoversProse() {
    const auto truth = readFixture("lossy_gbk_prose.txt");
    QVERIFY(!truth.isEmpty());
    const auto damaged = damage(truth);
    QElapsedTimer timer; timer.start();
    const auto r = LossyGbkRecovery::recover(damaged);
    qInfo("prose: %lld chars, %lld ms, exact %d partial %d unknown %d", truth.size(), timer.elapsed(), r.exact, r.partial, r.unknown);
    QVERIFY(r.success);
    QCOMPARE(r.evidence.size(), r.text.size());
    QVERIFY(qAbs(r.text.size() - truth.size()) * 50 <= truth.size());
    qInfo("similarity %.2f", positional(r.text, truth));
    QVERIFY(positional(r.text, truth) > 0.35);
    if (r.text.size() != truth.size()) return;
    int exactRight = 0, partialRight = 0;
    for (qsizetype i = 0; i < truth.size(); ++i) {
        const auto e = static_cast<CharEvidence>(r.evidence[i]);
        if (e == CharEvidence::Exact) exactRight += r.text[i] == truth[i];
        if (e == CharEvidence::Partial) partialRight += r.text[i] == truth[i];
        if (e == CharEvidence::Unknown) QCOMPARE(r.text[i], QChar(LossyGbkRecovery::UnknownMark));
    }
    qInfo("exact correct %d/%d, partial correct %d/%d", exactRight, r.exact, partialRight, r.partial);
    // Byte-backed characters are right; the model gets at least a third of half-known ones.
    QVERIFY(exactRight >= r.exact * 95 / 100);
    QVERIFY(partialRight * 3 >= r.partial);
    // Unknown characters contradict no surviving byte: the spans line up with the damage.
    QVERIFY(!r.spans.isEmpty());
    QCOMPARE(r.spans.last().damagedEnd, damaged.size());
    QCOMPARE(r.spans.last().textEnd, r.text.size());
}
// A formal essay damaged the way a .NET or Qt reader damages it (one U+FFFD per byte).
void TestLossyGbk::recoversEssay() {
    // Benchmark output for both fixtures and conventions; the assertions below use the essay.
    for (const auto convention : {Utf8Replacement::PerByte, Utf8Replacement::MaximalSubpart})
        for (const auto* name : {"lossy_gbk_essay.txt", "lossy_gbk_prose.txt"}) {
            const auto truth = readFixture(name);
            const auto r = LossyGbkRecovery::recover(LossyGbkRecovery::lossyUtf8(gbk(truth), convention));
            int partial = 0;
            if (r.text.size() == truth.size())
                for (qsizetype i = 0; i < truth.size(); ++i) partial += static_cast<CharEvidence>(r.evidence[i]) == CharEvidence::Partial && r.text[i] == truth[i];
            qInfo("%s %s: similarity %.3f, partial correct %d/%d", name, convention == Utf8Replacement::PerByte ? "per-byte" : "subpart",
                  positional(r.text, truth), partial, r.partial);
        }
    const auto truth = readFixture("lossy_gbk_essay.txt");
    QVERIFY(!truth.isEmpty());
    const auto damaged = LossyGbkRecovery::lossyUtf8(gbk(truth), Utf8Replacement::PerByte);
    const auto r = LossyGbkRecovery::recover(damaged);
    QVERIFY(r.success);
    QCOMPARE(r.replacement, Utf8Replacement::PerByte);
    QCOMPARE(r.text.size(), truth.size());
    QCOMPARE(LossyGbkRecovery::lossyUtf8(r.bytes, Utf8Replacement::PerByte), damaged);  // the bytes behind the text explain the damage
    int exactRight = 0, partialRight = 0, inTopFive = 0;
    QString ideal;  // what an AI that picks well from the listed alternatives would answer
    for (qsizetype i = 0; i < truth.size(); ++i) {
        const auto e = static_cast<CharEvidence>(r.evidence[i]);
        if (e == CharEvidence::Exact) exactRight += r.text[i] == truth[i];
        if (e != CharEvidence::Partial) { ideal += truth[i]; continue; }
        partialRight += r.text[i] == truth[i];
        const auto options = LossyGbkRecovery::alternatives(r, i, 5);
        QVERIFY(options.contains(r.text[i]));
        inTopFive += options.contains(truth[i]);
        ideal += options.contains(truth[i]) ? truth[i] : options[0];
    }
    qInfo("essay: exact %d/%d, partial %d/%d, original among five alternatives %d/%d, unknown %d", exactRight, r.exact,
          partialRight, r.partial, inTopFive, r.partial, r.unknown);
    QCOMPARE(exactRight, r.exact);
    QVERIFY(partialRight * 2 >= r.partial);
    QVERIFY(inTopFive * 4 >= r.partial * 3);
    // The verified guide keeps every surviving byte and takes what the guide got right.
    const auto refined = LossyGbkRecovery::guided(damaged, ideal, Utf8Replacement::PerByte);
    QVERIFY(refined.success);
    QCOMPARE(LossyGbkRecovery::lossyUtf8(refined.bytes, Utf8Replacement::PerByte), damaged);
    qInfo("refined with an ideal guide: similarity %.3f, rejected %d", positional(refined.text, truth), refined.guideRejected);
    QVERIFY(positional(refined.text, truth) > 0.9);
    // Maximal-subpart damage (how 笔记_3.md was made): one U+FFFD hides one to three bytes, so the
    // number of lost characters is itself a guess, and a guide must be able to correct it.
    const auto subpartDamage = damage(truth);
    const auto subpart = LossyGbkRecovery::recover(subpartDamage);
    QCOMPARE(subpart.replacement, Utf8Replacement::MaximalSubpart);
    const auto subpartRefined = LossyGbkRecovery::guided(subpartDamage, truth, Utf8Replacement::MaximalSubpart);
    qInfo("subpart: local similarity %.3f, %lld vs %lld characters; with the original as guide %.3f, rejected %d",
          positional(subpart.text, truth), subpart.text.size(), truth.size(), positional(subpartRefined.text, truth), subpartRefined.guideRejected);
    QCOMPARE(LossyGbkRecovery::lossyUtf8(subpartRefined.bytes), subpartDamage);
    QVERIFY(positional(subpartRefined.text, truth) > 0.9);
}
void TestLossyGbk::guideIsVerified() {
    const QString truth = "警察到达现场的时候，房间里的灯还开着。死者倒在书桌旁边，手里握着一支钢笔。";
    const auto damaged = damage(truth);
    // A correct guide is accepted in full, and the result reproduces the damage.
    const auto right = LossyGbkRecovery::guided(damaged, truth, Utf8Replacement::MaximalSubpart);
    QVERIFY(right.success);
    QCOMPARE(right.text, truth);
    QCOMPARE(right.guideRejected, 0);
    QVERIFY(right.guided > 0);
    QVERIFY(LossyGbkRecovery::consistent(right.text, damaged));
    // A guide that contradicts surviving bytes cannot override them.
    QString wrong = truth; wrong.replace("钢笔", "铅笔").replace("房间", "屋子");
    const auto checked = LossyGbkRecovery::guided(damaged, wrong, Utf8Replacement::MaximalSubpart);
    QVERIFY(checked.success);
    QVERIFY(checked.guideRejected > 0);
    QCOMPARE(checked.text.size(), truth.size());
    for (qsizetype i = 0; i < checked.text.size(); ++i)
        if (static_cast<CharEvidence>(checked.evidence[i]) == CharEvidence::Exact) QCOMPARE(checked.text[i], truth[i]);
    QVERIFY(!checked.text.contains("铅笔"));
    // Markup copied back by the model: a group counts as its first option, □ holds its place.
    QString echoed = truth;
    echoed.replace("钢笔", "〔钢|铅〕笔").replace("房间", "□间");
    const auto copied = LossyGbkRecovery::guided(damaged, echoed, Utf8Replacement::MaximalSubpart);
    QVERIFY(copied.success);
    QCOMPARE(copied.text.size(), truth.size());
    QVERIFY(copied.text.contains("钢笔"));
    QCOMPARE(copied.guideRejected, 0);
    const auto room = truth.indexOf("房");
    QVERIFY(static_cast<CharEvidence>(copied.evidence[room]) != CharEvidence::Guided);
    QVERIFY(positional(checked.text, truth) > positional(LossyGbkRecovery::recover(damaged).text, truth));
}
void TestLossyGbk::guidedAcceptsRareAndSymbolCharacters() {
    // Regression: guided() used to refuse valid characters from a correct guide when
    // (1) an unmatched lost character formed a fake dictionary word (e.g. 不知, 具有, 人力资源部),
    // (2) rare Han or unlisted symbols (「」─→·) lost to unmatched punctuation, or
    // (3) a 2- or 3-byte pending UTF-8 prefix before ASCII missed the token at at + pending.length.
    const auto checkExact = [](const QString& truth) {
        const auto damaged = LossyGbkRecovery::lossyUtf8(gbk(truth), Utf8Replacement::PerByte);
        const auto r = LossyGbkRecovery::guided(damaged, truth, Utf8Replacement::PerByte);
        QVERIFY2(r.success, qPrintable(truth));
        QCOMPARE(r.text, truth);
        QCOMPARE(r.unknown, 0);
        QCOMPARE(r.guideRejected, 0);
        QVERIFY(LossyGbkRecovery::consistent(r.text, damaged, Utf8Replacement::PerByte));
    };
    checkExact(readFixture("lossy_gbk_prose.txt").left(600));
    for (const QString& sample : {
             QStringLiteral("许知意和赵明轩坐在靠窗的课桌旁，把周测卷拿出来。"),
             QStringLiteral("具身智能与人力资源和社会保障部门的跨省通办事项。"),
             QStringLiteral("把「获客 → 成交」和─·写进表里。"),
             QStringLiteral("宝小程序） | 政\n全可能扩大。\n混在了一起。\n以放在最后。\n"),
         }) {
        checkExact(sample);
    }
    // Ideographic space U+3000 inside a line stays ignored on purpose.
    const QString withMidSpace = QStringLiteral("工作论文\u3000承明历");
    const auto spacedDamaged = LossyGbkRecovery::lossyUtf8(gbk(withMidSpace), Utf8Replacement::PerByte);
    const auto spacedRes = LossyGbkRecovery::guided(spacedDamaged, withMidSpace, Utf8Replacement::PerByte);
    QVERIFY(spacedRes.success);
    QVERIFY(!spacedRes.text.contains(QChar(0x3000)));
}
void TestLossyGbk::glossaryIsByteProven() {
    const auto truth = readFixture("lossy_gbk_essay.txt");
    const auto r = LossyGbkRecovery::recover(damage(truth));
    QVERIFY(r.success);
    const auto terms = LossyGbkRecovery::glossary(r, 400);
    qInfo().noquote() << "essay glossary:" << terms.join(u'、');
    QVERIFY(!terms.isEmpty());
    qsizetype length = 0;
    for (const auto& term : terms) {
        QVERIFY2(truth.contains(term), qPrintable(term));  // only surviving bytes go in
        QVERIFY(term.size() >= 2);
        length += term.size();
    }
    QVERIFY(length <= 400);
    QCOMPARE(QSet<QString>(terms.begin(), terms.end()).size(), terms.size());
    QVERIFY(LossyGbkRecovery::glossary(r, 0).isEmpty());
    // Nothing recurs in a single sentence.
    QVERIFY(LossyGbkRecovery::glossary(LossyGbkRecovery::recover(damage("今天天气很好，我们去公园散步吧。")), 400).isEmpty());
}
void TestLossyGbk::repairUnitsCoverDamage() {
    const auto truth = readFixture("lossy_gbk_essay.txt");
    const auto damaged = LossyGbkRecovery::lossyUtf8(gbk(truth), Utf8Replacement::PerByte);
    const auto r = LossyGbkRecovery::recover(damaged);
    QCOMPARE(r.text.size(), truth.size());  // per-byte damage keeps the character count
    const qsizetype begin = 0, end = std::min<qsizetype>(r.text.size(), 900);
    const auto units = LossyGbkRecovery::repairUnits(r, begin, end, 8);
    QVERIFY(!units.isEmpty());
    // Every damaged character is in exactly one unit, every certain one in none.
    QByteArray covered(end - begin, 0);
    for (const auto& u : units) {
        QVERIFY(u.textBegin >= begin && u.textEnd <= end && u.textEnd > u.textBegin && u.textEnd - u.textBegin <= 8);
        QCOMPARE(u.minLength, static_cast<int>(u.textEnd - u.textBegin));  // exact count: no slack
        QCOMPARE(u.maxLength, u.minLength);
        for (auto i = u.textBegin; i < u.textEnd; ++i) ++covered[i - begin];
    }
    for (qsizetype i = begin; i < end; ++i)
        QCOMPARE(covered[i - begin], static_cast<char>(static_cast<CharEvidence>(r.evidence[i]) == CharEvidence::Exact ? 0 : 1));
    const auto draft = LossyGbkRecovery::unitMarkup(r, begin, end, units, 5);
    QCOMPARE(draft.count(QChar(0x27e6)), units.size());
    QVERIFY(draft.startsWith(units.first().textBegin == 0 ? QStringLiteral("⟦1:") : r.text.left(1)));
    // Right answers spliced in give the original; guided() accepts them in full.
    QHash<int, QString> fills;
    for (qsizetype k = 0; k < units.size(); ++k) fills.insert(static_cast<int>(k + 1), truth.mid(units[k].textBegin, units[k].textEnd - units[k].textBegin));
    int rejected = 0;
    const auto guide = LossyGbkRecovery::unitGuide(r, begin, end, units, fills, &rejected);
    QCOMPARE(guide, truth.mid(begin, end - begin));
    QCOMPARE(rejected, 0);
    // A fill of the wrong length is not used: its span keeps the local markup.
    fills[1] += u'多';
    const auto shorter = LossyGbkRecovery::unitGuide(r, begin, end, units, fills, &rejected);
    QCOMPARE(rejected, 1);
    QVERIFY(shorter.startsWith(LossyGbkRecovery::markup(r, begin, units.first().textEnd)));
    // Maximal-subpart damage hides the count: lost characters get a range.
    const auto subpart = LossyGbkRecovery::recover(damage(truth));
    const auto ranged = LossyGbkRecovery::repairUnits(subpart, 0, std::min<qsizetype>(subpart.text.size(), 900), 8);
    QVERIFY(std::ranges::any_of(ranged, [](const RepairUnit& u) { return u.maxLength > u.minLength; }));
    QVERIFY(std::ranges::all_of(ranged, [](const RepairUnit& u) { return u.minLength >= 1; }));
}
void TestLossyGbk::fitsAndCandidates() {
    const QString truth = QStringLiteral("警察到达现场的时候，房间里的灯还开着。死者倒在书桌旁边，手里握着一支钢笔。");
    const QString damaged = LossyGbkRecovery::lossyUtf8(gbk(truth), Utf8Replacement::PerByte);
    const auto r = LossyGbkRecovery::recover(damaged);
    QVERIFY(r.success);
    QCOMPARE(r.text.size(), truth.size());
    const auto units = LossyGbkRecovery::repairUnits(r, 0, r.text.size(), 4);
    QVERIFY(!units.isEmpty());

    const auto& unit = units.first();
    const QString truthSpan = truth.mid(unit.textBegin, unit.textEnd - unit.textBegin);
    QVERIFY(LossyGbkRecovery::fits(r, unit.textBegin, unit.textEnd, truthSpan));
    QVERIFY(!LossyGbkRecovery::fits(r, unit.textBegin, unit.textEnd, truthSpan + u'多'));
    QVERIFY(!LossyGbkRecovery::fits(r, unit.textBegin, unit.textEnd, QString(unit.textEnd - unit.textBegin, u'A')));

    const qsizetype exactIdx = r.evidence.indexOf(static_cast<char>(CharEvidence::Exact));
    QVERIFY(exactIdx >= 0);
    QVERIFY(!LossyGbkRecovery::fits(r, exactIdx, exactIdx + 1, truth.mid(exactIdx, 1)));

    // Wanted characters lead where they fit, and a replacement keeps text, bytes and marks in step.
    const auto wanted = LossyGbkRecovery::candidates(r, unit.textBegin, unit.textEnd, 1, 128, {truthSpan});
    QVERIFY(!wanted.isEmpty()); QCOMPARE(wanted.first().text, truthSpan);
    auto replaced = r;
    QVERIFY(LossyGbkRecovery::replaceRun(replaced, unit.textBegin, truthSpan, 'G'));
    QCOMPARE(LossyGbkRecovery::lossyUtf8(replaced.bytes, replaced.replacement), r.source);
    QCOMPARE(replaced.text.mid(unit.textBegin, truthSpan.size()), truthSpan);
    QCOMPARE(replaced.evidence.mid(unit.textBegin, truthSpan.size()), QByteArray(truthSpan.size(), 'G'));
    QVERIFY(!LossyGbkRecovery::replaceRun(replaced, exactIdx, truth.mid(exactIdx, 1), 'G'));
    const auto cands = LossyGbkRecovery::candidates(r, unit.textBegin, unit.textEnd, 8);
    QVERIFY(!cands.isEmpty());
    QVERIFY(cands.size() <= 8);
    for (qsizetype i = 0; i < cands.size(); ++i) {
        QCOMPARE(cands[i].text.size(), unit.textEnd - unit.textBegin);
        QVERIFY(LossyGbkRecovery::fits(r, unit.textBegin, unit.textEnd, cands[i].text));
        if (i > 0) QVERIFY(cands[i - 1].score >= cands[i].score);
    }
    QVERIFY(LossyGbkRecovery::candidates(r, unit.textBegin, unit.textEnd, 0).isEmpty());
    QVERIFY(LossyGbkRecovery::candidates(r, unit.textBegin, unit.textEnd, 5, 0).isEmpty());
}
void TestLossyGbk::repairSessionChecksEdits() {
    const QString truth = QStringLiteral("警察到达现场的时候，房间里的灯还开着。\n\n死者倒在书桌旁边，手里握着一支钢笔。桌上还有一支钢笔。");
    for (const auto convention : {Utf8Replacement::PerByte, Utf8Replacement::MaximalSubpart}) {
        const auto r = LossyGbkRecovery::recover(LossyGbkRecovery::lossyUtf8(gbk(truth), convention));
        QCOMPARE(r.text.size(), truth.size());
        LossyRepairSession session(r);
        QVERIFY(session.valid());
        QCOMPARE(session.paragraphs(), 2);  // empty lines are not numbered
        QCOMPARE(session.text(), r.text);
        const QStringList lines{truth.section(u'\n', 0, 0), truth.section(u'\n', 2, 2)};
        const auto blanks = session.remainingPartial() + session.remainingLost();
        QVERIFY(blanks > 0);
        // Rejected as a whole: another length, a certain character, an unknown or repeated quote, a missing paragraph.
        const QString first = session.display(1);
        const auto exact = r.evidence.indexOf(static_cast<char>(CharEvidence::Exact));
        QVERIFY(exact >= 0 && exact < first.size());
        QString altered = lines[0]; altered[exact] = altered[exact] == u'的' ? u'是' : u'的';
        for (const auto& [paragraph, from, to] : {std::tuple{1, first, lines[0] + u'多'}, {1, first, altered}, {1, QStringLiteral("没有这句"), QStringLiteral("没有这句")}, {3, first, lines[0]}}) {
            const auto edit = session.edit(paragraph, from, to);
            QVERIFY(!edit.ok); QCOMPARE(edit.accepted, 0); QVERIFY(edit.message.startsWith("Error"));
        }
        QCOMPARE(session.display(1), first);
        // One wrong character does not spoil the others, and the damage stays reproduced.
        const auto partial = r.evidence.indexOf(static_cast<char>(CharEvidence::Partial));
        QVERIFY(partial >= 0 && partial < first.size());
        const QString allowed = LossyGbkRecovery::alternatives(r, partial, 1000);
        QString wrong = lines[0];
        for (const QChar c : QStringLiteral("一人大中国我在有这上")) if (!allowed.contains(c)) { wrong[partial] = c; break; }
        const auto mixed = session.edit(1, first, wrong);
        QVERIFY(mixed.ok); QVERIFY(mixed.rejected >= 1); QVERIFY(mixed.accepted >= 1);
        QVERIFY(mixed.message.contains("Possible:")); QVERIFY(session.consistent());
        // The truth always fits, also over earlier fills.
        for (int n = 1; n <= 2; ++n) {
            const auto edit = session.edit(n, session.display(n), lines[n - 1]);
            QVERIFY2(edit.ok && edit.rejected == 0, qPrintable(edit.message));
            QCOMPARE(session.display(n), lines[n - 1]);
        }
        QCOMPARE(session.text(), truth);
        QCOMPARE(session.remainingPartial() + session.remainingLost(), 0);
        QVERIFY(session.consistent());
        const auto repeated = session.edit(2, QStringLiteral("一支钢笔"), QStringLiteral("一支铅笔"));
        QVERIFY(!repeated.ok); QVERIFY(repeated.message.contains("more than once"));
        // A mark takes a fill back.
        const auto cleared = r.evidence.indexOf(static_cast<char>(CharEvidence::Unknown));
        QVERIFY(cleared >= 0);
        const int n = cleared < lines[0].size() ? 1 : 2;
        QString blanked = session.display(n); blanked[cleared - (n == 1 ? 0 : lines[0].size() + 2)] = QChar(LossyRepairSession::LostMark);
        QVERIFY(session.edit(n, session.display(n), blanked).ok);
        QCOMPARE(session.remainingLost(), 1); QVERIFY(session.consistent());
    }
    QVERIFY(!LossyRepairSession(LossyRecovery{}).valid());
}
void TestLossyGbk::repairSessionSearchFits() {
    const QString truth = readFixture("lossy_gbk_prose.txt").left(400);
    const auto r = LossyGbkRecovery::recover(damage(truth));
    LossyRepairSession session(r);
    QVERIFY(session.valid());
    int words = 0;
    for (int n = 1; n <= session.paragraphs(); ++n) {
        const QString line = session.display(n);
        for (qsizetype at = 0; at + 6 <= line.size() && words < 200; at += 6) {
            const QString quote = line.mid(at, 6);
            if (line.count(quote) != 1) continue;
            for (const auto& row : session.search(n, quote).split(u'\n')) {
                if (!row.startsWith("words for \"")) continue;
                const QString shown = row.section(u'"', 1, 1);
                const auto from = shown.indexOf(u'['), length = shown.indexOf(u']') - from - 1;
                for (const auto& word : row.section(QStringLiteral(": "), 1).split(u' ')) {
                    QCOMPARE(word.size(), length);
                    LossyRepairSession trial(r);
                    const auto edit = trial.edit(n, quote, QString(quote).replace(from, length, word));
                    QVERIFY2(edit.ok && edit.rejected == 0 && edit.accepted > 0, qPrintable(row + u'\n' + edit.message));
                    ++words;
                }
            }
        }
    }
    QVERIFY2(words >= 50, qPrintable(QString::number(words)));
    QVERIFY(session.search(1, QStringLiteral("没有这句")).startsWith("Error"));
}
void TestLossyGbk::combinesAttemptsByVote() {
    const QString truth = QStringLiteral("警察到达现场的时候，房间里的灯还开着。\n死者倒在书桌旁边，手里握着一支钢笔。");
    for (const auto convention : {Utf8Replacement::PerByte, Utf8Replacement::MaximalSubpart}) {
        const QString damaged = LossyGbkRecovery::lossyUtf8(gbk(truth), convention);
        const auto local = LossyGbkRecovery::recover(damaged);
        QCOMPARE(local.text.size(), truth.size());
        // Three attempts, each wrong in other places: a third of the lost characters are left out.
        std::vector<LossyRecovery> attempts;
        for (int n = 0; n < 3; ++n) {
            LossyRepairSession session(local);
            QString text = truth;
            for (qsizetype i = 0, lost = 0; i < text.size(); ++i)
                if (static_cast<CharEvidence>(local.evidence[i]) == CharEvidence::Unknown && lost++ % 3 == n) text[i] = QChar(LossyGbkRecovery::UnknownMark);
            session.adopt(text);
            QVERIFY(session.text() != truth);
            attempts.push_back(session.recovery());
        }
        const auto voted = combineAttempts(attempts);
        QCOMPARE(voted.text, truth);
        QCOMPARE(LossyGbkRecovery::lossyUtf8(voted.bytes, convention), damaged);
        QCOMPARE(voted.unknown, 0); QCOMPARE(voted.guided, local.unknown); QCOMPARE(voted.exact, local.exact);
        // Two of three voted for every lost character here: a majority, not nearly all.
        QCOMPARE(voted.evidence.count(static_cast<char>(CharEvidence::Majority)), local.unknown);
        LossyRepairSession full(local);
        full.adopt(truth);
        const auto unanimous = combineAttempts({full.recovery(), full.recovery(), full.recovery()});
        QCOMPARE(unanimous.text, truth);
        QCOMPARE(unanimous.evidence.count(static_cast<char>(CharEvidence::Agreed)), local.unknown);
        QCOMPARE(unanimous.guided, local.unknown);
        // A combined recovery votes again like any other: its marks do not carry over.
        QCOMPARE(combineAttempts({unanimous, unanimous}).evidence.count(static_cast<char>(CharEvidence::Agreed)), 0);
        // One vote is enough beside a surviving byte, not where everything was lost.
        LossyRepairSession alone(local), quiet(local);
        alone.adopt(truth);
        quiet.adopt(QString(truth.size(), QChar(LossyGbkRecovery::UnknownMark)));
        // With more replies more must agree, and the mark says how many did.
        const auto split = [&](const int replies, const int votes) {
            QString silent = truth;  // right beside a surviving byte, without a guess where all was lost
            for (qsizetype i = 0; i < silent.size(); ++i) if (static_cast<CharEvidence>(local.evidence[i]) == CharEvidence::Unknown) silent[i] = QChar(LossyGbkRecovery::UnknownMark);
            LossyRepairSession abstains(local);
            abstains.adopt(silent);
            std::vector<LossyRecovery> all(replies, abstains.recovery());
            for (int i = 0; i < votes; ++i) all[i] = alone.recovery();
            return combineAttempts(all).evidence;
        };
        for (const auto& [replies, votes, mark] : {std::tuple(5, 1, CharEvidence::Unknown), {5, 2, CharEvidence::Minority}, {5, 3, CharEvidence::Majority}, {5, 4, CharEvidence::Agreed},
                 {10, 2, CharEvidence::Unknown}, {10, 3, CharEvidence::Minority}, {10, 5, CharEvidence::Majority}, {10, 7, CharEvidence::Majority}, {10, 8, CharEvidence::Agreed}})
            QCOMPARE(split(replies, votes).count(static_cast<char>(mark)), local.unknown);
        for (const auto& lone : {combineAttempts({alone.recovery(), quiet.recovery(), quiet.recovery()}), combineAttempts({quiet.recovery(), alone.recovery()})}) {
            QCOMPARE(lone.unknown, local.unknown); QCOMPARE(lone.guided, 0);
            QCOMPARE(LossyGbkRecovery::lossyUtf8(lone.bytes, convention), damaged);
            for (qsizetype i = 0; i < truth.size(); ++i)
                if (static_cast<CharEvidence>(local.evidence[i]) == CharEvidence::Unknown) QCOMPARE(lone.text[i], QChar(LossyGbkRecovery::UnknownMark));
        }
        // Two against one decides; alone or misaligned, the first stands.
        const auto at = local.evidence.indexOf(static_cast<char>(CharEvidence::Partial));
        QVERIFY(at >= 0);
        auto odd = voted; odd.text[at] = u'一';
        QCOMPARE(combineAttempts({odd, voted, voted}).text, truth);
        QCOMPARE(combineAttempts({voted}).text, truth);
        auto shorter = voted; shorter.text.chop(1); shorter.evidence.chop(1);
        QCOMPARE(combineAttempts({voted, shorter}).text, truth);
        QCOMPARE(combineAttempts({shorter, voted, odd, voted}).text, truth);  // the odd one out comes first
        QVERIFY(shorter.text != truth);
        // A majority for a character that contradicts the damage is not taken.
        const auto contradicting = combineAttempts({voted, odd, odd});
        QCOMPARE(LossyGbkRecovery::lossyUtf8(contradicting.bytes, convention), damaged);
    }
}
void TestLossyGbk::votesIgnoreLocalGuesses() {
    const QString truth = readFixture("lossy_gbk_prose.txt").left(600);
    const QString damaged = LossyGbkRecovery::lossyUtf8(gbk(truth), Utf8Replacement::PerByte);
    const auto local = LossyGbkRecovery::recover(damaged);
    QCOMPARE(local.text.size(), truth.size());
    QVERIFY(local.guessed.isEmpty());
    QString nothing = truth;
    for (qsizetype i = 0; i < nothing.size(); ++i) if (static_cast<CharEvidence>(local.evidence[i]) != CharEvidence::Exact) nothing[i] = QChar(LossyGbkRecovery::UnknownMark);
    const auto right = LossyGbkRecovery::guided(damaged, truth, local.replacement), silent = LossyGbkRecovery::guided(damaged, nothing, local.replacement);
    QCOMPARE(right.guessed.size(), truth.size()); QCOMPARE(right.guessed.count(1), 0);
    QCOMPARE(silent.guessed.size(), truth.size()); QCOMPARE(silent.guessed.count(1), silent.partial);
    // One reply that knows the characters beside a surviving byte beats three that do not.
    const auto wrong = [&](const LossyRecovery& r) {
        int n = 0;
        for (qsizetype i = 0; i < truth.size(); ++i) n += static_cast<CharEvidence>(local.evidence[i]) == CharEvidence::Partial && r.text[i] != truth[i];
        return n;
    };
    QCOMPARE(wrong(right), 0); QVERIFY(wrong(silent) > 0);
    for (const auto& all : {std::vector{right, silent, silent, silent}, std::vector{silent, silent, right, silent}}) {
        const auto voted = combineAttempts(all);
        QCOMPARE(wrong(voted), 0); QVERIFY(voted.guessed.isEmpty());
        QCOMPARE(LossyGbkRecovery::lossyUtf8(voted.bytes, local.replacement), damaged);
    }
    // Where no reply knows better, the guess stays.
    QCOMPARE(combineAttempts({silent, silent}).text, silent.text);
    // Replies kept by an older version do not tell: they vote as before.
    auto old = silent; old.guessed.clear();
    QCOMPARE(wrong(combineAttempts({right, old, old, old})), wrong(silent));
}
void TestLossyGbk::votesAcrossLengths() {
    // One U+FFFD can hide one to three bytes, so replays of different replies differ in length.
    const QString truth = readFixture("lossy_gbk_prose.txt").left(600);
    const QString damaged = damage(truth);
    const auto local = LossyGbkRecovery::recover(damaged);
    std::vector<LossyRecovery> attempts;
    for (int n = 0; n < 3; ++n) {
        QString reply = truth;
        for (qsizetype i = n; i < reply.size(); i += 3) if (reply[i].unicode() >= 0x80) reply[i] = u'的';
        attempts.push_back(LossyGbkRecovery::guided(damaged, LossyGbkRecovery::alignGuide(local, 0, local.text.size(), reply), local.replacement));
        QVERIFY(attempts.back().success);
    }
    QVERIFY(attempts[0].text.size() != attempts[1].text.size() || attempts[1].text.size() != attempts[2].text.size());
    const auto voted = combineAttempts(attempts);
    QCOMPARE(LossyGbkRecovery::lossyUtf8(voted.bytes, voted.replacement), damaged);
    double best = 0;
    for (const auto& a : attempts) best = std::max(best, positional(a.text, truth));
    const double score = positional(voted.text, truth);
    QVERIFY2(score > best + 0.03, qPrintable(QStringLiteral("vote %1, best attempt %2").arg(score).arg(best)));
}
void TestLossyGbk::detectsReplacementConvention() {
    const auto truth = readFixture("lossy_gbk_prose.txt").left(300);
    QStringDecoder utf8(QStringConverter::Utf8, QStringConverter::Flag::Stateless);
    const QString qtDamage = utf8(gbk(truth));
    const auto r = LossyGbkRecovery::recover(qtDamage);
    QVERIFY(r.success);
    QCOMPARE(r.replacement, Utf8Replacement::PerByte);
    QCOMPARE(r.text.size(), truth.size());
    QCOMPARE(LossyGbkRecovery::recover(damage(truth)).replacement, Utf8Replacement::MaximalSubpart);
    // Long multi-job PerByte text must never be misclassified as MaximalSubpart by wild-avoidance inflation.
    const auto longTruth = readFixture("lossy_gbk_essay.txt") + u'\n' + readFixture("lossy_gbk_prose.txt");
    const auto longPerByte = LossyGbkRecovery::recover(LossyGbkRecovery::lossyUtf8(gbk(longTruth), Utf8Replacement::PerByte));
    QVERIFY(longPerByte.success);
    QCOMPARE(longPerByte.replacement, Utf8Replacement::PerByte);
    QCOMPARE(longPerByte.text.size(), longTruth.size());
    const auto longSubpart = LossyGbkRecovery::recover(damage(longTruth));
    QVERIFY(longSubpart.success);
    QCOMPARE(longSubpart.replacement, Utf8Replacement::MaximalSubpart);

    // Regression: a PerByte text with many distinct even-parity damaged spans and GBK
    // characters whose trail byte is ASCII (e.g. 長 = 0xE9 0x4C 'L') must not be
    // misclassified as MaximalSubpart by turning the trail byte into an ASCII letter.
    QString asciiTrailTruth;
    for (int k = 0; k < 6; ++k)
        asciiTrailTruth += QStringLiteral("第%1组，过期了加碳長微信，备注加群。\n").arg(k + 1);
    const auto essayLines = readFixture("lossy_gbk_essay.txt").split(u'。', Qt::SkipEmptyParts);
    for (qsizetype i = 0; i < essayLines.size(); ++i) {
        asciiTrailTruth += essayLines[i] + u'。';
        if (i % 2 == 0) asciiTrailTruth += QStringLiteral("\n");
    }
    const auto asciiTrailDamaged = LossyGbkRecovery::lossyUtf8(gbk(asciiTrailTruth), Utf8Replacement::PerByte);
    const auto asciiTrailRec = LossyGbkRecovery::recover(asciiTrailDamaged);
    QVERIFY(asciiTrailRec.success);
    QCOMPARE(asciiTrailRec.replacement, Utf8Replacement::PerByte);
    QCOMPARE(asciiTrailRec.text.size(), asciiTrailTruth.size());
    const auto asciiTrailGuided = LossyGbkRecovery::guided(asciiTrailDamaged, asciiTrailTruth, asciiTrailRec.replacement);
    QVERIFY(asciiTrailGuided.success);
    QCOMPARE(asciiTrailGuided.text, asciiTrailTruth);
    QCOMPARE(asciiTrailGuided.unknown, 0);
    QCOMPARE(asciiTrailGuided.guideRejected, 0);
}
void TestLossyGbk::analyzerOffersCandidate() {
    const auto truth = readFixture("lossy_gbk_prose.txt").left(200);
    const auto result = MojibakeAnalyzer::analyze(damage(truth));
    QVERIFY(result.likelyMojibake);
    QVERIFY(result.possibleLoss);
    const auto& top = result.candidates.first();
    QVERIFY(!top.path.isEmpty() && top.path.last().lossy);
    QCOMPARE(top.evidence.size(), top.text.size());
    QVERIFY(!top.reversible);
    QVERIFY(positional(top.text, truth) > 0.35);
}
void TestLossyGbk::fileAnalysis() {
    const auto truth = readFixture("lossy_gbk_prose.txt");
    const auto bytes = damage(truth).toUtf8();
    const auto result = ByteEncodingAnalyzer::analyze(bytes);
    QVERIFY(!result.candidates.isEmpty());
    const auto& top = result.candidates.first();
    for (const auto& c : result.candidates) qInfo("%s score %.1f path %lld lossy %d %s", qPrintable(EncodingConverter::name(c.encoding)), c.score, c.repairPath.size(), !c.repairPath.isEmpty() && c.repairPath.last().lossy, qPrintable(c.text.left(40) + " / " + (c.repairPath.isEmpty() ? QString() : EncodingConverter::name(c.repairPath[0].encodeAs) + ">" + EncodingConverter::name(c.repairPath[0].decodeAs) + (c.repairPath.size() > 1 ? ", " + EncodingConverter::name(c.repairPath[1].encodeAs) + ">" + EncodingConverter::name(c.repairPath[1].decodeAs) + QString(c.repairPath[1].partial ? " partial" : "") : QString()))));
    QVERIFY(!top.repairPath.isEmpty() && top.repairPath.last().lossy);
    QCOMPARE(top.evidence.size(), top.text.size());
}
void TestLossyGbk::largeInput() {
    auto truth = readFixture("lossy_gbk_prose.txt");
    QString big;
    while (big.size() < 60000) big += truth;
    const auto damaged = damage(big);
    QElapsedTimer timer; timer.start();
    const auto r = LossyGbkRecovery::recover(damaged);
    qInfo("large: %lld chars in %lld ms", big.size(), timer.elapsed());
    QVERIFY(r.success);
    auto cancel = std::make_shared<std::atomic_bool>(true);
    QVERIFY(LossyGbkRecovery::recover(damaged, cancel).cancelled);
    // Optional manual benchmark on a real damaged file.
    if (const auto path = qEnvironmentVariable("LOSSY_GBK_SAMPLE"); !path.isEmpty()) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto text = QString::fromUtf8(file.readAll());
        timer.restart();
        const auto sample = LossyGbkRecovery::recover(text);
        qInfo("sample: %lld chars in %lld ms, exact %d partial %d unknown %d, applicable %d", text.size(), timer.elapsed(),
              sample.exact, sample.partial, sample.unknown, LossyGbkRecovery::applicable(text));
        QVERIFY(sample.success);
        if (const auto markup = qEnvironmentVariable("LOSSY_GBK_MARKUP"); !markup.isEmpty()) {
            QFile out(markup);  // the draft the AI receives for the first chunk
            QVERIFY(out.open(QIODevice::WriteOnly));
            out.write(LossyGbkRecovery::markup(sample, 0, std::min<qsizetype>(sample.text.size(), 900), 5).toUtf8());
        }
        timer.restart();
        const auto analyzed = ByteEncodingAnalyzer::load(path);
        qInfo("file analysis: %lld ms, %lld candidates, top lossy %d", timer.elapsed(), analyzed.candidates.size(),
              !analyzed.candidates.isEmpty() && !analyzed.candidates.first().repairPath.isEmpty() && analyzed.candidates.first().repairPath.last().lossy);
        timer.restart();
        const auto pasted = MojibakeAnalyzer::analyze(text);
        qInfo("text analysis: %lld ms, top lossy %d", timer.elapsed(),
              !pasted.candidates.isEmpty() && !pasted.candidates.first().path.isEmpty() && pasted.candidates.first().path.last().lossy);
    }
}
void TestLossyGbk::alignGuideRecoversLengthDrift() {
    const QString truth = QStringLiteral(
        "经过几年不懈的努力，扫盲运动取得了显著的成效。据统计，到1956年，全国的文盲率大幅下降，大量的人口学会了读书写字，开启了知识的大门。");
    const QString damaged = LossyGbkRecovery::lossyUtf8(gbk(truth), Utf8Replacement::PerByte);
    const auto local = LossyGbkRecovery::recover(damaged);
    QVERIFY(local.success);
    QCOMPARE(local.text.size(), truth.size());
    // Simulate an AI reply that inserted 6 extra words near the start, exceeding guided()'s ±2 skip window.
    QString drifted = truth;
    drifted.insert(10, QStringLiteral("在全社会的共同推动下"));
    const auto rawGuided = LossyGbkRecovery::guided(damaged, drifted, Utf8Replacement::PerByte);
    const auto aligned = LossyGbkRecovery::alignGuide(local, 0, local.text.size(), drifted);
    QCOMPARE(aligned.size(), local.text.size());
    const auto alignedGuided = LossyGbkRecovery::guided(damaged, aligned, Utf8Replacement::PerByte);
    QVERIFY(alignedGuided.success);
    QCOMPARE(LossyGbkRecovery::lossyUtf8(alignedGuided.bytes, Utf8Replacement::PerByte), damaged);
    int rawMatches = 0, alignedMatches = 0;
    for (qsizetype i = 0; i < truth.size(); ++i) {
        if (i < rawGuided.text.size() && rawGuided.text[i] == truth[i]) ++rawMatches;
        if (i < alignedGuided.text.size() && alignedGuided.text[i] == truth[i]) ++alignedMatches;
    }
    qInfo("alignGuide drift test: raw %d/%lld vs aligned %d/%lld", rawMatches, truth.size(), alignedMatches, truth.size());
    QVERIFY2(alignedMatches > rawMatches + 10, "Byte-compatible NW alignment should recover text after a >2-char insertion");
    QVERIFY(alignedMatches * 10 >= truth.size() * 9);
}
void TestLossyGbk::alignGuideKeepsLinesWhenParagraphCountDiffers() {
    // Regression: when a reply splits or merges a paragraph, non-empty paragraph counts
    // differ. Previously alignGuide() fell back to whole-document alignSlice(), which could
    // overwrite '\n' or insert bogus '\n's, forcing guided() out of line-by-line mode so a
    // local length mismatch drifted permanently across all remaining paragraphs.
    const QString p1 = QStringLiteral("教室里安静了下来。后排的同学缩了缩脖子，替她捏了一把冷汗，谁都知道老周这次是真的生气了。");
    const QString p2 = QStringLiteral("这道题的第二问需要连续两次构造复杂的辅助函数，光是草稿纸就要打满正反两面，稍不留神算错一个正负号就全盘皆输。");
    const QString p3 = QStringLiteral("许知意急得手心直冒汗，悄悄把自己的周测卷往林听白那边推了推，上面有她抄了一半的辅助函数思路。");
    const QString p4 = QStringLiteral("林听白却没看她的卷子。她轻轻眨了眨眼，小声应了句好，便绕出课桌，迈着步子走上了讲台。");
    const QString truth = p1 + QStringLiteral("\n\n") + p2 + QStringLiteral("\n\n") + p3 + QStringLiteral("\n\n") + p4;
    const QString damaged = LossyGbkRecovery::lossyUtf8(gbk(truth), Utf8Replacement::PerByte);
    const auto local = LossyGbkRecovery::recover(damaged);
    QVERIFY(local.success);
    QCOMPARE(local.text.size(), truth.size());
    const QString tail = QStringLiteral("\n\n") + p3 + QStringLiteral("\n\n") + p4;

    // Reply splits p1 into two paragraphs (5 non-empty vs 4) and paraphrases p2's ending much shorter.
    const QString splitReply = QStringLiteral("教室里安静了下来。\n\n后排的同学缩了缩脖子，替她捏了一把冷汗。\n\n")
        + QStringLiteral("这道题的第二问需要连续两次构造复杂的辅助函数，周围大半是草稿纸，要做完整整一页。她全程僵着。")
        + tail;
    const QString alignedSplit = LossyGbkRecovery::alignGuide(local, 0, local.text.size(), splitReply);
    QCOMPARE(alignedSplit.size(), local.text.size());
    QCOMPARE(alignedSplit.count(u'\n'), local.text.count(u'\n'));
    const auto splitRes = LossyGbkRecovery::guided(damaged, alignedSplit, Utf8Replacement::PerByte);
    QVERIFY(splitRes.success);
    QCOMPARE(LossyGbkRecovery::lossyUtf8(splitRes.bytes, Utf8Replacement::PerByte), damaged);
    QVERIFY2(splitRes.text.endsWith(tail), qPrintable(splitRes.text));

    // Reply merges p1 and p2 into a single paragraph (3 non-empty vs 4).
    const QString mergedReply = p1 + p2 + tail;
    const QString alignedMerged = LossyGbkRecovery::alignGuide(local, 0, local.text.size(), mergedReply);
    QCOMPARE(alignedMerged.size(), local.text.size());
    QCOMPARE(alignedMerged.count(u'\n'), local.text.count(u'\n'));
    const auto mergedRes = LossyGbkRecovery::guided(damaged, alignedMerged, Utf8Replacement::PerByte);
    QVERIFY(mergedRes.success);
    QCOMPARE(LossyGbkRecovery::lossyUtf8(mergedRes.bytes, Utf8Replacement::PerByte), damaged);
    QCOMPARE(mergedRes.text, truth);
}
void TestLossyGbk::alignGuideConsolidatesGapsWithAffinePenalty() {
    // Strict affine-gap separation (independent of tie-breaking):
    // '啊' (0xB0 0xA1) and '阿' (0xB0 0xA2) share GBK lead byte 0xB0, so at P('啊')
    // matching '啊' gives +3.5 vs '阿' +3.2 (delta 0.3 < GapOpen 0.6).
    // Local "开□□啊□结" vs hyp "开阿啊结":
    //   - 1 contiguous gap "开□□阿啊结": score 14.4 - GapOpen (13.8 with affine, 14.4 linear)
    //   - 2 split gaps "开□阿啊□结" / "开阿□啊□结": score 14.7 - 2*GapOpen (13.5 affine, 14.7 linear)
    // Linear gap (GapOpen == 0) strictly prefers splitting into 2 gaps; Gotoh affine
    // gap strictly prefers 1 contiguous gap.
    LossyRecovery local;
    local.text = QStringLiteral("开□□啊□结");
    local.evidence = "EUUPUE";
    local.bytes = gbk(local.text);
    QCOMPARE(LossyGbkRecovery::alignGuide(local, 0, local.text.size(), QStringLiteral("开阿啊结")),
             QStringLiteral("开□□阿啊结"));

    // Also check a span where P shares no GBK byte with the hypothesis: the two skips stay contiguous.
    local.text = QStringLiteral("开□□□□啊结");
    local.evidence = "EUUUUPE";
    local.bytes = gbk(local.text);
    QCOMPARE(LossyGbkRecovery::alignGuide(local, 0, local.text.size(), QStringLiteral("开甲乙丙结")),
             QStringLiteral("开甲乙丙□□结"));
}
void TestLossyGbk::guidedIsolatesParagraphsInMaximalSubpart() {
    // Under MaximalSubpart, a length mismatch in paragraph 1 must not derail paragraph 2.
    const QString p1 = QStringLiteral("经过几年不懈的努力，扫盲运动取得了显著的成效。据统计，全国文盲率大幅下降。");
    const QString p2 = QStringLiteral("警察到达现场的时候，房间里的灯还开着。死者倒在书桌旁边，手里握着一支钢笔。");
    const QString truth = p1 + u'\n' + p2;
    const QString damaged = damage(truth);  // MaximalSubpart
    // Deliberately distort p1 by +12 extra chars while keeping p2 exact.
    const QString driftedGuide = QStringLiteral("在全社会各方面共同努力推进之下") + p1 + u'\n' + p2;
    const auto res = LossyGbkRecovery::guided(damaged, driftedGuide, Utf8Replacement::MaximalSubpart);
    QVERIFY(res.success);
    QCOMPARE(LossyGbkRecovery::lossyUtf8(res.bytes, Utf8Replacement::MaximalSubpart), damaged);
    const QStringList outLines = res.text.split(u'\n');
    QCOMPARE(outLines.size(), 2);
    QCOMPARE(outLines[1], p2);
}
void TestLossyGbk::paragraphIndentsSurvive() {
    const QString plain = QStringLiteral("经过几年不懈的努力，扫盲运动取得了显著的成效。\n警察到达现场的时候，房间里的灯还开着。\n死者倒在书桌旁边，手里握着一支钢笔。");
    const QString indented = QStringLiteral("　　") + QString(plain).replace("\n", QStringLiteral("\n　　"));
    const auto repair = [](const QString& truth, const QString& reply, const Utf8Replacement kind) {
        QStringEncoder gbk("GBK", QStringConverter::Flag::Stateless);
        const QByteArray bytes = gbk(truth);
        const auto damaged = LossyGbkRecovery::lossyUtf8(bytes, kind);
        const auto local = LossyGbkRecovery::recover(damaged);
        return LossyGbkRecovery::guided(damaged, LossyGbkRecovery::alignGuide(local, 0, local.text.size(), reply), kind);
    };
    for (const auto kind : {Utf8Replacement::PerByte, Utf8Replacement::MaximalSubpart}) {
        const auto lines = repair(indented, indented, kind).text.split(u'\n');
        QCOMPARE(lines.size(), 3);
        for (const auto& line : lines) QVERIFY2(line.startsWith(QStringLiteral("　　")), qPrintable(line));
    }
    const auto text = [&](const QString& truth, const QString& reply) { return repair(truth, reply, Utf8Replacement::PerByte).text; };
    QCOMPARE(text(indented, indented), indented);
    QCOMPARE(text(plain, plain), plain);
    // One paragraph takes another path through alignGuide().
    QCOMPARE(text(indented.section(u'\n', 0, 0), indented.section(u'\n', 0, 0)), indented.section(u'\n', 0, 0));
    // An indent the reply left out is not made up.
    QVERIFY(!text(indented, plain).contains(QChar(0x3000)));
    // Inside a line the space is a weak reply's "cannot read this", not a character.
    const auto gaps = text(plain, QString(plain).replace(u'努', QChar(0x3000)).replace(u'现', QChar(0x3000)));
    QCOMPARE(gaps.size(), plain.size()); QVERIFY(!gaps.contains(QChar(0x3000)));
    // Where a byte of the first characters survived, there was no indent: one the reply made up is dropped.
    LossyRecovery known; known.text = QStringLiteral("石板路"); known.evidence = "EPU";
    QCOMPARE(LossyGbkRecovery::paragraphGuide(known, 0, 3, QStringLiteral("　　石板路 ")), QStringLiteral("石板路"));
    known.evidence = "UUE";
    QCOMPARE(LossyGbkRecovery::paragraphGuide(known, 0, 3, QStringLiteral("　　石　路 ")), QStringLiteral("　　石□路"));
}
void TestLossyGbk::alignGuideHandlesCrlfAndLargeFallback() {
    const QString p1 = QStringLiteral("经过几年不懈的努力，扫盲运动取得了显著的成效。");
    const QString p2 = QStringLiteral("警察到达现场的时候，房间里的灯还开着。");
    const QString crlfTruth = p1 + QStringLiteral("\r\n\r\n") + p2;
    const QString damaged = LossyGbkRecovery::lossyUtf8(gbk(crlfTruth), Utf8Replacement::PerByte);
    const auto local = LossyGbkRecovery::recover(damaged);
    QVERIFY(local.success);
    // Guide uses LF without blank line: alignGuide must still match the 2 non-empty lines and preserve CRLF.
    const QString guideLf = QStringLiteral("在全社会推动下") + p1 + u'\n' + p2;
    const QString aligned = LossyGbkRecovery::alignGuide(local, 0, local.text.size(), guideLf);
    QCOMPARE(aligned.size(), local.text.size());
    QCOMPARE(aligned.count(QStringLiteral("\r\n")), 2);
    const auto res = LossyGbkRecovery::guided(damaged, aligned, Utf8Replacement::PerByte);
    QVERIFY(res.success);
    QCOMPARE(LossyGbkRecovery::lossyUtf8(res.bytes, Utf8Replacement::PerByte), damaged);
    QVERIFY(res.text.endsWith(p2));
}
// The found source is adopted only as far as the damage agrees; the result always reproduces the damage.
void checkSourceMatch(const SourceMatch& m, const LossyRecovery& local) {
    QVERIFY(m.success);
    const auto& r = m.recovery;
    QCOMPARE(LossyGbkRecovery::lossyUtf8(r.bytes, local.replacement), local.source);
    QCOMPARE(gbk(r.text).size(), r.bytes.size());
    QCOMPARE(r.evidence.size(), r.text.size());
    QCOMPARE(r.exact + r.partial + r.guided + r.unknown, static_cast<int>(r.text.size()));
    qsizetype damagedAt = 0, textAt = 0;
    for (const auto& s : r.spans) {
        QCOMPARE(s.damagedBegin, damagedAt); QCOMPARE(s.textBegin, textAt);
        damagedAt = s.damagedEnd; textAt = s.textEnd;
    }
    QCOMPARE(damagedAt, local.source.size()); QCOMPARE(textAt, r.text.size());
}
const QString unrelated = QStringLiteral("果园在山坡的南面，每年秋天请十几个工人来摘苹果。今年雨水少，果子偏小，可是比往年甜，价钱也卖得高一些。\n");
void TestLossyGbk::searchPhrasesAreCertain() {
    const auto truth = readFixture("lossy_gbk_prose.txt");
    // Contact details survive complete, being ASCII, and must not be offered.
    const auto text = truth + QStringLiteral("\n联系人邮箱 someone@example.com，电话 13800000000，C:\\Users\\someone\n");
    // One U+FFFD per maximal subpart hides how many bytes were lost, and here a surviving run is misread as 纸堑.
    for (const auto replacement : {Utf8Replacement::PerByte, Utf8Replacement::MaximalSubpart}) {
        const auto local = LossyGbkRecovery::recover(LossyGbkRecovery::lossyUtf8(gbk(text), replacement));
        QVERIFY(local.success);
        QCOMPARE(local.replacement, replacement);
        const auto phrases = LossySourceMatch::searchPhrases(local, 12);
        QVERIFY(phrases.size() >= 3 && phrases.size() <= 12);
        QCOMPARE(LossySourceMatch::searchPhrases(local, 2), phrases.mid(0, 2));
        for (const auto& phrase : phrases) {
            QVERIFY2(text.contains(phrase), qPrintable(phrase));
            QVERIFY(phrase.size() >= 2);
            for (const auto c : phrase) QVERIFY(c >= QChar(0x4e00) && c <= QChar(0x9fff));
            for (const auto& other : phrases) QVERIFY(&other == &phrase || !other.contains(phrase));
        }
    }
    QVERIFY(LossySourceMatch::searchPhrases({}, 12).isEmpty());
}
void TestLossyGbk::foundSourceFillsWhatFits() {
    const auto truth = readFixture("lossy_gbk_prose.txt");
    for (const auto replacement : {Utf8Replacement::PerByte, Utf8Replacement::MaximalSubpart}) {
        const auto local = LossyGbkRecovery::recover(LossyGbkRecovery::lossyUtf8(gbk(truth), replacement));
        QVERIFY(local.success);
        QCOMPARE(local.replacement, replacement);
        QVERIFY(local.unknown > 0);
        // Alone, both texts end together and nothing stays open.
        const auto alone = LossySourceMatch::apply(local, truth);
        checkSourceMatch(alone, local);
        QCOMPARE(alone.recovery.text, truth);
        QCOMPARE(alone.differences, 0);
        QCOMPARE(alone.filled, alone.recovery.guided);
        // Inside a longer text the lost characters before the first and after the last surviving one stay open.
        const auto inside = LossySourceMatch::apply(local, unrelated.repeated(20) + truth + unrelated.repeated(20));
        checkSourceMatch(inside, local);
        for (qsizetype i = 8; i < inside.recovery.text.size() - 8; ++i) QVERIFY(static_cast<CharEvidence>(inside.recovery.evidence[i]) != CharEvidence::Unknown);
        QCOMPARE(inside.differences, 0);
        for (const auto& s : inside.adopted) QVERIFY(truth.contains(QStringView(inside.recovery.text).sliced(s.textBegin, s.textEnd - s.textBegin)));
    }
}
void TestLossyGbk::fillsOfAnotherLength() {
    // 丢 is B6 AA, two broken sequences of one byte. 涓 is E4 B8, one broken sequence of two,
    // so 涓涓 leaves the same two marks if a mark stands for a sequence.
    const auto truth = "(丢)" + readFixture("lossy_gbk_prose.txt");
    auto r = LossyGbkRecovery::recover(damage(truth));
    QVERIFY(r.success); QCOMPARE(r.replacement, Utf8Replacement::MaximalSubpart);
    QCOMPARE(r.text.left(3), QStringLiteral("(□)"));
    const auto before = r;
    QVERIFY(!LossyGbkRecovery::fits(r, 1, 2, QStringLiteral("涓涓")));
    for (const auto& bad : {QString(), QStringLiteral("涓"), QStringLiteral("涓涓涓"), QStringLiteral("丢丢"), QStringLiteral("一一")})
        QVERIFY2(!LossyGbkRecovery::replaceSpan(r, 1, 2, bad, 'I'), qPrintable(bad));
    QCOMPARE(r.text, before.text); QCOMPARE(r.bytes, before.bytes);
    QVERIFY(LossyGbkRecovery::replaceSpan(r, 1, 2, QStringLiteral("涓涓"), 'I'));
    QCOMPARE(r.text, "(涓涓)" + before.text.mid(3));
    QCOMPARE(r.evidence, before.evidence.left(1) + "II" + before.evidence.mid(2));
    QCOMPARE(LossyGbkRecovery::lossyUtf8(r.bytes, r.replacement), r.source);
    QCOMPARE(r.spans.last().textEnd, r.text.size());
    QVERIFY(LossyGbkRecovery::replaceSpan(r, 1, 3, QStringLiteral("丢"), 'I'));
    QCOMPARE(r.text, "(丢)" + before.text.mid(3)); QCOMPARE(LossyGbkRecovery::lossyUtf8(r.bytes, r.replacement), r.source);
    // With one mark per byte the length is known.
    auto exact = LossyGbkRecovery::recover(LossyGbkRecovery::lossyUtf8(gbk(truth), Utf8Replacement::PerByte));
    QCOMPARE(exact.replacement, Utf8Replacement::PerByte);
    QVERIFY(!LossyGbkRecovery::replaceSpan(exact, 1, 2, QStringLiteral("涓涓"), 'I'));
}
void TestLossyGbk::marksDoubtfulLetters() {
    int certain = 0, wrong = 0, marked = 0, markedWrong = 0;
    for (const auto* name : {"lossy_gbk_essay.txt", "lossy_gbk_prose.txt"}) {
        const auto truth = readFixture(name);
        QVERIFY(LossyGbkRecovery::recover(LossyGbkRecovery::lossyUtf8(gbk(truth), Utf8Replacement::PerByte)).doubtful.isEmpty());
        const auto r = LossyGbkRecovery::recover(damage(truth));
        QVERIFY(r.success); QVERIFY(std::ranges::is_sorted(r.doubtful));
        // Without the doubts everything else is the same.
        const auto plain = LossyGbkRecovery::recover(damage(truth), {}, {}, false);
        QVERIFY(!r.doubtful.isEmpty() && plain.doubtful.isEmpty());
        QCOMPARE(plain.text, r.text); QCOMPARE(plain.evidence, r.evidence); QCOMPARE(plain.bytes, r.bytes);
        const auto shown = LossyGbkRecovery::shownEvidence(r);
        QCOMPARE(shown.size(), r.evidence.size());
        QCOMPARE(shown.count(LossyGbkRecovery::DoubtMark), r.doubtful.size());
        // Character by character only where the lengths agree up to here from either end.
        const auto same = [&](const qsizetype i) {
            const auto from = std::max<qsizetype>(0, i - 40);
            return QStringView(truth).sliced(std::min(from, truth.size()), std::min<qsizetype>(80, truth.size() - std::min(from, truth.size()))).contains(r.text[i]);
        };
        for (qsizetype i = 0; i < r.text.size(); ++i) {
            if (shown[i] != LossyGbkRecovery::DoubtMark) { QCOMPARE(shown[i], r.evidence[i]); }
            else { QCOMPARE(static_cast<CharEvidence>(r.evidence[i]), CharEvidence::Exact); QVERIFY(r.text[i].unicode() >= 0x80); }
            if (static_cast<CharEvidence>(r.evidence[i]) != CharEvidence::Exact || r.text[i].unicode() < 0x80) continue;
            const bool bad = !same(i), mark = shown[i] == LossyGbkRecovery::DoubtMark;
            ++certain; wrong += bad; marked += mark; markedWrong += mark && bad;
        }
    }
    qInfo("certain %d, not in the original %d; marked %d, of these %d", certain, wrong, marked, markedWrong);
    QVERIFY(marked > 0 && marked * 8 <= certain);
    // A marked letter is much more often wrong than the others.
    QVERIFY(markedWrong * (certain - marked) > 4 * (wrong - markedWrong) * marked);
}
void TestLossyGbk::doubtfulMarksNotMissedOnResumeWrap() {
    // When Search::run() resumes from a trace at startLevel > 0 and wraps back to
    // ring bucket 0 at a level >= resumeAt, a stale root (score 0) in buckets[0]
    // previously pruned all real hypotheses and caused findDoubtful() to miss marks.
    // The offsets below count line feeds only; a checkout may have added carriage returns.
    const auto prose = readFixture("lossy_gbk_prose.txt").remove(u'\r');
    const auto proseRec = LossyGbkRecovery::recover(damage(prose));
    QVERIFY(proseRec.success);
    QVERIFY2(proseRec.doubtful.contains(103), "Offset 103 in prose should be marked doubtful");

    const auto essay = readFixture("lossy_gbk_essay.txt").remove(u'\r');
    const auto essayRec = LossyGbkRecovery::recover(damage(essay));
    QVERIFY(essayRec.success);
    QVERIFY2(essayRec.doubtful.contains(98), "Offset 98 in essay should be marked doubtful");
    QVERIFY2(essayRec.doubtful.contains(1429), "Offset 1429 in essay should be marked doubtful");
    QVERIFY2(essayRec.doubtful.contains(1630), "Offset 1630 in essay should be marked doubtful");
}
void TestLossyGbk::foundSourceIsNotTrustedBlindly() {
    const auto truth = readFixture("lossy_gbk_prose.txt");
    const auto local = LossyGbkRecovery::recover(LossyGbkRecovery::lossyUtf8(gbk(truth), Utf8Replacement::PerByte));
    QCOMPARE(local.text.size(), truth.size());
    for (const auto& found : {unrelated.repeated(50), QString(), QStringLiteral("😀□\0，。")}) {
        const auto m = LossySourceMatch::apply(local, found);
        checkSourceMatch(m, local);
        QVERIFY(m.adopted.isEmpty());
        QCOMPARE(m.recovery.text, local.text);
        QCOMPARE(m.recovery.evidence, local.evidence);
    }
    // Every 40th character reworded: a change that contradicts a surviving byte is never taken over.
    auto edited = truth;
    QList<qsizetype> visible;
    for (qsizetype i = 20; i < truth.size(); i += 40) {
        if (truth[i].unicode() < 0x4e00) continue;
        edited[i] = truth[i] == u'鑫' ? u'龘' : u'鑫';
        if (static_cast<CharEvidence>(local.evidence[i]) == CharEvidence::Exact) visible.append(i);
    }
    QVERIFY(!visible.isEmpty());
    const auto m = LossySourceMatch::apply(local, edited);
    checkSourceMatch(m, local);
    QVERIFY(m.differences > 0);
    QCOMPARE(m.recovery.text.size(), truth.size());
    for (const auto i : visible) QCOMPARE(m.recovery.text[i], truth[i]);
    int wrong = 0, filled = 0;
    for (const auto& s : m.adopted)
        for (auto i = s.textBegin; i < s.textEnd; ++i) { ++filled; wrong += m.recovery.text[i] != truth[i]; }
    QVERIFY(filled * 2 > truth.size());
    QVERIFY(wrong * 40 <= truth.size());
    // A cancelled check changes nothing.
    const auto stopped = LossySourceMatch::apply(local, truth, std::make_shared<std::atomic_bool>(true));
    QVERIFY(stopped.cancelled && !stopped.success);
    QCOMPARE(stopped.recovery.text, local.text);
}
void TestLossyGbk::foundSourceFromWebCopy() {
    QCOMPARE(LossySourceMatch::normalised("他说:\"好,走吧!\"\n\n  \n第1,000次 (a, b)", true), QStringLiteral("他说：“好，走吧！”\r\n第1,000次 (a, b)"));
    const auto truth = QStringLiteral("老人放下手里的书，慢慢站起来：“你们终于回来了！路上还顺利吗？”\r\n孩子们围着他，争先恐后地讲起山里的见闻，谁也不肯先停下来喝口水。\r\n");
    auto web = truth;
    web.replace("\r\n", "\n\n").replace(u'，', u',').replace(u'：', u':').replace(u'！', u'!').replace(u'？', u'?').replace(u'“', u'"').replace(u'”', u'"');
    const auto local = LossyGbkRecovery::recover(LossyGbkRecovery::lossyUtf8(gbk(truth), Utf8Replacement::PerByte));
    const auto m = LossySourceMatch::apply(local, unrelated + web + unrelated);
    checkSourceMatch(m, local);
    QVERIFY2(m.recovery.text.contains("慢慢站起来：“你们终于回来了！路上还顺利吗？”\r\n孩子们围着他，争先恐后地讲起山里的见闻"), qPrintable(m.recovery.text));
}
}  // namespace
#if defined(_MSC_VER) && defined(_DEBUG)
// Debug CRT assertions go to stderr instead of a dialog nobody sees under ctest.
#include <crtdbg.h>
static const int crtReport = [] { _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR); return 0; }();
#endif
QTEST_GUILESS_MAIN(TestLossyGbk)
#include "TestLossyGbk.moc"
