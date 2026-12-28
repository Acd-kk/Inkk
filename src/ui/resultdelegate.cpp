#include "resultdelegate.h"
#include <QPainter>

namespace inkk {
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
    const auto rect=opt.rect.adjusted(0,1,0,-1);
    if (active || opt.state.testFlag(QStyle::State_MouseOver)) {
        p->setPen(Qt::NoPen);
        p->setBrush(active ? colors.tint : colors.hover);
        p->drawRoundedRect(rect,6,6);
    }
    const bool command=index.data(CommandRow).toBool();
    const bool compact=command || index.data(Compact).toBool();
    const auto image=qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
    if (!command && !image.isNull()) image.paint(p,rect.left()+10,rect.center().y()-8,17,17);
    auto title=rect.adjusted(command ? 12 : image.isNull() ? 10 : 35,0,-12,0);
    auto sub=title;
    auto small=opt.font;
    small.setPixelSize(qMax(11,small.pixelSize()-2));
    const auto meta=index.data(Detail).toString();
    const QFontMetrics fm(small);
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
    p->setFont(opt.font);
    p->setPen(active ? colors.accent : colors.ink);
    p->drawText(title,Qt::AlignVCenter | Qt::AlignLeft,
                opt.fontMetrics.elidedText(index.data().toString(),Qt::ElideRight,title.width()));
    p->setFont(small);
    p->setPen(colors.subtle);
    p->drawText(sub,Qt::AlignVCenter | (compact ? Qt::AlignRight : Qt::AlignLeft),
                fm.elidedText(meta,index.data(Context).toBool() ? Qt::ElideRight : Qt::ElideMiddle,sub.width()));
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
