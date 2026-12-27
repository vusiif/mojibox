#pragma once
#include <QFutureWatcher>
#include <QObject>
#include <QtConcurrentRun>
#include <exception>
#include <functional>
#include <utility>

namespace image_common {

// Works off the UI thread. A newer job replaces the one before: at most one runs and one
// waits, and only the result of the newest is delivered, on the thread of the context.
// A job that throws, for lack of memory for example, delivers Result{}.
template <typename Result>
class LatestJob {
public:
    using Work = std::function<Result()>;

    LatestJob(QObject* context, std::function<void(Result)> done) : m_done(std::move(done)) {
        QObject::connect(&m_watcher, &QFutureWatcherBase::finished, context, [this] { finished(); });
    }
    ~LatestJob() {
        m_watcher.disconnect();
        m_watcher.waitForFinished();
    }
    LatestJob(const LatestJob&) = delete;
    LatestJob& operator=(const LatestJob&) = delete;

    void run(Work work) {
        m_wanted = true;
        if (m_active) m_next = std::move(work);
        else start(std::move(work));
    }
    // The result is not needed any more.
    void drop() {
        m_wanted = false;
        m_next = nullptr;
    }
    bool busy() const { return m_wanted; }

private:
    void start(Work work) {
        m_active = true;
        m_watcher.setFuture(QtConcurrent::run([work = std::move(work)]() -> Result {
            try {
                return work();
            } catch (const std::exception&) {
                return Result{};
            }
        }));
    }
    void finished() {
        m_active = false;
        if (m_next) {
            start(std::exchange(m_next, nullptr));
        } else if (m_wanted) {
            m_wanted = false;
            m_done(m_watcher.result());
        }
    }

    QFutureWatcher<Result> m_watcher;
    std::function<void(Result)> m_done;
    Work m_next;
    bool m_active = false;
    bool m_wanted = false;
};

} // namespace image_common
