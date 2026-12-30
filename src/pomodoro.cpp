#include "pomodoro.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>

QString phaseName(Phase p) { return p == Phase::Focus ? "Focus" : p == Phase::ShortBreak ? "Short Break" : "Long Break"; }
QString pomodoroIcon(const QString &folder, const QString &name)
{
    for (const char *type : {".png", ".svg", ".webp", ".jpg", ".jpeg"})
        if (const QString own = folder + '/' + name + type; QFile::exists(own)) return own;
    return ":/icons/" + name + ".svg";
}

QString phaseIcon(const QString &folder, Phase p)
{
    return pomodoroIcon(folder, p == Phase::Focus ? "focus" : p == Phase::ShortBreak ? "shortbreak" : "longbreak");
}

int phaseMinutes(Phase p) { return p == Phase::Focus ? 25 : p == Phase::ShortBreak ? 5 : 15; }

QString clockText(qint64 ms)
{
    const qint64 s = (ms + 999) / 1000;
    return QString("%1:%2").arg(s / 60, 2, 10, QChar(u'0')).arg(s % 60, 2, 10, QChar(u'0'));
}

Pomodoro started(Pomodoro p, Phase phase, int minutes, qint64 now)
{
    p.phase = phase;
    p.endsAt = now + minutes * 60'000LL;
    p.left = 0;
    p.changed = now;
    return p;
}

Pomodoro paused(Pomodoro p, qint64 now)
{
    p.left = p.remaining(now);
    p.endsAt = 0;
    p.changed = now;
    return p;
}

Pomodoro resumed(Pomodoro p, qint64 now)
{
    p.endsAt = now + p.left;
    p.left = 0;
    p.changed = now;
    return p;
}

Pomodoro stopped(Pomodoro p, qint64 now)
{
    p.phase = Phase::Focus;
    p.endsAt = p.left = 0;
    p.changed = now;
    return p;
}

Pomodoro settled(Pomodoro p, qint64 now)
{
    if (p.endsAt && p.endsAt <= now) {
        if (p.phase == Phase::Focus) p.phase = ++p.done % SessionsPerRound ? Phase::ShortBreak : Phase::LongBreak;
        else p.phase = Phase::Focus;
        p.changed = p.endsAt;
        p.endsAt = 0;
    }
    if (!p.active() && QDateTime::fromMSecsSinceEpoch(p.changed).date() != QDateTime::fromMSecsSinceEpoch(now).date()) return {};
    return p;
}

Pomodoro loadPomodoro(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    Pomodoro p;
    p.phase = Phase(qBound(0, o["phase"].toInt(), 2));
    p.done = o["done"].toInt();
    p.endsAt = o["endsAt"].toInteger();
    p.left = o["left"].toInteger();
    p.changed = o["changed"].toInteger();
    return p;
}

bool savePomodoro(const QString &file, const Pomodoro &p)
{
    const QJsonObject o = {{"phase", int(p.phase)}, {"done", p.done}, {"endsAt", p.endsAt}, {"left", p.left}, {"changed", p.changed}};
    QDir().mkpath(QFileInfo(file).path());
    QSaveFile f(file);
    return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(o).toJson()) >= 0 && f.commit();
}

static int run(const QString &program, const QStringList &args)
{
    QProcess p;
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(program, args);
    return p.waitForFinished(10000) && p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
}

QString applyPomodoro(const QString &file, const Pomodoro &p)
{
    run("systemctl", {"--user", "stop", "launcher-pomodoro.timer"}); // fails when there is none, which is fine
    if (!savePomodoro(file, p)) return "Could not save the timer";
    if (!p.endsAt) return {};
    // By the clock, so time asleep counts. Rounded up, so it is never early.
    const QString at = "@" + QString::number((p.endsAt + 999) / 1000);
    if (run("systemd-run", {"--user", "--quiet", "--collect", "--unit=launcher-pomodoro", "--on-calendar=" + at,
                            "--timer-property=AccuracySec=100ms", QCoreApplication::applicationFilePath(), "--pomodoro-done", file}) == 0) return {};
    savePomodoro(file, stopped(p, p.changed));
    return "Could not set the timer";
}

// Other programs need a real file, not one built into the launcher
static QString unpacked(const QString &resource, const QString &file)
{
    QFile::remove(file);
    QFile::copy(resource, file);
    return file;
}

void finishPomodoro(const QString &file)
{
    const Pomodoro before = loadPomodoro(file), after = settled(before, QDateTime::currentMSecsSinceEpoch());
    if (!before.endsAt || after.endsAt) return; // stopped or restarted meanwhile
    savePomodoro(file, after);
    const QString next = after.phase == Phase::Focus ? "Time to focus" : after.phase == Phase::ShortBreak ? "Time for a short break" : "Time for a long break";
    const QString folder = QFileInfo(file).path();
    QString icon = phaseIcon(folder + "/icons", after.phase);
    if (icon.startsWith(u':')) icon = unpacked(icon, folder + "/pomodoro-icon.svg");
    run("notify-send", {"--app-name=Pomodoro", "--icon=" + icon, phaseName(before.phase) + " finished", next});
    run("pw-play", {unpacked(":/sounds/chime.wav", folder + "/pomodoro-chime.wav")});
}
