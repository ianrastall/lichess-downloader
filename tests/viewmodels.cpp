// The view models without a window: what they say, allow and hand on.
#include "download_model.hpp"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <print>

static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::println("line {}: {}", __LINE__, #x); } } while (0)
template <class F> static bool until(F done) {
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < 5000) { QCoreApplication::processEvents(QEventLoop::AllEvents, 5); QThread::msleep(1); }
    return done();
}
using enum QueueModel::Status;

static void queue() {
    std::atomic<int> runs{0};
    std::atomic<bool> hold{true};
    QueueModel q([&](const Job &job, const Reporter &to, std::stop_token stop) {
        ++runs;
        const std::string url = std::get<DatabaseJob>(job).url;
        to.phase("Downloading");
        to.log("a word about " + url);
        to.progress(500, 1000, 7);
        if (url == "bad") throw Failure("It did not work.");
        while (hold && !stop.stop_requested()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (stop.stop_requested()) throw Cancelled();
        Outcome o;
        o.output = "C:/x/" + url;
        o.read = 1234;
        o.count = 12;
        o.size = 5000;
        o.filtered = true;
        return o;
    });
    int finished = 0;
    QObject::connect(&q, &QueueModel::finished, [&] { ++finished; });
    auto entry = [](const char *url) { return QueueModel::Entry{url, DatabaseJob{.url = url}}; };
    CHECK(!q.resumable() && q.summary() == "Nothing to download yet");
    q.add({entry("a"), entry("bad"), entry("c")});
    CHECK(q.running() && q.rowCount() == 3);
    q.add({entry("a"), entry("c")});
    CHECK(q.rowCount() == 3);                                       // they are in it already
    CHECK(until([&] { return q.index(0, QueueModel::Progress).data(QueueModel::PermilleRole).toInt() == 500; }));
    CHECK(q.index(0, QueueModel::State).data().toString().startsWith("Downloading") && q.index(0, QueueModel::Progress).data() == "50 %");
    CHECK(!q.canRemove(0) && q.canRemove(1));
    q.remove({0});
    CHECK(q.rowCount() == 3);
    q.stop();
    CHECK(until([&] { return !q.running(); }) && q.count(Stopped) == 1 && q.count(Waiting) == 2 && runs == 1 && q.resumable());
    CHECK(finished == 1);
    hold = false;
    q.resume();
    CHECK(until([&] { return q.count(Done) == 2 && !q.running(); }) && q.count(Failed) == 1 && runs == 4);     // one that fails does not hold up the next
    CHECK(q.index(1, QueueModel::State).data() == "Failed: It did not work." && q.index(0, QueueModel::State).data().toString().startsWith("12 of 1,234 games"));
    CHECK(q.output(0) == "C:/x/a" && q.output(1).isEmpty() && q.messages().join('\n').contains("a word about c"));
    q.add({entry("a")});                                            // done before: may be wanted again
    CHECK(q.rowCount() == 4 && until([&] { return !q.running(); }));
    q.clear();
    CHECK(q.rowCount() == 1 && q.summary() == "1 failed");
    q.again(0);
    CHECK(until([&] { return !q.running(); }) && q.count(Failed) == 1 && runs == 6);
    hold = true;
    q.add({entry("d")});
    q.remove({0});                                                  // above the running one
    CHECK(q.rowCount() == 1 && until([&] { return q.index(0, QueueModel::Progress).data(QueueModel::PermilleRole).toInt() == 500; }));
    // Going away with one running stops it and waits.
}

static DownloadModel::Service service(std::string &kept) {
    return {
        .catalog = [](const Reporter &, std::stop_token) {
            Catalog c(ld_catalog_create());
            ld_catalog_read_lists(c.get(), "standard", "https://x/standard/lichess_db_standard_rated_2013-02.pgn.zst\nhttps://x/standard/lichess_db_standard_rated_2013-01.pgn.zst\nhttps://x/standard/lichess_db_standard_rated_2012-12.pgn.zst\n",
                                  "lichess_db_standard_rated_2013-01.pgn.zst 121332\n");
            ld_catalog_read_lists(c.get(), "atomic", "https://x/atomic/lichess_db_atomic_rated_2015-01.pgn.zst\n", "");
            ld_catalog_read_lists(c.get(), "horde", "https://x/horde/lichess_db_horde_rated_2015-04.pgn.zst\n", "");
            return c;
        },
        .run = [](const Job &, const Reporter &, std::stop_token) { return Outcome{}; },
        .account = [](const std::string &t, std::stop_token) { if (t != "good") throw Failure("Not accepted."); return std::string("Me"); },
        .database = "https://db",
        .token = {[&kept] { return kept; }, [&kept](const std::string &t) { kept = t; return true; }}};
}

static void choices(const QString &file) {
    std::string kept;
    {
        Settings settings(file);
        DownloadModel m(service(kept), settings);
        auto set = [&](auto how) { m.change(how); };
        CHECK(m.now().source == Source::Games && m.problem() == "Enter the name of a player." && !m.now().folder.isEmpty());
        set([](Choices &c) { c.folder = "D:/Chess"; c.games.id = "thibault"; });
        CHECK(m.problem().isEmpty() && m.filterText() == "All games");
        set([](Choices &c) { c.filter.without_speeds = LD_BULLET; c.filter.min_moves = 10; c.filter.max_moves = 60; c.filter.standard_only = c.filter.mate_only = true; });
        CHECK(m.filterText() == "Only games: no bullet; 10 to 60 moves; standard chess only; ending in mate");
        set([](Choices &c) { c.games.perfs = "bullet"; });
        CHECK(m.problem().contains("leaves out the kind"));
        set([](Choices &c) { c.games.perfs = ""; c.filter.max_moves = 9; });
        CHECK(m.problem().contains("least number of moves") && !m.download());
        set([](Choices &c) { c.filter.max_moves = 0; c.from = QDate(2024, 1, 1); c.to = QDate(2024, 1, 31); });
        CHECK(m.filterText().contains("10 moves or more"));
        ExportJob e = std::get<ExportJob>(m.jobs().at(0).job);
        CHECK(e.until - e.since == 31ull * 86'400'000 - 1 && e.filter == m.filter() && e.folder == "D:/Chess" && m.jobs()[0].title == "Games of a player: thibault");
        set([](Choices &c) { c.from = QDate(2024, 2, 1); });
        CHECK(m.problem().contains("first day"));
        // What is meant for one kind does not reach another.
        set([](Choices &c) { c.games.kind = LD_STUDY; c.games.id = "https://lichess.org/study/abcdefgh"; });
        e = std::get<ExportJob>(m.jobs().at(0).job);
        CHECK(m.problem().isEmpty() && !e.since && !e.until);
        set([](Choices &c) { c.games.kind = LD_BOOKMARKS; c.from = c.to = {}; });
        CHECK(m.problem() == "This needs an access token.");
        set([](Choices &c) { c.games.token = "a b"; });
        CHECK(m.problem().contains("not a Lichess access token"));
        set([](Choices &c) { c.games.token = "good"; c.games.lines = true; });
        CHECK(m.problem().isEmpty() && !m.filterApplies() && m.filter().empty());
        m.checkToken();
        CHECK(until([&] { return m.tokenText() == "This is the token of Me."; }));
        set([](Choices &c) { c.games.token = "worse"; });
        CHECK(m.tokenText().isEmpty());
        m.checkToken();
        CHECK(until([&] { return m.tokenText() == "Not accepted."; }));
        set([](Choices &c) { c.games.token = "good"; });
        CHECK(kept.empty());
        CHECK(!QString::fromUtf8([&] { settings.write(); QFile f(file); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("token"); }()).contains("good"));

        set([](Choices &c) { c.source = Source::Standard; });
        CHECK(!m.problem().isEmpty());
        m.months().load();
        CHECK(m.months().loading() && until([&] { return !m.months().loading(); }));
        CHECK(m.months().rowCount() == 3 && m.months().index(0, 0).data() == "February 2013" && m.months().index(1, 2).data() == "121,332" && m.problem() == "Tick the months to download.");
        m.months().tickYear(0, true);
        CHECK(m.months().chosen().size() == 2 && m.months().chosen()[0].month == "2013-01" && m.problem().isEmpty() && m.summary().startsWith("2 months"));
        set([](Choices &c) { c.keepPacked = false; });
        DatabaseJob d = std::get<DatabaseJob>(m.jobs().at(0).job);
        CHECK(d.url == "https://db/standard/lichess_db_standard_rated_2013-01.pgn.zst" && d.checksums == "https://db/standard/sha256sums.txt" && d.filter.mate_only && d.filter.standard_only && !d.keepPacked);
        set([](Choices &c) { c.filter = {}; });
        CHECK(std::get<DatabaseJob>(m.jobs()[0].job).keepPacked && !m.makesFile());     // or nothing would be left
        set([](Choices &c) { c.filter.standard_only = c.filter.mate_only = true; c.source = Source::Variants; });
        m.months().showGroup(LD_VARIANTS);
        CHECK(m.months().sets() == QStringList({"Atomic", "Horde"}) && m.months().chosen().empty());
        m.months().tickAll(true);
        m.months().showSet(1);
        m.months().setData(m.months().index(0, 0), Qt::Checked, Qt::CheckStateRole);
        CHECK(m.months().ticked(0) && m.jobs().size() == 2 && m.jobs()[1].title == "Horde 2015-04");
        CHECK(!std::get<DatabaseJob>(m.jobs()[0].job).filter.standard_only && std::get<DatabaseJob>(m.jobs()[0].job).filter.mate_only);
        m.months().showGroup(LD_STANDARD);
        CHECK(m.months().ticked(0) && !m.months().ticked(2));
        set([](Choices &c) { c.filter.without_speeds = LD_ALL_SPEEDS; });
        CHECK(m.problem().contains("Every speed"));

        set([](Choices &c) { c.source = Source::Puzzles; c.puzzles.minRating = 1500; c.keepPacked = true; });
        d = std::get<DatabaseJob>(m.jobs().at(0).job);
        CHECK(m.problem().isEmpty() && m.makesFile() && d.puzzles->minRating == 1500 && !d.evaluations && d.filter.empty() && d.url.ends_with("lichess_db_puzzle.csv.zst"));
        set([](Choices &c) { c.source = Source::Evaluations; });
        CHECK(!m.makesFile() && std::get<DatabaseJob>(m.jobs()[0].job).evaluations);
        set([](Choices &c) { c.folder = "Chess"; });
        CHECK(m.problem().contains("whole path"));
        set([](Choices &c) { c.folder = "D:/Chess"; c.source = Source::Openings; c.rememberToken = true; });
        CHECK(std::holds_alternative<OpeningsJob>(m.jobs().at(0).job) && m.download() && until([&] { return !m.queue().running(); }) && kept == "good");
    }
    Settings settings(file);
    DownloadModel m(service(kept), settings);
    CHECK(m.now().source == Source::Openings && m.now().filter.mate_only && m.now().filter.without_speeds == LD_ALL_SPEEDS && m.now().folder == "D:/Chess");
    CHECK(m.now().games.token == "good" && m.now().games.id.empty() && m.now().games.kind == LD_BOOKMARKS);
    m.change([](Choices &c) { c.rememberToken = false; });
    CHECK(kept.empty());
    m.clearFilter();
    CHECK(m.now().filter.empty());
    settings.set("source", 99);
    settings.set("filter/withoutSpeeds", -3);
    settings.set("games/kind", "nonsense");
    DownloadModel odd(service(kept), settings);
    CHECK(odd.now().source == Source::Games && odd.now().filter.empty() && odd.now().games.kind == LD_USER_GAMES);
}

static void offline() {
    std::string kept;
    QTemporaryDir folder;
    Settings settings(folder.filePath("s.ini"));
    auto s = service(kept);
    s.catalog = [](const Reporter &, std::stop_token) -> Catalog { throw Failure("No network."); };
    DownloadModel m(s, settings);
    m.change([](Choices &c) { c.source = Source::Standard; });
    m.months().load();
    CHECK(until([&] { return !m.months().loading(); }) && m.problem() == "No network." && m.months().rowCount() == 0 && m.jobs().empty());
    m.months().tickAll(true);
    m.months().tickYear(0, true);
    CHECK(!m.months().ticked(0) && !m.download());
}

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    QCoreApplication app(argc, argv);
    QTemporaryDir folder;
    queue();
    choices(folder.filePath("settings.ini"));
    offline();
    std::println("{} checks failed.", bad);
    return bad != 0;
}
