#include "commandpalette.h"
#include "appearance.h"
#include "resultdelegate.h"

#include <QAbstractListModel>
#include <QAction>
#include <QFutureWatcher>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QScreen>
#include <QShortcut>
#include <QSignalBlocker>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <utility>

namespace inkk {
using palette::Scope;

// Only shape text and request icons for visible rows. Even jumping from
// the first to the last result should not construct thousands of items.
class CommandPalette::ResultModel final : public QAbstractListModel
{
public:
    explicit ResultModel(CommandPalette &picker) : QAbstractListModel(picker.results), owner(picker) {}

    int rowCount(const QModelIndex &parent={}) const override
    {
        return parent.isValid() ? 0 : int(owner.hits.rows.size());
    }

    void reset(palette::Matches matches={})
    {
        beginResetModel();
        owner.hits=std::move(matches);
        endResetModel();
    }

    QVariant data(const QModelIndex &index,int role) const override
    {
        if (!index.isValid() || index.row()>=rowCount()) return {};
        const auto &hit=owner.hits.rows.at(index.row());
        const auto &entry=owner.entries.at(hit.item);
        const bool command=!entry.command.isEmpty();
        const bool group=hit.offset>=0 &&
            (index.row()==0 || owner.hits.rows.at(index.row()-1).item!=hit.item);
        auto location=[&] {return hit.line ? CommandPalette::tr("第 %1 行").arg(hit.line) : QString{};};
        auto detail=[&] {
            if (hit.offset>=0) return palette::snippet(entry.text,hit.offset,owner.request.term.size());
            if (!entry.alias.isEmpty() && entry.alias!=entry.title && entry.alias!=entry.title.section('.',0,-2))
                return palette::Snippet{entry.alias+"  ·  "+entry.detail,-1};
            return palette::Snippet{entry.detail,-1};
        };
        switch (role) {
        case Qt::DisplayRole: return entry.title;
        case Qt::DecorationRole:
            if (hit.offset>=0 && !group) return {};
            if (!command) return owner.fileIcon(entry.path);
            if (entry.checked) return icon(Glyph::Check,owner.colors.accent,16);
            return {};
        case Qt::SizeHintRole: {
            const int height=owner.results->fontMetrics().height();
            if (hit.offset>=0) return QSize(0,group ? 2*height+24 : height+14);
            return QSize(0,command ? qMax(36,height+14) : qMax(50,2*height+12));
        }
        case Qt::ToolTipRole: return command || entry.path.isEmpty() ? entry.title : entry.path;
        case Qt::AccessibleTextRole: return entry.title+" "+location()+" "+detail().text;
        case ResultDelegate::CommandRow: return command;
        case ResultDelegate::Detail: return detail().text;
        case ResultDelegate::Highlight: return detail().highlight;
        case ResultDelegate::Origin: return hit.offset>=0 ? entry.detail : QString{};
        case ResultDelegate::Location: return location();
        case ResultDelegate::Pattern: return owner.request.term;
        case ResultDelegate::Context: return hit.offset>=0;
        case ResultDelegate::GroupStart: return group;
        case ResultDelegate::LineNumber: return hit.line;
        default: return {};
        }
    }

private:
    CommandPalette &owner;
};

CommandPalette::CommandPalette(QWidget *parent,const Theme &theme,Collect source,Icon iconFor,
                               const std::array<QKeySequence,3> &keys)
    : popup(parent,{},Dialog::Popover), colors(theme),collect(std::move(source)),fileIcon(std::move(iconFor))
{
    popup.setObjectName("commandPalette");
    auto *column=popup.column();
    column->setSpacing(5);
    auto *header=new QHBoxLayout;
    header->setContentsMargins(8,0,1,0);
    header->setSpacing(9);
    auto *glass=new QLabel;
    glass->setPixmap(icon(Glyph::Search,colors.subtle,19).pixmap({19,19},parent->devicePixelRatioF()));
    header->addWidget(glass);
    query=new QLineEdit;
    query->installEventFilter(this);
    query->setObjectName("commandSearch");
    query->setMinimumWidth(72);
    query->setMinimumHeight(qMax(34,query->fontMetrics().height()+12));
    auto *clear=query->addAction(icon(Glyph::Close,colors.subtle,14),QLineEdit::TrailingPosition);
    clear->setText(tr("清空搜索"));
    clear->setVisible(false);
    connect(clear,&QAction::triggered,query,&QLineEdit::clear);
    connect(query,&QLineEdit::textChanged,clear,[clear](const QString &s){clear->setVisible(!s.isEmpty());});
    header->addWidget(query,1);
    auto *close=new QToolButton;
    close->setText("Esc");
    close->setToolTip(tr("关闭"));
    close->setAccessibleName(tr("关闭"));
    close->setCursor(Qt::PointingHandCursor);
    close->setFixedSize(qMax(36,close->fontMetrics().horizontalAdvance("Esc")+12),26);
    close->setObjectName("closePalette");
    connect(close,&QToolButton::clicked,&popup,&QDialog::reject);
    header->addWidget(close);
    column->addLayout(header);

    auto *modes=new QHBoxLayout;
    modes->setContentsMargins(0,0,9,0);
    modes->setSpacing(4);
    scopes=new QTabBar;
    scopes->setObjectName("paletteScopes");
    scopes->setExpanding(false);
    scopes->setDrawBase(false);
    scopes->setUsesScrollButtons(false);
    scopes->setFocusPolicy(Qt::NoFocus);
    scopes->setCursor(Qt::PointingHandCursor);
    scopes->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    scopes->addTab(tr("快速打开"));
    scopes->addTab(tr("正文"));
    scopes->addTab(tr("命令"));
    for (int i=0;i<scopes->count();++i) {
        if (keys[i].isEmpty()) continue;
        scopes->setTabToolTip(i,scopes->tabText(i)+"    "+keys[i].toString(QKeySequence::NativeText));
        new QShortcut(keys[i],&popup,[this,i] {setScope(i);});
    }
    modes->addWidget(scopes,1);
    count=new QLabel;
    count->setObjectName("paletteCount");
    count->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    modes->addWidget(count);
    column->addLayout(modes);
    auto *rule=new QFrame;
    rule->setObjectName("paletteRule");
    rule->setFixedHeight(1);
    column->addWidget(rule);

    results=new QListView;
    model=new ResultModel(*this);
    results->setModel(model);
    results->setObjectName("commandResults");
    results->setItemDelegate(new ResultDelegate(colors,results));
    results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    results->setMouseTracking(true);
    results->setFocusPolicy(Qt::NoFocus);
    results->setTextElideMode(Qt::ElideMiddle);
    results->setMinimumHeight(0);
    results->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Ignored);
    column->addWidget(results,1);
    empty=new QLabel;
    empty->setAlignment(Qt::AlignCenter);
    empty->setTextFormat(Qt::PlainText);
    empty->setObjectName("paletteEmpty");
    empty->setWordWrap(true);
    empty->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *overlay=new QVBoxLayout(results->viewport());
    overlay->addWidget(empty);

    delay.setSingleShot(true);
    delay.setInterval(46);
    connect(&delay,&QTimer::timeout,this,&CommandPalette::runSearch);
    connect(scopes,&QTabBar::currentChanged,this,&CommandPalette::setScope);
    connect(query,&QLineEdit::textChanged,this,&CommandPalette::search);
    connect(query,&QLineEdit::returnPressed,this,&CommandPalette::finish);
    connect(results,&QListView::clicked,this,&CommandPalette::finish);
    for (const auto key:{Qt::Key_Down,Qt::Key_Up,Qt::Key_PageUp,Qt::Key_PageDown}) {
        new QShortcut(key,&popup,[this,key] {move(key);});
    }
    const auto cycle=[this](int delta) {
        const int n=scopes->count();
        setScope((scopes->currentIndex()+n+delta)%n);
    };
    new QShortcut(Qt::Key_Tab,&popup,[cycle]{cycle(1);});
    new QShortcut(QKeySequence(Qt::SHIFT|Qt::Key_Tab),&popup,[cycle]{cycle(-1);});
}

CommandPalette::~CommandPalette()
{
    query->removeEventFilter(this);
    cancel();
    results->setModel(nullptr);
}

bool CommandPalette::eventFilter(QObject *object,QEvent *event)
{
    if (object!=query) return false;
    if (event->type()==QEvent::InputMethod) {
        composing=!static_cast<QInputMethodEvent *>(event)->preeditString().isEmpty();
        // Preedit changes do not emit textChanged. A queued Enter must not
        // open a result while the user is choosing an IME candidate.
        if (composing) {
            acceptFirst=false;
            pendingMoves.clear();
        }
    } else if (event->type()==QEvent::FocusOut) {
        composing=false;
    } else if (composing && event->type()==QEvent::ShortcutOverride) {
        switch (static_cast<QKeyEvent *>(event)->key()) {
        case Qt::Key_Tab: case Qt::Key_Backtab: case Qt::Key_Escape:
        case Qt::Key_Return: case Qt::Key_Enter:
        case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_PageUp: case Qt::Key_PageDown:
            event->accept();
            return true;
        }
    }
    return false;
}

std::optional<CommandPalette::Selection> CommandPalette::open(Scope scope,int line)
{
    setScope(int(scope));
    if (line>0) {
        query->setText(":"+QString::number(line));
        query->setSelection(1,query->text().size()-1);
    }
    auto *window=popup.parentWidget();
    popup.ensurePolished();
    popup.setPanelSize({qMin(620,window->width()-54),qMin(466,window->height()-80)});
    panelLimit=popup.height();
    const auto area=window->screen()->availableGeometry();
    const auto at=window->mapToGlobal(QPoint((window->width()-popup.width())/2,
                                            qMin(window->height()/6,96)-Dialog::Shadow));
    popup.move(qBound(area.left(),at.x(),qMax(area.left(),area.right()+1-popup.width())),
               qBound(area.top(),at.y(),qMax(area.top(),area.bottom()+1-popup.height())));
    fitResults();
    query->setFocus();
    if (popup.exec()!=QDialog::Accepted || !results->currentIndex().isValid()) return {};
    const auto hit=hits.rows.at(results->currentIndex().row());
    return Selection{entries.at(hit.item),request,hit};
}

void CommandPalette::setScope(int index)
{
    {
        const QSignalBlocker block(scopes);
        scopes->setCurrentIndex(index);
    }
    const QString prompts[]={tr("搜索文件或命令，输入 :行号 跳转"),tr("搜索工作区正文"),tr("搜索命令或快捷键")};
    const auto title=scopes->tabText(index);
    query->setPlaceholderText(prompts[index]);
    query->setAccessibleName(prompts[index]);
    popup.setWindowTitle(title);
    popup.setAccessibleName(title);
    results->setAccessibleName(title);
    query->setFocus();
    collectEntries();
    search();
}

void CommandPalette::reload()
{
    if (scopes->currentIndex()==int(Scope::Commands)) return;
    const auto selected=results->currentIndex();
    auto keep=anchor;
    if (selected.isValid()) {
        const auto &hit=hits.rows.at(selected.row());
        const auto &entry=entries.at(hit.item);
        keep=Anchor{entry.tabId,entry.path,entry.command,hit.offset};
    }
    collectEntries();
    anchor=keep;
    runSearch();
}

void CommandPalette::collectEntries()
{
    cancel();
    model->reset();
    entries=collect(Scope(scopes->currentIndex()));
    characters=0;
    for (const auto &item:std::as_const(entries)) characters+=item.text.size();
}

void CommandPalette::cancel()
{
    delay.stop();
    if (cancelled) cancelled->store(true,std::memory_order_relaxed);
    cancelled.reset();
}

void CommandPalette::search()
{
    cancel();
    acceptFirst=false;
    pendingMoves.clear();
    anchor.reset();
    loading=true;
    request=palette::parse(Scope(scopes->currentIndex()),query->text());
    model->reset();
    count->clear();
    if (!request.term.isEmpty() && (characters>256*1024 || entries.size()>600)) {
        empty->setText(tr("搜索中…"));
        empty->show();
        delay.start();
    } else runSearch();
}

void CommandPalette::runSearch()
{
    if (request.term.isEmpty() || (characters<=256*1024 && entries.size()<=600)) {
        const std::atomic_bool stop=false;
        display(palette::search(entries,request,stop));
        return;
    }
    loading=true;
    auto *watch=new QFutureWatcher<palette::Matches>(this);
    cancelled=std::make_shared<std::atomic_bool>(false);
    connect(watch,&QFutureWatcher<palette::Matches>::finished,this,[this,watch,stop=cancelled] {
        watch->deleteLater();
        if (stop!=cancelled) return;
        cancelled.reset();
        display(watch->result());
    });
    watch->setFuture(QtConcurrent::run([data=entries,filter=request,stop=cancelled] {
        return palette::search(data,filter,*stop);
    }));
}

void CommandPalette::fitResults()
{
    if (!panelLimit) return;
    // Keep the field under the pointer. Only the bottom edge moves when a
    // narrow query fits in a few rows or a new scope has no matches yet.
    popup.layout()->activate();
    popup.body()->layout()->activate();
    const int chrome=popup.height()-results->height()+2*results->frameWidth();
    const int room=panelLimit-chrome;
    if (room<=0) return;
    int used=0;
    for (int i=0;i<model->rowCount();++i) {
        const int row=model->index(i).data(Qt::SizeHintRole).toSize().height();
        if (row<=0 || used+row>room) break;
        used+=row;
    }
    if (hits.rows.isEmpty()) used=qMin(room,qMax(70,3*empty->fontMetrics().height()));
    popup.resize(popup.width(),used ? chrome+used : panelLimit);
}

void CommandPalette::display(palette::Matches matches)
{
    results->setUniformItemSizes(request.scope==Scope::Commands ||
        (request.scope==Scope::Quick && (request.term.isEmpty() || request.line)));
    model->reset(std::move(matches));
    loading=false;
    const bool blank=request.scope==Scope::Text && request.term.isEmpty();
    const bool none=hits.rows.isEmpty();
    empty->setText(blank ? tr("输入关键词，在已打开的文稿和工作区中查找") : tr("没有匹配结果"));
    empty->setVisible(none);
    results->viewport()->setCursor(none ? Qt::ArrowCursor : Qt::PointingHandCursor);
    fitResults();
    if (none) {
        count->clear();
        acceptFirst=false;
        pendingMoves.clear();
        anchor.reset();
        return;
    }
    const auto total=QString::number(hits.rows.size())+(hits.limited ? "+" : "");
    count->setText(tr("%1 项").arg(total));
    int selected=0;
    if (anchor) {
        int distance=-1;
        for (int row=0;row<hits.rows.size();++row) {
            const auto &hit=hits.rows.at(row);
            const auto &entry=entries.at(hit.item);
            if (entry.tabId!=anchor->tabId || entry.path!=anchor->path || entry.command!=anchor->command)
                continue;
            const int delta=qAbs(hit.offset-anchor->offset);
            if (distance<0 || delta<distance) {
                selected=row;
                distance=delta;
                if (!delta) break;
            }
        }
        if (distance<0) {
            // An external edit removed the target. Never redirect a pending
            // confirmation or relative movement to a different document.
            acceptFirst=false;
            pendingMoves.clear();
        }
        anchor.reset();
    }
    results->setCurrentIndex(model->index(selected));
    if (!selected) results->scrollToTop();
    else results->scrollTo(results->currentIndex(),QAbstractItemView::PositionAtCenter);
    for (const auto key:std::exchange(pendingMoves,{})) move(key);
    if (acceptFirst) finish();
}

void CommandPalette::move(Qt::Key key)
{
    if (composing) return;
    if (loading) {
        if (!acceptFirst) pendingMoves.append(key);
        return;
    }
    if (hits.rows.isEmpty()) return;
    const bool page=key==Qt::Key_PageDown || key==Qt::Key_PageUp;
    const int direction=key==Qt::Key_Up || key==Qt::Key_PageUp ? -1 : 1;
    const int total=hits.rows.size();
    int row=results->currentIndex().row();
    if (!page) row=(row+direction+total)%total;
    else {
        // Group headings make the first row of each file taller than a hit.
        int remaining=results->viewport()->height();
        while (row+direction>=0 && row+direction<total) {
            const int height=qMax(1,results->sizeHintForRow(row));
            if (remaining<height && row!=results->currentIndex().row()) break;
            remaining-=height;
            row+=direction;
        }
    }
    results->setCurrentIndex(model->index(row));
}

void CommandPalette::finish()
{
    if (composing) return;
    if (loading) {
        acceptFirst=true;
        if (delay.isActive()) {
            delay.stop();
            runSearch();
        }
        return;
    }
    if (results->currentIndex().isValid()) popup.accept();
}

} // namespace inkk
