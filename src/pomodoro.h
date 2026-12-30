#pragma once
#include <QString>

// Focus and break timers. The launcher does not stay running, so the state is a small file and a
// one-off systemd timer runs `launcher --pomodoro-done` at the end. Times are in milliseconds.
enum class Phase { Focus, ShortBreak, LongBreak };
constexpr int SessionsPerRound = 4; // then a long break

struct Pomodoro {
    Phase phase = Phase::Focus; // what is running, or what to suggest next
    int done = 0;               // focus sessions finished today
    qint64 endsAt = 0;          // 0 unless running
    qint64 left = 0;            // 0 unless paused
    qint64 changed = 0;

    bool active() const { return endsAt || left; }
    qint64 remaining(qint64 now) const { return endsAt ? qMax<qint64>(0, endsAt - now) : left; }
};

QString phaseName(Phase);
// Your own picture from `folder` (focus.png, for example), or else the one built into the launcher.
// Names: pomodoro, focus, shortbreak, longbreak, stop
QString pomodoroIcon(const QString &folder, const QString &name);
QString phaseIcon(const QString &folder, Phase);
int phaseMinutes(Phase);
QString clockText(qint64 ms); // "24:59"

Pomodoro started(Pomodoro, Phase, int minutes, qint64 now);
Pomodoro paused(Pomodoro, qint64 now);
Pomodoro resumed(Pomodoro, qint64 now);
Pomodoro stopped(Pomodoro, qint64 now);
// Moves on to the next phase if the time is up, and forgets the count on a new day
Pomodoro settled(Pomodoro, qint64 now);

Pomodoro loadPomodoro(const QString &file);
bool savePomodoro(const QString &file, const Pomodoro &);
// Saves it and sets or cancels the alert. Returns what went wrong, if anything.
QString applyPomodoro(const QString &file, const Pomodoro &);
// Run by the systemd timer: moves on, notifies and plays a sound
void finishPomodoro(const QString &file);
