#include "smoke.hpp"
#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QMap>
#include <QScreen>
#include <QThread>
#include <cstdio>
#include <set>

// As the page of the database says it, with a few months.
static std::string page() {
    std::string html = "<html>";
    static constexpr const char *Sets[][2] = {{"standard", "standard_rated"}, {"antichess", "antichess_rated"}, {"atomic", "atomic_rated"}, {"chess960", "chess960_rated"}, {"broadcast", "broadcast"}};
    static constexpr const char *Names[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    for (auto [id, name] : Sets) {
        html += "<table>";
        for (int y = 2026; y >= 2024; --y) for (int m = y == 2026 ? 11 : 12; m >= 1; --m)
            html += std::format("<tr><td>{} - {}</td><td>{}.{} GB</td><td>{},{:03},{:03}</td><td><a href=\"{}/lichess_db_{}_{}-{:02}.pgn.zst\">.pgn.zst</a></td></tr>", y, Names[m - 1], 20 + m, m % 10, 80 + m, m * 37, m * 41, id, name, y, m);
        html += "</table>";
    }
    return html;
}
DownloadModel::Service madeUpService() {
    return {
        .catalog = [](const Reporter &, std::stop_token) {
            Catalog c(ld_catalog_create());
            if (!ld_catalog_read_page(c.get(), page().c_str())) throw Failure("The page made up for the check cannot be read.");
            return c;
        },
        .run = [](const Job &job, const Reporter &to, std::stop_token stop) {
            if (const auto *d = std::get_if<DatabaseJob>(&job); d && d->url.contains("2024-01")) throw Failure("Lichess could not be reached: the server was not found. Is this computer online?");
            to.phase("Downloading");
            for (uint64_t i = 0; i < 40; ++i) {
                if (stop.stop_requested()) throw Cancelled();
                to.progress(i * 731'000'000, 40ull * 731'000'000, i * 1200);
                std::this_thread::sleep_for(std::chrono::milliseconds(std::holds_alternative<DatabaseJob>(job) ? 20 : 2));
            }
            Outcome o;
            o.output = "C:/Games/made_up.pgn";
            o.read = 121'332;
            o.count = 10'417;
            o.size = 14'300'000;
            o.filtered = true;
            return o;
        },
        .account = [](const std::string &, std::stop_token) { return std::string("Somebody"); }};
}

void checkWindow(QApplication &app, MainWindow &window, DownloadModel &model, Settings &settings, const QString &pictures) {
    bool ok = true;
    auto expect = [&](bool good, const QString &what) { if (!good) { ok = false; fprintf(stderr, "Not as expected: %s\n", qPrintable(what)); } };
    auto until = [&](auto done, const char *what) {
        QElapsedTimer t;
        t.start();
        do { app.processEvents(QEventLoop::AllEvents, 10); QThread::msleep(1); } while (!done() && t.elapsed() < 10000);
        expect(done(), what);
    };
    if (!pictures.isEmpty()) QDir().mkpath(pictures);
    auto texts = [](QWidget *w) -> QString {
        if (auto *b = qobject_cast<QAbstractButton *>(w)) return b->text();
        if (auto *l = qobject_cast<QLabel *>(w)) return l->text();
        return {};
    };
    auto save = [&](const QString &name) {
        for (int i = 0; i < 4; ++i) app.processEvents();
        const QImage shot = window.grab().toImage();
        if (!pictures.isEmpty()) shot.save(QDir(pictures).filePath(name + ".png"));
        std::set<QRgb> colors;
        for (int y = 0; y < shot.height(); y += 7) for (int x = 0; x < shot.width(); x += 7) colors.insert(shot.pixel(x, y));
        expect(colors.size() > 6, name + ": a picture with something on it");
        expect(window.findChildren<QScrollArea *>().front()->widget()->width() <= window.findChildren<QScrollArea *>().front()->viewport()->width(), name + ": nothing to scroll sideways");
        // Nothing cut off, every control with a name to be read out, and no letter for two things
        QMap<QChar, QString> letters;
        for (QWidget *w : window.findChildren<QWidget *>()) {
            if (!w->isVisible()) continue;
            const QString text = texts(w);
            if (auto *b = qobject_cast<QAbstractButton *>(w); b && !text.isEmpty()) expect(b->width() >= b->minimumSizeHint().width() && b->height() >= b->minimumSizeHint().height(), name + ": room for " + text);
            if (auto *l = qobject_cast<QLabel *>(w); l && !l->wordWrap()) expect(l->width() >= l->minimumSizeHint().width(), name + ": room for " + text);
            const bool control = qobject_cast<QAbstractButton *>(w) || qobject_cast<QLineEdit *>(w) || qobject_cast<QComboBox *>(w) || qobject_cast<QAbstractSpinBox *>(w) || qobject_cast<QTableView *>(w) || qobject_cast<QPlainTextEdit *>(w);
            if (control && w->focusPolicy() != Qt::NoFocus && !w->objectName().startsWith("qt_") && !qobject_cast<QAbstractSpinBox *>(w->parentWidget()) && !w->inherits("QTableCornerButton"))
                expect(!w->accessibleName().isEmpty() || !text.isEmpty(), name + ": a name for " + w->metaObject()->className());
            QString shown = text;
            shown.remove("&&");
            if (const qsizetype at = shown.indexOf('&'); at >= 0 && at + 1 < shown.size()) {
                const QChar letter = shown[at + 1].toLower();
                expect(!letters.contains(letter), name + ": Alt+" + letter + " for both " + letters.value(letter) + " and " + text);
                letters[letter] = text;
            }
        }
    };
    auto button = [&](const QString &text) -> QAbstractButton * {
        for (auto *b : window.findChildren<QAbstractButton *>()) if (b->isVisible() && b->text().remove('&') == text) return b;
        expect(false, "a button " + text);
        return nullptr;
    };
    auto press = [&](const QString &text) { if (auto *b = button(text)) { expect(b->isEnabled(), text + " can be pressed"); b->click(); } app.processEvents(); };
    auto *sources = window.findChild<QListWidget *>();
    auto go = [&](Source s) { sources->setCurrentRow(int(s)); app.processEvents(); };

    until([&] { return !model.months().loading(); }, "the months are here");
    expect(window.palette().window().color().lightness() < 128, "a dark window");
    expect(window.screen()->availableGeometry().contains(window.frameGeometry()), "the window on the screen");

    // ---- A player
    save("player-empty");
    expect(!button("Download")->isEnabled(), "nothing to download without a name");
    for (auto *e : window.findChildren<QLineEdit *>()) if (e->isVisible() && e->accessibleName() == "Player") e->setText("thibault");
    press("Bullet");
    press("Ultrabullet");
    press("Standard chess only");
    press("Ends in checkmate");
    for (auto *s : window.findChildren<QSpinBox *>()) { if (s->accessibleName() == "Least number of moves") s->setValue(10); if (s->accessibleName() == "Most number of moves") s->setValue(60); }
    const Filter f = model.filter();
    expect(f.without_speeds == (LD_BULLET | LD_ULTRABULLET) && f.standard_only && f.mate_only && f.min_moves == 10 && f.max_moves == 60, "the filter is what was ticked");
    expect(button("Download")->isEnabled(), "a player can be downloaded");
    save("player");
    for (int k = 0; k < LD_KINDS; ++k) { model.change([&](Choices &c) { c.games.kind = ld_kind(k); }); save(QString("kind-%1").arg(k)); }
    model.change([&](Choices &c) { c.games.kind = LD_USER_GAMES; });
    press("Download");
    until([&] { return model.queue().count(QueueModel::Status::Done) == 1; }, "the player is downloaded");

    // ---- Months
    go(Source::Standard);
    expect(!button("Download")->isEnabled(), "no month is ticked");
    press("Whole Year");
    expect(model.months().chosen().size() == 11, "a whole year is ticked");
    save("standard");
    press("Whole Year");
    expect(model.months().chosen().empty(), "and unticked");
    model.months().tickYear(25, true);
    press("Download");
    until([&] { return model.queue().running(); }, "the first month runs");
    QThread::msleep(250);
    until([&] { return model.queue().index(2, QueueModel::Progress).data(QueueModel::PermilleRole).toInt() > 200; }, "progress is shown");
    save("running");
    press("Stop");
    until([&] { return !model.queue().running(); }, "it stops");
    expect(model.queue().count(QueueModel::Status::Stopped) + model.queue().count(QueueModel::Status::Failed) >= 1, "one was stopped");
    save("stopped");
    go(Source::Variants);
    expect(model.months().sets().size() == 3 && !model.filter().standard_only, "variants are to choose from, and are not filtered away");
    save("variants");
    go(Source::Broadcasts);
    save("broadcasts");

    go(Source::Puzzles);
    save("puzzles");
    go(Source::Evaluations);
    save("evaluations");
    go(Source::Openings);
    save("openings");

    // ---- What is remembered
    window.mayClose = [] { return true; };
    window.close();
    Settings again(settings.file());
    DownloadModel second(madeUpService(), again);
    expect(second.now().source == Source::Openings && second.now().filter == model.now().filter && second.now().games.id.empty(), "the choices come back, without the player");
    MainWindow window2(second, again);
    expect(window2.size() == window.size(), "the size of the window comes back");
    app.exit(ok ? 0 : 1);
}
