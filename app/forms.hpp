#pragma once
#include "download_model.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableView>

// Small controls that show one field of the choices and change it. What else has changed they show with refresh().
class Form : public QWidget {
    Q_OBJECT
public:
    explicit Form(DownloadModel &model, QWidget *parent = nullptr) : QWidget(parent), model_(model) {}
    virtual void refresh() { for (auto &show : shows_) show(); }
protected:
    using Set = std::function<void(Choices &, int)>;
    using Get = std::function<int(const Choices &)>;
    QCheckBox *tick(const QString &text, Get get, Set set, const QString &tip = {});
    QSpinBox *number(const QString &name, int most, Get get, Set set, const QString &none, int least = 0);
    QComboBox *choice(const QString &name, const QStringList &texts, Get get, Set set);
    QLineEdit *line(const QString &name, const QString &example, std::function<std::string &(Choices &)> field);
    QWidget *pair(const QString &between, QWidget *first, QWidget *second);
    static QLabel *note(const QString &text);

    DownloadModel &model_;
private:
    std::vector<std::function<void()>> shows_;
};

class FilterForm final : public Form {
    Q_OBJECT
public:
    explicit FilterForm(DownloadModel &model);
    void refresh() override;
private:
    QCheckBox *standard_;
    QPushButton *clear_;
};

// A player, a tournament, a study and so on, from the API
class GamesForm final : public Form {
    Q_OBJECT
public:
    explicit GamesForm(DownloadModel &model);
    void refresh() override;
private:
    void rows(std::initializer_list<QWidget *> which, bool on);
    QFormLayout *form_;
    QComboBox *kind_, *color_, *perf_, *rated_, *order_, *analysed_;
    QLabel *idName_, *tokenSays_;
    QLineEdit *id_, *opponent_, *player_, *token_;
    QPlainTextEdit *ids_;
    QCheckBox *dated_[2];
    QDateEdit *dates_[2];
    QWidget *datesRow_[2], *contents_, *tokenRow_;
    QSpinBox *max_;
    QComboBox *format_;
    QCheckBox *clocks_, *evals_, *opening_, *literate_, *accuracy_, *comments_, *variations_;
    QPushButton *check_;
};

class MonthsForm final : public Form {
    Q_OBJECT
public:
    explicit MonthsForm(DownloadModel &model);
    void refresh() override;
private:
    QComboBox *set_;
    QTableView *table_;
    QLabel *trouble_;
    QPushButton *again_, *all_, *none_, *year_;
};

class PuzzlesForm final : public Form { Q_OBJECT public: explicit PuzzlesForm(DownloadModel &model); };
class EvaluationsForm final : public Form { Q_OBJECT public: explicit EvaluationsForm(DownloadModel &model); };
class OpeningsForm final : public Form { Q_OBJECT public: explicit OpeningsForm(DownloadModel &model); };
