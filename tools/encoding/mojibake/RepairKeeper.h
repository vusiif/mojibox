#pragma once
#include "RepairHistory.h"
#include <functional>
class AppSettings;
class MojibakeAi;
// Writes the AI repair of one page into the history whenever a part of it is finished,
// unless the user turned the history off.
class RepairKeeper : public QObject {
    Q_OBJECT
public:
    // path: the file that is being repaired, or nothing for pasted text.
    RepairKeeper(MojibakeAi* ai, RepairHistory* history, AppSettings* settings, std::function<QString()> path, QObject* parent);
    // Whether everything finished so far is on disk. Waits for the writing.
    bool stored() const;
    // Takes a repair up again; later progress is written to the same entry.
    bool restore(const RepairRecord& record);
private:
    void update();
    MojibakeAi* m_ai;
    RepairHistory* m_history;
    AppSettings* m_settings;
    std::function<QString()> m_path;
    RepairSummary m_summary;  // without an id until something is worth keeping
    quint64 m_revision = 0;
    bool m_wasBusy = false, m_restoring = false;
};
