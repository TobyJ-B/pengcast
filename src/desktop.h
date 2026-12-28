#pragma once
#include <QByteArray>
#include <QList>
#include <QString>

class Store;

// Talks to Hyprland and the Wayland clipboard.
struct Window {
    QString address, windowClass;
};
Window activeWindow();

struct Monitor {
    QString name;
    bool focused;
};
QList<Monitor> monitors(); // left to right

// Puts data on the clipboard; it stays there after the launcher closes.
bool copy(const QByteArray &data, const QString &type = "text/plain");

// Presses the window's paste key.
void pasteInto(const Window &window);

// Saves what was just copied. Run by `wl-paste --watch` on every change.
void recordClipboard(Store &store);
