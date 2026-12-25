#include "RepairHistory.h"
#include "services/DataProtection.h"
#include <QCborValue>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QUuid>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>
namespace {
// A file is Magic, then the encrypted summary, then the encrypted and compressed
// state. The list needs only the first two.
constexpr quint32 Magic = 0x54425231;  // "TBR1"
constexpr auto Suffix = ".repair";
constexpr qint64 MaxSummaryBytes = 1024 * 1024;
QString description() { return QStringLiteral("Toolbox repair history"); }
QCborMap summaryMap(const RepairSummary& s) {
    return {{QStringLiteral("created"), s.created.toMSecsSinceEpoch()}, {QStringLiteral("updated"), s.updated.toMSecsSinceEpoch()},
            {QStringLiteral("title"), s.title}, {QStringLiteral("path"), s.path}, {QStringLiteral("done"), s.done},
            {QStringLiteral("needed"), s.needed}, {QStringLiteral("complete"), s.complete}, {QStringLiteral("guess"), s.guess}};
}
QByteArray readBlock(QFile& file, const qint64 limit) {
    QDataStream in(&file);
    quint32 size = 0;
    in >> size;
    if (in.status() != QDataStream::Ok || size > limit || size > file.bytesAvailable()) return {};
    return protection::unprotect(file.read(size));
}
RepairSummary readSummary(QFile& file) {
    const QFileInfo info(file);
    RepairSummary s;
    s.id = info.completeBaseName(); s.bytes = info.size(); s.readable = false;
    s.created = s.updated = info.lastModified();
    if (!file.open(QIODevice::ReadOnly)) return s;
    quint32 magic = 0;
    QDataStream(&file) >> magic;
    if (magic != Magic) return s;
    QCborParserError error;
    const auto map = QCborValue::fromCbor(readBlock(file, MaxSummaryBytes), &error).toMap();
    if (error.error != QCborError::NoError || map.isEmpty()) return s;
    s.created = QDateTime::fromMSecsSinceEpoch(map[QStringLiteral("created")].toInteger());
    s.updated = QDateTime::fromMSecsSinceEpoch(map[QStringLiteral("updated")].toInteger());
    s.title = map[QStringLiteral("title")].toString(); s.path = map[QStringLiteral("path")].toString();
    s.done = static_cast<int>(map[QStringLiteral("done")].toInteger()); s.needed = static_cast<int>(map[QStringLiteral("needed")].toInteger());
    s.complete = map[QStringLiteral("complete")].toBool(); s.guess = map[QStringLiteral("guess")].toBool();
    s.readable = true;
    return s;
}
}
RepairHistory::RepairHistory(QString directory, QObject* parent) : QObject(parent), m_directory(std::move(directory)) {
    connect(&m_watcher, &QFutureWatcher<bool>::finished, this, [this] {
        if (m_writing.isEmpty()) return;  // flush() took the answer already
        written(m_watcher.result());
        writeNext();
        emit changed();
    });
}
RepairHistory::~RepairHistory() { flush(); }
bool RepairHistory::usable() const { return !m_directory.isEmpty() && protection::available(); }
QString RepairHistory::newId() {
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-")) + QUuid::createUuid().toString(QUuid::Id128).left(8);
}
QString RepairHistory::file(const QString& id) const { return QDir(m_directory).filePath(id + QLatin1String(Suffix)); }
QList<RepairSummary> RepairHistory::list() {
    flush();
    QList<RepairSummary> repairs;
    if (m_directory.isEmpty()) return repairs;
    const QDir directory(m_directory);
    for (const auto& name : directory.entryList({QLatin1Char('*') + QLatin1String(Suffix)}, QDir::Files)) {
        QFile source(directory.filePath(name));
        repairs << readSummary(source);
    }
    std::ranges::sort(repairs, std::ranges::greater{}, &RepairSummary::updated);
    return repairs;
}
std::optional<RepairRecord> RepairHistory::load(const QString& id) {
    flush();
    QFile source(file(id));
    RepairRecord record{.summary = readSummary(source), .state = {}};
    if (!record.summary.readable) return std::nullopt;
    const auto packed = readBlock(source, source.size());
    if (packed.isEmpty()) return std::nullopt;
    QCborParserError error;
    record.state = QCborValue::fromCbor(qUncompress(packed), &error).toMap();
    if (error.error != QCborError::NoError || record.state.isEmpty()) return std::nullopt;
    return record;
}
void RepairHistory::save(const RepairRecord& record) {
    if (!usable() || record.summary.id.isEmpty()) return;
    m_waiting.insert(record.summary.id, record);
    writeNext();
}
bool RepairHistory::write(const QString& path, const RepairRecord& record) {
    const auto summary = protection::protect(QCborValue(summaryMap(record.summary)).toCbor(), description());
    const auto state = protection::protect(qCompress(QCborValue(record.state).toCbor()), description());
    if (summary.isEmpty() || state.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile target(path);  // a failed write leaves the earlier version
    if (!target.open(QIODevice::WriteOnly)) return false;
    QDataStream out(&target);
    out << Magic << summary << state;  // a QByteArray is its size, then its bytes
    return out.status() == QDataStream::Ok && target.commit();
}
void RepairHistory::writeNext() {
    if (!m_writing.isEmpty() || m_waiting.isEmpty()) return;
    m_writing = m_waiting.cbegin().key();
    m_watcher.setFuture(QtConcurrent::run(&RepairHistory::write, file(m_writing), m_waiting.take(m_writing)));
}
void RepairHistory::written(const bool success) {
    if (success) m_failed.remove(m_writing); else m_failed.insert(m_writing, true);
    m_writing.clear();
}
void RepairHistory::flush() {
    if (!m_writing.isEmpty()) {
        m_watcher.waitForFinished();
        written(m_watcher.result());
    }
    while (!m_waiting.isEmpty()) {
        m_writing = m_waiting.cbegin().key();
        const auto path = file(m_writing);
        written(write(path, m_waiting.take(m_writing)));
    }
}
bool RepairHistory::stored(const QString& id) {
    if (id.isEmpty() || !usable()) return false;
    flush();
    return !m_failed.contains(id) && QFile::exists(file(id));
}
bool RepairHistory::remove(const QString& id) {
    flush();
    return !QFile::exists(file(id)) || QFile::remove(file(id));
}
int RepairHistory::clear() {
    int left = 0;
    for (const auto& repair : list()) left += !remove(repair.id);
    return left;
}
