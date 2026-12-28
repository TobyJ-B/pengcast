#include "usage.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

Usage::Usage(QString path) : file(std::move(path))
{
    QFile f(file);
    if (file.isEmpty() || !f.open(QIODevice::ReadOnly)) return;
    const QJsonObject saved = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = saved.begin(); it != saved.end(); ++it)
        entries[it.key()] = {it->toArray().at(0).toDouble(), qint64(it->toArray().at(1).toDouble())};
}

double Usage::value(const QString &id, qint64 now) const
{
    const auto it = entries.find(id);
    if (it == entries.end()) return 0;
    const double value = it->score * std::pow(0.5, double(std::max<qint64>(0, now - it->last)) / (3 * 24 * 3600));
    return value < 0.05 ? 0 : value; // one launch fades out after about 13 days
}

void Usage::record(const QString &id, qint64 now)
{
    entries[id] = {value(id, now) + 1, now};
    if (file.isEmpty()) return;
    QJsonObject out;
    for (auto it = entries.begin(); it != entries.end(); ++it)
        if (value(it.key(), now) > 0) out[it.key()] = QJsonArray{it->score, double(it->last)};
    QDir().mkpath(QFileInfo(file).path());
    QSaveFile f(file);
    if (f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(out).toJson()) >= 0) f.commit();
}
