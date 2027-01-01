#include "queue_panel.hpp"
#include <QApplication>
#include <QDir>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMenu>
#include <QPainter>
#include <QProcess>
#include <QShortcut>
#include <QStyledItemDelegate>

namespace {
class Bar final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
private:
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        QStyleOptionViewItem o = option;
        initStyleOption(&o, index);
        const QString text = o.text;
        o.text.clear();
        o.widget->style()->drawControl(QStyle::CE_ItemViewItem, &o, p, o.widget);
        const auto status = QueueModel::Status(index.data(QueueModel::StatusRole).toInt());
        if (status == QueueModel::Status::Waiting) return;
        const int permille = index.data(QueueModel::PermilleRole).toInt();
        const QRect room = o.rect.adjusted(6, 5, -6, -5);
        const QPalette &c = o.palette;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        p->setBrush(c.color(QPalette::Button));
        p->drawRoundedRect(room, 3, 3);
        if (permille > 0) {
            p->setClipRect(QRect(room.topLeft(), QSize(room.width() * permille / 1000, room.height())));
            p->setBrush(status == QueueModel::Status::Done ? QColor("#2f6b4a") : QColor("#2d6a8f"));
            p->drawRoundedRect(room, 3, 3);
            p->setClipping(false);
        }
        p->setPen(c.color(QPalette::Text));
        p->drawText(room, Qt::AlignCenter, status == QueueModel::Status::Failed ? QueueModel::tr("Failed") : status == QueueModel::Status::Done ? QueueModel::tr("Done") : status == QueueModel::Status::Stopped ? QueueModel::tr("Stopped") : text);
        p->restore();
    }
};
}

QueuePanel::QueuePanel(QueueModel &model, QWidget *parent) : QWidget(parent), model_(model) {
    auto *all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0);
    auto *row = new QHBoxLayout;
    summary_ = new QLabel;
    row->addWidget(summary_, 1);
    auto button = [&](const QString &text, const QString &tip, auto act) {
        auto *b = new QPushButton(text);
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, this, act);
        row->addWidget(b);
        return b;
    };
    stop_ = button(tr("Stop"), tr("Stops the download. A file of the open database goes on from there later"), [this] { model_.stop(); });
    resume_ = button(tr("Resume"), tr("Goes on with what was stopped, failed or waits"), [this] { model_.resume(); });
    folder_ = button(tr("Show File"), tr("Shows the marked download in the Explorer"), [this] { const auto s = selected(); if (!s.empty()) show(s.front()); });
    remove_ = button(tr("Remove"), tr("Takes the marked downloads off this list. Files stay"), [this] { model_.remove(selected()); });
    clear_ = button(tr("Clear Done"), tr("Takes all that is done off this list. Files stay"), [this] { model_.clear(); });
    all->addLayout(row);

    table_ = new QTableView;
    table_->setModel(&model_);
    table_->setAccessibleName(tr("Downloads"));
    table_->setItemDelegateForColumn(QueueModel::Progress, new Bar(table_));
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setAlternatingRowColors(true);
    table_->setShowGrid(false);
    table_->setWordWrap(false);
    table_->setTabKeyNavigation(false);
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(fontMetrics().height() + 12);
    table_->horizontalHeader()->setHighlightSections(false);
    table_->horizontalHeader()->setStretchLastSection(true);
    const int em = fontMetrics().horizontalAdvance('n');
    table_->setColumnWidth(QueueModel::Name, em * 34);
    table_->setColumnWidth(QueueModel::Progress, em * 16);
    table_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(table_, &QTableView::customContextMenuRequested, this, &QueuePanel::menu);
    connect(table_, &QTableView::doubleClicked, this, [this](const QModelIndex &i) { show(i.row()); });
    connect(new QShortcut(QKeySequence::Delete, table_, nullptr, nullptr, Qt::WidgetShortcut), &QShortcut::activated, this, [this] { model_.remove(selected()); });

    messages_ = new QPlainTextEdit;
    messages_->setReadOnly(true);
    messages_->setMaximumBlockCount(2000);
    messages_->setAccessibleName(tr("Messages"));
    messages_->setTabChangesFocus(true);
    auto *tabs = new QTabWidget;
    tabs->setDocumentMode(true);
    tabs->addTab(table_, tr("Downloads"));
    tabs->addTab(messages_, tr("Messages"));
    all->addWidget(tabs, 1);

    connect(&model_, &QueueModel::said, messages_, &QPlainTextEdit::appendPlainText);
    connect(&model_, &QueueModel::changed, this, &QueuePanel::refresh);
    connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this, &QueuePanel::refresh);
    refresh();
}
std::vector<int> QueuePanel::selected() const {
    std::vector<int> rows;
    for (const QModelIndex &i : table_->selectionModel()->selectedRows()) rows.push_back(i.row());
    return rows;
}
void QueuePanel::refresh() {
    const auto s = selected();
    summary_->setText(model_.summary());
    stop_->setEnabled(model_.running() && !model_.halted());
    resume_->setEnabled(model_.resumable());
    folder_->setEnabled(s.size() == 1 && !model_.output(s.front()).isEmpty());
    remove_->setEnabled(std::ranges::any_of(s, [&](int r) { return model_.canRemove(r); }));
    clear_->setEnabled(model_.count(QueueModel::Status::Done) > 0);
}
void QueuePanel::show(int row) {
    const QString path = model_.output(row);
    if (path.isEmpty()) return;
    // Explorer reads its own command line, where only the path may be in quotes.
    QProcess p;
    p.setProgram(qEnvironmentVariable("SystemRoot") + "/explorer.exe");
    p.setNativeArguments(QString(QFileInfo(path).isDir() ? "\"%1\"" : "/select,\"%1\"").arg(QDir::toNativeSeparators(path)));
    p.startDetached();
}
void QueuePanel::menu(const QPoint &at) {
    const QModelIndex i = table_->indexAt(at);
    if (!i.isValid()) return;
    const int row = i.row();
    const auto status = QueueModel::Status(i.data(QueueModel::StatusRole).toInt());
    QMenu m;
    auto *open = m.addAction(tr("Show File"), this, [this, row] { show(row); });
    open->setEnabled(!model_.output(row).isEmpty());
    auto *again = m.addAction(tr("Download Again"), this, [this, row] { model_.again(row); });
    again->setEnabled(status != QueueModel::Status::Running && status != QueueModel::Status::Waiting);
    auto *remove = m.addAction(tr("Remove from List"), this, [this, row] { model_.remove({row}); });
    remove->setEnabled(model_.canRemove(row));
    m.exec(table_->viewport()->mapToGlobal(at));
}
