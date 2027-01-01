#include "main_window.hpp"
#include "placement.hpp"
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QScreen>
#include <QShortcut>
#include <QSignalBlocker>
#include <QTimer>

static constexpr ld_group groupOf(Source s) { return s == Source::Variants ? LD_VARIANTS : s == Source::Broadcasts ? LD_BROADCASTS : LD_STANDARD; }
static constexpr bool monthly(Source s) { return s == Source::Standard || s == Source::Variants || s == Source::Broadcasts; }

MainWindow::MainWindow(DownloadModel &model, Settings &settings) : model_(model), settings_(settings) {
    mayClose = [this] {
        QMessageBox ask(QMessageBox::Question, tr("Lichess Downloader"), tr("A download is running. Stop it and close?"), QMessageBox::NoButton, this);
        ask.setInformativeText(tr("A file of the open database goes on from there when you download it again to the same folder."));
        auto *stop = ask.addButton(tr("Stop and Close"), QMessageBox::AcceptRole);
        ask.setDefaultButton(ask.addButton(tr("Keep Downloading"), QMessageBox::RejectRole));
        ask.exec();
        return ask.clickedButton() == stop;
    };
    setWindowTitle(tr("Lichess Downloader"));
    const int em = fontMetrics().horizontalAdvance('n'), high = fontMetrics().height();
    auto *all = new QHBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0);
    all->setSpacing(0);

    auto *side = new QWidget;
    side->setAutoFillBackground(true);
    side->setBackgroundRole(QPalette::Base);
    auto *column = new QVBoxLayout(side);
    column->setContentsMargins(8, 12, 8, 10);
    sources_ = new QListWidget;
    sources_->setFrameShape(QFrame::NoFrame);
    sources_->setAccessibleName(tr("What to download"));
    sources_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    for (int s = 0; s < Sources; ++s) {
        auto *item = new QListWidgetItem(DownloadModel::title(Source(s)), sources_);
        item->setSizeHint({0, high + 16});
        item->setToolTip(tr("%1 (Ctrl+%2)").arg(DownloadModel::about(Source(s))).arg(s + 1));
        connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + s)), this), &QShortcut::activated, this, [this, s] { sources_->setCurrentRow(s); });
    }
    column->addWidget(sources_, 1);
    auto *aboutButton = new QPushButton(tr("About"));
    connect(aboutButton, &QPushButton::clicked, this, &MainWindow::about);
    column->addWidget(aboutButton);
    side->setFixedWidth(em * 24);
    all->addWidget(side);

    split_ = new QSplitter(Qt::Vertical);
    split_->setChildrenCollapsible(false);
    split_->setContentsMargins(16, 12, 16, 12);
    all->addWidget(split_, 1);

    auto *top = new QWidget;
    auto *work = new QVBoxLayout(top);
    work->setContentsMargins(0, 0, 0, 8);
    title_ = new QLabel;
    QFont large = font();
    large.setPointSizeF(large.pointSizeF() * 1.5);
    large.setBold(true);
    title_->setFont(large);
    about_ = new QLabel;
    about_->setWordWrap(true);
    about_->setForegroundRole(QPalette::PlaceholderText);
    work->addWidget(title_);
    work->addWidget(about_);
    work->addSpacing(4);

    auto *body = new QWidget;
    auto *halves = new QHBoxLayout(body);
    halves->setContentsMargins(0, 0, 8, 0);
    halves->setSpacing(18);
    pages_ = new QStackedWidget;
    forms_ = {new GamesForm(model_), new MonthsForm(model_), new PuzzlesForm(model_), new EvaluationsForm(model_), new OpeningsForm(model_)};
    for (Form *f : forms_) {
        // Short forms stay at the top.
        auto *holder = new QWidget;
        auto *in = new QVBoxLayout(holder);
        in->setContentsMargins(0, 0, 0, 0);
        in->addWidget(f, 1);
        if (f != forms_[1]) in->addStretch(1);
        pages_->addWidget(holder);
    }
    filter_ = new FilterForm(model_);
    filter_->setFixedWidth(std::max(em * 46, filter_->sizeHint().width()));
    halves->addWidget(pages_, 1);
    halves->addWidget(filter_);
    scroll_ = new QScrollArea;
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setWidget(body);
    scroll_->setMinimumHeight(high * 8);
    work->addWidget(scroll_, 1);

    auto *where = new QHBoxLayout;
    folder_ = new QLineEdit;
    folder_->setAccessibleName(tr("Folder to save in"));
    connect(folder_, &QLineEdit::editingFinished, this, [this] { model_.change([&](Choices &c) { c.folder = QDir::fromNativeSeparators(folder_->text().trimmed()); }); });
    auto *name = new QLabel(tr("Save &in"));
    name->setBuddy(folder_);
    auto *choose = new QPushButton(tr("Choose…"));
    choose->setAccessibleName(tr("Choose the folder to save in"));
    connect(choose, &QPushButton::clicked, this, &MainWindow::chooseFolder);
    auto *open = new QPushButton(tr("Open"));
    open->setAccessibleName(tr("Open the folder"));
    connect(open, &QPushButton::clicked, this, [this] {
        QDir().mkpath(model_.now().folder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(model_.now().folder));
    });
    where->addWidget(name);
    where->addWidget(folder_, 1);
    where->addWidget(choose);
    where->addWidget(open);
    work->addLayout(where);

    auto *ways = new QHBoxLayout;
    ways->setSpacing(18);
    auto tick = [&](const QString &text, const QString &tip, bool Choices::*field) {
        auto *b = new QCheckBox(text);
        b->setToolTip(tip);
        connect(b, &QCheckBox::toggled, this, [this, field](bool on) { model_.change([&](Choices &c) { c.*field = on; }); });
        ways->addWidget(b);
        return b;
    };
    verify_ = tick(tr("Check the checksum"), tr("Makes sure that the file arrived as Lichess published it"), &Choices::verify);
    unpack_ = tick(tr("Unpack (.zst)"), tr("Unpacked, a file is about seven times as large"), &Choices::unpack);
    keep_ = tick(tr("Keep the packed file as well"), tr("With it here, another filter needs no second download"), &Choices::keepPacked);
    ways->addStretch(1);
    work->addLayout(ways);

    auto *last = new QHBoxLayout;
    auto *texts = new QVBoxLayout;
    texts->setSpacing(2);
    summary_ = new QLabel;
    summary_->setWordWrap(true);
    problem_ = new QLabel;
    problem_->setWordWrap(true);
    problem_->setForegroundRole(QPalette::PlaceholderText);
    texts->addWidget(summary_);
    texts->addWidget(problem_);
    download_ = new QPushButton(tr("&Download"));
    download_->setDefault(true);
    download_->setMinimumSize(em * 20, high + 18);
    QPalette strong = download_->palette();
    strong.setColor(QPalette::Active, QPalette::Button, QColor("#245a7c"));
    strong.setColor(QPalette::Inactive, QPalette::Button, QColor("#245a7c"));
    download_->setPalette(strong);
    download_->setToolTip(tr("Ctrl+Enter"));
    connect(download_, &QPushButton::clicked, this, [this] { model_.download(); });
    for (int key : {Qt::Key_Return, Qt::Key_Enter}) connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key(key)), this), &QShortcut::activated, download_, &QPushButton::click);
    last->addLayout(texts, 1);
    last->addWidget(download_, 0, Qt::AlignTop);
    work->addLayout(last);
    split_->addWidget(top);

    auto *queue = new QueuePanel(model_.queue());
    queue->setMinimumHeight(high * 8);
    split_->addWidget(queue);
    split_->setStretchFactor(0, 3);
    split_->setStretchFactor(1, 1);

    sources_->setCurrentRow(int(model_.now().source));
    connect(sources_, &QListWidget::currentRowChanged, this, [this](int row) { if (row >= 0) model_.change([&](Choices &c) { c.source = Source(row); }); });
    connect(&model_, &DownloadModel::changed, this, &MainWindow::refresh);
    refresh();

    const QSize room = screen()->availableSize();
    setMinimumSize(QSize(em * 130, high * 32).boundedTo(room - QSize(40, 60)));
    const QSize wanted = settings_.bytes("size").isEmpty() ? QSize(em * 165, high * 52) : QSize(settings_.number("width", em * 165, 400, 20000), settings_.number("height", high * 52, 300, 20000));
    resize(wanted.boundedTo(room - QSize(20, 50)).expandedTo(minimumSize()));
    if (const QByteArray s = settings_.bytes("split"); !s.isEmpty()) split_->restoreState(QByteArray::fromBase64(s));
}

void MainWindow::refresh() {
    const Choices &c = model_.now();
    const Source s = c.source;
    if (monthly(s)) model_.months().showGroup(groupOf(s));
    const int page = s == Source::Games ? 0 : monthly(s) ? 1 : int(s) - 2;
    title_->setText(DownloadModel::title(s));
    about_->setText(DownloadModel::about(s));
    pages_->setCurrentIndex(page);
    // The pages that are not shown should not make the others scroll.
    for (int i = 0; i < pages_->count(); ++i) pages_->widget(i)->setSizePolicy(QSizePolicy::Preferred, i == page ? QSizePolicy::Preferred : QSizePolicy::Ignored);
    forms_[size_t(page)]->refresh();
    filter_->refresh();
    if (const QString f = QDir::toNativeSeparators(c.folder); !folder_->hasFocus() && folder_->text() != f) folder_->setText(f);
    for (auto [b, on] : {std::pair(verify_, c.verify), std::pair(unpack_, c.unpack), std::pair(keep_, c.keepPacked)}) {
        const QSignalBlocker quiet(b);
        b->setChecked(on);
        b->setVisible(model_.fromDatabase());
    }
    const bool filtered = monthly(s) && !model_.filter().empty();
    unpack_->setEnabled(!filtered);
    unpack_->setToolTip(filtered ? tr("What passes the filter is saved as PGN in any case") : tr("Unpacked, a file is about seven times as large"));
    keep_->setEnabled(model_.makesFile());
    summary_->setText(model_.summary());
    const QString problem = model_.problem();
    problem_->setText(!problem.isEmpty() ? problem : monthly(s) ? model_.filterText() : QString());
    problem_->setVisible(!problem_->text().isEmpty());
    download_->setEnabled(problem.isEmpty());
}
void MainWindow::chooseFolder() {
    const QString f = QFileDialog::getExistingDirectory(this, tr("Folder to save in"), model_.now().folder);
    if (!f.isEmpty()) { folder_->setText(QDir::toNativeSeparators(f)); model_.change([&](Choices &c) { c.folder = f; }); }
}
void MainWindow::about() {
    QMessageBox box(QMessageBox::NoIcon, tr("About Lichess Downloader"), tr("<b>Lichess Downloader %1</b>").arg(ld_version()), QMessageBox::Close, this);
    box.setInformativeText(tr("<p>Gets games, puzzles, evaluations and openings from <a href='https://lichess.org'>lichess.org</a> and its "
        "<a href='https://database.lichess.org'>open database</a>, which Lichess gives to the public domain (CC0). Not made by Lichess.</p>"
        "<p>The program is in the public domain. It uses Qt %1 (LGPL 3) and Zstandard (BSD). Their terms are in the folder <i>licences</i> beside the program.</p>"
        "<p>It is made for the keyboard too: Ctrl+1 to Ctrl+7 choose what to download, Ctrl+Enter downloads.</p>").arg(qVersion()));
    box.setTextInteractionFlags(Qt::TextBrowserInteraction);
    box.exec();
}
void MainWindow::showEvent(QShowEvent *e) {
    QWidget::showEvent(e);
    if (placed_ || e->spontaneous()) return;
    placed_ = true;
    // Clear of the taskbar, wherever that is
    QTimer::singleShot(0, this, [this] { move(placed(frameGeometry(), screen()->availableGeometry(), true).topLeft()); });
}
void MainWindow::closeEvent(QCloseEvent *e) {
    if (model_.queue().running() && !mayClose()) { e->ignore(); return; }
    if (!isMaximized()) {
        settings_.set("size", "own");
        settings_.set("width", width());
        settings_.set("height", height());
    }
    settings_.set("split", split_->saveState().toBase64());
    settings_.write();
    e->accept();
}
