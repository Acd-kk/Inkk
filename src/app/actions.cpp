#include "mainwindow.h"
#include "documents/guides.h"
#include "workspace/graph.h"
#include "assistant/assistantpanel.h"
#include "markdown/markdowncommands.h"
#include "editor/markdowneditor.h"
#include "integrations/desktop.h"
#include "preview/markdownpreview.h"
#include "ui/searchbar.h"
#include "ui/shortcuts.h"
#include "ui/workspacetree.h"
#include "ui/workspacebrowser.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QDir>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPlainTextEdit>
#include <QStackedWidget>
#include <QProcess>
#include <QCoreApplication>
#include <QShortcut>
#include <QTabBar>
#include <QToolButton>

namespace inkk {

void MainWindow::format(Command cmd)
{
    if (view == Preview) return;
    editor->finishCell();
    editor->setFocus();
    applyCommand(editor,cmd);
}

void MainWindow::registerActions()
{
    auto add = [this](QString key, QString title, QString shortcut, auto run) {
        auto *a = new QAction(title,this);
        a->setObjectName("action." + key);
        a->setProperty("key",key);
        a->setProperty("default",shortcut);
        a->setShortcut(QKeySequence::fromString(settings.value("keys/"+key,shortcut).toString()));
        addAction(a);
        connect(a,&QAction::triggered,this,[this,a] {
            // Menus and the command palette can trigger an editor-only action
            // even when its shortcut is inactive.
            if (browsing() && a->property("documentEdit").toBool()) focusWriting();
        });
        connect(a,&QAction::triggered,this,run);
        action.insert(key,a);
        commands.append(a);
        return a;
    };
    const auto document=[&](QString key,QString title,QString shortcut,auto run) {
        return add(key,title,shortcut,[this,run]{
            if (browsing()) focusWriting();
            run();
        });
    };
    auto toggle = [&](QString key,QString title,QString shortcut,bool enabled = false) {
        auto *a = add(key,title,shortcut,[this,key](bool on) {
            settings.setValue(key,on);
            if (key == "hidden") workspace.setShowHidden(on);
            else if (key == "toolbar") fitLayout();
            else if (key == "autosave") {
                if (on) saveTimer.start();
                else saveTimer.stop();
            } else configureEditor();
        });
        a->setCheckable(true);
        a->setChecked(settings.value(key,enabled).toBool());
    };
    add("new",tr("新建文档"),"Ctrl+N",[this]{ newDocument(browsing() ? browser->directory() : QString{}); });
    add("newWindow",tr("新建窗口"),"Ctrl+Shift+N",[]{
        QStringList arguments{"--new"};
        if (QCoreApplication::instance()->property("inkkDemo").toBool()) arguments.prepend("--demo");
        QProcess::startDetached(QCoreApplication::applicationFilePath(),arguments);
    });
    add("open",tr("打开文件…"),"Ctrl+O",[this]{ openDialog(); });
    add("folder",tr("打开文件夹…"),"Ctrl+Shift+O",[this]{ openFolder(); });
    auto *browse=add("browse",tr("文件夹概览"),"Ctrl+Shift+B",[this]{
        if (browsing()) focusWriting();
        else browseFolder(browser->directory().isEmpty() ? workspace.path() : browser->directory());
    });
    browse->setCheckable(true);
    browse->setEnabled(false);
    add("newFolder",tr("新建文件夹…"),{},[this]{
        const auto base=browsing() ? browser->directory() : workspace.path().isEmpty() ? active->directory() : workspace.path();
        if (!base.isEmpty()) createFolder(base);
        else openFolder();
    });
    add("rename",tr("重命名…"),"F2",[this] {
        if (browsing() && !documents->hasFocus()) {
            const auto path=browser->currentPath();
            if (!path.isEmpty()) renameEntry(path);
            return;
        }
        if (documents->hasFocus() && documents->currentItem()) {
            const auto *item=documents->currentItem();
            const auto type=item->data(0,Qt::UserRole).toString();
            const auto value=item->data(0,Qt::UserRole+1).toString();
            if (type=="file" || type=="folder") {
                if (fileIdentity(value)!=fileIdentity(workspace.path())) renameEntry(value);
            } else if (type=="note") {
                for (int i=0; i<notes.size(); ++i) if (notes[i]->draftId==value) {
                    if (notes[i]->path.isEmpty()) { switchTab(i); save(true); }
                    else renameEntry(notes[i]->path);
                    break;
                }
            }
            return;
        }
        if (active && !active->path.isEmpty()) renameEntry(active->path);
        else save(true);
    });
    document("save",tr("保存"),"Ctrl+S",[this]{ save(); });
    document("saveAs",tr("另存为…"),"Ctrl+Shift+S",[this]{ save(true); });
    document("export",tr("导出文稿…"),"Ctrl+Shift+E",[this]{ publish(); });
    for (const auto &ext : QStringList{"pdf","docx","html","png"})
        document("export."+ext,tr("导出 %1…").arg(ext.toUpper()),{},[this,ext]{ publish(ext); });
    add("close",tr("关闭标签页"),"Ctrl+W",[this]{
        if (browsing()) focusWriting();
        else closeTab(tabs->currentIndex());
    });
    document("closeSaved",tr("关闭已保存的标签页"),{},[this]{ closeSaved(); });
    document("closeAll",tr("关闭全部标签页"),"Ctrl+Shift+W",[this]{ closeNotes(notes); });
    add("reopenTab",tr("重新打开关闭的标签页"),"Ctrl+Shift+T",[this]{ reopenTab(); })->setEnabled(false);
    add("allTabs",tr("所有标签页"),{},[this]{ showTabList(); });
    add("back",tr("后退"),shortcuts::back,[this]{navigate(-1);})->setEnabled(false);
    add("forward",tr("前进"),shortcuts::forward,[this]{navigate(1);})->setEnabled(false);
    add("nextTab",tr("下一个标签页"),shortcuts::nextTab,[this]{ switchTab((tabs->currentIndex()+1)%notes.size()); });
    add("prevTab",tr("上一个标签页"),shortcuts::prevTab,[this]{
        switchTab((tabs->currentIndex()+notes.size()-1)%notes.size());
    });
    add("closeFolder",tr("关闭工作区"),{},[this] {
        workspace.open({});
    });
    add("refresh",tr("刷新工作区"),"F5",[this]{ workspace.rebuild(); checkDisk(); });
    toggle("hidden",tr("显示隐藏文件"),{});
    add("clearRecent",tr("清空最近记录"),{},[this]{
        settings.remove("recent");
        settings.remove("recentFolders");
        settings.remove("positions");
        closedTabs.clear();
        action["reopenTab"]->setEnabled(false);
        populateDocuments();
    });
    add("quick",tr("快速打开"),"Ctrl+P",[this]{ paletteDialog(false); });
    add("fullSearch",tr("搜索工作区"),"Ctrl+Shift+F",[this]{ paletteDialog(false,true); });
    add("graph",tr("知识图谱"),"Ctrl+Shift+G",[this]{showDrawer(graph);});
    add("assistant",tr("写作助手"),"Ctrl+J",[this]{showAssistant(false);});
    add("rewrite",tr("审阅与改稿"),"Ctrl+Shift+K",[this]{showAssistant(true);});
    add("assistantConfig",tr("模型服务设置…"),{},[this]{assistant->configure();});
    add("palette",tr("命令面板"),"Ctrl+Shift+P",[this]{ paletteDialog(true); });
    add("find",tr("查找"),"Ctrl+F",[this]{ if (browsing()) browser->find(); else findText(); });
    add("findNext",tr("查找下一处"),"F3",[this]{
        if (search->isHidden()) findText();
        else search->step(false);
    });
    add("findPrevious",tr("查找上一处"),"Shift+F3",[this]{
        if (search->isHidden()) findText();
        else search->step(true);
    });
    add("replace",tr("替换"),shortcuts::replace,[this]{ findText(true); });
    add("drafts",tr("恢复草稿…"),{},[this]{ recoverDrafts(); });
    toggle("autosave",tr("自动保存已命名文件"),{});
    add("edit",tr("写作视图"),"Ctrl+1",[this]{ switchView(Edit); });
    add("split",tr("分栏视图"),"Ctrl+2",[this]{ switchView(Split); });
    add("preview",tr("阅读视图"),"Ctrl+3",[this]{ switchView(Preview); });
    add("source",tr("源码视图"),"Ctrl+Shift+M",[this]{ switchView(view == Source ? Edit : Source); });
    toggle("wrapSource",tr("源码自动换行"),"Alt+Z",true);
    add("panel",tr("侧栏"),"Ctrl+Shift+L",[this]{ togglePanel(); });
    add("panelAlt",tr("切换左侧文件栏"),"Ctrl+\\",[this]{ togglePanel(); });
    add("files",tr("文件列表"),"Ctrl+Shift+1",[this]{showSidebar(0);});
    add("outline",tr("文档大纲"),"Ctrl+Shift+2",[this]{showSidebar(1);});
    add("links",tr("文档链接"),"Ctrl+Shift+3",[this]{showSidebar(2);});
    document("jumpHeading",tr("跳转到章节"),"Ctrl+G",[this]{quickOutline();});
    toggle("toolbar",tr("格式工具栏"),{});
    toggle("paragraph",tr("段落聚焦"),"F8");
    toggle("typewriter",tr("打字机模式"),"F9");
    add("focus",tr("沉浸写作"),"F11",[this]{ toggleFocus(); });
    add("theme",tr("深色模式"),"Ctrl+Shift+D",[this]{
        settings.setValue("followSystem",false);
        settings.setValue("dark",!dark);
        updateAppearance();
    });
    add("larger",tr("增大字号"),"Ctrl+=",[this]{ setSize(style.size+1); });
    add("largerPlus",tr("增大字号（加号键）"),"Ctrl++",[this]{ setSize(style.size+1); });
    add("smaller",tr("减小字号"),"Ctrl+-",[this]{ setSize(style.size-1); });
    add("resetSize",tr("恢复默认字号"),"Ctrl+0",[this]{
        if (active && active->previewOnly) preview->zoomFile(0);
        else setSize(WritingStyle::DefaultSize);
    });
    add("preferences",tr("设置…"),"Ctrl+,",[this]{ preferences(); });
    add("keys",tr("快捷键…"),"Ctrl+/",[this]{ preferences(3); });
    add("insert",tr("插入内容块…"),"Ctrl+Shift+Return",[this]{ showInsertMenu(); });
    add("link",tr("插入或编辑链接…"),"Ctrl+K",[this]{ editLink(); });
    add("image",tr("插入图片…"),"Ctrl+Shift+I",[this]{ insertImage(); });
    add("upload",tr("上传图片并插入链接…"),{},[this]{uploadImage();});
    add("imageHost",tr("图床设置…"),{},[this]{configureHost();});
    // Only the editor owns text shortcuts. A search field, table cell or
    // assistant prompt must never apply formatting to the manuscript.
    auto localEdit = [this](QAction *a) {
        removeAction(a);
        editor->addAction(a);
        a->setShortcutContext(Qt::WidgetShortcut);
        a->setProperty("documentEdit",true);
    };
    for (auto key : {"insert","link","image","upload"}) localEdit(action[key]);
    localEdit(add("pastePlain",tr("粘贴为纯文本"),"Ctrl+Shift+V",[this]{ editor->pastePlainText(); }));
    auto cmd = [&](QString key, QString title, Command op, QString shortcut = {}) {
        localEdit(add(key,title,shortcut,[this,op]{ format(op); }));
    };
    const QStringList names{tr("一级标题"),tr("二级标题"),tr("三级标题"),tr("四级标题"),tr("五级标题"),tr("六级标题")};
    for (int i = 0; i < 6; ++i)
        cmd("h"+QString::number(i+1),names[i],Command(int(Command::Heading1)+i),"Ctrl+Alt+"+QString::number(i+1));
    cmd("body",tr("正文"),Command::Paragraph,"Ctrl+Alt+0");
    cmd("bold",tr("加粗"),Command::Bold,"Ctrl+B");
    cmd("italic",tr("斜体"),Command::Italic,"Ctrl+I");
    cmd("strike",tr("删除线"),Command::Strike,"Ctrl+Shift+X");
    cmd("underline",tr("下划线"),Command::Underline,"Ctrl+U");
    cmd("highlight",tr("高亮"),Command::Highlight,"Ctrl+Shift+H");
    cmd("super",tr("上标"),Command::Super);
    cmd("sub",tr("下标"),Command::Sub);
    cmd("code",tr("行内代码"),Command::Code,"Ctrl+Shift+C");
    cmd("codeBlock",tr("代码块"),Command::CodeBlock);
    cmd("rule",tr("分隔线"),Command::Rule);
    cmd("bullet",tr("无序列表"),Command::Bullet,"Ctrl+Shift+8");
    cmd("number",tr("有序列表"),Command::Numbered,"Ctrl+Shift+7");
    cmd("task",tr("任务清单"),Command::Task,"Ctrl+Shift+9");
    cmd("quote",tr("引用"),Command::Quote,"Ctrl+Shift+.");
    for (int i = 0; i < guides().size(); ++i)
        add("guide"+QString::number(i),guides()[i].title.chopped(3),{},[this,i]{ openGuide(i); });
}

void MainWindow::createMenus()
{
    auto submenu = [](QMenu *parent, const char *name, const QString &label) {
        auto *menu = parent->addMenu(label);
        menu->setObjectName(name);
        return menu;
    };
    auto entries = [this](QMenu *menu, QString keys) {
        for (const auto &key : keys.split(' ',Qt::SkipEmptyParts)) {
            if (key == "-") menu->addSeparator();
            else if (action.contains(key)) menu->addAction(action[key]);
        }
    };
    fileMenu = new QMenu(this);
    fileMenu->setObjectName("fileMenu");
    entries(fileMenu,"new newWindow - open folder");
    auto *recent = submenu(fileMenu,"recentMenu",tr("最近打开"));
    recent->setToolTipsVisible(true);
    connect(recent,&QMenu::aboutToShow,this,[this,recent] {
        recent->clear();
        if (action["reopenTab"]->isEnabled()) {
            recent->addAction(action["reopenTab"]);
            recent->addSeparator();
        }
        const auto names = settings.value("recent").toStringList();
        if (names.isEmpty()) {
            recent->addAction(tr("暂无最近文档"))->setEnabled(false);
            return;
        }
        for (const auto &name : names) {
            auto path=QDir::toNativeSeparators(name);
            auto *entry=recent->addAction(QString(path).replace("&","&&"),this,[this,name]{openPath(name);});
            entry->setToolTip(path);
        }
        recent->addSeparator();
        recent->addAction(action["clearRecent"]);
    });
    entries(fileMenu,"- save saveAs rename export - drafts close");
    folderMenu = new QMenu(this);
    folderMenu->setObjectName("folderMenu");
    folderMenu->setToolTipsVisible(true);
    connect(folderMenu,&QMenu::aboutToShow,this,[this, entries] {
        folderMenu->clear();
        entries(folderMenu,"open folder");
        auto previous = settings.value("recentFolders").toStringList();
        if (!previous.isEmpty()) folderMenu->addSection(tr("最近的文件夹"));
        for (const auto &folder : previous) {
            auto path=QDir::toNativeSeparators(folder);
            auto *entry=folderMenu->addAction(QString(path).replace("&","&&"), this,[this,folder]{ openFolder(folder); });
            entry->setToolTip(path);
        }
    });
    moreMenu = new QMenu(this);
    moreMenu->setObjectName("moreMenu");
    entries(moreMenu,"quick palette");
    entries(submenu(moreMenu,"findMenu",tr("查找与替换")),
            "find replace - findNext findPrevious - fullSearch");
    moreMenu->addSeparator();
    entries(submenu(moreMenu,"insertMenu",tr("插入")),
            "insert link image - upload imageHost - pastePlain");
    auto *formatMenu=submenu(moreMenu,"formatMenu",tr("格式"));
    entries(formatMenu,"bold italic underline strike highlight code -");
    entries(submenu(formatMenu,"headingMenu",tr("段落样式")),"body h1 h2 h3 h4 h5 h6");
    entries(formatMenu,"bullet number task quote codeBlock rule");
    auto *views=submenu(moreMenu,"viewMenu",tr("视图"));
    entries(views,"edit source split preview wrapSource - panel browse files outline links jumpHeading toolbar - paragraph typewriter focus -");
    entries(submenu(views,"sizeMenu",tr("字号")),"larger smaller resetSize");
    entries(views,"theme");
    auto *viewActions = new QActionGroup(this);
    for (auto key : {"edit","source","split","preview"}) {
        action[key]->setCheckable(true);
        viewActions->addAction(action[key]);
    }
    for (auto key : {"panel","focus","theme"}) action[key]->setCheckable(true);
    entries(moreMenu,"- graph");
    entries(submenu(moreMenu,"assistantMenu",tr("写作助手")),
            "assistant rewrite - assistantConfig");
    entries(moreMenu,"- preferences");
    auto *help = submenu(moreMenu,"helpMenu",tr("帮助"));
    entries(help,"keys -");
    for (int i = 0; i < guides().size(); ++i) help->addAction(action["guide"+QString::number(i)]);

    // The compact popups remain accessible in the window. Give Cocoa its
    // own top-level menus, sharing actions and any user-recorded shortcuts.
    if (QGuiApplication::platformName()!="cocoa") return;
    auto *file=menuBar()->addMenu(tr("文件"));
    entries(file,"new newWindow - open folder quick - save saveAs rename export - drafts reopenTab close closeAll");
    action["preferences"]->setMenuRole(QAction::PreferencesRole);
    file->addAction(action["preferences"]);
    auto *quit=file->addAction(Desktop::tr("退出 Inkk"),QKeySequence::Quit,this,&MainWindow::quitApplication);
    quit->setMenuRole(QAction::QuitRole);

    auto *edit=menuBar()->addMenu(tr("编辑"));
    auto textAction=[edit](const QString &title,QKeySequence::StandardKey key,const char *slot) {
        const auto target=[key]() -> QWidget * {
            auto *field=QApplication::focusWidget();
            if (!qobject_cast<QLineEdit *>(field) && !qobject_cast<QTextEdit *>(field) &&
                !qobject_cast<QPlainTextEdit *>(field)) return nullptr;
            if (key!=QKeySequence::Copy && key!=QKeySequence::SelectAll &&
                field->property("readOnly").toBool()) return nullptr;
            return field;
        };
        auto *item=edit->addAction(title,key,edit,[slot,target] {
            if (auto *field=target()) QMetaObject::invokeMethod(field,slot,Qt::DirectConnection);
        });
        // Leave keyboard handling with the focused field (including table
        // selection, the search box and the assistant's input).
        item->setShortcutContext(Qt::WidgetShortcut);
        QObject::connect(edit,&QMenu::aboutToShow,item,[item,target] { item->setEnabled(target()!=nullptr); });
    };
    textAction(tr("撤销"),QKeySequence::Undo,"undo");
    textAction(tr("重做"),QKeySequence::Redo,"redo");
    edit->addSeparator();
    textAction(tr("剪切"),QKeySequence::Cut,"cut");
    textAction(tr("复制"),QKeySequence::Copy,"copy");
    textAction(tr("粘贴"),QKeySequence::Paste,"paste");
    textAction(tr("全选"),QKeySequence::SelectAll,"selectAll");
    entries(edit,"- find replace findNext findPrevious fullSearch - palette");
    entries(menuBar()->addMenu(tr("插入")),"insert link image upload imageHost");
    entries(menuBar()->addMenu(tr("格式")),"bold italic underline strike highlight code - body h1 h2 h3 h4 h5 h6 - bullet number task quote codeBlock rule");
    entries(menuBar()->addMenu(tr("视图")),"edit source split preview wrapSource - panel files outline links jumpHeading toolbar graph - paragraph typewriter focus - larger smaller resetSize theme");
    entries(menuBar()->addMenu(tr("写作助手")),"assistant rewrite - assistantConfig");
    menuBar()->addMenu(tr("帮助"))->addActions(help->actions());
}

} // namespace inkk
