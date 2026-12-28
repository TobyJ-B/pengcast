#pragma once
#include "apps.h"
#include "usage.h"

// How well a query matches a name; 0 is no match. The tiers are the start of the name (3000),
// the start of a word (2000), anywhere (1000), and letters in order with gaps (up to about 500).
int matchScore(const QString &query, const QString &name);

// Positions in `apps`, best first. With nothing typed: most used first, then by name.
QList<int> search(const QList<App> &apps, const QString &query, const Usage &usage, qint64 now);
