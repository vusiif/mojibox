#pragma once
#include "MojibakeCandidate.h"
#include <QHash>
#include <functional>
namespace mojibake {
// How much of a recovered character is backed by surviving bytes.
enum class CharEvidence : char {
    Exact = 'E',    // every byte survived in the damaged text
    Partial = 'P',  // one byte survived; the other was chosen by the word model
    Guided = 'G',   // no byte survived; the character comes from a guide text (AI) that fits the byte pattern
    // Like Guided, but chosen by a vote over several AI replies; by the share that agrees (see voteEvidence()):
    Agreed = 'A',    // nearly all
    Majority = 'M',  // half or more
    Minority = 'F',  // fewer
    Unknown = 'U',  // no byte survived; shown as UnknownMark
};
// No byte survived and an AI chose the character, with or without a vote.
constexpr bool filledByAi(const CharEvidence e) {
    return e == CharEvidence::Guided || e == CharEvidence::Agreed || e == CharEvidence::Majority || e == CharEvidence::Minority;
}
// How a decoder replaced broken UTF-8: one U+FFFD per maximal subpart (WHATWG,
// Python, ICU, Java) or one per byte (Qt, .NET).
enum class Utf8Replacement { MaximalSubpart, PerByte };
// One independently recovered span: damaged[damagedBegin, damagedEnd) became text[textBegin, textEnd).
struct LossySpan { qsizetype damagedBegin = 0, damagedEnd = 0, textBegin = 0, textEnd = 0; };
struct LossyRecovery {
    QString source;  // the damaged text that spans refer to
    QString text;
    QByteArray evidence;  // one CharEvidence per QChar of text
    QByteArray bytes;     // GBK bytes of the reconstruction: one per ASCII character of text, two per other character
    QList<LossySpan> spans;
    int exact = 0, partial = 0, guided = 0, unknown = 0;
    int guideRejected = 0;  // guide characters that contradict the surviving bytes
    // Offsets in source, ascending, of letters read as one character although another
    // reading, with a different number of lost bytes before them, is nearly as likely.
    // Set by recover(); it holds for every reconstruction of the same source.
    QList<qsizetype> doubtful;
    // Set by guided(): per QChar of text, 1 for a Partial character that the guide did not
    // supply, or only wrongly, so that it is the word model's guess. Empty if not known.
    QByteArray guessed;
    bool success = false, cancelled = false;
    Utf8Replacement replacement = Utf8Replacement::MaximalSubpart;  // the convention that explains the damage
    void count();
};
// One damaged span an AI is asked to fill: text[textBegin, textEnd), a run of
// characters without all their bytes, to be answered with minLength..maxLength
// characters (a range when the damage hid how many characters were lost).
struct RepairUnit { qsizetype textBegin = 0, textEnd = 0; int minLength = 0, maxLength = 0; };
// One way to fill a damaged run that reproduces its damage, with its word model log score.
struct SpanCandidate { QString text; double score = 0; };
// GBK text that was decoded as UTF-8 with replacement characters and saved
// again, as many editors and phones do. Every byte that formed valid UTF-8
// survives unchanged; each U+FFFD replaced one to three bytes that did not.
// Recovery searches GBK byte strings whose lossy UTF-8 decoding is exactly
// the damaged text and ranks them with a word model built from the jieba
// dictionary (resources/charlm). Characters without any surviving byte cannot
// be recovered from the bytes; they are marked, or taken from a guide.
class LossyGbkRecovery {
public:
    static constexpr char16_t UnknownMark = 0x25a1;  // □
    static constexpr char16_t GuideGap = 0xfffc;     // in a guide: one character the guide does not know (not GBK encodable)
    // Cheap test for the damage pattern: many replacement characters, and the
    // surviving non-ASCII characters are mostly GBK byte pairs read as UTF-8
    // (Latin, Greek, Cyrillic, Hebrew... rather than common CJK).
    static bool applicable(const QString& damaged);
    static bool modelAvailable();
    // progress receives the processed fraction (0..1) from worker threads.
    // findDoubts: also fill in doubtful, which only shownEvidence() reads. It changes nothing
    // else and takes up to 40% of the time.
    static LossyRecovery recover(const QString& damaged, const Cancellation& cancel = {},
                                 const std::function<void(double)>& progress = {}, bool findDoubts = true);
    // recovery.evidence for display: DoubtMark instead of Exact where the two bytes of a
    // character survived but may belong to two different ones (see LossyRecovery::doubtful).
    static constexpr char DoubtMark = 'Q';
    static QByteArray shownEvidence(const LossyRecovery& recovery);
    // The same search, preferring the characters of guide (for example an AI
    // proposal for this span). Guide characters that contradict the surviving
    // bytes are rejected and counted; they never override them. Markup the
    // guide copied back is understood: 〔x|y〕 counts as x, □ as a gap.
    static LossyRecovery guided(const QString& damaged, const QString& guide, Utf8Replacement replacement,
                                const Cancellation& cancel = {});
    // Align a free-form guide text onto recovery.text[textBegin, textEnd) using
    // byte-compatible Needleman-Wunsch alignment over Exact characters and
    // surviving-byte-compatible Partial positions, preventing guided() from
    // derailing when an AI reply inserts or deletes several characters.
    static QString alignGuide(const LossyRecovery& recovery, qsizetype textBegin, qsizetype textEnd, const QString& guide);
    // One line of a guide without the space around it, but with the indent of
    // ideographic spaces if the damage of the paragraph [textBegin, textEnd) allows one.
    // Such spaces inside the line become unknown marks.
    static QString paragraphGuide(const LossyRecovery& r, qsizetype textBegin, qsizetype textEnd, const QString& line);
    static QString lossyUtf8(QByteArrayView bytes, Utf8Replacement replacement = Utf8Replacement::MaximalSubpart);
    // candidate, encoded as GBK and decoded with lossyUtf8, reproduces damaged.
    static bool consistent(const QString& candidate, const QString& damaged,
                           Utf8Replacement replacement = Utf8Replacement::MaximalSubpart);
    // Characters that could stand at text[index] of a partial character: they
    // keep its surviving byte and reproduce the damage, likeliest first by the
    // word model in the surrounding context, at most limit of them.
    static QString alternatives(const LossyRecovery& recovery, qsizetype index, int limit);
    // Text for an AI prompt: exact characters as is, unknown ones as □, and
    // partial ones as 〔x〕, or as 〔x|y|z〕 listing up to options
    // alternatives (likeliest first) where the surviving byte allows several.
    static QString markup(const LossyRecovery& recovery, qsizetype textBegin, qsizetype textEnd, int options = 0);
    // Words and numbers that recur in the document and whose bytes all survived,
    // most telling first, at most maxCharacters in all: clues for filling lost
    // characters elsewhere, never constraints.
    static QStringList glossary(const LossyRecovery& recovery, int maxCharacters);
    // The damaged spans of text[textBegin, textEnd): maximal runs of partial and
    // unknown characters, cut after maxCharacters so one answer stays local.
    static QList<RepairUnit> repairUnits(const LossyRecovery& recovery, qsizetype textBegin, qsizetype textEnd, int maxCharacters);
    // Finer independent ranges, cut at both GBK-character and UTF-8 decoder
    // boundaries and at repair-unit edges. Concatenating them preserves source
    // bytes and global repair-unit numbering. Falls back to original spans if
    // the reconstruction's byte/source mapping cannot be verified.
    static QList<LossySpan> independentSpans(const LossyRecovery& recovery, int maxUnitCharacters);
    // markup() with every unit wrapped as ⟦id:...⟧, ids counting from 1.
    static QString unitMarkup(const LossyRecovery& recovery, qsizetype textBegin, qsizetype textEnd,
                              const QList<RepairUnit>& units, int options);
    // A guide for guided(): the certain text with each unit replaced by its fill
    // (fills[id]). A unit without a usable fill keeps its local markup; fills of
    // the wrong length are not used and are counted in *rejected.
    static QString unitGuide(const LossyRecovery& recovery, qsizetype textBegin, qsizetype textEnd,
                             const QList<RepairUnit>& units, const QHash<int, QString>& fills, int* rejected = nullptr);
    // Whether fill, standing for text[textBegin, textEnd) (partial and unknown
    // characters only), reproduces the damage there with the rest of the
    // reconstruction unchanged. fill must have the same length.
    static bool fits(const LossyRecovery& recovery, qsizetype textBegin, qsizetype textEnd, const QString& fill);
    // The likeliest fills of text[textBegin, textEnd) that fit, best first, at
    // most limit of them: a beam search of width beam over characters the
    // surviving bytes allow and, where none survived, the word model's likeliest
    // characters (a rare character there is out of reach). Context around the run scores them.
    // Characters of preferred (texts of the run's length) are taken where they fit.
    static QList<SpanCandidate> candidates(const LossyRecovery& recovery, qsizetype textBegin, qsizetype textEnd, int limit, int beam = 128,
                                           const QStringList& preferred = {});
    // Puts fill at text[textBegin...] if fits() allows it, marked with evidence.
    static bool replaceRun(LossyRecovery& recovery, qsizetype textBegin, const QString& fill, char evidence);
    // Puts fill in place of text[textBegin, textEnd), certain characters included, if that
    // reproduces the damage. fill may have another length: a mark for a broken sequence
    // hides one to three bytes, so the number of lost characters is only an estimate.
    static bool replaceSpan(LossyRecovery& recovery, qsizetype textBegin, qsizetype textEnd, const QString& fill, char evidence);
};
}
