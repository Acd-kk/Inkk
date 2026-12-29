#include "linediff.h"

#include <QHash>
#include <algorithm>

namespace inkk {
namespace {
// Patience anchors keep large edits cheap and align unchanged paragraphs.
// Small, repetitive gaps use an exact LCS with an explicit memory bound.
template<typename Lines>
class Differ
{
    using Line=typename Lines::value_type;
    const Lines &a, &b;
    QList<Change> changes;

    void append(int x, int m, int y, int n)
    {
        if (m || n)
            changes.append({x, m, y, n});
    }

    void small(int x, int m, int y, int n)
    {
        QList<int> lengths((m + 1) * (n + 1), 0);
        auto at = [&](int i, int j) -> int & { return lengths[i * (n + 1) + j]; };
        for (int i = m - 1; i >= 0; --i)
            for (int j = n - 1; j >= 0; --j)
                at(i, j) = a[x + i] == b[y + j] ? at(i + 1, j + 1) + 1
                                                  : qMax(at(i, j + 1), at(i + 1, j));

        int startI = 0, startJ = 0;
        for (int i = 0, j = 0; i < m && j < n;) {
            if (a[x + i] == b[y + j]) {
                append(x + startI, i - startI, y + startJ, j - startJ);
                startI = ++i;
                startJ = ++j;
            } else if (at(i + 1, j) >= at(i, j + 1)) {
                ++i;
            } else {
                ++j;
            }
        }
        append(x + startI, m - startI, y + startJ, n - startJ);
    }

    static QHash<Line, int> uniqueIndices(const Lines &lines, int first, int count)
    {
        QHash<Line, int> map;
        for (int i = first; i < first + count; ++i)
            map.insert(lines[i], map.contains(lines[i]) ? -1 : i);
        return map;
    }

    void range(int x, int m, int y, int n, int depth = 0)
    {
        while (m && n && a[x] == b[y]) { ++x; ++y; --m; --n; }
        while (m && n && a[x + m - 1] == b[y + n - 1]) { --m; --n; }
        if (!m || !n || depth >= 16)
            return append(x, m, y, n);
        if (qint64(m) * n <= 300000)
            return small(x, m, y, n);

        const auto old = uniqueIndices(a, x, m);
        const auto now = uniqueIndices(b, y, n);
        struct Pair { int first, second, prev; };
        QList<Pair> candidates;
        QList<int> tails;
        for (int i = x; i < x + m; ++i) {
            const auto &line = a[i];
            const int j = now.value(line, -1);
            if (j < 0 || old.value(line) != i)
                continue;
            const auto it = std::lower_bound(tails.cbegin(), tails.cend(), j,
                [&](int idx, int value) { return candidates[idx].second < value; });
            const int rank = int(it - tails.cbegin());
            const int next = int(candidates.size());
            candidates.append({i, j, rank ? tails[rank - 1] : -1});
            if (rank == tails.size())
                tails.append(next);
            else
                tails[rank] = next;
        }
        if (tails.isEmpty())
            return append(x, m, y, n);
        QList<Pair> anchors;
        for (int k = tails.last(); k >= 0; k = candidates[k].prev)
            anchors.append(candidates[k]);
        int i = x, j = y;
        for (auto it = anchors.crbegin(); it != anchors.crend(); ++it) {
            range(i, it->first - i, j, it->second - j, depth + 1);
            i = it->first + 1;
            j = it->second + 1;
        }
        range(i, x + m - i, j, y + n - j, depth + 1);
    }

public:
    Differ(const Lines &before, const Lines &after) : a(before), b(after) {}
    QList<Change> run()
    {
        range(0, int(a.size()), 0, int(b.size()));
        return changes;
    }
};
} // namespace

QList<Change> lineDiff(const QStringList &before, const QStringList &after)
{
    return Differ(before, after).run();
}

QList<Change> lineDiff(const QList<QStringView> &before, const QList<QStringView> &after)
{
    return Differ(before, after).run();
}

QString applyChanges(const QString &before, const QString &after, const QList<Change> &selected)
{
    const auto original = before.split('\n');
    const auto revised = after.split('\n');
    QStringList result;
    int start = 0;
    for (const auto &h : selected) {
        result += original.mid(start, h.oldStart - start);
        result += revised.mid(h.newStart, h.newCount);
        start = h.oldStart + h.oldCount;
    }
    result += original.mid(start);
    return result.join('\n');
}
} // namespace inkk
