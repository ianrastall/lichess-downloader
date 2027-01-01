#pragma once
#include <QObject>
#include <thread>
#include <utility>

// One piece of work at a time away from the UI thread. The work returns what is to be done with its result,
// which then happens on the thread of `home`. Going away stops the work and waits for it.
class Background {
public:
    explicit Background(QObject *home) : home_(home) {}
    template <class Work> void start(Work work) {
        thread_ = std::jthread();
        thread_ = std::jthread([home = home_, work = std::move(work)](std::stop_token stop) mutable {
            QMetaObject::invokeMethod(home, work(stop), Qt::QueuedConnection);
        });
    }
    void stop() { thread_.request_stop(); }
private:
    QObject *home_;
    std::jthread thread_;
};
