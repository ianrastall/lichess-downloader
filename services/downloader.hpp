#pragma once
#include "http.hpp"
#include "lichess.h"
#include <optional>
#include <string>
#include <variant>

// Who is told how it goes. Called from the thread that does the work.
struct Reporter {
    std::function<void(const std::string &)> phase = [](const std::string &) {};
    std::function<void(uint64_t done, uint64_t total, uint64_t count)> progress = [](uint64_t, uint64_t, uint64_t) {};
    std::function<void(const std::string &)> log = [](const std::string &) {};
};

inline bool operator==(const ld_filter &a, const ld_filter &b) {
    return a.min_elo == b.min_elo && a.max_elo == b.max_elo && a.min_average == b.min_average && a.max_average == b.max_average && a.min_moves == b.min_moves &&
           a.max_moves == b.max_moves && a.without_speeds == b.without_speeds && a.standard_only == b.standard_only && a.mate_only == b.mate_only &&
           a.no_bots == b.no_bots && a.evaluated_only == b.evaluated_only && a.played_out_only == b.played_out_only;
}
inline bool operator==(const ld_eval_options &a, const ld_eval_options &b) { return a.format == b.format && a.min_depth == b.min_depth && a.max_pieces == b.max_pieces; }
struct Filter : ld_filter {
    Filter() : ld_filter{} {}
    bool operator==(const Filter &) const = default;
    bool empty() const { return ld_filter_is_empty(this); }
};
struct PuzzleChoice {
    ld_table format = LD_CSV;
    int minRating = 0, maxRating = 0, maxDeviation = 0, minPlays = 0, minPopularity = -100;
    std::string themesAny, themesNone, opening;
    bool withFirstMove = false;
    ld_puzzle_options options() const;      // points into this
    bool operator==(const PuzzleChoice &) const = default;
};

// A file of the open database.
struct DatabaseJob {
    std::string url, checksums, folder;
    bool verify = true, unpack = false, keepPacked = true;
    Filter filter;                          // for games: only those that pass are unpacked
    std::optional<PuzzleChoice> puzzles;
    std::optional<ld_eval_options> evaluations;
    bool operator==(const DatabaseJob &) const = default;
};
// Something from the API. A name without "https://" and so on, see ld_export.
struct ExportJob {
    ld_kind kind = LD_USER_GAMES;
    std::string id, opponent, player, perfs, token, folder;
    uint64_t since = 0, until = 0, max = 0;
    ld_choice rated = LD_ANY, analysed = LD_ANY, white = LD_ANY, ascending = LD_ANY;
    bool lines = false, clocks = true, evals = true, opening = true, literate = false, accuracy = false, comments = true, variations = true;
    Filter filter;                          // for PGN
    ld_export wanted() const;               // points into this
    bool operator==(const ExportJob &) const = default;
};
struct OpeningsJob { std::string folder; ld_table format = LD_JSON; bool source = false; bool operator==(const OpeningsJob &) const = default; };
using Job = std::variant<DatabaseJob, ExportJob, OpeningsJob>;

struct Outcome {
    std::string output;                     // the file or folder; empty when no game passed the filter
    std::string unit = "games";
    uint64_t size = 0, downloaded = 0, resumedFrom = 0, read = 0, count = 0;
    bool alreadyHere = false, unpacked = false, filtered = false;
    enum class Checked { No, Yes, Unavailable } checked = Checked::No;
    std::string stopped;                    // why an export is not complete, if it is not
};

struct CatalogFree { void operator()(ld_catalog *c) const { ld_catalog_destroy(c); } };
using Catalog = std::unique_ptr<ld_catalog, CatalogFree>;

class Downloader {
public:
    struct Places {
        std::string database = "https://database.lichess.org", lichess = "https://lichess.org",
                    openings = "https://raw.githubusercontent.com/lichess-org/chess-openings/master";
    };
    struct Patience {
        std::chrono::milliseconds step{5000};       // 5, 20, 45, 80 and 125 seconds between attempts
        std::chrono::milliseconds slowDown{60000};  // how long to stay away after a 429, as Lichess asks
        std::chrono::seconds silence{60}, apiSilence{180};
        int attempts = 6;
    };
    Downloader() : Downloader(Places{}, Patience{}) {}
    Downloader(Places places, Patience patience) : http_(patience.silence), places_(std::move(places)), patience_(patience) {}
    const Places &places() const { return places_; }

    // These throw Cancelled or Failure.
    Catalog catalog(const Reporter &to, std::stop_token stop) const;
    Outcome run(const Job &job, const Reporter &to, std::stop_token stop) const;
    std::string account(const std::string &token, std::stop_token stop) const;
private:
    Response ask(const Request &request, const Reporter &to, std::stop_token stop, std::chrono::seconds silence = {}) const;
    std::string fetchText(const std::string &url, const Reporter &to, std::stop_token stop, size_t limit) const;
    void fetch(const std::string &url, const std::wstring &part, const std::string &name, uint64_t total, const std::string &version,
               const std::string &expected, Outcome &outcome, const Reporter &to, std::stop_token stop) const;
    Outcome database(const DatabaseJob &job, const Reporter &to, std::stop_token stop) const;
    Outcome exported(const ExportJob &job, const Reporter &to, std::stop_token stop) const;
    Outcome openings(const OpeningsJob &job, const Reporter &to, std::stop_token stop) const;
    Http http_;
    Places places_;
    Patience patience_;
};

std::string cleanToken(const std::string &text);        // throws Failure
std::string sizeText(uint64_t bytes);                   // "29.2 GB", in thousands as Lichess counts
