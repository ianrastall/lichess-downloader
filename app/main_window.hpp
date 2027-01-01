#pragma once
#include "forms.hpp"
#include "queue_panel.hpp"
#include <QListWidget>
#include <QScrollArea>
#include <QSplitter>
#include <QStackedWidget>

class MainWindow final : public QWidget {
    Q_OBJECT
public:
    MainWindow(DownloadModel &model, Settings &settings);
    // Asked before a download is broken off. A check answers by itself.
    std::function<bool()> mayClose;
private:
    void refresh();
    void about();
    void chooseFolder();
    void closeEvent(QCloseEvent *e) override;
    void showEvent(QShowEvent *e) override;

    DownloadModel &model_;
    Settings &settings_;
    QListWidget *sources_;
    QLabel *title_, *about_, *summary_, *problem_;
    QStackedWidget *pages_;
    std::vector<Form *> forms_;
    FilterForm *filter_;
    QScrollArea *scroll_;
    QLineEdit *folder_;
    QCheckBox *verify_, *unpack_, *keep_;
    QPushButton *download_;
    QSplitter *split_;
    bool placed_ = false;
};
