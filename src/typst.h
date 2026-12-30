#pragma once
#include <QString>

// Whether text uses notation only Typst has, such as "sum_(k=1)^10 k" or "frac(1, 2)"
bool looksLikeTypst(const QString &text);

// Rewrites Typst maths for the calculator engine; "" when it is unfinished or not a sum it can do.
QString fromTypst(const QString &text);
