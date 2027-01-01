#include "server.hpp"
#include "downloader.hpp"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <print>

namespace fs = std::filesystem;
using namespace std::chrono_literals;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::println("line {}: {}", __LINE__, #x); } } while (0)

static std::string load(const fs::path &p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static void save(const fs::path &p, const std::string &s) { std::ofstream(p, std::ios::binary) << s; }
static std::string sum(const std::string &s) {
    char hex[65];
    ld_sha256 *h = ld_sha256_create();
    ld_sha256_add(h, s.data(), s.size());
    ld_sha256_finish(h, hex);
    ld_sha256_destroy(h);
    return hex;
}
template <class F> static std::string failure(F f) {
    try { f(); } catch (const Cancelled &) { return "cancelled"; } catch (const Failure &e) { return e.what(); }
    return {};
}
static size_t parts(const fs::path &folder) {
    size_t n = 0;
    for (const auto &e : fs::directory_iterator(folder)) n += e.path().extension() == ".part" || e.path().extension() == ".partial";
    return n;
}

static int run(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) return 2;
    const fs::path data = argv[1], work = argv[2];
    fs::remove_all(work);
    fs::create_directories(work);
    const std::string games = load(data / "games.pgn.zst"), pgn = load(data / "games.pgn"), puzzles = load(data / "puzzles.csv.zst");
    const std::string name = "lichess_db_standard_rated_2013-01.pgn.zst";
    std::string big(3'000'000, 'x');
    for (size_t i = 0; i < big.size(); ++i) big[i] = char(i * 31 + i / 997);

    std::atomic<int> mode{0}, hits{0};
    Server server([&](const Asked &a) -> Answer {
        const int hit = ++hits;
        auto file = [&](const std::string &body, const std::string &tag) {
            Answer r{.body = body, .headers = {"ETag: \"" + tag + "\"", "Accept-Ranges: bytes"}};
            if (a.method == "HEAD") return r;
            if (const auto range = a.headers.find("range"); range != a.headers.end() && a.headers.at("if-range") == "\"" + tag + "\"") {
                const size_t from = std::stoul(range->second.substr(6));
                r.status = 206;
                r.headers.push_back("Content-Range: bytes " + std::to_string(from) + "-" + std::to_string(body.size() - 1) + "/" + std::to_string(body.size()));
                r.body = body.substr(from);
            }
            return r;
        };
        if (a.path == "/" || a.path == "//") return {.body = mode == 9 ? "changed" : "<table><tr><td>2013 - January</td><td>17.8 MB</td><td>121,332</td><td><a href=\"standard/" + name + "\">x</a></td></tr></table>"};
        if (a.path == "/standard/list.txt") return {.body = "https://x/standard/" + name + "\n"};
        if (a.path == "/standard/counts.txt") return {.body = name + " 121332\n"};
        if (a.path == "/standard/sha256sums.txt") return {.body = sum(games) + "  " + name + "\n" + sum(big) + "  big.bin\n"};
        if (a.path == "/standard/" + name) return file(games, "v1");
        if (a.path == "/puzzles.csv.zst") return file(puzzles, "p");
        if (a.path == "/standard/big.bin") {
            Answer r = file(big, mode == 3 ? "new" : "old");
            if (a.method == "HEAD") return r;
            if (mode == 1) r.breakAfter = 700'000;                      // every connection breaks
            if (mode == 2) r.body[r.body.size() / 2] ^= 1;              // damaged on the way
            if (mode == 4) r.pauseMs = 3000;
            if (mode == 5) { r.breakAfter = 0; }
            if (mode == 6 && hit % 2) return {.status = 503};
            return r;
        }
        if (a.path.starts_with("/api/games/user/")) {
            if (a.path.contains("nobody")) return {.status = 404, .body = "{\"error\":\"Not found\"}"};
            if (mode == 7 && hit == 1) return {.status = 429};
            Answer r{.body = a.headers.at("accept").contains("ndjson") ? "{\"id\":1}\n{\"id\":2}\n{\"id\"" : pgn};
            if (mode == 8) { r.breakAfter = pgn.find("aaaaaaa4"); r.noLength = false; }
            r.chunked = mode != 8;
            if (mode == 10) r.breakAfter = pgn.find("aaaaaaa4") + 1;
            return r;
        }
        if (a.path.starts_with("/api/games/export/_ids")) return {.body = "[Event \"" + a.body.substr(0, 8) + "\"]\n\n1. e4 *\n\n\n"};
        if (a.path == "/api/broadcast/-/-/abcdefgh") return {.body = "{\"round\":{\"id\":\"abcdefgh\"},\"tour\":{\"id\":\"tourtour\",\"name\":\"x\"}}"};
        if (a.path.starts_with("/api/broadcast/tourtour.pgn")) return {.body = pgn};
        if (a.path == "/api/account") return a.headers.count("authorization") && a.headers.at("authorization") == "Bearer lip_good" ? Answer{.body = "{\"id\":\"me\",\"username\":\"Me\"}"} : Answer{.status = 401};
        if (a.path.ends_with(".tsv")) return {.body = "eco\tname\tpgn\nA00\tOpening " + a.path.substr(1, 1) + "\t1. Nh3\n"};
        return {.status = 404};
    });
    const Downloader d({server.url(), server.url(), server.url()}, {10ms, 20ms, 2s, 2s, 4});
    std::vector<std::string> log;
    Reporter to;
    to.log = [&](const std::string &t) { log.push_back(t); };
    const std::stop_token on;
    auto set = [&](int m) { mode = m; hits = 0; log.clear(); server.forget(); };
    auto logged = [&](const char *t) { for (const auto &l : log) if (l.contains(t)) return true; return false; };

    // What there is
    Catalog c = d.catalog(to, on);
    CHECK(c->count == 1 && c->sets[0].count == 1 && c->sets[0].files[0].games == 121332 && c->sets[0].files[0].size == 17800000);
    set(9);
    c = d.catalog(to, on);
    CHECK(c->count == 1 && c->sets[0].files[0].games == 121332 && logged("plain lists"));

    // A month, filtered
    set(0);
    DatabaseJob month{.url = server.url() + "/standard/" + name, .checksums = server.url() + "/standard/sha256sums.txt", .folder = (work / "deep" / "er \xC3\xA9").string()};
    month.folder = (const char *)(work / u8"deep" / u8"er é").u8string().c_str();
    month.filter.mate_only = month.filter.standard_only = true;
    month.filter.without_speeds = LD_BULLET | LD_ULTRABULLET;
    month.filter.min_moves = 3;
    const fs::path folder = work / u8"deep" / u8"er é";
    Outcome o = d.run(month, to, on);
    CHECK(o.count == 3 && o.read == 9 && o.filtered && o.checked == Outcome::Checked::Yes && o.downloaded == games.size());
    CHECK(load(folder / name) == games && load(folder / "lichess_db_standard_rated_2013-01_filtered.pgn").contains("aaaaaaa3") && !parts(folder));
    server.forget();
    month.keepPacked = false;
    o = d.run(month, to, on);
    CHECK(o.alreadyHere && o.downloaded == 0 && o.output.contains("(2)") && !fs::exists(folder / name));
    month.filter = {};
    month.unpack = true;
    o = d.run(month, to, on);
    CHECK(o.count == 9 && load(folder / "lichess_db_standard_rated_2013-01.pgn") == pgn);

    // Connections that break, and carrying on
    DatabaseJob job{.url = server.url() + "/standard/big.bin", .checksums = server.url() + "/standard/sha256sums.txt", .folder = (work / "big").string()};
    set(1);
    o = d.run(job, to, on);
    CHECK(o.size == big.size() && load(work / "big" / "big.bin") == big && logged("Trying again") && !parts(work / "big"));
    CHECK(server.asked().size() == 7);      // HEAD, checksums, five pieces
    fs::remove(work / "big" / "big.bin");
    set(6);
    CHECK(d.run(job, to, on).size == big.size());
    fs::remove(work / "big" / "big.bin");

    // Stopping keeps what has arrived; the next time goes on from there.
    set(4);
    {
        std::stop_source stop;
        Reporter quiet;
        quiet.progress = [&](uint64_t done, uint64_t, uint64_t) { if (done > 1'000'000) stop.request_stop(); };
        const auto start = std::chrono::steady_clock::now();
        CHECK(failure([&] { d.run(job, quiet, stop.get_token()); }) == "cancelled" && std::chrono::steady_clock::now() - start < 1500ms);
        CHECK(parts(work / "big") == 1 && fs::file_size(work / "big" / "big.bin.old.part") > 1'000'000);
    }
    set(0);
    o = d.run(job, to, on);
    CHECK(o.resumedFrom > 1'000'000 && o.resumedFrom + o.downloaded == big.size() && load(work / "big" / "big.bin") == big && logged("carrying on"));
    fs::remove(work / "big" / "big.bin");

    // The part of an older version, and a damaged part
    save(work / "big" / "big.bin.old.part", big.substr(0, 5000));
    set(3);
    o = d.run(job, to, on);
    CHECK(!o.resumedFrom && logged("has changed") && load(work / "big" / "big.bin") == big);
    fs::remove(work / "big" / "big.bin");
    save(work / "big" / "big.bin.old.part", std::string(5000, '?'));
    set(0);
    CHECK(failure([&] { d.run(job, to, on); }).contains("damaged") && !parts(work / "big"));
    set(2);
    CHECK(failure([&] { d.run(job, to, on); }).contains("damaged") && fs::is_empty(work / "big"));
    save(work / "big" / "big.bin", std::string(big.size(), '?'));
    set(0);
    CHECK(d.run(job, to, on).downloaded == big.size() && logged("does not match"));
    fs::remove(work / "big" / "big.bin");
    set(5);
    CHECK(failure([&] { d.run(job, to, on); }).contains("keeps failing"));
    set(0);
    job.url = server.url() + "/standard/gone.bin";
    CHECK(failure([&] { d.run(job, to, on); }).contains("does not have gone.bin"));
    job.url = "http://example.com/x.bin";
    CHECK(failure([&] { d.run(job, to, on); }).contains("Only safe addresses"));

    DatabaseJob table{.url = server.url() + "/puzzles.csv.zst", .checksums = server.url() + "/standard/sha256sums.txt", .folder = (work / "tables").string(), .puzzles = PuzzleChoice{.format = LD_PGN}};
    set(0);
    o = d.run(table, to, on);
    CHECK(o.count == 3 && o.unit == "puzzles" && o.checked == Outcome::Checked::Unavailable && logged("no checksum"));

    // The games of a player
    ExportJob player{.id = "thibault", .folder = (work / "api").string()};
    player.filter.without_speeds = LD_BULLET | LD_ULTRABULLET;
    player.filter.standard_only = player.filter.mate_only = true;
    set(7);
    o = d.run(player, to, on);
    CHECK(o.read == 9 && o.count == 3 && o.stopped.empty() && o.output.ends_with("lichess_thibault_filtered.pgn") && logged("slow down"));
    CHECK(server.asked().back().path.contains("perfType=blitz,rapid,classical,correspondence&") && server.asked().back().headers["user-agent"].starts_with("LichessDownloader/"));
    set(8);
    player.filter = {};
    o = d.run(player, to, on);
    CHECK(o.count == 3 && !o.stopped.empty() && load(o.output).ends_with("Rd8# 1-0\n\n"));       // the fourth had not arrived whole
    set(10);
    o = d.run(player, to, on);
    CHECK(o.count >= 3 && o.count < 9 && !o.stopped.empty());
    set(0);
    o = d.run(player, to, on);
    CHECK(o.count == 9 && o.stopped.empty() && o.output.ends_with("lichess_thibault (3).pgn"));
    player.max = 4;             // the server sends all nine, as Lichess does at times
    o = d.run(player, to, on);
    CHECK(o.read == 4 && o.count == 4 && o.stopped.empty() && load(o.output).contains("aaaaaaa4") && !load(o.output).contains("aaaaaaa5"));
    player.lines = true;
    player.max = 1;
    o = d.run(player, to, on);
    CHECK(o.count == 1 && load(o.output) == "{\"id\":1}\n");
    player.max = 0;
    o = d.run(player, to, on);
    CHECK(o.count == 3 && o.output.ends_with(".ndjson"));
    player.filter.mate_only = true;
    CHECK(failure([&] { d.run(player, to, on); }).contains("Choose PGN"));
    player.lines = false;
    player.filter.min_elo = 3999;
    o = d.run(player, to, on);
    CHECK(o.read == 9 && !o.count && o.output.empty() && !parts(work / "api"));
    player.id = "nobody";
    CHECK(failure([&] { d.run(player, to, on); }).contains("no player called nobody"));

    std::string many;
    for (int i = 0; i < 301; ++i) many += std::format("game{:04} ", i);
    set(0);
    o = d.run(ExportJob{.kind = LD_GAMES_BY_ID, .id = many, .folder = (work / "api").string()}, to, on);
    CHECK(o.count == 2 && server.asked().size() == 2 && server.asked()[1].body == "game0300" && server.asked()[0].method == "POST" && logged("2 of the 301"));
    o = d.run(ExportJob{.kind = LD_BROADCAST, .id = "https://lichess.org/broadcast/a/b/abcdefgh", .folder = (work / "api").string()}, to, on);
    CHECK(o.count == 9 && o.output.ends_with("lichess_broadcast_tourtour.pgn"));
    CHECK(failure([&] { d.run(ExportJob{.kind = LD_IMPORTS, .folder = (work / "api").string()}, to, on); }).contains("access token"));
    CHECK(d.account(" lip_good\n", on) == "Me" && failure([&] { d.account("lip_bad", on); }).contains("did not accept") && failure([&] { d.account("a b", on); }).contains("not a Lichess"));

    o = d.run(OpeningsJob{.folder = (work / "eco").string()}, to, on);
    CHECK(o.count == 5 && load(work / "eco" / "lichess_openings.json").contains("\"uci\":\"g1h3\""));
    o = d.run(OpeningsJob{.folder = (work / "eco").string(), .source = true}, to, on);
    CHECK(o.count == 5 && fs::exists(work / "eco" / "e.tsv"));
    CHECK(sizeText(29'200'000'000) == "29.2 GB" && sizeText(999) == "999 bytes" && sizeText(999'600) == "1.0 MB");
    std::println("{} checks failed.", bad);
    return bad != 0;
}

int main(int argc, char **argv) {
    // No dialog that nobody sees: a crash has to end the test.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    try { return run(argc, argv); } catch (const std::exception &e) { std::println("Not expected: {}", e.what()); return 1; }
}
