#include "desktop.h"
#include "store.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QMap>
#include <QProcess>
#include <QUrl>

static QByteArray hyprland(const QByteArray &request)
{
    QLocalSocket socket;
    socket.connectToServer(qEnvironmentVariable("XDG_RUNTIME_DIR") + "/hypr/" + qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE") + "/.socket.sock");
    if (!socket.waitForConnected(200)) return {};
    socket.write(request);
    socket.waitForBytesWritten(200);
    QByteArray reply;
    while (socket.waitForReadyRead(300)) reply += socket.readAll();
    return reply + socket.readAll();
}

Window activeWindow()
{
    const QJsonObject w = QJsonDocument::fromJson(hyprland("j/activewindow")).object();
    return {w["address"].toString(), w["class"].toString()};
}

QList<Monitor> monitors()
{
    QMap<int, Monitor> byPosition;
    for (const QJsonValue &m : QJsonDocument::fromJson(hyprland("j/monitors")).array())
        byPosition.insert(m["x"].toInt() * 10 + int(byPosition.size()), {m["name"].toString(), m["focused"].toBool()});
    return byPosition.values();
}

bool copy(const QByteArray &data, const QString &type)
{
    QProcess p;
    // wl-copy stays behind to serve the data, so it must not hold our pipes open
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start("wl-copy", {"--type", type});
    p.write(data);
    p.closeWriteChannel();
    return p.waitForFinished(3000) && p.exitCode() == 0;
}

void pasteInto(const Window &window)
{
    static const QStringList terminals = {"alacritty", "kitty", "foot", "konsole", "ghostty", "wezterm", "xterm", "herdr"};
    const QString name = window.windowClass.toLower();
    const bool terminal = std::any_of(terminals.begin(), terminals.end(), [&](const QString &t) { return name.contains(t); });
    hyprland(QString("/dispatch hl.dsp.send_shortcut({ mods = \"%1\", key = \"V\", window = \"address:%2\" })")
                 .arg(terminal ? "CTRL SHIFT" : "CTRL", window.address).toUtf8());
}

static QByteArray clipboard(const QStringList &args)
{
    QProcess p;
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start("wl-paste", args);
    if (!p.waitForFinished(5000) || p.exitCode() != 0) return {};
    return p.readAllStandardOutput();
}

void recordClipboard(Store &store)
{
    // Password managers mark what they copy; never keep it
    const QString state = qEnvironmentVariable("CLIPBOARD_STATE");
    if (state == "sensitive" || state == "nil" || state == "clear") return;
    const QStringList types = QString::fromUtf8(clipboard({"--list-types"})).split(u'\n', Qt::SkipEmptyParts);
    if (types.contains("x-kde-passwordManagerHint")) return;
    const Window from = activeWindow();
    for (const char *manager : {"keepassxc", "bitwarden", "1password", "proton-pass", "proton pass", "enpass"})
        if (from.windowClass.contains(QLatin1String(manager), Qt::CaseInsensitive)) return;

    const QDateTime now = QDateTime::currentDateTime();
    if (types.contains("text/uri-list")) {
        QStringList paths;
        for (const QByteArray &line : clipboard({"--no-newline", "--type", "text/uri-list"}).split('\n'))
            if (const QUrl url(QString::fromUtf8(line.trimmed())); url.isLocalFile()) paths << url.toLocalFile();
        if (!paths.isEmpty()) {
            store.addText(ClipKind::File, paths.join(u'\n'), from.windowClass, now);
            return;
        }
    }
    for (const char *type : {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain"}) {
        if (!types.contains(type)) continue;
        const QByteArray data = clipboard({"--no-newline", "--type", type});
        if (!data.isEmpty() && data.size() <= 1024 * 1024) {
            const QString text = QString::fromUtf8(data);
            store.addText(kindOf(text), text, from.windowClass, now);
        }
        return;
    }
    for (const char *type : {"image/png", "image/jpeg", "image/webp", "image/bmp"}) {
        if (!types.contains(type)) continue;
        const QByteArray data = clipboard({"--type", type});
        if (data.size() <= 25 * 1024 * 1024) store.addImage(data, from.windowClass, now);
        return;
    }
}
