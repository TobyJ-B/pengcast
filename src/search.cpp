#include "search.h"

#include <algorithm>

// Lower case without accents, so "cafe" finds "Café"
static QString fold(const QString &s)
{
    QString out;
    for (const QChar c : s.normalized(QString::NormalizationForm_KD))
        if (!c.isMark()) out += c.toLower();
    return out;
}

static bool separator(QChar c) { return QStringView(u" -_.:/").contains(c); }

static int scoreFolded(QStringView query, QStringView name)
{
    const qsizetype n = query.size(), m = name.size();
    if (n == 0 || n > m) return 0;

    int best = 0;
    for (qsizetype i = name.indexOf(query); i >= 0; i = name.indexOf(query, i + 1)) {
        if (i == 0) return 3000;
        best = std::max(best, separator(name[i - 1]) ? 2000 : 1000);
    }
    if (best) return best;

    // Letters in order: word starts help, skipped letters cost
    int score = 500;
    qsizetype next = 0, last = -1;
    for (qsizetype i = 0; i < m && next < n; ++i) {
        if (name[i] != query[next]) continue;
        if (last >= 0) score -= 3 * int(i - last - 1);
        if (i == 0 || separator(name[i - 1])) score += 10;
        last = i;
        ++next;
    }
    return next == n ? std::max(score, 1) : 0;
}

int matchScore(const QString &query, const QString &name)
{
    return scoreFolded(fold(query.trimmed()), fold(name));
}

QList<int> search(const QList<App> &apps, const QString &query, const Usage &usage, qint64 now)
{
    struct Hit { int index; double score; qsizetype length; };
    const QString q = fold(query.simplified());
    QList<Hit> hits;
    for (int i = 0; i < apps.size(); ++i) {
        const double used = usage.value(apps[i].id, now);
        if (q.isEmpty()) {
            hits.append({i, used, 0});
            continue;
        }
        int score = scoreFolded(q, fold(apps[i].name));
        // "browser" finds Firefox, below anything matched by name
        if (!score && scoreFolded(q, fold(apps[i].keywords)) >= 2000) score = 1;
        // The boost stays under 1000, so usage never beats a better kind of match
        if (score) hits.append({i, score + (score > 1 ? 900 * used / (used + 2) : used / (used + 2)), apps[i].name.size()});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) {
        return a.score != b.score ? a.score > b.score : a.length < b.length;
    });
    QList<int> out;
    for (const Hit &h : hits) out << h.index;
    return out;
}
