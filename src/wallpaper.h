#pragma once
#include <QImage>
#include <QMap>
#include <QString>
#include <QStringList>

// Which picture or video each monitor shows; "*" is every monitor.
using Wallpapers = QMap<QString, QString>;

bool isAnimated(const QString &file);
QStringList findWallpapers(const QString &folder);

// The choice after setting `file` on one monitor, or on all of them when `monitor` is "*".
Wallpapers withWallpaper(Wallpapers current, const QString &file, const QString &monitor, const QStringList &monitors);
// The programs that show them: mpvpaper for videos and GIFs, swaybg for pictures
QList<QStringList> wallpaperCommands(const Wallpapers &);

Wallpapers loadWallpapers(const QString &stateFile);
bool saveWallpapers(const QString &stateFile, const Wallpapers &);

// Shows them, then stops the wallpaper programs that ran before, so the desktop never flashes empty.
void showWallpapers(const Wallpapers &);

// Where the preview of a file is kept
QString previewPath(const QString &file, const QString &cacheDir);
// A small version for the preview, cached on disk. The full size is in its text("size"), e.g. "1920x1080".
QImage wallpaperPreview(const QString &file, const QString &cacheDir);
