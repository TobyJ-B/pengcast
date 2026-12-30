#pragma once
#include "apps.h"
#include "calc.h"
#include "desktop.h"
#include "dictionary.h"
#include "pomodoro.h"
#include "store.h"
#include "usage.h"
#include "wallpaper.h"

#include <QHash>
#include <QLineEdit>
#include <QPixmap>
#include <QTextDocument>
#include <QThreadPool>
#include <QTimer>
#include <QWidget>
#include <functional>

enum class Mode { Root, Clipboard, Dictionary, Calculations, Wallpaper, Pomodoro };

// One result. `index` points into the list for its type.
struct Item {
    enum Type { Application, Calculator, Define, Clipping, Word, Past, Picture, Countdown, StartTimer, StopTimer } type;
    int index = 0;
    QString section; // a heading is shown where this changes
};

struct MenuEntry {
    QString label, keys;
    std::function<void()> run;
};

// Covers the screen invisibly and draws the launcher in the middle, so a click anywhere else closes it.
class Panel : public QWidget {
public:
    Panel(QList<App> apps, const QString &dataDir, Mode start);
    ~Panel() override;
    // Work for after the window is gone, such as pasting
    std::function<void()> afterClose;

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    bool eventFilter(QObject *, QEvent *) override;

private:
    // Content
    void setMode(Mode, const QString &query = {});
    void leave();
    void refresh(int keep = 0); // rebuilds the results and selects row `keep`
    void refreshRoot();
    void askCalculator();
    void showDetail();
    void select(int index);
    // What Enter and the actions menu do
    void open(int index);
    void copyAndClose(const QByteArray &data, const QString &type, bool paste);
    void useClip(bool paste);
    void pinClip();
    void removeSelected();
    void setWallpaper(const QString &monitor);
    void makePreviews();
    void refreshPomodoro();
    void changePomodoro(const Pomodoro &next, bool close);
    QString pomodoroFile() const { return dataDir + "/pomodoro.json"; }
    QList<MenuEntry> actions();
    void showMenu(const QList<MenuEntry> &entries, bool filter = false);
    // Layout
    bool split() const { return mode == Mode::Clipboard || mode == Mode::Dictionary || mode == Mode::Wallpaper; }
    int heightOf(int index) const;
    int topOf(int index) const; // from the top of the list, heading included in the first row of a section
    int contentHeight() const;
    QRect frame() const;
    QRect listArea() const;
    QRect detailArea() const;
    QRect menuArea() const;
    QRect filterArea() const;
    int rowAt(QPoint) const;
    // Drawing
    void drawRow(QPainter &, int index, QRect row);
    void drawCard(QPainter &, QRect card);
    void drawCountdown(QPainter &, QRect card);
    void drawClip(QPainter &, const Clip &, QRect area);
    void drawWallpaper(QPainter &, const QString &file, QRect area);
    void drawInfo(QPainter &, const QList<QPair<QString, QString>> &info, QRect area);
    void drawDetail(QPainter &, QRect area);
    void drawFooter(QPainter &, QRect foot);
    void drawMenu(QPainter &);
    int drawKeys(QPainter &, int right, int middle, const QString &keys);
    QPixmap icon(const QString &name, int size = 24);
    const App *appFor(const QString &windowClass) const;
    QString appName(const QString &windowClass) const;

    QList<App> apps; // and the launcher's own commands
    Usage usage;
    Store store;
    Dictionary dictionary;
    Window target;
    Mode mode = Mode::Root;
    bool fromRoot = false;
    QString rootQuery;

    QList<Item> items;
    QList<Clip> clips;
    QList<Calculation> past;
    QStringList words;
    QString dataDir;
    QStringList allPictures, pictures;
    Wallpapers shown;
    QList<Monitor> screens;
    QHash<QString, QImage> previews;
    QThreadPool previewMaker;
    Pomodoro pomodoro;
    int minutes = 0; // typed, instead of the usual length
    QTimer tick;
    QString defining; // "define <this>" typed in the root search
    std::optional<ClipKind> filter;
    std::optional<Answer> answer;
    quint64 asked = 0; // the newest calculator question; older replies are dropped

    int selected = 0, scroll = 0, wheel = 0;
    QTextDocument detail;
    int detailScroll = 0;
    QPixmap picture;
    QList<MenuEntry> menu;
    int menuSelected = 0;
    bool menuIsFilter = false;
    QString error;
    QLineEdit field;
    QHash<QString, QPixmap> icons;
    QHash<qint64, QPixmap> thumbnails;
    QThreadPool worker; // one thread, the only one that touches the calculator engine
};
