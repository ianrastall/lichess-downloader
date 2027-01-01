#pragma once
#include "months_model.hpp"
#include "queue_model.hpp"
#include "settings.hpp"
#include "token_store.hpp"
#include <QDate>

enum class Source { Games, Standard, Variants, Broadcasts, Puzzles, Evaluations, Openings };
inline constexpr int Sources = 7;

// Everything the user can set. The window shows it and changes it, and nothing else holds a copy.
struct Choices {
    Source source = Source::Games;
    Filter filter;
    ExportJob games;                                // without folder, filter and dates, which are here
    QDate from, to;                                 // both days included; invalid for no limit
    PuzzleChoice puzzles;
    ld_eval_options evaluations{};
    OpeningsJob openings;
    QString folder;
    bool verify = true, unpack = false, keepPacked = true, rememberToken = false;
};

// What to download, and whether that makes sense.
class DownloadModel final : public QObject {
    Q_OBJECT
public:
    struct Service {
        MonthsModel::Load catalog;
        QueueModel::Run run;
        std::function<std::string(const std::string &, std::stop_token)> account;
        std::string database = "https://database.lichess.org";
        TokenStore token;
    };
    DownloadModel(Service service, Settings &settings, QObject *parent = nullptr);
    ~DownloadModel() override { keepToken(); }

    const Choices &now() const { return now_; }
    template <class Change> void change(Change how) { how(now_); changedChoice(); }

    MonthsModel &months() { return months_; }
    QueueModel &queue() { return queue_; }

    static QString title(Source source);
    static QString about(Source source);
    static QString kindTitle(ld_kind kind);
    static QString idTitle(ld_kind kind);           // what to enter for it; empty for nothing
    static QString idExample(ld_kind kind);
    bool fromDatabase() const { return now_.source != Source::Games && now_.source != Source::Openings; }
    bool manyGames() const;                         // a kind that Lichess also sends as NDJSON
    bool filterApplies() const;
    bool makesFile() const;                         // besides the packed one
    Filter filter() const;                          // as it applies to the source
    QString filterText() const;                     // in words
    QString summary() const;                        // what would be downloaded
    QString problem() const;                        // why it cannot be; empty if it can
    std::vector<QueueModel::Entry> jobs() const;
    bool download();                                // puts them into the queue

    void checkToken();
    QString tokenText() const { return tokenText_; }
    void clearFilter();
signals:
    void changed();
    void tokenChecked();
private:
    void changedChoice();
    void load();
    void save();
    void keepToken();
    void measure();                                 // the room in the folder
    ExportJob wanted() const;

    Service service_;
    Settings &settings_;
    Choices now_;
    std::string savedToken_, checkedToken_;
    QString tokenText_, measured_;
    uint64_t free_ = UINT64_MAX;
    MonthsModel months_;
    QueueModel queue_;
    Background checking_, measuring_;
};
