#include "sourcegutter.h"
#include "markdowneditor.h"
#include "paperlayout.h"

#include <QCoreApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QWheelEvent>

namespace inkk {
namespace {

QFont numberFont(const WritingStyle &style)
{
    return style.mono(qMax(11,style.size-3));
}

} // namespace

SourceGutter::SourceGutter(MarkdownEditor *parent) : QWidget(parent),editor(parent)
{
    setObjectName("sourceGutter");
    setCursor(Qt::ArrowCursor);
    setFocusPolicy(Qt::NoFocus);
    hide();
    connect(editor->verticalScrollBar(),&QScrollBar::valueChanged,this,[this]{update();});
    connect(editor,&QTextEdit::cursorPositionChanged,this,[this]{update();});
    connect(editor,&QTextEdit::selectionChanged,this,[this]{update();});
    connect(editor,&QTextEdit::textChanged,this,[this]{update();});
}

int SourceGutter::preferredWidth() const
{
    const QFontMetricsF metrics(numberFont(editor->writingStyle()),this);
    const int digits=qMax(3,int(QString::number(editor->document()->blockCount()).size()));
    qreal widest=0;
    for (const auto digit:QStringLiteral("0123456789"))
        widest=qMax(widest,metrics.horizontalAdvance(digit));
    return qCeil(widest*digits)+24;
}

void SourceGutter::paintEvent(QPaintEvent *)
{
    const auto *doc=editor->document();
    const auto *paper=qobject_cast<PaperLayout *>(doc->documentLayout());
    if (!paper || paper->isVisual()) return;
    const auto &style=editor->writingStyle();
    const auto &t=style.colors;
    QPainter p(this);
    p.fillRect(rect(),t.paper);
    p.fillRect(width()-1,0,1,height(),t.mix(t.paper,t.ink,t.dark ? .11 : .09));
    p.setFont(numberFont(style));
    const auto selection=editor->textCursor();
    const int firstActive=doc->findBlock(selection.selectionStart()).blockNumber();
    // A selection through the newline ends at the next line's first character.
    const int lastActive=doc->findBlock(qMax(selection.selectionStart(),selection.selectionEnd()-1)).blockNumber();
    const int offset=editor->verticalScrollBar()->value();
    const auto muted=t.mix(t.paper,t.ink,t.dark ? .56 : .64);
    p.setRenderHint(QPainter::Antialiasing);
    for (auto block=doc->findBlockByNumber(paper->lineAt(offset));block.isValid();block=block.next()) {
        const int row=block.blockNumber();
        const auto bounds=paper->rectFor(row).translated(0,-offset);
        if (bounds.top()>=height()) break;
        const auto *layout=block.layout();
        if (!layout->lineCount()) continue;
        const bool active=row>=firstActive && row<=lastActive;
        if (active) {
            p.fillRect(QRectF(width()-2,bounds.top()+2,2,bounds.height()-4),t.accent);
        }
        const auto first=layout->lineAt(0);
        const qreal center=bounds.y()+first.y()+first.height()/2.;
        p.setPen(active ? t.accent : muted);
        p.drawText(QRectF(0,center-first.height()/2.,width()-12,first.height()),
                   Qt::AlignVCenter|Qt::AlignRight,QString::number(row+1));

        // Continuations are not additional lines in the Markdown file.
        if (layout->lineCount()<2) continue;
        p.setPen(QPen(t.mix(t.paper,active ? t.accent : t.ink,.44),
                      1.25,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        const qreal x=width()-13.5;
        const int start=qMax(1,PaperLayout::wrappedLineAt(*layout,-bounds.y()-6));
        for (int j=start;j<layout->lineCount();++j) {
            const auto run=layout->lineAt(j);
            const qreal y=bounds.y()+run.y()+run.height()/2.+1;
            if (y<0) continue;
            if (y>height()+6) break;
            p.drawPolyline(QPolygonF{{x-8,y-5},{x-8,y},{x,y}});
            p.drawPolyline(QPolygonF{{x-2.5,y-2.5},{x,y},{x-2.5,y+2.5}});
        }
    }
}

int SourceGutter::rowAt(int y) const
{
    auto *paper=static_cast<PaperLayout *>(editor->document()->documentLayout());
    return paper->lineAt(y+editor->verticalScrollBar()->value());
}

void SourceGutter::selectThrough(int y)
{
    auto *doc=editor->document();
    const int row=rowAt(y);
    const int first=qMin(anchor,row), last=qMax(anchor,row);
    const int from=doc->findBlockByNumber(first).position();
    const auto next=doc->findBlockByNumber(last+1);
    const int to=next.isValid() ? next.position() : doc->characterCount()-1;
    QTextCursor selection(doc);
    selection.setPosition(row>=anchor ? from : to);
    selection.setPosition(row>=anchor ? to : from,QTextCursor::KeepAnchor);
    const int xScroll=editor->horizontalScrollBar()->value();
    const int yScroll=editor->verticalScrollBar()->value();
    editor->setTextCursor(selection);
    editor->horizontalScrollBar()->setValue(xScroll);
    if (y>=0 && y<height()) editor->verticalScrollBar()->setValue(yScroll);
}

void SourceGutter::mousePressEvent(QMouseEvent *event)
{
    if (event->button()!=Qt::LeftButton) return QWidget::mousePressEvent(event);
    editor->setFocus(Qt::MouseFocusReason);
    if (event->modifiers().testFlag(Qt::ShiftModifier)) {
        const auto cursor=editor->textCursor();
        // A reverse selection anchors *after* the original line's newline.
        const int origin=cursor.anchor()-(cursor.anchor()>cursor.position() ? 1 : 0);
        anchor=editor->document()->findBlock(origin).blockNumber();
    } else anchor=rowAt(event->pos().y());
    selectThrough(event->pos().y());
}

void SourceGutter::mouseMoveEvent(QMouseEvent *event)
{
    if (anchor<0 || !event->buttons().testFlag(Qt::LeftButton)) return;
    selectThrough(event->pos().y());
}

void SourceGutter::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button()==Qt::LeftButton) anchor=-1;
}

void SourceGutter::wheelEvent(QWheelEvent *event)
{
    QCoreApplication::sendEvent(editor->viewport(),event);
}

} // namespace inkk
