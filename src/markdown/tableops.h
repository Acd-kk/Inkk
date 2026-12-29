#pragma once
#include "markup.h"
#include <QPoint>
#include <QSize>

namespace inkk {
// Row numbers exclude the Markdown alignment delimiter. Width and height
// overrides are presentation state and never introduce private file syntax.
QString changeCell(const Manuscript &doc, const Block &table, QPoint cell,
                   const QString &value, bool appendRow);
QString reorderTable(const Manuscript &doc, const Block &table, bool columns, int from, int to);
// Reject an oversized clipboard range in full before changing any cells.
QList<QStringList> tablePasteRows(QString text, QPoint origin, QSize existing);
QString pasteCells(const Manuscript &doc, const Block &table, QPoint origin, const QList<QStringList> &values);
void copyTableSelection(const TableData &table, bool markdown);
} // namespace inkk
