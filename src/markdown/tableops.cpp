#include "tableops.h"
#include <algorithm>

namespace inkk {
namespace {
constexpr int maxPasteCells=100000;

QSize pasteSize(QPoint origin,QSize existing,const QList<QStringList> &values)
{
    if (origin.x()<0 || origin.y()<0 || origin.x()>=TableData::maxColumns ||
        values.isEmpty() || values.size()>TableData::maxRows-origin.y()) return {};
    int width=existing.width();
    for (const auto &row:values) {
        if (row.size()>TableData::maxColumns-origin.x()) return {};
        width=qMax(width,origin.x()+int(row.size()));
    }
    const int height=qMax(existing.height(),origin.y()+int(values.size()));
    if (width>TableData::maxColumns || height>TableData::maxRows || width*height>maxPasteCells) return {};
    return {width,height};
}

void editField(QString &line, CellRange range, const QString &value)
{
    auto [a,b]=range;
    while (a<b && line[a].isSpace()) ++a;
    while (b>a && line[b-1].isSpace()) --b;
    if (a==b && a>range.begin+1) { --a; --b; }
    if (value==decodeTableCell(line.mid(a,b-a))) return;
    auto replacement=encodeTableCell(value);
    // In a compact row like |a|b| a trailing slash must not escape the divider.
    if (replacement.endsWith('\\') && b<line.size() && line[b]=='|') replacement+=' ';
    line.replace(a,b-a,replacement);
}
} // namespace

QString changeCell(const Manuscript &doc, const Block &table, QPoint cell,const QString &value,bool appendRow)
{
    if (table.kind!=Kind::Table) return doc.raw(table);
    auto lines = doc.lines.mid(table.first,table.count());
    const int row=cell.y()+(cell.y()>0),col=cell.x();
    if (row<0 || row>=lines.size() || col<0 || col>=TableData::maxColumns) return doc.raw(table);
    auto &line=lines[row];
    const auto positions = tableCellRanges(line);
    if (col>=positions.size()) {
        auto values=splitRow(line);
        values.resize(col+1);
        values[col]=value;
        for (auto &v : values) v=encodeTableCell(v);
        line="| "+values.join(" | ")+" |";
    } else {
        editField(line,positions[col],value);
    }
    if (appendRow && lines.size()<=TableData::maxRows) {
        const int count = splitRow(lines[1]).size();
        lines.append("|"+QString("  |").repeated(count));
    }
    return lines.join('\n');
}

QString reorderTable(const Manuscript &doc,const Block &table,bool columns,int from,int to)
{
    auto lines=doc.lines.mid(table.first,table.count());
    if (table.kind!=Kind::Table || from==to || from<0 || to<0) return doc.raw(table);
    if (!columns) {
        auto delimiter=lines.takeAt(1);
        if (from>=lines.size() || to>=lines.size()) return doc.raw(table);
        lines.move(from,to);
        lines.insert(1,delimiter);
    } else {
        const int count = tableCellRanges(lines[1]).size();
        if (from>=count || to>=count) return doc.raw(table);
        for (auto &line : lines) {
            const auto positions=tableCellRanges(line);
            if (positions.isEmpty()) continue;
            QStringList cells;
            for (auto [a,b] : positions) cells.append(line.mid(a,b-a));
            while (cells.size()<count) cells.append("  ");
            cells.move(from,to);
            // A last cell without a closing pipe may end in a literal '\'.
            // Keep it from consuming the separator once moved to the left.
            for (int i=0;i+1<cells.size();++i)
                if (cells[i].endsWith('\\')) cells[i]+=' ';
            line = line.left(positions.front().begin)+cells.join('|')+line.mid(positions.back().end);
        }
    }
    return lines.join('\n');
}
QList<QStringList> tablePasteRows(QString text,QPoint origin,QSize existing)
{
    if (text.isEmpty() || text.size()>4000000) return {};
    text.replace("\r\n","\n").replace('\r','\n');
    if (text.endsWith('\n')) text.chop(1);
    if (text.count('\n')>=TableData::maxRows || text.count('\t')>=maxPasteCells) return {};
    QList<QStringList> values;
    for (const auto &line:text.split('\n')) {
        if (line.count('\t')>=TableData::maxColumns) return {};
        values.append(line.split('\t'));
    }
    if (!pasteSize(origin,existing,values).isValid()) return {};
    return values;
}

QString pasteCells(const Manuscript &doc,const Block &table,QPoint origin,const QList<QStringList> &values)
{
    if (table.kind!=Kind::Table) return doc.raw(table);
    const int oldWidth=tableCellRanges(doc.lines[table.first+1]).size();
    const auto size=pasteSize(origin,{oldWidth,table.count()-1},values);
    if (!size.isValid()) return doc.raw(table);
    const int width=size.width(),height=size.height();
    auto lines=doc.lines.mid(table.first,table.count());
    while (lines.size()<height+1) lines.append("|"+QString("  |").repeated(width));
    for (int i=0;i<lines.size();++i) {
        const int sourceRow=i-(i>0)-origin.y();
        const bool overwrite=i!=1 && sourceRow>=0 && sourceRow<values.size();
        if (!overwrite && width==oldWidth) continue;
        auto &line=lines[i];
        auto positions=tableCellRanges(line);
        if (positions.size()<width) {
            const auto end=positions.last().end;
            const bool closed=end<line.size() && line[end]=='|';
            const auto pad=!closed && end>0 && line[end-1]=='\\' ? " " : "";
            line.insert(end,pad+QString(i==1 ? "| --- " : "|  ").repeated(width-positions.size())+(closed ? "" : "|"));
            positions=tableCellRanges(line);
        }
        if (!overwrite) continue;
        const auto &row=values[sourceRow];
        for (int j=row.size()-1;j>=0;--j)
            if (origin.x()+j<positions.size())
                editField(line,positions[origin.x()+j],row[j]);
    }
    return lines.join('\n');
}
} // namespace inkk
