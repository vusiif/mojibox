#include "RepairKeeper.h"
#include "MojibakeAi.h"
#include "services/AppSettings.h"
#include <utility>
namespace {
constexpr int TitleCharacters = 60;
constexpr int ArrivingInterval = 5000;  // ms
}
RepairKeeper::RepairKeeper(MojibakeAi* ai, RepairHistory* history, AppSettings* settings, std::function<QString()> path, QObject* parent)
    : QObject(parent), m_ai(ai), m_history(history), m_settings(settings), m_path(std::move(path)) {
    connect(ai, &MojibakeAi::changed, this, &RepairKeeper::update);
    connect(ai, &MojibakeAi::aboutToReset, this, [this] {
        if (saves() && (m_ai->workRevision() != m_revision || m_ai->writtenRevision() != m_written)) save();
        if (!m_restoring) { m_summary = {}; m_revision = 0; m_wasBusy = false; }
    });
    if (settings) connect(settings, &AppSettings::repairHistoryChanged, this, &RepairKeeper::update);
}
bool RepairKeeper::saves() const { return !m_restoring && m_settings && m_settings->keepsRepairHistory() && m_history->usable() && m_ai->hasWork(); }
void RepairKeeper::update() {
    if (!saves()) return;
    // The end of a run can change which sections failed without changing the text.
    const bool ended = m_wasBusy && !m_ai->busy();
    m_wasBusy = m_ai->busy();
    // An answer that is still arriving is written now and then, a checked one at once.
    const bool arriving = m_ai->writtenRevision() != m_written && (!m_sinceSaved.isValid() || m_sinceSaved.hasExpired(ArrivingInterval));
    if (m_ai->workRevision() != m_revision || ended || arriving) save();
}
void RepairKeeper::save() {
    m_revision = m_ai->workRevision(); m_written = m_ai->writtenRevision();
    m_sinceSaved.start();
    const auto now = QDateTime::currentDateTime();
    if (m_summary.id.isEmpty()) { m_summary.id = RepairHistory::newId(); m_summary.created = now; }
    m_summary.updated = now;
    m_summary.title = m_ai->displayText().left(20 * TitleCharacters).simplified().left(TitleCharacters);
    m_summary.path = m_path ? m_path() : QString();
    m_summary.done = m_ai->sectionsDone(); m_summary.needed = m_ai->sectionsNeeded();
    m_summary.complete = !m_ai->refined() || m_summary.done == m_summary.needed;
    m_summary.guess = m_ai->hasGuess();
    m_history->save({.summary = m_summary, .state = m_ai->saveState()});
}
bool RepairKeeper::stored() {
    if (saves() && m_ai->writtenRevision() != m_written) save();
    return m_revision == m_ai->workRevision() && m_history->stored(m_summary.id);
}
bool RepairKeeper::restore(const RepairRecord& record) {
    m_restoring = true;
    const bool restored = m_ai->restoreState(record.state);
    m_restoring = false;
    if (!restored) return false;
    m_summary = record.summary; m_revision = m_ai->workRevision(); m_written = m_ai->writtenRevision(); m_wasBusy = false;
    return true;
}
