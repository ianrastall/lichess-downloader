#include "download_model.hpp"
#include <QDateTime>
#include <QDir>
#include <QStandardPaths>
#include <array>

DownloadModel::DownloadModel(Service service, Settings &settings, QObject *parent)
    : QObject(parent), service_(std::move(service)), settings_(settings), months_(service_.catalog), queue_(service_.run), checking_(this), measuring_(this) {
    load();
    measure();
    connect(&months_, &MonthsModel::changed, this, &DownloadModel::changed);
    connect(&queue_, &QueueModel::finished, this, [this] { measured_.clear(); measure(); });
}

QString DownloadModel::title(Source s) {
    static const std::array names{tr("Players and API"), tr("Standard games"), tr("Variants"), tr("Broadcasts"), tr("Puzzles"), tr("Evaluations"), tr("Openings")};
    return names[size_t(s)];
}
QString DownloadModel::about(Source s) {
    static const std::array texts{
        tr("Games of one player, a tournament, a study or a broadcast, straight from Lichess."),
        tr("Every rated standard game of a month, from the open database."),
        tr("Every rated game of a variant, by month, from the open database."),
        tr("Games of over-the-board tournaments that Lichess broadcast, by month."),
        tr("All puzzles of Lichess, with their ratings and themes."),
        tr("All positions that Lichess has evaluated with Stockfish. This file is very large."),
        tr("The names and ECO codes of the openings, with their moves and positions.")};
    return texts[size_t(s)];
}
QString DownloadModel::kindTitle(ld_kind k) {
    static const std::array names{tr("Games of a player"), tr("Games by ID"), tr("Games of an arena tournament"), tr("Games of a Swiss tournament"), tr("Report of a Swiss tournament (TRF)"),
        tr("Study"), tr("Chapter of a study"), tr("All studies of a player"), tr("Broadcast"), tr("Round of a broadcast"), tr("My imported games"), tr("My bookmarked games")};
    static_assert(std::tuple_size_v<decltype(names)> == LD_KINDS);
    return names[size_t(k)];
}
QString DownloadModel::idTitle(ld_kind k) {
    switch (k) {
    case LD_USER_GAMES: case LD_USER_STUDIES: return tr("Player");
    case LD_GAMES_BY_ID: return tr("Games");
    case LD_ARENA_GAMES: case LD_SWISS_GAMES: case LD_SWISS_REPORT: return tr("Tournament");
    case LD_STUDY: return tr("Study");
    case LD_STUDY_CHAPTER: return tr("Chapter");
    case LD_BROADCAST: return tr("Broadcast");
    case LD_BROADCAST_ROUND: return tr("Round");
    default: return {};
    }
}
QString DownloadModel::idExample(ld_kind k) {
    switch (k) {
    case LD_USER_GAMES: case LD_USER_STUDIES: return tr("Name, or the address of the profile");
    case LD_GAMES_BY_ID: return tr("IDs or addresses, with spaces between");
    case LD_STUDY_CHAPTER: return tr("Address of the chapter");
    default: return tr("ID, or the address of the page");
    }
}

bool DownloadModel::manyGames() const {
    const ld_kind k = now_.games.kind;
    return k == LD_USER_GAMES || k == LD_GAMES_BY_ID || k == LD_ARENA_GAMES || k == LD_SWISS_GAMES || k == LD_BOOKMARKS;
}
bool DownloadModel::filterApplies() const {
    switch (now_.source) {
    case Source::Games: return now_.games.kind != LD_SWISS_REPORT && !(manyGames() && now_.games.lines);
    case Source::Standard: case Source::Variants: case Source::Broadcasts: return true;
    default: return false;
    }
}
Filter DownloadModel::filter() const {
    if (!filterApplies()) return {};
    Filter f = now_.filter;
    // Nothing would be left.
    if (now_.source == Source::Variants) f.standard_only = false;
    return f;
}
bool DownloadModel::makesFile() const {
    if (!fromDatabase()) return false;
    const ld_puzzle_options p = now_.puzzles.options();
    return now_.unpack || !filter().empty() || (now_.source == Source::Puzzles && !ld_puzzles_plain(&p)) || (now_.source == Source::Evaluations && !ld_evaluations_plain(&now_.evaluations));
}

static QString range(uint32_t least, uint32_t most, const QString &unit) {
    return least && most ? QObject::tr("%1 to %2 %3").arg(least).arg(most).arg(unit) : least ? QObject::tr("%1 %2 or more").arg(least).arg(unit) : QObject::tr("%1 %2 at most").arg(most).arg(unit);
}
QString DownloadModel::filterText() const {
    const Filter f = filter();
    if (f.empty()) return tr("All games");
    QStringList parts, out;
    static const std::array speeds{std::pair(LD_ULTRABULLET, tr("ultrabullet")), std::pair(LD_BULLET, tr("bullet")), std::pair(LD_BLITZ, tr("blitz")),
        std::pair(LD_RAPID, tr("rapid")), std::pair(LD_CLASSICAL, tr("classical")), std::pair(LD_CORRESPONDENCE, tr("correspondence"))};
    for (const auto &[bit, name] : speeds) if (f.without_speeds & uint32_t(bit)) out << name;
    if (!out.isEmpty()) parts << tr("no %1").arg(out.join(", "));
    if (f.min_moves || f.max_moves) parts << range(f.min_moves, f.max_moves, tr("moves"));
    if (f.standard_only) parts << tr("standard chess only");
    if (f.mate_only) parts << tr("ending in mate");
    if (f.min_elo || f.max_elo) parts << tr("both players rated %1").arg(range(f.min_elo, f.max_elo, {}).simplified());
    if (f.min_average || f.max_average) parts << tr("average rating %1").arg(range(f.min_average, f.max_average, {}).simplified());
    if (f.no_bots) parts << tr("no bots");
    if (f.evaluated_only) parts << tr("with evaluations");
    if (f.played_out_only) parts << tr("played out");
    return tr("Only games: ") + parts.join("; ");
}

ExportJob DownloadModel::wanted() const {
    ExportJob j = now_.games;
    j.folder = now_.folder.toStdString();
    j.filter = filter();
    const bool dated = j.kind == LD_USER_GAMES || j.kind == LD_BOOKMARKS;
    j.since = dated && now_.from.isValid() ? uint64_t(std::max<qint64>(0, now_.from.startOfDay().toMSecsSinceEpoch())) : 0;
    j.until = dated && now_.to.isValid() ? uint64_t(std::max<qint64>(0, now_.to.addDays(1).startOfDay().toMSecsSinceEpoch() - 1)) : 0;
    return j;
}
QString DownloadModel::problem() const {
    if (filterApplies()) {
        const Filter f = filter();
        if (f.max_moves && f.min_moves > f.max_moves) return tr("The least number of moves is larger than the most.");
        if (f.max_elo && f.min_elo > f.max_elo) return tr("The lowest rating is higher than the highest.");
        if (f.max_average && f.min_average > f.max_average) return tr("The lowest average is higher than the highest.");
        if (f.without_speeds == LD_ALL_SPEEDS) return tr("Every speed is left out, so no games would remain.");
    }
    switch (now_.source) {
    case Source::Games: {
        const ExportJob j = wanted();
        ld_request r{};
        ld_error e{};
        char perfs[256];
        const ld_export w = j.wanted();
        const bool good = ld_plan(&w, &r, &e) == LD_OK, token = good && r.needs_token && QString::fromStdString(j.token).trimmed().isEmpty();
        ld_request_clear(&r);
        if (!good) return QString::fromUtf8(e.text);
        if (token) return tr("This needs an access token.");
        if (j.kind == LD_USER_GAMES && !ld_perfs_for(&j.filter, j.perfs.c_str(), perfs)) return tr("The filter leaves out the kind of games that is chosen.");
        try { cleanToken(j.token); } catch (const Failure &x) { return QString::fromUtf8(x.what()); }
        break;
    }
    case Source::Standard: case Source::Variants: case Source::Broadcasts:
        if (months_.loading()) return tr("Asking Lichess which months there are…");
        if (!months_.loaded()) return months_.trouble().isEmpty() ? tr("The list of months is not here yet.") : months_.trouble();
        if (months_.chosen().empty()) return tr("Tick the months to download.");
        break;
    case Source::Puzzles:
        if (now_.puzzles.maxRating && now_.puzzles.minRating > now_.puzzles.maxRating) return tr("The lowest rating is higher than the highest.");
        break;
    default: break;
    }
    return now_.folder.trimmed().isEmpty() ? tr("Choose a folder to save in.") : !QDir::isAbsolutePath(now_.folder) ? tr("The folder has to be a whole path, such as D:\\Chess.") : QString();
}

std::vector<QueueModel::Entry> DownloadModel::jobs() const {
    std::vector<QueueModel::Entry> out;
    DatabaseJob j;
    j.folder = now_.folder.toStdString();
    j.verify = now_.verify;
    j.unpack = now_.unpack;
    j.keepPacked = now_.keepPacked || !makesFile();
    j.filter = filter();
    j.checksums = service_.database + "/sha256sums.txt";
    switch (now_.source) {
    case Source::Games: {
        const ExportJob e = wanted();
        const QString id = QString::fromStdString(e.id).simplified();
        out.push_back({idTitle(e.kind).isEmpty() ? kindTitle(e.kind) : tr("%1: %2").arg(kindTitle(e.kind), id.size() > 60 ? id.left(59) + "…" : id), e});
        break;
    }
    case Source::Standard: case Source::Variants: case Source::Broadcasts:
        for (const auto &m : months_.chosen()) {
            const std::string base = service_.database + "/" + m.set.toStdString() + "/";
            j.url = base + m.name.toStdString();
            j.checksums = base + "sha256sums.txt";
            out.push_back({tr("%1 %2").arg(m.title, m.month), j});
        }
        break;
    case Source::Puzzles:
        j.url = service_.database + "/lichess_db_puzzle.csv.zst";
        j.puzzles = now_.puzzles;
        out.push_back({title(now_.source), j});
        break;
    case Source::Evaluations:
        j.url = service_.database + "/lichess_db_eval.jsonl.zst";
        j.evaluations = now_.evaluations;
        out.push_back({title(now_.source), j});
        break;
    case Source::Openings: {
        OpeningsJob o = now_.openings;
        o.folder = j.folder;
        out.push_back({title(now_.source), o});
        break;
    }
    }
    return out;
}
QString DownloadModel::summary() const {
    const QString room = free_ == UINT64_MAX ? QString() : tr("  ·  %1 free in the folder").arg(QString::fromStdString(sizeText(free_)));
    if (now_.source == Source::Standard || now_.source == Source::Variants || now_.source == Source::Broadcasts) {
        const auto chosen = months_.chosen();
        uint64_t size = 0, games = 0;
        for (const auto &m : chosen) { size += m.size; games += m.games; }
        QString text = chosen.size() == 1 ? tr("1 month") : tr("%1 months").arg(chosen.size());
        if (size) text += tr("  ·  %1 to download").arg(QString::fromStdString(sizeText(size)));
        if (games) text += tr("  ·  %1 games").arg(grouped(games));
        if (free_ != UINT64_MAX && size > free_) return text + tr("  ·  not enough room: %1 free").arg(QString::fromStdString(sizeText(free_)));
        return text + room;
    }
    if (now_.source == Source::Puzzles && months_.puzzles()) return tr("%1 puzzles").arg(grouped(months_.puzzles())) + room;
    if (now_.source == Source::Evaluations && months_.evaluations()) return tr("%1 positions").arg(grouped(months_.evaluations())) + room;
    return now_.source == Source::Games && filterApplies() ? filterText() : title(now_.source) + room;
}
bool DownloadModel::download() {
    if (!problem().isEmpty()) return false;
    keepToken();
    settings_.write();
    queue_.add(jobs());
    return true;
}
void DownloadModel::clearFilter() { change([](Choices &c) { c.filter = {}; }); }

void DownloadModel::checkToken() {
    tokenText_ = tr("Asking Lichess…");
    checkedToken_ = now_.games.token;
    emit tokenChecked();
    checking_.start([this, account = service_.account, token = now_.games.token](std::stop_token stop) {
        QString text;
        try { text = tr("This is the token of %1.").arg(QString::fromStdString(account(token, stop))); }
        catch (const Cancelled &) {} catch (const std::exception &e) { text = QString::fromUtf8(e.what()); }
        return [this, text, token] {
            if (token != now_.games.token) return;      // about one that is no longer there
            tokenText_ = text;
            emit tokenChecked();
        };
    });
}
void DownloadModel::measure() {
    if (measured_ == now_.folder) return;
    measured_ = now_.folder;
    measuring_.start([this, folder = now_.folder](std::stop_token) {
        // Up to the first folder that is there already
        QString there = folder;
        while (!there.isEmpty() && !QFileInfo::exists(there) && QFileInfo(there).path() != there) there = QFileInfo(there).path();
        const uint64_t room = there.isEmpty() ? UINT64_MAX : ld_free_space(there.toUtf8().constData());
        return [this, folder, room] { if (folder == now_.folder) { free_ = room; emit changed(); } };
    });
}
void DownloadModel::changedChoice() {
    if (now_.games.token != checkedToken_ && !tokenText_.isEmpty()) { tokenText_.clear(); emit tokenChecked(); }
    save();
    if (!now_.rememberToken) keepToken();
    measure();
    emit changed();
}

// ---- What is remembered. Names of players and dates are not: each download has its own.

static constexpr std::pair<const char *, uint32_t ld_filter::*> Numbers[] = {
    {"filter/minMoves", &ld_filter::min_moves}, {"filter/maxMoves", &ld_filter::max_moves}, {"filter/minElo", &ld_filter::min_elo}, {"filter/maxElo", &ld_filter::max_elo},
    {"filter/minAverage", &ld_filter::min_average}, {"filter/maxAverage", &ld_filter::max_average}, {"filter/withoutSpeeds", &ld_filter::without_speeds}};
static constexpr std::pair<const char *, bool ld_filter::*> Flags[] = {
    {"filter/standardOnly", &ld_filter::standard_only}, {"filter/mateOnly", &ld_filter::mate_only}, {"filter/noBots", &ld_filter::no_bots},
    {"filter/evaluatedOnly", &ld_filter::evaluated_only}, {"filter/playedOutOnly", &ld_filter::played_out_only}};
static constexpr std::pair<const char *, bool ExportJob::*> Contents[] = {
    {"games/lines", &ExportJob::lines}, {"games/clocks", &ExportJob::clocks}, {"games/evaluations", &ExportJob::evals}, {"games/opening", &ExportJob::opening},
    {"games/literate", &ExportJob::literate}, {"games/accuracy", &ExportJob::accuracy}, {"games/comments", &ExportJob::comments}, {"games/variations", &ExportJob::variations}};
static constexpr std::pair<const char *, bool Choices::*> Ways[] = {
    {"verify", &Choices::verify}, {"unpack", &Choices::unpack}, {"keepPacked", &Choices::keepPacked}, {"rememberToken", &Choices::rememberToken}};

void DownloadModel::load() {
    Choices &c = now_;
    c.source = Source(settings_.number("source", 0, 0, Sources - 1));
    for (auto [name, field] : Numbers) c.filter.*field = uint32_t(settings_.number(name, 0, 0, field == &ld_filter::without_speeds ? int(LD_ALL_SPEEDS) : 9999));
    for (auto [name, field] : Flags) c.filter.*field = settings_.flag(name, false);
    for (auto [name, field] : Contents) c.games.*field = settings_.flag(name, c.games.*field);
    for (auto [name, field] : Ways) c.*field = settings_.flag(name, c.*field);
    c.games.kind = ld_kind(settings_.number("games/kind", 0, 0, LD_KINDS - 1));
    c.openings.format = ld_table(settings_.number("openings/format", LD_JSON, LD_CSV, LD_JSON));
    c.folder = settings_.text("folder", QDir(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).filePath("Lichess"));
    if (c.rememberToken) c.games.token = savedToken_ = service_.token.load();
}
void DownloadModel::save() {
    const Choices &c = now_;
    settings_.set("source", int(c.source));
    for (auto [name, field] : Numbers) settings_.set(name, c.filter.*field);
    for (auto [name, field] : Flags) settings_.set(name, c.filter.*field);
    for (auto [name, field] : Contents) settings_.set(name, c.games.*field);
    for (auto [name, field] : Ways) settings_.set(name, c.*field);
    settings_.set("games/kind", int(c.games.kind));
    settings_.set("openings/format", int(c.openings.format));
    settings_.set("folder", c.folder);
}
// Never into the file of settings, and not with every letter that is typed.
void DownloadModel::keepToken() {
    const std::string keep = now_.rememberToken ? now_.games.token : std::string();
    if (keep != savedToken_ && service_.token.save(keep)) savedToken_ = keep;
}
