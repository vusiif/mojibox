#include "RepairKeeper.h"
#include "MojibakeAi.h"
#include "services/AppSettings.h"
#include <utility>
namespace { constexpr int TitleCharacters = 60; }
RepairKeeper::RepairKeeper(MojibakeAi* ai, RepairHistory* history, AppSettings* settings, std::function<QString()> path, QObject* parent)
    : QObject(parent), m_ai(ai), m_history(history), m_settings(settings), m_path(std::move(path)) {
    connect(ai, &MojibakeAi::changed, this, &RepairKeeper::update);
    if (settings) connect(settings, &AppSettings::repairHistoryChanged, this, &RepairKeeper::update);
}
void RepairKeeper::update() {
    if (m_restoring) return;
    if (!m_ai->hasWork()) { m_summary = {}; m_revision = 0; m_wasBusy = false; return; }
    if (!m_settings || !m_settings->keepsRepairHistory() || !m_history->usable()) return;
    // The end of a run can change which sections failed without changing the text.
    const bool ended = m_wasBusy && !m_ai->busy();
    m_wasBusy = m_ai->busy();
    if (m_ai->workRevision() == m_revision && !ended) return;
    m_revision = m_ai->workRevision();
    const auto now = QDateTime::currentDateTime();
    if (m_summary.id.isEmpty()) { m_summary.id = RepairHistory::newId(); m_summary.created = now; }
    m_summary.updated = now;
    m_summary.title = m_ai->text().left(20 * TitleCharacters).simplified().left(TitleCharacters);
    m_summary.path = m_path ? m_path() : QString();
    m_summary.done = m_ai->sectionsDone(); m_summary.needed = m_ai->sectionsNeeded();
    m_summary.complete = !m_ai->refined() || m_summary.done == m_summary.needed;
    m_summary.guess = m_ai->hasGuess();
    m_history->save({.summary = m_summary, .state = m_ai->saveState()});
}
bool RepairKeeper::stored() const { return m_revision == m_ai->workRevision() && m_history->stored(m_summary.id); }
bool RepairKeeper::restore(const RepairRecord& record) {
    m_restoring = true;
    const bool restored = m_ai->restoreState(record.state);
    m_restoring = false;
    if (!restored) { update(); return false; }
    m_summary = record.summary; m_revision = m_ai->workRevision(); m_wasBusy = false;
    return true;
}
