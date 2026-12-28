#pragma once
#include <QHash>
#include <QString>

// How often and how recently each app was launched. A launch adds 1 and the total halves every three days.
class Usage {
public:
    explicit Usage(QString file = {});
    double value(const QString &id, qint64 now) const;
    void record(const QString &id, qint64 now); // also saves

private:
    struct Entry { double score; qint64 last; };
    QHash<QString, Entry> entries;
    QString file;
};
