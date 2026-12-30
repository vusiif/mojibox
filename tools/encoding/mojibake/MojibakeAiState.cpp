// The part of MojibakeAi that writes a repair down and takes it up again (RepairHistory).
#include "MojibakeAi.h"
#include <QCborArray>
#include <algorithm>
using namespace mojibake;
namespace {
constexpr int StateVersion = 1;
// UTF-16 as it is: damaged text may hold what UTF-8 cannot, such as lone surrogates.
QByteArray raw(const QString& text) { return {reinterpret_cast<const char*>(text.utf16()), text.size() * 2}; }
QString unraw(const QCborValue& value) {
    const auto bytes = value.toByteArray();
    QString s(bytes.size() / 2, Qt::Uninitialized);
    std::copy_n(bytes.constData(), s.size() * 2, reinterpret_cast<char*>(s.data()));
    return s;
}
int number(const QCborMap& map, const char* key) { return static_cast<int>(map[QLatin1String(key)].toInteger()); }
qsizetype position(const QCborMap& map, const char* key) { return static_cast<qsizetype>(map[QLatin1String(key)].toInteger(-1)); }
QCborMap pack(const LossyRecovery& r) {
    QCborArray spans, doubtful;
    for (const auto& s : r.spans) for (const auto at : {s.damagedBegin, s.damagedEnd, s.textBegin, s.textEnd}) spans.append(qint64(at));
    for (const auto at : r.doubtful) doubtful.append(qint64(at));
    QCborMap map{{QStringLiteral("source"), raw(r.source)}, {QStringLiteral("text"), raw(r.text)}, {QStringLiteral("evidence"), r.evidence},
            {QStringLiteral("bytes"), r.bytes}, {QStringLiteral("spans"), spans}, {QStringLiteral("doubtful"), doubtful},
            {QStringLiteral("rejected"), r.guideRejected}, {QStringLiteral("perByte"), r.replacement == Utf8Replacement::PerByte}};
    if (!r.guessed.isEmpty()) map.insert(QStringLiteral("guessed"), r.guessed);
    return map;
}
// Null unless the text still reproduces the damaged text it belongs to.
std::shared_ptr<LossyRecovery> unpack(const QCborValue& value) {
    const auto map = value.toMap();
    auto r = std::make_shared<LossyRecovery>();
    r->source = unraw(map[QStringLiteral("source")]); r->text = unraw(map[QStringLiteral("text")]);
    r->evidence = map[QStringLiteral("evidence")].toByteArray(); r->bytes = map[QStringLiteral("bytes")].toByteArray();
    r->guideRejected = number(map, "rejected");
    // Repairs kept by version 0.5.0 and earlier do not have it.
    if (auto guessed = map[QStringLiteral("guessed")].toByteArray(); guessed.size() == r->text.size()) r->guessed = std::move(guessed);
    r->replacement = map[QStringLiteral("perByte")].toBool() ? Utf8Replacement::PerByte : Utf8Replacement::MaximalSubpart;
    const auto spans = map[QStringLiteral("spans")].toArray();
    if (r->text.isEmpty() || r->evidence.size() != r->text.size() || spans.size() % 4) return nullptr;
    qsizetype size = 0;
    for (const auto c : r->text) size += c.unicode() < 0x80 ? 1 : 2;
    if (size != r->bytes.size() || LossyGbkRecovery::lossyUtf8(r->bytes, r->replacement) != r->source) return nullptr;
    const auto inside = [](const qsizetype begin, const qsizetype end, const qsizetype limit) { return begin >= 0 && begin <= end && end <= limit; };
    for (qsizetype i = 0; i < spans.size(); i += 4) {
        const LossySpan s{.damagedBegin = static_cast<qsizetype>(spans[i].toInteger()), .damagedEnd = static_cast<qsizetype>(spans[i + 1].toInteger()),
                          .textBegin = static_cast<qsizetype>(spans[i + 2].toInteger()), .textEnd = static_cast<qsizetype>(spans[i + 3].toInteger())};
        if (!inside(s.damagedBegin, s.damagedEnd, r->source.size()) || !inside(s.textBegin, s.textEnd, r->text.size())) return nullptr;
        r->spans << s;
    }
    for (const auto& at : map[QStringLiteral("doubtful")].toArray()) {
        if (at.toInteger() < 0 || at.toInteger() >= r->source.size()) return nullptr;
        r->doubtful << static_cast<qsizetype>(at.toInteger());
    }
    r->count(); r->success = true;
    return r;
}
}
bool MojibakeAi::hasWork() const {
    if (!m_refining) return hasResult();
    return m_guess || std::ranges::any_of(m_chunks, [](const Chunk& c) { return c.state == Chunk::Done || !c.replies.empty() || c.partial || (c.state == Chunk::Running && c.draft && c.draft->evidence.contains(DraftMark)); });
}
QCborMap MojibakeAi::saveState() const {
    if (!hasWork()) return {};
    QCborMap state{{QStringLiteral("version"), StateVersion}, {QStringLiteral("refined"), m_refining}};
    if (!m_refining) {
        state.insert(QStringLiteral("source"), raw(m_original)); state.insert(QStringLiteral("text"), raw(m_text));
        state.insert(QStringLiteral("reason"), m_reply.reason); state.insert(QStringLiteral("confidence"), m_reply.confidence);
        state.insert(QStringLiteral("status"), m_reply.status); state.insert(QStringLiteral("guesses"), QCborArray::fromStringList(m_reply.guesses));
        state.insert(QStringLiteral("candidate"), m_reply.selectedCandidate);
        return state;
    }
    state.insert(QStringLiteral("mode"), static_cast<int>(m_mode)); state.insert(QStringLiteral("attempts"), m_attempts);
    state.insert(QStringLiteral("local"), pack(*m_local));
    QCborArray chunks;
    for (const auto& c : m_chunks) {
        QCborMap chunk{{QStringLiteral("damagedBegin"), qint64(c.damagedBegin)}, {QStringLiteral("damagedEnd"), qint64(c.damagedEnd)},
                       {QStringLiteral("textBegin"), qint64(c.textBegin)}, {QStringLiteral("textEnd"), qint64(c.textEnd)},
                       {QStringLiteral("needed"), c.needed}, {QStringLiteral("failed"), c.state == Chunk::Failed}, {QStringLiteral("depth"), c.splitDepth}};
        if (c.state == Chunk::Done && c.result) {
            chunk.insert(QStringLiteral("result"), pack(*c.result)); chunk.insert(QStringLiteral("guide"), raw(c.lastGuide));
            chunk.insert(QStringLiteral("answered"), c.answered); chunk.insert(QStringLiteral("wrongLength"), c.wrongLength);
            chunk.insert(QStringLiteral("limited"), c.outputLimited); chunk.insert(QStringLiteral("voted"), c.voted);
        } else if (!c.replies.empty()) {
            QCborArray replies;
            for (const auto& reply : c.replies) replies.append(pack(reply));
            chunk.insert(QStringLiteral("replies"), replies); chunk.insert(QStringLiteral("guide"), raw(c.lastGuide));
        }
        if (c.state != Chunk::Done) if (const auto partial = partialOf(c)) chunk.insert(QStringLiteral("partial"), pack(*partial));
        chunks.append(chunk);
    }
    state.insert(QStringLiteral("chunks"), chunks);
    if (m_guess) {
        QCborArray unread;
        for (const auto at : m_guessUnread) unread.append(qint64(at));
        state.insert(QStringLiteral("guess"), QCborMap{{QStringLiteral("result"), pack(*m_guess)}, {QStringLiteral("current"), m_guessBase == m_revision},
            {QStringLiteral("checked"), qint64(m_guessChecked)}, {QStringLiteral("filled"), m_guessFilled}, {QStringLiteral("local"), m_guessLocal},
            {QStringLiteral("total"), m_guessTotal}, {QStringLiteral("changed"), m_guessChanged}, {QStringLiteral("unread"), unread}});
    }
    return state;
}
QString MojibakeAi::savedSource(const QCborMap& state) {
    return unraw((state[QStringLiteral("refined")].toBool() ? state[QStringLiteral("local")].toMap() : state)[QStringLiteral("source")]);
}
bool MojibakeAi::restoreState(const QCborMap& state) {
    if (m_busy || number(state, "version") != StateVersion) return false;
    if (!state[QStringLiteral("refined")].toBool()) {
        const auto suggested = unraw(state[QStringLiteral("text")]);
        const auto original = unraw(state[QStringLiteral("source")]);
        if (suggested.isEmpty() || original.isEmpty()) return false;
        reset();
        m_original = original; m_text = suggested;
        m_reply = {.text = suggested, .reason = state[QStringLiteral("reason")].toString(), .confidence = state[QStringLiteral("confidence")].toString(),
                   .status = state[QStringLiteral("status")].toString(), .guesses = {}, .selectedCandidate = number(state, "candidate")};
        for (const auto& guess : state[QStringLiteral("guesses")].toArray()) m_reply.guesses << guess.toString();
        ++m_revision;
        m_status = tr("AI suggestion received. Verify the text and any inferred characters.");
        emit changed();
        return true;
    }
    const auto local = unpack(state[QStringLiteral("local")]);
    const int mode = number(state, "mode");
    if (!local || mode < 0 || mode > static_cast<int>(RefinementMode::WholeSection)) return false;
    std::vector<Chunk> chunks;
    for (const auto& value : state[QStringLiteral("chunks")].toArray()) {
        const auto map = value.toMap();
        Chunk c{.damagedBegin = position(map, "damagedBegin"), .damagedEnd = position(map, "damagedEnd"),
                .textBegin = position(map, "textBegin"), .textEnd = position(map, "textEnd")};
        if (c.damagedBegin < 0 || c.damagedBegin > c.damagedEnd || c.damagedEnd > local->source.size()
            || c.textBegin < 0 || c.textBegin > c.textEnd || c.textEnd > local->text.size()) return false;
        c.needed = map[QStringLiteral("needed")].toBool(); c.splitDepth = number(map, "depth");
        c.lastGuide = unraw(map[QStringLiteral("guide")]);
        const auto fits = [&](const std::shared_ptr<LossyRecovery>& r) { return r && r->source == QStringView(local->source).mid(c.damagedBegin, c.damagedEnd - c.damagedBegin); };
        if (map.contains(QStringLiteral("result"))) {
            const auto result = unpack(map[QStringLiteral("result")]);
            if (!fits(result)) return false;
            c.result = *result; c.state = Chunk::Done;
            c.answered = number(map, "answered"); c.wrongLength = number(map, "wrongLength");
            c.outputLimited = map[QStringLiteral("limited")].toBool(); c.voted = number(map, "voted");
        } else {
            for (const auto& reply : map[QStringLiteral("replies")].toArray()) {
                const auto r = unpack(reply);
                if (!fits(r)) return false;
                c.replies.push_back(*r);
            }
            if (map.contains(QStringLiteral("partial"))) {
                const auto partial = unpack(map[QStringLiteral("partial")]);
                if (!fits(partial) || partial->text.size() != c.textEnd - c.textBegin) return false;
                c.partial = *partial;
            }
            if (map[QStringLiteral("failed")].toBool()) c.state = Chunk::Failed;
            else suspendChunk(c);
        }
        c.units = LossyGbkRecovery::repairUnits(*local, c.textBegin, c.textEnd, UnitCharacters);
        chunks.push_back(std::move(c));
    }
    // The sections must cover the text, each once.
    std::vector<std::pair<qsizetype, qsizetype>> order;
    for (const auto& c : chunks) order.emplace_back(c.textBegin, c.textEnd);
    std::ranges::sort(order);
    qsizetype at = 0;
    for (const auto& [begin, end] : order) { if (begin != at) return false; at = end; }
    if (at != local->text.size()) return false;

    reset();
    m_mode = static_cast<RefinementMode>(mode); m_attempts = std::clamp(number(state, "attempts"), 1, MaxAttempts);
    m_estimateCache = {};
    m_refining = true; m_local = local; m_chunks = std::move(chunks);
    m_glossary = LossyGbkRecovery::glossary(*local, GlossaryCharacters);
    for (const auto& c : m_chunks) { m_needed += c.needed; m_done += c.state == Chunk::Done; m_failed += c.state == Chunk::Failed; }
    rebuild();
    if (!recovery()) { reset(); return false; }
    m_cancelled = refinementIncomplete();
    m_status = refinementSummary();
    if (const auto saved = state[QStringLiteral("guess")].toMap(); !saved.isEmpty()) {
        if (const auto guess = unpack(saved[QStringLiteral("result")]); guess && guess->source == local->source) {
            m_guess = guess; ++m_guessRevision;
            m_guessBase = saved[QStringLiteral("current")].toBool() ? m_revision : m_revision - 1;
            m_guessChecked = std::clamp<qsizetype>(position(saved, "checked"), 0, guess->text.size());
            for (const auto& at : saved[QStringLiteral("unread")].toArray()) m_guessUnread << static_cast<qsizetype>(at.toInteger(-1));
            m_guessFilled = number(saved, "filled"); m_guessLocal = number(saved, "local");
            m_guessTotal = number(saved, "total"); m_guessChanged = number(saved, "changed");
        }
    }
    emit changed();
    return true;
}
