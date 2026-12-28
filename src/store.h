#pragma once
#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QSize>
#include <QString>
#include <QSqlDatabase>
#include <optional>

enum class ClipKind { Text, Link, Email, Color, Image, File };

struct Clip {
    qint64 id = 0;
    ClipKind kind = ClipKind::Text;
    QString text;  // for files, one path per line
    QString app;   // window class it was copied from
    QDateTime when;
    int copies = 1;
    bool pinned = false;
    QSize size;    // images only
    qint64 bytes = 0;
    QByteArray thumbnail;
};

struct Calculation {
    qint64 id = 0;
    QString question, result;
    QDateTime when;
};

ClipKind kindOf(const QString &text);

// Clipboard and calculator history, in one database only this user can read.
// Entries that aren't pinned are dropped after 90 days.
class Store {
public:
    explicit Store(const QString &file);
    ~Store();

    bool addText(ClipKind kind, const QString &text, const QString &app, const QDateTime &when);
    bool addImage(const QByteArray &png, const QString &app, const QDateTime &when);
    QList<Clip> clips(const QString &search = {}, std::optional<ClipKind> kind = {}) const; // pinned first, then newest
    QByteArray image(qint64 id) const;
    void setPinned(qint64 id, bool pinned);
    void removeClip(qint64 id);
    void clearClips(); // keeps pinned ones

    void addCalculation(const QString &question, const QString &result, const QDateTime &when);
    QList<Calculation> calculations(const QString &search = {}) const;
    void removeCalculation(qint64 id);

private:
    bool add(const QByteArray &key, ClipKind kind, const QString &text, const QByteArray &image, const QByteArray &thumbnail,
             QSize size, qint64 bytes, const QString &app, const QDateTime &when);
    QSqlDatabase db;
};
