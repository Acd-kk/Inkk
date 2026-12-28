#include "workspacetree.h"

#include <QHoverEvent>
#include <QMouseEvent>
#include <QPainter>
#include <utility>

namespace inkk {

WorkspaceTree::WorkspaceTree(const Theme &theme) : colors(theme)
{
    setObjectName("documents");
    setHeaderHidden(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setIconSize({16,16});
    setIndentation(16);
    setRootIsDecorated(false);
    setMinimumHeight(54);
    setTextElideMode(Qt::ElideMiddle);
    setUniformRowHeights(true);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setExpandsOnDoubleClick(false);
    viewport()->setCursor(Qt::PointingHandCursor);
    viewport()->setAttribute(Qt::WA_Hover);
}

bool WorkspaceTree::deferRefresh()
{
    // Resetting the model between press and release loses Qt's pressed index.
    // Coalesce any number of watcher notifications until the gesture finishes.
    refreshPending=folderPressed;
    return refreshPending;
}

void WorkspaceTree::mouseDoubleClickEvent(QMouseEvent *event)
{
    // Qt sends a double-click event instead of the second press. Reuse
    // the normal press/release path so the arrow and label each toggle once.
    if (event->button()==Qt::LeftButton && folderPressed)
        QTreeWidget::mousePressEvent(event);
    else
        QTreeWidget::mouseDoubleClickEvent(event);
}

bool WorkspaceTree::viewportEvent(QEvent *event)
{
    const auto type=event->type();
    if (type==QEvent::MouseButtonPress || type==QEvent::MouseButtonDblClick) {
        const auto *mouse=static_cast<QMouseEvent *>(event);
        if (mouse->button()==Qt::LeftButton) {
            const auto index=indexAt(mouse->position().toPoint());
            folderPressed=index.isValid() && model()->hasChildren(index);
        }
    } else if ((type==QEvent::MouseButtonRelease && static_cast<QMouseEvent *>(event)->button()==Qt::LeftButton)
               || type==QEvent::UngrabMouse || type==QEvent::Hide || type==QEvent::WindowDeactivate) {
        folderPressed=false;
        if (std::exchange(refreshPending,false)) emit refreshRequested();
    } else if (type==QEvent::HoverMove || type==QEvent::HoverEnter)
        hoverY=static_cast<QHoverEvent *>(event)->position().toPoint().y();
    else if (type==QEvent::HoverLeave)
        hoverY=-1;
    return QTreeWidget::viewportEvent(event);
}

void WorkspaceTree::drawRow(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const
{
    // Paint one continuous highlight behind the branch, icon and text.
    const bool selected=selectionModel()->isSelected(index);
    if (selected || (hoverY>=0 && hoverY>=option.rect.top() && hoverY<=option.rect.bottom())) {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        p->setBrush(selected ? colors.tint : colors.hover);
        p->drawRoundedRect(option.rect.adjusted(0,1,0,-1),5,5);
        p->restore();
    }
    QTreeWidget::drawRow(p,option,index);
}

void WorkspaceTree::drawBranches(QPainter *p,const QRect &rect,const QModelIndex &index) const
{
    if (!model()->hasChildren(index)) return;
    // Only the last indentation level belongs to this row's disclosure.
    const auto area=QRectF(rect);
    const qreal x=isRightToLeft() ? area.left()+indentation()/2.0 : area.right()-indentation()/2.0;
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->translate(x,area.center().y());
    if (isExpanded(index)) p->rotate(90);
    else if (isRightToLeft()) p->rotate(180);
    p->setPen(QPen(colors.subtle,1.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    p->drawPolyline(QPolygonF{{-1.7,-3.4},{1.7,0},{-1.7,3.4}});
    p->restore();
}

} // namespace inkk
