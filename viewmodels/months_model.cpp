#include "months_model.hpp"
#include <QDate>
#include <QLocale>

QString grouped(uint64_t number) { return QLocale(QLocale::English).toString(qulonglong(number)); }

void MonthsModel::load() {
    if (loading_) return;
    loading_ = true;
    trouble_.clear();
    emit changed();
    work_.start([this, load = load_](std::stop_token stop) {
        std::shared_ptr<ld_catalog> got;
        QString why;
        try { got = load({}, stop); } catch (const Cancelled &) {} catch (const std::exception &e) { why = QString::fromUtf8(e.what()); }
        return [this, got, why] {
            beginResetModel();
            if (got) catalog_ = got;
            loading_ = false;
            trouble_ = why;
            endResetModel();
            emit changed();
        };
    });
}

const ld_set *MonthsModel::shown() const {
    int i = set_[group_];
    for (size_t s = 0; catalog_ && s < catalog_->count; ++s)
        if (catalog_->sets[s].group == group_ && i-- == 0) return &catalog_->sets[s];
    return nullptr;
}
QStringList MonthsModel::sets() const {
    QStringList out;
    for (size_t s = 0; catalog_ && s < catalog_->count; ++s) if (catalog_->sets[s].group == group_) out << QString::fromUtf8(catalog_->sets[s].title);
    return out;
}
void MonthsModel::showGroup(ld_group group) {
    if (group == group_) return;
    beginResetModel();
    group_ = group;
    endResetModel();
    emit changed();
}
void MonthsModel::showSet(int which) {
    if (which < 0 || which == set_[group_]) return;
    beginResetModel();
    set_[group_] = which;
    endResetModel();
    emit changed();
}

template <class Which> void MonthsModel::tick(bool on, Which which) {
    const ld_set *s = shown();
    if (!s || !s->count) return;
    for (size_t i = 0; i < s->count; ++i) if (which(s->files[i])) {
        if (on) ticked_.insert(key(*s, s->files[i])); else ticked_.remove(key(*s, s->files[i]));
    }
    emit dataChanged(index(0, Month), index(int(s->count) - 1, Month), {Qt::CheckStateRole});
    emit changed();
}
void MonthsModel::tickAll(bool on) { tick(on, [](const ld_file &) { return true; }); }
void MonthsModel::tickYear(int row, bool on) {
    const ld_set *s = shown();
    if (!s || row < 0 || size_t(row) >= s->count) return;
    const std::string year(s->files[row].month, 4);
    tick(on, [&](const ld_file &f) { return !strncmp(f.month, year.c_str(), 4); });
}
bool MonthsModel::ticked(int row) const {
    const ld_set *s = shown();
    return s && row >= 0 && size_t(row) < s->count && ticked_.contains(key(*s, s->files[row]));
}
std::vector<MonthsModel::Chosen> MonthsModel::chosen() const {
    std::vector<Chosen> out;
    for (size_t s = 0; catalog_ && s < catalog_->count; ++s) {
        const ld_set &set = catalog_->sets[s];
        if (set.group != group_) continue;
        // The oldest first
        for (size_t i = set.count; i-- > 0;) if (const ld_file &f = set.files[i]; ticked_.contains(key(set, f)))
            out.push_back({set.id, QString::fromUtf8(set.title), f.month, f.name, f.size, f.games});
    }
    return out;
}

int MonthsModel::rowCount(const QModelIndex &parent) const {
    const ld_set *s = shown();
    return parent.isValid() || !s ? 0 : int(s->count);
}
QVariant MonthsModel::data(const QModelIndex &i, int role) const {
    const ld_set *s = shown();
    if (!s || !i.isValid() || size_t(i.row()) >= s->count) return {};
    const ld_file &f = s->files[i.row()];
    if (role == Qt::CheckStateRole && i.column() == Month) return ticked(i.row()) ? Qt::Checked : Qt::Unchecked;
    if (role == Qt::TextAlignmentRole && i.column() != Month) return QVariant(Qt::AlignRight | Qt::AlignVCenter);
    if (role != Qt::DisplayRole) return {};
    switch (i.column()) {
    case Month: return QLocale(QLocale::English).toString(QDate::fromString(QString(f.month) + "-01", Qt::ISODate), "MMMM yyyy");
    case Size: return f.size ? QString::fromStdString(sizeText(f.size)) : tr("unknown");
    case Games: return f.games ? grouped(f.games) : tr("unknown");
    }
    return {};
}
bool MonthsModel::setData(const QModelIndex &i, const QVariant &value, int role) {
    const ld_set *s = shown();
    if (!s || role != Qt::CheckStateRole || i.column() != Month || size_t(i.row()) >= s->count) return false;
    const ld_file *one = &s->files[i.row()];
    tick(value.toInt() == Qt::Checked, [&](const ld_file &f) { return &f == one; });
    return true;
}
Qt::ItemFlags MonthsModel::flags(const QModelIndex &i) const {
    return QAbstractTableModel::flags(i) | (i.isValid() && i.column() == Month ? Qt::ItemIsUserCheckable : Qt::NoItemFlags);
}
QVariant MonthsModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal) return {};
    if (role == Qt::TextAlignmentRole) return QVariant((section == Month ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter);
    if (role != Qt::DisplayRole) return {};
    return section == Month ? tr("Month") : section == Size ? tr("To download") : tr("Games");
}
