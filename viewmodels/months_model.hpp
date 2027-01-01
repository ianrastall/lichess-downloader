#pragma once
#include "background.hpp"
#include "downloader.hpp"
#include <QAbstractTableModel>
#include <QSet>
#include <QStringList>

// The months the open database has, and which of them are ticked. Shows one set at a time, such as "Atomic".
class MonthsModel final : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Month, Size, Games, Columns };
    using Load = std::function<Catalog(const Reporter &, std::stop_token)>;
    struct Chosen { QString set, title, month, name; uint64_t size, games; };

    explicit MonthsModel(Load load, QObject *parent = nullptr) : QAbstractTableModel(parent), load_(std::move(load)), work_(this) {}
    void load();                                    // asks Lichess, in the background
    bool loading() const { return loading_; }
    bool loaded() const { return catalog_ != nullptr; }
    QString trouble() const { return trouble_; }

    void showGroup(ld_group group);                 // and the set of it that was shown last
    QStringList sets() const;                       // the titles of those in the group
    int set() const { return set_[group_]; }
    void showSet(int which);

    void tickAll(bool on);
    void tickYear(int row, bool on);                // the whole year of that month
    bool ticked(int row) const;
    std::vector<Chosen> chosen() const;             // in the group shown
    uint64_t puzzles() const { return catalog_ ? catalog_->puzzles : 0; }
    uint64_t evaluations() const { return catalog_ ? catalog_->evaluations : 0; }

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : Columns; }
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
signals:
    void changed();                                 // anything that is not in the rows
private:
    const ld_set *shown() const;
    static QString key(const ld_set &set, const ld_file &file) { return QString("%1/%2").arg(set.id, file.name); }
    template <class Which> void tick(bool on, Which which);

    Load load_;
    std::shared_ptr<ld_catalog> catalog_;
    ld_group group_ = LD_STANDARD;
    int set_[3] = {};
    QSet<QString> ticked_;
    bool loading_ = false;
    QString trouble_;
    Background work_;                               // last, so that it ends first
};
QString grouped(uint64_t number);                   // "121,332"
