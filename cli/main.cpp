// The command line: the same engine and services as the window.
#include "downloader.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <cstdio>
#include <print>

static std::stop_source stopper;
static BOOL WINAPI interrupted(DWORD) { stopper.request_stop(); return TRUE; }

static constexpr const char *Usage = R"(Lichess Downloader {}

  lichess-cli list [SET]                        what the open database has; SET: standard, chess960, broadcast ...
  lichess-cli get SET MONTH --to FOLDER         a month, such as: get standard 2013-01 --to D:\pgn
  lichess-cli get puzzles|evaluations --to FOLDER
  lichess-cli player NAME --to FOLDER [--max N] [--rated]
  lichess-cli openings --to FOLDER
  lichess-cli filter FILE                       a .pgn or .pgn.zst that is here; makes FILE_filtered.pgn
  lichess-cli count FILE                        the same, but only counts
  lichess-cli bench FILE                        speed of reading, with and without assembly

Which games to keep: --no-bullet (and no UltraBullet) --standard --mate --min-moves N --max-moves N
  --min-elo N --max-elo N --no-bots --evaluated --played-out
For get: --unpack --remove-packed --no-verify
)";

static std::string utf8(const wchar_t *text) {
    std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), int(out.size()), nullptr, nullptr);
    out.pop_back();
    return out;
}

struct Read { uint64_t read = 0, kept = 0; double seconds = 0; };
// Goes through a file without writing anything.
static Read go(const std::string &path, const ld_filter &filter, bool assembly) {
    ld_use_assembly(assembly);
    const auto start = std::chrono::steady_clock::now();
    ld_summary s{};
    ld_error e{};
    const ld_result r = ld_count_file(path.c_str(), &filter, [](void *, uint64_t, uint64_t, uint64_t) { return !stopper.stop_requested(); }, nullptr, &s, &e);
    if (r == LD_CANCELLED) throw Cancelled();
    if (r != LD_OK) throw Failure(e.text);
    return {s.read, s.kept, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count()};
}

int main() {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCtrlHandler(interrupted, TRUE);
    int argc = 0;
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> words;
    std::string folder;
    Filter f;
    DatabaseJob job;
    ExportJob player;
    try {
        for (int i = 1; i < argc; ++i) {
            const std::string a = utf8(wide[i]);
            auto value = [&] { if (i + 1 >= argc) throw Failure(a + " needs a value."); return utf8(wide[++i]); };
            auto number = [&] {
                const std::string v = value();
                if (v.empty() || v.size() > 6 || v.find_first_not_of("0123456789") != std::string::npos) throw Failure(a + " needs a number.");
                return uint32_t(std::stoul(v));
            };
            if (a == "--to") folder = value();
            else if (a == "--no-bullet") f.without_speeds |= LD_BULLET | LD_ULTRABULLET;
            else if (a == "--standard") f.standard_only = true;
            else if (a == "--mate") f.mate_only = true;
            else if (a == "--min-moves") f.min_moves = number();
            else if (a == "--max-moves") f.max_moves = number();
            else if (a == "--min-elo") f.min_elo = number();
            else if (a == "--max-elo") f.max_elo = number();
            else if (a == "--no-bots") f.no_bots = true;
            else if (a == "--evaluated") f.evaluated_only = true;
            else if (a == "--played-out") f.played_out_only = true;
            else if (a == "--max") player.max = number();
            else if (a == "--rated") player.rated = LD_YES;
            else if (a == "--unpack") job.unpack = true;
            else if (a == "--remove-packed") job.keepPacked = false;
            else if (a == "--no-verify") job.verify = false;
            else if (a.starts_with("--")) throw Failure("Unknown: " + a);
            else words.push_back(a);
        }
        const std::string what = words.empty() ? "" : words[0];
        const size_t n = words.size();
        if (what == "filter" && n == 2) {
            ld_summary s{};
            ld_error e{};
            if (ld_filter_file(words[1].c_str(), &f, [](void *, uint64_t, uint64_t, uint64_t) { return !stopper.stop_requested(); }, nullptr, &s, &e) != LD_OK) throw Failure(*e.text ? e.text : "Stopped.");
            std::println("{} of {} games{}{}", s.kept, s.read, *s.output ? " in " : "", s.output);
            return 0;
        }
        if (what == "count" && n == 2) {
            const Read r = go(words[1], f, true);
            std::println("{} of {} games", r.kept, r.read);
            return 0;
        }
        if (what == "bench" && n == 2) {
            for (int round = 0; round < 3; ++round) for (bool assembly : {false, true}) {
                const Read r = go(words[1], f, assembly);
                std::println("{:<9} {:.3f} s  {} of {} games  {:.0f} games a second", assembly ? "assembly" : "C", r.seconds, r.kept, r.read, double(r.read) / r.seconds);
            }
            return 0;
        }
        const Downloader d;
        Reporter to;
        to.log = [](const std::string &t) { std::println(stderr, "{}", t); };
        to.phase = [](const std::string &t) { std::println(stderr, "{} ...", t); };
        if (what == "list") {
            const Catalog c = d.catalog(to, stopper.get_token());
            for (size_t i = 0; i < c->count; ++i) {
                const ld_set &s = c->sets[i];
                if (n == 1) std::println("{:<14} {:>4} months, {} to {}", s.id, s.count, s.files[s.count - 1].month, s.files[0].month);
                else if (words[1] == s.id) for (size_t m = 0; m < s.count; ++m) std::println("{}  {:>9}  {:>11} games", s.files[m].month, sizeText(s.files[m].size), s.files[m].games);
            }
            if (n == 1) std::println("puzzles        {}\nevaluations    {}", c->puzzles, c->evaluations);
            return 0;
        }
        if ((what != "get" && what != "player" && what != "openings") || (what == "player" && n != 2) || (what == "get" && n < 2)) { std::print(Usage, ld_version()); return 2; }
        if (folder.empty()) throw Failure("Say where to save with --to FOLDER.");
        Job all;
        if (what == "openings") all = OpeningsJob{.folder = folder};
        else if (what == "player") {
            player.id = words[1];
            player.folder = folder;
            player.filter = f;
            all = player;
        } else {
            const std::string base = d.places().database;
            job.folder = folder;
            job.filter = f;
            if (words[1] == "puzzles" || words[1] == "evaluations") {
                job.url = base + (words[1] == "puzzles" ? "/lichess_db_puzzle.csv.zst" : "/lichess_db_eval.jsonl.zst");
                job.checksums = base + "/sha256sums.txt";
            } else {
                if (n != 3) throw Failure("Which month? For example: get standard 2013-01");
                const Catalog c = d.catalog(to, stopper.get_token());
                for (size_t i = 0; i < c->count; ++i) for (size_t m = 0; m < c->sets[i].count; ++m)
                    if (words[1] == c->sets[i].id && words[2] == c->sets[i].files[m].month) job.url = base + "/" + c->sets[i].id + "/" + c->sets[i].files[m].name;
                if (job.url.empty()) throw Failure("Lichess has no " + words[1] + " for " + words[2] + ".");
                job.checksums = base + "/" + words[1] + "/sha256sums.txt";
            }
            all = job;
        }
        const Outcome o = d.run(all, to, stopper.get_token());
        if (o.read) std::println("{} of {} {}", o.count, o.read, o.unit);
        std::println("{}", o.output.empty() ? "Nothing passed the filter." : o.output);
        if (!o.stopped.empty()) std::println("Not complete: {}", o.stopped);
        return 0;
    } catch (const Cancelled &) { std::println(stderr, "Stopped."); return 3;
    } catch (const std::exception &e) { std::println(stderr, "{}", e.what()); return 1; }
}
