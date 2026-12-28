#include "tableops.h"
#include <algorithm>

namespace inkk {
namespace {
QString escapeValue(QString text)
{
    return text.replace("|","\\|").replace("\n","<br>");
}
void editField(QString &line, CellRange range, const QString &value)
{
    auto [a,b]=range;
    while (a<b && line[a].isSpace()) ++a;
    while (b>a && line[b-1].isSpace()) --b;
    if (a==b && a>range.begin+1) { --a; --b; }
    if (value!=line.mid(a,b-a).replace("\\|","|")) line.replace(a,b-a,escapeValue(value));
}
} // namespace

QString changeCell(const Manuscript &doc, const Block &table, QPoint cell,const QString &value,bool appendRow)
{
    if (table.kind!=Kind::Table) return doc.raw(table);
    auto lines = doc.lines.mid(table.first,table.count());
    const int row=cell.y()+(cell.y()>0),col=cell.x();
    if (row<0 || row>=lines.size() || col<0) return doc.raw(table);
    auto &line=lines[row];
    const auto positions = tableCellRanges(line);
    if (col>=positions.size()) {
        auto values=splitRow(line);
        values.resize(col+1);
        values[col]=value;
        for (auto &v : values) v=escapeValue(v);
        line="| "+values.join(" | ")+" |";
    } else {
        editField(line,positions[col],value);
    }
    if (appendRow) {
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
            line = line.left(positions.front().begin)+cells.join('|')+line.mid(positions.back().end);
        }
    }
    return lines.join('\n');
}
QString pasteCells(const Manuscript &doc,const Block &table,QPoint origin,const QList<QStringList> &values)
{
    if (table.kind!=Kind::Table || values.isEmpty() || origin.x()<0 || origin.y()<0)
        return doc.raw(table);
    auto lines=doc.lines.mid(table.first,table.count());
    const int oldWidth = tableCellRanges(lines[1]).size();
    int width=oldWidth;
    for (const auto &row : values) width=qMax(width,origin.x()+int(row.size()));
    const int height=qMax(int(lines.size())-1,origin.y()+int(values.size()));
    if (width>128 || height>5000 || width*height>100000) return doc.raw(table);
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
            line.insert(end,QString(i==1 ? "| --- " : "|  ").repeated(width-positions.size())+(closed ? "" : "|"));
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
