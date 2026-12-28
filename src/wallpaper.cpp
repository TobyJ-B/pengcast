#include "wallpaper.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QThread>
#include <algorithm>
#include <csignal>
#include <unistd.h>

static const QStringList Pictures = {"jpg", "jpeg", "png", "webp"};
static const QStringList Videos = {"mp4", "webm", "mkv", "mov", "gif"};

bool isAnimated(const QString &file) { return Videos.contains(QFileInfo(file).suffix().toLower()); }

QStringList findWallpapers(const QString &folder)
{
    QStringList out;
    QDirIterator it(folder, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString file = it.next();
        if (isAnimated(file) || Pictures.contains(QFileInfo(file).suffix().toLower())) out << file;
    }
    std::sort(out.begin(), out.end(), [](const QString &a, const QString &b) {
        return QFileInfo(a).fileName().compare(QFileInfo(b).fileName(), Qt::CaseInsensitive) < 0;
    });
    return out;
}

Wallpapers withWallpaper(Wallpapers current, const QString &file, const QString &monitor, const QStringList &monitors)
{
    if (monitor == "*") return {{"*", file}};
    // The other monitors keep what they show now
    if (const QString all = current.take("*"); !all.isEmpty())
        for (const QString &m : monitors)
            if (!current.contains(m)) current[m] = all;
    current[monitor] = file;
    return current;
}

QList<QStringList> wallpaperCommands(const Wallpapers &wallpapers)
{
    QList<QStringList> out;
    for (auto it = wallpapers.begin(); it != wallpapers.end(); ++it) {
        if (isAnimated(*it)) out.append({"mpvpaper", "-o", "no-audio loop hwdec=auto panscan=1.0", it.key(), *it});
        else out.append({"swaybg", "-o", it.key(), "-m", "fill", "-i", *it});
    }
    return out;
}

Wallpapers loadWallpapers(const QString &stateFile)
{
    Wallpapers out;
    QFile f(stateFile);
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QJsonObject saved = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = saved.begin(); it != saved.end(); ++it) out[it.key()] = it->toString();
    return out;
}

bool saveWallpapers(const QString &stateFile, const Wallpapers &wallpapers)
{
    QJsonObject out;
    for (auto it = wallpapers.begin(); it != wallpapers.end(); ++it) out[it.key()] = *it;
    QDir().mkpath(QFileInfo(stateFile).path());
    QSaveFile f(stateFile);
    return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(out).toJson()) >= 0 && f.commit();
}

void showWallpapers(const Wallpapers &wallpapers)
{
    QProcess find;
    find.start("pgrep", {"-U", QString::number(getuid()), "-x", "mpvpaper|swaybg"});
    find.waitForFinished(2000);
    const QList<QByteArray> before = find.readAllStandardOutput().split('\n');

    bool started = false;
    for (QStringList command : wallpaperCommands(wallpapers)) {
        QProcess p;
        p.setProgram(command.takeFirst());
        p.setArguments(command);
        p.setStandardOutputFile(QProcess::nullDevice());
        p.setStandardErrorFile(QProcess::nullDevice());
        started |= p.startDetached();
    }
    if (!started) return;
    QThread::msleep(900); // until the new one has drawn
    for (const QByteArray &pid : before)
        if (pid.toInt() > 1) kill(pid.toInt(), SIGTERM);
}

QString previewPath(const QString &file, const QString &cacheDir)
{
    const QFileInfo info(file);
    const QByteArray key = (file + QString::number(info.size()) + QString::number(info.lastModified().toSecsSinceEpoch())).toUtf8();
    return cacheDir + '/' + QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex() + ".png";
}

QImage wallpaperPreview(const QString &file, const QString &cacheDir)
{
    const QString cached = previewPath(file, cacheDir);
    if (QImage image(cached); !image.isNull()) return image;

    QImage full;
    if (isAnimated(file)) {
        QProcess p;
        p.start("ffmpeg", {"-v", "error", "-i", file, "-frames:v", "1", "-f", "image2pipe", "-c:v", "bmp", "-"});
        if (p.waitForFinished(10000)) full = QImage::fromData(p.readAllStandardOutput());
        else p.kill();
    } else {
        QImageReader reader(file);
        reader.setAutoTransform(true);
        full = reader.read();
    }
    if (full.isNull()) return {};
    QImage small = full.scaled(840, 520, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    small.setText("size", QString("%1x%2").arg(full.width()).arg(full.height()));
    QDir().mkpath(cacheDir);
    small.save(cached);
    return small;
}
