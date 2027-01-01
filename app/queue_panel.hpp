#pragma once
#include "queue_model.hpp"
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableView>
#include <QTabWidget>

// What is being downloaded and what was, and below it what there was to say about it
class QueuePanel final : public QWidget {
    Q_OBJECT
public:
    explicit QueuePanel(QueueModel &model, QWidget *parent = nullptr);
private:
    void refresh();
    void menu(const QPoint &at);
    std::vector<int> selected() const;
    void show(int row);                             // in the Explorer

    QueueModel &model_;
    QTableView *table_;
    QPlainTextEdit *messages_;
    QLabel *summary_;
    QPushButton *stop_, *resume_, *folder_, *remove_, *clear_;
};
