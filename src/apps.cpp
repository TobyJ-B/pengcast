#include "apps.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QHash>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>

// Backslash escapes in .desktop values: \s \n \t \r and doubled backslashes
static QString unescape(const QString &s)
{
    QString out;
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (s[i] != u'\\' || i + 1 == s.size()) {
            out += s[i];
            continue;
        }
        const QChar c = s[++i];
        if (c == u's') out += u' ';
        else if (c == u'n') out += u'\n';
        else if (c == u't') out += u'\t';
        else if (c == u'r') out += u'\r';
        else if (c == u'\\') out += u'\\';
        else { out += u'\\'; out += c; } // e.g. "\;", split later
    }
    return out;
}

static QHash<QString, QString> readEntry(const QString &path)
{
    QHash<QString, QString> values;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return values;
    bool inside = false;
    for (const QByteArray &raw : file.readAll().split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.startsWith('[')) {
            if (inside) break; // the main group is over; actions follow
            inside = line == "[Desktop Entry]";
        } else if (inside && !line.startsWith('#')) {
            const qsizetype eq = line.indexOf('=');
            if (eq > 0)
                values.insert(QString::fromUtf8(line.left(eq).trimmed()), unescape(QString::fromUtf8(line.mid(eq + 1).trimmed())));
        }
    }
    return values;
}

static bool overlaps(const QString &list, const QStringList &desktops)
{
    const QStringList names = list.split(u';', Qt::SkipEmptyParts);
    return std::any_of(names.begin(), names.end(), [&](const QString &n) { return desktops.contains(n); });
}

static bool hasProgram(const QString &program)
{
    return !QStandardPaths::findExecutable(program).isEmpty();
}

QList<App> loadApps(const QStringList &dataDirs, const QStringList &desktops)
{
    QList<App> apps;
    QSet<QString> seen;
    for (const QString &dir : dataDirs) {
        const QString root = dir + "/applications/";
        QDirIterator it(root, {"*.desktop"}, QDir::Files, QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
        while (it.hasNext()) {
            const QString path = it.next();
            const QString id = path.mid(root.size()).replace(u'/', u'-');
            // Earlier folders win, so a user's own copy can change or hide a system app
            if (seen.contains(id)) continue;
            seen.insert(id);

            const auto e = readEntry(path);
            const auto on = [&](const char *key) { return e.value(key) == "true"; };
            if (e.value("Type") != "Application" || on("NoDisplay") || on("Hidden")) continue;
            if (e.value("Name").isEmpty() || e.value("Exec").isEmpty()) continue;
            if (e.contains("OnlyShowIn") && !overlaps(e["OnlyShowIn"], desktops)) continue;
            if (overlaps(e.value("NotShowIn"), desktops)) continue;
            if (e.contains("TryExec") && !hasProgram(e["TryExec"])) continue;

            apps.append({id, e["Name"], e.value("GenericName") + ' ' + e.value("Keywords").replace(u';', u' '),
                         e.value("Icon"), e["Exec"], e.value("Path"), path, on("Terminal"), e.value("StartupWMClass")});
        }
    }
    std::sort(apps.begin(), apps.end(), [](const App &a, const App &b) {
        const int order = a.name.compare(b.name, Qt::CaseInsensitive);
        return order ? order < 0 : a.id < b.id;
    });
    return apps;
}

QStringList commandLine(const App &app)
{
    QStringList args;
    QString word;
    bool quoted = false, started = false;
    const QString &s = app.exec;
    const auto finish = [&] {
        if (started) args << word;
        word.clear();
        started = false;
    };
    for (qsizetype i = 0; i < s.size(); ++i) {
        const QChar c = s[i];
        if (c == u'"') {
            quoted = !quoted;
            started = true; // "" is an argument too
        } else if (c == u'\\' && quoted && i + 1 < s.size()) {
            word += s[++i];
        } else if (c.isSpace() && !quoted) {
            finish();
        } else if (c == u'%' && i + 1 < s.size()) {
            const QChar code = s[++i];
            if (code == u'%') { word += u'%'; started = true; }
            else if (code == u'c') { word += app.name; started = true; }
            else if (code == u'k') { word += app.path; started = true; }
            else if (code == u'i' && !app.icon.isEmpty()) args << "--icon" << app.icon;
            // The rest stand for files or links to open, and there are none
        } else {
            word += c;
            started = true;
        }
    }
    finish();
    if (app.terminal && !args.isEmpty()) args = QStringList{"alacritty", "-e"} + args;
    return args;
}

QString launch(const App &app)
{
    QStringList args = commandLine(app);
    if (args.isEmpty()) return "Nothing to run for " + app.name;
    QProcess process;
    process.setProgram(args.takeFirst());
    process.setArguments(args);
    process.setWorkingDirectory(app.workdir.isEmpty() ? QDir::homePath() : app.workdir);
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    return process.startDetached() ? QString() : "Could not start " + app.name;
}
