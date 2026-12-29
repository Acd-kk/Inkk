#include "dialog.h"
#include "appearance.h"

#include <QApplication>
#include <QAbstractTextDocumentLayout>
#include <QBoxLayout>
#include <QFontInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTextBlockFormat>
#include <QTextEdit>
#include <QToolButton>
#include <QWindow>

namespace inkk {
namespace {
constexpr int frame = Dialog::Shadow;
constexpr int padding = 22;

int fontPixels(const QWidget *w)
{
    return w->font().pixelSize() > 0 ? w->font().pixelSize() : QFontInfo(w->font()).pixelSize();
}

QWidget *dialogOwner(QWidget *parent)
{
    auto *owner=parent ? parent->window() : nullptr;
    auto *active=qobject_cast<Dialog *>(QApplication::activeModalWidget());
    for (auto *w=static_cast<QWidget *>(active);w;w=w->parentWidget())
        if (w==owner) return active;
    return owner;
}

// QStyledItemDelegate normally toggles only in the small checkbox area.
// Keep its keyboard and accessibility behavior, but allow a full row click.
class ChecklistDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    bool editorEvent(QEvent *event,QAbstractItemModel *model,const QStyleOptionViewItem &opt,
                     const QModelIndex &index) override
    {
        if (event->type()==QEvent::MouseButtonRelease && index.flags().testFlag(Qt::ItemIsEnabled)
            && index.flags().testFlag(Qt::ItemIsUserCheckable)) {
            auto *mouse=static_cast<QMouseEvent *>(event);
            if (mouse->button()==Qt::LeftButton && opt.rect.contains(mouse->pos())) {
                const bool checked=index.data(Qt::CheckStateRole).toInt()==Qt::Checked;
                return model->setData(index,checked ? Qt::Unchecked : Qt::Checked,Qt::CheckStateRole);
            }
        }
        return QStyledItemDelegate::editorEvent(event,model,opt,index);
    }
};
} // namespace

Dialog::Dialog(QWidget *parent, const QString &title, Kind type)
    : QDialog(dialogOwner(parent),
              (type==Popover ? Qt::Popup : Qt::Dialog) | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint),
      kind(type)
{
    setObjectName("dialog");
    setProperty("inkkDialog",true);
    setWindowTitle(title);
    setAccessibleName(title);
    if (kind!=Popover) setWindowModality(Qt::WindowModal);
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(type==Form);
    if (auto *owner=parentWidget()) {
        setAttribute(Qt::WA_DontShowOnScreen,owner->testAttribute(Qt::WA_DontShowOnScreen));
        setFont(owner->font());
        setPalette(owner->palette());
        for (auto key : {"iconColor","accentColor","menuPalette","dark"})
            setProperty(key,owner->property(key));
    }

    auto *layout=new QVBoxLayout(this);
    layout->setSpacing(0);
    if (isFloatingPanel()) {
        layout->setContentsMargins(frame+16,frame+16,frame+16,frame+15);
    } else {
        layout->setContentsMargins(frame+padding,frame+15,frame+padding,frame+20);
        auto *header=new QHBoxLayout;
        header->setSpacing(10);
        auto *caption=new QLabel(title);
        caption->setObjectName("dialogTitle");
        caption->setTextFormat(Qt::PlainText);
        caption->setWordWrap(true);
        auto heading=font();
        heading.setPixelSize(fontPixels(this)+3);
        heading.setWeight(QFont::DemiBold);
        caption->setFont(heading);
        caption->setMinimumHeight(28);
        header->addWidget(caption,1);
        if (kind!=Busy) {
            auto *close=toolButton(Glyph::Close,tr("关闭"),15);
            close->setObjectName("dialogClose");
            close->setFixedSize(26,26);
            close->setFocusPolicy(Qt::NoFocus);
            header->addWidget(close,0,Qt::AlignTop);
            connect(close,&QToolButton::clicked,this,&Dialog::reject);
        }
        layout->addLayout(header);
        layout->addSpacing(type==Form ? 14 : 6);
    }
    content=new QWidget;
    content->setObjectName("dialogBody");
    layout->addWidget(content,1);
    error=new QLabel;
    error->setTextFormat(Qt::PlainText);
    error->setObjectName("dialogError");
    error->setWordWrap(true);
    error->setContentsMargins(0,8,0,0);
    error->hide();
    layout->addWidget(error);
    actions=new QHBoxLayout;
    actions->setSpacing(8);
    mainActions=new QHBoxLayout;
    mainActions->setSpacing(8);
    mainActions->addStretch();
    actions->addLayout(mainActions,1);
    layout->addLayout(actions);
    if (auto *close=findChild<QToolButton *>("dialogClose")) setGlyph(close,Glyph::Close);

    if (kind!=Form) {
        const int available=screen()->availableGeometry().width();
        const int preferred=(isFloatingPanel() ? 420 : 380)+qMax(0,fontPixels(this)-14)*16;
        setFixedWidth(qMin(available,preferred+2*frame));
    }
}

Dialog::~Dialog()
{
    clearShade();
}

QVBoxLayout *Dialog::column()
{
    if (auto *layout=content->layout()) return qobject_cast<QVBoxLayout *>(layout);
    auto *layout=new QVBoxLayout(content);
    layout->setSpacing(12);
    layout->setContentsMargins(0,0,0,0);
    return layout;
}

void Dialog::addText(const QString &message)
{
    if (message.isEmpty()) return;
    // Filenames, OS errors and provider messages are untrusted plain text.
    // Allow copying and break long paths without widening the dialog.
    auto *detail=new QTextEdit(content);
    detail->setObjectName("dialogText");
    detail->setReadOnly(true);
    detail->setFocusPolicy(Qt::ClickFocus);
    detail->setTabChangesFocus(true);
    detail->setFrameShape(QFrame::NoFrame);
    detail->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // Don't reserve scrollbar space while measuring a paragraph that may
    // already fit at full width. Doing so can force one extra line to wrap.
    detail->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *doc=new QTextDocument(detail);
    doc->setDefaultFont(font());
    doc->setDocumentMargin(0);
    doc->documentLayout()->setPaintDevice(detail->viewport());
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    doc->setDefaultTextOption(option);
    doc->setPlainText(message);
    detail->setAccessibleName(message);
    setAccessibleDescription(message);
    QTextCursor cursor(doc);
    cursor.select(QTextCursor::Document);
    QTextBlockFormat lines;
    lines.setLineHeight(124,QTextBlockFormat::ProportionalHeight);
    cursor.mergeBlockFormat(lines);
    // Measure before attaching the editor. Its hidden viewport still has
    // the Qt placeholder width and would reserve several extra lines.
    doc->setTextWidth(width()-2*(frame+padding)-1);
    const int ideal=qCeil(doc->size().height())+2;
    const int limit=qMin(225,screen()->availableGeometry().height()/3);
    detail->setDocument(doc);
    detail->setFixedHeight(qMin(ideal,limit));
    if (ideal>limit) detail->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    column()->addWidget(detail);
}

QListWidget *Dialog::addChecklist(const QString &name)
{
    auto *list=new QListWidget(content);
    list->setObjectName("changedNotes");
    list->setAccessibleName(name);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setTextElideMode(Qt::ElideMiddle);
    list->setUniformItemSizes(true);
    list->setItemDelegate(new ChecklistDelegate(list));
    list->viewport()->setCursor(Qt::PointingHandCursor);
    column()->addWidget(list);
    return list;
}

void Dialog::setError(const QString &message)
{
    if (error->text()==message) return;
    error->setText(message);
    error->setVisible(!message.isEmpty());
    auto *detail=content->findChild<QTextEdit *>("dialogText");
    setAccessibleDescription(message.isEmpty() && detail ? detail->toPlainText() : message);
    if (isVisible()) {
        if (kind!=Form) adjustSize();
        fitContent();
    }
}

void Dialog::adjustToContent()
{
    adjustSize();
    if (isVisible()) fitContent();
}

void Dialog::setPanelSize(QSize size,QListView *rows)
{
    const auto bounds=(parentWidget() ? parentWidget()->screen() : screen())->availableGeometry();
    const auto windowSize=(size+QSize(2*frame,2*frame)).boundedTo(bounds.size());
    setFixedWidth(windowSize.width());
    resize(windowSize);
    if (!rows || !rows->model() || !rows->model()->rowCount()) return;
    // Finish the initial view on a complete row. Keep the window still
    // when later typing, filtering or scrolling changes the results.
    ensurePolished();
    layout()->activate();
    content->layout()->activate();
    const int available=rows->height()-2*rows->frameWidth();
    int used=0;
    for (int i=0;i<rows->model()->rowCount();++i) {
        const int row=rows->sizeHintForRow(i);
        if (used+row>available) {
            if (used>0) resize(width(),height()-(available-used));
            break;
        }
        used+=row;
    }
}

void Dialog::placeAtCursor(QTextEdit *editor)
{
    ensurePolished();
    fitContent();
    const auto cursor=editor->cursorRect();
    const auto below=editor->viewport()->mapToGlobal(cursor.bottomLeft()+QPoint(0,6));
    const auto area=editor->screen()->availableGeometry().adjusted(6,6,-6,-6);
    const auto panel=size()-QSize(2*frame,2*frame);
    const int y=below.y()+panel.height()>area.bottom()
        ? below.y()-cursor.height()-12-panel.height() : below.y();
    move(qBound(area.left(),below.x(),qMax(area.left(),area.right()+1-panel.width()))-frame,
         qBound(area.top(),y,qMax(area.top(),area.bottom()+1-panel.height()))-frame);
}

QProgressBar *Dialog::addProgress(bool determinate)
{
    auto *bar=new QProgressBar;
    bar->setFixedHeight(4);
    bar->setTextVisible(false);
    bar->setRange(0,determinate ? 100 : 0);
    bar->setAccessibleName(windowTitle());
    column()->addWidget(bar);
    return bar;
}

QPushButton *Dialog::addButton(Role role, const QString &label)
{
    static constexpr const char *names[]={"dialogPrimary","dialogCancel","dialogDiscard","dialogDanger","dialogExtra"};
    auto *button=new QPushButton(label.isEmpty() ? (role==Cancel ? tr("取消") : tr("确定")) : label,this);
    button->setObjectName(names[role]);
    button->setAutoDefault(false);
    button->setMinimumHeight(qMax(32,fontPixels(this)+17));
    button->setMinimumWidth(role==Discard || role==Extra ? 0 : 72);
    button->setCursor(Qt::PointingHandCursor);
    actions->setContentsMargins(0,kind==Prompt ? 22 : 16,0,0);
    if (role==Discard || role==Extra) actions->insertWidget(0,button,0,Qt::AlignLeft);
    else mainActions->addWidget(button);
    if (role==Cancel) connect(button,&QPushButton::clicked,this,&Dialog::reject);
    if (role==Primary || (role==Cancel && !findChild<QPushButton *>("dialogPrimary"))) {
        button->setDefault(true);
        if (kind==Prompt) button->setFocus();
    }
    return button;
}

QPushButton *Dialog::acceptButton(const QString &label)
{
    auto *button=addButton(Primary,label);
    connect(button,&QPushButton::clicked,this,&QDialog::accept);
    return button;
}

void Dialog::message(QWidget *parent, const QString &title, const QString &detail)
{
    Dialog box(parent,title,Prompt);
    box.setObjectName("messageDialog");
    box.addText(detail);
    box.acceptButton();
    box.exec();
}

bool Dialog::confirm(QWidget *parent, const QString &title, const QString &detail, const QString &action)
{
    Dialog box(parent,title,Prompt);
    box.setObjectName("confirmDialog");
    box.addText(detail);
    box.addButton(Cancel);
    auto *confirm=box.addButton(Danger,action);
    connect(confirm,&QPushButton::clicked,&box,&QDialog::accept);
    return box.exec()==Accepted;
}

void Dialog::reject()
{
    if (kind!=Busy) QDialog::reject();
}

void Dialog::keyPressEvent(QKeyEvent *event)
{
    if (event->key()==Qt::Key_Return || event->key()==Qt::Key_Enter) {
        // Keyboard navigation must activate the focused button, without
        // changing an action's appearance or making deletion the default.
        if (auto *button=qobject_cast<QPushButton *>(focusWidget())) {
            if (!event->isAutoRepeat()) button->click();
            return;
        }
    }
    QDialog::keyPressEvent(event);
}

void Dialog::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(),Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setRenderHint(QPainter::Antialiasing);
    const auto colors=property("menuPalette").value<QPalette>();
    const bool dark=property("dark").toBool();
    const QRectF panel=QRectF(rect()).adjusted(frame,frame,-frame,-frame);
    const int radius=kind==Popover ? 7 : 10;
    const int spread=kind==Popover ? 8 : 12;
    const int offset=kind==Popover ? 2 : 4;
    p.setPen(Qt::NoPen);
    for (int i=spread;i>0;--i) {
        p.setBrush(QColor(0,0,0,qRound((spread+1-i)*(dark ? 1.4 : .58))));
        p.drawRoundedRect(panel.adjusted(-i,offset-i,i,offset+i),radius+i,radius+i);
    }
    p.setPen(QPen(colors.color(QPalette::Midlight),0));
    p.setBrush(colors.window());
    p.drawRoundedRect(panel,radius,radius);
}

void Dialog::position(bool centerOnOwner)
{
    auto *owner=parentWidget();
    auto *target=owner ? owner->screen() : screen();
    const auto area=target->availableGeometry();
    const auto center=owner && owner->isVisible() ? owner->frameGeometry().center() : area.center();
    const auto ideal=centerOnOwner ? center-rect().center() : pos();
    move(qBound(area.left(),ideal.x(),qMax(area.left(),area.right()+1-width())),
         qBound(area.top(),ideal.y(),qMax(area.top(),area.bottom()+1-height())));
}

void Dialog::fitContent(bool center)
{
    auto *target=parentWidget() ? parentWidget()->screen() : screen();
    const auto area=target->availableGeometry().size();
    auto *outer=qobject_cast<QVBoxLayout *>(layout());
    outer->activate();
    // A long translated action can require a second row on a small screen.
    // Keep cancel/save together and the destructive action separate.
    const int room=qMin(width(),area.width())-outer->contentsMargins().left()-outer->contentsMargins().right();
    // A button's explicit 72 px minimum can be narrower than its label.
    // Compare the preferred widths after polishing with the actual font.
    if (actions->sizeHint().width()>room) {
        actions->setDirection(QBoxLayout::TopToBottom);
        if (mainActions->sizeHint().width()>room)
            mainActions->setDirection(QBoxLayout::TopToBottom);
        outer->activate();
    }
    if (kind==Form && content->parentWidget()==this &&
        (minimumSizeHint().height()>area.height() || minimumSizeHint().width()>area.width())) {
        // On a small display only the fields scroll. Keep the title, errors
        // and action buttons reachable at the current interface font size.
        const int index=outer->indexOf(content);
        outer->removeWidget(content);
        auto *scroll=new QScrollArea;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setWidget(content);
        outer->insertWidget(index,scroll,1);
        scroll->show();
        outer->activate();
    }
    if (kind==Form && minimumWidth()>area.width()) setMinimumWidth(area.width());
    if (kind==Prompt && minimumSizeHint().height()>area.height()) {
        if (auto *detail=content->findChild<QTextEdit *>("dialogText")) {
            const int excess=minimumSizeHint().height()-area.height();
            detail->setFixedHeight(qMax(fontMetrics().height()+6,detail->height()-excess));
            detail->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            content->layout()->activate();
            outer->activate();
        }
    }
    const auto wanted=kind==Form || isFloatingPanel() || !hasHeightForWidth()
        ? size() : QSize(width(),heightForWidth(width()));
    resize(wanted.expandedTo(minimumSizeHint()).boundedTo(area));
    if (!isFloatingPanel()) position(center);
}

void Dialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    if (auto *owner=parentWidget(); !isFloatingPanel() && owner && owner->isVisible() && !shade) {
        shade=new QWidget(owner);
        shade->setObjectName("dialogShade");
        shade->setAttribute(Qt::WA_StyledBackground);
        shade->setFocusPolicy(Qt::NoFocus);
        const int inset=owner->property("inkkDialog").toBool() ? frame : 0;
        shade->setGeometry(owner->rect().adjusted(inset,inset,-inset,-inset));
        shade->show();
        shade->raise();
        owner->installEventFilter(this);
    }
    fitContent(true);
    if (kind==Prompt && !focusWidget()) {
        for (auto *button:findChildren<QPushButton *>()) {
            if (button->isDefault()) { button->setFocus(); break; }
        }
    }
}

void Dialog::clearShade()
{
    if (shade) {
        shade->parentWidget()->removeEventFilter(this);
        delete shade.data();
    }
}

void Dialog::hideEvent(QHideEvent *event)
{
    clearShade();
    QDialog::hideEvent(event);
}

bool Dialog::eventFilter(QObject *owner, QEvent *event)
{
    if (shade && owner==parentWidget() && event->type()==QEvent::Resize) {
        const int inset=owner->property("inkkDialog").toBool() ? frame : 0;
        shade->setGeometry(parentWidget()->rect().adjusted(inset,inset,-inset,-inset));
    }
    return QDialog::eventFilter(owner,event);
}

Qt::Edges Dialog::edgesAt(QPoint p) const
{
    Qt::Edges sides;
    if (kind!=Form) return sides;
    if (p.x()<=frame+4) sides|=Qt::LeftEdge;
    else if (p.x()>=width()-frame-4) sides|=Qt::RightEdge;
    if (p.y()<=frame+4) sides|=Qt::TopEdge;
    else if (p.y()>=height()-frame-4) sides|=Qt::BottomEdge;
    return sides;
}

void Dialog::mousePressEvent(QMouseEvent *event)
{
    if (event->button()==Qt::LeftButton && windowHandle()) {
        auto sides=edgesAt(event->pos());
        if (sides && windowHandle()->startSystemResize(sides)) return;
        if (!isFloatingPanel() && event->position().y()<layout()->contentsMargins().top()+30
            && windowHandle()->startSystemMove()) return;
    }
    QDialog::mousePressEvent(event);
}

void Dialog::mouseMoveEvent(QMouseEvent *event)
{
    const auto edges=edgesAt(event->pos());
    if (!edges) unsetCursor();
    else if (edges==Qt::LeftEdge || edges==Qt::RightEdge) setCursor(Qt::SizeHorCursor);
    else if (edges==Qt::TopEdge || edges==Qt::BottomEdge) setCursor(Qt::SizeVerCursor);
    else if (edges==(Qt::TopEdge|Qt::LeftEdge) || edges==(Qt::BottomEdge|Qt::RightEdge)) setCursor(Qt::SizeFDiagCursor);
    else setCursor(Qt::SizeBDiagCursor);
    QDialog::mouseMoveEvent(event);
}
} // namespace inkk
