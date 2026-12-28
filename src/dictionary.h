#pragma once
#include <QByteArray>
#include <QFile>
#include <QList>
#include <QString>
#include <QStringList>
#include <memory>

struct Sense {
    QString part; // noun, verb, adjective or adverb
    QString definition;
    QStringList examples, synonyms;
};

// An offline English dictionary in the WordNet file format. The files are mapped, not read, so it opens at once.
class Dictionary {
public:
    explicit Dictionary(const QString &dir);
    bool available() const { return !parts.empty(); }
    // The word itself and its base forms ("ran" gives "run"), then words that start with it.
    QStringList suggest(const QString &text, int limit = 60) const;
    QList<Sense> define(const QString &word) const;

private:
    struct Part {
        QString name;
        std::unique_ptr<QFile> files[3];
        QByteArrayView index, data, exceptions;
    };
    std::vector<Part> parts;
};
