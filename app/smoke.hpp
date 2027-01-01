#pragma once
#include "main_window.hpp"
// Goes through the window off screen, with answers made up here, saves pictures and ends the program: 0 when all was well.
void checkWindow(QApplication &app, MainWindow &window, DownloadModel &model, Settings &settings, const QString &pictures);
DownloadModel::Service madeUpService();
