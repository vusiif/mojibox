#include "MarkCheck.h"
#include <algorithm>
#include <cstdlib>
using namespace mojibake;
namespace {
constexpr QStringView Opening = u"“‘《〈（【「『〔", Closing = u"”’》〉）】」』〕";
// Paired with their full-width relatives, but never reported: they have other uses.
QChar wide(const QChar c) { return c == u'(' ? QChar(u'（') : c == u')' ? QChar(u'）') : c; }
struct Mark { qsizetype at; QChar mark; };
struct Line {
    qsizetype begin = 0, end = 0;
    QList<Mark> open, stray;                    // without a partner: opening and closing marks
    QHash<qsizetype, qsizetype> from, to;       // where the partner would have to stand
};
// 1） and 一） number a list.
bool numbers(const QString& text, const qsizetype begin, const qsizetype at) {
    auto i = at;
    while (i > begin && at - i < 3 && text[i - 1].isLetterOrNumber()) --i;
    return i < at && (i == begin || text[i - 1].isSpace() || text[i - 1].isPunct());
}
Line readLine(const QString& text, const qsizetype begin, const qsizetype end) {
    Line line{.begin = begin, .end = end, .open = {}, .stray = {}, .from = {}, .to = {}};
    auto free = begin;  // after the last closing mark
    const auto leave = [&](const Mark& m, const qsizetype until) { line.open << m; line.from[m.at] = m.at + 1; line.to[m.at] = until; };
    QList<Mark> stack;
    for (auto i = begin; i < end; ++i) {
        const auto c = wide(text[i]);
        if (Opening.contains(c)) {
            // A quotation in a quotation uses the other marks.
            if (!stack.isEmpty() && stack.last().mark == c && (c == u'“' || c == u'‘')) leave(stack.takeLast(), i);
            stack << Mark{i, c};
        } else if (const auto kind = Closing.indexOf(c); kind >= 0) {
            auto k = stack.size() - 1;
            while (k >= 0 && stack[k].mark != Opening[kind]) --k;
            if (k >= 0) {
                for (auto j = k + 1; j < stack.size(); ++j) leave(stack[j], i);
                stack.resize(k);
            } else if (!(c == u'）' && numbers(text, begin, i))) { line.stray << Mark{i, c}; line.from[i] = free; line.to[i] = i; }
            free = i + 1;
        }
    }
    for (const auto& m : stack) leave(m, end);
    return line;
}
}
QList<MarkSuspect> MarkCheck::suspects(const LossyRecovery& r, const qsizetype begin, const qsizetype end) {
    const auto& text = r.text;
    const auto marks = LossyGbkRecovery::shownEvidence(r);
    const auto evidence = [&](const qsizetype i) { return static_cast<CharEvidence>(marks[i]); };
    const auto firm = [&](const qsizetype i) { return evidence(i) == CharEvidence::Exact; };
    QList<Line> lines;
    for (auto at = begin > 0 ? text.lastIndexOf(u'\n', begin - 1) + 1 : qsizetype{0}; at < end;) {
        auto stop = text.indexOf(u'\n', at);
        if (stop < 0) stop = text.size();
        lines << readLine(text, at, stop);
        at = stop + 1;
    }
    // Text with fixed line breaks: a pair may be on two lines.
    for (qsizetype l = 0; l + 1 < lines.size(); ++l) {
        auto &open = lines[l].open, &stray = lines[l + 1].stray;
        while (!open.isEmpty() && !stray.isEmpty() && Opening.indexOf(open.last().mark) == Closing.indexOf(stray.first().mark)) { open.removeLast(); stray.removeFirst(); }
    }
    QList<MarkSuspect> found;
    const auto partner = [&](const Mark& m, const QChar missing, const qsizetype from, const qsizetype to) {
        if (m.at < begin || m.at >= end || text[m.at] != m.mark) return;
        MarkSuspect s{.kind = MarkSuspect::Kind::NoPartner, .at = m.at, .mark = m.mark, .missing = missing, .places = {}};
        for (auto i = std::max(from, begin); i < std::min(to, end); ++i) {
            const auto c = wide(text[i]);
            if (firm(i) || evidence(i) == CharEvidence::Unknown || Opening.contains(c) || Closing.contains(c)) continue;
            bool fits = false;
            if (static_cast<CharEvidence>(r.evidence[i]) != CharEvidence::Exact) fits = LossyGbkRecovery::fits(r, i, i + 1, missing);
            else { auto trial = r; fits = LossyGbkRecovery::replaceSpan(trial, i, i + 1, missing, r.evidence[i]); }
            if (fits) s.places << i;
        }
        if (firm(m.at) && s.places.isEmpty()) return;
        std::ranges::stable_sort(s.places, {}, [&](const qsizetype i) { return std::abs(i - m.at); });
        if (s.places.size() > MaxPlaces) s.places.resize(MaxPlaces);
        found << s;
    };
    for (qsizetype l = 0; l < lines.size(); ++l) {
        const auto& line = lines[l];
        for (const auto& m : line.stray) partner(m, Opening[Closing.indexOf(m.mark)], line.from[m.at], line.to[m.at]);
        for (const auto& m : line.open) {
            if (line.to[m.at] >= end && line.end > end) continue;  // the rest of the paragraph comes later
            // A quotation of several paragraphs opens each of them and closes once.
            auto next = line.end;
            while (next < text.size() && text[next].isSpace()) ++next;
            if (line.to[m.at] == line.end && next < text.size() && text[next] == m.mark && (m.mark == u'“' || m.mark == u'‘' || m.mark == u'「' || m.mark == u'『')) continue;
            partner(m, Closing[Opening.indexOf(m.mark)], line.from[m.at], line.to[m.at]);
        }
        bool start = true;
        for (auto i = line.begin; i < line.end; ++i) {
            const auto c = text[i];
            if (c.isSpace()) continue;
            const bool first = std::exchange(start, false);
            if (i < begin || i >= end || !QStringView(u"，、。；：？！").contains(c)) continue;
            if (first) {
                // Unless the line was only broken there.
                auto last = line.begin - 1;
                while (last >= 0 && text[last].isSpace()) --last;
                const bool paragraph = last < 0 || QStringView(u"。！？…：；”’」』").contains(text[last])
                                       || QStringView(text).mid(last + 1, line.begin - last - 1).count(u'\n') > 1;
                if (!firm(i) && paragraph) found << MarkSuspect{.kind = MarkSuspect::Kind::LineStart, .at = i, .mark = c, .missing = {}, .places = {}};
                continue;
            }
            // ！！ and ？！ are wanted, and 。。。 stands for an ellipsis.
            const auto before = text[i - 1];
            if (!QStringView(u"，、。；：").contains(before) || (firm(i) && firm(i - 1))) continue;
            if (before == u'。' && c == u'。' && ((i + 1 < line.end && text[i + 1] == u'。') || (i - 2 >= line.begin && text[i - 2] == u'。'))) continue;
            found << MarkSuspect{.kind = MarkSuspect::Kind::Doubled, .at = i, .mark = c, .missing = {}, .places = {}};
        }
    }
    std::ranges::sort(found, {}, &MarkSuspect::at);
    return found;
}
