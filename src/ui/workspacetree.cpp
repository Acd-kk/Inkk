#include "workspacetree.h"
#include "appearance.h"
#include "workspace/workspaceindex.h"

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
    setIconSize({18,18});
    setIndentation(17);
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
    refreshPending=rowPressed;
    return refreshPending;
}

std::optional<WorkspaceTree::FileChanges> WorkspaceTree::updateListing(const Library &library)
{
    const bool rebuild=folders!=library.folders || deferred!=library.deferredFolders || itemColors!=colors;
    const auto previous=std::exchange(files,library.paths);
    folders=library.folders;
    deferred=library.deferredFolders;
    itemColors=colors;
    if (rebuild) return {};
    FileChanges delta;
    if (files==previous) return delta;
    // Small file edits should not tear down unrelated folders. For bulk
    // imports or a change in the order of surviving rows, rebuild once.
    constexpr int limit=64;
    if (qAbs(files.size()-previous.size())>limit) return {};
    delta.removed=QSet<QString>(previous.cbegin(),previous.cend());
    for (qsizetype i=0;i<files.size();++i)
        if (!delta.removed.remove(files.at(i))) delta.added.append(i);
    if (delta.removed.size()+delta.added.size()>limit) return {};
    qsizetype row=0,next=0;
    for (const auto &path:previous) {
        if (delta.removed.contains(path)) continue;
        while (next<delta.added.size() && delta.added.at(next)==row) { ++next; ++row; }
        if (row>=files.size() || files.at(row++)!=path) return {};
    }
    return delta;
}

void WorkspaceTree::mouseDoubleClickEvent(QMouseEvent *event)
{
    // Qt sends a double-click event instead of the second press. Reuse
    // the normal press/release path so the arrow and label each toggle once.
    if (event->button()==Qt::LeftButton && rowPressed &&
        model()->hasChildren(indexAt(event->position().toPoint())))
        QTreeWidget::mousePressEvent(event);
    else
        QTreeWidget::mouseDoubleClickEvent(event);
}

bool WorkspaceTree::viewportEvent(QEvent *event)
{
    const auto type=event->type();
    if (type==QEvent::MouseButtonPress || type==QEvent::MouseButtonDblClick) {
        const auto *mouse=static_cast<QMouseEvent *>(event);
        if (mouse->button()==Qt::LeftButton || mouse->button()==Qt::RightButton) {
            const auto index=indexAt(mouse->position().toPoint());
            rowPressed=index.isValid();
        }
    } else if ((type==QEvent::MouseButtonRelease && !static_cast<QMouseEvent *>(event)->buttons())
               || type==QEvent::UngrabMouse || type==QEvent::Hide || type==QEvent::WindowDeactivate) {
        rowPressed=false;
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
        const auto area=QRectF(option.rect).adjusted(.5,1.5,-.5,-1.5);
        if (selected) {
            const auto face=colors.dark ? colors.tint : colors.paper;
            p->setPen(QPen(colors.mix(face,colors.accent,colors.dark ? .23 : .16),1));
            p->setBrush(face);
        } else {
            p->setPen(Qt::NoPen);
            p->setBrush(colors.hover);
        }
        p->drawRoundedRect(area,7,7);
        p->restore();
    }
    if (!index.data(Pinned).toBool()) {
        QTreeWidget::drawRow(p,option,index);
        return;
    }
    if (pinColor!=colors.accent) {
        pinColor=colors.accent;
        pin=icon(Glyph::Pin,pinColor,14);
    }
    auto row=option;
    row.rect.adjust(0,0,-22,0);
    QTreeWidget::drawRow(p,row,index);
    pin.paint(p,option.rect.right()-20,option.rect.center().y()-7,14,14);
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
