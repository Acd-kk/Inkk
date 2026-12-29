#include "resultdelegate.h"
#include <QPainter>
#include <QTextLayout>

namespace inkk {
namespace {
// Let Qt shape the entire line (including ligatures and bidi text). Mark only
// the occurrence this row will open, not every repeated word in a snippet.
void drawMatch(QPainter &p,QRect box,const QString &text,const QString &term,int mark,
               const Theme &colors,Qt::TextElideMode elide,bool right=false)
{
    if (box.isEmpty() || text.isEmpty()) return;
    const QFontMetrics fm(p.font());
    if (term.isEmpty()) {
        p.drawText(box,Qt::AlignVCenter|(right ? Qt::AlignRight : Qt::AlignLeft),
                   fm.elidedText(text,elide,box.width()));
        return;
    }
    auto shown=fm.elidedText(text,elide,box.width());
    if (mark<0) {
        mark=shown.indexOf(term,0,Qt::CaseInsensitive);
        if (mark<0 && shown.size()<text.size()) mark=text.indexOf(term,0,Qt::CaseInsensitive);
    }
    if (mark>0 && shown.size()<text.size() && mark+term.size()>=shown.size()) {
        // Leave context on both sides of a late hit in narrow views. A short
        // suffix gives the remaining space back to the preceding words.
        const auto tail=text.mid(mark);
        const int remaining=qMax(0,box.width()-fm.horizontalAdvance(tail.left(term.size())));
        const int budget=qMax(remaining*2/5,box.width()-fm.horizontalAdvance(tail));
        const auto prefix=fm.elidedText(text.left(mark),Qt::ElideLeft,budget);
        shown=prefix+fm.elidedText(tail,Qt::ElideRight,box.width()-fm.horizontalAdvance(prefix));
        mark=int(prefix.size());
    }
    if (mark<0 || mark>=shown.size()) {
        p.drawText(box,Qt::AlignVCenter|(right ? Qt::AlignRight : Qt::AlignLeft),shown);
        return;
    }
    QTextLayout layout(shown,p.font());
    QTextCharFormat accent;
    accent.setForeground(colors.title);
    accent.setBackground(colors.mix(colors.paper,QColor("#e9b13e"),colors.dark ? .32 : .34));
    layout.setFormats({{mark,qMin(int(term.size()),int(shown.size())-mark),accent}});
    layout.beginLayout();
    const auto line=layout.createLine();
    layout.endLayout();
    if (line.isValid()) {
        const qreal x=box.left()+(right ? box.width()-line.naturalTextWidth() : 0);
        p.save();
        p.setClipRect(box,Qt::IntersectClip);
        layout.draw(&p,{x,box.top()+(box.height()-line.height())/2.});
        p.restore();
    }
}
}

void ResultDelegate::paint(QPainter *p,const QStyleOptionViewItem &opt,const QModelIndex &index) const
{
    p->save();
    if (index.data(Section).toBool()) {
        const auto icon=qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        auto title=opt.rect.adjusted(9,4,-6,0);
        if (!icon.isNull()) {
            if (opt.state.testAnyFlags(QStyle::State_MouseOver | QStyle::State_HasFocus)) {
                p->setRenderHint(QPainter::Antialiasing);
                p->setPen(Qt::NoPen);
                p->setBrush(colors.hover);
                p->drawRoundedRect(opt.rect.adjusted(0,3,0,-1),5,5);
            }
            icon.paint(p,title.left()-3,title.center().y()-7,15,15);
            title.adjust(17,0,0,0);
        }
        auto font=opt.font;
        font.setPixelSize(qMax(11,font.pixelSize()-1));
        font.setWeight(QFont::DemiBold);
        p->setFont(font);
        p->setPen(colors.subtle);
        p->drawText(title,Qt::AlignVCenter | Qt::AlignLeft,QFontMetrics(font).elidedText(
                        index.data().toString(),Qt::ElideRight,title.width()));
        p->restore();
        return;
    }
    p->setRenderHint(QPainter::Antialiasing);
    const bool active=opt.state.testFlag(QStyle::State_Selected);
    auto rect=opt.rect.adjusted(0,1,0,-1);
    auto small=opt.font;
    small.setPixelSize(qMax(11,small.pixelSize()-2));
    const QFontMetrics fm(small);
    const bool context=index.data(Context).toBool();
    const int line=context ? index.data(LineNumber).toInt() : 0;
    if (line && index.data(GroupStart).toBool()) {
        // The file appears once above its hits. Keep the selection on the line
        // that will actually open, even when it is the first one in a file.
        auto header=rect.adjusted(10,1,-12,0);
        header.setHeight(opt.fontMetrics.height()+8);
        rect.setTop(header.bottom()+2);
        qvariant_cast<QIcon>(index.data(Qt::DecorationRole)).paint(
            p,header.left(),header.center().y()-8,17,17);
        header.adjust(25,0,0,0);
        auto name=opt.font;
        name.setWeight(QFont::DemiBold);
        const QFontMetrics names(name);
        const auto origin=index.data(Origin).toString();
        const auto title=names.elidedText(index.data().toString(),Qt::ElideMiddle,
                                        origin.isEmpty() ? header.width() : header.width()*2/3);
        p->setFont(name);
        p->setPen(colors.title);
        p->drawText(header,Qt::AlignVCenter|Qt::AlignLeft,title);
        header.adjust(names.horizontalAdvance(title)+12,0,0,0);
        p->setFont(small);
        p->setPen(colors.subtle);
        p->drawText(header,Qt::AlignVCenter|Qt::AlignLeft,
                    fm.elidedText(origin,Qt::ElideMiddle,header.width()));
    }
    if (active || opt.state.testFlag(QStyle::State_MouseOver)) {
        p->setPen(Qt::NoPen);
        p->setBrush(active ? colors.tint : colors.hover);
        p->drawRoundedRect(rect,6,6);
    }
    const auto meta=index.data(Detail).toString();
    const auto pattern=index.data(Pattern).toString();
    if (line) {
        const auto number=QString::number(line);
        auto gutter=rect.adjusted(8,0,0,0);
        gutter.setWidth(qMax(fm.horizontalAdvance("0000"),fm.horizontalAdvance(number))+2);
        p->setFont(small);
        p->setPen(active ? colors.accent : colors.subtle);
        p->drawText(gutter,Qt::AlignVCenter|Qt::AlignRight,number);
        rect.setLeft(gutter.right()+14);
        rect.adjust(0,0,-12,0);
        p->setFont(opt.font);
        p->setPen(colors.ink);
        drawMatch(*p,rect,meta,pattern,index.data(Highlight).toInt(),colors,Qt::ElideRight);
        p->restore();
        return;
    }
    const bool command=index.data(CommandRow).toBool();
    const bool compact=command || index.data(Compact).toBool();
    const auto image=qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
    if (!command && !image.isNull()) image.paint(p,rect.left()+10,rect.center().y()-8,17,17);
    auto title=rect.adjusted(command ? 12 : image.isNull() ? 10 : 35,0,-12,0);
    auto sub=title;
    if (compact && !meta.isEmpty()) {
        sub.setLeft(sub.right()-qMin(sub.width()/2,fm.horizontalAdvance(meta)+2));
        title.setRight(sub.left()-14);
    } else if (!meta.isEmpty()) {
        const int top=rect.center().y()-(opt.fontMetrics.height()+fm.height()+2)/2;
        title.setTop(top);
        title.setHeight(opt.fontMetrics.height());
        sub.setTop(title.bottom()+3);
        sub.setHeight(fm.height());
    }
    if (command && !image.isNull()) {
        image.paint(p,title.right()-16,rect.center().y()-8,17,17);
        title.adjust(0,0,-23,0);
    }
    const auto location=index.data(Location).toString();
    if (!location.isEmpty()) {
        p->setFont(small);
        p->setPen(colors.subtle);
        auto where=title;
        where.setLeft(qMax(title.left(),title.right()-fm.horizontalAdvance(location)-2));
        p->drawText(where,Qt::AlignVCenter|Qt::AlignRight,location);
        title.setRight(where.left()-12);
    }
    p->setFont(opt.font);
    p->setPen(active ? colors.accent : colors.ink);
    drawMatch(*p,title,index.data().toString(),context ? QString() : pattern,-1,colors,Qt::ElideRight);
    p->setFont(small);
    p->setPen(colors.subtle);
    drawMatch(*p,sub,meta,pattern,index.data(Highlight).toInt(),
              colors,context ? Qt::ElideRight : Qt::ElideMiddle,compact);
    p->restore();
}


int fuzzyMatch(const QString &title, const QString &pattern)
{
    if (pattern.isEmpty()) return 0;
    const auto exact = title.indexOf(pattern,0,Qt::CaseInsensitive);
    if (exact >= 0) return qMin(90,int(exact));
    int at = 0, score = 110;
    for (const auto ch : pattern) {
        const int found = title.indexOf(ch,at,Qt::CaseInsensitive);
        if (found < 0) return -1;
        score += found - at;
        at = found + 1;
    }
    return score;
}
} // namespace inkk
