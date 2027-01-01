#include "queue_model.hpp"
#include "months_model.hpp"
#include <QDir>
#include <QFileInfo>
#include <QTime>
#include <algorithm>
#include <ranges>

static constexpr int MostMessages = 2000;

QueueModel::QueueModel(Run run, QObject *parent) : QAbstractTableModel(parent), run_(std::move(run)), work_(this) {
    timer_.setInterval(100);
    connect(&timer_, &QTimer::timeout, this, &QueueModel::look);
}

int QueueModel::count(Status status) const { return int(std::ranges::count(items_, status, &Item::status)); }
void QueueModel::touch(int row) { emit dataChanged(index(row, 0), index(row, Columns - 1)); }
void QueueModel::say(const QString &line) {
    const QString all = QTime::currentTime().toString("HH:mm") + "  " + line;
    messages_ << all;
    if (messages_.size() > MostMessages) messages_.removeFirst();
    emit said(all);
}

void QueueModel::add(std::vector<Entry> entries) {
    std::erase_if(entries, [&](const Entry &e) {
        return std::ranges::any_of(items_, [&](const Item &i) { return i.title == e.title && i.job == e.job && (i.status == Status::Waiting || i.status == Status::Running); });
    });
    if (!entries.empty()) {
        beginInsertRows({}, rowCount(), rowCount() + int(entries.size()) - 1);
        for (Entry &e : entries) items_.push_back({std::move(e.title), std::move(e.job), Status::Waiting, {}, {}});
        endInsertRows();
    }
    halted_ = false;
    next();
}
void QueueModel::stop() {
    if (!running()) return;
    halted_ = true;
    phase_ = tr("Stopping");
    work_.stop();
    touch(now_);
    emit changed();
}
void QueueModel::resume() {
    if (running()) return;
    for (Item &i : items_) if (i.status == Status::Stopped || i.status == Status::Failed) { i.status = Status::Waiting; i.text.clear(); }
    if (!items_.empty()) emit dataChanged(index(0, 0), index(rowCount() - 1, Columns - 1));
    halted_ = false;
    next();
}
void QueueModel::again(int row) {
    if (row < 0 || row >= rowCount() || row == now_) return;
    items_[row].status = Status::Waiting;
    items_[row].text.clear();
    touch(row);
    halted_ = false;
    next();
}
bool QueueModel::canRemove(int row) const { return row >= 0 && row < rowCount() && row != now_; }
void QueueModel::remove(std::vector<int> rows) {
    std::ranges::sort(rows, std::greater());
    const auto twice = std::ranges::unique(rows);
    rows.erase(twice.begin(), twice.end());
    for (int row : rows) {
        if (!canRemove(row)) continue;
        beginRemoveRows({}, row, row);
        items_.erase(items_.begin() + row);
        if (row < now_) --now_;
        endRemoveRows();
    }
    emit changed();
}
void QueueModel::clear() {
    std::vector<int> rows;
    for (int i = 0; i < rowCount(); ++i) if (items_[i].status == Status::Done) rows.push_back(i);
    remove(rows);
}
QString QueueModel::output(int row) const { return row >= 0 && row < rowCount() ? items_[row].output : QString(); }

void QueueModel::next() {
    if (running() || halted_) { emit changed(); return; }
    const auto it = std::ranges::find(items_, Status::Waiting, &Item::status);
    if (it == items_.end()) { emit changed(); return; }
    now_ = int(it - items_.begin());
    it->status = Status::Running;
    it->output.clear();
    phase_ = tr("Starting");
    done_ = total_ = count_ = before_ = 0;
    speed_ = 0;
    at_ = std::chrono::steady_clock::now();
    live_ = std::make_shared<Live>();
    say(tr("%1: begun").arg(it->title));
    work_.start([this, run = run_, job = it->job, live = live_](std::stop_token stop) {
        Reporter to;
        to.phase = [live](const std::string &text) { std::lock_guard hold(live->lock); live->phase = text; live->done = live->total = live->count = 0; };
        to.progress = [live](uint64_t done, uint64_t total, uint64_t count) { std::lock_guard hold(live->lock); live->done = done; live->total = total; live->count = count; };
        to.log = [this](const std::string &text) { QMetaObject::invokeMethod(this, [this, line = QString::fromStdString(text)] { say(line); }, Qt::QueuedConnection); };
        Outcome o;
        Status status = Status::Done;
        QString why;
        try { o = run(job, to, stop); }
        catch (const Cancelled &) { status = Status::Stopped; }
        catch (const std::exception &e) { status = Status::Failed; why = QString::fromUtf8(e.what()); }
        // An export that was stopped keeps what had arrived.
        if (status == Status::Done && !o.stopped.empty() && stop.stop_requested()) status = Status::Stopped;
        return [this, o, status, why] { ended(o, status, why); };
    });
    timer_.start();
    touch(now_);
    emit changed();
}

QString QueueModel::told(const Outcome &o) {
    const QString unit = QString::fromStdString(o.unit);
    QString text = o.output.empty() && o.read ? tr("None of %1 %2 passed the filter").arg(grouped(o.read), unit)
        : o.filtered ? tr("%1 of %2 %3").arg(grouped(o.count), grouped(o.read), unit)
        : o.count ? tr("%1 %2").arg(grouped(o.count), unit)
        : o.alreadyHere ? tr("Was here already") : tr("Done");
    if (!o.output.empty() && o.size) text += "  ·  " + QString::fromStdString(sizeText(o.size));
    if (o.checked == Outcome::Checked::Yes) text += tr("  ·  checksum right");
    if (!o.stopped.empty()) text += tr("  ·  not complete: %1").arg(QString::fromStdString(o.stopped));
    return text;
}
void QueueModel::ended(const Outcome &o, Status status, const QString &why) {
    timer_.stop();
    const int row = now_;
    now_ = -1;
    Item &i = items_[row];
    i.status = status;
    i.output = QString::fromStdString(o.output);
    i.text = status == Status::Failed ? why : status == Status::Stopped && o.output.empty() ? tr("Stopped. It goes on from there when resumed.") : told(o);
    // An export cannot go on, only begin again.
    if (status == Status::Stopped && o.output.empty() && !std::holds_alternative<DatabaseJob>(i.job)) i.text = tr("Stopped");
    say(tr("%1: %2").arg(i.title, i.text) + (i.output.isEmpty() ? QString() : "  →  " + QDir::toNativeSeparators(i.output)));
    touch(row);
    next();
    if (!running()) emit finished();
}
void QueueModel::look() {
    if (now_ < 0) return;
    {
        std::lock_guard hold(live_->lock);
        const QString phase = QString::fromStdString(live_->phase);
        if (!halted_ && !phase.isEmpty() && phase != phase_) { phase_ = phase; before_ = live_->done; speed_ = 0; at_ = std::chrono::steady_clock::now(); }
        done_ = live_->done;
        total_ = live_->total;
        count_ = live_->count;
    }
    const auto time = std::chrono::steady_clock::now();
    if (const double s = std::chrono::duration<double>(time - at_).count(); s >= 1) {
        // What was there from before does not count as speed.
        const double now = done_ > before_ ? double(done_ - before_) / s : 0;
        speed_ = speed_ > 0 ? speed_ * .7 + now * .3 : before_ ? now : 0;
        before_ = done_;
        at_ = time;
    }
    touch(now_);
    emit changed();
}
QString QueueModel::summary() const {
    const int waiting = count(Status::Waiting), failed = count(Status::Failed), done = count(Status::Done);
    if (items_.empty()) return tr("Nothing to download yet");
    QStringList parts;
    if (running()) parts << tr("1 running");
    if (waiting) parts << tr("%1 waiting").arg(waiting);
    if (done) parts << tr("%1 done").arg(done);
    if (const int n = count(Status::Stopped)) parts << tr("%1 stopped").arg(n);
    if (failed) parts << tr("%1 failed").arg(failed);
    return parts.join("  ·  ");
}

static QString timeText(double seconds) {
    const int minutes = int(seconds / 60 + .5);
    return seconds < 90 ? QueueModel::tr("about a minute left") : minutes < 90 ? QueueModel::tr("%1 minutes left").arg(minutes) : QueueModel::tr("%1 hours left").arg(seconds / 3600, 0, 'f', 1);
}
QVariant QueueModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= rowCount()) return {};
    const Item &i = items_[index.row()];
    const bool now = index.row() == now_;
    const int permille = i.status == Status::Done ? 1000 : !now ? 0 : total_ ? int(double(std::min(done_, total_)) / double(total_) * 1000) : -1;
    switch (role) {
    case PermilleRole: return permille;
    case StatusRole: return int(i.status);
    case OutputRole: return i.output;
    case Qt::ToolTipRole: return index.column() == Name ? i.title : data(index, Qt::DisplayRole);
    case Qt::DisplayRole: break;
    default: return {};
    }
    if (index.column() == Name) return i.title;
    if (index.column() == Progress) return i.status == Status::Waiting ? QString() : permille < 0 ? tr("…") : tr("%1 %").arg(permille / 10);
    if (!now) return i.status == Status::Waiting ? tr("Waiting") : i.status == Status::Failed ? tr("Failed: %1").arg(i.text) : i.text;
    QStringList parts{phase_};
    const bool games = std::holds_alternative<ExportJob>(i.job);
    if (!games && total_ > 1000) parts << tr("%1 of %2").arg(QString::fromStdString(sizeText(done_)), QString::fromStdString(sizeText(total_)));
    if (count_) parts << tr("%1 so far").arg(grouped(count_));
    if (!games && speed_ > 1000) {
        parts << tr("%1/s").arg(QString::fromStdString(sizeText(uint64_t(speed_))));
        if (total_ > done_) parts << timeText(double(total_ - done_) / speed_);
    }
    return parts.join("  ·  ");
}
QVariant QueueModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal) return {};
    if (role == Qt::TextAlignmentRole) return QVariant(Qt::AlignLeft | Qt::AlignVCenter);
    if (role != Qt::DisplayRole) return {};
    return section == Name ? tr("Download") : section == Progress ? tr("Progress") : tr("State");
}
