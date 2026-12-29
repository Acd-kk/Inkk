#include "folderview.h"
#include "appearance.h"
#include "workspacebrowser.h"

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

    QModelIndex indexOfPath(const QString &path) const
    {
        if (!path.isEmpty())
            for (int i=0;i<rows.size();++i)
                if (entries.at(rows.at(i)).path==path) return index(i);
        return {};
    }
    void replace(QList<FolderItem> data)
    {
        if (entries==data) return;
        // An in-place save changes a card's text, not its identity. Preserve
        // persistent indexes (including the item under a pressed mouse).
        const bool same=std::equal(entries.cbegin(),entries.cend(),data.cbegin(),data.cend(),
            [](const auto &a,const auto &b) { return a.path==b.path && a.folder==b.folder; });
        if (!same) beginResetModel();
        entries=std::move(data);
        order.clear();
        if (!same) {
            rows.clear();
            endResetModel();
        } else if (!rows.isEmpty()) {
            emit dataChanged(index(0),index(rows.size()-1));
        }
    }
    FolderView::Counts apply(const QString &query,bool recent,FolderView::Scope scope,bool &changed)
    {
        // Entries already arrive in natural name order from the worker.
        if (order.size()!=entries.size() || recent!=byTime) {
            byTime=recent;
            order.resize(entries.size());
            std::iota(order.begin(),order.end(),0);
            if (recent) std::stable_sort(order.begin(),order.end(),[&](int left,int right) {
                const auto &a=entries.at(left);
                const auto &b=entries.at(right);
                if (a.pinned!=b.pinned) return a.pinned;
                if (a.folder!=b.folder) return a.folder;
                return a.modified>b.modified;
            });
        }
        QList<int> filtered;
        filtered.reserve(order.size());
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
            if (scope==FolderView::All || scope==kind || (scope==FolderView::PinnedOnly && file.pinned)) filtered.append(i);
        }
        changed=rows!=filtered;
        if (changed) {
            beginResetModel();
            rows=std::move(filtered);
            endResetModel();
        }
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

struct CoverStamp {
    qint64 size;
    QDateTime modified,changed,created;
    bool operator==(const CoverStamp &) const = default;
};

struct Cover {
    QImage image;
    CoverStamp stamp{};
    quint64 generation=0;
};

Cover readCover(const QString &path,const Cover &previous,quint64 generation)
{
    const QFileInfo file(path);
    Cover result;
    result.generation=generation;
    if (!file.isFile() || file.isSymLink() || file.size()>16*1024*1024) return result;
    // A listing can change because an unrelated document was saved. Check
    // the picture itself on the worker before paying for another decode.
    result.stamp={file.size(),file.lastModified(),file.metadataChangeTime(),file.birthTime()};
    if (previous.generation && previous.stamp==result.stamp) {
        result.image=previous.image;
        return result;
    }
    QImageReader reader(path,file.suffix().toLower().toLatin1());
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    const auto size=reader.size();
    if (size.isEmpty() || qint64(size.width())*size.height()>24000000) return result;
    if (size.width()>520 || size.height()>360)
        reader.setScaledSize(size.scaled(520,360,Qt::KeepAspectRatio));
    result.image=reader.read();
    return result;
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
    void reset(bool leaving)
    {
        ++generation;
        if (leaving) {
            directoryGeneration=generation;
            covers.clear();
        }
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
    // both successful and failed reads. Keep the previous frame visible
    // while refreshing the same directory.
    QImage cover(const QString &path) const
    {
        if (path.isEmpty()) return {};
        const auto *cached=covers.object(path);
        const auto previous=cached ? cached->image : QImage{};
        if ((cached && cached->generation==generation) || pending.size()>=2 || pending.contains(path))
            return previous;
        pending.insert(path);
        auto *view=static_cast<QListView *>(parent());
        auto *watch=new QFutureWatcher<Cover>(view);
        connect(watch,&QFutureWatcher<Cover>::finished,this,[this,watch,view,path] {
            watch->deleteLater();
            pending.remove(path);
            // A busy directory may refresh faster than an image decodes.
            // Keep that frame and revalidate it on the next paint, unless
            // the user has navigated away in the meantime.
            auto result=watch->result();
            if (result.generation>=directoryGeneration)
                covers.insert(path,new Cover(std::move(result)));
            view->viewport()->update();
        });
        watch->setFuture(QtConcurrent::run(readCover,path,cached ? *cached : Cover{},generation));
        return previous;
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
    mutable QCache<QString,Cover> covers{64};
    mutable QSet<QString> pending;
    quint64 generation=0,directoryGeneration=0;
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
    columns=compact ? 1 : qMax(1,room/(160+px*3));
    const int w=room/columns;
    const int h=compact ? px+32 : qBound(132+px*4,qRound(w*.83)+12,184+px*4);
    if (!compact)
        static_cast<FolderDelegate *>(itemDelegate())->setVisibleCells(columns*(viewport()->height()/h+2));
    if (gridSize()!=QSize(w,h)) setGridSize({w,h});
}

void FolderView::resizeEvent(QResizeEvent *event)
{
    const int oldHeight=qMax(1,gridSize().height()),oldColumns=columns;
    const int scroll=verticalScrollBar()->value();
    QListView::resizeEvent(event);
    layoutCells();
    if (scroll>0 && (oldColumns!=columns || oldHeight!=gridSize().height())) {
        const int anchor=scroll/oldHeight*oldColumns;
        const int height=gridSize().height();
        doItemsLayout();
        verticalScrollBar()->setValue(anchor/columns*height+qMin(scroll%oldHeight,height-1));
    }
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
    static_cast<FolderDelegate *>(itemDelegate())->reset(files.isEmpty());
    entries->replace(std::move(files));
    viewport()->update();
}

FolderView::Counts FolderView::filter(const QString &text,bool byTime,Scope scope)
{
    bool changed=false;
    const auto counts=entries->apply(text,byTime,scope,changed);
    if (changed) doItemsLayout();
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
    const int first=verticalScrollBar()->value()/cell.height()*columns;
    const int end=qMin(entries->rowCount(),first+columns*(viewport()->height()/cell.height()+2));
    for (int row=first;row<end;++row) {
        const auto &file=entries->item(entries->index(row));
        if (!file.source.isEmpty()) files.insert(file.source);
        if (!compact && !file.thumbnail.isEmpty()) files.insert(file.thumbnail);
    }
    return files;
}

FolderView::Position FolderView::position() const
{
    Position result;
    result.selected=currentPath();
    result.scroll=verticalScrollBar()->value();
    if (result.scroll>0) {
        const int height=qMax(1,gridSize().height());
        result.top=entries->index(result.scroll/height*columns).data(Path).toString();
        result.offset=result.scroll%height;
    }
    return result;
}

void FolderView::restore(const Position &where)
{
    if (where.selected!=currentPath()) {
        const auto selected=entries->indexOfPath(where.selected);
        if (selected.isValid()) setCurrentIndex(selected);
        else clearSelection();
    }
    // Pixel positions drift when cards are inserted, deleted, or reflowed.
    const auto anchor=entries->indexOfPath(where.top);
    const int height=qMax(1,gridSize().height());
    verticalScrollBar()->setValue(anchor.isValid()
        ? anchor.row()/columns*height+qMin(where.offset,height-1) : where.scroll);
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
