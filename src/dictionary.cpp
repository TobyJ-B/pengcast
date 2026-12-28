#include "dictionary.h"

#include <QRegularExpression>
#include <algorithm>

// Start of the first line that sorts at or after `key`, in a file sorted by bytes
static qsizetype lowerBound(QByteArrayView file, QByteArrayView key)
{
    qsizetype lo = 0, hi = file.size();
    while (lo < hi) {
        const qsizetype mid = lo + (hi - lo) / 2;
        const qsizetype before = mid > 0 ? file.first(mid).lastIndexOf('\n') : -1;
        const qsizetype start = before + 1;
        qsizetype end = file.indexOf('\n', start);
        if (end < 0) end = file.size();
        if (file.sliced(start, end - start) < key) lo = std::min(end + 1, file.size());
        else hi = start;
    }
    return lo;
}

static QByteArrayView lineAt(QByteArrayView file, qsizetype start)
{
    if (start < 0 || start >= file.size()) return {};
    const qsizetype end = file.indexOf('\n', start);
    return file.sliced(start, (end < 0 ? file.size() : end) - start);
}

static QByteArray keyOf(const QString &word) { return word.simplified().toLower().replace(u' ', u'_').toUtf8(); }

// The line for exactly this word, or nothing
static QByteArrayView entry(QByteArrayView file, const QByteArray &word)
{
    const QByteArrayView line = lineAt(file, lowerBound(file, word + ' '));
    return line.startsWith(word + ' ') ? line : QByteArrayView();
}

Dictionary::Dictionary(const QString &dir)
{
    const QPair<const char *, const char *> names[] = {{"noun", "noun"}, {"verb", "verb"}, {"adj", "adjective"}, {"adv", "adverb"}};
    for (const auto &[file, name] : names) {
        Part part;
        part.name = name;
        QByteArrayView *views[] = {&part.index, &part.data, &part.exceptions};
        const QString paths[] = {QString("index.") + file, QString("data.") + file, QString(file) + ".exc"};
        for (int i = 0; i < 3; ++i) {
            part.files[i] = std::make_unique<QFile>(dir + '/' + paths[i]);
            if (!part.files[i]->open(QIODevice::ReadOnly)) continue;
            if (const uchar *p = part.files[i]->map(0, part.files[i]->size()))
                *views[i] = QByteArrayView(p, part.files[i]->size());
        }
        if (!part.index.isEmpty() && !part.data.isEmpty()) parts.push_back(std::move(part));
    }
}

QStringList Dictionary::suggest(const QString &text, int limit) const
{
    const QByteArray key = keyOf(text);
    if (key.isEmpty()) return {};
    const auto known = [&](const QByteArray &w) {
        return std::any_of(parts.begin(), parts.end(), [&](const Part &p) { return !entry(p.index, w).isEmpty(); });
    };
    QStringList out;
    const auto add = [&](const QByteArray &w) {
        const QString word = QString::fromUtf8(w).replace(u'_', u' ');
        if (!out.contains(word)) out << word;
    };
    if (known(key)) add(key);

    // Irregular forms are listed; regular ones follow the endings WordNet uses
    for (const Part &p : parts) {
        const QList<QByteArray> forms = entry(p.exceptions, key).toByteArray().split(' ');
        for (qsizetype i = 1; i < forms.size(); ++i)
            if (!entry(p.index, forms[i]).isEmpty()) add(forms[i]);
        static const QHash<QString, QList<QPair<QByteArray, QByteArray>>> endings = {
            {"noun", {{"ies", "y"}, {"ses", "s"}, {"xes", "x"}, {"zes", "z"}, {"ches", "ch"}, {"shes", "sh"}, {"men", "man"}, {"s", ""}}},
            {"verb", {{"ies", "y"}, {"es", "e"}, {"es", ""}, {"s", ""}, {"ed", "e"}, {"ed", ""}, {"ing", "e"}, {"ing", ""}}},
            {"adjective", {{"er", ""}, {"est", ""}, {"er", "e"}, {"est", "e"}}}};
        for (const auto &[from, to] : endings.value(p.name)) {
            if (!key.endsWith(from) || key.size() - from.size() < 2) continue;
            const QByteArray base = key.chopped(from.size()) + to;
            if (!entry(p.index, base).isEmpty()) add(base);
        }
    }

    QList<QByteArray> starting;
    for (const Part &p : parts) {
        qsizetype at = lowerBound(p.index, key);
        for (int i = 0; i < limit; ++i) {
            const QByteArrayView line = lineAt(p.index, at);
            if (!line.startsWith(key)) break;
            starting << line.first(std::max<qsizetype>(0, line.indexOf(' '))).toByteArray();
            at += line.size() + 1;
        }
    }
    std::sort(starting.begin(), starting.end());
    for (const QByteArray &w : starting) {
        if (out.size() >= limit) break;
        add(w);
    }
    return out;
}

QList<Sense> Dictionary::define(const QString &word) const
{
    QList<Sense> out;
    const QByteArray key = keyOf(word);
    for (const Part &p : parts) {
        // word pos senses pointers symbols... senses tagged offset...
        const QList<QByteArray> fields = entry(p.index, key).toByteArray().simplified().split(' ');
        if (fields.size() < 4) continue;
        for (const QByteArray &offset : fields.mid(6 + fields[3].toInt())) {
            const QByteArray line = lineAt(p.data, offset.toLongLong()).toByteArray();
            const qsizetype bar = line.indexOf(" | ");
            const QList<QByteArray> data = line.left(bar).split(' ');
            if (bar < 0 || data.size() < 4 || data[0] != offset) continue;

            Sense sense{p.name, {}, {}, {}};
            const int words = data[3].toInt(nullptr, 16);
            for (int i = 0; i < words && 4 + i * 2 < data.size(); ++i) {
                QString other = QString::fromUtf8(data[4 + i * 2]).replace(u'_', u' ');
                other.remove(QRegularExpression("\\((a|p|ip)\\)$"));
                if (other.compare(QString::fromUtf8(key).replace(u'_', u' '), Qt::CaseInsensitive) != 0) sense.synonyms << other;
            }
            // Definition, then examples in quotes
            QString gloss = QString::fromUtf8(line.mid(bar + 3)).trimmed();
            static const QRegularExpression quoted("\"([^\"]+)\"");
            auto it = quoted.globalMatch(gloss);
            const qsizetype first = gloss.indexOf(QRegularExpression(";\\s*\""));
            if (first >= 0) {
                while (it.hasNext()) {
                    const auto m = it.next();
                    if (m.capturedStart() > first) sense.examples << m.captured(1);
                }
                gloss.truncate(first);
            }
            sense.definition = gloss;
            out << sense;
        }
    }
    return out;
}
