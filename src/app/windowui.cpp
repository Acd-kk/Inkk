#include "mainwindow.h"
#include "ui/appearance.h"
#include "ui/shortcuts.h"
#include "ui/documenttabs.h"
#include "ui/foldertrail.h"
#include "ui/workspacebrowser.h"
#include "documents/guides.h"
#include "workspace/graph.h"
#include "markdown/markdowncommands.h"
#include "editor/markdowneditor.h"
#include "editor/linkpopup.h"
#include "preview/markdownpreview.h"
#include "ui/searchbar.h"
#include "ui/resultdelegate.h"
#include "ui/workspacetree.h"

#include <QButtonGroup>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSizeGrip>
#include <QFileInfo>
#include <QShortcut>
#include <QSplitter>
#include <QToolButton>
#include <QTabBar>
#include <QStackedWidget>
#include <QStyleOptionToolButton>
#include <QPushButton>
#include <QProgressBar>

namespace inkk {
namespace {

constexpr int titleHeight = 42;
constexpr int footerHeight = 38;

#ifdef Q_OS_WIN
class CaptionButton final : public QToolButton
{
public:
    CaptionButton(const QString &name, Glyph glyph, const QString &label)
    {
        setObjectName(name);
        setAccessibleName(label);
        setProperty("caption",true);
        setFocusPolicy(Qt::TabFocus);
        setFixedSize(44,titleHeight-1);
        setIconSize({15,15});
        setGlyph(this,glyph);
        if (glyph == Glyph::Close)
            whiteCross = inkk::icon(glyph,Qt::white,iconSize().width());
    }

protected:
    void initStyleOption(QStyleOptionToolButton *option) const override
    {
        QToolButton::initStyleOption(option);
        // Keyboard and touch presses can show the red background without a hover.
        if (!whiteCross.isNull() && (option->state & (QStyle::State_MouseOver | QStyle::State_Sunken)))
            option->icon = whiteCross;
    }

private:
    QIcon whiteCross;
};
#endif

class CornerGrip final : public QSizeGrip
{
public:
    explicit CornerGrip(QWidget *parent) : QSizeGrip(parent)
    {
        setObjectName("cornerGrip");
        setFixedSize(17,17);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto color = palette().color(QPalette::WindowText);
        color.setAlpha(underMouse() ? 165 : 82);
        painter.setPen(QPen(color,1.3,Qt::SolidLine,Qt::RoundCap));
        for (const int d : {4,8})
            painter.drawLine(width()-5-d,height()-5,width()-5,height()-5-d);
    }
};

QWidget *panel(QString name)
{
    auto *w = new QWidget;
    w->setObjectName(name);
    w->setAttribute(Qt::WA_StyledBackground);
    return w;
}

QHBoxLayout *row(QWidget *parent, int padding, int spacing)
{
    auto *line = new QHBoxLayout(parent);
    line->setContentsMargins(padding, 0, padding, 0);
    line->setSpacing(spacing);
    return line;
}

QLabel *label(QString name, QString text = {})
{
    auto *l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(name);
    return l;
}

QListWidget *sideList(QString name)
{
    auto *list = new QListWidget;
    list->setObjectName(name);
    list->setFrameStyle(QFrame::NoFrame);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setTextElideMode(Qt::ElideRight);
    list->setIconSize({17, 17});
    list->viewport()->setCursor(Qt::PointingHandCursor);
    list->setSpacing(1);
    return list;
}

void menuAt(QToolButton *button, QMenu *menu)
{
    QObject::connect(menu,&QMenu::aboutToShow,button,[button] { button->setDown(true); });
    QObject::connect(menu,&QMenu::aboutToHide,button,[button] { button->setDown(false); });
    QObject::connect(button, &QToolButton::clicked, menu, [button, menu] {
        if (menu->isVisible()) {
            menu->close();
            return;
        }
        const bool below = button->mapTo(button->window(), QPoint()).y() < button->window()->height() / 2;
        const bool right=button->mapTo(button->window(),QPoint()).x()>button->window()->width()/2;
        // A second click should close the popup, not replay the same press
        // on its trigger and immediately reopen it.
        menu->setNoReplayFor(button);
        const auto size=menu->sizeHint();
        const int frame=menu->style()->pixelMetric(QStyle::PM_MenuPanelWidth,nullptr,menu);
        const int x=right ? button->width()-size.width()+frame : -frame;
        const int y=below ? button->height()+4-frame : -size.height()-4+frame;
        menu->popup(button->mapToGlobal(QPoint(x,y)));
    });
}

} // namespace

void MainWindow::buildUi()
{
    auto *page = panel("page");
    auto *root = new QVBoxLayout(page);
    root->setContentsMargins(0,0,0,0);
    root->setSpacing(0);
    editor = new MarkdownEditor;
    preview = new MarkdownPreview(nullptr,MarkdownPreview::Column::Centered);
    preview->setObjectName("preview");
    preview->setAccessibleName(tr("排版预览"));
    pages = new QSplitter;
    pages->setObjectName("pages");
    pages->setHandleWidth(1);
    pages->setChildrenCollapsible(false);
    pages->addWidget(editor);
    pages->addWidget(preview);
    pages->setSizes({500, 500});
    registerActions();
    createMenus();
    root->addWidget(topBar = buildTitleBar());
    root->addWidget(deck = panel("deck"), 1);
    auto *columns = row(deck, 0, 0);
    overlayShade = panel("overlayShade");
    overlayShade->setParent(deck);
    overlayShade->hide();
    sidebar = buildSidebar();
    columns->addWidget(sidebar);
    sideGrip = new QWidget(deck);
    sideGrip->setObjectName("sideGrip");
    sideGrip->setCursor(Qt::SplitHCursor);
    sideGrip->setToolTip(tr("拖动调整侧栏宽度，双击还原"));
    sideWidth = qBound(198, settings.value("sideWidth",248).toInt(), 510);
    writing = panel("writing");
    auto *main = new QVBoxLayout(writing);
    main->setContentsMargins(0,0,0,0);
    main->setSpacing(0);
    columns->addWidget(writing,1);
    main->addWidget(toolbar = buildTools());
    main->addWidget(notice = buildNotice());
    main->addWidget(search = new SearchBar(editor));
    main->addWidget(progress = new QProgressBar);
    progress->setFixedHeight(2);
    progress->setRange(0,1000);
    progress->setTextVisible(false);
    prepareDrawer();
    main->addWidget(body, 1);
    main->addWidget(status = buildStatus());
    prepareBrowser();
    setCentralWidget(page);
    linkPopup = new LinkPopup(editor,preview,deck,[this]{
        return qMakePair(active ? active->path : QString{},navigationLibrary());
    });
    connect(&workspace,&WorkspaceIndex::changed,linkPopup,&LinkPopup::reset);
    exitFocus = toolButton(Glyph::ExitFocus,tr("退出沉浸写作"),17);
    exitFocus->setObjectName("exitFocus");
    exitFocus->setParent(deck);
    exitFocus->setToolTip(tr("退出沉浸写作")+"\tEsc");
    exitFocus->setFocusPolicy(Qt::NoFocus);
    exitFocus->setMouseTracking(true);
    exitFocus->hide();
    connect(exitFocus,&QToolButton::clicked,this,&MainWindow::toggleFocus);
    showSidebar(qBound(0,settings.value("sidebarSection").toInt(),2),false);
    auto escape = [this] {
        if (floating) focusPage();
        else if (search->isVisible()) search->dismiss();
        else if (focused) toggleFocus();
        else if (!drawer->isHidden()) showDrawer(nullptr);
        else if (sidebar->isAncestorOf(focusWidget())) focusPage();
        else if (view == Preview) switchView(View(active->editMode));
        else if (editor->textCursor().hasSelection()) {
            auto c = editor->textCursor();
            c.clearSelection();
            editor->setTextCursor(c);
        } else editor->setFocus();
    };
    for (QWidget *w : QList<QWidget *>{editor, preview})
        new QShortcut(Qt::Key_Escape, w, escape, Qt::WidgetShortcut);
    new QShortcut(Qt::Key_Escape, sidebar, escape, Qt::WidgetWithChildrenShortcut);
    new QShortcut(Qt::Key_Space, documents, [this] { activateItem(documents->currentItem(),true); }, Qt::WidgetShortcut);
}

SidebarSurface *MainWindow::buildSidebar()
{
    auto *bar = new SidebarSurface("sidebar",style.colors);
    auto *column = new QVBoxLayout(bar);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto *header = panel("sideHeader");
    header->setFixedHeight(46);
    auto *tools = row(header,11,1);
    sideTitle = label("sideTitle");
    sideTitle->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    tools->addWidget(sideTitle,1);
    column->addWidget(header);

    sidePages = new QStackedWidget;
    sidePages->setObjectName("sidePages");
    sidePages->setContentsMargins(10,0,10,0);
    auto *files = new QWidget;
    auto *fileList = new QVBoxLayout(files);
    fileList->setContentsMargins(0,0,0,0);
    fileList->setSpacing(4);
    filesTop = panel("filesTop");
    auto *location = row(filesTop,0,0);
    workspaceButton = toolButton(Glyph::Down,tr("工作区选项"),14);
    workspaceButton->setObjectName("workspace");
    workspaceButton->setLayoutDirection(Qt::RightToLeft);
    workspaceButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    workspaceButton->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    workspaceButton->setMinimumWidth(46);
    workspaceButton->setMaximumWidth(QWIDGETSIZE_MAX);
    location->addWidget(workspaceButton);
    location->addStretch();
    tools->addWidget(filesTop,1);
    auto *open = toolButton(Glyph::Open,tr("打开文件或文件夹"),17);
    open->setObjectName("openLocation");
    tools->addWidget(open);
    menuAt(open,folderMenu);
    browserButton = toolButton(Glyph::Grid,action["browse"]->text(),17);
    browserButton->setObjectName("browseFolder");
    browserButton->setCheckable(true);
    connect(browserButton,&QToolButton::clicked,action["browse"],&QAction::trigger);
    tools->addWidget(browserButton);
    auto *find = toolButton(Glyph::Search,tr("搜索工作区正文"),17);
    find->setObjectName("workspaceSearch");
    tools->addWidget(find);
    connect(find,&QToolButton::clicked,action["fullSearch"],&QAction::trigger);
    auto *treeMenu = new QMenu(bar);
    for (const auto *key : {"browse","open","folder","newFolder","closeFolder","refresh","hidden","fullSearch","clearRecent"})
        treeMenu->addAction(action[key]);
    menuAt(workspaceButton, treeMenu);

    documents = new WorkspaceTree(style.colors);
    documents->setAccessibleName(tr("文档列表"));
    connect(documents,&WorkspaceTree::refreshRequested,this,&MainWindow::populateDocuments,Qt::QueuedConnection);
    connect(documents,&QTreeWidget::customContextMenuRequested,this,&MainWindow::treeContextMenu);
    connect(documents,&QTreeWidget::itemClicked,this,[this](QTreeWidgetItem *item){
        const bool browse=!QGuiApplication::keyboardModifiers().testAnyFlags(Qt::ControlModifier|Qt::ShiftModifier);
        activateItem(item,false,browse);
    });
    connect(documents,&QTreeWidget::itemDoubleClicked,this,[this](QTreeWidgetItem *item){
        // The first click opened the file. Return focus without opening it twice.
        if (!active || item->data(0,Qt::UserRole)!="file") return;
        const auto path=item->data(0,Qt::UserRole+1).toString();
        if (active->path==path || fileIdentity(active->path)==fileIdentity(path)) {
            keepTab(tabs->currentIndex());
            focusWriting();
        }
    });
    connect(documents,&QTreeWidget::itemExpanded,this,[this](QTreeWidgetItem *item){
        expandedPaths.insert(item->data(0,Qt::UserRole+1).toString());
        expandFolder(item);
    });
    connect(documents,&QTreeWidget::itemCollapsed,this,[this](QTreeWidgetItem *item){
        expandedPaths.remove(item->data(0,Qt::UserRole+1).toString());
    });
    for (auto key : {Qt::Key_Return,Qt::Key_Enter})
        new QShortcut(key,documents,[this]{activateItem(documents->currentItem());},Qt::WidgetShortcut);
    fileList->addWidget(documents, 1);

    openFiles = panel("openFiles");
    auto *empty = new QVBoxLayout(openFiles);
    empty->setContentsMargins(0, 4, 0, 12);
    empty->setSpacing(3);
    auto shortcut = [&](Glyph glyph,const QString &key) {
        auto *act = action[key];
        auto *button = toolButton(glyph,act->text(),17);
        button->setObjectName("start."+key);
        button->setProperty("start",true);
        button->setText(" " + (key=="guide0" ? tr("使用指南") : QString(act->text()).remove(QChar(0x2026))));
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setMinimumSize(0,34);
        button->setMaximumWidth(QWIDGETSIZE_MAX);
        button->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        connect(button,&QToolButton::clicked,act,&QAction::trigger);
        empty->addWidget(button);
    };
    shortcut(Glyph::Document,"open");
    shortcut(Glyph::Open,"folder");
    shortcut(Glyph::Outline,"guide0");
    empty->addStretch();
    fileList->addWidget(openFiles,1);
    sidePages->addWidget(files);
    outline = sideList("outline");
    outline->setAccessibleName(tr("文档大纲"));
    outline->setMinimumHeight(45);
    sidePages->addWidget(outline);
    linkList = sideList("documentLinks");
    linkList->setItemDelegate(new ResultDelegate(style.colors,linkList));
    linkList->setAccessibleName(action["links"]->text());
    linkList->setUniformItemSizes(false);
    linkList->setMouseTracking(true);
    linkList->setMinimumHeight(45);
    sidePages->addWidget(linkList);
    bar->track(documents);
    bar->track(outline);
    bar->track(linkList);
    connect(sidePages,&QStackedWidget::currentChanged,bar,qOverload<>(&QWidget::update));
    connect(linkList,&QListWidget::itemClicked,this,&MainWindow::followReference);
    for (auto key : {Qt::Key_Return,Qt::Key_Enter,Qt::Key_Space})
        new QShortcut(key,linkList,[this]{followReference(linkList->currentItem());},Qt::WidgetShortcut);
    column->addWidget(sidePages,1);
    auto *footer = panel("sideFooter");
    footer->setFixedHeight(44);
    auto *foot = row(footer,9,1);
    auto *prefs = toolButton(Glyph::Settings,tr("设置"),18);
    prefs->setObjectName("openPreferences");
    prefs->setText(tr(" 设置"));
    prefs->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    prefs->setMinimumWidth(68);
    prefs->setMaximumWidth(114);
    connect(prefs,&QToolButton::clicked,action["preferences"],&QAction::trigger);
    foot->addWidget(prefs);
    foot->addStretch();
    auto section = [&](const QString &name, const QString &key, int index, Glyph glyph) {
        auto *b = toolButton(glyph, action[key]->text(),17);
        b->setObjectName(name);
        b->setCheckable(true);
        b->setFixedSize(28,30);
        foot->addWidget(b);
        connect(b,&QToolButton::clicked,this,[this,index]{showSidebar(index);});
        return b;
    };
    fileSection = section("filesSection","files",0,Glyph::Folder);
    outlineSection = section("outlineSection","outline",1,Glyph::Outline);
    linkSection = section("linksSection","links",2,Glyph::Link);
    auto *graphButton = toolButton(Glyph::Graph,tr("知识图谱"),17);
    graphButton->setObjectName("openGraph");
    graphButton->setFixedSize(28,30);
    connect(graphButton,&QToolButton::clicked,action["graph"],&QAction::trigger);
    foot->addWidget(graphButton);
    foot->addWidget(themeButton = toolButton(Glyph::Moon,tr("切换深色模式"),17));
    themeButton->setObjectName("theme");
    themeButton->setFixedSize(28,30);
    connect(themeButton,&QToolButton::clicked,action["theme"],&QAction::trigger);
    column->addWidget(footer);
    connect(outline,&QListWidget::itemClicked,this,[this](QListWidgetItem *item){jumpHeading(outline->row(item));});
    for (auto key : {Qt::Key_Return,Qt::Key_Enter,Qt::Key_Space})
        new QShortcut(key,outline,[this]{jumpHeading(outline->currentRow());},Qt::WidgetShortcut);
    return bar;
}

TabStrip *MainWindow::buildTabs(int height)
{
    auto *strip = new TabStrip(height,tr("新建标签页"),tr("所有标签页"));
    tabs = strip->bar;
    connect(strip->list,&QToolButton::clicked,this,&MainWindow::showTabList);
    connect(strip->add,&QToolButton::clicked,action["new"],&QAction::trigger);
    connect(tabs,&QTabBar::tabCloseRequested,this,&MainWindow::closeTab);
    connect(tabs,&QTabBar::tabBarDoubleClicked,this,&MainWindow::keepTab);
    connect(tabs,&QTabBar::currentChanged,this,&MainWindow::switchTab);
    connect(tabs,&QTabBar::tabBarClicked,this,[this](int index) {
        if (index>=0 && index==tabs->currentIndex()) {
            focusWriting();
            tabStrip->arrange(true);
        }
    });
    connect(tabs,&QTabBar::tabMoved,this,[this](int from, int to){notes.move(from,to);});
    connect(tabs,&QTabBar::customContextMenuRequested,this,&MainWindow::tabMenu);
    return strip;
}


QWidget *MainWindow::buildNotice()
{
    auto *bar = panel("notice");
    auto *line = row(bar,16,6);
    bar->setFixedHeight(46);
    line->addWidget(noticeLabel = label("noticeText"),1);
    auto *review = new QPushButton;
    review->setObjectName("review");
    line->addWidget(review);
    auto *saveCopy = new QPushButton(tr("另存为"));
    saveCopy->setObjectName("saveCopy");
    line->addWidget(saveCopy);
    auto *dismiss = toolButton(Glyph::Close,tr("稍后处理"),16);
    line->addWidget(dismiss);
    connect(dismiss,&QToolButton::clicked,this,[this]{ noticeHidden = true; updateNotice(); });
    connect(review,&QPushButton::clicked,this,[this]{
        if (active->conflict) reloadFromDisk();
        else recoverDrafts();
    });
    connect(saveCopy, &QPushButton::clicked, this, [this] { save(true); });
    return bar;
}

QWidget *MainWindow::buildTitleBar()
{
    auto *bar = panel("topbar");
    bar->setFixedHeight(titleHeight);
    auto *line = row(bar, 0, 0);
    navBar = new SidebarSurface("navigation",style.colors,SidebarSurface::Caption);
    auto *nav = row(navBar, 9, 2);
    auto *menu = toolButton(Glyph::Menu,tr("文件操作"),17);
    menu->setObjectName("fileMenuButton");
    menuAt(menu,fileMenu);
    nav->addWidget(menu);
    panelButton = toolButton(Glyph::Panel,tr("显示或隐藏侧栏"),18);
    panelButton->setObjectName("panelButton");
    connect(panelButton,&QToolButton::clicked,this,&MainWindow::togglePanel);
    nav->addSpacing(4);
    for (const auto &key : {QString("back"),QString("forward")}) {
        auto *a = action[key];
        auto *b = toolButton(key=="back" ? Glyph::Back : Glyph::Forward, a->text(),16);
        b->setObjectName(key);
        b->setFixedSize(28,30);
        b->setEnabled(a->isEnabled());
        connect(a,&QAction::enabledChanged,b,&QWidget::setEnabled);
        connect(b,&QToolButton::clicked,a,&QAction::trigger);
        nav->addWidget(b);
    }
    nav->addStretch(1);
    nav->addWidget(panelButton);
    line->addWidget(navBar);
    trail = new FolderTrail(style.colors);
    trail->setObjectName("tabTrail");
    trail->hide();
    line->addWidget(trail);
    connect(trail,&FolderTrail::activated,this,&MainWindow::browseFolder);
    line->addWidget(tabStrip = buildTabs(titleHeight),1);
#ifdef Q_OS_WIN
    // Leave a draggable patch of caption even when the tab strip is full.
    line->addSpacing(36);
#endif
    saveButton = toolButton(Glyph::Save,tr("保存"),17);
    saveButton->setObjectName("saveButton");
    connect(action["save"],&QAction::enabledChanged,this,&MainWindow::fitTitleActions);
    connect(saveButton,&QToolButton::clicked,action["save"],&QAction::trigger);
    line->addWidget(saveButton);
    findButton = toolButton(Glyph::Search,tr("查找"),17);
    findButton->setObjectName("findButton");
    connect(action["find"],&QAction::enabledChanged,this,&MainWindow::fitTitleActions);
    connect(findButton,&QToolButton::clicked,this,[this]{
        if (browsing()) browser->find(true);
        else action["find"]->trigger();
    });
    line->addWidget(findButton);
    auto *more = toolButton(Glyph::More,tr("更多操作"),19);
    more->setObjectName("moreButton");
    menuAt(more,moreMenu);
    line->addWidget(more);
#ifdef Q_OS_WIN
    addDivider(line);
    auto *minimize = new CaptionButton("minimize", Glyph::Minimize, tr("最小化"));
    maximizeButton = new CaptionButton("maximize", Glyph::Maximize, tr("最大化"));
    auto *close = new CaptionButton("close", Glyph::Close, tr("关闭"));
    line->addWidget(minimize);
    line->addWidget(maximizeButton);
    line->addWidget(close);
    connect(minimize, &QToolButton::clicked, this, &QWidget::showMinimized);
    connect(maximizeButton, &QToolButton::clicked, this, [this] {
        isMaximized() ? showNormal() : showMaximized();
    });
    connect(close, &QToolButton::clicked, this, &QWidget::close);
#else
    line->addSpacing(9);
#endif
    return bar;
}

void MainWindow::fitTitleActions()
{
    // Keep a complete tab and the draggable caption. Both commands remain
    // available from their menus and shortcuts in narrow snapped windows.
    saveButton->setVisible(!browsing() && width()>=520 && action["save"]->isEnabled());
    findButton->setVisible(width()>=555 && action["find"]->isEnabled());
}

QWidget *MainWindow::buildTools()
{
    auto *bar = panel("toolbar");
    bar->setFixedHeight(42);
    auto *tools = row(bar, 8, 1);
    auto *undo = toolButton(Glyph::Undo, tr("撤销\t%1").arg(shortcuts::native(QKeySequence::Undo)));
    auto *redo = toolButton(Glyph::Redo, tr("重做\t%1").arg(shortcuts::native(QKeySequence::Redo)));
    tools->addWidget(undo);
    tools->addWidget(redo);
    undo->setEnabled(false);
    redo->setEnabled(false);
    connect(undo, &QToolButton::clicked, editor, &QTextEdit::undo);
    connect(redo, &QToolButton::clicked, editor, &QTextEdit::redo);
    connect(editor, &QTextEdit::undoAvailable, undo, &QToolButton::setEnabled);
    connect(editor, &QTextEdit::redoAvailable, redo, &QToolButton::setEnabled);
    addDivider(tools);
    auto *headings = new QMenu(bar);
    auto *h = toolButton(Glyph::Heading, tr("段落样式"), 19);
    h->setFixedWidth(45);
    h->setText("⌄");
    h->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    menuAt(h, headings);
    tools->addWidget(h);
    for (const auto *key : {"body","h1","h2","h3","h4","h5","h6","codeBlock","rule"})
        headings->addAction(action[key]);
    auto command = [&](Glyph glyph, const QString &key) {
        auto *button = toolButton(glyph, action[key]->text(), 18);
        tools->addWidget(button);
        connect(button,&QToolButton::clicked,action[key],&QAction::trigger);
    };
    command(Glyph::Bold,"bold");
    command(Glyph::Italic,"italic");
    command(Glyph::Strike,"strike");
    command(Glyph::Code,"code");
    addDivider(tools);
    command(Glyph::List,"bullet");
    command(Glyph::Numbered,"number");
    command(Glyph::Task,"task");
    command(Glyph::Quote,"quote");
    addDivider(tools);
    command(Glyph::Link,"link");
    command(Glyph::Image,"image");
    command(Glyph::Plus,"insert");
    tools->addStretch();
    auto *hide = toolButton(Glyph::Close,tr("隐藏格式工具栏"),15);
    connect(hide,&QToolButton::clicked,action["toolbar"],&QAction::trigger);
    tools->addWidget(hide);
    // Let the button padding contract before taking any commands away.
    for (auto *button : bar->findChildren<QToolButton *>(Qt::FindDirectChildrenOnly)) {
        button->setMinimumWidth(button==h ? 36 : 26);
        button->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    }
    return bar;
}

QWidget *MainWindow::buildStatus()
{
    auto *bar = panel("statusbar");
    bar->setFixedHeight(footerHeight);
    auto *line = row(bar, 0, 0);
    line->setContentsMargins(18,0,0,0);
    line->addWidget(stateLabel = label("status"));
    stateLabel->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
    stateLabel->setMinimumWidth(32);
    statsLabel=new QToolButton;
    statsLabel->setObjectName("statisticsButton");
    posLabel=new QToolButton;
    posLabel->setObjectName("cursorButton");
    for (auto *item:{statsLabel,posLabel}) {
        item->setProperty("information",true);
        item->setCursor(Qt::PointingHandCursor);
        item->setFocusPolicy(Qt::TabFocus);
        item->setFixedHeight(26);
        line->addWidget(item);
    }
    connect(statsLabel,&QToolButton::clicked,this,&MainWindow::showStatistics);
    connect(posLabel,&QToolButton::clicked,this,[this]{
        const auto cursor=editor->textCursor();
        if (cursor.hasSelection()) showStatistics();
        else paletteDialog(false,false,cursor.blockNumber()+1);
    });
    encodingLabel=label("status");
    encodingLabel->setContentsMargins(10,0,0,0);
    line->addWidget(encodingLabel);
    line->addStretch();
    sectionButton = toolButton(Glyph::Outline,action["jumpHeading"]->text(),16);
    sectionButton->setObjectName("sectionJump");
    sectionButton->setFixedHeight(27);
    sectionButton->hide();
    line->addWidget(sectionButton);
    line->addSpacing(12);
    connect(sectionButton,&QToolButton::clicked,action["jumpHeading"],&QAction::trigger);
    modes = new QButtonGroup(this);
    const QList<Glyph> glyphs{Glyph::Edit, Glyph::Split, Glyph::Eye, Glyph::Code};
    const QStringList names{tr("写作"), tr("分栏"), tr("阅读"), tr("源码")};
    const QStringList keys{"edit","split","preview","source"};
    for (int i : {0,3,1,2}) {
        auto *b = toolButton(glyphs[i],names[i],16);
        b->setObjectName("mode" + QString::number(i));
        b->setProperty("mode",keys[i]);
        b->setCheckable(true);
        b->setFixedSize(32,27);
        line->addWidget(b);
        modes->addButton(b,i);
    }
    connect(modes,&QButtonGroup::idClicked,this,[this](int id) { switchView(View(id)); });
    fileTools=panel("fileTools");
    auto *controls=row(fileTools,0,2);
    auto control=[&](Glyph icon, const QString &name, const QString &tip) {
        auto *button=toolButton(icon,tip,15);
        button->setObjectName(name);
        button->setFixedSize(26,25);
        controls->addWidget(button);
        return button;
    };
    pageBack=control(Glyph::Left,"pageBack",tr("上一页"));
    controls->addWidget(pageCount=label("status"));
    pageNext=control(Glyph::Right,"pageNext",tr("下一页"));
    connect(pageBack,&QToolButton::clicked,this,[this]{preview->filePage(-1);});
    connect(pageNext,&QToolButton::clicked,this,[this]{preview->filePage(1);});
    auto *smaller=control(Glyph::Minimize,"zoomOut",tr("缩小"));
    fileZoom=new QToolButton;
    fileZoom->setObjectName("fileZoom");
    fileZoom->setToolTip(tr("重置缩放"));
    fileZoom->setFixedSize(48,25);
    controls->addWidget(fileZoom);
    auto *larger=control(Glyph::Plus,"zoomIn",tr("放大"));
    connect(smaller,&QToolButton::clicked,this,[this]{preview->zoomFile(-1);});
    connect(fileZoom,&QToolButton::clicked,this,[this]{preview->zoomFile(0);});
    connect(larger,&QToolButton::clicked,this,[this]{preview->zoomFile(1);});
    controls->addSpacing(8);
    openExternal=toolButton(Glyph::External,tr("用系统应用打开"),16);
    openExternal->setObjectName("openExternal");
    openExternal->setFixedHeight(25);
    controls->addWidget(openExternal);
    connect(openExternal,&QToolButton::clicked,this,[this]{
        if (!active || !active->previewOnly) return;
        const auto &path=active->path;
        const bool opened=previewFormat(path) ? openWithDefaultApplication(path)
            : QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
        if (!opened) notify(tr("无法打开，请检查系统默认应用"));
    });
    fileTools->hide();
    line->addWidget(fileTools);
    addDivider(line);
    line->addWidget(focusButton = toolButton(Glyph::Focus, tr("沉浸写作"), 15));
    focusButton->setFixedSize(30,27);
    connect(focusButton, &QToolButton::clicked, this, &MainWindow::toggleFocus);
    line->addSpacing(6);
    line->addWidget(new CornerGrip(bar),0,Qt::AlignBottom);
    return bar;
}

} // namespace inkk
