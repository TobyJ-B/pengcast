#pragma once
#include <QList>
#include <QString>
#include <QStringList>

struct App {
    QString id;       // e.g. "firefox.desktop"
    QString name;
    QString keywords; // generic name and keywords, a weaker match than the name
    QString icon;     // theme name or absolute path
    QString exec;     // raw Exec line
    QString workdir;
    QString path;     // the .desktop file
    bool terminal = false;
    QString windowClass; // what its windows call themselves, when it says so
};

// Installed apps that belong in a menu, sorted by name.
QList<App> loadApps(const QStringList &dataDirs, const QStringList &desktops);

// The program and arguments an Exec line stands for, with field codes such as %U resolved.
QStringList commandLine(const App &app);

// Starts the app on its own. Returns an error message, or "" when it worked.
QString launch(const App &app);
