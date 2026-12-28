#pragma once
#include "markup.h"
#include <QPoint>

namespace inkk {
// Row numbers exclude the Markdown alignment delimiter. Width and height
// overrides are presentation state and never introduce private file syntax.
QString changeCell(const Manuscript &doc, const Block &table, QPoint cell,
                   const QString &value, bool appendRow);
QString reorderTable(const Manuscript &doc, const Block &table, bool columns, int from, int to);
QString pasteCells(const Manuscript &doc, const Block &table, QPoint origin, const QList<QStringList> &values);
void copyTableSelection(const TableData &table, bool markdown);
} // namespace inkk
