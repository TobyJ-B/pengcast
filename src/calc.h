#pragma once
#include <QDateTime>
#include <QString>
#include <optional>

struct Answer {
    QString question, result;
    QString from, to; // small captions, e.g. "US Dollar" and "Euro"
};

// Rewrites everyday maths ("15% off 80", "10ft in m") for the engine; "" when it isn't maths.
QString toExpression(const QString &text);

// "time in tokyo", "5pm ldn in sf", "days until 25 december"
std::optional<Answer> clockAnswer(const QString &text, const QDateTime &now);

// Works out toExpression's output. Loads the engine on first use, so call it from one background thread.
std::optional<Answer> calculate(const QString &text);

// After a currency answer: true when newer exchange rates were downloaded and it is worth asking again.
bool refreshRates();
