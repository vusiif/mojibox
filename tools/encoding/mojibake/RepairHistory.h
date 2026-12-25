#pragma once
#include <QCborMap>
#include <QDateTime>
#include <QFutureWatcher>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <optional>
// What the list shows about one AI repair.
struct RepairSummary {
    QString id;
    QDateTime created, updated;
    QString title;       // the first words of the result
    QString path;        // of the file it came from; empty for pasted text
    int done = 0, needed = 0;  // sections; needed is 0 for a suggestion
    bool complete = false;     // no section is left to ask for
    bool guess = false;        // with a deep guess
    qint64 bytes = 0;          // on disk
    bool readable = true;      // false: damaged, or encrypted for another Windows account
};
struct RepairRecord {
    RepairSummary summary;
    QCborMap state;  // MojibakeAi::saveState()
};
// AI repairs kept on this computer so that closing the window does not lose what was
// paid for. One file per repair, encrypted for the current Windows account. It never
// holds API keys, and nothing is deleted unless the user asks for it.
class RepairHistory : public QObject {
    Q_OBJECT
public:
    explicit RepairHistory(QString directory, QObject* parent = nullptr);
    ~RepairHistory() override;  // finishes writing
    bool usable() const;
    static QString newId();
    // Newest first, with the files that cannot be read.
    QList<RepairSummary> list();
    std::optional<RepairRecord> load(const QString& id);
    // Written in the background; of several versions of one repair only the last is.
    void save(const RepairRecord& record);
    // Waits until everything is written. Whether that repair is on disk in its last version.
    bool stored(const QString& id);
    bool remove(const QString& id);
    // The number of repairs that could not be deleted.
    int clear();
signals:
    void changed();  // a repair was written
private:
    void writeNext();
    void flush();
    void written(bool success);
    QString file(const QString& id) const;
    static bool write(const QString& path, const RepairRecord& record);
    QString m_directory, m_writing;
    QHash<QString, RepairRecord> m_waiting;
    QHash<QString, bool> m_failed;
    QFutureWatcher<bool> m_watcher;
};
