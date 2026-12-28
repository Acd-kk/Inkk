#pragma once

#include <QStringList>

namespace inkk {
struct Change {
    int oldStart, oldCount, newStart, newCount;
    bool operator==(const Change &) const = default;
};

// Zero-based, non-overlapping changed line ranges. Equal lines are implicit.
QList<Change> lineDiff(const QStringList &before, const QStringList &after);
QString applyChanges(const QString &before, const QString &after, const QList<Change> &selected);
} // namespace inkk
