#include "folderview.h"
#include "appearance.h"
#include "workspacebrowser.h"

#include <QCollator>
#include <QCache>
#include <QDateTime>
#include <QDir>
#include <QFutureWatcher>
#include <QImageReader>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QtConcurrentRun>
#include <algorithm>
#include <numeric>
#include <utility>

namespace inkk {

class FolderModel final : public QAbstractListModel
{
public:
    explicit FolderModel(QObject *parent) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : rows.size(); }
    const FolderItem &item(const QModelIndex &index) const { return entries.at(rows.at(index.row())); }
    QVariant data(const QModelIndex &index,int role) const override
    {
        if (!index.isValid() || index.row()>=rows.size()) return {};
        const auto &file=item(index);
        switch (role) {
        case Qt::DisplayRole: return file.name;
        case Qt::AccessibleDescriptionRole: return file.title;
        case Qt::ToolTipRole: return QDir::toNativeSeparators(file.path);
        case FolderView::Path: return file.path;
        case FolderView::Directory: return file.folder;
        case FolderView::Pinned: return file.pinned;
        default: return {};
        }
    }

    void replace(QList<FolderItem> data)
    {
        beginResetModel();
        entries=std::move(data);
        order.clear();
        rows.clear();
        endResetModel();
    }
    FolderView::Counts apply(const QString &query,bool recent,FolderView::Scope scope)
    {
        // Filtering is incremental. Only collate again for a new listing or
        // when the user actually changes the sort order.
        if (order.size()!=entries.size() || recent!=byTime) {
            byTime=recent;
            order.resize(entries.size());
            std::iota(order.begin(),order.end(),0);
            QCollator collator;
            collator.setCaseSensitivity(Qt::CaseInsensitive);
            collator.setNumericMode(true);
            std::stable_sort(order.begin(),order.end(),[&](int left,int right) {
                const auto &a=entries.at(left);
                const auto &b=entries.at(right);
                if (a.pinned!=b.pinned) return a.pinned;
                if (a.folder!=b.folder) return a.folder;
                if (recent && a.modified!=b.modified) return a.modified>b.modified;
                return collator.compare(a.name,b.name)<0;
            });
        }
        beginResetModel();
        rows.clear();
        FolderView::Counts counts{};
        const auto term=query.trimmed();
        for (int i:std::as_const(order)) {
            const auto &file=entries.at(i);
            if (!term.isEmpty() && !file.name.contains(term,Qt::CaseInsensitive) &&
                !file.title.contains(term,Qt::CaseInsensitive) && !file.excerpt.contains(term,Qt::CaseInsensitive))
                continue;
            const auto kind=file.folder ? FolderView::Folders : FolderView::Files;
            ++counts[FolderView::All];
            ++counts[kind];
            if (file.pinned) ++counts[FolderView::PinnedOnly];
            if (scope==FolderView::All || scope==kind || (scope==FolderView::PinnedOnly && file.pinned)) rows.append(i);
        }
        endResetModel();
        return counts;
    }
private:
    QList<FolderItem> entries;
    QList<int> order,rows;
    bool byTime=false;
};

namespace {

constexpr int hoverLift=2;

QRect itemFace(const QRect &cell,bool compact)
{
    return compact ? cell.adjusted(3,2,-3,-2) : cell.adjusted(10,10,-10,-10);
}

QString metadata(const FolderItem &item)
{
    if (item.folder) {
        if (item.children<0) return {};
        return item.children==1 ? WorkspaceBrowser::tr("1 个项目") : WorkspaceBrowser::tr("%1 个项目").arg(item.children);
    }
    return QDateTime::fromMSecsSinceEpoch(item.modified).date().toString("yyyy-MM-dd");
}

QFont sized(QFont font,int size,bool strong=false)
{
    font.setPixelSize(size);
    font.setWeight(strong ? QFont::DemiBold : QFont::Normal);
    return font;
}

void label(QPainter &p,const QRect &r,const QString &text,const QFont &font,const QColor &color,
           Qt::TextElideMode mode=Qt::ElideRight)
{
    if (r.isEmpty()) return;
    p.setFont(font);
    p.setPen(color);
    p.drawText(r,Qt::AlignVCenter|Qt::AlignLeft|Qt::TextSingleLine,
               p.fontMetrics().elidedText(text,mode,r.width()));
}

void paragraph(QPainter &p,const QRect &rect,const QString &text,const QFont &font,const QColor &color)
{
    if (text.isEmpty() || rect.isEmpty()) return;
    const QFontMetrics fm(font);
    const int advance=qMax(fm.height(),qRound(font.pixelSize()*1.55));
    QTextLayout layout(text,font);
    QTextOption options;
    options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(options);
    layout.beginLayout();
    int y=rect.top();
    while (y+fm.height()<=rect.bottom()+1) {
        auto line=layout.createLine();
        if (!line.isValid()) break;
        line.setLineWidth(rect.width());
        const bool last=y+advance+fm.height()>rect.bottom()+1;
        const auto lineText=text.mid(line.textStart(),last ? -1 : line.textLength()).trimmed();
        label(p,{rect.left(),y,rect.width(),fm.height()},lineText,font,color);
        y+=advance;
    }
    layout.endLayout();
}

void sheet(QPainter &p,const QRectF &r,const QColor &fill,const QColor &edge,double radius)
{
    p.setPen(QPen(edge,1));
    p.setBrush(fill);
    p.drawRoundedRect(r,radius,radius);
}

QImage readCover(const QString &path)
{
    const QFileInfo file(path);
    if (!file.isFile() || file.isSymLink() || file.size()>16*1024*1024) return {};
    QImageReader reader(path,file.suffix().toLower().toLatin1());
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    const auto size=reader.size();
    if (size.isEmpty() || qint64(size.width())*size.height()>24000000) return {};
    if (size.width()>520 || size.height()>360)
        reader.setScaledSize(size.scaled(520,360,Qt::KeepAspectRatio));
    return reader.read();
}

void picture(QPainter &p,const QImage &cover,const QRect &r,int radius=5)
{
    if (cover.isNull() || r.isEmpty()) return;
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addRoundedRect(r,radius,radius);
    p.setClipPath(clip,Qt::IntersectClip);
    const auto crop=QSizeF(r.size()).scaled(cover.size(),Qt::KeepAspectRatio);
    QRectF source(QPointF(),crop);
    source.moveCenter(QRectF(cover.rect()).center());
    p.drawImage(QRectF(r),cover,source);
    p.restore();
}

class FolderDelegate final : public QStyledItemDelegate
{
public:
    FolderDelegate(const Theme &theme,FolderView::IconProvider icon,QObject *owner)
        : QStyledItemDelegate(owner),t(theme),fileIcon(std::move(icon)) {}
    bool compact=false;
    void setVisibleCells(int count)
    {
        // An entire viewport must fit, or each completion on a large display
        // evicts a still-visible cover and immediately schedules another read.
        covers.setMaxCost(qMax(48,count));
    }
    void reset()
    {
        ++generation;
        covers.clear();
    }
    QSize sizeHint(const QStyleOptionViewItem &,const QModelIndex &) const override
    {
        return static_cast<QListView *>(parent())->gridSize();
    }

    void paint(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override
    {
        const auto &file=static_cast<const FolderModel *>(index.model())->item(index);
        const bool hot=option.state.testFlag(QStyle::State_MouseOver);
        const bool selected=option.state.testFlag(QStyle::State_Selected);
        const int px=qBound(12,option.font.pixelSize(),18);
        const auto &font=option.font;
        auto rect=itemFace(option.rect,compact);
        if (!compact && hot) rect.translate(0,-hoverLift);
        p->save();
        p->setClipRect(option.rect,Qt::IntersectClip);
        p->setRenderHint(QPainter::Antialiasing);
        if (compact) {
            if (hot || selected)
                sheet(*p,rect,selected ? t.tint : t.card,Qt::transparent,7);
            const int cy=rect.center().y();
            fileIcon(file.path,file.folder).paint(p,rect.x()+14,cy-9,18,18);
            const int dateWidth=px*7+18;
            auto title=rect.adjusted(44,0,-dateWidth-46,0);
            const auto detail=file.folder && !file.title.isEmpty() ? file.title : file.excerpt;
            if (!detail.isEmpty() && title.width()>=px*30) {
                // Only use spare space. Never shorten a filename to show
                // the first sentence of a document.
                const int split=qMax(title.width()/3,QFontMetrics(font).horizontalAdvance(file.name)+4);
                if (title.width()-split>=px*13) {
                    label(*p,title.adjusted(split+18,0,0,0),detail,sized(font,px-1),t.subtle);
                    title.setWidth(split);
                }
            }
            label(*p,title,file.name,font,t.title,Qt::ElideMiddle);
            const auto meta=metadata(file);
            const auto caption=sized(font,px-1);
            const int length=qMin(dateWidth,QFontMetrics(caption).horizontalAdvance(meta)+2);
            label(*p,{rect.right()-length-14,rect.y(),length,rect.height()},meta,caption,t.subtle);
            p->fillRect(rect.left()+44,option.rect.bottom(),rect.width()-58,1,t.card);
        } else if (file.folder) {
            folder(*p,rect,file,font,px,selected,hot);
        } else {
            note(*p,rect,file,font,px,selected,hot);
        }
        if (file.pinned) {
            if (pinColor!=t.accent) {
                pinColor=t.accent;
                pinIcon=icon(Glyph::Pin,t.accent,16);
            }
            const int x=rect.right()-(compact ? px*7+62 : 31);
            const int y=compact ? rect.center().y()-8 : rect.bottom()-(file.folder ? px+25 : 31);
            pinIcon.paint(p,x,y,16,16);
        }
        p->restore();
    }

private:
    // Only visible cells request pixels. Bound concurrent decodes and cache
    // both successful and failed reads until the next directory refresh.
    QImage cover(const QString &path) const
    {
        if (path.isEmpty()) return {};
        if (auto *image=covers.object(path)) return *image;
        if (pending.size()>=2 || pending.contains(path)) return {};
        pending.insert(path);
        auto *view=static_cast<QListView *>(parent());
        auto *watch=new QFutureWatcher<QImage>(view);
        connect(watch,&QFutureWatcher<QImage>::finished,this,[this,watch,view,path,request=generation] {
            watch->deleteLater();
            pending.remove(path);
            if (generation==request) covers.insert(path,new QImage(watch->result()));
            view->viewport()->update();
        });
        watch->setFuture(QtConcurrent::run(readCover,path));
        return {};
    }

    void folder(QPainter &p,const QRect &r,const FolderItem &file,const QFont &font,
                int px,bool selected,bool hot) const
    {
        const auto tone=folderTone(file.name);
        const auto back=t.mix(t.paper,tone,t.dark ? .58 : .54);
        const auto tint=t.mix(t.paper,tone,t.dark ? .32 : .23);
        const auto edge=selected ? t.accent : t.mix(back,t.ink,hot ? .32 : .055);
        const qreal x=r.left()+.5,y=r.top()+.5,right=r.right()+.5,bottom=r.bottom()+.5;
        const qreal tab=x+r.width()*.30;
        QPainterPath outline;
        outline.moveTo(x,y+12);
        outline.quadTo(x,y,x+12,y);
        outline.lineTo(tab,y);
        outline.cubicTo(tab+12,y,tab+13,y+11,tab+25,y+11);
        outline.lineTo(right-12,y+11);
        outline.quadTo(right,y+11,right,y+23);
        outline.lineTo(right,bottom-12);
        outline.quadTo(right,bottom,right-12,bottom);
        outline.lineTo(x+12,bottom);
        outline.quadTo(x,bottom,x,bottom-12);
        outline.closeSubpath();
        p.fillPath(outline.translated(0,2),t.card);
        p.fillPath(outline,back);

        const int lip=r.bottom()-px*2-36;
        const auto face=r.adjusted(13,28,-13,-20);
        if (file.children!=0 || !file.title.isEmpty()) {
            const auto line=t.mix(tint,t.ink,.1);
            p.save();
            p.translate(face.center());
            p.rotate(-2.8);
            p.translate(-face.center());
            sheet(p,face.adjusted(2,-5,-1,0),t.mix(t.paper,tint,.58),line,8);
            p.restore();
            sheet(p,face,t.dark ? t.mix(t.paper,t.ink,.08) : t.paper,line,8);
            const auto image=cover(file.thumbnail);
            auto preview=face.adjusted(12,10,-12,0);
            preview.setBottom(lip-7);
            if (!image.isNull()) {
                picture(p,image,preview.adjusted(-4,0,4,15));
            } else {
                if (!file.title.isEmpty()) {
                    label(p,{preview.x(),preview.y(),preview.width(),px+7},file.title,
                          sized(font,px,true),t.title);
                    preview.adjust(0,px+13,0,0);
                }
                const auto body=sized(font,qMax(12,px-1));
                preview.setHeight(qMin(preview.height(),QFontMetrics(body).height()+qRound(body.pixelSize()*1.55)));
                paragraph(p,preview,file.excerpt,body,t.subtle);
            }
        }

        // The lip is opaque. Its edge follows the same curve as the backing
        // so the keyboard selection needs only one outline.
        p.save();
        p.setClipPath(outline,Qt::IntersectClip);
        QLinearGradient wash(0,lip,0,bottom);
        wash.setColorAt(0,t.mix(tint,t.paper,.24));
        wash.setColorAt(1,tint);
        p.setBrush(wash);
        p.setPen(QPen(t.mix(back,tint,.50),1));
        p.drawRoundedRect(QRectF(x-1,lip+.5,right-x+2,bottom-lip+12),10,10);
        p.restore();
        p.strokePath(outline,QPen(edge,selected ? 1.7 : 1));
        const int w=r.width()-(file.pinned ? 56 : 32);
        label(p,{r.x()+16,lip+9,w,px+10},file.name,sized(font,px+2,true),t.title);
        label(p,{r.x()+16,lip+px+20,w,px+8},metadata(file),sized(font,px-1),t.mix(t.ink,tint,.22));
    }

    void note(QPainter &p,const QRect &r,const FolderItem &file,const QFont &font,
              int px,bool selected,bool hot) const
    {
        const auto line=selected ? t.accent : hot ? t.mix(t.paper,t.accent,.5)
                                                : t.mix(t.paper,t.ink,t.dark ? .17 : .14);
        const auto paper=t.dark ? t.mix(t.paper,t.ink,.046) : t.paper;
        QPainterPath frame;
        frame.addRoundedRect(QRectF(r).adjusted(.5,.5,-.5,-.5),12,12);
        p.fillPath(frame.translated(0,2),t.card);
        p.fillPath(frame,paper);

        const auto stem=QFileInfo(file.name).completeBaseName();
        const auto title=file.title.isEmpty() ? (file.markdown ? stem : file.name) : file.title;
        const auto image=cover(file.thumbnail);
        const int padding=16;
        int top=r.y()+12;
        if (!image.isNull()) {
            auto coverRect=r;
            coverRect.setHeight(r.height()-(file.excerpt.isEmpty() ? px+64 : 2*px+78));
            p.save();
            p.setClipPath(frame,Qt::IntersectClip);
            picture(p,image,coverRect,0);
            p.restore();
            top=coverRect.bottom()+8;
        }
        p.strokePath(frame,QPen(line,selected ? 1.7 : 1));
        const auto box=r.adjusted(padding,0,-padding,0);
        label(p,{box.x(),top,box.width(),px+12},title,sized(font,px+2,true),t.title);
        if (!file.excerpt.isEmpty()) {
            const int start=top+px+(image.isNull() ? 19 : 15);
            paragraph(p,{box.x(),start,box.width(),box.bottom()-40-start},file.excerpt,
                      sized(font,px),t.subtle);
        } else if (image.isNull() && !file.markdown) {
            fileIcon(file.path,false).paint(&p,r.center().x()-16,r.center().y()-16,32,32);
        }
        const auto caption=sized(font,qMax(11,px-2));
        const int infoY=r.bottom()-34;
        const auto date=metadata(file);
        const int fullWidth=QFontMetrics(caption).horizontalAdvance(date)+2;
        const bool distinct=title!=stem && title!=file.name;
        const int room=box.width()-21-(file.pinned ? 22 : 0);
        const bool showDate=!distinct || room>fullWidth+89;
        fileIcon(file.path,false).paint(&p,box.x(),infoY+3,15,15);
        const auto meta=distinct ? file.name : QFileInfo(file.name).suffix().toUpper().left(12);
        label(p,{box.x()+21,infoY,room-(showDate ? fullWidth+6 : 0),22},meta,caption,t.subtle,Qt::ElideMiddle);
        if (showDate)
            label(p,{box.x()+21+room-fullWidth,infoY,fullWidth,22},date,caption,t.subtle);
    }

    const Theme &t;
    FolderView::IconProvider fileIcon;
    mutable QColor pinColor;
    mutable QIcon pinIcon;
    mutable QCache<QString,QImage> covers{64};
    mutable QSet<QString> pending;
    int generation=0;
};
} // namespace

FolderView::FolderView(const Theme &theme,IconProvider icon)
    : entries(new FolderModel(this))
{
    setObjectName("folderItems");
    setModel(entries);
    setItemDelegate(new FolderDelegate(theme,std::move(icon),this));
    setViewMode(QListView::IconMode);
    setMovement(QListView::Static);
    setResizeMode(QListView::Adjust);
    setUniformItemSizes(true);
    setSpacing(0);
    setMouseTracking(true);
    setSelectionMode(SingleSelection);
    setEditTriggers(NoEditTriggers);
    setFrameStyle(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollMode(ScrollPerPixel);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setMinimumSize(0,0);
    setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    layoutCells();
}

void FolderView::layoutCells()
{
    const int px=qBound(12,font().pixelSize(),18);
    // Reserve the scrollbar lane even when the last row fits. Otherwise a
    // layout pass can remove an entire column as the scrollbar appears.
    const int room=qMax(1,viewport()->width()-2);
    const int columns=compact ? 1 : qMax(1,room/(160+px*3));
    const int w=room/columns;
    const int h=compact ? px+32 : qBound(132+px*4,qRound(w*.83)+12,184+px*4);
    if (!compact)
        static_cast<FolderDelegate *>(itemDelegate())->setVisibleCells(columns*(viewport()->height()/h+2));
    if (gridSize()!=QSize(w,h)) setGridSize({w,h});
}

void FolderView::resizeEvent(QResizeEvent *event)
{
    QListView::resizeEvent(event);
    layoutCells();
}

void FolderView::changeEvent(QEvent *event)
{
    QListView::changeEvent(event);
    if (event->type()==QEvent::FontChange) layoutCells();
}

void FolderView::setCompact(bool on)
{
    if (compact==on) return;
    // Qt can give focus to row zero without selecting it. Use the item being
    // read, even if the last keyboard selection has long since scrolled away.
    const auto cell=gridSize();
    const int columns=qMax(1,viewport()->width()/qMax(1,cell.width()));
    const int row=(verticalScrollBar()->value()+cell.height()/2)/qMax(1,cell.height());
    const bool selected=selectionModel()->isSelected(currentIndex()) &&
                        viewport()->rect().intersects(visualRect(currentIndex()));
    const auto anchor=selected ? currentIndex() : entries->index(row*columns);
    compact=on;
    static_cast<FolderDelegate *>(itemDelegate())->compact=on;
    layoutCells();
    doItemsLayout();
    if (anchor.isValid()) scrollTo(anchor,selected ? EnsureVisible : PositionAtTop);
    viewport()->update();
}

void FolderView::display(QList<FolderItem> files)
{
    static_cast<FolderDelegate *>(itemDelegate())->reset();
    entries->replace(std::move(files));
}

FolderView::Counts FolderView::filter(const QString &text,bool byTime,Scope scope)
{
    const auto counts=entries->apply(text,byTime,scope);
    doItemsLayout();
    return counts;
}

QString FolderView::currentPath() const
{
    return selectionModel()->isSelected(currentIndex()) ? currentIndex().data(Path).toString() : QString{};
}

QSet<QString> FolderView::visibleSources() const
{
    QSet<QString> files;
    const auto cell=gridSize();
    if (!isVisible() || cell.isEmpty()) return files;
    const int columns=compact ? 1 : qMax(1,viewport()->width()/cell.width());
    const int first=verticalScrollBar()->value()/cell.height()*columns;
    const int end=qMin(entries->rowCount(),first+columns*(viewport()->height()/cell.height()+2));
    for (int row=first;row<end;++row) {
        const auto &file=entries->item(entries->index(row));
        if (!file.source.isEmpty()) files.insert(file.source);
        if (!compact && !file.thumbnail.isEmpty()) files.insert(file.thumbnail);
    }
    return files;
}

void FolderView::restore(const QString &path,int scroll)
{
    if (!path.isEmpty()) {
        const auto indexes=entries->match(entries->index(0),Path,path,1,Qt::MatchFixedString|Qt::MatchCaseSensitive);
        if (!indexes.isEmpty()) setCurrentIndex(indexes.constFirst());
    }
    verticalScrollBar()->setValue(scroll);
}

void FolderView::open(const QModelIndex &index)
{
    if (index.isValid()) emit openRequested(index.data(Path).toString(),index.data(Directory).toBool());
}

void FolderView::keyPressEvent(QKeyEvent *event)
{
    if (event->key()==Qt::Key_Return || event->key()==Qt::Key_Enter) {
        open(currentIndex().isValid() ? currentIndex() : entries->index(0));
    } else if (event->key()==Qt::Key_Backspace) emit upRequested();
    else if (event->key()==Qt::Key_Space && event->modifiers()==Qt::ControlModifier && !currentPath().isEmpty())
        emit pinRequested(currentPath());
    else QListView::keyPressEvent(event);
}

QModelIndex FolderView::indexAt(const QPoint &pos) const
{
    const auto index=QListView::indexAt(pos);
    // Keep the whole row clickable in list mode. In the grid the space
    // between neighbouring cards is empty, even while a card lifts on hover.
    if (!compact && index.isValid() &&
        !itemFace(visualRect(index),false).adjusted(0,-hoverLift,0,0).contains(pos))
        return {};
    return index;
}

void FolderView::mouseMoveEvent(QMouseEvent *event)
{
    QListView::mouseMoveEvent(event);
    const auto shape=indexAt(event->pos()).isValid() ? Qt::PointingHandCursor : Qt::ArrowCursor;
    if (viewport()->cursor().shape()!=shape) viewport()->setCursor(shape);
}

void FolderView::mousePressEvent(QMouseEvent *event)
{
    if (event->button()==Qt::LeftButton) pressedItem=indexAt(event->pos());
    QListView::mousePressEvent(event);
}

void FolderView::mouseDoubleClickEvent(QMouseEvent *event)
{
    // A single click enters a folder. Do not replay the second click on
    // whatever happened to load under the same point.
    pressedItem=QModelIndex();
    event->accept();
}

void FolderView::mouseReleaseEvent(QMouseEvent *event)
{
    const auto index=indexAt(event->pos());
    const bool activate=event->button()==Qt::LeftButton && index.isValid() && index==pressedItem;
    pressedItem=QModelIndex();
    QListView::mouseReleaseEvent(event);
    if (activate) open(index);
}
} // namespace inkk
