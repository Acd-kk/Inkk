#include "mainwindow.h"
#include "ui/appearance.h"
#include "ui/shortcuts.h"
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
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSizeGrip>
#include <QWheelEvent>
#include <QFileInfo>
#include <QShortcut>
#include <QSplitter>
#include <QToolButton>
#include <QTabBar>
#include <QStackedWidget>
#include <QStyleOptionTab>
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

// The tab bar shares the window caption. Unoccupied space remains draggable.
class DocumentTabs final : public QTabBar
{
public:
    int widthLimit=230;
    bool uniform=false;
    QSize tabSizeHint(int index) const override
    {
        if (uniform) return {widthLimit,height()};
        const auto &fm = fontMetrics();
        return {qBound(102, fm.horizontalAdvance(tabText(index)) + 60, widthLimit), height()};
    }

    QSize minimumTabSizeHint(int index) const override
    {
        return {qMin(102, tabSizeHint(index).width()), height()};
    }

protected:
    void initStyleOption(QStyleOptionTab *option,int index) const override
    {
        QTabBar::initStyleOption(option,index);
        const QString name=tabText(index);
        if ((widthLimit>=180 && option->text==name) ||
            !name.endsWith(".md",Qt::CaseInsensitive) || name.size()<=3)
            return;
        // In a short tab the distinguishing part of the name is more useful
        // than its extension. Leave the actual tab text and tooltip intact.
        const int room=qMax(1,option->rect.width()-54);
        option->text=option->fontMetrics.elidedText(name.chopped(3),Qt::ElideRight,room,Qt::TextShowMnemonic);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::MiddleButton) {
            middle = tabAt(event->pos());
            event->accept();
        } else QTabBar::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::MiddleButton) {
            if (middle >= 0 && middle == tabAt(event->pos())) emit tabCloseRequested(middle);
            middle = -1;
            event->accept();
        } else QTabBar::mouseReleaseEvent(event);
    }

private:
    int middle = -1;
};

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
    auto *main = new QVBoxLayout;
    main->setSpacing(0);
    columns->addLayout(main,1);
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
        if (floating) focusWriting();
        else if (search->isVisible()) search->dismiss();
        else if (focused) toggleFocus();
        else if (!drawer->isHidden()) showDrawer(nullptr);
        else if (sidebar->isAncestorOf(focusWidget())) focusWriting();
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

QWidget *MainWindow::buildSidebar()
{
    auto *bar = panel("sidebar");
    auto *column = new QVBoxLayout(bar);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto *header = panel("sideHeader");
    header->setFixedHeight(49);
    auto *sections = row(header,12,3);
    auto section = [&](const QString &name, const QString &title, int index, Glyph glyph) {
        auto *b = new QToolButton;
        b->setObjectName(name);
        b->setProperty("section",true);
        b->setText(title);
        b->setAccessibleName(title);
        b->setIconSize({16,16});
        setGlyph(b,glyph);
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::TabFocus);
        b->setFixedHeight(30);
        sections->addWidget(b);
        connect(b,&QToolButton::clicked,this,[this,index]{showSidebar(index);});
        return b;
    };
    fileSection = section("filesSection",tr("文件"),0,Glyph::Folder);
    outlineSection = section("outlineSection",tr("大纲"),1,Glyph::Outline);
    linkSection = section("linksSection",tr("链接"),2,Glyph::Link);
    sections->addStretch();
    auto *find = toolButton(Glyph::Search,tr("搜索工作区正文"),17);
    find->setObjectName("workspaceSearch");
    sections->addWidget(find);
    connect(find,&QToolButton::clicked,action["fullSearch"],&QAction::trigger);
    column->addWidget(header);

    sidePages = new QStackedWidget;
    sidePages->setObjectName("sidePages");
    sidePages->setContentsMargins(10,0,10,0);
    auto *files = new QWidget;
    auto *fileList = new QVBoxLayout(files);
    fileList->setContentsMargins(0,0,0,0);
    fileList->setSpacing(4);
    filesTop = panel("filesTop");
    auto *location = row(filesTop,2,2);
    workspaceButton = toolButton(Glyph::Down,tr("工作区选项"),14);
    workspaceButton->setObjectName("workspace");
    workspaceButton->setLayoutDirection(Qt::RightToLeft);
    workspaceButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    workspaceButton->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    workspaceButton->setMinimumWidth(46);
    workspaceButton->setMaximumWidth(QWIDGETSIZE_MAX);
    location->addWidget(workspaceButton);
    location->addStretch();
    auto *open = toolButton(Glyph::Open,tr("打开文件或文件夹"),17);
    open->setObjectName("openLocation");
    location->addWidget(open);
    menuAt(open,folderMenu);
    auto *treeMenu = new QMenu(bar);
    for (const auto *key : {"folder","newFolder","closeFolder","refresh","hidden","fullSearch","clearRecent"})
        treeMenu->addAction(action[key]);
    menuAt(workspaceButton, treeMenu);
    fileList->addWidget(filesTop);

    documents = new WorkspaceTree(style.colors);
    documents->setAccessibleName(tr("文档列表"));
    connect(documents,&WorkspaceTree::refreshRequested,this,&MainWindow::populateDocuments,Qt::QueuedConnection);
    connect(documents,&QTreeWidget::customContextMenuRequested,this,&MainWindow::treeContextMenu);
    connect(documents,&QTreeWidget::itemClicked,this,[this](QTreeWidgetItem *item){activateItem(item);});
    connect(documents,&QTreeWidget::itemDoubleClicked,this,[this](QTreeWidgetItem *item){
        // The first click opened the file. Return focus without opening it twice.
        if (!active || item->data(0,Qt::UserRole)!="file") return;
        const auto path=item->data(0,Qt::UserRole+1).toString();
        if (active->path==path || fileIdentity(active->path)==fileIdentity(path)) focusWriting();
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
    empty->addStretch();
    shortcut(Glyph::Outline,"guide0");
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
    connect(linkList,&QListWidget::itemClicked,this,&MainWindow::followReference);
    for (auto key : {Qt::Key_Return,Qt::Key_Enter,Qt::Key_Space})
        new QShortcut(key,linkList,[this]{followReference(linkList->currentItem());},Qt::WidgetShortcut);
    column->addWidget(sidePages,1);
    auto *footer = panel("sideFooter");
    footer->setFixedHeight(footerHeight);
    auto *foot = row(footer,11,2);
    auto *prefs = toolButton(Glyph::Settings,tr("设置"),18);
    prefs->setObjectName("openPreferences");
    prefs->setText(tr(" 设置"));
    prefs->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    prefs->setMinimumWidth(68);
    prefs->setMaximumWidth(114);
    connect(prefs,&QToolButton::clicked,action["preferences"],&QAction::trigger);
    foot->addWidget(prefs);
    foot->addStretch();
    auto *graphButton = toolButton(Glyph::Graph,tr("知识图谱"),17);
    graphButton->setObjectName("openGraph");
    connect(graphButton,&QToolButton::clicked,action["graph"],&QAction::trigger);
    foot->addWidget(graphButton);
    foot->addWidget(themeButton = toolButton(Glyph::Moon,tr("切换深色模式"),17));
    themeButton->setObjectName("theme");
    connect(themeButton,&QToolButton::clicked,action["theme"],&QAction::trigger);
    column->addWidget(footer);
    connect(outline,&QListWidget::itemClicked,this,[this](QListWidgetItem *item){jumpHeading(outline->row(item));});
    for (auto key : {Qt::Key_Return,Qt::Key_Enter,Qt::Key_Space})
        new QShortcut(key,outline,[this]{jumpHeading(outline->currentRow());},Qt::WidgetShortcut);
    return bar;
}

// Keep real tab geometry (including close targets and drag handles) intact
// while clipping the strip. This also avoids platform-specific torn tab edges.
class TabStrip final : public QWidget
{
public:
    DocumentTabs *bar;
    QToolButton *add;
    QToolButton *list;

    TabStrip()
    {
        setObjectName("tabs");
        setFixedHeight(titleHeight-1);
        setMinimumWidth(172); // one complete tab plus add and overflow controls
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        clip=new QWidget(this);
        clip->setObjectName("tabViewport");
        bar=new DocumentTabs;
        bar->setParent(clip);
        bar->setFixedHeight(32);
        bar->setFocusPolicy(Qt::NoFocus);
        bar->setObjectName("notebooks");
        bar->setDrawBase(false);
        bar->setMovable(true);
        bar->setExpanding(false);
        bar->setElideMode(Qt::ElideMiddle);
        bar->setUsesScrollButtons(false);
        bar->setContextMenuPolicy(Qt::CustomContextMenu);
        bar->installEventFilter(this);
        add=toolButton(Glyph::Plus,MainWindow::tr("新建标签页"),17);
        add->setObjectName("newTab");
        add->setParent(this);
        list=toolButton(Glyph::Down,MainWindow::tr("所有标签页"),15);
        list->setObjectName("allTabs");
        list->setParent(this);
        list->hide();
        connect(bar,&QTabBar::currentChanged,this,[this]{arrange();});
    }

    void arrange()
    {
        // Prefer showing all documents. Once the minimum width is reached,
        // scroll in whole tabs so neither title nor close button is cut off.
        const int count=qMax(1,bar->count());
        const bool full=count*102>width()-38;
        const int room=qMax(1,width()-(full ? 70 : 38));
        const int capacity=full ? qMax(1,room/102) : count;
        bar->uniform=full;
        bar->widthLimit=qMin(230,room/capacity);
        int natural=0;
        for (int i=0;i<bar->count();++i) natural+=bar->tabSizeHint(i).width();
        const int visible=full ? capacity*bar->widthLimit : natural;
        const int inset=(height()-bar->height())/2;
        clip->setGeometry(0,inset,visible,bar->height());
        bar->resize(natural,bar->height());
        add->move(visible+3,inset);
        list->move(visible+35,inset);
        list->setVisible(full);
        const int current=bar->currentIndex();
        if (current<first) first=current;
        if (current>=first+capacity) first=current-capacity+1;
        shift(0);
    }

protected:
    void resizeEvent(QResizeEvent *e) override
    {
        QWidget::resizeEvent(e);
        arrange();
    }

    bool eventFilter(QObject *obj,QEvent *event) override
    {
        if (obj==bar && event->type()==QEvent::Wheel) {
            const auto *wheel=static_cast<QWheelEvent *>(event);
            const bool pixels=!wheel->pixelDelta().isNull();
            const auto delta=pixels ? wheel->pixelDelta() : wheel->angleDelta();
            const int amount=qAbs(delta.x())>qAbs(delta.y()) ? delta.x() : delta.y();
            if (wheel->phase()==Qt::ScrollBegin || amount*remainder<0) remainder=0;
            const int unit=pixels ? 54 : 120;
            remainder+=amount;
            shift(-remainder/unit);
            remainder%=unit;
            event->accept();
            return true;
        }
        if (obj==bar && event->type()==QEvent::MouseMove && list->isVisible()) {
            const auto *mouse=static_cast<QMouseEvent *>(event);
            if (mouse->buttons().testFlag(Qt::LeftButton)) {
                const int x=mouse->pos().x()+bar->x();
                if ((x<15 || x>clip->width()-15) && (!dragStep.isValid() || dragStep.elapsed()>150)) {
                    shift(x<15 ? -1 : 1);
                    dragStep.start();
                }
            }
        }
        return QWidget::eventFilter(obj,event);
    }

private:
    void shift(int tabs)
    {
        const int capacity=clip->width()/qMax(1,bar->widthLimit);
        first=bar->uniform ? qBound(0,first+tabs,qMax(0,bar->count()-capacity)) : 0;
        bar->move(-first*bar->widthLimit,0);
    }
    QWidget *clip;
    int first=0;
    int remainder=0;
    QElapsedTimer dragStep;
};

void MainWindow::arrangeTabs()
{
    static_cast<TabStrip *>(tabStrip)->arrange();
}

QWidget *MainWindow::buildTabs()
{
    auto *strip = new TabStrip;
    tabs = strip->bar;
    auto *menu = new QMenu(strip);
    menu->setObjectName("tabList");
    // Populate before menuAt measures this right-aligned popup. Its width
    // can change each time a document is opened, closed or renamed.
    connect(strip->list,&QToolButton::clicked,menu,[this,menu] {
        menu->clear();
        for (const auto &n : std::as_const(notes)) {
            auto title=QString(n->title()).replace("&","&&");
            if (n->dirty()) title+="  •";
            const bool duplicate=std::count_if(notes.cbegin(),notes.cend(),[&](const auto &other){
                return other->title()==n->title();
            })>1;
            if (duplicate && !n->path.isEmpty()) title+="    "+QFileInfo(n->directory()).fileName().replace("&","&&");
            auto *a=menu->addAction(title,this,[this,n]{ switchTab(notes.indexOf(n)); });
            a->setCheckable(true);
            a->setChecked(n==active);
            a->setToolTip(n->path);
        }
        menu->setToolTipsVisible(true);
    });
    menuAt(strip->list,menu);
    connect(strip->add,&QToolButton::clicked,action["new"],&QAction::trigger);
    connect(tabs,&QTabBar::tabCloseRequested,this,&MainWindow::closeTab);
    connect(tabs,&QTabBar::currentChanged,this,&MainWindow::switchTab);
    connect(tabs,&QTabBar::tabBarClicked,this,[this](int index) {
        if (index>=0 && index==tabs->currentIndex()) {
            focusWriting();
            arrangeTabs();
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
    navBar = panel("navigation");
    auto *nav = row(navBar, 9, 2);
    auto *menu = toolButton(Glyph::Menu,tr("文件操作"),17);
    menu->setObjectName("fileMenuButton");
    menuAt(menu,fileMenu);
    nav->addWidget(menu);
    nav->addWidget(panelButton = toolButton(Glyph::Panel,tr("显示或隐藏侧栏"),18));
    panelButton->setObjectName("panelButton");
    connect(panelButton,&QToolButton::clicked,this,&MainWindow::togglePanel);
    nav->addSpacing(6);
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
    line->addWidget(navBar);
    line->addWidget(tabStrip = buildTabs(),1);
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
    connect(findButton,&QToolButton::clicked,action["find"],&QAction::trigger);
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
    saveButton->setVisible(width()>=520 && action["save"]->isEnabled());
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
    for (auto **item : {&statsLabel,&posLabel,&encodingLabel}) {
        *item = label("status");
        (*item)->setContentsMargins(16,0,0,0);
        line->addWidget(*item);
    }
    line->addStretch();
    sectionButton = toolButton(Glyph::Outline,action["jumpHeading"]->text(),16);
    sectionButton->setObjectName("sectionJump");
    sectionButton->setFixedHeight(27);
    sectionButton->hide();
    line->addWidget(sectionButton);
    line->addSpacing(9);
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
