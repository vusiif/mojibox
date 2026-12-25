#pragma once
#include "LossyGbkRecovery.h"
namespace mojibake {
// Punctuation that looks wrong in a finished reconstruction. Only a hint: originals have
// unpaired marks too, and where the partner belongs cannot be told from the bytes.
struct MarkSuspect {
    enum class Kind { NoPartner, Doubled, LineStart };
    Kind kind = Kind::NoPartner;
    qsizetype at = 0;           // of the mark in the text; the second one if doubled
    QChar mark, missing;        // missing: the partner, if that is the problem
    QList<qsizetype> places;    // guessed characters that the bytes let the partner replace, nearest first
};
class MarkCheck {
public:
    static constexpr int MaxPlaces = 12;
    // Those in text[begin, end) about which something can be done: the mark itself was
    // guessed, or there is a place for its partner. Works by paragraph.
    static QList<MarkSuspect> suspects(const LossyRecovery& recovery, qsizetype begin, qsizetype end);
};
}
