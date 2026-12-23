#pragma once
#include "LossyGbkRecovery.h"
namespace mojibake {
// A reconstruction with the characters of a found text put in where it fits.
struct SourceMatch {
    LossyRecovery recovery;    // still reproduces the damaged text; the input unchanged if nothing fits
    QList<LossySpan> adopted;  // the parts of recovery that come from the found text, in order
    int filled = 0;            // characters without any surviving byte that the found text supplied
    int differences = 0;       // places between neighbouring adopted parts where the two texts disagree
    bool success = false, cancelled = false;
};
// Checks a text the user found (a web page, a book, possibly much longer or
// only an excerpt) against lossy GBK damage. The found text is damaged the same
// way and only stretches whose damage is identical, with enough surviving
// characters to rule out chance, are adopted. Unlike an AI reply the found text
// was not written to fit the bytes, so agreement is independent evidence.
//
// It is not proof: a wording that differs only where no byte survived cannot be
// noticed. The more differences are visible, the more of those to expect.
class LossySourceMatch {
public:
    static SourceMatch apply(const LossyRecovery& recovery, const QString& found, const Cancellation& cancel = {});
    // The found text with full-width punctuation around Chinese, curly quotes,
    // no blank lines and the given line ends: the usual differences of a web copy.
    static QString normalised(const QString& found, bool crlf);
    // Chinese phrases whose bytes all survived, to search for the original with:
    // the most telling first, different ones, at most limit. No guessed
    // character, nothing that may be misread, and no digits or Latin text (addresses, numbers, paths).
    static QStringList searchPhrases(const LossyRecovery& recovery, int limit);
};
}
