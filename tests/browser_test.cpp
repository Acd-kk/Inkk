#include "app/language.h"
#include "app/mainwindow.h"
#include "editor/markdowneditor.h"
#include "ui/appearance.h"
#include "ui/foldertrail.h"
#include "ui/sidebarsurface.h"
#include "ui/dialog.h"
#include "ui/workspacebrowser.h"
#include "ui/workspacetree.h"
#include "testdesktop.h"
#include "field_sample.h"
#include <QSignalSpy>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QScreen>
#include <QScrollBar>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>
#include <QToolButton>

using namespace inkk;

class BrowserTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir sandbox;
    QDir root;
    int sequence=0;
    std::unique_ptr<MainWindow> window;
    WorkspaceBrowser *panel;
    FolderView *view;
    MarkdownEditor *editor;
    QTreeWidget *tree;
    QTabBar *tabs;

    QSize testSize(QSize requested) const
    {
        // Windows clamps the track size to the physical screen. Keep test
        // windows inside its work area, including the native resize frame.
        if (QGuiApplication::platformName()=="windows") {
            const auto available=window->screen()->availableGeometry().size()-QSize(24,24);
            return requested.boundedTo(available).expandedTo(window->minimumSize());
        }
        return requested;
    }

    void write(const QString &name,const QString &text)
    {
        QFile file(root.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        const auto bytes=text.toUtf8();
        QCOMPARE(file.write(bytes),bytes.size());
    }
    QAction *action(const QString &name) const
    {
        return window->findChild<QAction *>("action."+name);
    }
    QToolButton *button(const QString &name) const
    {
        return window->findChild<QToolButton *>(name);
    }
    QModelIndex entry(const QString &name) const
    {
        auto *model=view->model();
        return model->match(model->index(0,0),Qt::DisplayRole,name,1,Qt::MatchExactly).value(0);
    }
    void click(const QString &name)
    {
        const auto index=entry(name);
        QVERIFY(index.isValid());
        view->scrollTo(index);
        const auto rect=view->visualRect(index);
        QVERIFY(view->viewport()->rect().contains(rect.center()));
        QTest::mouseClick(view->viewport(),Qt::LeftButton,{},rect.center());
    }
    void openOverview()
    {
        QVERIFY(window->openPath(root.path()));
        QTRY_VERIFY(panel->isVisible());
        QTRY_VERIFY(entry("索引.md").isValid());
        QTRY_VERIFY(tree->topLevelItemCount()>=8);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(sandbox.isValid());
        qApp->setOrganizationName("InkkTests");
        qApp->setApplicationName("Browser");
        qApp->setProperty("inkkDemo",true);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,sandbox.path());
        QVERIFY(installLanguage(*qApp,qEnvironmentVariable("INKK_TEST_LANG","zh_CN")));
        installInterfaceStyle();
    }

    void init()
    {
        QSettings().clear();
        QSettings().setValue("emptyStart",true);
        root=QDir(sandbox.filePath("笔记 & 录音 "+QString::number(++sequence)));
        for (const auto *dir:{"采访/老街","资料","node_modules/包","空目录"})
            QVERIFY(root.mkpath(dir));
        write("采访/原稿.md","# 访谈记录\n\n看见了 **石桥**，走向 [[渡口]]。");
        write("采访/老街/雨天.md","# 下了一场雨");
        write("node_modules/包/index.js","export default 2;");
        write("索引.md","# 清晨的街道\n\n卷帘门升起。");
        write("便条.txt","临时清单");
        write("LICENSE","Plain text");
        write("logo.bin",QString(QChar::Null)+"binary");
        write(".private","not visible");
        window=std::make_unique<MainWindow>();
        window->resize(testSize({1270,830}));
        window->show();
        window->activateWindow();
        panel=window->findChild<WorkspaceBrowser *>();
        view=window->findChild<FolderView *>();
        editor=window->findChild<MarkdownEditor *>();
        tree=window->findChild<QTreeWidget *>("documents");
        tabs=window->findChild<QTabBar *>("notebooks");
        QVERIFY(view && panel && editor && tree && tabs);
        QTRY_VERIFY(window->isActiveWindow());
    }

    void cleanup()
    {
        window.reset();
        QVERIFY(QThreadPool::globalInstance()->waitForDone(10000));
    }

    void indexAndLimits()
    {
        const auto library=scanFolder(root.path(),false);
        const auto listing=listFolder(library,root.path(),false,{});
        QVERIFY(listing.readable);
        QCOMPARE(listing.items.size(),8);
        const auto named=[&](const QString &name) {
            for (const auto &item:listing.items)
                if (item.name==name) return item;
            return FolderItem{};
        };
        const auto notes=named("采访");
        QCOMPARE(notes.children,2);
        QCOMPARE(notes.title,"访谈记录");
        QVERIFY(notes.excerpt.contains("石桥") && notes.excerpt.contains("渡口"));
        QVERIFY(!notes.excerpt.contains("[[") && !notes.excerpt.contains("**"));
        QCOMPARE(named("索引.md").excerpt,"卷帘门升起。");
        QCOMPARE(named("便条.txt").excerpt,"临时清单");
        QCOMPARE(named("node_modules").children,-1);
        QCOMPARE(named("空目录").children,0);
        QVERIFY(!named("logo.bin").path.isEmpty() && named("logo.bin").excerpt.isEmpty());
        QVERIFY(!listFolder(library,sandbox.path(),true,{}).readable);
        QVERIFY(!listFolder(library,root.filePath("missing"),false,{}).readable);
        const auto late=listFolder(library,root.filePath("node_modules/包"),false,{});
        QCOMPARE(late.items.size(),1);
        QVERIFY(late.items.front().excerpt.isEmpty());
        QCOMPARE(late.items.front().name,"index.js");
    }

    void localCovers()
    {
        const auto path=root.filePath("采访/渡船.png");
        QVERIFY(samples::riverMorning().save(path));
        write("采访/原稿.md","# 看渡船\n\n![本地图片](渡船.png)\n\n河水。");
        write("插图.md","# 渡口\n\n![船](采访/渡船.png)");
        write("不读取.md","![无关](../hidden.png)\n\n![网络](https://example.org/ocean.jpg)");
        const auto listing=listFolder(scanFolder(root.path(),false),root.path(),false,{});
        int covers=0;
        for (const auto &file:listing.items) {
            if (file.name=="采访" || file.name=="插图.md") {
                QCOMPARE(file.thumbnail,path);
                ++covers;
            } else QVERIFY(file.thumbnail.isEmpty());
        }
        QCOMPARE(covers,2);
        openOverview();
        QTRY_VERIFY(entry("插图.md").isValid());
        view->scrollTo(entry("插图.md"));
        const auto visibleCover=[&] {
            const auto area=view->visualRect(entry("插图.md"));
            const auto pixels=view->viewport()->grab(area).toImage();
            int count=0;
            for (int y=0;y<pixels.height();++y)
                for (int x=0;x<pixels.width();++x) {
                    const auto c=pixels.pixelColor(x,y);
                    if (c.red()>175 && c.red()-c.blue()>30) ++count;
                }
            return count>120;
        };
        QTRY_VERIFY(visibleCover());
        // Changing the picture in place must invalidate the cached image,
        // even though neither the note timestamp nor its thumbnail path moved.
        QImage replacement(137,83,QImage::Format_RGB32);
        const QColor green(24,231,46);
        replacement.fill(green);
        QVERIFY(replacement.save(path));
        action("refresh")->trigger();
        const auto showsReplacement=[&] {
            const auto index=entry("插图.md");
            if (!index.isValid()) return false;
            view->scrollTo(index);
            const auto box=view->visualRect(index);
            const QPoint sample(box.center().x(),box.top()+32);
            if (!view->viewport()->rect().contains(sample)) return false;
            const auto pixel=view->viewport()->grab(QRect(sample,QSize(3,3))).toImage().pixelColor(1,1);
            return pixel.green()>200 && pixel.red()<60 && pixel.blue()<80;
        };
        QTRY_VERIFY(showsReplacement());
    }

    void coversOutsideCurrentDirectory()
    {
        const auto image=root.filePath("资料/渡口.png");
        QVERIFY(samples::riverMorning().save(image));
        write("采访/原稿.md","![船](../资料/渡口.png)");
        write("采访/其他.md","![隐藏](../.private.png)\n![延迟加载](../node_modules/包/其他.png)");
        QVERIFY(QFile::copy(image,root.filePath(".private.png")));
        QVERIFY(QFile::copy(image,root.filePath("node_modules/包/其他.png")));
        const auto listing=listFolder(scanFolder(root.path(),false),root.filePath("采访"),false,{});
        QCOMPARE(listing.items.size(),3);
        for (const auto &file:listing.items) {
            if (file.name=="原稿.md") QCOMPARE(file.thumbnail,image);
            else QVERIFY(file.thumbnail.isEmpty());
        }
    }

#ifdef Q_OS_UNIX
    void coversThroughWorkspaceLink()
    {
        const QDir link(sandbox.filePath("link-"+QString::number(sequence)));
        QVERIFY(QFile::link(root.path(),link.path()));
        QVERIFY(samples::riverMorning().save(root.filePath("资料/渡口.png")));
        write("采访/原稿.md","![船](../资料/渡口.png)");
        const auto listing=listFolder(scanFolder(link.path(),false),link.filePath("采访"),false,{});
        bool found=false;
        for (const auto &file:listing.items) {
            if (file.name!="原稿.md") continue;
            QCOMPARE(file.thumbnail,link.filePath("资料/渡口.png"));
            found=true;
        }
        QVERIFY(found);
    }
#endif

    void responsiveGrid()
    {
        for(int i=0;i<15;++i) write(QString("天空%1.md").arg(i),"一份手记");
        openOverview();
        for (const auto &requested:{QSize(1270,830),QSize(480,340),QSize(900,575),QSize(1480,830)}) {
            const auto size=testSize(requested);
            window->resize(size);
            QCoreApplication::processEvents();
            QCOMPARE(window->size(),size);
            const int room=view->viewport()->width();
            const int cols=room/view->gridSize().width();
            QVERIFY(cols>=2);
            if (size.width()>=1150 && size.width()<=1270) QCOMPARE(cols,4);
            const auto last=view->model()->index(cols-1,0);
            QTRY_COMPARE(view->visualRect(last).top(),view->visualRect(view->model()->index(0,0)).top());
            QVERIFY(room-view->visualRect(last).right()<22);
            QVERIFY(view->viewport()->rect().contains(view->visualRect(last)));
            QCOMPARE(view->horizontalScrollBar()->maximum(),0);
        }
        button("folderLayout")->click();
        QVERIFY(view->gridSize().height()<64);
        QCOMPARE(QSettings().value("folderList").toBool(),true);
        action("theme")->trigger();
        QVERIFY(view->gridSize().height()<64);
        button("folderClose")->click();
        QVERIFY(!panel->isVisible() && editor->isVisible());
    }

    void cardHitArea()
    {
        openOverview();
        const auto first=view->model()->index(0,0);
        const auto rect=view->visualRect(first);
        QVERIFY(rect.isValid());
        QCOMPARE(view->indexAt(rect.center()),first);
        QSignalSpy opened(view,&FolderView::openRequested);
        const QPoint gap(rect.right()-2,rect.center().y());
        QVERIFY(!view->indexAt(gap).isValid());
        QTest::mouseClick(view->viewport(),Qt::LeftButton,{},gap);
        QTest::mousePress(view->viewport(),Qt::LeftButton,{},rect.center());
        QTest::mouseRelease(view->viewport(),Qt::LeftButton,{},gap);
        QCOMPARE(opened.count(),0);
        auto *scopes=panel->findChild<QTabBar *>("folderScopes");
        QVERIFY(scopes);
        scopes->setCurrentIndex(FolderView::Files);
        scopes->setFocus();
        QTRY_VERIFY(scopes->hasFocus());
        QTest::keyClick(scopes,Qt::Key_Down);
        QTRY_VERIFY(view->hasFocus());
        QCOMPARE(view->currentPath(),view->model()->index(0,0).data(FolderView::Path).toString());
    }

    void folderFiltersAndHistory()
    {
        openOverview();
        auto *scopes=panel->findChild<QTabBar *>("folderScopes");
        QVERIFY(scopes);
        QCOMPARE(scopes->count(),int(FolderView::ScopeCount));
        QCOMPARE(view->model()->rowCount(),8);
        const auto choose=[&](int scope) {
            QTest::mouseClick(scopes,Qt::LeftButton,{},scopes->tabRect(scope).center());
            QCOMPARE(scopes->currentIndex(),scope);
        };
        choose(FolderView::Files);
        QCOMPARE(view->model()->rowCount(),4);
        QVERIFY(entry("LICENSE").isValid() && entry("logo.bin").isValid());
        QVERIFY(!entry("采访").isValid());
        view->setCurrentIndex(entry("索引.md"));
        QTest::keyClick(view,Qt::Key_Space,Qt::ControlModifier);
        QTRY_VERIFY(entry("索引.md").data(FolderView::Pinned).toBool());
        choose(FolderView::PinnedOnly);
        QCOMPARE(view->model()->rowCount(),1);
        QVERIFY(entry("索引.md").isValid());
        button("findButton")->click();
        auto *filter=window->findChild<QLineEdit *>("folderFilter");
        filter->setText("采访");
        QCOMPARE(view->model()->rowCount(),0);
        choose(FolderView::Folders);
        QCOMPARE(view->model()->rowCount(),1);
        QVERIFY(entry("采访").isValid());
        QTest::keyClick(filter,Qt::Key_Escape);
        QTRY_COMPARE(view->model()->rowCount(),4);
        click("采访");
        QTRY_VERIFY(entry("原稿.md").isValid());
        QCOMPARE(scopes->currentIndex(),int(FolderView::All));
        action("back")->trigger();
        QTRY_VERIFY(entry("采访").isValid());
        QCOMPARE(scopes->currentIndex(),int(FolderView::Folders));
        QCOMPARE(view->model()->rowCount(),4);
        QCOMPARE(panel->currentPath(),root.filePath("采访"));
        button("folderLayout")->click();
        choose(FolderView::PinnedOnly);
        view->setCurrentIndex(entry("索引.md"));
        QTest::keyClick(view,Qt::Key_Space,Qt::ControlModifier);
        QTRY_COMPARE(view->model()->rowCount(),0);
        QVERIFY(panel->findChild<QLabel *>("folderEmpty")->isVisible());
        choose(FolderView::All);
        QCOMPARE(view->model()->rowCount(),8);
    }

    void retainReadingPosition()
    {
        for (int i=0;i<56;++i) write(QString("笔记 %1.md").arg(i),"一份手记");
        openOverview();
        QTRY_COMPARE(view->model()->rowCount(),64);
        view->clearSelection();
        QVERIFY(panel->currentPath().isEmpty());
        view->verticalScrollBar()->setValue(view->gridSize().height()*4);
        QCoreApplication::processEvents();
        const auto anchor=view->indexAt(QPoint(view->gridSize().width()/2,view->gridSize().height()/2));
        QVERIFY(anchor.isValid() && anchor.row()>0);
        button("folderLayout")->click();
        QTRY_VERIFY(view->viewport()->rect().contains(view->visualRect(anchor).center()));
        QVERIFY(panel->currentPath().isEmpty());
        const auto selected=view->model()->index(anchor.row()+2,0);
        view->setCurrentIndex(selected);
        button("folderLayout")->click();
        QTRY_VERIFY(view->viewport()->rect().contains(view->visualRect(selected).center()));
        QCOMPARE(view->currentIndex(),selected);
    }

    void restoreAfterFilteringAndReflow()
    {
        for (int i=0;i<72;++i) write(QString("笔记 %1.md").arg(i),"一份手记");
        openOverview();
        QTRY_COMPARE(view->model()->rowCount(),80);
        view->verticalScrollBar()->setValue(view->gridSize().height()*4+12);
        const auto hit=view->indexAt(QPoint(view->gridSize().width()/2,view->gridSize().height()/2));
        QVERIFY(hit.isValid() && hit.row()>0);
        view->setCurrentIndex(hit);
        const auto name=hit.data().toString(),path=view->currentPath();
        const auto scroll=view->verticalScrollBar()->value();
        QVERIFY(!path.isEmpty() && scroll>0);

        panel->find();
        auto *filter=window->findChild<QLineEdit *>("folderFilter");
        QTRY_VERIFY(filter->hasFocus());
        filter->setText("索引.md");
        QCOMPARE(view->model()->rowCount(),1);
        QCOMPARE(view->currentPath(),root.filePath("索引.md"));
        filter->setText("没有这个文件");
        QCOMPARE(view->model()->rowCount(),0);
        QTest::keyClick(filter,Qt::Key_Escape);
        QTRY_COMPARE(view->currentPath(),path);
        QCOMPARE(view->verticalScrollBar()->value(),scroll);

        window->resize(testSize({690,670}));
        const auto visible=[&] {
            return view->viewport()->rect().contains(view->visualRect(entry(name)).center());
        };
        QTRY_VERIFY(visible());
        for (int i=0;i<10;++i) QVERIFY(root.mkdir(QString("新目录 %1").arg(i)));
        QTRY_COMPARE(view->model()->rowCount(),90);
        QTRY_VERIFY(visible());
        QCOMPARE(view->currentPath(),path);
    }

    void folderControlsFit()
    {
        openOverview();
        auto *scopes=panel->findChild<QTabBar *>("folderScopes");
        QVERIFY(scopes);
        for (int px:{18,12,14}) {
            QSettings().setValue("uiSize",px);
            action("theme")->trigger();
            for (const auto &size:{QSize(480,340),QSize(600,410),QSize(1270,830)}) {
                window->resize(testSize(size));
                QCoreApplication::processEvents();
                QCOMPARE(window->size(),testSize(size));
                for (int i=0;i<scopes->count();++i) {
                    const QRect tab=scopes->tabRect(i);
                    QVERIFY2(tab.left()>=0 && tab.right()<scopes->width(),
                        qPrintable(QString("Tab %1 spans %2..%3, strip %4 px, font %5 px")
                            .arg(i).arg(tab.left()).arg(tab.right()).arg(scopes->width()).arg(px)));
                    QVERIFY(scopes->tabRect(i).width()>20);
                    QVERIFY(!scopes->tabText(i).isEmpty() || !scopes->tabIcon(i).isNull());
                    QVERIFY(!scopes->tabToolTip(i).isEmpty());
#if QT_CONFIG(accessibility)
                    QCOMPARE(scopes->accessibleTabName(i),scopes->tabToolTip(i));
#endif
                }
                int right=scopes->mapTo(panel,QPoint(scopes->width(),0)).x();
                for (const auto *name:{"folderSort","folderLayout","folderCreate"}) {
                    const auto *tool=button(name);
                    QVERIFY(tool && tool->isVisible());
                    const int x=tool->mapTo(panel,QPoint()).x();
                    QVERIFY(x>=right);
                    right=x+tool->width();
                }
                QVERIFY(right<=panel->width());
            }
        }
    }

    void adaptiveLandscape()
    {
        auto palette=themeFor(false);
        SidebarSurface surface("scene",palette);
        surface.setAttribute(Qt::WA_DontShowOnScreen);
        surface.resize(248,460);
        QTreeWidget list(&surface);
        list.setHeaderHidden(true);
        list.setGeometry(10,35,228,380);
        surface.track(&list);
        auto *parent=new QTreeWidgetItem(&list,QStringList{"Folder"});
        for (int i=0;i<60;++i) new QTreeWidgetItem(parent,QStringList{QString::number(i)});
        surface.show();
        const auto grab=[&]{
            QCoreApplication::processEvents();
            return surface.grab({0,320,8,65}).toImage();
        };
        const auto contrast=[&](const QImage &sample) {
            int sum=0;
            for (int y=0;y<sample.height();++y)
                for (int x=0;x<sample.width();++x)
                    sum+=qAbs(qGray(palette.sidebar.rgb())-qGray(sample.pixel(x,y)));
            return double(sum)/(sample.width()*sample.height());
        };
        const auto day=grab();
        QVERIFY(contrast(day)>20);
        parent->setExpanded(true);
        QTRY_VERIFY(list.verticalScrollBar()->maximum()>0);
        QVERIFY(contrast(grab())<contrast(day)*.26);
        parent->setExpanded(false);
        QTRY_COMPARE(list.verticalScrollBar()->maximum(),0);
        QCOMPARE(grab(),day);
        palette=themeFor(true);
        surface.setScene(SidebarSurface::Mountains,{});
        const auto night=grab();
        QVERIFY(day!=night && contrast(night)>4);
        surface.setScene(SidebarSurface::Plain,{});
        QCOMPARE(contrast(grab()),0.);
    }

    void backgroundSample()
    {
        const auto path=root.filePath("照片.png");
        auto photo=samples::riverMorning();
        photo.setText("Comment","private location");
        QVERIFY(photo.save(path));
        const auto sample=SidebarSurface::sample(path);
        QCOMPARE(sample.size(),QSize(16,34));
        QVERIFY(sample.textKeys().isEmpty());
        QVERIFY(SidebarSurface::sample({}).isNull());
        QVERIFY(SidebarSurface::sample(root.filePath("索引.md")).isNull());
        write("损坏.png","not image data");
        QVERIFY(SidebarSurface::sample(root.filePath("损坏.png")).isNull());
        QSettings().setValue("sidebarSample",sample);
        QSettings().setValue("sidebarScene",int(SidebarSurface::Photo));
        QSettings().sync();
        QVERIFY(QFile::remove(path));
        QCOMPARE(QSettings().value("sidebarSample").value<QImage>().size(),sample.size());
        openOverview();
        auto *sidebar=window->findChild<QWidget *>("sidebar");
        QVERIFY(sidebar && sidebar->isVisible());
        const auto edge=[&]{return sidebar->grab(QRect(0,0,2,sidebar->height())).toImage();};
        const auto before=edge();
        action("theme")->trigger();
        action("theme")->trigger();
        const auto after=edge();
        QVERIFY(before!=after);
        QSettings().setValue("sidebarScene",int(SidebarSurface::Plain));
        action("theme")->trigger();
        action("theme")->trigger();
        QVERIFY(edge()!=after);
        QVERIFY(panel->isVisible());
    }

    void newInFolder()
    {
        const auto name=tabs->tabText(0);
        openOverview();
        click("采访");
        QTRY_VERIFY(entry("原稿.md").isValid());
        QTRY_VERIFY(tree->currentItem());
        QCOMPARE(tree->currentItem()->text(0),"采访");
        action("new")->trigger();
        QTRY_VERIFY(editor->isVisible());
        QCOMPARE(tabs->count(),1);
        QCOMPARE(tabs->tabText(0),name);
        editor->insertPlainText("新写的内容");
        QString suggested;
        QTimer::singleShot(60,this,[&]{
            auto *dialog=qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!dialog) {
                if (auto *box=QApplication::activeModalWidget()) box->close();
                return;
            }
            suggested=dialog->directory().absolutePath();
            dialog->reject();
        });
        action("save")->trigger();
        QCOMPARE(suggested,root.filePath("采访"));
        QVERIFY(editor->document()->isModified());
        QCOMPARE(editor->source(),"新写的内容");
    }

    void floatingSidebarAndSearch()
    {
        QSettings().setValue("overviewOnOpen",false);
        QVERIFY(window->openPath(root.path()));
        QVERIFY(!panel->isVisible());
        action("browse")->trigger();
        QTRY_VERIFY(entry("采访").isValid());
        auto *search=button("findButton");
        auto *filter=window->findChild<QLineEdit *>("folderFilter");
        QVERIFY(search && filter);
        search->click();
        QTRY_VERIFY(filter->isVisible());
        filter->setText("便条");
        QCOMPARE(view->model()->rowCount(),1);
        button("folderSort")->menu()->actions().last()->trigger();
        QCOMPARE(view->currentIndex().data().toString(),"便条.txt");
        search->click();
        QVERIFY(!filter->isVisible() && panel->isVisible());
        QTRY_COMPARE(view->model()->rowCount(),8);
        window->resize(480,340);
        auto *shade=window->findChild<QWidget *>("overlayShade");
        QVERIFY(shade);
        action("panel")->trigger();
        QTRY_VERIFY(shade->isVisible());
        QTest::mouseClick(shade,Qt::LeftButton,{},QPoint(shade->width()-30,100));
        QTRY_VERIFY(!shade->isVisible() && panel->isVisible());
        action("panel")->trigger();
        QTRY_VERIFY(shade->isVisible());
        QTest::keyClick(tree,Qt::Key_Escape);
        QTRY_VERIFY(!shade->isVisible() && panel->isVisible());
        QTest::keyClick(view,Qt::Key_Escape);
        QTRY_VERIFY(editor->isVisible());
    }

    void navigateAndFilter()
    {
        openOverview();
        click("采访");
        QTRY_VERIFY(entry("原稿.md").isValid());
        QTest::mouseDClick(view->viewport(),Qt::LeftButton,{},view->visualRect(entry("原稿.md")).center());
        QCOMPARE(panel->directory(),root.filePath("采访"));
        QVERIFY(panel->isVisible());
        click("老街");
        QTRY_VERIFY(entry("雨天.md").isValid());
        QVERIFY(action("back")->isEnabled());
        action("back")->trigger();
        QTRY_VERIFY(entry("原稿.md").isValid());
        action("forward")->trigger();
        QTRY_VERIFY(entry("雨天.md").isValid());
        QTest::keyClick(view,Qt::Key_Backspace);
        QTRY_VERIFY(entry("原稿.md").isValid());
        button("folderUp")->click();
        QTRY_VERIFY(entry("索引.md").isValid());
        QTest::keySequence(view,action("find")->shortcut());
        auto *filter=window->findChild<QLineEdit *>("folderFilter");
        QTRY_VERIFY(filter->hasFocus());
        filter->setText("卷帘门");
        QTRY_COMPARE(view->model()->rowCount(),1);
        QCOMPARE(view->currentIndex().data().toString(),"索引.md");
        QTest::keyClick(filter,Qt::Key_Escape);
        QVERIFY(!filter->isVisible() && panel->isVisible());
        QTRY_COMPARE(view->model()->rowCount(),8);
        click("空目录");
        QTRY_VERIFY(panel->findChild<QLabel *>("folderEmpty")->isVisible());
        QTest::keyClick(view,Qt::Key_Backspace);
        QTRY_VERIFY(entry("node_modules").isValid());
        click("node_modules");
        QTRY_VERIFY(entry("包").isValid());
        click("包");
        QTRY_VERIFY(entry("index.js").isValid());
        QTest::keyClick(view,Qt::Key_Return);
        QTRY_VERIFY(editor->isVisible() && editor->source()=="export default 2;");
        QCOMPARE(tabs->count(),1);
        QVERIFY(!action("back")->isEnabled());
    }

    void untouchedManuscript()
    {
        editor->insertPlainText("待修改的文稿");
        editor->selectAll();
        auto *doc=editor->document();
        QVERIFY(window->openPath(root.path()));
        QVERIFY(!panel->isVisible());
        QTRY_VERIFY(button("browseFolder")->isVisible());
        button("browseFolder")->click();
        QTRY_VERIFY(entry("便条.txt").isValid());
        QTest::keySequence(view,action("close")->shortcut());
        QTRY_VERIFY(editor->isVisible());
        QCOMPARE(editor->document(),doc);
        QCOMPARE(editor->textCursor().selectedText(),"待修改的文稿");
        QVERIFY(editor->document()->isUndoAvailable());
        QCOMPARE(tabs->count(),1);
        QTest::keySequence(editor,action("browse")->shortcut());
        QTRY_VERIFY(entry("便条.txt").isValid());
        click("便条.txt");
        QTRY_VERIFY(editor->isVisible() && editor->source()=="临时清单");
        QCOMPARE(tabs->count(),2);
        tabs->setCurrentIndex(0);
        QCOMPARE(editor->document(),doc);
        QCOMPARE(editor->source(),"待修改的文稿");
    }

    void pinsAndSort()
    {
        openOverview();
        const auto note=entry("索引.md");
        QVERIFY(note.row()>0);
        view->setCurrentIndex(note);
        QTest::keyClick(view,Qt::Key_Space,Qt::ControlModifier);
        QTRY_COMPARE(entry("索引.md").row(),0);
        QCOMPARE(tree->topLevelItem(0)->text(0),"索引.md");
        QVERIFY(tree->topLevelItem(0)->data(0,WorkspaceTree::Pinned).toBool());
        QVERIFY(entry("索引.md").data(FolderView::Pinned).toBool());
        QVERIFY(QSettings().value("workspacePins").toStringList().contains(root.filePath("索引.md")));
        auto *sort=button("folderSort")->menu();
        sort->actions().last()->trigger();
        QVERIFY(sort->actions().last()->isChecked());
        QCOMPARE(entry("索引.md").row(),0);
        click("采访");
        QTRY_VERIFY(entry("原稿.md").isValid());
        QVERIFY(sort->actions().first()->isChecked());
        button("folderUp")->click();
        QTRY_COMPARE(entry("索引.md").row(),0);
        QVERIFY(sort->actions().last()->isChecked());
        bool sent=false;
        QTimer::singleShot(0,this,[&]{
            auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu) return;
            if (auto *pin=menu->findChild<QAction *>("pinEntry")) {
                sent=true;
                pin->trigger();
            }
            menu->close();
        });
        tree->customContextMenuRequested(tree->visualItemRect(tree->topLevelItem(0)).center());
        QVERIFY(sent);
        QTRY_VERIFY(entry("索引.md").row()>0);
        QVERIFY(!entry("索引.md").data(FolderView::Pinned).toBool());
        QVERIFY(QSettings().value("workspacePins").toStringList().isEmpty());
    }

    void singleTabTrailAndRootChange()
    {
        openOverview();
        QVERIFY(window->openPath(root.filePath("采访/老街/雨天.md")));
        auto *trail=window->findChild<FolderTrail *>("tabTrail");
        QTRY_VERIFY(trail->isVisible());
        QToolButton *ancestor=nullptr;
        for (auto *part:trail->findChildren<QToolButton *>())
            if (part->property("directory").toString()==root.filePath("采访")) ancestor=part;
        QVERIFY(ancestor && ancestor->isVisible());
        ancestor->click();
        QTRY_VERIFY(entry("原稿.md").isValid());
        const auto other=root.filePath("资料");
        QVERIFY(window->openPath(other));
        QVERIFY(panel->isVisible());
        QTRY_COMPARE(panel->directory(),other);
        QVERIFY(!action("back")->isEnabled());
        QVERIFY(!action("forward")->isEnabled());
        QTRY_VERIFY(panel->findChild<QLabel *>("folderEmpty")->isVisible());
        action("closeFolder")->trigger();
        QVERIFY(!panel->isVisible() && !trail->isVisible() && !action("browse")->isEnabled());
        QCOMPARE(editor->source(),"# 下了一场雨");
    }

    void refreshAndRename()
    {
        openOverview();
        QVERIFY(!entry(".private").isValid());
        action("hidden")->trigger();
        QTRY_VERIFY(entry(".private").isValid());
        click("采访");
        QTRY_VERIFY(entry("原稿.md").isValid());
        write("采访/节选.md","# 夜晚");
        action("refresh")->trigger();
        QTRY_VERIFY(entry("节选.md").isValid());
        QVERIFY(QDir(root.filePath("采访")).rename("节选.md","短文.md"));
        action("refresh")->trigger();
        QTRY_VERIFY(entry("短文.md").isValid());
        QVERIFY(!entry("节选.md").isValid());
        QVERIFY(root.rename("采访","走访"));
        action("refresh")->trigger();
        QTRY_VERIFY(entry("走访").isValid());
        QCOMPARE(panel->directory(),root.path());
        QVERIFY(!action("back")->isEnabled() && !action("forward")->isEnabled());
    }

    void externalChangesOnVisibleCards()
    {
        QSignalSpy sources(panel,&WorkspaceBrowser::visibleSourcesChanged);
        openOverview();
        auto watching=[&](const QString &file) {
            return !sources.isEmpty() &&
                sources.constLast().at(0).value<QSet<QString>>().contains(root.filePath(file));
        };
        QTRY_VERIFY(watching("索引.md") && watching("采访/原稿.md"));
        QVERIFY(!watching("采访/老街/雨天.md"));
        const auto title=[&](const QString &name) {
            return entry(name).data(Qt::AccessibleDescriptionRole).toString();
        };
        QCOMPARE(title("索引.md"),"清晨的街道");
        QCOMPARE(title("采访"),"访谈记录");
        view->setCurrentIndex(entry("便条.txt"));
        write("索引.md","# 夜晚的街道\n\n卷帘门落下。");
        QTRY_COMPARE(title("索引.md"),"夜晚的街道");
        write("采访/原稿.md","# 街坊访谈\n\n市场打烊了。");
        QTRY_COMPARE(title("采访"),"街坊访谈");
        QCOMPARE(panel->currentPath(),root.filePath("便条.txt"));
        action("browse")->trigger();
        QTRY_VERIFY(!watching("索引.md"));
        QCOMPARE(tabs->count(),1);
    }

    void editingDoesNotInterruptClicks()
    {
        openOverview();
        QTRY_COMPARE(entry("索引.md").data(Qt::AccessibleDescriptionRole).toString(),"清晨的街道");
        const QPersistentModelIndex note=entry("索引.md");
        view->scrollTo(note);
        const auto point=view->visualRect(note).center();
        QSignalSpy opened(view,&FolderView::openRequested);
        QTest::mousePress(view->viewport(),Qt::LeftButton,{},point);
        write("索引.md","# 正在更新\n\n内容已经变化。");
        action("refresh")->trigger();
        QTRY_COMPARE(entry("索引.md").data(Qt::AccessibleDescriptionRole).toString(),"正在更新");
        QVERIFY(note.isValid());
        QTest::mouseRelease(view->viewport(),Qt::LeftButton,{},point);
        QCOMPARE(opened.count(),1);
        QCOMPARE(opened.constFirst().at(0).toString(),root.filePath("索引.md"));
    }

    void externalChangesOutsideVisibleCards()
    {
        openOverview();
        action("browse")->trigger();
        QTRY_VERIFY(!panel->isVisible());
        auto *index=window->findChild<WorkspaceIndex *>();
        QVERIFY(index);
        const auto heading=[&] {
            for (const auto &file:index->library().files)
                if (file.relative=="采访/老街/雨天.md") return file.title;
            return QString{};
        };
        QTRY_COMPARE(heading(),"下了一场雨");
        write("采访/老街/雨天.md","# 雨停了\n\n[[索引]]");
        QTRY_COMPARE(heading(),"雨停了");
        QCOMPARE(tabs->count(),1);
        QVERIFY(!panel->isVisible());
    }

    void renameBranch()
    {
        const auto oldPath=root.filePath("采访/老街/雨天.md");
        const auto newPath=root.filePath("走访/老街/雨天.md");
        openOverview();
        click("采访");
        QTRY_VERIFY(entry("老街").isValid());
        button("folderSort")->menu()->actions().last()->trigger();
        click("老街");
        QTRY_VERIFY(entry("雨天.md").isValid());
        view->setCurrentIndex(entry("雨天.md"));
        QTest::keyClick(view,Qt::Key_Space,Qt::ControlModifier);
        QTRY_VERIFY(entry("雨天.md").data(FolderView::Pinned).toBool());
        click("雨天.md");
        QTRY_VERIFY(editor->isVisible());
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("，带伞。");
        const auto content=editor->source();
        action("browse")->trigger();
        QTRY_VERIFY(entry("雨天.md").isValid());
        action("back")->trigger();
        action("back")->trigger();
        QTRY_VERIFY(entry("采访").isValid());
        view->setCurrentIndex(entry("采访"));
        QTimer::singleShot(45,this,[]{
            auto *dialog=qobject_cast<Dialog *>(QApplication::activeModalWidget());
            auto *input=dialog ? dialog->findChild<QLineEdit *>("entryName") : nullptr;
            if (!input) {
                if (auto *w=QApplication::activeModalWidget()) w->close();
                return;
            }
            input->setText("走访");
            QTest::keyClick(input,Qt::Key_Return);
            if (dialog->isVisible()) dialog->reject();
        });
        action("rename")->trigger();
        QVERIFY(!QFile::exists(oldPath) && QFile::exists(newPath));
        QTRY_VERIFY(entry("走访").isValid());
        QTRY_COMPARE(panel->currentPath(),root.filePath("走访"));
        QVERIFY(QSettings().value("workspacePins").toStringList().contains(newPath));
        QVERIFY(QSettings().value("folderSort").toMap().contains(root.filePath("走访")));
        action("forward")->trigger();
        QTRY_VERIFY(entry("老街").isValid());
        QVERIFY(button("folderSort")->menu()->actions().last()->isChecked());
        action("forward")->trigger();
        QTRY_VERIFY(entry("雨天.md").data(FolderView::Pinned).toBool());
        action("close")->trigger();
        QCOMPARE(editor->source(),content);
        QVERIFY(editor->document()->isModified());
        action("save")->trigger();
        QFile file(newPath);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(file.readAll()),content);
    }

    void moveWithOpenDocument()
    {
        const auto path=root.filePath("采访/老街/雨天.md");
        openOverview();
        QVERIFY(window->openPath(path));
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("，没有带伞。");
        const auto content=editor->source();
        QSignalSpy changed(window->findChild<WorkspaceIndex *>(),&WorkspaceIndex::changed);
        QVERIFY(root.rename("采访","走访"));
        QTRY_VERIFY(changed.count()>0);
        QTRY_VERIFY(!tree->findItems("走访",Qt::MatchExactly).isEmpty());
        QCOMPARE(editor->source(),content);
        QVERIFY(editor->document()->isModified());
        QTRY_VERIFY(window->findChild<QWidget *>("notice")->isVisible());
    }
};

int main(int argc,char **argv)
{
#ifdef Q_OS_WIN
    TestDesktop desktop;
    if (!desktop.isolated) qputenv("QT_QPA_PLATFORM","offscreen");
#endif
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);
    BrowserTest test;
    return QTest::qExec(&test,argc,argv);
}
#include "browser_test.moc"
