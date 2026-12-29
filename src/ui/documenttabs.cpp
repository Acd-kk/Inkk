#include "documenttabs.h"
#include "appearance.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QStyleOptionTab>
#include <QStylePainter>
#include <QTabBar>
#include <QToolButton>
#include <QWheelEvent>

namespace inkk {
namespace {

class TabListButton final : public QToolButton
{
public:
    explicit TabListButton(const QString &label)
    {
        setObjectName("allTabs");
        setToolTip(label);
        setAccessibleName(label);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setIconSize({14,14});
        setFixedSize(38,28);
        setGlyph(this,Glyph::Down);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        if (toolButtonStyle()==Qt::ToolButtonIconOnly) return QToolButton::paintEvent(event);
        QStyleOptionToolButton option;
        initStyleOption(&option);
        QStylePainter p(this);
        // Align the total with the disclosure arrow, away from the + button.
        option.text.clear();
        option.icon={};
        p.drawComplexControl(QStyle::CC_ToolButton,option);
        const int cut=width()-iconSize().width();
        p.setPen(option.palette.color(QPalette::ButtonText));
        p.drawText(QRect(0,0,cut-1,height()),Qt::AlignRight|Qt::AlignVCenter,text());
        icon().paint(&p,QRect(cut,0,iconSize().width(),height()));
    }
};

class TabCloseButton final : public QToolButton
{
public:
    explicit TabCloseButton(const QString &label)
    {
        setObjectName("tabClose");
        setAccessibleName(label);
        setToolTip(label);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setIconSize({14,14});
        setFixedSize(24,24);
    }

    QString stem, folder;
    QColor previewColor;
    void reveal(bool show)
    {
        if (showClose==show) return;
        showClose=show;
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        if (underMouse() || hasFocus() || isDown()) {
            QToolButton::paintEvent(event);
        } else if (property("dirty").toBool()) {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            p.setBrush(window()->property("accentColor").value<QColor>());
            p.drawEllipse(QRectF(rect()).center(),3.5,3.5);
        } else if (showClose) {
            QToolButton::paintEvent(event);
        }
    }

private:
    bool showClose = false;
};

class DocumentBar final : public QTabBar
{
public:
    int slotWidth = 150;

    QSize tabSizeHint(int) const override { return {slotWidth,height()}; }
    QSize minimumTabSizeHint(int i) const override { return tabSizeHint(i); }

    void refreshButtons()
    {
        // Moving across a long strip should only repaint the two affected tabs.
        const auto button=[this](int i) {
            return i<0 ? nullptr : static_cast<TabCloseButton *>(tabButton(i,RightSide));
        };
        const int index=currentIndex();
        auto *current=index>=0 && parentWidget()->rect().contains(tabRect(index).translated(pos()))
            ? button(index) : nullptr;
        auto *hover=underMouse() ? button(tabAt(mapFromGlobal(QCursor::pos()))) : nullptr;
        if (focused && focused!=current) focused->setFocusPolicy(Qt::NoFocus);
        for (auto *previous : {focused.data(),hovered.data()})
            if (previous && previous!=current && previous!=hover) previous->reveal(false);
        if (current && current!=focused) current->setFocusPolicy(Qt::TabFocus);
        if (current) current->reveal(true);
        if (hover) hover->reveal(true);
        focused=current;
        hovered=hover;
    }

protected:
    void initStyleOption(QStyleOptionTab *option,int index) const override
    {
        QTabBar::initStyleOption(option,index);
        // The bar spans all documents, but only a handful of slots intersect
        // the viewport. Avoid measuring and eliding offscreen labels.
        if (parentWidget() && !parentWidget()->rect().intersects(option->rect.translated(pos()))) return;
        auto name=tabText(index);
        const int room=qMax(1,option->rect.width()-49-(option->icon.isNull() ? 0 : 19));
        const auto &fm=option->fontMetrics;
        const auto width=[&](const QString &text){return fm.size(Qt::TextShowMnemonic,text).width();};
        if (width(name)>room) {
            const auto *button=static_cast<TabCloseButton *>(tabButton(index,RightSide));
            if (button && !button->folder.isEmpty()) {
                // Middle elision could make frontend/src and backend/src look
                // identical. Reserve space for the distinguishing directory.
                const int space=qMax(1,room-width("·"));
                const auto dir=fm.elidedText(button->folder,Qt::ElideRight,
                                             qMax(space/2,space-width(button->stem)),Qt::TextShowMnemonic);
                name=fm.elidedText(button->stem,Qt::ElideRight,space-width(dir),Qt::TextShowMnemonic)+"·"+dir;
            } else if (name.endsWith(".md",Qt::CaseInsensitive) && name.size()>3) {
                name.chop(3);
            }
        }
        option->text=fm.elidedText(name,Qt::ElideMiddle,room,Qt::TextShowMnemonic);
    }

    bool event(QEvent *e) override
    {
        const auto result=QTabBar::event(e);
        if (e->type()==QEvent::HoverMove || e->type()==QEvent::Enter || e->type()==QEvent::Leave)
            refreshButtons();
        return result;
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button()!=Qt::MiddleButton) return QTabBar::mousePressEvent(event);
        const int index=tabAt(event->pos());
        middle=index>=0 ? tabButton(index,RightSide) : nullptr;
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button()!=Qt::MiddleButton) return QTabBar::mouseReleaseEvent(event);
        const int index=tabAt(event->pos());
        const bool same=index>=0 && middle && middle==tabButton(index,RightSide);
        middle.clear();
        event->accept();
        if (same) emit tabCloseRequested(index);
    }

private:
    QPointer<TabCloseButton> focused,hovered;
    QPointer<QWidget> middle;
};

} // namespace

TabStrip::TabStrip(int height, const QString &newLabel, const QString &listLabel)
    : bar(new DocumentBar), add(toolButton(Glyph::Plus,newLabel,17)),
      list(new TabListButton(listLabel)), clip(new QWidget(this))
{
    setObjectName("tabs");
    setFixedHeight(height);
    setMinimumWidth(172);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    clip->setObjectName("tabViewport");
    bar->setParent(clip);
    bar->setFixedHeight(height);
    bar->setFocusPolicy(Qt::NoFocus);
    bar->setObjectName("notebooks");
    bar->setAttribute(Qt::WA_Hover);
    bar->setDrawBase(false);
    bar->setMovable(true);
    bar->setExpanding(false);
    bar->setElideMode(Qt::ElideNone);
    bar->setIconSize({15,15});
    bar->setUsesScrollButtons(false);
    bar->setContextMenuPolicy(Qt::CustomContextMenu);
    bar->installEventFilter(this);
    add->setObjectName("newTab");
    add->setParent(this);
    add->setFixedSize(26,28);
    list->setParent(this);
    list->hide();
    connect(bar,&QTabBar::currentChanged,this,[this]{arrange(true);});
}

void TabStrip::addDocument(const QString &id, const QString &title, const QString &closeLabel)
{
    const QSignalBlocker block(bar);
    const int index=bar->addTab(QString(title).replace("&","&&"));
    bar->setTabData(index,id);
    auto *close=new TabCloseButton(closeLabel);
    bar->setTabButton(index,QTabBar::RightSide,close);
    setGlyph(close,Glyph::Close);
    connect(close,&QToolButton::clicked,this,[this,close] {
        const int index=bar->tabAt(close->geometry().center());
        if (index>=0 && bar->tabButton(index,QTabBar::RightSide)==close)
            emit bar->tabCloseRequested(index);
    });
}

void TabStrip::updateDocument(int index, QString title, const QString &folder, const QString &hint,
                              bool dirty, const QColor &previewColor)
{
    auto *close=static_cast<TabCloseButton *>(bar->tabButton(index,QTabBar::RightSide));
    if (!close) return;
    if (!folder.isEmpty()) {
        const int dot=title.lastIndexOf('.');
        close->stem=(dot>0 ? title.left(dot) : title).replace("&","&&");
        close->folder=QString(folder).replace("&","&&");
        if (title.endsWith(".md",Qt::CaseInsensitive) && title.size()>3) title.chop(3);
        title+=" · "+folder;
    } else {
        close->folder.clear();
        close->stem.clear();
    }
    const auto escaped=QString(title).replace("&","&&");
    if (bar->tabText(index)!=escaped) bar->setTabText(index,escaped);
    if (close->previewColor!=previewColor) {
        close->previewColor=previewColor;
        bar->setTabIcon(index,previewColor.isValid() ? icon(Glyph::Eye,previewColor,15) : QIcon{});
    }
    if (bar->tabToolTip(index)!=hint) {
        bar->setTabToolTip(index,hint);
        bar->setAccessibleTabName(index,hint);
    }
    const QString accessible=close->toolTip()+" "+title;
    if (close->accessibleName()!=accessible) close->setAccessibleName(accessible);
    if (close->property("dirty").toBool()!=dirty) {
        close->setProperty("dirty",dirty);
        close->update();
    }
}

void TabStrip::removeDocument(int index)
{
    const QSignalBlocker block(bar);
    if (index<first) --first;
    bar->removeTab(index);
}

void TabStrip::arrange(bool revealCurrent)
{
    // Keep each close target in the same slot after a removal, including
    // when the last hidden tab comes into view. Only resizing changes slots.
    auto *documents=static_cast<DocumentBar *>(bar);
    const int room=qMax(102,width()-add->width()-list->width()-2);
    const int preferred=qBound(136,bar->fontMetrics().height()*4+78,188);
    capacity=qMax(room>=204 ? 2 : 1,qRound(double(room)/preferred));
    int slot=qBound(102,room/capacity,202);
    if (bar->count()==1) {
        // One title continues the breadcrumb. Fit its name and close button
        // together instead of centring a short name in a multi-tab slot.
        const int text=bar->fontMetrics().size(Qt::TextShowMnemonic,bar->tabText(0)).width();
        const int wanted=text+53+(bar->tabIcon(0).isNull() ? 0 : 19);
        slot=qBound(76,wanted,qMin(320,room));
    }
    documents->slotWidth=slot;
    const int visible=qMin(capacity,bar->count())*slot;
    clip->setGeometry(0,0,visible,height());
    bar->resize(bar->count()*slot,height());
    const int inset=(height()-add->height())/2;
    add->move(visible+2,inset);
    list->move(visible+2+add->width(),inset);
    const bool overflow=bar->count()>capacity;
    const auto total=QString::number(bar->count());
    list->setToolButtonStyle(overflow ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
    if (list->text()!=total) {
        list->setText(total);
        list->setToolTip(list->accessibleName()+" ("+total+")");
    }
    list->setVisible(bar->count()>1);
    const int index=bar->currentIndex();
    const QString id=bar->tabData(index).toString();
    if (revealCurrent || id!=visibleDocument) {
        visibleDocument=id;
        if (index<first) first=index;
        if (index>=first+capacity) first=index-capacity+1;
    }
    shift(0);
}

void TabStrip::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    arrange(true);
}

bool TabStrip::eventFilter(QObject *obj,QEvent *event)
{
    if (obj==bar && event->type()==QEvent::Wheel) {
        const auto *wheel=static_cast<QWheelEvent *>(event);
        const bool pixels=!wheel->pixelDelta().isNull();
        const auto delta=pixels ? wheel->pixelDelta() : wheel->angleDelta();
        const bool across=qAbs(delta.x())>qAbs(delta.y());
        const int amount=across ? delta.x() : delta.y();
        const int unit=pixels ? 54 : 120;
        // A touchpad gesture and a wheel notch use different units. Carrying
        // a partial notch across devices or axes can skip several tabs.
        if (wheel->phase()==Qt::ScrollBegin || unit!=previousUnit ||
            across!=horizontal || amount*remainder<0) remainder=0;
        previousUnit=unit;
        horizontal=across;
        remainder+=amount;
        if (const int steps=remainder/unit) shift(-steps);
        remainder%=unit;
        event->accept();
        return true;
    }
    if (obj==bar && event->type()==QEvent::MouseButtonPress) {
        dragOrigin=static_cast<QMouseEvent *>(event)->globalPosition().toPoint();
        dragStep.invalidate();
    }
    if (obj==bar && event->type()==QEvent::MouseMove && bar->count()>capacity) {
        const auto *mouse=static_cast<QMouseEvent *>(event);
        if (mouse->buttons().testFlag(Qt::LeftButton) &&
            (mouse->globalPosition().toPoint()-dragOrigin).manhattanLength()>=QApplication::startDragDistance()) {
            const int x=mouse->pos().x()+bar->x();
            if ((x<15 || x>clip->width()-15) && (!dragStep.isValid() || dragStep.elapsed()>150)) {
                shift(x<15 ? -1 : 1);
                dragStep.start();
            }
        }
    }
    return QWidget::eventFilter(obj,event);
}

void TabStrip::shift(int steps)
{
    first=qBound(0,first+steps,qMax(0,bar->count()-capacity));
    auto *documents=static_cast<DocumentBar *>(bar);
    bar->move(-first*documents->slotWidth,0);
    documents->refreshButtons();
}

} // namespace inkk
