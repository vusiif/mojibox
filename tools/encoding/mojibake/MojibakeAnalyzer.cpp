#include "MojibakeAnalyzer.h"
#include "CandidateGenerator.h"
#include "CandidateScorer.h"
#include "LossyGbkRecovery.h"
#include <algorithm>
namespace mojibake {
// Sets the verdict from the best candidate, and puts the text itself first if nothing beats it.
static void judge(Result& result) {
    const auto& input = result.original;
    const int inputAnomalies = CandidateScorer::anomalies(input);
    const double originalScore = CandidateScorer::score(Candidate{.text = input, .path = {}});
    const auto& top = result.candidates.first();
    const double gain = top.score - originalScore;
    const bool partial = std::ranges::any_of(top.path, [](const auto& step) { return step.partial || step.lossy; });
    // Compare partial candidates and input with the same yardstick (counting each U+FFFD as 1)
    // so partial recovery cannot "win" by destroying readable text into more U+FFFD holes.
    const auto baseAnom = [](const QString& s, const int rawAnom) {
        return std::max(0, rawAnom - 7 * static_cast<int>(s.count(QChar(0xfffd))));
    };
    const double inputScript = CandidateScorer::scriptPenalty(input, {});
    const double topScript = CandidateScorer::scriptPenalty(
        top.text, top.path.isEmpty() ? std::optional<Encoding>{} : std::optional<Encoding>(top.path.last().decodeAs));
    const bool anomaliesReduced = partial
        ? (baseAnom(top.text, top.anomalies) < baseAnom(input, inputAnomalies) ||
           (baseAnom(top.text, top.anomalies) == baseAnom(input, inputAnomalies) && topScript + 1.0 <= inputScript))
        : (top.anomalies < inputAnomalies || (top.anomalies == inputAnomalies && topScript + 1.0 <= inputScript));
    result.possibleLoss = result.possibleLoss || partial;
    result.likelyMojibake = top.text != input && (gain >= 8 || partial) && anomaliesReduced;
    if (!result.likelyMojibake) {
        if (auto it = std::ranges::find_if(result.candidates, [&](const auto& c) { return c.text == input; }); it != result.candidates.end())
            std::rotate(result.candidates.begin(), it, it + 1);
    } else if (!result.possibleLoss) {
        const double gap = result.candidates.size() > 1 ? result.candidates[0].score - result.candidates[1].score : 100;
        result.confidence = gap >= 8 && gain >= 20 && result.candidates[0].reversible ? Confidence::High : Confidence::Medium;
    }
    result.candidates = result.candidates.mid(0, 5);
}
Result MojibakeAnalyzer::reconstructed(const std::shared_ptr<const LossyRecovery>& recovery) {
    Candidate c{.text = recovery->text, .path = {Transformation{.encodeAs = Encoding::Utf8, .decodeAs = Encoding::Gbk, .segmented = false, .partial = false, .lossy = true}}};
    c.reversible = false;
    c.evidence = recovery->evidence;
    c.lossy = recovery;
    c.anomalies = CandidateScorer::anomalies(c.text);
    c.score = lossyScore(c.text, recovery->partial, recovery->unknown);
    Candidate original{.text = recovery->source, .path = {}};
    original.score = CandidateScorer::score(original);
    original.anomalies = CandidateScorer::anomalies(original.text);
    Result result{.original = recovery->source, .candidates = {c, original}, .possibleLoss = true, .generated = 2};
    judge(result);
    return result;
}
// Lossy conversions write one '?' per unrepresentable character. A run of two or
// more counts as possible loss unless it reads as emphatic punctuation: it follows
// a letter or CJK character and ends the text or is followed by whitespace.
bool MojibakeAnalyzer::lossyQuestionMarks(const QString& text) {
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] != '?') continue;
        qsizetype end = i;
        while (end < text.size() && text[end] == '?') ++end;
        if (end - i >= 2) {
            const bool afterWord = i > 0 && text[i - 1].isLetterOrNumber();
            if (const bool closes = end == text.size() || text[end].isSpace(); !(afterWord && closes)) return true;
        }
        i = end - 1;
    }
    return false;
}
double MojibakeAnalyzer::lossyScore(const QString& text, const int partial, const int unknown) {
    const double bad = unknown + 0.35 * partial + CandidateScorer::rareCharacters(text);
    const double length = std::max<qsizetype>(8, text.size());
    return std::clamp(100.0 / (1.0 + 4.0 * bad / length) - 16.5, 0.0, 100.0);
}
static bool plausibleGbkRecovery(const LossyRecovery& r) {
    if (!r.success || r.exact + r.partial <= 0) return false;
    qsizetype recoveredNonAscii = 0;
    qsizetype spacedCjk = 0;
    const auto isCjkOrUnknown = [](const QChar c) {
        const auto u = c.unicode();
        return u == LossyGbkRecovery::UnknownMark || (u >= 0x3400 && u <= 0x9fff);
    };
    const qsizetype n = r.text.size();
    for (qsizetype i = 0; i < n; ++i) {
        const auto u = r.text[i].unicode();
        if (u >= 0x80 && u != LossyGbkRecovery::UnknownMark) ++recoveredNonAscii;
        if (u == ' ' && i > 0 && i + 1 < n && isCjkOrUnknown(r.text[i - 1]) && isCjkOrUnknown(r.text[i + 1]))
            ++spacedCjk;
    }
    if (recoveredNonAscii == 0) return false;
    const int rare = CandidateScorer::rareCharacters(r.text);
    // Reject bogus reconstructions that mostly fabricate rare GBK extension hanzi
    // (typical of Big5/Shift-JIS) or word-spaced pseudo-Chinese (typical of Korean EUC-KR).
    if (rare >= 2 && rare * 3 > recoveredNonAscii) return false;
    if (spacedCjk >= 2 && spacedCjk * 10 >= recoveredNonAscii) return false;
    return true;
}
Result MojibakeAnalyzer::analyze(const QString& input, const Cancellation& cancel, const std::function<void(double)>& progress) {
    Result result;
    result.original = input;
    result.possibleLoss = input.contains(QChar(0xfffd)) || lossyQuestionMarks(input);
    if (input.size() > MaxInputBytes || input.toUtf8().size() > MaxInputBytes) { result.tooLarge = true; return result; }
    if (input.isEmpty()) return result;
    // GBK bytes that were read as UTF-8 lost every byte that was not valid UTF-8.
    // Re-encoding cannot reach that text; rebuild the bytes instead.
    std::shared_ptr<const LossyRecovery> lossy;
    if (LossyGbkRecovery::applicable(input)) {
        const auto recovery = LossyGbkRecovery::recover(input, cancel, progress);
        if (recovery.cancelled || (cancel && cancel->load())) { result.cancelled = true; result.candidates.clear(); return result; }
        if (plausibleGbkRecovery(recovery)) {
            lossy = std::make_shared<const LossyRecovery>(recovery);
        }
    }
    // A reconstruction is the only candidate that explains the replacement pattern.
    // Whole-string conversions of such text merely re-encode U+FFFD (锟斤拷, 占쏙옙,
    // ï¿½...) and can look clean to the scorer, so they are not searched at all.
    if (lossy) return reconstructed(lossy);
    result.candidates = CandidateGenerator::generate(input, cancel, result.searchLimited);
    result.generated = result.candidates.size();
    if (cancel && cancel->load()) { result.cancelled = true; result.candidates.clear(); return result; }
    std::ranges::stable_sort(result.candidates, [](const auto& a, const auto& b) { return a.score > b.score; });
    judge(result);
    return result;
}
}
