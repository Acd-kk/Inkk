#include "sidebarsurface.h"

#include <QAbstractItemView>
#include <QFileInfo>
#include <QIcon>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QTreeView>

static void loadScenery()
{
    Q_INIT_RESOURCE(scenery);
}

namespace inkk {
namespace {

const QImage &river(bool night)
{
    static const auto loaded = (loadScenery(), true);
    Q_UNUSED(loaded);
    if (night) {
        static const QImage moon(QStringLiteral(":/ui/jiang-night.png"));
        return moon;
    }
    static const QImage sunrise(QStringLiteral(":/ui/jiang-day.png"));
    return sunrise;
}

} // namespace

SidebarSurface::SidebarSurface(const QString &name,const Theme &theme,Placement placement)
    : colors(theme),placement(placement)
{
    setObjectName(name);
    setAttribute(Qt::WA_OpaquePaintEvent,placement!=Preview);
}

QImage SidebarSurface::sample(const QString &path)
{
    if (path.isEmpty()) return {};
    const QFileInfo info(path);
    const auto type=info.suffix().toLower().toLatin1();
    if (!info.isFile() || info.size()>64*1024*1024 ||
        !QList<QByteArray>{"jpg","jpeg","webp","bmp","png"}.contains(type)) return {};
    QImageReader reader(path,type);
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    const auto extent=reader.size();
    if (extent.isEmpty() || qint64(extent.width())*extent.height()>32000000) return {};
    if (extent.width()>900 || extent.height()>900)
        reader.setScaledSize(extent.scaled(900,900,Qt::KeepAspectRatio));
    const auto image=reader.read();
    if (image.isNull()) return {};
    // Use a fresh canvas so the small colour sample carries no source
    // metadata, embedded thumbnail, location or filename into preferences.
    QImage sample(16,34,QImage::Format_ARGB32_Premultiplied);
    sample.fill(Qt::transparent);
    QPainter painter(&sample);
    painter.drawImage(0,0,image.scaled(sample.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation));
    painter.end();
    return sample;
}

QIcon SidebarSurface::swatch(Mode mode,const Theme &colors,const QImage &sample)
{
    QPixmap pixmap(72,54);
    pixmap.setDevicePixelRatio(3);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    QPainterPath frame;
    frame.addRoundedRect(QRectF(.5,.5,23,17),4,4);
    p.setClipPath(frame);
    p.fillPath(frame,colors.sidebar);
    if (mode==Mountains) {
        const auto &art=river(colors.dark);
        p.drawImage(QRectF(0,-4,24,24),art);
    } else if (mode==Photo) {
        p.drawImage(QRectF(0,0,24,18),sample);
    }
    p.setClipping(false);
    p.strokePath(frame,QPen(colors.mix(colors.sidebar,colors.ink,.25),1));
    p.end();
    return QIcon(pixmap);
}

void SidebarSurface::setScene(Mode next,const QImage &sample)
{
    mode=next;
    wash=sample;
    update();
}

void SidebarSurface::setDocked(bool attached)
{
    if (docked==attached) return;
    docked=attached;
    update();
}

void SidebarSurface::track(QAbstractItemView *view)
{
    views.append(view);
    const auto refresh=qOverload<>(&QWidget::update);
    auto *model=view->model();
    connect(model,&QAbstractItemModel::modelReset,this,refresh);
    connect(model,&QAbstractItemModel::rowsInserted,this,refresh);
    connect(model,&QAbstractItemModel::rowsRemoved,this,refresh);
    connect(view->verticalScrollBar(),&QScrollBar::rangeChanged,this,refresh);
    if (auto *tree=qobject_cast<QTreeView *>(view)) {
        connect(tree,&QTreeView::expanded,this,refresh);
        connect(tree,&QTreeView::collapsed,this,refresh);
    }
}

// Follow just the rightmost expanded branch, even in a large workspace.
// Scrolling a full list doesn't change the artwork or require a repaint.
int SidebarSurface::contentBottom() const
{
    for (const auto &view : views) {
        if (!view || !view->isVisibleTo(this) || !view->model()) continue;
        const auto *vp=view->viewport();
        const auto *model=view->model();
        const auto root=view->rootIndex();
        if (!model->rowCount(root)) continue;
        int bottom=vp->height();
        if (view->verticalScrollBar()->maximum()==0) {
            auto last=model->index(model->rowCount(root)-1,0,root);
            if (const auto *tree=qobject_cast<QTreeView *>(view.data())) {
                while (tree->isExpanded(last) && model->rowCount(last)>0)
                    last=model->index(model->rowCount(last)-1,0,last);
            }
            const auto row=view->visualRect(last);
            if (row.isValid()) bottom=row.bottom()+1;
        }
        return vp->mapTo(this,QPoint(0,bottom)).y();
    }
    return 0;
}

void SidebarSurface::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const auto &t=colors;
    const bool caption=placement==Caption;
    if (placement==Preview) {
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath outline;
        outline.addRoundedRect(rect(),10,10);
        p.setClipPath(outline);
    }
    if (mode==Plain || (caption && !docked)) {
        p.fillRect(rect(),caption && !docked ? t.paper : t.sidebar);
        return;
    }
    if (mode==Photo && !wash.isNull()) {
        const auto top=placement==Preview ? 0 : mapTo(window(),QPoint()).y();
        p.fillRect(rect(),t.sidebar);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setOpacity(t.dark ? .19 : .24);
        p.drawImage(QRect(0,-top,width(),placement==Preview ? height() : window()->height()),wash);
        return;
    }

    const auto sky=t.mix(t.sidebar,t.dark ? QColor("#234041") : QColor("#d8ecea"),.28);
    if (caption) {
        p.fillRect(rect(),sky);
        return;
    }

    QLinearGradient air(0,0,0,height());
    air.setColorAt(0,sky);
    air.setColorAt(.68,t.sidebar);
    p.fillRect(rect(),air);
    if (height()<110 || width()<1) return;
    // In a shallow floating panel leave the heading and empty-state actions
    // clear, instead of cropping the mountains behind the first row.
    if (placement==Panel) {
        const qreal room=qBound(0.,(height()-width()*.72)/(width()*.48),1.);
        if (room==0) return;
        p.setOpacity(room);
    }

    // Rasterise once per physical width. Centre a square above the controls
    // so the boat stays visible on narrow panels and fractional-DPI screens.
    const int edge=qRound(width()*devicePixelRatioF());
    if (landscape.width()!=edge || night!=t.dark) {
        night=t.dark;
        landscape=river(night).scaledToWidth(edge,Qt::SmoothTransformation);
    }
    const int foot=placement==Panel ? qMax(0,61-width()/5) : 0;
    const int y=height()-width()-foot;
    const QRect lake(0,y,width(),width());
    p.drawImage(lake,landscape);
    p.setOpacity(1);
    const auto mist=[&](int alpha) {
        auto c=t.sidebar;
        c.setAlpha(alpha);
        return c;
    };
    QLinearGradient edgeFade(0,y,0,y+width());
    edgeFade.setColorAt(0,t.mix(sky,t.sidebar,qBound(0.,y/(height()*.68),1.)));
    edgeFade.setColorAt(.32,mist(0));
    edgeFade.setColorAt(.79,mist(0));
    edgeFade.setColorAt(1,mist(255));
    p.fillRect(lake,edgeFade);

    const int bottom=qMax(placement==Panel ? 132 : 0,contentBottom());
    if (bottom+40>y) {
        QLinearGradient veil(0,bottom,0,bottom+40);
        veil.setColorAt(0,mist(232));
        veil.setColorAt(1,mist(0));
        p.fillRect(lake,veil);
    }
}

} // namespace inkk
