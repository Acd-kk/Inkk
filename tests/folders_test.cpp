#include "app/mainwindow.h"
#include "editor/markdowneditor.h"
#include "ui/appearance.h"
#include "testdesktop.h"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QThreadPool>
#include <QTimer>
#include <QTreeWidget>
#include <QWindow>

using namespace inkk;

class FoldersTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir sandbox;
    QDir root;
    std::unique_ptr<MainWindow> window;
    QTreeWidget *tree = nullptr;

    QTreeWidgetItem *find(const QString &name) const
    {
        return tree->findItems(name,Qt::MatchRecursive|Qt::MatchExactly).value(0);
    }

    template<class Check>
    void checkPalette(const QString &key,Check check)
    {
        auto *action=window->findChild<QAction *>("action."+key);
        QVERIFY(action && action->isEnabled());
        QObject guard;
        bool opened=false;
        QTimer::singleShot(0,&guard,[&] {
            auto *box=window->findChild<QDialog *>("commandPalette");
            if (!box) {
                if (auto *popup=QApplication::activePopupWidget()) popup->close();
                QFAIL("Command palette did not open");
            }
            auto *query=box->findChild<QLineEdit *>("commandSearch");
            auto *list=box->findChild<QListView *>("commandResults");
            opened=query && list;
            if (opened) check(query,list->model());
            box->reject();
        });
        action->trigger();
        QVERIFY(opened);
    }

    QPoint at(QTreeWidgetItem *item, int x) const
    {
        const auto row=tree->visualItemRect(item);
        return tree->viewport()->mapTo(window.get(),QPoint(row.left()+x,row.center().y()));
    }

    void click(QTreeWidgetItem *item,int x)
    {
        // Go through QWindow so Qt generates real MouseButtonDblClick events.
        // QTest's default delay separates clicks by the system double-click interval.
        QTest::mouseClick(window->windowHandle(),Qt::LeftButton,{},at(item,x),12);
    }

    QImage capture(QRect area) const
    {
        return window->grab(area.translated(tree->viewport()->mapTo(window.get(),QPoint()))).toImage();
    }

    QImage folderImage(QTreeWidgetItem *folder) const
    {
        auto row=tree->visualItemRect(folder);
        row.setWidth(tree->iconSize().width()+7);
        return capture(row);
    }

    QColor background(QTreeWidgetItem *item) const
    {
        const auto row=tree->visualItemRect(item);
        const auto pixels=capture({row.right()-15,row.center().y()-2,5,5});
        return pixels.pixelColor(pixels.rect().center());
    }

    void picture(const QString &name)
    {
        if (!qEnvironmentVariableIsSet("INKK_DUMP_SAMPLES")) return;
        QDir().mkpath("gallery");
        auto area=tree->viewport()->rect();
        area.setHeight(qMin(area.height(),tree->visualItemRect(find("空目录")).bottom()+2));
        QVERIFY(capture(area).save("gallery/"+qEnvironmentVariable("INKK_SHOT_PREFIX")+name+".png"));
    }

    // The disclosure must be wider than tall when open, taller than wide when closed.
    QRect arrow(QTreeWidgetItem *item) const
    {
        const auto row=tree->visualItemRect(item);
        const auto image=capture({row.left()-tree->indentation(),row.top(),tree->indentation(),row.height()});
        const int bg=qGray(image.pixel(1,image.height()/2));
        QRect ink;
        for (int y=image.height()/4;y<3*image.height()/4;++y)
            for (int x=0;x<image.width();++x)
                if (qAbs(qGray(image.pixel(x,y))-bg)>40) ink |= QRect(x,y,1,1);
        return ink;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(sandbox.isValid());
        qApp->setOrganizationName("InkkTests");
        qApp->setApplicationName("Folders");
        qApp->setProperty("inkkDemo",true);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,sandbox.path());
        installInterfaceStyle();
        root=QDir(sandbox.filePath("Inkk"));
        for (const auto *path:{"preview","render/pdf","空目录","node_modules/tools","node_modules/empty"})
            QVERIFY(root.mkpath(path));
        for (const auto *path:{"preview/filepreview.cpp","preview/filepreview.h","preview/markdownpreview.cpp",
                              "render/pdf/test.md","node_modules/tools/index.js"}) {
            QFile f(root.filePath(path));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("text\n");
        }
        qInfo() << QGuiApplication::platformName() << qApp->devicePixelRatio();
    }

    void init()
    {
        QSettings().clear();
        window=std::make_unique<MainWindow>();
        window->resize(1040,760);
        window->show();
        window->activateWindow();
        QTRY_VERIFY(window->isActiveWindow());
        tree=window->findChild<QTreeWidget *>("documents");
        QVERIFY(tree);
        QVERIFY(window->openPath(root.path()));
        QTRY_VERIFY(tree->isVisible() && find("filepreview.cpp"));
    }

    void cleanup() { window.reset(); }

    void repeat_data()
    {
        QTest::addColumn<int>("x");
        QTest::newRow("name") << 46;
        QTest::newRow("icon") << 12;
        QTest::newRow("arrow") << -8;
        QTest::newRow("row") << 116;
    }

    void repeat()
    {
        QFETCH(int,x);
        auto *item=find("preview");
        QSignalSpy opens(tree,&QTreeWidget::itemExpanded);
        QSignalSpy closes(tree,&QTreeWidget::itemCollapsed);
        for (int i=1;i<=50;++i) {
            click(item,x);
            QCOMPARE(opens.count()+closes.count(),i);
            QCOMPARE(item->isExpanded(),i%2==1);
        }
        QCOMPARE(opens.count(),25);
        QCOMPARE(closes.count(),25);
    }

    void appearance()
    {
        auto *item=find("preview");
        picture("folders-start");
        click(item,46);
        QVERIFY(item->isExpanded() && item->isSelected());
        picture("folders-open");
        const auto down=arrow(item);
        QCOMPARE(background(item),themeFor(false).paper);
        const auto open=folderImage(item);
        click(item,46);
        QVERIFY(!item->isExpanded() && item->isSelected());
        picture("folders-closed");
        const auto right=arrow(item);
        QVERIFY(down.width()>down.height());
        QVERIFY(right.height()>right.width());
        QVERIFY(open!=folderImage(item));
        click(item,46);
        QCOMPARE(open,folderImage(item));
        tree->setCurrentItem(find("render"));
        QVERIFY(arrow(item).width()>arrow(item).height());
        QVERIFY(arrow(find("filepreview.cpp")).isEmpty());
    }

    void keysAndHover()
    {
        auto *parent=find("render");
        auto *child=find("pdf");
        tree->setCurrentItem(parent);
        tree->setFocus();
        QTest::keyClick(tree,Qt::Key_Right);
        QVERIFY(parent->isExpanded());
        QTest::keyClick(tree,Qt::Key_Down);
        QCOMPARE(tree->currentItem(),child);
        QTest::keyClick(tree,Qt::Key_Return);
        QVERIFY(child->isExpanded());
        QTest::mouseMove(window->windowHandle(),at(find("preview"),44));
        QCOMPARE(background(find("preview")),themeFor(false).hover);
        QCOMPARE(background(child),themeFor(false).paper);
        QVERIFY(background(child)!=background(find("preview")));
        picture("folders-nested");
        QVERIFY(arrow(child).width()>arrow(child).height());
        QTest::keyClick(tree,Qt::Key_Left);
        QVERIFY(!child->isExpanded());
        QTest::keyClick(tree,Qt::Key_Space);
        QVERIFY(child->isExpanded());
        auto *theme=window->findChild<QAction *>("action.theme");
        QVERIFY(theme);
        theme->trigger();
        child=find("pdf");
        QVERIFY(child && child->isExpanded() && child->isSelected());
        picture("folders-night");
        QCOMPARE(background(child),themeFor(true).tint);
        QVERIFY(arrow(child).width()>arrow(child).height());
        click(child,-8);
        QVERIFY(!child->isExpanded());
        QVERIFY(arrow(child).width()<arrow(child).height());
    }

    void lazyAndEmpty()
    {
        auto *item=find("node_modules");
        QVERIFY(!find("tools"));
        click(item,46);
        click(item,46);
        QVERIFY(!item->isExpanded());
        QTRY_COMPARE(item->childCount(),2);
        QVERIFY(!item->isExpanded());
        click(item,-8);
        QVERIFY(item->isExpanded());
        auto *empty=find("empty");
        QVERIFY(empty);
        click(empty,40);
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        QCoreApplication::processEvents();
        QVERIFY(empty->isExpanded());
        QVERIFY(arrow(empty).width()>arrow(empty).height());
        click(empty,-8);
        QVERIFY(!empty->isExpanded());
        auto *tools=find("tools");
        QVERIFY(tools);
        for (int i=0;i<9;++i) click(tools,46);
        QTRY_COMPARE(tools->childCount(),1);
        QVERIFY(tools->isExpanded());
        QVERIFY(arrow(tools).width()>arrow(tools).height());
        picture("folders-lazy");
        auto *normal=find("空目录");
        click(normal,-8);
        QVERIFY(normal->isExpanded());
        click(normal,-8);
        QVERIFY(!normal->isExpanded());
        QCOMPARE(item->childCount(),2);
    }

    void keepCollapsed()
    {
        QVERIFY(window->openPath(root.filePath("preview/filepreview.h")));
        QVERIFY(find("preview")->isExpanded());
        click(find("preview"),46);
        QVERIFY(!find("preview")->isExpanded());
        auto *editor=window->findChild<MarkdownEditor *>();
        QVERIFY(editor);
        editor->setFocus();
        auto *index=window->findChild<WorkspaceIndex *>();
        QVERIFY(index);
        QSignalSpy refresh(index,&WorkspaceIndex::changed);
        window->findChild<QAction *>("action.refresh")->trigger();
        QTRY_VERIFY(refresh.count());
        QVERIFY(!find("preview")->isExpanded());
        QVERIFY(window->openPath(root.filePath("preview/filepreview.cpp")));
        QVERIFY(find("preview")->isExpanded());
        QCOMPARE(tree->currentItem(),find("filepreview.cpp"));
    }

    void rememberNestedState()
    {
        auto *top=find("render");
        click(top,-8);
        click(find("pdf"),44);
        QVERIFY(find("pdf")->isExpanded());
        click(top,-8);
        QVERIFY(!top->isExpanded());
        auto *index=window->findChild<WorkspaceIndex *>();
        QVERIFY(index);
        QSignalSpy refresh(index,&WorkspaceIndex::changed);
        window->findChild<QAction *>("action.refresh")->trigger();
        QTRY_VERIFY(refresh.count());
        top=find("render");
        QVERIFY(!top->isExpanded());
        click(top,-8);
        QVERIFY(find("pdf")->isExpanded());
        QVERIFY(arrow(find("pdf")).width()>arrow(find("pdf")).height());
    }

    void refreshBetweenPressAndRelease()
    {
        auto *index=window->findChild<WorkspaceIndex *>();
        QVERIFY(index);
        QSignalSpy refreshed(index,&WorkspaceIndex::changed);
        const auto pos=at(find("preview"),46);
        auto *handle=window->windowHandle();
        QTest::mousePress(handle,Qt::LeftButton,{},pos);
        QTemporaryFile added(root.filePath("added-XXXXXX.md"));
        QVERIFY(added.open());
        const auto name=QFileInfo(added.fileName()).fileName();
        added.close();
        index->refresh();
        QTRY_VERIFY(refreshed.count());
        QVERIFY(!find(name));
        QTest::mouseRelease(handle,Qt::LeftButton,{},pos);
        QTRY_VERIFY(find(name));
        QVERIFY(find("preview")->isExpanded());
        window.reset();
    }

    void refreshWhilePressingFile()
    {
        auto *index=window->findChild<WorkspaceIndex *>();
        QVERIFY(index);
        find("preview")->setExpanded(true);
        auto *handle=window->windowHandle();
        const auto pos=at(find("filepreview.h"),42);
        QSignalSpy refreshed(index,&WorkspaceIndex::changed);
        QTest::mousePress(handle,Qt::LeftButton,{},pos);
        QTemporaryFile added(root.filePath("added-XXXXXX.md"));
        QVERIFY(added.open());
        const auto name=QFileInfo(added.fileName()).fileName();
        added.close();
        index->refresh();
        QTRY_VERIFY(refreshed.count());
        QVERIFY(!find(name));
        QTest::mouseRelease(handle,Qt::LeftButton,{},pos);
        QTRY_VERIFY(find(name));
        QTRY_VERIFY(window->findChild<MarkdownEditor *>()->isVisible());
        QVERIFY(tree->currentItem());
        QCOMPARE(tree->currentItem()->text(0),"filepreview.h");
        window.reset();
    }

    void reuseTreeOnBodyChange()
    {
        QTemporaryDir area;
        QVERIFY(area.isValid());
        QFile note(area.filePath("note.md"));
        QVERIFY(note.open(QIODevice::WriteOnly));
        note.write("# Original");
        note.close();
        QVERIFY(window->openPath(area.path()));
        QTRY_VERIFY(find("note.md"));
        auto *index=window->findChild<WorkspaceIndex *>();
        QVERIFY(index);
        const QPersistentModelIndex row(tree->model()->index(0,0));
        QCOMPARE(row.data().toString(),"note.md");
        QSignalSpy resets(tree->model(),&QAbstractItemModel::modelReset);
        QVERIFY(note.open(QIODevice::WriteOnly|QIODevice::Truncate));
        note.write("# Rewritten");
        note.close();
        index->fileChanged(note.fileName());
        QTRY_COMPARE(index->library().files.value(0).title,"Rewritten");
        QCOMPARE(resets.count(),0);
        QVERIFY(row.isValid());

        // An exact-case change must still repaint both the name and path,
        // including on case-insensitive filesystems.
        QVERIFY(note.rename(area.filePath("intermediate.md")));
        QVERIFY(note.rename(area.filePath("Note.md")));
        index->refresh();
        QTRY_COMPARE(tree->model()->index(0,0).data().toString(),"Note.md");
        QCOMPARE(tree->model()->index(0,0).data(Qt::UserRole+1).toString(),area.filePath("Note.md"));
        QVERIFY(note.remove());
        index->refresh();
        QTRY_COMPARE(tree->topLevelItemCount(),0);
        window.reset();
    }

    void preserveDeferredTreeOnContentChange()
    {
        auto *index=window->findChild<WorkspaceIndex *>();
        QVERIFY(index);
        find("node_modules")->setExpanded(true);
        QTRY_VERIFY(find("tools"));
        find("tools")->setExpanded(true);
        QTRY_VERIFY(find("index.js"));
        tree->setFocus();
        tree->setCurrentItem(find("index.js"));
        const QPersistentModelIndex selected=tree->currentIndex();
        QSignalSpy resets(tree->model(),&QAbstractItemModel::modelReset);
        QSignalSpy refreshed(index,&WorkspaceIndex::changed);
        index->fileChanged(root.filePath("render/pdf/test.md"));
        QTRY_VERIFY(refreshed.count());
        QCOMPARE(resets.count(),0);
        QVERIFY(selected.isValid());
        QCOMPARE(tree->currentItem(),find("index.js"));
        QVERIFY(find("tools")->isExpanded());
    }

    void quickOpenDuringDeferredLoad()
    {
        find("node_modules")->setExpanded(true);
        QTRY_VERIFY(find("tools"));
        QVERIFY(!find("index.js"));
        checkPalette("quick",[&](QLineEdit *query,QAbstractItemModel *results) {
            query->setText("node_modules/tools/index.js");
            QCOMPARE(results->rowCount(),0);
            find("tools")->setExpanded(true);
            QTRY_VERIFY(find("index.js"));
            QTRY_COMPARE(results->rowCount(),1);
            QCOMPARE(results->index(0,0).data().toString(),"index.js");
        });
    }

    void quickOpenUsesUnsavedHeading()
    {
        QVERIFY(window->openPath(root.filePath("render/pdf/test.md")));
        auto *editor=window->findChild<MarkdownEditor *>();
        QVERIFY(editor);
        editor->selectAll();
        editor->insertPlainText("```\n# 代码标题\n```\n\n# **未存标题**\n");
        QVERIFY(editor->document()->isModified());
        QVERIFY(window->openPath(root.filePath("preview/filepreview.h")));
        checkPalette("quick",[](QLineEdit *query,QAbstractItemModel *results) {
            query->setText("代码标题");
            QCOMPARE(results->rowCount(),0);
            query->setText("未存标题");
            QCOMPARE(results->rowCount(),1);
            QCOMPARE(results->index(0,0).data().toString(),"test.md");
        });
    }

    void searchWhileEditingCell()
    {
        QVERIFY(window->openPath(root.filePath("render/pdf/test.md")));
        auto *editor=window->findChild<MarkdownEditor *>();
        QVERIFY(editor);
        editor->load("| A | B |\n|---|---|\n|1|2|");
        editor->editTable(0,{1,1});
        auto *cell=editor->findChild<QLineEdit *>("cellInput");
        QVERIFY(cell);
        cell->setText("未存单元格");
        checkPalette("fullSearch",[](QLineEdit *query,QAbstractItemModel *results) {
            query->setText("未存单元格");
            QCOMPARE(results->rowCount(),1);
            QCOMPARE(results->index(0,0).data().toString(),"test.md");
        });
        QVERIFY(editor->source().contains("未存单元格"));
    }

#ifdef Q_OS_UNIX
    void searchThroughWorkspaceAndFileLinks()
    {
        QTemporaryDir area;
        QVERIFY(area.isValid());
        QVERIFY(QDir(area.path()).mkdir("notes"));
        QFile file(area.filePath("notes/original.md"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("old-disk-text");
        file.close();
        const auto folder=area.filePath("workspace");
        const auto alias=area.filePath("alias.md");
        QVERIFY(QFile::link(area.filePath("notes"),folder));
        QVERIFY(QFile::link(file.fileName(),alias));
        QVERIFY(window->openPath(folder));
        QTRY_VERIFY(find("original.md"));
        QVERIFY(window->openPath(alias));
        auto *editor=window->findChild<MarkdownEditor *>();
        QVERIFY(editor);
        editor->selectAll();
        editor->insertPlainText("live-tab-text");
        checkPalette("fullSearch",[](QLineEdit *query,QAbstractItemModel *results) {
            query->setText("old-disk-text");
            QCOMPARE(results->rowCount(),0);
            query->setText("live-tab-text");
            QCOMPARE(results->rowCount(),1);
            QCOMPARE(results->index(0,0).data().toString(),"alias.md");
        });
        window.reset();
    }
#endif

    void refreshDeferredTree()
    {
        auto *index=window->findChild<WorkspaceIndex *>();
        QVERIFY(index);
        find("node_modules")->setExpanded(true);
        QTRY_VERIFY(find("empty"));
        find("empty")->setExpanded(true);
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        QCoreApplication::processEvents();
        QTemporaryFile added(root.filePath("node_modules/empty/test-XXXXXX.txt"));
        QVERIFY(added.open());
        const auto name=QFileInfo(added.fileName()).fileName();
        added.close();
        index->refresh();
        QTRY_VERIFY(find(name));
        QVERIFY(find("empty")->isExpanded());
        QVERIFY(added.remove());
        QSignalSpy refreshed(index,&WorkspaceIndex::changed);
        index->refresh();
        QTRY_VERIFY(refreshed.count());
        QTRY_VERIFY(find("empty") && find("empty")->isExpanded() && !find(name));
    }

    void preserveSiblingsAcrossChanges()
    {
        QTemporaryDir area;
        QVERIFY(area.isValid());
        QVERIFY(QDir(area.path()).mkdir("sub"));
        const auto create=[&](const QString &name) {
            QFile file(area.filePath(name));
            return file.open(QIODevice::WriteOnly);
        };
        for (int i=100;i<170;++i) QVERIFY(create(QString("sub/%1.txt").arg(i)));
        QVERIFY(window->openPath(area.path()));
        QTRY_VERIFY(find("150.txt"));
        auto *index=window->findChild<WorkspaceIndex *>();
        QVERIFY(index);
        auto *folder=find("sub");
        folder->setExpanded(true);
        tree->setFocus();
        tree->setCurrentItem(find("144.txt"));
        tree->scrollToItem(tree->currentItem(),QAbstractItemView::PositionAtCenter);
        const QPersistentModelIndex selected=tree->currentIndex();
        const int y=tree->visualRect(selected).top();
        QSignalSpy resets(tree->model(),&QAbstractItemModel::modelReset);
        QVERIFY(create("sub/001.txt"));
        QVERIFY(create("sub/002.txt"));
        QVERIFY(create("root.txt"));
        QVERIFY(QFile::rename(area.filePath("sub/101.txt"),area.filePath("sub/178.txt")));
        index->refresh();
        QTRY_VERIFY(find("178.txt") && find("root.txt") && find("002.txt"));
        QCOMPARE(resets.count(),0);
        QVERIFY(selected.isValid());
        QCOMPARE(tree->currentItem(),find("144.txt"));
        QVERIFY(folder->isExpanded());
        QCOMPARE(folder->child(0)->text(0),"001.txt");
        QCOMPARE(folder->child(1)->text(0),"002.txt");
        QCOMPARE(folder->child(folder->childCount()-1)->text(0),"178.txt");
        QCOMPARE(tree->topLevelItem(1)->text(0),"root.txt");
        QTRY_COMPARE(tree->visualRect(selected).top(),y);

        // Closing a popup after its file was removed must not change the
        // selection or act on another file now occupying the old row.
        bool removed=false;
        QTimer::singleShot(0,this,[&] {
            auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu) return;
            removed=QFile::remove(area.filePath("sub/145.txt"));
            connect(index,&WorkspaceIndex::changed,menu,[this,menu] {
                if (!find("145.txt")) menu->close();
            });
            index->refresh();
            QTimer::singleShot(5000,menu,&QMenu::close);
        });
        tree->customContextMenuRequested(tree->visualItemRect(find("145.txt")).center());
        QVERIFY(removed);
        QTRY_VERIFY(!find("145.txt"));
        QCOMPARE(resets.count(),0);
        QCOMPARE(tree->currentItem(),find("144.txt"));
        window.reset();
    }

    void continuousNotifications()
    {
        WorkspaceIndex index(this);
        index.open(root.path());
        QTRY_VERIFY(!index.library().files.isEmpty());
        QSignalSpy refreshed(&index,&WorkspaceIndex::changed);
        QTimer changes;
        connect(&changes,&QTimer::timeout,&index,&WorkspaceIndex::refresh);
        changes.start(35);
        // A trailing-edge debounce on its own would never run the scan.
        QTRY_VERIFY_WITH_TIMEOUT(refreshed.count(),2500);
        changes.stop();
    }

    void onlyFoldersToggle()
    {
        auto *folder=find("preview");
        auto *handle=window->windowHandle();
        const auto pos=at(folder,46);
        QTest::mousePress(handle,Qt::LeftButton,{},pos);
        QTest::mouseMove(handle,at(find("render"),46));
        QTest::mouseRelease(handle,Qt::LeftButton,{},at(find("render"),46));
        QVERIFY(!folder->isExpanded() && !find("render")->isExpanded());
        QTest::mouseDClick(handle,Qt::LeftButton,{},pos);
        QVERIFY(!folder->isExpanded());
        click(folder,46);
        QVERIFY(folder->isExpanded());
        auto *file=find("filepreview.h");
        QSignalSpy clicked(tree,&QTreeWidget::itemClicked);
        QTest::mouseDClick(handle,Qt::LeftButton,{},at(file,42));
        QCOMPARE(clicked.count(),1);
        QCOMPARE(tree->currentItem(),file);
        QVERIFY(!file->isExpanded());
        QVERIFY(window->findChild<MarkdownEditor *>()->hasFocus());
    }

    void scrolledRows()
    {
        window->resize(940,360);
        find("preview")->setExpanded(true);
        find("render")->setExpanded(true);
        auto *item=find("pdf");
        tree->scrollToItem(item);
        QTRY_VERIFY(tree->verticalScrollBar()->maximum()>0);
        tree->verticalScrollBar()->setValue(tree->verticalScrollBar()->maximum());
        const auto pos=at(item,-8);
        for (int i=0;i<12;++i) {
            QTest::mouseClick(window->windowHandle(),Qt::LeftButton,{},pos,12);
            QCOMPARE(item->isExpanded(),i%2==0);
            QCOMPARE(at(item,-8),pos);
        }
    }

    void interruptLoading_data()
    {
        QTest::addColumn<bool>("switchWorkspace");
        QTest::newRow("collapse") << false;
        QTest::newRow("switch") << true;
    }

    void interruptLoading()
    {
        QFETCH(bool,switchWorkspace);
        QTemporaryDir work;
        QVERIFY(work.isValid());
        QDir dir(work.path());
        QVERIFY(dir.mkpath("node_modules"));
        constexpr int count=1350;
        for (int i=0;i<count;++i) {
            QFile f(dir.filePath("node_modules/stale"+QString::number(i)+".js"));
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        QVERIFY(window->openPath(dir.path()));
        QTRY_VERIFY(find("node_modules"));
        auto *folder=find("node_modules");
        bool interrupted=false;
        QObject guard;
        // Queue user input from the first insertion, before the next batch.
        connect(tree->model(),&QAbstractItemModel::rowsInserted,&guard,
                [&](const QModelIndex &parent,int first,int){
            if (!parent.isValid() || first || interrupted) return;
            QTimer::singleShot(0,&guard,[&]{
                QVERIFY(folder->childCount()>0 && folder->childCount()<count);
                interrupted=true;
                if (switchWorkspace) QVERIFY(window->openPath(root.path()));
                else click(folder,46);
            });
        });
        click(folder,46);
        QTRY_VERIFY(interrupted);
        if (switchWorkspace) {
            QTRY_VERIFY(find("filepreview.cpp"));
            auto *current=find("node_modules");
            QVERIFY(current && !current->isExpanded());
            click(current,46);
            QTRY_COMPARE(current->childCount(),2);
            QVERIFY(!find("stale0.js") && !find("stale1349.js"));
        } else {
            QTRY_COMPARE(folder->childCount(),count);
            QVERIFY(!folder->isExpanded());
            click(folder,46);
            QVERIFY(folder->isExpanded());
            QCOMPARE(folder->childCount(),count);
            QVERIFY(find("stale0.js") && find("stale1349.js"));
        }
        window.reset();
    }
};

int main(int argc,char **argv)
{
#ifdef Q_OS_WIN
    TestDesktop desktop;
    if (!desktop.isolated) qputenv("QT_QPA_PLATFORM","offscreen");
#endif
    QApplication app(argc,argv);
    FoldersTest suite;
    return QTest::qExec(&suite,argc,argv);
}
#include "folders_test.moc"
