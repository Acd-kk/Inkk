#include "markdowneditor.h"
#include "paperlayout.h"
#include "markdown/tableops.h"

#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <QToolTip>
#include <utility>

namespace inkk {
namespace {
QRect selectionRect(QPoint a,QPoint b)
{
    return QRect({qMin(a.x(),b.x()),qMin(a.y(),b.y())},
                 QPoint(qMax(a.x(),b.x()),qMax(a.y(),b.y())));
}
}

MarkdownEditor::GridDrag MarkdownEditor::tableTarget(int line,QPointF pos,QPoint &cell) const
{
    if (!visual || isReadOnly() || line<0 || line>=manuscript().lines.size()) return GridDrag::None;
    const auto &b=manuscript().at(line);
    if (b.kind!=Kind::Table || paper->rawBlock()==b.first) return GridDrag::None;
    const auto grid=paper->cardRect(b);
    if (grid.isEmpty() || !grid.adjusted(-12,-12,0,2).contains(pos)) return GridDrag::None;
    cell=paper->cellAt(b,pos);
    if (pos.y()<grid.top()) return pos.x()>=grid.left() ? GridDrag::MoveColumn : GridDrag::None;
    if (pos.x()<grid.left()) return GridDrag::MoveRow;
    const auto rect=paper->cellRect(b,cell.y(),cell.x());
    if (cell.x()>0 && pos.x()-rect.left()<3) { --cell.rx(); return GridDrag::Width; }
    if (rect.right()<grid.right()-1 && rect.right()-pos.x()<3) return GridDrag::Width;
    if (cell.y()>0 && pos.y()-rect.top()<3) { --cell.ry(); return GridDrag::Height; }
    if (rect.bottom()-pos.y()<3) return GridDrag::Height;
    return GridDrag::Select;
}

bool MarkdownEditor::startTableDrag(QMouseEvent *event)
{
    if (event->button()!=Qt::LeftButton) return false;
    const bool extend=gridSelected && event->modifiers().testFlag(Qt::ShiftModifier);
    if (gridSelected) viewport()->update();
    gridSelected=false;
    const auto pos=toDocument(event->position());
    const int line=paper->lineAt(pos.y());
    QPoint cell;
    const auto mode=tableTarget(line,pos,cell);
    if (mode==GridDrag::None) return false;
    setFocus(Qt::MouseFocusReason);
    auto c=textCursor();
    if (c.hasSelection()) { c.clearSelection(); setTextCursor(c); }
    const int first=manuscript().at(line).first;
    if (!extend || first!=gridLine || mode!=GridDrag::Select) gridStart=cell;
    gridEnd=cell;
    hovered=gridLine=first;
    gridDrag=mode;
    gridCursor=pressed=event->pos();
    if (mode==GridDrag::MoveColumn || mode==GridDrag::MoveRow)
        viewport()->setCursor(Qt::ClosedHandCursor);
    viewport()->update();
    return true;
}

bool MarkdownEditor::moveTableDrag(QMouseEvent *event)
{
    if (!visual || dragFrom>=0) return false;
    const auto pos=toDocument(event->position());
    if (gridDrag!=GridDrag::None) {
        if (gridLine>=0 && gridLine<manuscript().lines.size()) {
            gridCursor=event->pos();
            gridEnd=paper->cellAt(manuscript().at(gridLine),pos);
            auto *bar=verticalScrollBar();
            if (gridCursor.y()<12) bar->setValue(bar->value()-12);
            else if (gridCursor.y()>viewport()->height()-12) bar->setValue(bar->value()+12);
            viewport()->update();
        }
        return true;
    }
    if (event->buttons()) return false;
    QPoint cell;
    const int line=paper->lineAt(pos.y());
    const auto mode=tableTarget(line,pos,cell);
    if (mode==GridDrag::None) return false;
    hovered=line;
    gridCursor=event->pos();
    viewport()->setCursor(mode==GridDrag::Width ? Qt::SizeHorCursor :
                          mode==GridDrag::Height ? Qt::SizeVerCursor :
                          mode==GridDrag::Select ? Qt::IBeamCursor : Qt::OpenHandCursor);
    viewport()->update();
    return true;
}

bool MarkdownEditor::finishTableDrag(QMouseEvent *event)
{
    if (gridDrag==GridDrag::None || event->button()!=Qt::LeftButton) return false;
    const auto mode=std::exchange(gridDrag,GridDrag::None);
    viewport()->update();
    const auto &book=manuscript();
    if (gridLine<0 || gridLine>=book.lines.size()) return true;
    const auto b=book.at(gridLine);
    if (b.kind!=Kind::Table) return true;
    gridEnd=paper->cellAt(b,toDocument(event->position()));
    const auto delta=event->pos()-pressed;
    if (mode==GridDrag::Select) {
        if (gridEnd==gridStart && delta.manhattanLength()<QApplication::startDragDistance())
            editTable(gridLine,gridEnd);
        else gridSelected=true;
    } else if (mode==GridDrag::Width) {
        paper->resizeColumn(b,gridStart.x(),delta.x());
    } else if (mode==GridDrag::Height) {
        paper->resizeRow(b,gridStart.y(),delta.y());
    } else {
        viewport()->setCursor(Qt::OpenHandCursor);
        const bool columns=mode==GridDrag::MoveColumn;
        const int from=columns ? gridStart.x() : gridStart.y();
        const int to=columns ? gridEnd.x() : gridEnd.y();
        if (from!=to) {
            const auto text=reorderTable(book,b,columns,from,to);
            replaceRange(book.start(b),book.end(b),text,book.start(b));
        } else {
            const auto last=paper->cellAt(b,paper->cardRect(b).bottomRight());
            gridStart=columns ? QPoint(from,0) : QPoint(0,from);
            gridEnd=columns ? QPoint(from,last.y()) : QPoint(last.x(),from);
            gridSelected=true;
        }
    }
    return true;
}

void MarkdownEditor::paintTableTools(QPainter &p)
{
    const auto &book=manuscript();
    const bool active=gridSelected || gridDrag!=GridDrag::None;
    const int line=active ? gridLine : hovered;
    if (line<0 || line>=book.lines.size()) return;
    const auto &b=book.at(line);
    if (b.kind!=Kind::Table || paper->rawBlock()==b.first) return;
    const auto grid=paper->cardRect(b);
    if (grid.isEmpty()) return;
    p.save();
    p.translate(0,-verticalScrollBar()->value());
    p.setRenderHint(QPainter::Antialiasing);
    const auto accent=style.colors.accent;
    const auto cell=[this,&b](QPoint pt) { return paper->cellRect(b,pt.y(),pt.x()); };
    const auto pos=toDocument(gridCursor);
    const auto hoverCell=cell(paper->cellAt(b,pos));
    if ((hovered>=0 && gripPointer.x()<0) || gridDrag!=GridDrag::None) {
        p.setPen(Qt::NoPen);
        p.setBrush(pos.x()<grid.left() ? accent : style.colors.muted);
        p.drawRoundedRect(QRectF(grid.left()-8,hoverCell.center().y()-9,4,18),2,2);
        p.setBrush(pos.y()<grid.top() ? accent : style.colors.muted);
        p.drawRoundedRect(QRectF(hoverCell.center().x()-10,grid.top()-8,20,4),2,2);
    }
    if (active) {
        const auto a=cell(gridStart),z=cell(gridEnd);
        p.setPen(QPen(accent,2));
        if (gridDrag==GridDrag::Height || gridDrag==GridDrag::MoveRow) {
            const auto y=gridDrag==GridDrag::Height ? a.bottom()+gridCursor.y()-pressed.y()
                         : gridEnd.y()<gridStart.y() ? z.top() : z.bottom();
            p.drawLine(QPointF(grid.left(),y),QPointF(grid.right(),y));
        } else if (gridDrag==GridDrag::Width || gridDrag==GridDrag::MoveColumn) {
            const auto x=gridDrag==GridDrag::Width ? a.right()+gridCursor.x()-pressed.x()
                         : gridEnd.x()<gridStart.x() ? z.left() : z.right();
            p.drawLine(QPointF(x,grid.top()),QPointF(x,grid.bottom()));
        } else if (gridSelected || gridStart!=gridEnd) {
            auto tint=accent;
            tint.setAlpha(28);
            p.setBrush(tint);
            p.drawRoundedRect(a.united(z).adjusted(1,1,-1,-1),3,3);
        }
    }
    p.restore();
}

bool MarkdownEditor::gridKey(QKeyEvent *event)
{
    if (!gridSelected) return false;
    if (event->matches(QKeySequence::Copy)) copyGrid();
    else if (event->matches(QKeySequence::Cut)) { copyGrid(); pasteGrid({},true); }
    else if (event->matches(QKeySequence::Paste)) pasteGrid(QApplication::clipboard()->text());
    else if (event->key()==Qt::Key_Delete || event->key()==Qt::Key_Backspace) pasteGrid({},true);
    else if (event->key()==Qt::Key_Return || event->key()==Qt::Key_Enter) {
        gridSelected=false;
        if (event->modifiers().testFlag(Qt::ControlModifier)) leaveBlock(gridLine);
        else editTable(gridLine,gridEnd);
    } else if (event->key()==Qt::Key_Shift || event->key()==Qt::Key_Control || event->key()==Qt::Key_Meta)
        return false;
    else {
        gridSelected=false;
        viewport()->update();
        return event->key()==Qt::Key_Escape;
    }
    return true;
}

void MarkdownEditor::copyGrid(bool markdown)
{
    const auto &book=manuscript();
    if (!gridSelected || gridLine<0 || gridLine>=book.lines.size()) return;
    const auto t=book.table(book.at(gridLine));
    const auto area=selectionRect(gridStart,gridEnd);
    TableData selection;
    selection.alignment=t.alignment.mid(area.left(),area.width());
    for (int r=area.top();r<=area.bottom() && r<t.rows.size();++r)
        selection.rows.append(t.rows[r].mid(area.left(),area.width()));
    copyTableSelection(selection,markdown);
}

void MarkdownEditor::pasteGrid(QString text,bool clear)
{
    const auto &book=manuscript();
    if (!gridSelected || gridLine<0 || gridLine>=book.lines.size() || (!clear && text.isEmpty())) return;
    const auto b=book.at(gridLine);
    const auto area=selectionRect(gridStart,gridEnd);
    QList<QStringList> cells;
    if (clear) cells=QList<QStringList>(area.height(),QStringList(area.width(),QString()));
    else {
        text.replace("\r\n","\n").replace('\r','\n');
        if (text.endsWith('\n')) text.chop(1);
        if (text.size()>4000000 || text.count('\n')>=5000 || text.count('\t')>=100000) {
            QToolTip::showText(QCursor::pos(),tr("粘贴内容过大"),this);
            return;
        }
        for (const auto &row : text.split('\n')) cells.append(row.split('\t'));
    }
    const auto value=pasteCells(book,b,area.topLeft(),cells);
    if (value!=book.raw(b)) replaceRange(book.start(b),book.end(b),value,book.start(b));
}
} // namespace inkk
