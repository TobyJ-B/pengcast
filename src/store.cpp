#include "store.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QRegularExpression>
#include <QSqlQuery>
#include <QVariant>
#include <sys/stat.h>

constexpr qint64 Keep = 90LL * 24 * 3600;

ClipKind kindOf(const QString &text)
{
    static const QRegularExpression link("^(https?|ftp)://\\S+$", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression email("^[\\w.+-]+@[\\w-]+(\\.[\\w-]+)+$");
    static const QRegularExpression color("^(#([0-9a-f]{3}|[0-9a-f]{6})|rgb\\(\\s*\\d+\\s*,\\s*\\d+\\s*,\\s*\\d+\\s*\\))$", QRegularExpression::CaseInsensitiveOption);
    const QString t = text.trimmed();
    if (color.match(t).hasMatch()) return ClipKind::Color;
    if (link.match(t).hasMatch()) return ClipKind::Link;
    if (email.match(t).hasMatch()) return ClipKind::Email;
    return ClipKind::Text;
}

Store::Store(const QString &file)
{
    QDir().mkpath(QFileInfo(file).path());
    const mode_t old = umask(077); // the database and its journal hold private things
    db = QSqlDatabase::addDatabase("QSQLITE", file);
    db.setDatabaseName(file);
    db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=2000");
    if (db.open()) {
        QSqlQuery q(db);
        q.exec("PRAGMA secure_delete = ON"); // deleted entries are really gone
        q.exec("CREATE TABLE IF NOT EXISTS clips (id INTEGER PRIMARY KEY, key BLOB UNIQUE, kind INTEGER, text TEXT, image BLOB, thumbnail BLOB,"
               " width INTEGER, height INTEGER, bytes INTEGER, app TEXT, time INTEGER, copies INTEGER DEFAULT 1, pinned INTEGER DEFAULT 0)");
        q.exec("CREATE INDEX IF NOT EXISTS clips_order ON clips (pinned DESC, time DESC)");
        q.exec("CREATE TABLE IF NOT EXISTS calculations (id INTEGER PRIMARY KEY, question TEXT, result TEXT, time INTEGER, UNIQUE (question, result))");
    }
    umask(old);
}

Store::~Store()
{
    const QString name = db.connectionName();
    db.close();
    db = {};
    QSqlDatabase::removeDatabase(name);
}

static bool run(const QSqlDatabase &db, const QString &sql, const QVariantList &values = {})
{
    QSqlQuery q(db);
    q.prepare(sql);
    for (const QVariant &v : values) q.addBindValue(v);
    return q.exec();
}

// LIKE pattern for text that contains `s` literally
static QString containing(QString s)
{
    return '%' + s.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_") + '%';
}

bool Store::add(const QByteArray &key, ClipKind kind, const QString &text, const QByteArray &image, const QByteArray &thumbnail,
                QSize size, qint64 bytes, const QString &app, const QDateTime &when)
{
    const qint64 now = when.toSecsSinceEpoch();
    run(db, "DELETE FROM clips WHERE pinned = 0 AND time < ?", {now - Keep});
    // Copying the same thing again moves it to the top and keeps where it first came from
    return run(db, "INSERT INTO clips (key, kind, text, image, thumbnail, width, height, bytes, app, time) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
                   " ON CONFLICT (key) DO UPDATE SET time = excluded.time, copies = copies + 1",
               {key, int(kind), text, image, thumbnail, size.width(), size.height(), bytes, app, now});
}

bool Store::addText(ClipKind kind, const QString &text, const QString &app, const QDateTime &when)
{
    if (text.trimmed().isEmpty()) return false;
    const QByteArray utf8 = text.toUtf8();
    return add(QCryptographicHash::hash((kind == ClipKind::File ? "file:" : "text:") + utf8, QCryptographicHash::Sha256),
               kind, text, {}, {}, {0, 0}, utf8.size(), app, when);
}

bool Store::addImage(const QByteArray &data, const QString &app, const QDateTime &when)
{
    const QImage image = QImage::fromData(data);
    if (image.isNull()) return false;
    QByteArray thumbnail;
    QBuffer buffer(&thumbnail);
    buffer.open(QIODevice::WriteOnly);
    image.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(&buffer, "PNG");
    return add(QCryptographicHash::hash("image:" + data, QCryptographicHash::Sha256), ClipKind::Image, {}, data, thumbnail,
               image.size(), data.size(), app, when);
}

QList<Clip> Store::clips(const QString &search, std::optional<ClipKind> kind) const
{
    QString sql = "SELECT id, kind, text, app, time, copies, pinned, width, height, bytes, thumbnail FROM clips WHERE 1";
    QVariantList values;
    if (!search.trimmed().isEmpty()) {
        sql += " AND (text LIKE ? ESCAPE '\\' OR (kind = 4 AND 'image' LIKE ? ESCAPE '\\'))";
        values << containing(search.trimmed()) << containing(search.trimmed());
    }
    if (kind) {
        sql += " AND kind = ?";
        values << int(*kind);
    }
    QSqlQuery q(db);
    q.setForwardOnly(true);
    q.prepare(sql + " ORDER BY pinned DESC, time DESC, id DESC LIMIT 1000");
    for (const QVariant &v : values) q.addBindValue(v);
    q.exec();
    QList<Clip> out;
    while (q.next())
        out.append({q.value(0).toLongLong(), ClipKind(q.value(1).toInt()), q.value(2).toString(), q.value(3).toString(),
                    QDateTime::fromSecsSinceEpoch(q.value(4).toLongLong()), q.value(5).toInt(), q.value(6).toBool(),
                    QSize(q.value(7).toInt(), q.value(8).toInt()), q.value(9).toLongLong(), q.value(10).toByteArray()});
    return out;
}

QByteArray Store::image(qint64 id) const
{
    QSqlQuery q(db);
    q.prepare("SELECT image FROM clips WHERE id = ?");
    q.addBindValue(id);
    return q.exec() && q.next() ? q.value(0).toByteArray() : QByteArray();
}

void Store::setPinned(qint64 id, bool pinned) { run(db, "UPDATE clips SET pinned = ? WHERE id = ?", {pinned, id}); }
void Store::removeClip(qint64 id) { run(db, "DELETE FROM clips WHERE id = ?", {id}); }
void Store::clearClips() { run(db, "DELETE FROM clips WHERE pinned = 0"); }

void Store::addCalculation(const QString &question, const QString &result, const QDateTime &when)
{
    const qint64 now = when.toSecsSinceEpoch();
    run(db, "DELETE FROM calculations WHERE time < ?", {now - Keep});
    run(db, "INSERT INTO calculations (question, result, time) VALUES (?, ?, ?) ON CONFLICT DO UPDATE SET time = excluded.time", {question, result, now});
}

QList<Calculation> Store::calculations(const QString &search) const
{
    QSqlQuery q(db);
    q.prepare("SELECT id, question, result, time FROM calculations WHERE question LIKE ? ESCAPE '\\' OR result LIKE ? ESCAPE '\\' ORDER BY time DESC, id DESC LIMIT 500");
    q.addBindValue(containing(search.trimmed()));
    q.addBindValue(containing(search.trimmed()));
    q.exec();
    QList<Calculation> out;
    while (q.next())
        out.append({q.value(0).toLongLong(), q.value(1).toString(), q.value(2).toString(), QDateTime::fromSecsSinceEpoch(q.value(3).toLongLong())});
    return out;
}

void Store::removeCalculation(qint64 id) { run(db, "DELETE FROM calculations WHERE id = ?", {id}); }
