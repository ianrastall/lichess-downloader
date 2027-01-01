#include "downloader.hpp"
#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

static fs::path pathOf(const std::string &utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }
static std::string textOf(const fs::path &path) { const auto s = path.u8string(); return std::string(s.begin(), s.end()); }

struct OutputDiscard { void operator()(ld_output *o) const { ld_output_discard(o); } };
struct HashFree { void operator()(ld_sha256 *h) const { ld_sha256_destroy(h); } };
struct SieveFree { void operator()(ld_sieve *s) const { ld_sieve_destroy(s); } };
struct HandleClose { void operator()(void *h) const { CloseHandle(h); } };
using Output = std::unique_ptr<ld_output, OutputDiscard>;
using Hash = std::unique_ptr<ld_sha256, HashFree>;

static void check(ld_result result, const ld_error &error) {
    if (result == LD_CANCELLED) throw Cancelled();
    if (result != LD_OK) throw Failure(error.text);
}
static Output create(const std::string &path) {
    ld_error e{};
    Output o(ld_output_create(path.c_str(), &e));
    if (!o) throw Failure(e.text);
    return o;
}
static uint64_t commit(Output o) {
    ld_error e{};
    const uint64_t size = ld_output_size(o.get());
    check(ld_output_commit(o.release(), &e), e);
    return size;
}
static std::string freeName(const std::string &wanted) {
    char name[LD_PATH];
    if (!ld_free_name(wanted.c_str(), name)) throw Failure("The folder's path is too long, or the name is taken too often.");
    return name;
}
static void makeFolder(const std::string &folder) {
    std::error_code e;
    fs::create_directories(pathOf(folder), e);
    if (!fs::is_directory(pathOf(folder), e)) throw Failure("The folder " + folder + " could not be made.");
}
static std::string windowsSays(const std::string &what) {
    const DWORD code = GetLastError();
    std::string why = std::system_category().message(int(code));
    return what + ": " + why;
}

std::string sizeText(uint64_t bytes) {
    static constexpr const char *units[] = {"bytes", "kB", "MB", "GB", "TB"};
    double v = double(bytes);
    int u = 0;
    while (v >= 999.5 && u < 4) { v /= 1000; ++u; }
    return !u ? std::format("{} bytes", bytes) : v < 99.95 ? std::format("{:.1f} {}", v, units[u]) : std::format("{:.0f} {}", v, units[u]);
}
std::string cleanToken(const std::string &text) {
    const auto from = text.find_first_not_of(" \t\r\n");
    if (from == std::string::npos) return {};
    const std::string token = text.substr(from, text.find_last_not_of(" \t\r\n") - from + 1);
    if (!std::ranges::all_of(token, [](unsigned char c) { return c < 128 && (isalnum(c) || c == '_'); }))
        throw Failure("That is not a Lichess access token, which has only letters, digits and underscores.");
    return token;
}
ld_puzzle_options PuzzleChoice::options() const {
    return {format, minRating, maxRating, maxDeviation, minPlays, minPopularity, themesAny.c_str(), themesNone.c_str(), opening.c_str(), withFirstMove};
}
ld_export ExportJob::wanted() const {
    return {kind, id.c_str(), opponent.c_str(), player.c_str(), perfs.c_str(), since, until, max, rated, analysed, white, ascending,
            lines, clocks, evals, opening, literate, accuracy, comments, variations};
}

static void rest(std::chrono::milliseconds time, std::stop_token stop) {
    std::mutex m;
    std::condition_variable_any v;
    std::unique_lock hold(m);
    v.wait_for(hold, stop, time, [] { return false; });
    if (stop.stop_requested()) throw Cancelled();
}

// Told to slow down, Lichess wants a minute of quiet.
Response Downloader::ask(const Request &request, const Reporter &to, std::stop_token stop, std::chrono::seconds silence) const {
    for (int i = 0;; ++i) {
        Response r = http_.open(request, stop, silence);
        if (r.status() != 429 || i == 10) return r;
        to.log(std::format("Lichess asks to slow down. Going on in {} seconds.", std::chrono::ceil<std::chrono::seconds>(patience_.slowDown).count()));
        rest(patience_.slowDown, stop);
    }
}
std::string Downloader::fetchText(const std::string &url, const Reporter &to, std::stop_token stop, size_t limit) const {
    for (int i = 1;; ++i) {
        try {
            Response r = ask({.url = url}, to, stop);
            if (r.status() == 200) return r.text(limit);
            if (r.status() < 500 || i >= 3) throw Failure(std::format("The server answered {} when asked for {}.", r.status(), url));
        } catch (const Broken &e) {
            if (i >= 3) throw Failure(std::format("{} could not be read: {}.", url, e.what()));
        }
        rest(patience_.step / 5, stop);
    }
}

Catalog Downloader::catalog(const Reporter &to, std::stop_token stop) const {
    Catalog c(ld_catalog_create());
    if (!c) throw Failure("There is not enough memory.");
    to.phase("Asking Lichess what there is");
    if (ld_catalog_read_page(c.get(), fetchText(places_.database + "/", to, stop, 16 << 20).c_str())) return c;
    to.log("The page of the database has changed and could not be read. Using the plain lists, which have no sizes.");
    bool some = false;
    for (const char *id : ld_set_ids) {
        try {
            const std::string list = fetchText(places_.database + "/" + id + "/list.txt", to, stop, 4 << 20);
            std::string counts;
            try { counts = fetchText(places_.database + "/" + id + "/counts.txt", to, stop, 4 << 20); } catch (const Failure &) {}
            some |= ld_catalog_read_lists(c.get(), id, list.c_str(), counts.c_str());
        } catch (const Failure &e) { to.log(e.what()); }
    }
    if (!some) throw Failure("Lichess did not list any files.");
    return c;
}

Outcome Downloader::run(const Job &job, const Reporter &to, std::stop_token stop) const {
    return std::visit([&](const auto &j) {
        using J = std::decay_t<decltype(j)>;
        if constexpr (std::is_same_v<J, DatabaseJob>) return database(j, to, stop);
        else if constexpr (std::is_same_v<J, ExportJob>) return exported(j, to, stop);
        else return openings(j, to, stop);
    }, job);
}

// ---- Files of the open database

static bool hashFile(const fs::path &path, uint64_t size, ld_sha256 *hash, const Reporter &to, std::stop_token stop) {
    std::ifstream in(path, std::ios::binary);
    std::vector<char> block(8 << 20);
    uint64_t done = 0;
    while (done < size) {
        if (stop.stop_requested()) throw Cancelled();
        in.read(block.data(), std::streamsize(std::min<uint64_t>(block.size(), size - done)));
        const auto got = in.gcount();
        if (got <= 0 || !ld_sha256_add(hash, block.data(), size_t(got))) return false;
        done += uint64_t(got);
        to.progress(done, size, 0);
    }
    return true;
}

// Brings the part up to the whole file, however many connections that takes.
void Downloader::fetch(const std::string &url, const std::wstring &part, const std::string &name, uint64_t total, const std::string &version,
                       const std::string &expected, Outcome &outcome, const Reporter &to, std::stop_token stop) const {
    // Nothing else may write to it meanwhile, such as a second copy of the program.
    std::unique_ptr<void, HandleClose> file;
    {
        HANDLE h = CreateFileW(part.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) throw Failure(GetLastError() == ERROR_SHARING_VIOLATION ? name + " is being downloaded already, by another window." : windowsSays(name + " could not be written"));
        file.reset(h);
    }
    LARGE_INTEGER size{};
    GetFileSizeEx(file.get(), &size);
    uint64_t have = uint64_t(size.QuadPart);
    Hash hash(expected.empty() ? nullptr : ld_sha256_create());
    if (!expected.empty() && !hash) throw Failure("Windows cannot work out checksums.");
    auto seek = [&](uint64_t at, bool cut) {
        LARGE_INTEGER to_{};
        to_.QuadPart = LONGLONG(at);
        if (!SetFilePointerEx(file.get(), to_, nullptr, FILE_BEGIN) || (cut && !SetEndOfFile(file.get()))) throw Failure(windowsSays(name + " could not be written"));
    };
    auto restart = [&] {
        seek(0, true);
        have = 0;
        if (hash) hash.reset(ld_sha256_create());
    };
    // Carrying on needs to know which version the part belongs to and where the file ends.
    if (have && (version.empty() || !total || have > total)) restart();
    if (have) {
        to.phase("Checking the part of " + name + " already here");
        if (hash && !hashFile(part, have, hash.get(), to, stop)) restart();
        else { seek(have, false); to.log(std::format("{}: carrying on from {} of {}.", name, sizeText(have), sizeText(total))); }
    }
    outcome.resumedFrom = have;
    const uint64_t room = ld_free_space(textOf(fs::path(part).parent_path()).c_str());
    if (total > have && room < total - have)
        throw Failure(std::format("There is not enough room for {}: {} still to come and {} free. What is already here is kept.", name, sizeText(total - have), sizeText(room)));

    // A hard disk fed with small pieces is many times slower.
    std::vector<char> waiting;
    waiting.reserve(4 << 20);
    auto flush = [&] {
        for (size_t at = 0; at < waiting.size();) {
            DWORD written = 0;
            if (!WriteFile(file.get(), waiting.data() + at, DWORD(waiting.size() - at), &written, nullptr) || !written) throw Failure(windowsSays(name + " could not be written"));
            at += written;
        }
        waiting.clear();
    };
    // What has arrived is kept whatever happens, so that the next attempt goes on from there.
    struct Last { std::function<void()> f; ~Last() { try { f(); } catch (...) {} } } last{flush};

    to.phase("Downloading " + name);
    to.progress(have, total, 0);
    int failures = 0;
    while (!total || have < total) {
        const uint64_t before = have;
        std::string trouble;
        try {
            Request r{.url = url};
            // Packing would spoil counting and carrying on.
            r.headers.emplace_back("Accept-Encoding", "identity");
            if (have) {
                r.headers.emplace_back("Range", std::format("bytes={}-", have));
                r.headers.emplace_back("If-Range", version);        // only the rest of the very same file will do
            }
            Response a = ask(r, to, stop);
            const int status = a.status();
            if (status == 416 || (have && status == 200) || (status == 206 && !a.header(L"Content-Range").starts_with(std::format("bytes {}-", have)))) {
                to.log(name + ": the server is sending the file from the start.");
                waiting.clear();
                restart();
                if (status != 200) { if (++failures >= patience_.attempts) throw Failure("The server keeps sending the wrong part of " + name + "."); continue; }
            } else if (status == 404) throw Failure("Lichess does not have " + name + " (any more).");
            else if (status >= 500) throw Broken(std::format("the server answered {}", status));
            else if (status != 200 && status != 206) throw Failure(std::format("The server answered {} when asked for {}.", status, name));
            for (auto piece = a.next(); !piece.empty(); piece = a.next()) {
                if (total && piece.size() > total - have) throw Failure(name + " is longer than the server said.");
                waiting.insert(waiting.end(), piece.begin(), piece.end());
                if (hash && !ld_sha256_add(hash.get(), piece.data(), piece.size())) throw Failure("The checksum could not be worked out.");
                have += piece.size();
                outcome.downloaded += piece.size();
                if (waiting.size() >= (4 << 20) - (256 << 10)) flush();
                to.progress(have, total, 0);
            }
            if (!total) break;
            trouble = "the connection closed early";
        } catch (const Broken &e) { trouble = e.what(); }
        if (total && have >= total) break;
        if (!total) throw Failure("The download of " + name + " broke off: " + trouble + ".");
        // Failures only add up while nothing arrives.
        failures = have > before ? 1 : failures + 1;
        if (failures >= patience_.attempts) throw Failure("The download of " + name + " keeps failing: " + trouble + ". What has arrived is kept; start it again to carry on from there.");
        const auto pause = patience_.step * failures * failures;
        to.log(std::format("{}: {}. Trying again in {} seconds.", name, trouble, std::chrono::ceil<std::chrono::seconds>(pause).count()));
        rest(pause, stop);
    }
    flush();
    file.reset();
    char sum[65] = "";
    if (hash && (!ld_sha256_finish(hash.get(), sum) || expected != sum)) {
        // Nothing of a damaged file can be trusted.
        DeleteFileW(part.c_str());
        throw Failure(name + " arrived damaged: its checksum is not the one Lichess publishes. It was thrown away; download it again.");
    }
    outcome.size = have;
}

Outcome Downloader::database(const DatabaseJob &job, const Reporter &to, std::stop_token stop) const {
    const std::string name = job.url.substr(job.url.rfind('/') + 1);
    if (!ld_safe_name(name.c_str())) throw Failure(job.url + " does not end in the name of a file.");
    makeFolder(job.folder);
    const fs::path target = pathOf(job.folder) / pathOf(name);

    to.phase("Asking for " + name);
    uint64_t total = 0;
    std::string version;
    for (int i = 1;; ++i) {
        try {
            const Response head = ask({.url = job.url, .method = "HEAD", .headers = {{"Accept-Encoding", "identity"}}}, to, stop);
            if (head.status() == 404) throw Failure("Lichess does not have " + name + " (any more).");
            if (head.status() >= 500) throw Broken(std::format("the server answered {}", head.status()));
            if (head.status() != 200) throw Failure(std::format("The server answered {} when asked for {}.", head.status(), name));
            total = head.length();
            version = head.header(L"ETag");
            break;
        } catch (const Broken &e) {
            if (i >= 3) throw Failure(std::format("Lichess could not be asked for {}: {}.", name, e.what()));
            rest(patience_.step, stop);
        }
    }
    std::string expected;
    Outcome out;
    if (job.verify) {
        char hex[65];
        if (!job.checksums.empty() && ld_checksum_in(fetchText(job.checksums, to, stop, 4 << 20).c_str(), name.c_str(), hex)) expected = hex;
        else to.log(name + ": Lichess publishes no checksum for this file, so it cannot be checked.");
        out.checked = expected.empty() ? Outcome::Checked::Unavailable : Outcome::Checked::Yes;
    }

    std::error_code ec;
    if (total && fs::is_regular_file(target, ec) && fs::file_size(target, ec) == total) {
        out.alreadyHere = true;
        if (!expected.empty()) {
            to.phase("Checking the " + name + " already here");
            Hash hash(ld_sha256_create());
            char sum[65] = "";
            out.alreadyHere = hash && hashFile(target, total, hash.get(), to, stop) && ld_sha256_finish(hash.get(), sum) && expected == sum;
            if (!out.alreadyHere) to.log("The " + name + " in the folder does not match its checksum. Downloading it again.");
        }
    }
    if (out.alreadyHere) {
        to.log(name + " is already in the folder and complete.");
        out.size = total;
    } else {
        // NAME.TAG.part, where the tag stands for the version of the file on the server; as the earlier program had it.
        std::string tag;
        for (unsigned char c : version) if (c < 128 && isalnum(c) && tag.size() < 40) tag += char(c);
        if (tag.empty()) tag = std::format("s{}", total);
        const fs::path part = target.parent_path() / pathOf(name + "." + tag + ".part");
        for (const auto &entry : fs::directory_iterator(target.parent_path(), ec)) {
            const std::string other = textOf(entry.path().filename());
            if (entry.path() != part && other.starts_with(name + ".") && other.ends_with(".part") && fs::remove(entry.path(), ec))
                to.log(name + " has changed on the server; the part of the old one was thrown away.");
        }
        fetch(job.url, part.wstring(), name, total, version, expected, out, to, stop);
        if (!MoveFileExW(part.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) throw Failure(windowsSays(name + " could not be saved"));
    }
    out.output = textOf(target);

    struct Context { const Reporter &to; std::stop_token stop; } context{to, stop};
    const ld_progress progress = [](void *c, uint64_t done, uint64_t all, uint64_t count) {
        auto *x = static_cast<Context *>(c);
        x->to.progress(done, all, count);
        return !x->stop.stop_requested();
    };
    const bool isGames = name.ends_with(".pgn.zst"), filter = isGames && !job.filter.empty();
    const bool puzzles = job.puzzles && name.ends_with(".csv.zst"), evaluations = job.evaluations && name.ends_with(".jsonl.zst");
    out.unit = isGames ? "games" : name.ends_with(".csv.zst") ? "puzzles" : "positions";
    ld_summary made{};
    ld_error error{};
    const std::string source = textOf(target);
    const ld_puzzle_options options = job.puzzles ? job.puzzles->options() : ld_puzzle_options{.min_popularity = -100};
    if (filter) {
        to.phase("Filtering " + name);
        check(ld_filter_file(source.c_str(), &job.filter, progress, &context, &made, &error), error);
        out.filtered = true;
    } else if (puzzles && !ld_puzzles_plain(&options)) {
        to.phase("Reading the puzzles");
        check(ld_puzzles(source.c_str(), &options, progress, &context, &made, &error), error);
        out.filtered = true;
    } else if (evaluations && !ld_evaluations_plain(&*job.evaluations)) {
        to.phase("Reading the evaluations");
        check(ld_evaluations(source.c_str(), &*job.evaluations, progress, &context, &made, &error), error);
        out.filtered = true;
    } else if (job.unpack && name.ends_with(".zst")) {
        if (total && ld_free_space(job.folder.c_str()) / 7 < total)
            to.log(std::format("{} may grow to {} when unpacked, and there are {} free.", name, sizeText(total * 7), sizeText(ld_free_space(job.folder.c_str()))));
        to.phase("Unpacking " + name);
        check(ld_unpack(source.c_str(), progress, &context, &made, &error), error);
    } else return out;
    out.unpacked = true;
    out.read = made.read;
    out.count = made.kept;
    out.output = made.output;
    if (made.unreadable) to.log(std::format("{} lines could not be read and were left out.", made.unreadable));
    if (!job.keepPacked && !fs::remove(target, ec)) to.log(name + " could not be removed.");
    return out;
}

// ---- The API

static std::string jsonText(const std::string &json, const char *key) {
    const std::string mark = std::format("\"{}\":\"", key);
    const auto at = json.find(mark);
    if (at == std::string::npos) return {};
    const auto from = at + mark.size();
    return json.substr(from, json.find('"', from) - from);
}

std::string Downloader::account(const std::string &text, std::stop_token stop) const {
    const std::string token = cleanToken(text);
    if (token.empty()) throw Failure("Enter an access token first.");
    Response r = ask({.url = places_.lichess + "/api/account", .token = token}, {}, stop);
    if (r.status() == 401) throw Failure("Lichess did not accept the access token. Was all of it copied, and has it not been revoked?");
    if (r.status() != 200) throw Failure(std::format("Lichess answered {}.", r.status()));
    const std::string name = jsonText(r.text(1 << 20), "username");
    if (name.empty()) throw Failure("Lichess did not say whose token this is.");
    return name;
}

Outcome Downloader::exported(const ExportJob &job, const Reporter &to, std::stop_token stop) const {
    const std::string token = cleanToken(job.token);
    const bool games = job.kind == LD_USER_GAMES || job.kind == LD_GAMES_BY_ID || job.kind == LD_ARENA_GAMES || job.kind == LD_SWISS_GAMES || job.kind == LD_BOOKMARKS;
    const bool lines = job.lines && games, report = job.kind == LD_SWISS_REPORT;
    const bool studies = job.kind == LD_STUDY || job.kind == LD_STUDY_CHAPTER || job.kind == LD_USER_STUDIES;
    ExportJob asked = job;
    asked.lines = lines;
    char perfs[256] = "";
    if (lines && !job.filter.empty()) throw Failure("Only games in PGN can be filtered here. Choose PGN, or clear the filter.");
    if (job.kind == LD_USER_GAMES && !ld_perfs_for(&job.filter, job.perfs.c_str(), perfs)) throw Failure("The filter leaves out every kind of game that was chosen.");
    asked.perfs = perfs;

    struct Plan : ld_request { Plan() : ld_request{} {} ~Plan() { ld_request_clear(this); } } plan;
    ld_error e{};
    const ld_export wanted = asked.wanted();
    check(ld_plan(&wanted, &plan, &e), e);
    if (plan.needs_token && token.empty()) throw Failure("This needs an access token, which tells Lichess whose games to send.");
    makeFolder(job.folder);
    if (plan.round[0]) {
        to.phase("Asking Lichess which broadcast this round belongs to");
        Response r = ask({.url = places_.lichess + "/api/broadcast/-/-/" + plan.round, .token = token}, to, stop);
        if (r.status() != 200) throw Failure(std::format("Lichess has no broadcast round with the ID {}.", plan.round));
        const std::string text = r.text(8 << 20);
        const auto tour = text.find("\"tour\":{");
        asked.kind = LD_BROADCAST;
        asked.id = tour == std::string::npos ? "" : jsonText(text.substr(tour), "id");
        ld_request_clear(&plan);
        const ld_export whole = asked.wanted();
        check(ld_plan(&whole, &plan, &e), e);
    }

    const std::string path = freeName(textOf(pathOf(job.folder) / pathOf(std::string(plan.name) + (job.filter.empty() || report ? "" : "_filtered") + (report ? ".trf" : lines ? ".ndjson" : ".pgn"))));
    Output out = create(path);
    const ld_filter filter = job.filter;
    // Asked for 40 games of certain speeds, Lichess sends 50: it rounds up to what it reads at a time.
    const uint64_t limit = job.kind == LD_USER_GAMES ? job.max : 0;
    std::unique_ptr<ld_sieve, SieveFree> sieve(lines || report ? nullptr : ld_sieve_create(&filter, limit));
    uint64_t count = 0, whole = 0;          // for lines: how many, and where the last one ends
    Outcome o;
    o.unit = report ? "lines" : studies ? "chapters" : "games";
    std::vector<std::string> bodies(1);
    if (plan.ids) for (const char *p = plan.ids;;) {
        const size_t n = strcspn(p, "\n");
        bodies.back().assign(p, n);
        if (!p[n]) break;
        p += n + 1;
        bodies.emplace_back();
    }
    to.phase(std::format("Downloading {}", textOf(pathOf(path).filename())));
    std::exception_ptr stopped;
    try {
        for (const std::string &body : bodies) {
            Request r{.url = places_.lichess + plan.path, .token = token};
            if (!report) r.headers.emplace_back("Accept", lines ? "application/x-ndjson" : "application/x-chess-pgn");
            if (plan.ids) { r.method = "POST"; r.body = body; r.headers.emplace_back("Content-Type", "text/plain"); }
            Response a = ask(r, to, stop, patience_.apiSilence);
            if (a.status() != 200) {
                const int status = a.status();
                std::string why;
                try { why = jsonText(a.text(4096), "error"); } catch (const Failure &) {}
                if (status == 401) throw Failure("Lichess did not accept the access token. Was all of it copied, and has it not been revoked?");
                if (status == 403) throw Failure(std::format("Lichess does not allow this {} access token. {}", token.empty() ? "without an" : "with this", why));
                if (status == 404) throw Failure(plan.missing);
                throw Failure(std::format("Lichess answered {}. {}", status, why));
            }
            for (auto piece = a.next(); !piece.empty(); piece = a.next()) {
                o.downloaded += piece.size();
                if (sieve) check(ld_sieve_feed(sieve.get(), piece.data(), piece.size(), out.get(), &e), e);
                else {
                    const uint64_t at = ld_output_size(out.get());
                    check(ld_output_write(out.get(), piece.data(), piece.size(), &e), e);
                    for (size_t i = 0; i < piece.size(); ++i) {
                        i += ld_find_byte(piece.data() + i, piece.size() - i, '\n');
                        if (i < piece.size() && (!limit || count < limit)) { ++count; whole = at + i + 1; }
                    }
                }
                const uint64_t read = sieve ? ld_sieve_read(sieve.get()) : count;
                to.progress(plan.expected ? std::min(read, plan.expected) : 0, plan.expected, sieve ? ld_sieve_kept(sieve.get()) : count);
                if (limit && read >= limit) break;
            }
            if (limit && !sieve && count >= limit) check(ld_output_cut(out.get(), whole, &e), e);
            // The next answer begins with a game of its own.
            if (sieve) check(ld_sieve_finish(sieve.get(), true, out.get(), &e), e);
        }
    } catch (const Cancelled &) { stopped = std::current_exception(); o.stopped = "stopped";
    } catch (const Failure &x) { stopped = std::current_exception(); o.stopped = x.what(); }

    // Games that arrived whole are worth keeping, even if the rest did not come.
    if (stopped && sieve) ld_sieve_finish(sieve.get(), false, out.get(), &e);
    if (stopped && !sieve) check(ld_output_cut(out.get(), whole, &e), e);
    if (!stopped && !sieve && ld_output_size(out.get()) > whole) ++count;
    o.read = sieve ? ld_sieve_read(sieve.get()) : count;
    o.count = sieve ? ld_sieve_kept(sieve.get()) : count;
    if (stopped && (!o.count || studies || report)) std::rethrow_exception(stopped);
    o.filtered = sieve && !job.filter.empty();
    if (!o.read) throw Failure("Lichess has nothing that fits: it sent no games.");
    if (!stopped && job.kind == LD_GAMES_BY_ID && o.read < plan.expected) to.log(std::format("Lichess knows {} of the {} games asked for.", o.read, plan.expected));
    if (!o.count) return o;
    o.size = commit(std::move(out));
    o.output = path;
    return o;
}

Outcome Downloader::openings(const OpeningsJob &job, const Reporter &to, std::stop_token stop) const {
    makeFolder(job.folder);
    to.phase("Downloading the openings");
    std::string tables[5];
    const char *texts[5];
    Outcome o;
    o.unit = "openings";
    for (int i = 0; i < 5; ++i) {
        tables[i] = fetchText(std::format("{}/{}.tsv", places_.openings, char('a' + i)), to, stop, 32 << 20);
        if (!tables[i].starts_with("eco\tname\tpgn")) throw Failure("The table of openings is not what it should be.");
        texts[i] = tables[i].c_str();
        o.downloaded += tables[i].size();
        to.progress(uint64_t(i) + 1, 5, 0);
    }
    const fs::path folder = pathOf(job.folder);
    ld_error e{};
    if (job.source) {
        std::vector<Output> files;
        for (int i = 0; i < 5; ++i) {
            files.push_back(create(textOf(folder / std::format("{}.tsv", char('a' + i)))));
            check(ld_output_write(files.back().get(), tables[i].data(), tables[i].size(), &e), e);
            o.count += uint64_t(std::ranges::count(tables[i], '\n')) + !tables[i].ends_with('\n') - 1;
        }
        for (auto &f : files) o.size += commit(std::move(f));
        o.output = job.folder;
    } else {
        to.phase("Working out the positions of the openings");
        const std::string path = textOf(folder / (job.format == LD_JSON ? "lichess_openings.json" : "lichess_openings.tsv"));
        Output f = create(path);
        check(ld_openings(texts, job.format, f.get(), &o.count, &e), e);
        o.size = commit(std::move(f));
        o.output = path;
    }
    o.read = o.count;
    return o;
}
