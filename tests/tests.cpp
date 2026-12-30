#include "apps.h"
#include "calc.h"
#include "dictionary.h"
#include "pomodoro.h"
#include "search.h"
#include "store.h"
#include "usage.h"
#include "wallpaper.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QImage>
#include <QTimeZone>
#include <QFile>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

static void write(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(text);
}

static App withExec(const QString &exec, bool terminal = false)
{
    App a;
    a.name = "My App"; a.icon = "pic"; a.path = "/x.desktop"; a.exec = exec; a.terminal = terminal;
    return a;
}

static void pomodoros(const QString &file)
{
    qint64 now = QDateTime(QDate(2026, 12, 28), QTime(9, 0)).toMSecsSinceEpoch();
    const qint64 minute = 60'000;
    CHECK(clockText(25 * minute) == "25:00" && clockText(minute - 1) == "01:00" && clockText(0) == "00:00" && clockText(90 * minute) == "90:00");
    CHECK(!loadPomodoro(file).active());

    // Pausing keeps what was left, however long the pause
    Pomodoro p = started({}, Phase::Focus, 25, now);
    p = paused(p, now + 10 * minute);
    CHECK(p.active() && !p.endsAt && p.remaining(now + 99 * minute) == 15 * minute);
    CHECK(settled(p, now + 99 * minute).left == 15 * minute);
    p = resumed(p, now + 20 * minute);
    CHECK(p.endsAt == now + 35 * minute);
    CHECK(savePomodoro(file, p) && loadPomodoro(file).endsAt == p.endsAt);
    CHECK(settled(p, p.endsAt - 1).active());

    // A short break after each focus, a long one after the fourth, and focus after a break
    p = {};
    for (int i = 1; i <= 4; ++i) {
        p = settled(started(p, Phase::Focus, 25, now), now + 25 * minute);
        now += 25 * minute;
        CHECK(!p.active() && p.done == i && p.phase == (i == 4 ? Phase::LongBreak : Phase::ShortBreak));
        p = settled(started(p, p.phase, 5, now), now + 5 * minute);
        now += 5 * minute;
        CHECK(!p.active() && p.done == i && p.phase == Phase::Focus);
    }
    // Your own picture wins over the built-in one
    const QString icons = QFileInfo(file).path() + "/icons";
    CHECK(phaseIcon(icons, Phase::Focus) == ":/icons/focus.svg");
    write(icons + "/focus.png", "x");
    CHECK(phaseIcon(icons, Phase::Focus) == icons + "/focus.png" && phaseIcon(icons, Phase::LongBreak) == ":/icons/longbreak.svg");
    // Stopping does not count; a new day starts over
    CHECK(stopped(started(p, Phase::Focus, 25, now), now).done == 4);
    CHECK(settled(p, now + 24 * 60 * minute).done == 0);
}

static QString result(const QString &question)
{
    const auto a = calculate(question);
    return a ? a->result : "none";
}

static void calculator()
{
    CHECK(result("2+2*3") == "8");
    CHECK(result("52% of 900") == "468");
    CHECK(result("15% off 80") == "68");
    CHECK(result("80 + 15%") == "92");
    CHECK(result("1,250 * 3") == "3,750");
    CHECK(result("2^64") == "18,446,744,073,709,551,616");
    CHECK(result("square root of 625") == "25");
    CHECK(result("10ft in m") == "3.048 m");
    CHECK(result("72f to c").startsWith("22.2") && result("72f to c").endsWith("°C"));
    CHECK(result("255 to hex") == "FF");
    CHECK(result("sqrt(2)").startsWith("1.41421") && result("pi * 2").startsWith("6.28318") && result("2^0.5").startsWith("1.41421"));
    CHECK(calculate("10ft in m")->from == "Feet" && calculate("10ft in m")->to == "Meters");
    for (const char *name : {"7zip", "1password", "0 A.D.", "7 days to die", "half-life 2", "portal 2", "2048", "3d", "2+", "firefox", "1/2/2026"})
        CHECK(result(name) == "none");

    const QDateTime now(QDate(2026, 7, 1), QTime(12, 0), QTimeZone("Europe/London"));
    CHECK(clockAnswer("time in tokyo", now)->result == "20:00");
    CHECK(clockAnswer("5pm ldn in sf", now)->result == "09:00");
    CHECK(clockAnswer("12am in new york", now)->result == "19:00");
    const auto at = [&](const char *q) { const auto a = clockAnswer(q, now); return a ? a->result : QString("none"); };
    CHECK(at("5pm in france") == "18:00" && at("5pm in north carolina") == "12:00" && at("5pm in new york") == "12:00");
    CHECK(at("5pm in germany") == "18:00" && at("5pm in california") == "09:00" && at("5pm in the netherlands") == "18:00");
    CHECK(at("5pm in japan") == "01:00" && at("5pm in brazil") == "13:00" && at("5pm in arizona") == "09:00");
    CHECK(at("5pm france") == "16:00" && at("17:30 new york in france") == "23:30" && at("paris time") == "13:00");
    CHECK(clockAnswer("time in usa", now)->to.startsWith("USA (New York)") && clockAnswer("time in france", now)->to.startsWith("France, "));
    CHECK(at("5pm") == "none" && at("half time") == "none" && at("popcorn time") == "none" && at("5pm in narnia") == "none");
    CHECK(clockAnswer("days until 25 december", now)->result == "177 days");
    CHECK(clockAnswer("days until 1 june", now)->result == "335 days");
    CHECK(!clockAnswer("5 in tokyo", now) && !clockAnswer("time in nowhere", now) && !clockAnswer("5pm in m", now));
}

static void typst()
{
    const auto near = [](const char *q, double wanted) { return std::abs(result(q).remove(u',').toDouble() - wanted) < 1e-6; };
    CHECK(near("sqrt(5) / 2", 1.118033989) && near("sqrt(pi)", 1.772453851) && near("$sqrt(5) / 2$", 1.118033989));
    CHECK(result("sum_(k=1)^10 k^2") == "385" && result("sum_(k = 1)^(10) k^2") == "385" && result("sum^10_(k=1) k^2") == "385");
    CHECK(result("sum_(n=1)^1000 n") == "500,500");
    CHECK(result("sum_(k=1)^10 k^2 + 1") == "386" && result("sum_(k=1)^10 (k^2 + 1)") == "395");
    CHECK(result("sum_(k=0)^3 (-1)^k") == "0" && near("sum_(k=0)^20 1/k!", 2.718281828));
    CHECK(result("sum_(i=1)^4 sum_(j=1)^i i j") == "65");
    CHECK(result("2 product_(k=1)^5 k") == "240" && result("sqrt(sum_(k=1)^3 k^3)") == "6");
    CHECK(near("integral_0^1 x^2 dif x", 1.0 / 3) && near("integral_0^1 x^2 dx", 1.0 / 3) && result("integral_0^2 (x + 1) dif x") == "4");
    CHECK(near("integral_(-oo)^oo e^(-x^2) dif x", 1.772453851) && near("integral_0^1 integral_0^1 x y dif x dif y", 0.25));
    CHECK(result("lim_(x -> 0) sin(x)/x") == "1" && near("lim_(n->oo) (1 + 1/n)^n", 2.718281828));
    CHECK(near("frac(1, 3) + 1", 4.0 / 3) && result("root(3, 27)") == "3" && result("binom(5, 2)") == "10");
    CHECK(result("log_2(8)") == "3" && result("log_2 8") == "3" && result("sin^2(1) + cos^2(1)") == "1");
    CHECK(result("3 dot 4") == "12" && result("abs(-3) dot 2") == "6" && result("binom(200, 1)") == "200" && result("-2^2 dot 1") == "-4");
    for (const char *unfinished : {"sum_(k=1)", "sum_(k=1)^10", "sum_(k=1)^10 n", "integral_0^1 x^2", "frac(1", "frac(1)", "log_2", "2 dot", "$5", "polka dot 2"})
        CHECK(result(unfinished) == "none");
}

static void history(const QString &file)
{
    const QDateTime now = QDateTime::currentDateTime();
    Store store(file);
    CHECK(store.addText(ClipKind::Text, "first 100%", "firefox", now.addSecs(-60)));
    CHECK(store.addText(ClipKind::Link, "https://example.com", "firefox", now.addSecs(-50)));
    CHECK(!store.addText(ClipKind::Text, "  \n", "", now));
    CHECK(store.clips().size() == 2 && store.clips()[0].kind == ClipKind::Link);
    store.addText(ClipKind::Text, "first 100%", "kate", now.addSecs(-40)); // again: to the top, counted, same source
    CHECK(store.clips().size() == 2 && store.clips()[0].copies == 2 && store.clips()[0].app == "firefox");
    CHECK(store.clips("0%").size() == 1 && store.clips("first_").isEmpty());
    CHECK(store.clips({}, ClipKind::Link).size() == 1);
    store.setPinned(store.clips()[1].id, true);
    CHECK(store.clips()[0].kind == ClipKind::Link && store.clips()[0].pinned);

    QImage image(200, 100, QImage::Format_RGB32);
    image.fill(Qt::red);
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    CHECK(store.addImage(png, "gimp", now) && !store.addImage("junk", "", now));
    const Clip clip = store.clips("ima").value(0);
    CHECK(clip.kind == ClipKind::Image && clip.size == QSize(200, 100) && store.image(clip.id) == png);
    store.removeClip(clip.id);
    CHECK(store.clips().size() == 2);

    store.addText(ClipKind::Text, "old", "", now.addDays(-91));
    store.addText(ClipKind::Text, "new", "", now); // drops what has expired
    CHECK(store.clips("old").isEmpty() && store.clips().size() == 3);
    store.clearClips();
    CHECK(store.clips().size() == 1 && store.clips()[0].pinned);
    CHECK(!(QFile::permissions(file) & (QFile::ReadGroup | QFile::ReadOther)));

    store.addCalculation("1+1", "2", now);
    store.addCalculation("1+1", "2", now);
    CHECK(store.calculations().size() == 1 && store.calculations("1+")[0].result == "2");

    CHECK(kindOf("#ab4aba") == ClipKind::Color && kindOf("rgb(1, 2, 3)") == ClipKind::Color && kindOf("#nope") == ClipKind::Text);
    CHECK(kindOf("a.b@c.co.uk") == ClipKind::Email && kindOf("see https://x.y") == ClipKind::Text);
}

static void words(const QString &dir)
{
    const QByteArray noun = "00000000 13 n 02 dog 0 domestic_dog 0 000 | a pet; \"the dog barked\"; \"good dog\"  \n";
    write(dir + "/data.noun", noun);
    write(dir + "/index.noun", "  1 licence text\ndog n 1 0 1 0 00000000  \ndog_house n 1 0 1 0 00000000  \ndoge n 1 0 1 0 00000000  \n");
    write(dir + "/noun.exc", "doggen dog\n");
    const Dictionary d(dir);
    CHECK(d.available() && !Dictionary(dir + "/none").available());
    CHECK(d.suggest("dog") == QStringList({"dog", "dog house", "doge"}));
    CHECK(d.suggest("Dogs") == QStringList({"dog"}) && d.suggest("doggen") == QStringList({"dog"}));
    CHECK(d.suggest("cat").isEmpty() && d.suggest("").isEmpty());
    const Sense s = d.define("dog").value(0);
    CHECK(s.part == "noun" && s.definition == "a pet" && s.examples == QStringList({"the dog barked", "good dog"}) && s.synonyms == QStringList({"domestic dog"}));
}

static void wallpapers(const QString &dir)
{
    for (const char *name : {"/b.JPG", "/sub/a.webm", "/notes.txt"}) write(dir + name, "x");
    CHECK(findWallpapers(dir) == QStringList({dir + "/sub/a.webm", dir + "/b.JPG"}));
    const Wallpapers all = withWallpaper({{"L", "old"}}, "a.webm", "*", {"L", "R"});
    CHECK(all == Wallpapers({{"*", "a.webm"}}));
    const Wallpapers one = withWallpaper(all, "b.jpg", "R", {"L", "R"});
    CHECK(one == Wallpapers({{"L", "a.webm"}, {"R", "b.jpg"}}));
    const auto commands = wallpaperCommands(one);
    CHECK(commands.size() == 2 && commands[0][0] == "mpvpaper" && commands[0][3] == "L" && commands[1][0] == "swaybg" && commands[1][2] == "R");
    CHECK(saveWallpapers(dir + "/state/w.json", one) && loadWallpapers(dir + "/state/w.json") == one);
    CHECK(loadWallpapers(dir + "/none.json").isEmpty());
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    calculator();
    typst();
    // Command lines
    CHECK(commandLine(withExec("firefox %u")) == QStringList({"firefox"}));
    CHECK(commandLine(withExec("a --name=%c %i --rate 5%% %F")) == QStringList({"a", "--name=My App", "--icon", "pic", "--rate", "5%"}));
    CHECK(commandLine(withExec(R"("/opt/My App/run" "a \"b\" \$c" "")")) == QStringList({"/opt/My App/run", R"(a "b" $c)", ""}));
    CHECK(commandLine(withExec("htop -d 5", true)) == QStringList({"alacritty", "-e", "htop", "-d", "5"}));
    CHECK(!launch(withExec("/no/such/program")).isEmpty());

    // Matching tiers
    CHECK(matchScore("fire", "Firefox") == 3000);
    CHECK(matchScore("code", "Visual Studio Code") == 2000);
    CHECK(matchScore("fox", "Firefox") == 1000);
    CHECK(matchScore("ffx", "Firefox") > 0 && matchScore("ffx", "Firefox") < 1000);
    CHECK(matchScore("xof", "Firefox") == 0);
    CHECK(matchScore("CAFE", "Café") == 3000);

    // Loading: the user's copy wins, hidden apps stay out, actions are not read as the app
    QTemporaryDir tmp;
    history(tmp.path() + "/history.db");
    words(tmp.path() + "/words");
    wallpapers(tmp.path() + "/pictures");
    pomodoros(tmp.path() + "/pomodoro.json");
    const QString user = tmp.path() + "/user", sys = tmp.path() + "/sys";
    const QByteArray head = "[Desktop Entry]\nType=Application\nExec=true\n";
    write(user + "/applications/a.desktop", head + "Name=Mine\nGenericName=Web Browser\n");
    write(user + "/applications/gone.desktop", head + "Name=Gone\nHidden=true\n");
    write(sys + "/applications/a.desktop", head + "Name=System\n");
    write(sys + "/applications/gone.desktop", head + "Name=Gone\n");
    write(sys + "/applications/kde/b.desktop", head + "Name=Beta\n[Desktop Action new]\nName=Wrong\nExec=wrong\n");
    write(sys + "/applications/c.desktop", head + "Name=Gnome only\nOnlyShowIn=GNOME;\n");
    write(sys + "/applications/d.desktop", head + "Name=Not here\nNotShowIn=Hyprland;\n");
    write(sys + "/applications/e.desktop", head + "Name=Missing\nTryExec=no-such-program\n");
    write(sys + "/applications/f.desktop", head + "Name=No display\nNoDisplay=true\n");
    write(sys + "/applications/g.desktop", head + "Name=Mines\n");
    const QList<App> apps = loadApps({user, sys}, {"Hyprland"});
    QStringList names;
    for (const App &a : apps) names << a.name;
    CHECK(names == QStringList({"Beta", "Mine", "Mines"}));
    CHECK(apps[0].id == "kde-b.desktop" && apps[0].exec == "true");

    // Ranking and usage
    const qint64 now = 1'000'000'000, day = 24 * 3600;
    const QString file = tmp.path() + "/state/usage.json";
    Usage usage(file);
    CHECK(search(apps, "", usage, now) == QList<int>({0, 1, 2}));
    CHECK(search(apps, "mine", usage, now) == QList<int>({1, 2}));
    CHECK(search(apps, "browser", usage, now) == QList<int>({1}));
    CHECK(search(apps, "zzz", usage, now).isEmpty());
    usage.record("g.desktop", now);
    CHECK(search(apps, "", usage, now) == QList<int>({2, 0, 1}));
    CHECK(search(apps, "mine", usage, now) == QList<int>({2, 1}));
    CHECK(qAbs(Usage(file).value("g.desktop", now + 3 * day) - 0.5) < 1e-9);
    CHECK(Usage(file).value("g.desktop", now + 30 * day) == 0);

    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures != 0;
}
