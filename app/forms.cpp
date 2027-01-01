#include "forms.hpp"
#include <QGridLayout>
#include <QHeaderView>
#include <QSignalBlocker>

QCheckBox *Form::tick(const QString &text, Get get, Set set, const QString &tip) {
    auto *b = new QCheckBox(text);
    b->setToolTip(tip);
    connect(b, &QCheckBox::toggled, this, [this, set](bool on) { model_.change([&](Choices &c) { set(c, on); }); });
    shows_.push_back([this, b, get] { const QSignalBlocker quiet(b); b->setChecked(get(model_.now())); });
    return b;
}
QSpinBox *Form::number(const QString &name, int most, Get get, Set set, const QString &none, int least) {
    auto *b = new QSpinBox;
    b->setRange(least, most);
    b->setSpecialValueText(none);
    b->setAccessibleName(name);
    b->setToolTip(name);
    connect(b, &QSpinBox::valueChanged, this, [this, set](int v) { model_.change([&](Choices &c) { set(c, v); }); });
    shows_.push_back([this, b, get] { const QSignalBlocker quiet(b); if (b->value() != get(model_.now())) b->setValue(get(model_.now())); });
    return b;
}
QComboBox *Form::choice(const QString &name, const QStringList &texts, Get get, Set set) {
    auto *b = new QComboBox;
    b->addItems(texts);
    b->setAccessibleName(name);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    b->setMinimumContentsLength(6);
    b->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    connect(b, &QComboBox::currentIndexChanged, this, [this, set](int v) { model_.change([&](Choices &c) { set(c, v); }); });
    shows_.push_back([this, b, get] { const QSignalBlocker quiet(b); b->setCurrentIndex(get(model_.now())); });
    return b;
}
QLineEdit *Form::line(const QString &name, const QString &example, std::function<std::string &(Choices &)> field) {
    auto *b = new QLineEdit;
    b->setAccessibleName(name);
    b->setPlaceholderText(example);
    connect(b, &QLineEdit::textChanged, this, [this, field](const QString &t) { model_.change([&](Choices &c) { field(c) = t.toStdString(); }); });
    shows_.push_back([this, b, field] {
        Choices c = model_.now();
        const QString t = QString::fromStdString(field(c));
        const QSignalBlocker quiet(b);
        if (b->text() != t) b->setText(t);
    });
    return b;
}
QWidget *Form::pair(const QString &between, QWidget *first, QWidget *second) {
    auto *w = new QWidget;
    auto *row = new QHBoxLayout(w);
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(first, 1);
    if (!between.isEmpty()) row->addWidget(new QLabel(between));
    row->addWidget(second, 1);
    return w;
}
QLabel *Form::note(const QString &text) {
    auto *l = new QLabel(text);
    l->setWordWrap(true);
    l->setForegroundRole(QPalette::PlaceholderText);
    return l;
}
static QFormLayout *formIn(QWidget *w) {
    auto *f = new QFormLayout(w);
    f->setContentsMargins(0, 0, 0, 0);
    f->setVerticalSpacing(8);
    f->setHorizontalSpacing(12);
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    f->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    return f;
}

// ---- The filter

FilterForm::FilterForm(DownloadModel &model) : Form(model) {
    auto *all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0);
    auto *box = new QGroupBox(tr("Keep only some games"));
    all->addWidget(box);
    all->addStretch(1);
    auto *in = new QVBoxLayout(box);
    in->setSpacing(7);

    in->addWidget(new QLabel(tr("Leave out")));
    auto *speeds = new QGridLayout;
    speeds->setVerticalSpacing(5);
    int n = 0;
    for (auto [bit, text, tip] : {std::tuple(LD_BULLET, tr("&Bullet"), tr("Less than 3 minutes for 40 moves")), std::tuple(LD_ULTRABULLET, tr("&Ultrabullet"), tr("Less than 30 seconds for 40 moves")),
             std::tuple(LD_BLITZ, tr("Blit&z"), tr("3 to 8 minutes for 40 moves")), std::tuple(LD_RAPID, tr("&Rapid"), tr("8 to 25 minutes for 40 moves")),
             std::tuple(LD_CLASSICAL, tr("&Classical"), tr("25 minutes or more for 40 moves")), std::tuple(LD_CORRESPONDENCE, tr("C&orrespondence"), tr("Days for each move"))}) {
        auto *b = tick(text, [bit](const Choices &c) { return (c.filter.without_speeds & uint32_t(bit)) != 0; },
            [bit](Choices &c, int on) { c.filter.without_speeds = on ? c.filter.without_speeds | uint32_t(bit) : c.filter.without_speeds & ~uint32_t(bit); }, tip);
        b->setAccessibleName(tr("Leave out %1").arg(text).remove('&'));
        speeds->addWidget(b, n / 2, n % 2);
        ++n;
    }
    in->addLayout(speeds);
    standard_ = tick(tr("&Standard chess only"), [](const Choices &c) { return c.filter.standard_only; }, [](Choices &c, int on) { c.filter.standard_only = on; },
        tr("Leaves out variants, and games that began from another position"));
    in->addWidget(standard_);
    in->addWidget(tick(tr("Ends in check&mate"), [](const Choices &c) { return c.filter.mate_only; }, [](Choices &c, int on) { c.filter.mate_only = on; },
        tr("The last move of the game gives mate. Games that were resigned, drawn or lost on time are left out")));

    auto *ranges = new QFormLayout;
    ranges->setVerticalSpacing(7);
    ranges->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto range = [&](const QString &text, const QString &what, int most, uint32_t ld_filter::*low, uint32_t ld_filter::*high, const QString &tip) {
        auto *a = number(tr("Least %1").arg(what), most, [low](const Choices &c) { return int(c.filter.*low); }, [low](Choices &c, int v) { c.filter.*low = uint32_t(v); }, tr("any"));
        auto *b = number(tr("Most %1").arg(what), most, [high](const Choices &c) { return int(c.filter.*high); }, [high](Choices &c, int v) { c.filter.*high = uint32_t(v); }, tr("any"));
        if (most > 1000) for (auto *s : {a, b}) s->setSingleStep(100);
        auto *label = new QLabel(text);
        label->setToolTip(tip);
        label->setBuddy(a);
        ranges->addRow(label, pair(tr("to"), a, b));
    };
    range(tr("Mo&ves"), tr("number of moves"), 999, &ld_filter::min_moves, &ld_filter::max_moves, tr("Full moves, as they are numbered: one of White and one of Black"));
    range(tr("Ratin&gs"), tr("rating of both players"), 4000, &ld_filter::min_elo, &ld_filter::max_elo, tr("Both players have to be within these"));
    range(tr("Average"), tr("average rating"), 4000, &ld_filter::min_average, &ld_filter::max_average, tr("Of the two ratings"));
    in->addLayout(ranges);
    in->addWidget(tick(tr("No bo&ts"), [](const Choices &c) { return c.filter.no_bots; }, [](Choices &c, int on) { c.filter.no_bots = on; }));
    in->addWidget(tick(tr("With computer &evaluations"), [](const Choices &c) { return c.filter.evaluated_only; }, [](Choices &c, int on) { c.filter.evaluated_only = on; },
        tr("About six games in a hundred have them")));
    in->addWidget(tick(tr("&Played to an end"), [](const Choices &c) { return c.filter.played_out_only; }, [](Choices &c, int on) { c.filter.played_out_only = on; },
        tr("Leaves out games that were abandoned, aborted or ended for breaking the rules")));
    clear_ = new QPushButton(tr("C&lear Filter"));
    connect(clear_, &QPushButton::clicked, &model_, &DownloadModel::clearFilter);
    in->addWidget(clear_, 0, Qt::AlignLeft);
}
void FilterForm::refresh() {
    Form::refresh();
    setVisible(model_.filterApplies());
    standard_->setVisible(model_.now().source != Source::Variants);
    clear_->setEnabled(!model_.now().filter.empty());
}

// ---- The API

static constexpr const char *Perfs[] = {"", "ultraBullet", "bullet", "blitz", "rapid", "classical", "correspondence", "chess960", "crazyhouse", "antichess", "atomic", "horde", "kingOfTheHill", "racingKings", "threeCheck"};

GamesForm::GamesForm(DownloadModel &model) : Form(model) {
    form_ = formIn(this);
    QStringList kinds;
    for (int k = 0; k < LD_KINDS; ++k) kinds << DownloadModel::kindTitle(ld_kind(k));
    kind_ = choice(tr("What"), kinds, [](const Choices &c) { return int(c.games.kind); }, [](Choices &c, int v) { c.games.kind = ld_kind(v); });
    kind_->setMaxVisibleItems(LD_KINDS);
    form_->addRow(tr("&What"), kind_);

    id_ = line({}, {}, [](Choices &c) -> std::string & { return c.games.id; });
    ids_ = new QPlainTextEdit;
    ids_->setTabChangesFocus(true);
    ids_->setFixedHeight(fontMetrics().height() * 5);
    connect(ids_, &QPlainTextEdit::textChanged, this, [this] { model_.change([&](Choices &c) { c.games.id = ids_->toPlainText().toStdString(); }); });
    idName_ = new QLabel;
    auto *both = new QWidget;
    auto *column = new QVBoxLayout(both);
    column->setContentsMargins(0, 0, 0, 0);
    column->addWidget(id_);
    column->addWidget(ids_);
    form_->addRow(idName_, both);

    opponent_ = line(tr("Opponent"), tr("anybody"), [](Choices &c) -> std::string & { return c.games.opponent; });
    form_->addRow(tr("Oppo&nent"), opponent_);
    player_ = line(tr("Only games of"), tr("anybody"), [](Choices &c) -> std::string & { return c.games.player; });
    form_->addRow(tr("Onl&y games of"), player_);
    perf_ = choice(tr("Kind of game"), {tr("All"), tr("Ultrabullet"), tr("Bullet"), tr("Blitz"), tr("Rapid"), tr("Classical"), tr("Correspondence"), tr("Chess960"), tr("Crazyhouse"), tr("Antichess"), tr("Atomic"),
                                         tr("Horde"), tr("King of the Hill"), tr("Racing Kings"), tr("Three-check")},
        [](const Choices &c) { int i = int(std::size(Perfs)) - 1; while (i > 0 && c.games.perfs != Perfs[i]) --i; return i; }, [](Choices &c, int v) { c.games.perfs = Perfs[v]; });
    perf_->setMaxVisibleItems(int(std::size(Perfs)));
    form_->addRow(tr("&Kind of game"), perf_);
    rated_ = choice(tr("Rated"), {tr("Rated and casual"), tr("Rated only"), tr("Casual only")}, [](const Choices &c) { return int(c.games.rated); }, [](Choices &c, int v) { c.games.rated = ld_choice(v); });
    color_ = choice(tr("Colour"), {tr("Either colour"), tr("Playing White"), tr("Playing Black")}, [](const Choices &c) { return int(c.games.white); }, [](Choices &c, int v) { c.games.white = ld_choice(v); });
    form_->addRow(tr("Games"), pair({}, rated_, color_));
    analysed_ = choice(tr("Analysed"), {tr("Analysed by the computer or not"), tr("Analysed only"), tr("Not analysed only")}, [](const Choices &c) { return int(c.games.analysed); }, [](Choices &c, int v) { c.games.analysed = ld_choice(v); });
    form_->addRow(QString(), analysed_);

    for (int i = 0; i < 2; ++i) {
        const auto field = i ? &Choices::to : &Choices::from;
        dated_[i] = new QCheckBox;
        dated_[i]->setAccessibleName(i ? tr("Up to a day") : tr("From a day on"));
        dates_[i] = new QDateEdit;
        dates_[i]->setCalendarPopup(true);
        dates_[i]->setDisplayFormat("d MMM yyyy");
        dates_[i]->setDateRange(QDate(2010, 1, 1), QDate(2099, 12, 31));
        dates_[i]->setDate(i ? QDate::currentDate() : QDate::currentDate().addYears(-1));
        dates_[i]->setAccessibleName(i ? tr("Last day") : tr("First day"));
        dates_[i]->setEnabled(false);
        const auto set = [this, i, field] {
            dates_[i]->setEnabled(dated_[i]->isChecked());
            model_.change([&](Choices &c) { c.*field = dated_[i]->isChecked() ? dates_[i]->date() : QDate(); });
        };
        connect(dated_[i], &QCheckBox::toggled, this, set);
        connect(dates_[i], &QDateEdit::dateChanged, this, set);
        datesRow_[i] = new QWidget;
        auto *row = new QHBoxLayout(datesRow_[i]);
        row->setContentsMargins(0, 0, 0, 0);
        row->addWidget(dated_[i]);
        row->addWidget(dates_[i], 1);
        form_->addRow(i ? tr("To the day") : tr("From the day"), datesRow_[i]);
    }
    max_ = number(tr("At most this many games"), 10'000'000, [](const Choices &c) { return int(c.games.max); }, [](Choices &c, int v) { c.games.max = uint64_t(v); }, tr("all"));
    max_->setSingleStep(100);
    max_->setGroupSeparatorShown(true);
    max_->setToolTip(tr("Counted before the filter"));
    order_ = choice(tr("Order"), {tr("Newest first"), tr("Oldest first")}, [](const Choices &c) { return int(c.games.ascending == LD_YES); }, [](Choices &c, int v) { c.games.ascending = v ? LD_YES : LD_ANY; });
    form_->addRow(tr("&At most"), pair({}, max_, order_));

    format_ = choice(tr("Save as"), {tr("PGN"), tr("NDJSON, one game a line")}, [](const Choices &c) { return int(c.games.lines); }, [](Choices &c, int v) { c.games.lines = v; });
    form_->addRow(tr("Save as"), format_);
    contents_ = new QWidget;
    auto *grid = new QGridLayout(contents_);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setVerticalSpacing(5);
    auto add = [&](const QString &text, bool ExportJob::*field, int row, int at, const QString &tip = {}) {
        auto *b = tick(text, [field](const Choices &c) { return c.games.*field; }, [field](Choices &c, int on) { c.games.*field = on; }, tip);
        grid->addWidget(b, row, at);
        return b;
    };
    clocks_ = add(tr("Clock times"), &ExportJob::clocks, 0, 0);
    evals_ = add(tr("Evaluations"), &ExportJob::evals, 0, 1);
    opening_ = add(tr("Opening names"), &ExportJob::opening, 1, 0);
    literate_ = add(tr("Comments in words"), &ExportJob::literate, 1, 1, tr("Such as “Blunder. Nf3 was best.”"));
    accuracy_ = add(tr("Accuracy"), &ExportJob::accuracy, 2, 0);
    comments_ = add(tr("Comments"), &ExportJob::comments, 3, 0);
    variations_ = add(tr("Variations"), &ExportJob::variations, 3, 1);
    form_->addRow(tr("With"), contents_);

    token_ = line(tr("Access token"), tr("optional; only for what is private"), [](Choices &c) -> std::string & { return c.games.token; });
    token_->setEchoMode(QLineEdit::Password);
    token_->setToolTip(tr("Made at lichess.org/account/oauth/token. It is sent to lichess.org only. Lichess sends games faster with one."));
    check_ = new QPushButton(tr("C&heck"));
    check_->setAccessibleName(tr("Check the access token"));
    connect(check_, &QPushButton::clicked, &model_, &DownloadModel::checkToken);
    tokenSays_ = note({});
    tokenRow_ = new QWidget;
    auto *rows = new QGridLayout(tokenRow_);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setVerticalSpacing(5);
    rows->addWidget(token_, 0, 0);
    rows->addWidget(check_, 0, 1);
    rows->addWidget(tick(tr("Remember it on this computer"), [](const Choices &c) { return c.rememberToken; }, [](Choices &c, int on) { c.rememberToken = on; }, tr("In the Credential Manager of Windows, which encrypts it")), 1, 0, 1, 2);
    auto *make = new QLabel(tr("<a href=\"https://lichess.org/account/oauth/token\">Make one on Lichess</a>"));
    make->setOpenExternalLinks(true);
    make->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    rows->addWidget(make, 2, 0, 1, 2);
    rows->addWidget(tokenSays_, 3, 0, 1, 2);
    form_->addRow(tr("Access token"), tokenRow_);
    connect(&model_, &DownloadModel::tokenChecked, this, [this] { tokenSays_->setText(model_.tokenText()); tokenSays_->setVisible(!model_.tokenText().isEmpty()); });
    tokenSays_->hide();
}
void GamesForm::refresh() {
    Form::refresh();
    const Choices &c = model_.now();
    const ld_kind k = c.games.kind;
    const bool user = k == LD_USER_GAMES, games = model_.manyGames(), tournament = k == LD_ARENA_GAMES || k == LD_SWISS_GAMES, several = k == LD_GAMES_BY_ID;
    const QString name = DownloadModel::idTitle(k);
    idName_->setText(name);
    for (QWidget *w : std::initializer_list<QWidget *>{id_, ids_}) w->setAccessibleName(name);
    id_->setPlaceholderText(DownloadModel::idExample(k));
    ids_->setPlaceholderText(DownloadModel::idExample(k));
    if (const QString t = QString::fromStdString(c.games.id); ids_->toPlainText() != t) { const QSignalBlocker quiet(ids_); ids_->setPlainText(t); }
    id_->setVisible(!several);
    ids_->setVisible(several);
    form_->setRowVisible(id_->parentWidget(), !name.isEmpty());
    for (QWidget *w : std::initializer_list<QWidget *>{opponent_, perf_, rated_->parentWidget(), analysed_}) form_->setRowVisible(w, user);
    form_->setRowVisible(player_, tournament);
    for (QWidget *w : std::initializer_list<QWidget *>{datesRow_[0], datesRow_[1], max_->parentWidget()}) form_->setRowVisible(w, user || k == LD_BOOKMARKS);
    form_->setRowVisible(format_, games);
    const bool contents = k != LD_SWISS_REPORT && k != LD_IMPORTS, rounds = k == LD_BROADCAST || k == LD_BROADCAST_ROUND;
    form_->setRowVisible(contents_, contents);
    for (auto *b : {evals_, opening_}) b->setVisible(games);
    literate_->setVisible(games && !tournament);
    literate_->setEnabled(!c.games.lines);
    accuracy_->setVisible(games);
    accuracy_->setEnabled(c.games.lines);
    accuracy_->setToolTip(tr("With NDJSON only"));
    comments_->setVisible(!games);
    variations_->setVisible(!games && !rounds);
    check_->setEnabled(!c.games.token.empty());
}

// ---- Months of the open database

MonthsForm::MonthsForm(DownloadModel &model) : Form(model) {
    auto *all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0);
    set_ = new QComboBox;
    set_->setAccessibleName(tr("Variant"));
    set_->setMaxVisibleItems(12);
    connect(set_, &QComboBox::activated, this, [this](int i) { model_.months().showSet(i); });
    all->addWidget(set_);

    auto *row = new QHBoxLayout;
    auto button = [&](const QString &text, const QString &tip, auto act) {
        auto *b = new QPushButton(text);
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, this, act);
        row->addWidget(b);
        return b;
    };
    year_ = button(tr("Whole &Year"), tr("Ticks every month of the year that is marked in the list, or unticks them"), [this] {
        auto &m = model_.months();
        const int at = std::max(0, table_->currentIndex().row());
        const QString year = m.index(at, 0).data().toString().right(4);
        bool every = true;
        for (int i = 0; i < m.rowCount(); ++i) every &= m.index(i, 0).data().toString().right(4) != year || m.ticked(i);
        m.tickYear(at, !every);
    });
    all_ = button(tr("Tick &All"), {}, [this] { model_.months().tickAll(true); });
    none_ = button(tr("Tick &None"), {}, [this] { model_.months().tickAll(false); });
    row->addStretch(1);
    again_ = button(tr("As&k Again"), tr("Asks Lichess once more which months there are"), [this] { model_.months().load(); });
    all->addLayout(row);

    table_ = new QTableView;
    table_->setModel(&model_.months());
    table_->setAccessibleName(tr("Months"));
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setAlternatingRowColors(true);
    table_->setShowGrid(false);
    table_->setTabKeyNavigation(false);
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(fontMetrics().height() + 10);
    table_->horizontalHeader()->setHighlightSections(false);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table_->setMinimumHeight(fontMetrics().height() * 12);
    // A double click anywhere in the row ticks it; on the box itself it already does.
    connect(table_, &QTableView::doubleClicked, this, [this](const QModelIndex &i) {
        if (i.column() != MonthsModel::Month) model_.months().setData(i.siblingAtColumn(MonthsModel::Month), model_.months().ticked(i.row()) ? Qt::Unchecked : Qt::Checked, Qt::CheckStateRole);
    });
    all->addWidget(table_, 1);
    trouble_ = note({});
    all->addWidget(trouble_);
}
void MonthsForm::refresh() {
    Form::refresh();
    auto &m = model_.months();
    const QStringList sets = m.sets();
    const QSignalBlocker quiet(set_);
    QStringList here;
    for (int i = 0; i < set_->count(); ++i) here << set_->itemText(i);
    if (here != sets) { set_->clear(); set_->addItems(sets); }
    set_->setCurrentIndex(m.set());
    set_->setVisible(sets.size() > 1);
    for (auto *b : {all_, none_, year_}) b->setEnabled(m.rowCount() > 0);
    again_->setEnabled(!m.loading());
    trouble_->setText(m.trouble());
    trouble_->setVisible(!m.trouble().isEmpty());
}

// ---- Puzzles, evaluations and openings

PuzzlesForm::PuzzlesForm(DownloadModel &model) : Form(model) {
    auto *f = formIn(this);
    f->addRow(tr("&Save as"), choice(tr("Save as"), {tr("CSV, as Lichess has it"), tr("JSON"), tr("PGN")}, [](const Choices &c) { return int(c.puzzles.format); }, [](Choices &c, int v) { c.puzzles.format = ld_table(v); }));
    auto *low = number(tr("Lowest rating"), 4000, [](const Choices &c) { return c.puzzles.minRating; }, [](Choices &c, int v) { c.puzzles.minRating = v; }, tr("any"));
    auto *high = number(tr("Highest rating"), 4000, [](const Choices &c) { return c.puzzles.maxRating; }, [](Choices &c, int v) { c.puzzles.maxRating = v; }, tr("any"));
    for (auto *b : {low, high}) b->setSingleStep(100);
    f->addRow(tr("&Rating"), pair(tr("to"), low, high));
    f->addRow(tr("Popularity, at &least"), number(tr("Popularity"), 100, [](const Choices &c) { return c.puzzles.minPopularity; }, [](Choices &c, int v) { c.puzzles.minPopularity = v; }, tr("any"), -100));
    f->addRow(tr("&Played, at least"), number(tr("Times played"), 1'000'000, [](const Choices &c) { return c.puzzles.minPlays; }, [](Choices &c, int v) { c.puzzles.minPlays = v; }, tr("any")));
    f->addRow(tr("Rating de&viation, at most"), number(tr("Rating deviation"), 500, [](const Choices &c) { return c.puzzles.maxDeviation; }, [](Choices &c, int v) { c.puzzles.maxDeviation = v; }, tr("any")));
    f->addRow(tr("&Themes, any of"), line(tr("Themes"), tr("such as mateIn2 fork endgame"), [](Choices &c) -> std::string & { return c.puzzles.themesAny; }));
    f->addRow(tr("T&hemes, none of"), line(tr("Themes to leave out"), tr("such as veryLong"), [](Choices &c) -> std::string & { return c.puzzles.themesNone; }));
    f->addRow(tr("&Opening"), line(tr("Opening"), tr("such as Sicilian Defense"), [](Choices &c) -> std::string & { return c.puzzles.opening; }));
    f->addRow(QString(), tick(tr("In PGN, begin with the &move before the puzzle"), [](const Choices &c) { return c.puzzles.withFirstMove; }, [](Choices &c, int on) { c.puzzles.withFirstMove = on; }));
}
EvaluationsForm::EvaluationsForm(DownloadModel &model) : Form(model) {
    auto *f = formIn(this);
    f->addRow(tr("&Save"), choice(tr("Save"), {tr("Everything, as Lichess has it"), tr("The deepest evaluation of each position"), tr("CSV: position, evaluation and best line")}, [](const Choices &c) { return int(c.evaluations.format); }, [](Choices &c, int v) { c.evaluations.format = ld_eval_format(v); }));
    f->addRow(tr("D&epth, at least"), number(tr("Least depth"), 250, [](const Choices &c) { return int(c.evaluations.min_depth); }, [](Choices &c, int v) { c.evaluations.min_depth = uint32_t(v); }, tr("any")));
    f->addRow(tr("&Pieces, at most"), number(tr("Most pieces"), 32, [](const Choices &c) { return int(c.evaluations.max_pieces); }, [](Choices &c, int v) { c.evaluations.max_pieces = uint32_t(v); }, tr("any")));
}
OpeningsForm::OpeningsForm(DownloadModel &model) : Form(model) {
    auto *f = formIn(this);
    f->addRow(tr("&Save as"), choice(tr("Save as"), {tr("One table (TSV), with moves and positions"), tr("JSON, with moves and positions"), tr("The five tables as Lichess has them")},
        [](const Choices &c) { return c.openings.source ? 2 : c.openings.format == LD_JSON ? 1 : 0; }, [](Choices &c, int v) { c.openings.source = v == 2; c.openings.format = v == 1 ? LD_JSON : LD_CSV; }));
}
