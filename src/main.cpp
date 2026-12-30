#include "panel.h"

#include <LayerShellQt/Window>
#include <QApplication>
#include <QFile>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <QWindow>
#include <cstdio>
#include <cstdlib>

int main(int argc, char **argv)
{
    // launcher [clipboard|define|calculations|wallpaper|pomodoro], --record-clipboard for wl-paste to run,
    // --restore-wallpaper at login, or --pomodoro-done <file> when a timer ends
    const QByteArray wanted = argc > 1 ? argv[1] : "";
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/launcher";
    if (wanted == "--record-clipboard") {
        QCoreApplication app(argc, argv);
        Store store(data + "/history.db");
        recordClipboard(store);
        return 0;
    }

    if (wanted == "--wallpaper-preview") { // a picture of the current wallpaper, for the bar's panel
        QCoreApplication app(argc, argv);
        const QString file = loadWallpapers(data + "/wallpaper.json").values().value(0);
        const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/launcher/wallpapers";
        if (!wallpaperPreview(file, cache).isNull()) std::puts(qPrintable(previewPath(file, cache)));
        return 0;
    }
    if (wanted == "--restore-wallpaper") {
        QCoreApplication app(argc, argv);
        showWallpapers(loadWallpapers(data + "/wallpaper.json"));
        return 0;
    }

    if (wanted == "--pomodoro-done" && argc > 2) {
        QCoreApplication app(argc, argv);
        finishPomodoro(QFile::decodeName(argv[2]));
        return 0;
    }

    QApplication app(argc, argv);
    app.setApplicationName("launcher");
    app.setApplicationDisplayName("Pengcast");
    app.setDesktopFileName("pengcast");
    app.setWindowIcon(QIcon(":/icons/pengcast.png"));

    // Pressing the key again closes the launcher that is already open
    const QString socket = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/launcher.sock";
    QLocalSocket running;
    running.connectToServer(socket);
    if (running.waitForConnected(200)) return 0;
    QLocalServer::removeServer(socket);
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    server.listen(socket);
    QObject::connect(&server, &QLocalServer::newConnection, &app, &QApplication::quit);

    // Use the icons chosen in KDE's settings
    const QSettings kde(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/kdeglobals", QSettings::IniFormat);
    QIcon::setThemeName(kde.value("Icons/Theme", "breeze-dark").toString());
    QIcon::setFallbackThemeName("hicolor");
    QIcon::setFallbackSearchPaths(QIcon::fallbackSearchPaths() << "/usr/share/pixmaps");

    Panel panel(loadApps(QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation),
                         qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(u':')),
                data, wanted == "clipboard" ? Mode::Clipboard : wanted == "define" ? Mode::Dictionary
                      : wanted == "calculations" ? Mode::Calculations : wanted == "wallpaper" ? Mode::Wallpaper
                      : wanted == "pomodoro" ? Mode::Pomodoro : Mode::Root);

    // A layer above every window, on the monitor in use, that takes the keyboard while it is open
    panel.winId();
    using Layer = LayerShellQt::Window;
    if (auto *layer = Layer::get(panel.windowHandle())) {
        layer->setScope("launcher");
        layer->setLayer(Layer::LayerOverlay);
        layer->setAnchors(Layer::Anchors(Layer::AnchorTop | Layer::AnchorBottom | Layer::AnchorLeft | Layer::AnchorRight));
        layer->setExclusiveZone(-1);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityExclusive);
        layer->setWantsToBeOnActiveScreen(true);
    }
    panel.show();
    panel.setFocus();
    app.exec();

    // Close first, so the window underneath has the keyboard again
    panel.hide();
    app.processEvents();
    if (panel.afterClose) {
        QThread::msleep(80);
        panel.afterClose();
    }
    QLocalServer::removeServer(socket);
    std::_Exit(0); // without waiting for a calculator that may be fetching exchange rates
}
