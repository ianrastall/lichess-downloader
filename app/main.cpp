#include "smoke.hpp"
#include "theme.hpp"
#include <QTemporaryDir>
#include <QTimer>
#include <windows.h>
#include <shobjidl.h>

// Windows tells programs how much larger the user wants text, but Qt does not ask.
static double textScale() {
    DWORD percent = 100, size = sizeof percent;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Accessibility", L"TextScaleFactor", RRF_RT_REG_DWORD, nullptr, &percent, &size);
    return percent >= 100 && percent <= 225 ? percent / 100.0 : 1;
}

int main(int argc, char **argv) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);      // never from the folder a file was opened in
    SetCurrentProcessExplicitAppUserModelID(L"Oberon.LichessDownloader");
    CreateMutexW(nullptr, FALSE, L"Oberon.LichessDownloader");       // tells the installer that it is open
    QApplication app(argc, argv);
    app.setApplicationName("Lichess Downloader");
    app.setApplicationVersion(ld_version());
    app.setOrganizationName("Oberon");
    applyOberonDark(app);
    const QStringList args = app.arguments();
    // --smoke-test [<folder for pictures>]: a check, which neither asks Lichess nor reads or changes what the user has set
    const qsizetype smoke = args.indexOf("--smoke-test");
    if (smoke < 0) {
        QFont f = app.font();
        f.setPointSizeF(f.pointSizeF() * textScale());
        app.setFont(f);
    }
    QTemporaryDir scratch;
    Settings settings(smoke >= 0 ? scratch.filePath("settings.ini") : Settings::defaultFile());
    if (smoke >= 0) settings.set("folder", "C:/Games/Lichess");
    const Downloader downloader;
    DownloadModel::Service service{
        .catalog = [&](const Reporter &to, std::stop_token stop) { return downloader.catalog(to, stop); },
        .run = [&](const Job &job, const Reporter &to, std::stop_token stop) { return downloader.run(job, to, stop); },
        .account = [&](const std::string &token, std::stop_token stop) { return downloader.account(token, stop); },
        .database = downloader.places().database,
        .token = windowsTokenStore()};
    DownloadModel model(smoke >= 0 ? madeUpService() : service, settings);
    MainWindow window(model, settings);
    window.show();
    model.months().load();
    if (smoke >= 0) QTimer::singleShot(0, &window, [&] { checkWindow(app, window, model, settings, args.value(smoke + 1)); });
    return app.exec();
}
