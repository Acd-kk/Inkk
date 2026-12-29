#include "shortcutsettings.h"
#include "ui/appearance.h"
#include "ui/dialog.h"

#include <QAction>
#include <QApplication>
#include <QBoxLayout>
#include <QFontInfo>
#include <QHeaderView>
#include <QKeyEvent>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <utility>

namespace inkk {
namespace {

// Keep typing in the filter while moving between matches. Enter must not
// activate the settings dialog's default Save button.
class ShortcutSearch final : public QLineEdit
{
public:
    explicit ShortcutSearch(QTableWidget *view) : table(view) {}
protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        const auto key=event->key();
        if (key==Qt::Key_Escape && !text().isEmpty()) {
            clear();
            return;
        }
        const bool edit=key==Qt::Key_Enter || key==Qt::Key_Return;
        if (!edit && key!=Qt::Key_Down && key!=Qt::Key_Up)
            return QLineEdit::keyPressEvent(event);
        const int count=table->rowCount(), step=key==Qt::Key_Up ? -1 : 1;
        int row=table->currentRow();
        if (!edit || row<0 || table->isRowHidden(row)) {
            if (row<0) row=step<0 ? 0 : -1;
            for (int n=0;n<count;++n) {
                row=(row+step+count)%count;
                if (!table->isRowHidden(row)) break;
            }
        }
        if (row<0 || table->isRowHidden(row)) return;
        table->setCurrentCell(row,0);
        table->scrollToItem(table->item(row,0));
        if (edit && !event->isAutoRepeat())
            table->cellWidget(row,1)->setFocus(Qt::ShortcutFocusReason);
    }
private:
    QTableWidget *table;
};

class ShortcutTable final : public QTableWidget
{
public:
    using QTableWidget::QTableWidget;
protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QTableWidget::resizeEvent(event);
        const int available=viewport()->height();
        const int base=qMax(38,fontMetrics().height()+18);
        const int rows=qMax(1,available/base);
        // Fit complete rows at rest, with a limit for very short windows.
        const int height=qBound(base,available/rows,base+6);
        if (verticalHeader()->defaultSectionSize()!=height)
            verticalHeader()->setDefaultSectionSize(height);
    }
};

// Qt handles the keyboard layout and shortcut overrides. Draw both states
// against the same right edge, without exposing the full-width line edit.
class Binding final : public QKeySequenceEdit
{
public:
    Binding(QAction *action,QLineEdit *filter,const QString &hint,const QString &remove,const QString &restore)
        : QKeySequenceEdit(action->shortcut()),
          original(QKeySequence::fromString(action->property("default").toString())),filter(filter)
    {
        const auto id=action->property("key").toString();
        setObjectName("key."+id);
        setAccessibleName(action->text());
        setAccessibleDescription(hint);
        setToolTip(hint);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        setMaximumSequenceLength(1);
#endif
        // Tab through the form without arming a recorder on every row.
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        findChild<QLineEdit *>()->hide();

        cancel=toolButton(Glyph::Close,Dialog::tr("取消"),13);
        cancel->setObjectName("cancelKey."+id);
        cancel->setParent(this);
        cancel->setFixedSize(20,20);
        cancel->setFocusPolicy(Qt::NoFocus);
        cancel->hide();
        connect(cancel,&QToolButton::clicked,this,&Binding::finish);
        erase=toolButton(Glyph::Backspace,remove,16);
        erase->setObjectName("clearKey."+id);
        erase->setParent(this);
        erase->setFixedSize(24,24);
        erase->setFocusPolicy(Qt::NoFocus);
        erase->hide();
        connect(erase,&QToolButton::clicked,this,&Binding::clearBinding);
        reset=toolButton(Glyph::Undo,restore,15);
        reset->setObjectName("resetKey."+id);
        reset->setParent(this);
        reset->setFixedSize(24,24);
        reset->setFocusPolicy(Qt::NoFocus);
        if (!original.isEmpty()) reset->setToolTip(restore+"    "+original.toString(QKeySequence::NativeText));
        connect(reset,&QToolButton::clicked,this,[this] {setKeySequence(original);});
        connect(this,&QKeySequenceEdit::keySequenceChanged,this,&Binding::refresh);
        connect(this,&QKeySequenceEdit::editingFinished,this,&Binding::finish);
        refresh();
    }

    bool customized() const {return keySequence()!=original;}
    void restore()
    {
        const QSignalBlocker block(this);
        setKeySequence(original);
        refresh();
    }

    void toggle()
    {
        if (hasFocus()) clearFocus();
        else setFocus(Qt::MouseFocusReason);
    }

protected:
    void enterEvent(QEnterEvent *) override { refresh(); }
    void leaveEvent(QEvent *) override { refresh(); }
    void focusInEvent(QFocusEvent *event) override
    {
        keyboard=event->reason()==Qt::ShortcutFocusReason;
        QKeySequenceEdit::focusInEvent(event);
        qApp->installEventFilter(this);
        refresh();
    }
    void focusOutEvent(QFocusEvent *event) override
    {
        qApp->removeEventFilter(this);
        QKeySequenceEdit::focusOutEvent(event);
        refresh();
    }
    bool eventFilter(QObject *target,QEvent *event) override
    {
        // Non-focusable parts of the settings page also dismiss recording.
        // The viewport handles clicks on the command name via cellClicked.
        if (event->type()==QEvent::MouseButtonPress) {
            auto *widget=qobject_cast<QWidget *>(target);
            const auto *click=static_cast<QMouseEvent *>(event);
            const bool sameRow=widget==parentWidget() && click->button()==Qt::LeftButton &&
                               geometry().contains(x(),click->pos().y());
            if (widget && !sameRow && widget!=this && !isAncestorOf(widget)) clearFocus();
        } else if (event->type()==QEvent::Wheel && target==parentWidget()) {
            // A row scrolled out of view must not keep capturing keystrokes.
            clearFocus();
        }
        return false;
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button()==Qt::LeftButton) toggle();
        event->accept();
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override { mousePressEvent(event); }
    void resizeEvent(QResizeEvent *event) override
    {
        QKeySequenceEdit::resizeEvent(event);
        erase->move(width()-27,(height()-erase->height())/2);
        cancel->move(width()-32-cancel->width()-3,(height()-cancel->height())/2);
        positionReset();
    }
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->isAutoRepeat()) return;
        if (event->key()==Qt::Key_Escape) {
            finish();
            return;
        }
        if (event->modifiers()==Qt::NoModifier && event->key()==Qt::Key_Backspace) {
            clearBinding();
            return;
        }
        // QKeySequenceEdit clears its value on the first modifier press.
        // Wait for a complete chord so cancelling can never erase the old one.
        if (event->key()==Qt::Key_Shift || event->key()==Qt::Key_Control ||
            event->key()==Qt::Key_Alt || event->key()==Qt::Key_Meta || event->key()==Qt::Key_AltGr) return;
        QKeySequenceEdit::keyPressEvent(event);
#if QT_VERSION < QT_VERSION_CHECK(6, 5, 0)
        // Qt 6.4 otherwise waits a second for a second chord.
        if (!keySequence().isEmpty()) finish();
#endif
    }
    void keyReleaseEvent(QKeyEvent *event) override
    {
        if (hasFocus() && !event->isAutoRepeat()) QKeySequenceEdit::keyReleaseEvent(event);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto colors=window()->property("menuPalette").value<QPalette>();
        const auto value=keySequence().toString(QKeySequence::NativeText);
        const int end=qMax(0,width()-32-(reset->isVisible() && !value.isEmpty() ? 28 : 0));
        auto face=font();
        face.setPixelSize(qMax(12,QFontInfo(face).pixelSize()-1));
        p.setFont(face);
        const auto fm=p.fontMetrics();
        if (hasFocus()) {
            const int h=qMin(height()-4,qMax(26,fm.height()+7));
            const int w=qMin(end,fm.horizontalAdvance(toolTip())+40);
            const QRect chip(end-w,(height()-h)/2,w,h);
            p.setPen(QPen(colors.link(),1));
            p.setBrush(colors.highlight());
            p.drawRoundedRect(QRectF(chip).adjusted(.5,.5,-.5,-.5),5,5);
            p.drawText(chip.adjusted(8,0,-24,0),Qt::AlignCenter,
                       fm.elidedText(toolTip(),Qt::ElideRight,qMax(0,w-32)));
            return;
        }
        if (value.isEmpty()) {
            p.setPen(underMouse() ? colors.link().color() : colors.mid().color());
            p.drawText(QRect(0,0,end,height()),Qt::AlignRight|Qt::AlignVCenter,
                       underMouse() ? fm.elidedText(toolTip(),Qt::ElideRight,end) : QString("—"));
            return;
        }
        auto parts=value.split('+',Qt::SkipEmptyParts);
        if (value.endsWith('+')) parts.append("+");
        const int h=qMin(height()-6,fm.height()+5);
        int total=0;
        for (const auto &part : std::as_const(parts)) total+=qMax(h,fm.horizontalAdvance(part)+12)+4;
        if (total>end) parts={fm.elidedText(value,Qt::ElideMiddle,qMax(0,end-16))};
        int x=end;
        for (auto it=parts.crbegin();it!=parts.crend();++it) {
            const int w=qMax(h,fm.horizontalAdvance(*it)+12);
            const QRect cap(x-w,(height()-h)/2,w,h);
            p.setPen(QPen(underMouse()?colors.link().color():colors.midlight().color(),1));
            p.setBrush(colors.button());
            p.drawRoundedRect(QRectF(cap).adjusted(.5,.5,-.5,-.5),4,4);
            p.setPen(colors.text().color());
            p.drawText(cap,Qt::AlignCenter,*it);
            x-=w+4;
        }
    }
private:
    void finish()
    {
        if (!hasFocus()) return;
        if (keyboard) {
            filter->setFocus(Qt::ShortcutFocusReason);
            filter->selectAll();
        } else clearFocus();
    }
    void clearBinding()
    {
        clear();
        finish();
    }
    void refresh()
    {
        cancel->setVisible(hasFocus());
        erase->setVisible((hasFocus() || underMouse()) && !keySequence().isEmpty());
        positionReset();
        reset->setVisible(!hasFocus() && customized());
        update();
    }
    void positionReset()
    {
        reset->move(width()-(keySequence().isEmpty() ? 27 : 55),(height()-reset->height())/2);
    }
    const QKeySequence original;
    QLineEdit *filter;
    bool keyboard=false;
    QToolButton *erase,*cancel,*reset;
};

std::pair<int,int> firstConflict(const QList<QKeySequenceEdit *> &edits)
{
    QHash<QKeySequence,int> taken;
    for (int i=0;i<edits.size();++i) {
        const auto key=edits[i]->keySequence();
        if (key.isEmpty()) continue;
        if (const auto other=taken.constFind(key);other!=taken.cend()) return {*other,i};
        taken.insert(key,i);
    }
    return {-1,-1};
}
} // namespace

ShortcutSettings::ShortcutSettings(const QList<QAction *> &actions) : commands(actions)
{
    auto *column=new QVBoxLayout(this);
    column->setSpacing(10);
    column->setContentsMargins(2,3,2,0);
    auto *row=new QHBoxLayout;
    auto *title=new QLabel(tr("快捷键"));
    title->setObjectName("settingsTitle");
    auto *reset=new QPushButton(tr("恢复默认快捷键"));
    reset->setObjectName("resetShortcuts");
    reset->setCursor(Qt::PointingHandCursor);
    reset->setAutoDefault(false);
    row->addWidget(title);
    row->addStretch();
    row->addWidget(reset);
    column->addLayout(row);
    table=new ShortcutTable(commands.size(),2);
    filter=new ShortcutSearch(table);
    filter->setObjectName("keyFilter");
    filter->setPlaceholderText(tr("搜索操作或快捷键"));
    filter->setAccessibleName(filter->placeholderText());
    filter->setClearButtonEnabled(true);
    setFocusProxy(filter);
    column->addWidget(filter);
    table->setObjectName("shortcutTable");
    table->setAccessibleName(title->text());
    table->setHorizontalHeaderLabels({tr("操作"),tr("快捷键")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->hide();
    table->verticalHeader()->hide();
    table->setShowGrid(false);
    table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setFocusPolicy(Qt::NoFocus);
    table->viewport()->setCursor(Qt::PointingHandCursor);
    column->addWidget(table,1);
    empty=new QLabel(tr("没有匹配的操作"));
    empty->setObjectName("status");
    empty->setAlignment(Qt::AlignCenter);
    empty->hide();
    column->addWidget(empty,1);

    auto refresh=[this,reset] {
        bool customized=false;
        for (auto *edit:std::as_const(edits))
            if (static_cast<Binding *>(edit)->customized()) {customized=true;break;}
        reset->setEnabled(customized);
        const auto [a,b]=firstConflict(edits);
        if (b<0) emit changed();
        else emit conflict(tr("%1 同时分配给「%2」和「%3」。").arg(
            edits[b]->keySequence().toString(QKeySequence::NativeText),commands[a]->text(),commands[b]->text()));
    };
    // A recorder can briefly have an empty sequence while a key is held.
    // Refilter only after recording ends, coalescing the change and finish
    // signals. Resets and clears outside recording also take this path.
    auto *refilter=new QTimer(this);
    refilter->setSingleShot(true);
    connect(refilter,&QTimer::timeout,this,[this] {
        const int current=table->currentRow();
        filterRows();
        if (current>=0 && !table->isRowHidden(current)) table->setCurrentCell(current,0);
    });
    for (int i=0;i<commands.size();++i) {
        auto *a=commands[i];
        auto *item=new QTableWidgetItem(a->text());
        item->setToolTip(a->text());
        table->setItem(i,0,item);
        auto *recorder=new Binding(a,filter,tr("按下快捷键"),tr("清除快捷键"),tr("恢复此项默认快捷键"));
        auto schedule=[this,refilter,recorder] {
            if (!filter->text().isEmpty() && !recorder->hasFocus()) refilter->start(0);
        };
        connect(recorder,&QKeySequenceEdit::keySequenceChanged,this,[refresh,schedule] {
            refresh();
            schedule();
        });
        connect(recorder,&QKeySequenceEdit::editingFinished,this,schedule);
        table->setCellWidget(i,1,recorder);
        edits.append(recorder);
    }
    connect(table,&QTableWidget::cellClicked,this,[this](int row,int column) {
        if (column==0) static_cast<Binding *>(edits[row])->toggle();
    });
    connect(filter,&QLineEdit::textChanged,this,[this,refilter] {
        refilter->stop();
        filterRows();
    });
    connect(reset,&QPushButton::clicked,this,[this,refresh,refilter] {
        refilter->stop();
        for (auto *edit:std::as_const(edits)) static_cast<Binding *>(edit)->restore();
        refresh();
        filterRows();
    });
    refresh();
}

void ShortcutSettings::filterRows()
{
    const auto query=filter->text().trimmed();
    auto compact=query;
    compact.remove(' ');
    table->clearSelection();
    table->setCurrentCell(-1,-1);
    int matches=0;
    for (int i=0;i<commands.size();++i) {
        const auto keys=edits[i]->keySequence();
        const bool match=commands[i]->text().contains(query,Qt::CaseInsensitive) ||
            keys.toString().remove(' ').contains(compact,Qt::CaseInsensitive) ||
            keys.toString(QKeySequence::NativeText).remove(' ').contains(compact,Qt::CaseInsensitive);
        table->setRowHidden(i,!match);
        if (match) ++matches;
    }
    table->setVisible(matches!=0);
    empty->setVisible(matches==0);
}

bool ShortcutSettings::validate()
{
    const auto [a,b]=firstConflict(edits);
    if (b<0) return true;
    emit conflict(tr("%1 同时分配给「%2」和「%3」。").arg(
        edits[b]->keySequence().toString(QKeySequence::NativeText),commands[a]->text(),commands[b]->text()));
    // Put the two conflicting assignments together, even when they were
    // previously separated by dozens of unrelated commands.
    filter->setText(edits[b]->keySequence().toString(QKeySequence::NativeText));
    table->setCurrentCell(b,0);
    table->scrollToItem(table->item(b,0));
    filter->setFocus();
    filter->selectAll();
    return false;
}

void ShortcutSettings::save(QSettings &settings) const
{
    for (int i=0;i<commands.size();++i) {
        auto *a=commands[i];
        const auto seq=edits[i]->keySequence();
        if (a->shortcut()==seq) continue;
        a->setShortcut(seq);
        const auto key="keys/"+a->property("key").toString();
        if (static_cast<Binding *>(edits[i])->customized()) settings.setValue(key,seq.toString());
        else settings.remove(key);
    }
}
} // namespace inkk
