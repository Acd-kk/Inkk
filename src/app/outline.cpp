#include "mainwindow.h"
#include "ui/dialog.h"
#include "ui/resultdelegate.h"

#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QScreen>
#include <QShortcut>
#include <QToolButton>
#include <QVBoxLayout>

namespace inkk {

void MainWindow::fitSectionButton()
{
    if (!sectionButton) return;
    if (headingOffsets.isEmpty() || !active || active->previewOnly) {
        sectionButton->hide();
        return;
    }
    const auto *item = outline->currentItem();
    const QString heading = item ? item->text() : action["outline"]->text();
    // Leave the view controls fixed and elide long headings in the space left.
    const int available = width() - (sidebar->isHidden() || overlay ? 0 : sidebar->width());
    const int extent = available<735 ? 32 : qBound(108,available/5,208);
    const bool compact = extent==32;
    const int target = compact ? 32 : qMin(extent,sectionButton->fontMetrics().horizontalAdvance(heading)+41);
    const bool relayout = sectionButton->isHidden() || sectionButton->width()!=target;
    sectionButton->setFixedWidth(target);
    sectionButton->setToolButtonStyle(compact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    sectionButton->setText(compact ? QString{} :
        sectionButton->fontMetrics().elidedText(heading,Qt::ElideRight,extent-37));
    sectionButton->setToolTip(heading+"\n"+action["jumpHeading"]->text()+"    "+
                              action["jumpHeading"]->shortcut().toString(QKeySequence::NativeText));
    sectionButton->show();
    // A wider button otherwise grows over the first view control until Qt
    // processes the next LayoutRequest. Keep hit targets correct immediately.
    if (relayout) status->layout()->activate();
}

void MainWindow::quickOutline()
{
    if (refreshTimer.isActive()) refreshDocument();
    if (headingOffsets.isEmpty()) {
        notify(tr("暂无标题"));
        return;
    }
    Dialog box(this,action["jumpHeading"]->text(),Dialog::Popover);
    box.setObjectName("quickOutline");
    auto *column=box.column();
    auto *query=new QLineEdit;
    query->setObjectName("headingSearch");
    query->setPlaceholderText(tr("搜索本文标题"));
    query->setClearButtonEnabled(true);
    auto *list=new QListWidget;
    list->setObjectName("headingResults");
    list->setAccessibleName(action["outline"]->text());
    list->setFocusPolicy(Qt::NoFocus);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setTextElideMode(Qt::ElideRight);
    list->viewport()->setCursor(Qt::PointingHandCursor);
    const int rowHeight=qMax(33,list->fontMetrics().height()+11);
    const int current=qMax(0,outline->currentRow());
    column->addWidget(query);
    column->addWidget(list,1);
    auto refresh=[&] {
        list->clear();
        const auto text=query->text().trimmed();
        for (int row=0;row<headingOffsets.size();++row) {
            const auto *heading=outline->item(row);
            if (!heading || fuzzyMatch(heading->text(),text)<0) continue;
            const int depth=qBound(0,heading->data(Qt::UserRole+1).toInt()-1,5);
            auto *item=new QListWidgetItem(QString(depth,QChar(0x2003))+heading->text(),list);
            item->setSizeHint({0,rowHeight});
            item->setData(Qt::UserRole,row);
            item->setData(Qt::AccessibleTextRole,heading->text());
            if (row==current) {
                auto font=list->font();
                font.setWeight(QFont::DemiBold);
                item->setFont(font);
                item->setForeground(style.colors.accent);
            }
        }
        if (!list->count()) {
            auto *item=new QListWidgetItem(tr("没有匹配结果"),list);
            item->setFlags(Qt::NoItemFlags);
            item->setSizeHint({0,rowHeight});
        } else list->setCurrentRow(text.isEmpty() ? qMin(current,list->count()-1) : 0);
    };
    connect(query,&QLineEdit::textChanged,&box,refresh);
    auto accept=[&] {
        const auto *item=list->currentItem();
        if (item && item->data(Qt::UserRole).isValid()) box.accept();
    };
    connect(query,&QLineEdit::returnPressed,&box,accept);
    connect(list,&QListWidget::itemClicked,&box,accept);
    for (auto key : {Qt::Key_Up,Qt::Key_Down})
        new QShortcut(key,&box,[&,key]{
            const int n=list->count();
            if (n>0) list->setCurrentRow((list->currentRow()+n+(key==Qt::Key_Up ? -1 : 1))%n);
        });
    refresh();
    box.setPanelSize({qMin(390,width()-50),qMin(height()-112,77+qMin(10,list->count())*rowHeight)},list);
    auto origin=mapToGlobal(QPoint(0,0));
    if (sectionButton->isVisible()) {
        origin=sectionButton->mapToGlobal(QPoint(sectionButton->width()-box.width()+Dialog::Shadow,
                                                -box.height()+Dialog::Shadow-4));
    } else origin+=QPoint((width()-box.width())/2,(height()-box.height())/3);
    const auto screenBounds=screen()->availableGeometry();
    box.move(qBound(screenBounds.left(),origin.x(),screenBounds.right()-box.width()+1),
             qBound(screenBounds.top(),origin.y(),screenBounds.bottom()-box.height()+1));
    query->setFocus();
    if (list->currentItem()) list->scrollToItem(list->currentItem(),QAbstractItemView::PositionAtCenter);
    if (box.exec()==QDialog::Accepted && list->currentItem())
        jumpHeading(list->currentItem()->data(Qt::UserRole).toInt());
}
} // namespace inkk
