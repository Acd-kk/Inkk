#include "mainwindow.h"
#include "editor/markdowneditor.h"
#include "ui/dialog.h"
#include "ui/resultdelegate.h"

#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QScreen>
#include <QShortcut>
#include <QTextBlock>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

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
    query->setAccessibleName(query->placeholderText());
    query->setClearButtonEnabled(true);
    auto *list=new QListWidget;
    list->setObjectName("headingResults");
    list->setAccessibleName(action["outline"]->text());
    list->setItemDelegate(new ResultDelegate(style.colors,list));
    list->setUniformItemSizes(true);
    list->setMouseTracking(true);
    list->setFocusPolicy(Qt::NoFocus);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setTextElideMode(Qt::ElideRight);
    list->viewport()->setCursor(Qt::PointingHandCursor);
    const int rowHeight=qMax(33,list->fontMetrics().height()+11);
    const int current=outline->currentRow();
    struct Section {QString label,location; int depth,row;};
    QList<Section> sections;
    for (int row=0;row<headingOffsets.size();++row) {
        const auto *heading=outline->item(row);
        if (!heading) continue;
        const auto level=qBound(1,heading->data(Qt::UserRole+1).toInt(),6);
        const int line=active && !active->previewOnly ?
            editor->document()->findBlock(headingOffsets.at(row)).blockNumber()+1 : 0;
        const auto where=line>0 ? tr("第 %1 行").arg(line) : QString("H%1").arg(level);
        sections.append({heading->text(),where,level-1,row});
    }
    column->addWidget(query);
    column->addWidget(list,1);
    auto refresh=[&] {
        list->clear();
        const auto text=query->text().trimmed();
        QList<QPair<int,int>> matches;
        matches.reserve(sections.size());
        for (int i=0;i<sections.size();++i) {
            const auto &section=sections.at(i);
            const int score=fuzzyMatch(section.label,text);
            if (score<0) continue;
            const bool exact=section.label.compare(text,Qt::CaseInsensitive)==0;
            matches.append({exact ? -1 : score,i});
        }
        if (!text.isEmpty()) std::sort(matches.begin(),matches.end());
        for (const auto &match:std::as_const(matches)) {
            const auto &section=sections.at(match.second);
            const auto label=QString(section.depth,QChar(0x2002))+section.label;
            auto *item=new QListWidgetItem(label,list);
            item->setSizeHint({0,rowHeight});
            item->setData(Qt::UserRole,section.row);
            item->setData(ResultDelegate::Compact,true);
            item->setData(ResultDelegate::Detail,section.location);
            item->setData(ResultDelegate::Pattern,text);
            item->setData(ResultDelegate::Highlight,-1);
            item->setData(Qt::AccessibleTextRole,section.label+"  "+section.location);
            item->setToolTip(section.label+"  ·  "+section.location);
        }
        if (!list->count()) {
            auto *item=new QListWidgetItem(tr("没有匹配结果"),list);
            item->setFlags(Qt::NoItemFlags);
            item->setSizeHint({0,rowHeight});
        } else list->setCurrentRow(text.isEmpty() ? qBound(0,current,list->count()-1) : 0);
    };
    connect(query,&QLineEdit::textChanged,&box,refresh);
    auto accept=[&] {
        const auto *item=list->currentItem();
        if (item && item->data(Qt::UserRole).isValid()) box.accept();
    };
    connect(query,&QLineEdit::returnPressed,&box,accept);
    connect(list,&QListWidget::itemClicked,&box,accept);
    for (auto key : {Qt::Key_Up,Qt::Key_Down,Qt::Key_PageUp,Qt::Key_PageDown})
        new QShortcut(key,&box,[&,key]{
            const int n=list->count();
            if (n<1 || !list->item(0)->data(Qt::UserRole).isValid()) return;
            const int dir=key==Qt::Key_Up || key==Qt::Key_PageUp ? -1 : 1;
            const int page=qMax(1,list->viewport()->height()/rowHeight);
            if (key==Qt::Key_PageUp || key==Qt::Key_PageDown)
                list->setCurrentRow(qBound(0,list->currentRow()+dir*page,n-1));
            else list->setCurrentRow((list->currentRow()+n+dir)%n);
        });
    refresh();
    box.setPanelSize({qMin(390,width()-50),qMin(height()-112,77+qMin(10,list->count())*rowHeight)},list);
    auto origin=mapToGlobal(QPoint(0,0));
    if (sectionButton->isVisible()) {
        origin=sectionButton->mapToGlobal(QPoint(sectionButton->width()-box.width()+Dialog::Shadow,
                                                -box.height()+Dialog::Shadow-4));
    } else origin+=QPoint((width()-box.width())/2,(height()-box.height())/3);
    const auto screenBounds=screen()->availableGeometry();
    box.move(qBound(screenBounds.left(),origin.x(),qMax(screenBounds.left(),screenBounds.right()-box.width()+1)),
             qBound(screenBounds.top(),origin.y(),qMax(screenBounds.top(),screenBounds.bottom()-box.height()+1)));
    query->setFocus();
    if (list->currentItem()) list->scrollToItem(list->currentItem(),QAbstractItemView::PositionAtCenter);
    if (box.exec()==QDialog::Accepted && list->currentItem())
        jumpHeading(list->currentItem()->data(Qt::UserRole).toInt());
}
} // namespace inkk
