#include "panel.h"
#include "search.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QSemaphore>
#include <QStandardPaths>
#include <QTextOption>
#include <QUrl>
#include <algorithm>

// Sizes
constexpr int Width = 750, Row = 34, List = Row * 11, Pad = 8;
constexpr int Header = Row + Pad * 2, Footer = 48, Heading = 28, Card = 118, IconSize = 24, Radius = 12;
constexpr int SplitAt = 300, InfoRow = 25;
static int infoHeight(int rows) { return 30 + rows * InfoRow; }
constexpr int FullHeight = Header + List + 2 + Footer;
constexpr int FontSize = 16; // pixels
// Colours, the same as the bar
static const QColor Background("#1e1e1e"), Raised("#2a2a2a"), Text("#e6e6e6"), Dim("#8c8c8c"), Selection("#4a4a4a"), Border("#3c3c3c"), Accent("#ab4aba");

static QFont sized(double scale, bool bold = false)
{
    QFont f("JetBrainsMono Nerd Font");
    f.setPixelSize(qRound(FontSize * scale));
    f.setBold(bold);
    return f;
}

static QString elided(const QFont &font, const QString &text, int width)
{
    return QFontMetrics(font).elidedText(text, Qt::ElideRight, width);
}

// The launcher's own commands sit among the apps, and are ranked with them
static App command(const QString &id, const QString &name, const QString &keywords, const QString &icon)
{
    App a;
    a.id = "command:" + id;
    a.name = name;
    a.keywords = keywords;
    a.icon = icon;
    return a;
}
static bool isCommand(const App &a) { return a.id.startsWith("command:"); }
static bool isDefine(const App &a) { return a.id == "command:define"; }

Panel::Panel(QList<App> a, const QString &dir, Mode start)
    : apps(std::move(a)), usage(dir + "/usage.json"), store(dir + "/history.db"), dictionary(dir + "/dictionary"),
      target(activeWindow()), dataDir(dir), field(this)
{
    apps << command("clipboard", "Clipboard History", "paste copy clips", "klipper")
         << command("define", "Define Word", "dictionary definition meaning", "accessories-dictionary-symbolic")
         << command("calculations", "Calculator History", "maths sums", "accessories-calculator")
         << command("wallpaper", "Change Wallpaper", "background desktop picture", "preferences-desktop-wallpaper")
         << command("pomodoro", "Pomodoro", "timer focus break countdown", pomodoroIcon(dir + "/icons", "pomodoro"));
    previewMaker.setMaxThreadCount(2);

    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    worker.setMaxThreadCount(1);
    detail.setDocumentMargin(0);

    field.setFrame(false);
    field.setFont(sized(1.15));
    field.setContextMenuPolicy(Qt::NoContextMenu);
    QPalette p;
    p.setColor(QPalette::Base, Qt::transparent);
    p.setColor(QPalette::Text, Text);
    p.setColor(QPalette::PlaceholderText, Dim);
    p.setColor(QPalette::Highlight, Accent);
    p.setColor(QPalette::HighlightedText, Qt::white);
    field.setPalette(p);
    field.installEventFilter(this);
    connect(&field, &QLineEdit::textChanged, this, [this] { refresh(); });
    setFocusProxy(&field);
    pomodoro = settled(loadPomodoro(pomodoroFile()), QDateTime::currentMSecsSinceEpoch());
    connect(&tick, &QTimer::timeout, this, [this] {
        if (!pomodoro.endsAt) return;
        pomodoro = settled(pomodoro, QDateTime::currentMSecsSinceEpoch());
        if (!pomodoro.endsAt && mode == Mode::Pomodoro) refresh();
        update();
    });
    tick.start(250);
    setMode(start);
}

Panel::~Panel()
{
    previewMaker.clear();
    previewMaker.waitForDone();
}

// --- Content

void Panel::setMode(Mode next, const QString &query)
{
    if (next != Mode::Root && mode == Mode::Root && isVisible()) {
        fromRoot = true;
        rootQuery = field.text();
    }
    mode = next;
    filter.reset();
    menu.clear();
    field.setPlaceholderText(mode == Mode::Clipboard ? "Type to filter entries…" : mode == Mode::Dictionary ? "Search for a word…"
                             : mode == Mode::Calculations ? "Search calculations…" : mode == Mode::Wallpaper ? "Search wallpapers…"
                             : mode == Mode::Pomodoro ? "Type minutes for a different length…" : "Search for apps and commands…");
    if (mode == Mode::Wallpaper) {
        allPictures = findWallpapers(QDir::homePath() + "/Pictures/Wallpapers");
        shown = loadWallpapers(dataDir + "/wallpaper.json");
        screens = monitors();
        makePreviews();
    }
    const QSignalBlocker quiet(&field);
    field.setText(query);
    resizeEvent(nullptr);
    refresh();
}

void Panel::leave()
{
    if (mode == Mode::Root || !fromRoot) return qApp->quit();
    setMode(Mode::Root, rootQuery);
    field.selectAll();
}

static QString ageOf(const QDateTime &when)
{
    const QDate day = when.date(), today = QDate::currentDate();
    if (day >= today) return "Today";
    if (day == today.addDays(-1)) return "Yesterday";
    if (day > today.addDays(-7)) return "This Week";
    if (day.year() == today.year() && day.month() == today.month()) return "This Month";
    return QLocale(QLocale::English).toString(day, "MMMM yyyy");
}

void Panel::refresh(int keep)
{
    items.clear();
    error.clear();
    const QString query = field.text();
    if (mode == Mode::Root) {
        askCalculator();
        refreshRoot();
    } else if (mode == Mode::Clipboard) {
        clips = store.clips(query, filter);
        for (int i = 0; i < clips.size(); ++i) items.append({Item::Clipping, i, clips[i].pinned ? "Pinned" : ageOf(clips[i].when)});
    } else if (mode == Mode::Dictionary) {
        words = dictionary.suggest(query);
        for (int i = 0; i < words.size(); ++i) items.append({Item::Word, i, {}});
    } else if (mode == Mode::Wallpaper) {
        pictures.clear();
        for (const QString &file : allPictures)
            if (query.trimmed().isEmpty() || matchScore(query, QFileInfo(file).completeBaseName())) pictures << file;
        for (int i = 0; i < pictures.size(); ++i) items.append({Item::Picture, i, {}});
    } else if (mode == Mode::Pomodoro) {
        refreshPomodoro();
    } else {
        past = store.calculations(query);
        for (int i = 0; i < past.size(); ++i) items.append({Item::Past, i, ageOf(past[i].when)});
    }
    scroll = 0;
    selected = 0;
    select(keep);
    update();
}

void Panel::refreshRoot()
{
    items.clear();
    if (answer) items.append({Item::Calculator, 0, "Calculator"});
    const QString section = answer ? "Results" : "";
    static const QRegularExpression define("^(?:define|def)\\s+(\\S.*)$", QRegularExpression::CaseInsensitiveOption);
    defining = define.match(field.text()).captured(1).trimmed();
    if (!defining.isEmpty()) items.append({Item::Define, 0, section});
    for (int i : search(apps, field.text(), usage, QDateTime::currentSecsSinceEpoch())) items.append({Item::Application, i, section});
}

void Panel::refreshPomodoro()
{
    const QString query = field.text().trimmed();
    bool number = false;
    minutes = query.toInt(&number);
    if (number && (minutes < 1 || minutes > 600)) return;
    if (pomodoro.active() && query.isEmpty()) items << Item{Item::Countdown, 0, {}} << Item{Item::StopTimer, 0, {}};
    QList<Phase> phases = {Phase::Focus, Phase::ShortBreak, Phase::LongBreak};
    if (!pomodoro.active()) { // what comes next goes first
        phases.removeOne(pomodoro.phase);
        phases.prepend(pomodoro.phase);
    }
    for (Phase p : phases)
        if (number || query.isEmpty() || matchScore(query, phaseName(p))) items.append({Item::StartTimer, int(p), {}});
}

void Panel::changePomodoro(const Pomodoro &next, bool close)
{
    const QString problem = applyPomodoro(pomodoroFile(), next);
    if (problem.isEmpty() && close) return qApp->quit();
    pomodoro = problem.isEmpty() ? next : loadPomodoro(pomodoroFile());
    refresh();
    error = problem;
}

void Panel::askCalculator()
{
    const quint64 id = ++asked;
    const QString text = field.text();
    answer = clockAnswer(text, QDateTime::currentDateTime());
    if (answer || toExpression(text).isEmpty()) return;

    // Usually done within a millisecond, so wait a moment and draw once. Only the first answer, which
    // loads the engine, and new exchange rates take longer and arrive on their own.
    struct Reply { std::optional<Answer> answer; QSemaphore ready; };
    const auto reply = std::make_shared<Reply>();
    const auto deliver = [this, id](const std::optional<Answer> &a) {
        QMetaObject::invokeMethod(this, [this, id, a] {
            if (id != asked || mode != Mode::Root) return;
            if (a && answer && a->result == answer->result) return;
            if (!a && !answer) return;
            answer = a;
            refreshRoot();
            select(std::min<int>(selected, items.size() - 1));
            update();
        });
    };
    worker.start([reply, deliver, text] {
        reply->answer = calculate(text);
        const std::optional<Answer> a = reply->answer;
        reply->ready.release();
        deliver(a);
        if (a && refreshRates()) deliver(calculate(text));
    });
    if (reply->ready.tryAcquire(1, 80)) answer = reply->answer;
}

void Panel::select(int index)
{
    if (items.isEmpty()) {
        detail.clear();
        picture = {};
        return;
    }
    selected = std::clamp<int>(index, 0, items.size() - 1);
    const int top = topOf(selected), bottom = top + heightOf(selected);
    scroll = std::clamp(scroll, std::max(0, bottom - List), top);
    if (split()) showDetail();
    update();
}

void Panel::showDetail()
{
    detailScroll = 0;
    detail.clear();
    picture = {};
    QTextOption wrap;
    wrap.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    detail.setDefaultTextOption(wrap);
    detail.setDefaultFont(sized(0.8));
    const Item &item = items[selected];
    if (item.type == Item::Clipping) {
        const Clip &c = clips[item.index];
        if (c.kind == ClipKind::Image) picture = QPixmap::fromImage(QImage::fromData(store.image(c.id)));
        else detail.setPlainText(c.text.left(20000));
    } else if (item.type == Item::Word) {
        const QString word = words[item.index];
        QString html = QString("<p style='font-size:22px; font-weight:bold; margin:0'>%1</p>").arg(word.toHtmlEscaped()), part;
        int n = 0;
        for (const Sense &s : dictionary.define(word)) {
            if (s.part != part) {
                part = s.part;
                n = 0;
                html += QString("<p style='color:#c77fd3; margin:14px 0 2px 0'><i>%1</i></p>").arg(part);
            }
            html += QString("<p style='margin:6px 0 0 0'><span style='color:#8c8c8c'>%1</span>&nbsp; %2</p>").arg(++n).arg(s.definition.toHtmlEscaped());
            for (const QString &e : s.examples)
                html += QString("<p style='color:#8c8c8c; margin:2px 0 0 24px'><i>“%1”</i></p>").arg(e.toHtmlEscaped());
            if (!s.synonyms.isEmpty())
                html += QString("<p style='color:#8c8c8c; margin:2px 0 0 24px'>Synonyms: <span style='color:#c8c8c8'>%1</span></p>").arg(s.synonyms.join(", ").toHtmlEscaped());
        }
        detail.setHtml(html);
    }
    detail.setTextWidth(detailArea().width() - Pad * 4);
}

// --- Actions

void Panel::open(int index)
{
    if (index < 0 || index >= items.size()) return;
    const Item item = items[index];
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (item.type == Item::Calculator) {
        store.addCalculation(answer->question, answer->result, QDateTime::currentDateTime());
        copyAndClose(answer->result.toUtf8(), "text/plain", false);
    } else if (item.type == Item::Define) {
        usage.record("command:define", now);
        setMode(Mode::Dictionary, defining);
    } else if (item.type == Item::Application) {
        const App app = apps[item.index];
        if (!isCommand(app)) {
            error = launch(app);
            if (!error.isEmpty()) return update();
        }
        usage.record(app.id, now);
        if (!isCommand(app)) return qApp->quit();
        setMode(isDefine(app) ? Mode::Dictionary : app.id == "command:clipboard" ? Mode::Clipboard
                : app.id == "command:wallpaper" ? Mode::Wallpaper : app.id == "command:pomodoro" ? Mode::Pomodoro : Mode::Calculations);
    } else if (item.type == Item::Clipping) {
        useClip(true);
    } else if (item.type == Item::Word) {
        const QList<Sense> senses = dictionary.define(words[item.index]);
        if (!senses.isEmpty()) copyAndClose(senses[0].definition.toUtf8(), "text/plain", false);
    } else if (item.type == Item::Picture) {
        setWallpaper("*");
    } else if (item.type == Item::Countdown) {
        const qint64 ms = QDateTime::currentMSecsSinceEpoch();
        changePomodoro(pomodoro.endsAt ? paused(pomodoro, ms) : resumed(pomodoro, ms), false);
    } else if (item.type == Item::StopTimer) {
        changePomodoro(stopped(pomodoro, QDateTime::currentMSecsSinceEpoch()), false);
    } else if (item.type == Item::StartTimer) {
        const Phase phase = Phase(item.index);
        changePomodoro(started(pomodoro, phase, minutes ? minutes : phaseMinutes(phase), QDateTime::currentMSecsSinceEpoch()), true);
    } else {
        copyAndClose(past[item.index].result.toUtf8(), "text/plain", false);
    }
}

void Panel::copyAndClose(const QByteArray &data, const QString &type, bool paste)
{
    if (!copy(data, type)) {
        error = "Could not copy";
        return update();
    }
    if (paste && !target.address.isEmpty()) afterClose = [window = target] { pasteInto(window); };
    qApp->quit();
}

void Panel::useClip(bool paste)
{
    const Clip &c = clips[items[selected].index];
    if (c.kind == ClipKind::Image) return copyAndClose(store.image(c.id), "image/png", paste);
    if (c.kind != ClipKind::File) return copyAndClose(c.text.toUtf8(), "text/plain", paste);
    QByteArray list;
    for (const QString &path : c.text.split(u'\n')) list += QUrl::fromLocalFile(path).toEncoded() + "\r\n";
    copyAndClose(list, "text/uri-list", paste);
}

void Panel::pinClip()
{
    const Clip c = clips[items[selected].index];
    store.setPinned(c.id, !c.pinned);
    refresh();
    for (int i = 0; i < items.size(); ++i)
        if (clips[items[i].index].id == c.id) select(i);
}

void Panel::removeSelected()
{
    const Item item = items[selected];
    if (item.type == Item::Clipping) store.removeClip(clips[item.index].id);
    else if (item.type == Item::Past) store.removeCalculation(past[item.index].id);
    else return;
    refresh(selected);
}

void Panel::setWallpaper(const QString &monitor)
{
    QStringList names;
    for (const Monitor &m : screens) names << m.name;
    const Wallpapers next = withWallpaper(shown, pictures[items[selected].index], monitor, names);
    for (const QStringList &command : wallpaperCommands(next)) {
        if (!QStandardPaths::findExecutable(command[0]).isEmpty()) continue;
        error = command[0] + " is not installed";
        return update();
    }
    if (!saveWallpapers(dataDir + "/wallpaper.json", next)) {
        error = "Could not save the choice";
        return update();
    }
    afterClose = [next] { showWallpapers(next); };
    qApp->quit();
}

void Panel::makePreviews()
{
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/launcher/wallpapers";
    for (const QString &file : allPictures) {
        if (previews.contains(file)) continue;
        previewMaker.start([this, file, cache] {
            const QImage image = wallpaperPreview(file, cache);
            QMetaObject::invokeMethod(this, [this, file, image] {
                previews[file] = image;
                update();
            });
        });
    }
}

QList<MenuEntry> Panel::actions()
{
    if (items.isEmpty()) return {};
    const Item item = items[selected];
    QList<MenuEntry> out;
    if (item.type == Item::Clipping) {
        const Clip c = clips[item.index];
        if (!target.address.isEmpty()) out.append({"Paste to " + appName(target.windowClass), "↵", [this] { useClip(true); }});
        out.append({"Copy to Clipboard", "ctrl ↵", [this] { useClip(false); }});
        if (c.kind == ClipKind::Link || c.kind == ClipKind::File)
            out.append({c.kind == ClipKind::Link ? "Open in Browser" : "Open File", "ctrl O", [c] {
                QDesktopServices::openUrl(c.kind == ClipKind::Link ? QUrl(c.text.trimmed()) : QUrl::fromLocalFile(c.text.section(u'\n', 0, 0)));
                qApp->quit();
            }});
        out.append({c.pinned ? "Unpin Entry" : "Pin Entry", "ctrl .", [this] { pinClip(); }});
        out.append({"Delete Entry", "ctrl X", [this] { removeSelected(); }});
        out.append({"Delete All Entries…", "ctrl ⇧ X", [this] {
            showMenu({{"Keep everything", "", [] {}}, {"Delete all but pinned", "", [this] { store.clearClips(); refresh(); }}});
        }});
    } else if (item.type == Item::Word) {
        const QString word = words[item.index];
        out.append({"Copy Definition", "↵", [this] { open(selected); }});
        out.append({"Copy Word", "ctrl ↵", [this, word] { copyAndClose(word.toUtf8(), "text/plain", false); }});
    } else if (item.type == Item::Past) {
        const Calculation c = past[item.index];
        out.append({"Copy Answer", "↵", [this] { open(selected); }});
        out.append({"Copy Question", "ctrl ↵", [this, c] { copyAndClose(c.question.toUtf8(), "text/plain", false); }});
        out.append({"Delete Entry", "ctrl X", [this] { removeSelected(); }});
    } else if (item.type == Item::Picture) {
        out.append({screens.size() > 1 ? "Set on All Monitors" : "Set Wallpaper", "↵", [this] { setWallpaper("*"); }});
        for (int i = 0; screens.size() > 1 && i < screens.size() && i < 9; ++i) {
            const QString side = screens.size() == 2 ? (i ? "Right Monitor" : "Left Monitor") : screens[i].name;
            out.append({"Set on " + side, "ctrl " + QString::number(i + 1), [this, name = screens[i].name] { setWallpaper(name); }});
        }
        out.append({"Open Wallpaper Folder", "ctrl O", [] {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QDir::homePath() + "/Pictures/Wallpapers"));
            qApp->quit();
        }});
    } else if (item.type == Item::Countdown) {
        out.append({pomodoro.endsAt ? "Pause" : "Resume", "↵", [this] { open(selected); }});
    } else if (item.type == Item::StopTimer) {
        out.append({"Stop", "↵", [this] { open(selected); }});
    } else if (item.type == Item::StartTimer) {
        out.append({"Start", "↵", [this] { open(selected); }});
    } else if (item.type == Item::Calculator) {
        out.append({"Copy Answer", "↵", [this] { open(selected); }});
        out.append({"Copy Unformatted Answer", "ctrl ↵", [this] { copyAndClose(QString(answer->result).remove(u',').toUtf8(), "text/plain", false); }});
        out.append({"Show Calculator History", "", [this] { setMode(Mode::Calculations); }});
    }
    return out;
}

void Panel::showMenu(const QList<MenuEntry> &entries, bool isFilter)
{
    menu = entries;
    menuSelected = 0;
    menuIsFilter = isFilter;
    update();
}

// --- Layout

static bool isCard(const Item &item) { return item.type == Item::Calculator || item.type == Item::Countdown; }

int Panel::heightOf(int i) const
{
    const bool heading = !items[i].section.isEmpty() && (i == 0 || items[i - 1].section != items[i].section);
    return (heading ? Heading : 0) + (isCard(items[i]) ? Card : Row);
}

int Panel::topOf(int index) const
{
    int y = 0;
    for (int i = 0; i < index; ++i) y += heightOf(i);
    return y;
}

int Panel::contentHeight() const { return topOf(items.size()); }

QRect Panel::frame() const
{
    // Centred at full size, so the search box stays put while the list grows and shrinks
    const int list = mode == Mode::Root || mode == Mode::Pomodoro ? std::clamp(contentHeight(), Row, List) : List;
    return {(width() - Width) / 2, (height() - FullHeight) / 2, Width, Header + list + 2 + Footer};
}

QRect Panel::listArea() const
{
    const QRect box = frame();
    return {box.x(), box.y() + Header, split() ? SplitAt : Width, box.height() - Header - Footer - 2};
}

QRect Panel::detailArea() const
{
    const QRect box = frame();
    return {box.x() + SplitAt, box.y() + Header, Width - SplitAt, List};
}

QRect Panel::filterArea() const
{
    const QRect box = frame();
    return {box.right() - Pad - 150, box.y() + Pad + 2, 150, Row - 4};
}

QRect Panel::menuArea() const
{
    const QRect box = frame();
    const int h = int(menu.size()) * Row + Pad * 2, w = menuIsFilter ? 190 : 340;
    if (menuIsFilter) return {box.right() - Pad - w, filterArea().bottom() + 6, w, h};
    return {box.right() - Pad - w, box.bottom() - Footer - h - 6, w, h};
}

int Panel::rowAt(QPoint at) const
{
    const QRect area = listArea();
    if (!area.contains(at)) return -1;
    int y = area.y() - scroll;
    for (int i = 0; i < items.size(); ++i) {
        y += heightOf(i);
        if (at.y() < y) return i;
    }
    return -1;
}

// --- Drawing

QPixmap Panel::icon(const QString &name, int size)
{
    const QString key = name + ':' + QString::number(size);
    const auto it = icons.constFind(key);
    if (it != icons.constEnd()) return *it;
    const QIcon found = name.startsWith(u'/') || name.startsWith(u':') ? QIcon(name) : QIcon::fromTheme(name);
    QPixmap pixels = found.pixmap(QSize(size, size), devicePixelRatioF());
    if (pixels.isNull()) pixels = QIcon::fromTheme("application-x-executable").pixmap(QSize(size, size), devicePixelRatioF());
    return *icons.insert(key, pixels);
}

const App *Panel::appFor(const QString &windowClass) const
{
    if (windowClass.isEmpty()) return nullptr;
    for (const App &a : apps)
        if (a.windowClass.compare(windowClass, Qt::CaseInsensitive) == 0 || a.id.compare(windowClass + ".desktop", Qt::CaseInsensitive) == 0) return &a;
    for (const App &a : apps)
        if (a.name.compare(windowClass, Qt::CaseInsensitive) == 0) return &a;
    return nullptr;
}

QString Panel::appName(const QString &windowClass) const
{
    if (const App *a = appFor(windowClass)) return a->name;
    return windowClass.isEmpty() ? "Unknown" : windowClass[0].toUpper() + windowClass.mid(1);
}

static void drawCentred(QPainter &p, const QPixmap &pixels, const QRect &box)
{
    const QSizeF size = pixels.deviceIndependentSize();
    p.drawPixmap(QPointF(box.x() + (box.width() - size.width()) / 2, box.y() + (box.height() - size.height()) / 2), pixels);
}

static QString titleOf(const Clip &c)
{
    if (c.kind == ClipKind::Image) return QString("Image (%1×%2)").arg(c.size.width()).arg(c.size.height());
    if (c.kind == ClipKind::File) {
        const QStringList paths = c.text.split(u'\n');
        return QFileInfo(paths[0]).fileName() + (paths.size() > 1 ? QString(" and %1 more").arg(paths.size() - 1) : QString());
    }
    return c.text.left(300).simplified();
}

static QColor colorOf(const QString &text)
{
    const QString t = text.trimmed();
    if (t.startsWith(u'#')) return QColor(t);
    const QStringList n = t.section(u'(', 1).chopped(1).split(u',');
    return n.size() == 3 ? QColor(std::min(255, n[0].toInt()), std::min(255, n[1].toInt()), std::min(255, n[2].toInt())) : QColor();
}

void Panel::drawRow(QPainter &p, int index, QRect row)
{
    const Item &item = items[index];
    if (index == selected) {
        p.setPen(Qt::NoPen);
        p.setBrush(Selection);
        p.drawRoundedRect(row, 8, 8);
    }
    QString name, kind;
    const QRect at(row.x() + 5, row.y() + (Row - IconSize) / 2, IconSize, IconSize);
    if (item.type == Item::Application) {
        const App &app = apps[item.index];
        name = app.name;
        kind = isCommand(app) ? "Command" : "Application";
        if (app.id == "command:pomodoro" && pomodoro.active())
            kind = phaseName(pomodoro.phase) + (pomodoro.endsAt ? " " : " paused ") + clockText(pomodoro.remaining(QDateTime::currentMSecsSinceEpoch()));
        drawCentred(p, icon(app.icon), at);
    } else if (item.type == Item::Define) {
        name = "Define “" + defining + "”";
        kind = "Command";
        drawCentred(p, icon("accessories-dictionary-symbolic"), at);
    } else if (item.type == Item::Clipping) {
        const Clip &c = clips[item.index];
        name = titleOf(c);
        if (c.kind == ClipKind::Image) {
            QPixmap &thumb = thumbnails[c.id];
            if (thumb.isNull()) {
                thumb.loadFromData(c.thumbnail);
                thumb = thumb.scaled(at.size() * devicePixelRatioF(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
                thumb.setDevicePixelRatio(devicePixelRatioF());
            }
            drawCentred(p, thumb, at);
        } else if (c.kind == ClipKind::Color) {
            p.setPen(Border);
            p.setBrush(colorOf(c.text));
            p.drawEllipse(at.adjusted(4, 4, -4, -4));
        } else {
            drawCentred(p, icon(c.kind == ClipKind::Link ? "text-html" : c.kind == ClipKind::Email ? "internet-mail"
                                : c.kind == ClipKind::File ? "document-multiple" : "text-x-generic", 20), at);
        }
    } else if (item.type == Item::Word) {
        name = words[item.index];
    } else if (item.type == Item::Picture) {
        const QString &file = pictures[item.index];
        name = QFileInfo(file).completeBaseName();
        if (shown.values().contains(file)) kind = "✓";
        if (const QImage preview = previews.value(file); !preview.isNull()) {
            QPixmap &thumb = icons["wallpaper:" + file];
            if (thumb.isNull()) {
                thumb = QPixmap::fromImage(preview.scaled(at.size() * devicePixelRatioF(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
                thumb.setDevicePixelRatio(devicePixelRatioF());
            }
            drawCentred(p, thumb, at);
        }
    } else if (item.type == Item::StartTimer) {
        const Phase phase = Phase(item.index);
        name = "Start " + phaseName(phase);
        kind = QString("%1 min").arg(minutes ? minutes : phaseMinutes(phase));
        drawCentred(p, icon(phaseIcon(dataDir + "/icons", phase)), at);
    } else if (item.type == Item::StopTimer) {
        name = "Stop Timer";
        drawCentred(p, icon(pomodoroIcon(dataDir + "/icons", "stop")), at);
    } else {
        name = past[item.index].question;
        kind = "= " + past[item.index].result;
    }
    const QFont font = split() ? sized(0.85) : sized(1), small = sized(item.type == Item::Past ? 0.95 : 0.8);
    const int kindWidth = kind.isEmpty() ? 0 : std::min(Width / 2, QFontMetrics(small).horizontalAdvance(kind) + 20);
    const bool plain = item.type == Item::Word || item.type == Item::Past;
    const QRect text = row.adjusted(plain ? 10 : 37, 0, -kindWidth - 8, 0);
    p.setFont(font);
    p.setPen(Text);
    p.drawText(text, Qt::AlignVCenter, elided(font, name, text.width()));
    if (kind.isEmpty()) return;
    p.setFont(small);
    p.setPen(item.type == Item::Past ? Text : Dim);
    p.drawText(QRect(row.right() - kindWidth, row.y(), kindWidth - 9, Row), Qt::AlignVCenter | Qt::AlignRight, elided(small, kind, kindWidth));
}

void Panel::drawCard(QPainter &p, QRect card)
{
    p.setPen(selected == 0 ? QPen(Selection, 2) : QPen(Qt::NoPen));
    p.setBrush(Raised);
    p.drawRoundedRect(QRectF(card).adjusted(1, 1, -1, -1), 8, 8);
    const int half = card.width() / 2;
    const auto side = [&](QRect box, const QString &text, const QString &caption) {
        QFont big = sized(1.6, true);
        for (double s = 1.6; s > 0.85 && QFontMetrics(big).horizontalAdvance(text) > box.width(); s -= 0.1) big = sized(s, true);
        p.setFont(big);
        p.setPen(Text);
        p.drawText(box.adjusted(0, 22, 0, -50), Qt::AlignCenter, elided(big, text, box.width()));
        const QFont small = sized(0.75);
        const QString label = elided(small, caption, box.width() - 20);
        const int w = QFontMetrics(small).horizontalAdvance(label) + 18;
        const QRect pill(box.center().x() - w / 2, box.bottom() - 40, w, 22);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#3a3a3a"));
        p.drawRoundedRect(pill, 6, 6);
        p.setFont(small);
        p.setPen(QColor("#c0c0c0"));
        p.drawText(pill, Qt::AlignCenter, label);
    };
    side({card.x() + 12, card.y(), half - 40, card.height()}, answer->question, answer->from);
    side({card.x() + half + 28, card.y(), half - 40, card.height()}, answer->result, answer->to);
    p.setFont(sized(1.3));
    p.setPen(Dim);
    p.drawText(card, Qt::AlignCenter, "→");
}

void Panel::drawCountdown(QPainter &p, QRect card)
{
    p.setPen(selected == 0 ? QPen(Selection, 2) : QPen(Qt::NoPen));
    p.setBrush(Raised);
    p.drawRoundedRect(QRectF(card).adjusted(1, 1, -1, -1), 8, 8);
    drawCentred(p, icon(phaseIcon(dataDir + "/icons", pomodoro.phase), 72), QRect(card.x() + 24, card.y(), 72, card.height()));
    p.setFont(sized(2.4, true));
    p.setPen(pomodoro.endsAt ? Text : Dim);
    p.drawText(card.adjusted(0, 14, 0, -42), Qt::AlignCenter, clockText(pomodoro.remaining(QDateTime::currentMSecsSinceEpoch())));
    QString label = phaseName(pomodoro.phase);
    if (pomodoro.phase == Phase::Focus) label += QString(" %1 of %2").arg(pomodoro.done % SessionsPerRound + 1).arg(SessionsPerRound);
    if (!pomodoro.endsAt) label += " · Paused";
    p.setFont(sized(0.8));
    p.setPen(Dim);
    p.drawText(card.adjusted(0, 70, 0, -12), Qt::AlignCenter, label);
}

void Panel::drawClip(QPainter &p, const Clip &c, QRect area)
{
    static const char *kinds[] = {"Text", "Link", "Email", "Color", "Image", "File"};
    const QLocale en(QLocale::English, QLocale::UnitedKingdom);
    QList<QPair<QString, QString>> info = {{"Source", appName(c.app)}, {"Content type", kinds[int(c.kind)]}};
    if (c.kind == ClipKind::Image) {
        info << qMakePair(QString("Dimensions"), QString("%1×%2").arg(c.size.width()).arg(c.size.height()));
        info << qMakePair(QString("Image size"), en.formattedDataSize(c.bytes, 1, QLocale::DataSizeTraditionalFormat));
    } else if (c.kind == ClipKind::File) {
        info << qMakePair(QString("Files"), en.toString(c.text.count(u'\n') + 1));
    } else {
        info << qMakePair(QString("Characters"), en.toString(c.text.size()));
        info << qMakePair(QString("Words"), en.toString(c.text.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts).size()));
    }
    if (c.copies > 1) info << qMakePair(QString("Times copied"), en.toString(c.copies));
    const QString age = ageOf(c.when);
    info << qMakePair(QString(c.copies > 1 ? "Last copied" : "Copied"),
                      (age == "Today" || age == "Yesterday" ? age : en.toString(c.when.date(), "ddd d MMM yyyy")) + " at " + en.toString(c.when.time(), "HH:mm"));

    const QRect preview = area.adjusted(Pad * 2, Pad, -Pad * 2, -infoHeight(info.size()) - Pad * 2);
    if (c.kind == ClipKind::Image && !picture.isNull()) {
        const QSize fit = picture.size().scaled(preview.size(), Qt::KeepAspectRatio).boundedTo(picture.size());
        p.drawPixmap(QRect(preview.center() - QPoint(fit.width() / 2, fit.height() / 2), fit), picture);
    } else if (c.kind == ClipKind::Color) {
        p.setPen(Border);
        p.setBrush(colorOf(c.text));
        p.drawRoundedRect(QRect(preview.center() - QPoint(60, 50), QSize(120, 80)), 10, 10);
        p.setPen(Text);
        p.setFont(sized(0.9));
        p.drawText(preview.adjusted(0, preview.height() / 2 + 36, 0, 0), Qt::AlignHCenter | Qt::AlignTop, c.text.trimmed());
    } else {
        drawDetail(p, preview);
    }
    drawInfo(p, info, area);
}

void Panel::drawWallpaper(QPainter &p, const QString &file, QRect area)
{
    const QImage image = previews.value(file);
    const QLocale en(QLocale::English, QLocale::UnitedKingdom);
    QStringList on;
    for (auto it = shown.begin(); it != shown.end(); ++it)
        if (*it == file) on << (it.key() == "*" ? (screens.size() > 1 ? "All monitors" : "Yes") : it.key());
    const QList<QPair<QString, QString>> info = {
        {"Type", isAnimated(file) ? "Animated" : "Picture"},
        {"Dimensions", image.isNull() ? "…" : image.text("size").replace(u'x', u'×')},
        {"File size", en.formattedDataSize(QFileInfo(file).size(), 1, QLocale::DataSizeTraditionalFormat)},
        {"In use", on.isEmpty() ? "No" : on.join(", ")}};
    const QRect preview = area.adjusted(Pad * 2, Pad, -Pad * 2, -infoHeight(info.size()) - Pad * 2);
    if (!image.isNull()) {
        const QSize fit = image.size().scaled(preview.size(), Qt::KeepAspectRatio);
        p.drawImage(QRect(preview.center() - QPoint(fit.width() / 2, fit.height() / 2), fit), image);
    } else {
        p.setPen(Dim);
        p.setFont(sized(0.8));
        p.drawText(preview, Qt::AlignCenter, previews.contains(file) ? "No preview" : "Loading…");
    }
    drawInfo(p, info, area);
}

void Panel::drawInfo(QPainter &p, const QList<QPair<QString, QString>> &info, QRect area)
{
    const int height = infoHeight(info.size());
    const QRect box(area.x() + Pad * 2, area.bottom() - height, area.width() - Pad * 4, height);
    p.setPen(Border);
    p.drawLine(area.x(), box.y() - 2, area.right(), box.y() - 2);
    const QFont small = sized(0.75);
    p.setFont(sized(0.75, true));
    p.setPen(Dim);
    p.drawText(QRect(box.x(), box.y() + 2, box.width(), 24), Qt::AlignVCenter, "Information");
    p.setFont(small);
    for (int i = 0; i < info.size(); ++i) {
        const QRect line(box.x(), box.y() + 27 + i * InfoRow, box.width(), InfoRow);
        p.setPen(Dim);
        p.drawText(line, Qt::AlignVCenter, info[i].first);
        p.setPen(Text);
        p.drawText(line, Qt::AlignVCenter | Qt::AlignRight, elided(small, info[i].second, line.width() - 120));
        if (i == info.size() - 1) break;
        p.setPen(QColor("#303030"));
        p.drawLine(line.bottomLeft(), line.bottomRight());
    }
}

void Panel::drawDetail(QPainter &p, QRect area)
{
    detailScroll = std::clamp(detailScroll, 0, std::max(0, int(detail.size().height()) - area.height()));
    p.save();
    p.setClipRect(area);
    p.translate(area.x(), area.y() - detailScroll);
    QAbstractTextDocumentLayout::PaintContext context;
    context.palette.setColor(QPalette::Text, Text);
    context.clip = QRectF(0, detailScroll, area.width(), area.height());
    detail.documentLayout()->draw(&p, context);
    p.restore();
}

// Draws key caps ending at `right` and returns where they start
int Panel::drawKeys(QPainter &p, int right, int middle, const QString &keys)
{
    const QFont font = sized(0.7);
    p.setFont(font);
    const QStringList caps = keys.split(u' ', Qt::SkipEmptyParts);
    for (auto it = caps.rbegin(); it != caps.rend(); ++it) {
        const int w = std::max(20, QFontMetrics(font).horizontalAdvance(*it) + 10);
        const QRectF cap(right - w + 0.5, middle - 9.5, w - 1, 18);
        p.setPen(Dim);
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(cap, 4, 4);
        p.setPen(Text);
        p.drawText(cap, Qt::AlignCenter, *it);
        right -= w + 4;
    }
    return right + 4;
}

void Panel::drawFooter(QPainter &p, QRect foot)
{
    p.setPen(Border);
    p.drawLine(QPointF(foot.x() + 1, foot.y() + 0.5), QPointF(foot.right(), foot.y() + 0.5));
    const QFont small = sized(0.8);
    p.setFont(small);
    const QString name = mode == Mode::Clipboard ? "Clipboard History" : mode == Mode::Dictionary ? "Define Word" : mode == Mode::Calculations ? "Calculator History" : mode == Mode::Wallpaper ? "Change Wallpaper" : mode == Mode::Pomodoro ? "Pomodoro" : "";
    p.setPen(error.isEmpty() ? Dim : Accent.lighter(140));
    p.drawText(foot.adjusted(Pad * 2, 0, -Width / 2, 0), Qt::AlignVCenter, error.isEmpty() ? name : error);

    int x = foot.right() - Pad - 4;
    const auto hint = [&](const QString &label, const QString &keys) {
        x = drawKeys(p, x, foot.center().y() + 1, keys) - 8;
        const QString text = elided(small, label, 260);
        const int w = QFontMetrics(small).horizontalAdvance(text);
        p.setFont(small);
        p.setPen(Text);
        p.drawText(QRect(x - w, foot.y(), w + 1, foot.height()), Qt::AlignVCenter, text);
        x -= w + 18;
    };
    const QList<MenuEntry> entries = actions();
    if (!entries.isEmpty()) {
        hint("Actions", "ctrl K");
        hint(entries[0].label, "↵");
    } else if (mode == Mode::Root) {
        const bool cmd = !items.isEmpty() && (items[selected].type == Item::Define || isCommand(apps[items[selected].index]));
        hint(cmd ? "Open Command" : "Open", "↵");
        hint("Close", "esc");
    } else {
        hint(fromRoot ? "Back" : "Close", "esc");
    }
}

void Panel::drawMenu(QPainter &p)
{
    const QRect area = menuArea();
    p.setPen(Border);
    p.setBrush(QColor("#262626"));
    p.drawRoundedRect(QRectF(area).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
    const QFont font = sized(0.85);
    for (int i = 0; i < menu.size(); ++i) {
        const QRect row(area.x() + Pad, area.y() + Pad + i * Row, area.width() - Pad * 2, Row);
        if (i == menuSelected) {
            p.setPen(Qt::NoPen);
            p.setBrush(Selection);
            p.drawRoundedRect(row, 6, 6);
        }
        const int keys = menu[i].keys.isEmpty() ? row.right() - 4 : drawKeys(p, row.right() - 6, row.center().y() + 1, menu[i].keys) - 8;
        p.setFont(font);
        p.setPen(menu[i].label.startsWith("Delete") ? QColor("#ff7b72") : Text);
        p.drawText(row.adjusted(10, 0, 0, 0), Qt::AlignVCenter, elided(font, menu[i].label, keys - row.x() - 10));
    }
}

void Panel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRect box = frame();
    p.setPen(Border);
    p.setBrush(Background);
    p.drawRoundedRect(QRectF(box).adjusted(0.5, 0.5, -0.5, -0.5), Radius, Radius);

    if (mode != Mode::Root) { // the way back
        const QRect back(box.x() + Pad * 2, box.y() + Pad + 5, 24, 24);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#333333"));
        p.drawRoundedRect(back, 6, 6);
        p.setPen(Text);
        p.setFont(sized(0.9));
        p.drawText(back, Qt::AlignCenter, "←");
        p.setPen(Border);
        p.drawLine(box.x() + 1, box.y() + Header - 1, box.right() - 1, box.y() + Header - 1);
    }
    if (mode == Mode::Clipboard) {
        static const char *names[] = {"Text Only", "Links Only", "Emails Only", "Colors Only", "Images Only", "Files Only"};
        const QRect area = filterArea();
        p.setPen(Border);
        p.setBrush(Raised);
        p.drawRoundedRect(QRectF(area).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
        p.setPen(Text);
        p.setFont(sized(0.8));
        p.drawText(area.adjusted(10, 0, 0, 0), Qt::AlignVCenter, filter ? names[int(*filter)] : "All Types");
        p.setPen(Dim);
        p.drawText(area.adjusted(0, 0, -10, 0), Qt::AlignVCenter | Qt::AlignRight, "▾");
    }

    const QRect area = listArea();
    p.save();
    p.setClipRect(area);
    int y = area.y() - scroll;
    for (int i = 0; i < items.size(); ++i) {
        const int h = heightOf(i), body = isCard(items[i]) ? Card : Row;
        if (y + h > area.y() && y < area.bottom()) {
            if (h > body) {
                p.setFont(sized(0.75, true));
                p.setPen(Dim);
                p.drawText(QRect(area.x() + Pad * 2, y, area.width(), Heading), Qt::AlignVCenter, items[i].section);
            }
            const QRect row(area.x() + Pad, y + h - body, area.width() - Pad * 2, body);
            if (items[i].type == Item::Calculator) drawCard(p, row.adjusted(0, 0, 0, -6));
            else if (items[i].type == Item::Countdown) drawCountdown(p, row.adjusted(0, 0, 0, -6));
            else drawRow(p, i, row);
        }
        y += h;
    }
    p.restore();

    if (split()) {
        p.setPen(Border);
        p.drawLine(area.right(), area.y(), area.right(), area.bottom() + 2);
        if (!items.isEmpty()) {
            if (mode == Mode::Clipboard) drawClip(p, clips[items[selected].index], detailArea());
            else if (mode == Mode::Wallpaper) drawWallpaper(p, pictures[items[selected].index], detailArea());
            else drawDetail(p, detailArea().adjusted(Pad * 2, Pad + 4, -Pad * 2, -Pad));
        }
    }
    if (items.isEmpty()) {
        p.setFont(sized(0.9));
        p.setPen(Dim);
        const bool typed = !field.text().trimmed().isEmpty();
        const QString text = mode == Mode::Root ? "No results"
            : mode == Mode::Clipboard ? (typed || filter ? "No matching entries" : "Nothing copied yet")
            : mode == Mode::Calculations ? (typed ? "No matching calculations" : "No calculations yet")
            : mode == Mode::Wallpaper ? (typed ? "No matching wallpapers" : "Put pictures or videos in ~/Pictures/Wallpapers")
            : mode == Mode::Pomodoro ? "Type a number of minutes, up to 600"
            : !dictionary.available() ? "Run scripts/get-dictionary.sh first" : typed ? "No such word" : "Type a word";
        p.drawText(QRect(box.x() + Pad * 2, area.y(), Width, Row + 8), Qt::AlignVCenter, text);
    }
    drawFooter(p, QRect(box.x(), box.bottom() + 1 - Footer, Width, Footer));
    if (!menu.isEmpty()) drawMenu(p);
}

// --- Input

void Panel::resizeEvent(QResizeEvent *)
{
    const QRect box = frame();
    const int left = mode == Mode::Root ? 0 : 34, right = mode == Mode::Clipboard ? 160 : 0;
    field.setGeometry(box.x() + Pad * 2 - 2 + left, box.y() + Pad, Width - Pad * 4 - left - right, Row);
}

void Panel::mouseMoveEvent(QMouseEvent *e)
{
    const QPoint at = e->position().toPoint();
    if (!menu.isEmpty()) {
        const int row = (at.y() - menuArea().y() - Pad) / Row;
        if (menuArea().contains(at) && row < menu.size() && row != menuSelected) {
            menuSelected = row;
            update();
        }
        return;
    }
    const int row = rowAt(at);
    if (row >= 0 && row != selected) select(row);
}

void Panel::mousePressEvent(QMouseEvent *e)
{
    const QPoint at = e->position().toPoint();
    if (!menu.isEmpty()) {
        const QRect area = menuArea();
        const QList<MenuEntry> entries = std::exchange(menu, {});
        update();
        if (area.contains(at)) entries[std::clamp<int>((at.y() - area.y() - Pad) / Row, 0, entries.size() - 1)].run();
        return;
    }
    if (!frame().contains(at)) return qApp->quit();
    if (e->button() != Qt::LeftButton) return;
    if (mode != Mode::Root && at.y() < frame().y() + Header) {
        if (at.x() < frame().x() + 44) return leave();
        if (mode == Mode::Clipboard && filterArea().contains(at)) {
            QKeyEvent press(QEvent::KeyPress, Qt::Key_P, Qt::ControlModifier);
            eventFilter(&field, &press);
        }
        return;
    }
    const int row = rowAt(at);
    if (row >= 0) open(row);
}

void Panel::wheelEvent(QWheelEvent *e)
{
    if (!menu.isEmpty()) return;
    if (split() && detailArea().contains(e->position().toPoint())) {
        detailScroll -= e->angleDelta().y() / 2;
        return update();
    }
    wheel += e->angleDelta().y();
    const int steps = wheel / 120;
    wheel %= 120;
    if (steps) select(selected - steps);
}

bool Panel::eventFilter(QObject *, QEvent *event)
{
    if (event->type() != QEvent::KeyPress) return false;
    const auto *e = static_cast<QKeyEvent *>(event);
    const bool ctrl = e->modifiers() & Qt::ControlModifier, shift = e->modifiers() & Qt::ShiftModifier;
    const int key = e->key();
    const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
    const bool down = key == Qt::Key_Down || key == Qt::Key_Tab || (ctrl && (key == Qt::Key_N || key == Qt::Key_J));
    const bool up = key == Qt::Key_Up || key == Qt::Key_Backtab || (ctrl && key == Qt::Key_P && mode != Mode::Clipboard) || (ctrl && key == Qt::Key_K && shift);

    if (!menu.isEmpty()) {
        const int n = menu.size();
        if (key == Qt::Key_Escape || (ctrl && (key == Qt::Key_K || (key == Qt::Key_P && menuIsFilter)))) menu.clear();
        else if (enter) {
            const auto run = menu[menuSelected].run; // running it may open another menu
            menu.clear();
            run();
        } else if (down) menuSelected = (menuSelected + 1) % n;
        else if (up) menuSelected = (menuSelected + n - 1) % n;
        update();
        return true;
    }

    const int last = items.size() - 1;
    if (key == Qt::Key_Escape) leave();
    else if (key == Qt::Key_Backspace && field.text().isEmpty() && mode != Mode::Root && fromRoot) leave();
    else if (down) select(selected == last ? 0 : selected + 1);
    else if (up) select(selected == 0 ? last : selected - 1);
    else if (key == Qt::Key_PageDown) select(selected + 10);
    else if (key == Qt::Key_PageUp) select(selected - 10);
    else if (enter && !ctrl) open(selected);
    else if (ctrl && key == Qt::Key_K) showMenu(actions());
    else if (ctrl && key == Qt::Key_P) {
        QList<MenuEntry> kinds = {{"All Types", "", [this] { filter.reset(); refresh(); }}};
        const QPair<const char *, ClipKind> all[] = {{"Text Only", ClipKind::Text}, {"Images Only", ClipKind::Image}, {"Files Only", ClipKind::File},
                                                     {"Links Only", ClipKind::Link}, {"Emails Only", ClipKind::Email}, {"Colors Only", ClipKind::Color}};
        for (const auto &[label, kind] : all) kinds.append({label, "", [this, kind = kind] { filter = kind; refresh(); }});
        showMenu(kinds, true);
    } else if (ctrl) {
        // The shortcuts shown in the actions menu
        const QString pressed = QString(shift ? "ctrl ⇧ " : "ctrl ") + (enter ? "↵" : key == Qt::Key_Period ? "." : QString(QChar(key)));
        if (key == Qt::Key_X && field.hasSelectedText()) return false; // cutting text
        for (const MenuEntry &entry : actions()) {
            if (entry.keys != pressed) continue;
            entry.run();
            return true;
        }
        return false;
    } else return false;
    return true;
}
