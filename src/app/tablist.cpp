#include "mainwindow.h"
#include "editor/markdowneditor.h"
#include "ui/appearance.h"
#include "ui/dialog.h"
#include "ui/documenttabs.h"

#include <QAction>
#include <QDir>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QScrollBar>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWindow>
#include <algorithm>
#include <functional>

namespace inkk {
namespace {

enum TabRole { Identity=Qt::UserRole, Directory, Dirty, Current, Duplicate };

QRect closeRect(const QRect &row)
{
    return {row.right()-28,row.center().y()-12,24,24};
}

class TabRow final : public QStyledItemDelegate
{
    const QPalette colors;
    const QIcon checkIcon,closeIcon;
    QWidget *const viewport;

public:
    TabRow(QListWidget *parent,const QPalette &palette)
        : QStyledItemDelegate(parent), colors(palette),
          checkIcon(icon(Glyph::Check,colors.link().color(),15)),
          closeIcon(icon(Glyph::Close,colors.mid().color(),14)), viewport(parent->viewport()) {}

    void paint(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override
    {
        const bool active=index.data(Current).toBool();
        const bool selected=option.state.testFlag(QStyle::State_Selected);
        const bool hover=option.state.testFlag(QStyle::State_MouseOver);
        const auto bounds=option.rect.adjusted(0,1,0,-1);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        if (selected || hover) {
            p->setBrush(selected ? colors.highlight() : colors.button());
            p->drawRoundedRect(bounds,5,5);
        }
        const auto mark=colors.link().color();
        if (active) checkIcon.paint(p,7,bounds.center().y()-7,15,15);
        const auto target=closeRect(option.rect);
        if (!index.data(Identity).isValid()) {
            p->setPen(colors.mid().color());
            p->drawText(bounds,Qt::AlignCenter,index.data().toString());
            p->restore();
            return;
        }
        if (index.data(Dirty).toBool() && !hover) {
            p->setBrush(mark);
            p->drawEllipse(QRectF(target).center(),3.5,3.5);
        } else {
            const auto pos=viewport->mapFromGlobal(QCursor::pos());
            if (hover && target.contains(pos)) {
                p->setBrush(colors.midlight());
                p->drawRoundedRect(target,4,4);
            }
            closeIcon.paint(p,target.adjusted(5,5,-5,-5));
        }
        auto label=bounds.adjusted(28,0,-36,0);
        const auto path=index.data(Directory).toString();
        const int maxTitle=path.isEmpty() ? label.width() : label.width()*2/3;
        const auto text=option.fontMetrics.elidedText(index.data().toString(),Qt::ElideMiddle,maxTitle);
        p->setFont(option.font);
        p->setPen(active ? mark : colors.text().color());
        p->drawText(label,Qt::AlignLeft|Qt::AlignVCenter,text);
        if (!path.isEmpty()) {
            label.setLeft(label.left()+option.fontMetrics.horizontalAdvance(text)+12);
            auto font=option.font;
            font.setPixelSize(qMax(11,font.pixelSize()-2));
            p->setFont(font);
            p->setPen(colors.mid().color());
            // tabFolders keeps only the shortest unique suffix. Its first
            // folder is the one that distinguishes multiple copies.
            const auto mode=index.data(Duplicate).toBool() ? Qt::ElideRight : Qt::ElideMiddle;
            p->drawText(label,Qt::AlignLeft|Qt::AlignVCenter,p->fontMetrics().elidedText(path,mode,label.width()));
        }
        p->restore();
    }
};

class TabRows final : public QListWidget
{
public:
    std::function<void()> closeCurrent;
    QToolButton *trigger=nullptr;
    bool selecting=false;
    int rangeAnchor=-1;

    void toggleAll()
    {
        if (!count() || !item(0)->data(Identity).isValid()) return;
        const int row=qMax(currentRow(),0);
        selecting=!(selecting && selectedItems().size()==count());
        rangeAnchor=-1;
        if (selecting) selectAll();
        else setCurrentRow(row,QItemSelectionModel::ClearAndSelect);
    }

    void navigate(int step,bool extend)
    {
        if (!count() || !item(0)->data(Identity).isValid()) return;
        selecting=extend;
        if (!extend) {
            rangeAnchor=-1;
            const int next=qAbs(step)==1 ? (currentRow()+step+count())%count()
                                         : qBound(0,currentRow()+step,count()-1);
            setCurrentRow(next,QItemSelectionModel::ClearAndSelect);
            scrollToItem(currentItem());
            return;
        }
        if (rangeAnchor<0) rangeAnchor=qMax(0,currentRow());
        const int next=qBound(0,currentRow()+step,count()-1);
        const QItemSelection range(model()->index(qMin(rangeAnchor,next),0),
                                   model()->index(qMax(rangeAnchor,next),0));
        selectionModel()->select(range,QItemSelectionModel::ClearAndSelect);
        setCurrentRow(next,QItemSelectionModel::NoUpdate);
        scrollToItem(currentItem());
    }

    bool eventFilter(QObject *watched,QEvent *event) override
    {
        if ((watched==window() || watched==window()->windowHandle()) &&
            (event->type()==QEvent::MouseButtonPress || event->type()==QEvent::MouseButtonDblClick)) {
            auto *mouse=static_cast<QMouseEvent *>(event);
            const auto pos=mouse->globalPosition().toPoint();
            if (trigger->isVisible() && trigger->rect().contains(trigger->mapFromGlobal(pos))) {
                window()->setAttribute(Qt::WA_NoMouseReplay);
                window()->close();
                return true;
            }
            const int s=Dialog::Shadow;
            if (watched==window() && !window()->rect().adjusted(s,s,-s,-s).contains(mouse->pos())) {
                window()->close();
                return true;
            }
        }
        return QListWidget::eventFilter(watched,event);
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        rangeAnchor=-1;
        const auto index=indexAt(event->pos());
        pressed=QPersistentModelIndex();
        if (index.isValid() && (event->button()==Qt::MiddleButton ||
            (event->button()==Qt::LeftButton && closeRect(visualRect(index)).contains(event->pos())))) {
            pressed=index;
            pressedButton=event->button();
            selecting=false;
            setCurrentRow(index.row(),QItemSelectionModel::ClearAndSelect);
            event->accept();
            return;
        }
        if (event->button()!=Qt::LeftButton) return;
        // A preselected search result is only the keyboard cursor. The first
        // Ctrl-click must never silently include it in a batch close.
        const auto mods=event->modifiers();
        if (!selecting && mods.testFlag(Qt::ControlModifier)) clearSelection();
        selecting=mods.testAnyFlags(Qt::ControlModifier|Qt::ShiftModifier);
        QListWidget::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!pressed.isValid()) return QListWidget::mouseReleaseEvent(event);
        const bool match=event->button()==pressedButton && pressed==indexAt(event->pos()) &&
            (event->button()==Qt::MiddleButton ||
            closeRect(visualRect(pressed)).contains(event->pos()));
        pressed=QPersistentModelIndex();
        event->accept();
        if (match) closeCurrent();
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override { mousePressEvent(event); }

private:
    QPersistentModelIndex pressed;
    Qt::MouseButton pressedButton=Qt::NoButton;
};

} // namespace

void MainWindow::showTabList()
{
    if (browsing()) focusWriting();
    auto *trigger=tabStrip->list;
    if (notes.size()<2) return;
    if (auto *old=findChild<Dialog *>("tabList"); old && old->isVisible()) {
        old->reject();
        return;
    }
    editor->finishCell();
    auto *box=new Dialog(this,tr("所有标签页"),Dialog::Popover);
    box->setObjectName("tabList");
    box->setAttribute(Qt::WA_DeleteOnClose);
    constexpr int shadow=Dialog::Shadow;
    constexpr int margin=shadow+6;
    box->layout()->setContentsMargins(margin,margin,margin,margin);
    auto *column=box->column();
    column->setSpacing(4);
    const int rowHeight=qMax(34,fontMetrics().height()+12);
    auto *header=new QHBoxLayout;
    header->setContentsMargins(7,0,7,0);
    auto *glass=new QLabel;
    glass->setPixmap(icon(Glyph::Search,style.colors.subtle,16).pixmap({16,16},devicePixelRatioF()));
    header->addWidget(glass);
    auto *filter=new QLineEdit;
    filter->setObjectName("tabSearch");
    filter->setPlaceholderText(tr("搜索已打开的文件"));
    filter->setAccessibleName(filter->placeholderText());
    filter->setClearButtonEnabled(true);
    filter->setMinimumWidth(48);
    filter->setFixedHeight(rowHeight);
    header->addWidget(filter,1);
    auto *count=new QLabel;
    count->setObjectName("tabCount");
    header->addWidget(count);
    auto *closeSelected=new QToolButton;
    closeSelected->setObjectName("closeSelectedTabs");
    closeSelected->setToolButtonStyle(Qt::ToolButtonTextOnly);
    closeSelected->setFocusPolicy(Qt::NoFocus);
    closeSelected->setCursor(Qt::PointingHandCursor);
    closeSelected->setFixedHeight(rowHeight-4);
    closeSelected->hide();
    header->addWidget(closeSelected);
    const auto closeKey=action["close"]->shortcut();
    const QKeySequence selectKey("Ctrl+Shift+A");
    const bool canSelectByKey=selectKey.matches(closeKey)==QKeySequence::NoMatch;
    const auto selectHint=tr("全选匹配的标签页");
    const auto clearHint=tr("取消多选");
    auto *select=toolButton(Glyph::Task,selectHint,16);
    select->setObjectName("selectMatchingTabs");
    select->setFixedSize(26,rowHeight-4);
    select->setFocusPolicy(Qt::NoFocus);
    header->addWidget(select);
    const auto selectIcon=icon(Glyph::Task,style.colors.subtle,16);
    const auto clearIcon=icon(Glyph::Task,style.colors.accent,16);
    select->setIcon(selectIcon);
    column->addLayout(header);
    auto *line=new QFrame;
    line->setObjectName("tabMenuLine");
    line->setFixedHeight(1);
    column->addWidget(line);
    auto *rows=new TabRows;
    rows->trigger=trigger;
    rows->setObjectName("openTabs");
    rows->setAccessibleName(tr("所有标签页"));
    rows->setItemDelegate(new TabRow(rows,box->property("menuPalette").value<QPalette>()));
    rows->setMouseTracking(true);
    rows->viewport()->setCursor(Qt::PointingHandCursor);
    rows->setFocusPolicy(Qt::NoFocus);
    rows->setSelectionMode(QAbstractItemView::ExtendedSelection);
    rows->setUniformItemSizes(true);
    rows->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    rows->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    column->addWidget(rows,1);
    auto updateSelection=[=] {
        const int size=rows->selectedItems().size();
        const bool group=rows->selecting && size>0;
        closeSelected->setVisible(group);
        count->setVisible(!group);
        if (group) closeSelected->setText(tr("关闭所选 (%1)").arg(size));
        const bool all=group && size==rows->count();
        select->setAccessibleName(all ? clearHint : selectHint);
        const auto keys=canSelectByKey ? "\t"+selectKey.toString(QKeySequence::NativeText) : QString{};
        select->setToolTip(select->accessibleName()+keys);
        select->setIcon(all ? clearIcon : selectIcon);
    };
    connect(rows,&QListWidget::itemSelectionChanged,box,updateSelection);
    auto toggle=[rows,updateSelection] {
        rows->toggleAll();
        updateSelection();
    };
    connect(select,&QToolButton::clicked,box,toggle);
    if (canSelectByKey) new QShortcut(selectKey,box,toggle);
    // The command palette also works in distraction-free mode, where
    // the entire title bar and its normal popup anchor are hidden.
    const auto area=screen()->availableGeometry().adjusted(4,4,-4,-4);
    const int width=qMin(area.width(),qBound(310,fontMetrics().height()*17+30,408));
    const QRect anchor=trigger->isVisible() ? QRect(trigger->mapToGlobal(QPoint()),trigger->size())
        : QRect(mapToGlobal(QPoint((this->width()-width)/2,16)),QSize(width,1));
    const int overhead=rowHeight+21;
    const int below=area.bottom()-anchor.bottom()-6;
    const bool down=below>=overhead+4*rowHeight || below>=anchor.top()-area.top();
    const int space=down ? below : anchor.top()-area.top()-6;
    const int capacity=qBound(1,(space-overhead)/rowHeight,9);
    const int x=qBound(area.left(),anchor.right()-width+1,area.right()-width+1);

    auto populate=[this,box,rows,filter,count,select,rowHeight,anchor,down,width,overhead,capacity,x](int preferred=-1) {
        const auto key=filter->text().trimmed();
        const auto parts=QDir::fromNativeSeparators(key).split(' ',Qt::SkipEmptyParts);
        const int scroll=rows->verticalScrollBar()->value();
        rows->selecting=false;
        rows->rangeAnchor=-1;
        rows->clear();
        int selected=0;
        const auto folders=tabFolders();
        for (const auto &note:std::as_const(notes)) {
            const auto name=note->title();
            const auto contains=[&](const QString &part){return name.contains(part,Qt::CaseInsensitive);};
            const bool nameOnly=std::all_of(parts.cbegin(),parts.cend(),contains);
            if (!nameOnly && !std::all_of(parts.cbegin(),parts.cend(),[&](const QString &part) {
                return contains(part) || note->path.contains(part,Qt::CaseInsensitive);
            })) continue;
            const auto path=QDir::toNativeSeparators(note->path);
            if (note==active) selected=rows->count();
            auto *item=new QListWidgetItem(name,rows);
            item->setData(Identity,note->draftId);
            item->setData(Current,note==active);
            item->setData(Dirty,note->dirty());
            if (folders.contains(note->draftId)) {
                item->setData(Directory,folders.value(note->draftId));
                item->setData(Duplicate,true);
            } else if (!nameOnly) item->setData(Directory,QDir::toNativeSeparators(note->directory()));
            item->setToolTip((path.isEmpty() ? name : path)+(note->dirty() ? "\n"+tr("未保存") : QString()));
            item->setData(Qt::AccessibleTextRole,item->toolTip());
            item->setSizeHint({0,rowHeight});
        }
        const int matches=rows->count();
        select->setEnabled(matches>0);
        count->setText(key.isEmpty() ? QString::number(matches) : QString("%1 / %2").arg(matches).arg(notes.size()));
        if (!matches) {
            auto *empty=new QListWidgetItem(tr("没有匹配的标签页"),rows);
            empty->setFlags(Qt::NoItemFlags);
            empty->setSizeHint({0,rowHeight});
        }
        const int height=overhead+qMin(rows->count(),capacity)*rowHeight;
        box->setFixedSize(width+2*shadow,height+2*shadow);
        box->move(x-shadow,(down ? anchor.bottom()+6 : anchor.top()-height-6)-shadow);
        if (matches) {
            rows->setCurrentRow(preferred<0 ? selected : qMin(preferred,matches-1),QItemSelectionModel::ClearAndSelect);
            if (preferred>=0) rows->verticalScrollBar()->setValue(scroll);
            rows->scrollToItem(rows->currentItem(),preferred<0 ? QAbstractItemView::PositionAtCenter
                                                               : QAbstractItemView::EnsureVisible);
        }
    };
    auto current=[this,rows] {
        if (const auto *item=rows->currentItem()) {
            const auto id=item->data(Identity).toString();
            for (int i=0;i<notes.size();++i) if (notes[i]->draftId==id) return i;
        }
        return -1;
    };
    auto choose=[this,box,current] {
        const int index=current();
        if (index<0) return;
        box->accept();
        switchTab(index);
    };
    rows->closeCurrent=[this,box,filter,rows,populate] {
        // Earlier removals shift the successor's row in the filtered list,
        // including when the selection spans several nonadjacent ranges.
        const int current=rows->currentRow();
        int row=current;
        QSet<QString> selected;
        for (const auto *item:rows->selectedItems()) {
            selected.insert(item->data(Identity).toString());
            if (rows->row(item)<current) --row;
        }
        QList<NotePtr> targets;
        for (const auto &note:std::as_const(notes))
            if (selected.contains(note->draftId)) targets.append(note);
        if (targets.isEmpty()) return;
        if (std::any_of(targets.cbegin(),targets.cend(),[](const NotePtr &note){return note->dirty();})) {
            // Release the popup's mouse grab before the save confirmation.
            box->reject();
            closeNotes(targets);
            return;
        }
        if (!closeNotes(targets) || notes.size()<2) return box->reject();
        populate(row);
        filter->setFocus();
    };
    connect(closeSelected,&QToolButton::clicked,box,rows->closeCurrent);
    connect(filter,&QLineEdit::textChanged,box,[populate]{ populate(); });
    connect(filter,&QLineEdit::returnPressed,box,choose);
    connect(rows,&QListWidget::itemClicked,box,[rows,choose]{ if (!rows->selecting) choose(); });
    for (const auto key : {Qt::Key_Up,Qt::Key_Down,Qt::Key_PageUp,Qt::Key_PageDown}) {
        const int distance=(key==Qt::Key_PageUp || key==Qt::Key_PageDown) ? capacity : 1;
        const int step=(key==Qt::Key_Up || key==Qt::Key_PageUp) ? -distance : distance;
        for (const bool extend:{false,true}) {
            const QKeySequence sequence((extend ? Qt::ShiftModifier : Qt::NoModifier)|key);
            if (sequence.matches(closeKey)!=QKeySequence::NoMatch) continue;
            new QShortcut(sequence,box,[rows,step,extend,updateSelection]{
                rows->navigate(step,extend);
                updateSelection();
            });
        }
    }
    if (!closeKey.isEmpty()) new QShortcut(closeKey,box,rows->closeCurrent);
    connect(box,&QDialog::finished,trigger,[trigger]{trigger->setDown(false);});
    trigger->setDown(true);
    populate();
    box->show();
    box->installEventFilter(rows);
    if (box->windowHandle()) box->windowHandle()->installEventFilter(rows);
    filter->setFocus(Qt::PopupFocusReason);
    if (rows->currentItem()) rows->scrollToItem(rows->currentItem(),QAbstractItemView::PositionAtCenter);
}

} // namespace inkk
