#include "workspacebrowser.h"
#include "appearance.h"
#include "foldertrail.h"
#include "documents/session.h"

#include <QActionGroup>
#include <QDir>
#include <QEvent>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QTabBar>
#include <QToolButton>
#include <QtConcurrentRun>
#include <utility>

namespace inkk {

WorkspaceBrowser::WorkspaceBrowser(WorkspaceIndex &workspace,QSettings &settings,const QSet<QString> &pins,
                                   const Theme &theme,FolderView::IconProvider icon)
    : workspace(workspace),settings(settings),pins(pins)
{
    setObjectName("folderBrowser");
    auto *column=new QVBoxLayout(this);
    column->setContentsMargins(14,5,4,0);
    column->setSpacing(7);
    tools=new QWidget(this);
    tools->setObjectName("folderHeader");
    tools->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    auto *header=new QHBoxLayout(tools);
    header->setContentsMargins(16,0,0,0);
    header->setSpacing(1);
    const auto tool=[&](const QString &name,const QString &label,Glyph glyph){
        auto *button=toolButton(glyph,label,17);
        button->setObjectName(name);
        header->addWidget(button);
        return button;
    };
    up=tool("folderUp",tr("返回上一级"),Glyph::Left);
    trail=new FolderTrail(theme,true);
    trail->setObjectName("folderTrail");
    header->addWidget(trail);
    connect(trail,&FolderTrail::activated,this,&WorkspaceBrowser::visit);
    query=new QLineEdit;
    query->setObjectName("folderFilter");
    query->setPlaceholderText(tr("筛选名称、标题和摘要"));
    query->setAccessibleName(query->placeholderText());
    query->setClearButtonEnabled(true);
    query->setMinimumWidth(76);
    query->setFixedHeight(31);
    query->setMaximumWidth(420);
    query->hide();
    header->addWidget(query,2);
    auto *close=tool("folderClose",tr("返回文档"),Glyph::Close);
    close->setFixedSize(25,25);
    close->setIconSize({14,14});
    setGlyph(close,Glyph::Close);
    connect(close,&QToolButton::clicked,this,&WorkspaceBrowser::dismissRequested);
    header->addStretch();
    // Keep filtering, sorting and creation reachable even in a narrow window
    // where the system caption needs all the space for its native controls.
    auto *controls=new QHBoxLayout;
    controls->setContentsMargins(2,0,19,0);
    controls->setSpacing(3);
    column->addLayout(controls);
    scopeLabels={tr("全部"),tr("文件夹"),tr("文件"),tr("已置顶")};
    scopes=new QTabBar;
    scopes->setObjectName("folderScopes");
    scopes->setAccessibleName(tr("按类型筛选"));
    scopes->setDrawBase(false);
    scopes->setExpanding(false);
    scopes->setElideMode(Qt::ElideNone);
    scopes->setIconSize({16,16});
    scopes->setUsesScrollButtons(false);
    scopes->setMinimumWidth(0);
    scopes->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    scopes->setCursor(Qt::PointingHandCursor);
    for (const auto &label:std::as_const(scopeLabels)) scopes->addTab(label);
    controls->addWidget(scopes,1);
    connect(scopes,&QTabBar::currentChanged,this,[this] {
        if (cursor>=0 && history[cursor].beforeFilter)
            history[cursor].beforeFilter=FolderView::Position{};
        updateList();
        if (!query->text().isEmpty() && items->model()->rowCount())
            items->setCurrentIndex(items->model()->index(0,0));
    });
    sort=toolButton(Glyph::Sort,tr("排序"),17);
    sort->setObjectName("folderSort");
    controls->addWidget(sort);
    grid=toolButton(Glyph::Rows,tr("列表视图"),17);
    grid->setObjectName("folderLayout");
    controls->addWidget(grid);
    controls->addSpacing(6);
    create=toolButton(Glyph::Plus,tr("新建"),16);
    create->setObjectName("folderCreate");
    create->setText(tr("新建"));
    create->setProperty("accent",true);
    controls->addWidget(create);
    auto *addMenu=new QMenu(create);
    addMenu->setNoReplayFor(create);
    addMenu->addAction(tr("新建文档"),this,[this]{emit newRequested(folder);});
    addMenu->addAction(tr("新建文件夹…"),this,[this]{emit newFolderRequested(folder);});
    create->setMenu(addMenu);
    create->setPopupMode(QToolButton::InstantPopup);
    auto *sortMenu=new QMenu(sort);
    sortMenu->setNoReplayFor(sort);
    order=new QActionGroup(this);
    for (const auto &label:{tr("按名称"),tr("最近修改优先")}) {
        auto *action=sortMenu->addAction(label);
        action->setCheckable(true);
        order->addAction(action);
    }
    sort->setMenu(sortMenu);
    sort->setPopupMode(QToolButton::InstantPopup);
    connect(grid,&QToolButton::clicked,this,[this]{
        setCompact(!compact);
        this->settings.setValue("folderList",compact);
        focusItems();
    });
    connect(order,&QActionGroup::triggered,this,[this](QAction *action){
        setSort(order->actions().indexOf(action)==1);
        auto saved=this->settings.value("folderSort").toMap();
        if (byTime) saved.insert(sortKey(),true);
        else saved.remove(sortKey());
        this->settings.setValue("folderSort",saved);
        const auto selected=items->currentPath();
        updateList();
        items->restore({selected});
        if (items->currentIndex().isValid()) items->scrollTo(items->currentIndex());
        focusItems();
    });

    items=new FolderView(theme,std::move(icon));
    items->setAccessibleName(tr("文件夹概览"));
    visibleSources.setSingleShot(true);
    visibleSources.setInterval(110);
    connect(&visibleSources,&QTimer::timeout,this,[this]{
        emit visibleSourcesChanged(items->visibleSources());
    });
    connect(items->verticalScrollBar(),&QScrollBar::valueChanged,this,[this]{visibleSources.start();});
    items->viewport()->installEventFilter(this);
    column->addWidget(items,1);
    empty=new QLabel(items->viewport());
    empty->setObjectName("folderEmpty");
    empty->setAlignment(Qt::AlignCenter);
    empty->setWordWrap(true);
    empty->setAttribute(Qt::WA_TransparentForMouseEvents);
    empty->setTextFormat(Qt::PlainText);
    empty->hide();
    setCompact(settings.value("folderList").toBool());
    setFocusProxy(items);
    connect(items,&FolderView::openRequested,this,[this](const QString &path,bool directory){
        if (directory) visit(path);
        else emit openRequested(path);
    });
    connect(items,&FolderView::pinRequested,this,&WorkspaceBrowser::pinRequested);
    connect(items,&QListView::customContextMenuRequested,this,[this](QPoint pos){
        const auto index=items->indexAt(pos);
        if (index.isValid()) items->setCurrentIndex(index);
        emit menuRequested(index.isValid() ? index.data(FolderView::Path).toString() : folder,
                           items->viewport()->mapToGlobal(pos));
    });
    const auto ascend=[this] {
        if (folder!=root) visit(QFileInfo(folder).absolutePath());
    };
    connect(items,&FolderView::upRequested,this,ascend);
    connect(up,&QToolButton::clicked,this,ascend);
    connect(query,&QLineEdit::textChanged,this,[this] {
        if (cursor<0) return;
        auto &here=history[cursor];
        const bool active=!query->text().isEmpty();
        if (active && !here.beforeFilter) {
            here.beforeFilter=pending ? here.position : items->position();
            if (pending) here.position={};
        }
        updateList();
        if (!active && here.beforeFilter) {
            here.position=*here.beforeFilter;
            here.beforeFilter.reset();
            if (!pending) items->restore(here.position);
        } else if (active && items->model()->rowCount()) {
            items->setCurrentIndex(items->model()->index(0,0));
        }
    });
    connect(query,&QLineEdit::returnPressed,this,[this] {
        if (items->currentPath().isEmpty()) return;
        if (items->currentIndex().data(FolderView::Directory).toBool()) visit(items->currentPath());
        else emit openRequested(items->currentPath());
    });
    const auto firstResult=[this] {
        focusItems();
        if (!items->selectionModel()->hasSelection() && items->model()->rowCount())
            items->setCurrentIndex(items->model()->index(0,0));
    };
    new QShortcut(Qt::Key_Down,query,firstResult,Qt::WidgetShortcut);
    new QShortcut(Qt::Key_Down,scopes,firstResult,Qt::WidgetShortcut);
    auto escape=[this] {
        if (query->isHidden()) emit dismissRequested();
        else closeFilter();
    };
    new QShortcut(Qt::Key_Escape,this,escape,Qt::WidgetWithChildrenShortcut);
    new QShortcut(Qt::Key_Escape,tools,escape,Qt::WidgetWithChildrenShortcut);
    tools->installEventFilter(this);
    scopes->installEventFilter(this);
}

void WorkspaceBrowser::setCompact(bool on)
{
    compact=on;
    items->setCompact(on);
    visibleSources.start();
    setGlyph(grid,on ? Glyph::Grid : Glyph::Rows);
    grid->setToolTip(on ? tr("网格视图") : tr("列表视图"));
    grid->setAccessibleName(grid->toolTip());
}

QString WorkspaceBrowser::sortKey() const
{
    return QDir::cleanPath(folder);
}

void WorkspaceBrowser::setSort(bool time)
{
    byTime=time;
    auto *current=order->actions().at(time ? 1 : 0);
    current->setChecked(true);
    sort->setToolTip(current->text());
}

void WorkspaceBrowser::closeFilter()
{
    query->clear();
    query->hide();
    layoutHeader();
    focusItems();
}

void WorkspaceBrowser::find(bool toggle)
{
    if (toggle && !query->isHidden()) {
        closeFilter();
        return;
    }
    query->show();
    layoutHeader();
    query->setFocus();
    query->selectAll();
}

QString WorkspaceBrowser::currentPath() const
{
    return items->currentPath();
}

void WorkspaceBrowser::focusItems()
{
    items->setFocus();
}

void WorkspaceBrowser::reset()
{
    ++revision;
    history.clear();
    cursor=-1;
    folder.clear();
    loadingFolder.clear();
    root.clear();
    items->display({});
    pending=false;
}

void WorkspaceBrowser::saveLocation()
{
    if (cursor<0) return;
    auto &where=history[cursor];
    where.filter=query->text();
    where.scope=FolderView::Scope(scopes->currentIndex());
    if (pending) return;
    where.position=items->position();
}

void WorkspaceBrowser::visit(const QString &directory)
{
    if (root!=workspace.path()) reset();
    if (workspace.path().isEmpty()) return;
    root=workspace.path();
    const auto next=QDir::cleanPath(directory.isEmpty() ? root : directory);
    const auto relative=QDir(root).relativeFilePath(next);
    if (relative==".." || relative.startsWith("../") || QDir::isAbsolutePath(relative)) return;
    saveLocation();
    if (folder==next && cursor>=0 && !pending) {
        // Keep the last frame when returning from a document. A fresh scan
        // reconciles changes while the user can already scroll and filter.
        layoutHeader();
        emit pathChanged();
        refresh();
        focusItems();
        return;
    }
    if (folder!=next) {
        history.resize(cursor+1);
        history.append(Location{next});
        if (history.size()>60) history.removeFirst();
        cursor=history.size()-1;
    }
    showLocation();
}

bool WorkspaceBrowser::canNavigate(int direction) const
{
    return cursor+direction>=0 && cursor+direction<history.size();
}

void WorkspaceBrowser::navigate(int direction)
{
    if (!canNavigate(direction)) return;
    saveLocation();
    cursor+=direction;
    showLocation();
}

void WorkspaceBrowser::showLocation()
{
    const auto &where=history.at(cursor);
    folder=where.path;
    loadingFolder.clear();
    pending=true;
    items->display({});
    empty->hide();
    setSort(settings.value("folderSort").toMap().value(sortKey()).toBool());
    const QSignalBlocker scopeBlock(scopes);
    scopes->setCurrentIndex(where.scope);
    counts={};
    layoutScopes();
    const QSignalBlocker block(query);
    query->setText(where.filter);
    query->setVisible(!where.filter.isEmpty());
    layoutHeader();
    emit pathChanged();
    refresh();
    focusItems();
}

void WorkspaceBrowser::refresh()
{
    if (folder.isEmpty() || root!=workspace.path() || isHidden()) return;
    // Coalesce bursts from the filesystem and the index into one follow-up.
    // Switching folders always starts a fresh request immediately.
    if (loadingFolder==folder) {
        refreshAgain=true;
        return;
    }
    loadingFolder=folder;
    refreshAgain=false;
    const int request=++revision;
    auto *watch=new QFutureWatcher<FolderListing>(this);
    connect(watch,&QFutureWatcher<FolderListing>::finished,this,[this,watch,request] {
        watch->deleteLater();
        if (request!=revision || cursor<0) return;
        loadingFolder.clear();
        auto result=watch->result();
        if (result.directory!=folder) return;
        if (refreshAgain) {
            refresh();
            if (!result.readable) return;
        }
        // A watcher can fire while the user is scrolling, filtering or using
        // the keyboard. Preserve the location at delivery, not at scan start.
        saveLocation();
        pending=false;
        if (!result.readable && folder!=root) {
            // Drop unavailable locations instead of adding an endless
            // missing-folder / root loop to Back and Forward.
            remap(folder,{});
            return;
        }
        items->display(std::move(result.items));
        updateList();
        items->restore(history.at(cursor).position);
        if (items->currentPath().isEmpty() && !query->text().isEmpty() && items->model()->rowCount())
            items->setCurrentIndex(items->model()->index(0,0));
        if (!result.readable) empty->setText(tr("无法读取此文件夹"));
    });
    watch->setFuture(QtConcurrent::run(listFolder,workspace.library(),folder,settings.value("hidden").toBool(),pins));
}

void WorkspaceBrowser::updateList()
{
    const auto scope=FolderView::Scope(scopes->currentIndex());
    counts=items->filter(query->text(),byTime,scope);
    layoutScopes();
    visibleSources.start();
    if (!query->text().isEmpty()) empty->setText(tr("没有匹配的项目"));
    else if (scope==FolderView::PinnedOnly) empty->setText(tr("右键单击文件或文件夹即可置顶"));
    else if (scope==FolderView::Folders) empty->setText(tr("没有子文件夹"));
    else if (scope==FolderView::Files) empty->setText(tr("没有文件"));
    else empty->setText(tr("此文件夹为空"));
    empty->setVisible(!pending && !items->model()->rowCount());
    empty->setGeometry(items->viewport()->rect());
}

void WorkspaceBrowser::layoutScopes()
{
    const bool wide=width()>=550;
    create->setToolButtonStyle(wide ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
    create->setFixedWidth(wide ? create->fontMetrics().horizontalAdvance(create->text())+43 : 32);
    // Use the space granted by the layout, including translated toolbar text.
    const int room=scopes->width();
    const auto metrics=scopes->fontMetrics();
    int full=0,plain=0,numbered=0;
    QStringList labels,numbers;
    for (int i=0;i<scopes->count();++i) {
        numbers << QString::number(counts[i]);
        labels << scopeLabels.at(i)+"  "+numbers.last();
        // 24 px of tab padding and margin, plus rounding at fractional scales.
        full+=metrics.horizontalAdvance(labels.last())+26;
        plain+=metrics.horizontalAdvance(scopeLabels.at(i))+26;
        numbered+=metrics.horizontalAdvance(numbers.last())+26+scopes->iconSize().width()+6;
    }
    const bool symbols=plain>room;
    constexpr Glyph glyphs[]={Glyph::Grid,Glyph::Folder,Glyph::File,Glyph::Pin};
    const auto color=scopes->palette().color(QPalette::WindowText);
    for (int i=0;i<scopes->count();++i) {
        if (symbols && (scopes->tabIcon(i).isNull() || scopeInk!=color))
            scopes->setTabIcon(i,inkk::icon(glyphs[i],color,scopes->iconSize().width()));
        else if (!symbols && !scopes->tabIcon(i).isNull())
            scopes->setTabIcon(i,{});
        QString text=scopeLabels.at(i);
        if (symbols) text=numbered<=room && !pending ? numbers.at(i) : QString();
        else if (full<=room && !pending) text=labels.at(i);
        if (scopes->tabText(i)!=text) scopes->setTabText(i,text);
        const auto &name=pending ? scopeLabels.at(i) : labels.at(i);
        scopes->setTabToolTip(i,name);
#if QT_CONFIG(accessibility)
        scopes->setAccessibleTabName(i,name);
#endif
    }
    scopeInk=color;
}

void WorkspaceBrowser::layoutHeader()
{
    const bool searching=!query->isHidden();
    const int room=tools->width();
    const int margin=room<215 ? 4 : 16;
    if (tools->layout()->contentsMargins().left()!=margin)
        tools->layout()->setContentsMargins(margin,0,0,0);
    up->setVisible(!searching && folder!=root && room>=145);
    trail->setVisible(!searching);
    query->setMaximumWidth(qBound(76,room-margin-30,420));
    if (!searching) {
        const int available=room-margin-28-(up->isHidden() ? 0 : up->width()+1);
        trail->setPath(root,folder,available);
    }
    empty->setGeometry(items->viewport()->rect());
}

void WorkspaceBrowser::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    layoutHeader();
    layoutScopes();
}

bool WorkspaceBrowser::eventFilter(QObject *object,QEvent *event)
{
    if (object==items->viewport()) {
        if (event->type()==QEvent::Hide) {
            visibleSources.stop();
            emit visibleSourcesChanged({});
        } else if (event->type()==QEvent::Show || event->type()==QEvent::Resize) visibleSources.start();
    }
    if (event->type()==QEvent::Resize || event->type()==QEvent::FontChange || event->type()==QEvent::PaletteChange) {
        if (object==tools) layoutHeader();
        if (object==scopes || object==tools) layoutScopes();
    }
    return QWidget::eventFilter(object,event);
}

void WorkspaceBrowser::remap(const QString &from,const QString &to)
{
    auto replace=[&](QString &path) {
        if (path.compare(from,pathCase)==0 || path.startsWith(from+'/',pathCase))
            path=to.isEmpty() ? QString{} : to+path.mid(from.size());
    };
    saveLocation();
    for (auto &location:history) {
        replace(location.path);
        replace(location.position.selected);
        replace(location.position.top);
        if (location.beforeFilter) {
            replace(location.beforeFilter->selected);
            replace(location.beforeFilter->top);
        }
    }
    for (int i=history.size()-1;i>=0;--i) {
        if (!history.at(i).path.isEmpty()) continue;
        history.removeAt(i);
        if (cursor>=i) --cursor;
    }
    if (cursor<0 && !root.isEmpty()) {
        if (history.isEmpty() || history.constFirst().path!=root) history.prepend(Location{root});
        cursor=0;
    }
    for (int i=history.size()-1;i>0;--i) {
        if (history.at(i).path!=history.at(i-1).path) continue;
        history.removeAt(i);
        if (cursor>=i) --cursor;
    }
    if (cursor>=0 && (folder!=history.at(cursor).path || items->currentPath()!=history.at(cursor).position.selected)) {
        folder=history.at(cursor).path;
        if (!isHidden()) showLocation();
        else {
            pending=true;
            items->display({});
        }
    } else if (!isHidden()) emit pathChanged();
}

} // namespace inkk
