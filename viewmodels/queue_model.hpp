#pragma once
#include "background.hpp"
#include "downloader.hpp"
#include <QAbstractTableModel>
#include <QStringList>
#include <QTimer>
#include <mutex>

// What is to be downloaded, one thing after another.
class QueueModel final : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Name, Progress, State, Columns };
    enum Role { PermilleRole = Qt::UserRole, StatusRole, OutputRole };     // permille: -1 when it cannot be told
    enum class Status { Waiting, Running, Done, Stopped, Failed };
    using Run = std::function<Outcome(const Job &, const Reporter &, std::stop_token)>;
    struct Entry { QString title; Job job; };

    explicit QueueModel(Run run, QObject *parent = nullptr);
    void add(std::vector<Entry> entries);           // and begins. What is waiting or running already is not added twice
    void stop();                                    // the running one; the others wait until resume()
    void resume();                                  // also those that were stopped or failed
    void again(int row);
    bool canRemove(int row) const;
    void remove(std::vector<int> rows);             // not the running one
    void clear();                                   // what is done

    bool running() const { return now_ >= 0; }
    bool halted() const { return halted_; }
    int count(Status status) const;
    bool resumable() const { return !running() && (count(Status::Waiting) || count(Status::Stopped) || count(Status::Failed)); }
    QString output(int row) const;                  // the file, once there is one
    QString summary() const;
    const QStringList &messages() const { return messages_; }

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(items_.size()); }
    int columnCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : Columns; }
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
signals:
    void changed();
    void said(const QString &line);
    void finished();                                // nothing is left to do
private:
    struct Item { QString title; Job job; Status status = Status::Waiting; QString text, output; };
    struct Live { std::mutex lock; std::string phase; uint64_t done = 0, total = 0, count = 0; };
    void next();
    void ended(const Outcome &o, Status status, const QString &why);
    void touch(int row);
    void say(const QString &line);
    void look();                                    // at how far it is
    static QString told(const Outcome &o);

    Run run_;
    std::vector<Item> items_;
    QStringList messages_;
    int now_ = -1;
    bool halted_ = false;
    std::shared_ptr<Live> live_;
    QTimer timer_;
    QString phase_;
    uint64_t done_ = 0, total_ = 0, count_ = 0, before_ = 0;
    double speed_ = 0;
    std::chrono::steady_clock::time_point at_;
    Background work_;                               // last, so that it ends first
};
