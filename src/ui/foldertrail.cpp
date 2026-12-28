#include "foldertrail.h"
#include "theme.h"

#include <QDir>
#include <QMenu>
#include <QPainter>
#include <QToolButton>

namespace inkk {
namespace {
QString displayName(const QString &path)
{
    const auto name=QFileInfo(path).fileName();
    return name.isEmpty() ? QDir::toNativeSeparators(path) : name;
}
}

FolderTrail::FolderTrail(const Theme &colors,bool heading)
    : colors(colors),heading(heading)
{
    setFixedHeight(heading ? 40 : 34);
}

void FolderTrail::setPath(const QString &root,const QString &directory,int available)
{
    if (base==root && folder==directory && lastWidth==available && lastFont==font()) return;
    lastFont=font();
    lastWidth=available;
    base=root;
    folder=directory;
    paths.clear();
    arrows.clear();
    for (auto *button : buttons) button->hide();
    if (root.isEmpty() || directory.isEmpty() || available<50) {
        setFixedWidth(0);
        return;
    }

    const auto rel=QDir(root).relativeFilePath(directory);
    if (rel==".." || rel.startsWith("../") || QDir::isAbsolutePath(rel)) {
        setFixedWidth(0);
        return;
    }
    paths.append(root);
    if (rel!=".")
        for (const auto &part:rel.split('/',Qt::SkipEmptyParts))
            paths.append(QDir(paths.last()).filePath(part));

    auto labelFont=font();
    if (heading) {
        labelFont.setPixelSize(font().pixelSize()+1);
        labelFont.setWeight(QFont::DemiBold);
    }
    const QFontMetrics fm(labelFont);
    constexpr int gap=14;
    int x=heading ? 0 : 10;
    const int end=heading ? 0 : gap;
    const int limit=qMax(40,available-x-end);
    const int n=paths.size();
    // On a very narrow caption, the current name itself opens the ancestor
    // menu. Two adjacent ellipses would hide the whole location.
    const bool collapsed=heading && n>1 && limit<108;
    QList<int> widths;
    int used=0;
    for (int i=n-1;i>=0;--i) {
        const int reserve=(i>0 && !collapsed ? 25+gap : 0);
        const int room=limit-used-reserve-(used ? gap : 0);
        if (room<64 && used) break;
        if (used) used+=gap;
        const int w=qMin(qMax(10,room),qMin(heading ? 310 : 150,fm.horizontalAdvance(displayName(paths.at(i)))+16));
        widths.prepend(w);
        used+=w;
        if (collapsed) break;
    }
    hidden=n-widths.size();
    int slot=0;
    const auto place=[&](const QString &text,const QString &path,int w,bool current) {
        if (slot>=buttons.size()) {
            auto *button=new QToolButton(this);
            button->setObjectName("pathPart");
            button->setFocusPolicy(Qt::TabFocus);
            connect(button,&QToolButton::clicked,this,[this,button]{
                const auto path=button->property("directory").toString();
                if (!path.isEmpty()) {
                    emit activated(path);
                    return;
                }
                QMenu menu(this);
                menu.setNoReplayFor(button);
                for (int i=0;i<hidden;++i) {
                    const auto ancestor=paths.at(i);
                    menu.addAction(displayName(ancestor).replace("&","&&"),this,[this,ancestor]{emit activated(ancestor);});
                }
                menu.exec(button->mapToGlobal(QPoint(0,button->height()+3)));
            });
            buttons.append(button);
        }
        auto *button=buttons.at(slot++);
        button->setProperty("directory",path);
        button->setFont(labelFont);
        button->setText(fm.elidedText(text,Qt::ElideMiddle,w-10).replace("&","&&"));
        button->setToolTip(QDir::toNativeSeparators(path.isEmpty() ? directory : path));
        button->setAccessibleName(text);
        button->setCursor(current ? Qt::ArrowCursor : Qt::PointingHandCursor);
        button->setAttribute(Qt::WA_TransparentForMouseEvents,current);
        button->setFocusPolicy(current ? Qt::NoFocus : Qt::TabFocus);
        button->setGeometry(x,2,w,height()-4);
        button->show();
        x+=w;
        if (!current) {
            arrows.append(x+gap/2);
            x+=gap;
        }
    };
    if (collapsed) place(displayName(directory),{},qMin(limit-gap,widths.front()),false);
    else {
        if (hidden) place(QStringLiteral("…"),{},25,false);
        for (int i=hidden;i<n;++i)
            place(displayName(paths.at(i)),paths.at(i),widths.at(i-hidden),heading && i==n-1);
    }
    setFixedWidth(qMin(available,x));
    update();
}

void FolderTrail::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal y=height()*.5;
    for (const int x : arrows) {
        p.setPen(QPen(colors.muted,1.3,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        const qreal cx=x;
        if (heading && hidden>0 && lastWidth<108)
            p.drawPolyline(QPolygonF{{cx-3.5,y-1.6},{cx,y+1.6},{cx+3.5,y-1.6}});
        else p.drawPolyline(QPolygonF{{cx-1.6,y-3.5},{cx+1.6,y},{cx-1.6,y+3.5}});
    }
}
} // namespace inkk
