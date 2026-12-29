#include "app/mainwindow.h"
#include "editor/markdowneditor.h"
#include "ui/appearance.h"
#include "ui/dialog.h"
#include "testdesktop.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QScrollBar>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QTreeWidget>
#include <QWheelEvent>

using namespace inkk;

class TabsTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir sandbox;
    std::unique_ptr<MainWindow> window;
    MarkdownEditor *editor=nullptr;
    QTabBar *tabs=nullptr;
    QToolButton *all=nullptr;

    QAction *action(const QString &key) const
    {
        return window->findChild<QAction *>("action."+key);
    }

    void run(const QString &key)
    {
        auto *command=action(key);
        QVERIFY2(command && command->isEnabled(),qPrintable(key));
        command->trigger();
    }

    QString write(const QString &name,const QString &text={})
    {
        const auto path=sandbox.filePath(name);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        const auto bytes=(text.isEmpty() ? name : text).toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size()) return {};
        return path;
    }

    void openMany(int count)
    {
        for (int i=0;i<count;++i)
            QVERIFY(window->openPath(write(QString("note-%1.md").arg(i))));
        QCOMPARE(tabs->count(),count);
    }

    void answer(const char *response,int expected=1)
    {
        QTimer::singleShot(0,window.get(),[=]{
            auto *box=qobject_cast<Dialog *>(QApplication::activeModalWidget());
            if (!box) {
                if (auto *other=QApplication::activeModalWidget()) other->close();
                QFAIL("Expected a save confirmation");
            }
            auto *checklist=box->findChild<QListWidget *>("changedNotes");
            const int count=checklist ? checklist->count() : 1;
            auto *button=box->findChild<QPushButton *>(response);
            if (!button) box->reject();
            QVERIFY(button);
            button->click();
            QCOMPARE(count,expected);
        });
    }

private slots:
    void initTestCase()
    {
        QVERIFY(sandbox.isValid());
        qApp->setOrganizationName("InkkTests");
        qApp->setApplicationName("DocumentTabs");
        installInterfaceStyle();
        qApp->setFont(interfaceFont());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,sandbox.path());
    }

    void init()
    {
        QSettings().clear();
        QSettings().setValue("panel",false);
        window=std::make_unique<MainWindow>();
        window->resize(1060,620);
        window->show();
        window->activateWindow();
        editor=window->findChild<MarkdownEditor *>("editor");
        all=window->findChild<QToolButton *>("allTabs");
        tabs=window->findChild<QTabBar *>("notebooks");
        QVERIFY(editor && tabs && all);
        QTRY_VERIFY(editor->hasFocus());
    }

    void cleanup() { window.reset(); }

    void singleTabFitsItsFilename()
    {
        QVERIFY(window->openPath(write("短.md")));
        QTRY_COMPARE(tabs->count(),1);
        const auto name=tabs->fontMetrics().horizontalAdvance("短.md");
        const auto slot=tabs->tabRect(0);
        QVERIFY(slot.width()>=name+40 && slot.width()<=name+68);
        auto *close=tabs->tabButton(0,QTabBar::RightSide);
        QVERIFY(close && slot.contains(close->geometry().center()));
        editor->insertPlainText("改");
        QCOMPARE(tabs->tabRect(0),slot);
    }

    void repeatedCloseDoesNotMoveTargets()
    {
        openMany(14);
        tabs->setCurrentIndex(0);
        auto *doc=editor->document();
        const auto location=[&](int index) {
            auto *btn=tabs->tabButton(index,QTabBar::RightSide);
            return btn->mapTo(window.get(),btn->rect().center());
        };
        const auto point=location(1);
        for (int i=1;i<14;++i) {
            QCOMPARE(location(1),point);
            auto *button=tabs->tabButton(1,QTabBar::RightSide);
            QCOMPARE(window->childAt(point),button);
            QVERIFY(button->accessibleName().contains(QString("note-%1.md").arg(i)));
            QTest::mouseClick(button,Qt::LeftButton);
            QCOMPARE(tabs->count(),14-i);
            QCOMPARE(editor->document(),doc);
            QCOMPARE(editor->source(),"note-0.md");
        }
        QVERIFY(!all->isVisible());
        QVERIFY(window->childAt(point)!=window->findChild<QToolButton *>("newTab"));
    }

    void closingAfterWheelDoesNotSnapBack()
    {
        openMany(12);
        tabs->setCurrentIndex(0);
        const auto pos=tabs->tabRect(1).center();
        QWheelEvent wheel(pos,tabs->mapToGlobal(pos),{},QPoint(0,-240),Qt::NoButton,
                          Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(tabs,&wheel);
        const int offset=tabs->x();
        QVERIFY(offset<0);
        const int index=tabs->tabAt(QPoint(-offset+20,20));
        QVERIFY(index>0);
        QTest::mouseClick(tabs,Qt::MiddleButton,{},tabs->tabRect(index).center());
        QCOMPARE(tabs->x(),offset);
        QCOMPARE(tabs->currentIndex(),0);
        QCOMPARE(tabs->count(),11);
        run("nextTab");
        QVERIFY(tabs->parentWidget()->rect().contains(tabs->tabRect(1).translated(tabs->pos())));
    }

    void touchpadAndWheelKeepSeparateSteps()
    {
        openMany(12);
        tabs->setCurrentIndex(0);
        const auto pos=tabs->tabRect(1).center();
        const auto roll=[&](QPoint pixels,QPoint angle){
            QWheelEvent event(pos,tabs->mapToGlobal(pos),pixels,angle,Qt::NoButton,
                              Qt::NoModifier,Qt::NoScrollPhase,false);
            QApplication::sendEvent(tabs,&event);
        };
        roll({},{0,-115});
        QCOMPARE(tabs->x(),0);
        roll({-8,0},{});
        QCOMPARE(tabs->x(),0);
        roll({-46,0},{});
        const int slot=tabs->tabRect(0).width();
        QCOMPARE(tabs->x(),-slot);
        roll({-50,0},{});
        roll({0,-4},{});
        QCOMPARE(tabs->x(),-slot);
        roll({0,-52},{});
        QCOMPARE(tabs->x(),-2*slot);
        QCOMPARE(tabs->currentIndex(),0);
        QCOMPARE(editor->source(),"note-0.md");
    }

    void saveProtectionAndReopen()
    {
        openMany(4);
        tabs->setCurrentIndex(1);
        run("source");
        editor->insertPlainText("discarded ");
        run("new");
        editor->insertPlainText("untitled");
        auto *draft=editor->document();
        run("closeSaved");
        QCOMPARE(tabs->count(),2);
        QCOMPARE(editor->document(),draft);
        QVERIFY(!action("closeSaved")->isEnabled());
        answer("dialogCancel",2);
        QTest::keySequence(editor,action("closeAll")->shortcut());
        QCOMPARE(tabs->count(),2);
        QCOMPARE(editor->document(),draft);
        QCOMPARE(editor->source(),"untitled");
        answer("dialogDiscard",2);
        run("closeAll");
        QCOMPARE(tabs->count(),1);
        QVERIFY(editor->source().isEmpty());
        QVERIFY(!editor->document()->isModified());
        QVERIFY(!write("note-1.md","updated on disk").isEmpty());
        QTRY_VERIFY(editor->hasFocus());
        QVERIFY(action("reopenTab")->isEnabled());
        QTest::keySequence(editor,QKeySequence("Ctrl+Shift+T"));
        QCOMPARE(editor->source(),"updated on disk");
        QVERIFY(!editor->isVisual());
        QCOMPARE(tabs->count(),1);
        QVERIFY(!editor->document()->isModified());
        run("reopenTab");
        QCOMPARE(editor->source(),"note-0.md");
        QCOMPARE(tabs->currentIndex(),0);
        run("clearRecent");
        QVERIFY(!action("reopenTab")->isEnabled());
    }

    void closeSavedKeepsChangedBackgroundCopies()
    {
        openMany(3);
        QVERIFY(QFile::remove(sandbox.filePath("note-0.md")));
        QVERIFY(!write("note-1.md","NOTE-1.MD").isEmpty());
        // Both changes happen while note-2 is active, before any watcher tick.
        run("closeSaved");
        QCOMPARE(tabs->count(),2);
        QVERIFY(!action("closeSaved")->isEnabled());
        tabs->setCurrentIndex(0);
        QCOMPARE(editor->source(),"note-0.md");
        tabs->setCurrentIndex(1);
        QCOMPARE(editor->source(),"note-1.md");
    }

    void renameCannotTakeOverMissingTab()
    {
        openMany(2);
        const auto missing=sandbox.filePath("note-0.md");
        QVERIFY(QFile::remove(missing));
        bool refused=false;
        QTimer::singleShot(0,window.get(),[&refused] {
            auto *box=qobject_cast<Dialog *>(QApplication::activeModalWidget());
            auto *input=box ? box->findChild<QLineEdit *>("entryName") : nullptr;
            auto *submit=box ? box->findChild<QPushButton *>("dialogPrimary") : nullptr;
            if (input && submit) {
                input->setText("note-0"); // The .md extension is inferred.
                submit->click();
                refused=box->isVisible() && box->findChild<QWidget *>("dialogError")->isVisible();
            }
            if (auto *modal=QApplication::activeModalWidget()) modal->close();
        });
        run("rename");
        QVERIFY(refused);
        QVERIFY(!QFileInfo::exists(missing));
        QVERIFY(QFileInfo::exists(sandbox.filePath("note-1.md")));
        QCOMPARE(tabs->count(),2);
        QCOMPARE(editor->source(),"note-1.md");
    }

    void reopeningUsesTabOrderAndSkipsMissingFiles()
    {
        openMany(5);
        tabs->moveTab(4,1);
        tabs->setCurrentIndex(1);
        run("close");
        run("reopenTab");
        QCOMPARE(editor->source(),"note-4.md");
        QCOMPARE(tabs->currentIndex(),1);
        run("close");
        QVERIFY(window->openPath(sandbox.filePath("note-4.md")));
        QVERIFY(!action("reopenTab")->isEnabled());
        tabs->setCurrentIndex(0);
        run("close");
        run("close");
        QVERIFY(QFile::remove(sandbox.filePath("note-1.md")));
        run("reopenTab");
        QCOMPARE(editor->source(),"note-0.md");
        QVERIFY(!action("reopenTab")->isEnabled());
    }

    void bulkReopenStartsAtFrontAndRebuildsOrder()
    {
        openMany(7);
        tabs->setCurrentIndex(6);
        editor->insertPlainText("keep ");
        tabs->setCurrentIndex(0);
        editor->insertPlainText("keep ");
        tabs->setCurrentIndex(4);
        run("closeSaved");
        QCOMPARE(tabs->count(),2);
        run("reopenTab");
        QCOMPARE(editor->source(),"note-4.md");
        QCOMPARE(tabs->currentIndex(),1);
        for (int i=0;i<4;++i) run("reopenTab");
        QCOMPARE(tabs->count(),7);
        for (int i=0;i<7;++i) QCOMPARE(tabs->tabText(i),QString("note-%1.md").arg(i));
        QVERIFY(!action("reopenTab")->isEnabled());
    }

    void moreThanFiftyTabsKeepTheActiveFile()
    {
        openMany(55);
        tabs->setCurrentIndex(53);
        run("closeAll");
        QCOMPARE(tabs->count(),1);
        run("reopenTab");
        QCOMPARE(editor->source(),"note-53.md");
        QCOMPARE(tabs->count(),1);
        run("reopenTab");
        QCOMPARE(tabs->tabText(0),"note-0.md");
        QCOMPARE(tabs->tabText(1),"note-53.md");
    }

    void contextActionsUseClickedTab()
    {
        openMany(6);
        tabs->setCurrentIndex(0);
        auto select=[&](int i,QString command){
            QTimer::singleShot(0,window.get(),[command]{
                auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget());
                QVERIFY(menu);
                QAction *choice=nullptr;
                bool destructive=false;
                for (auto *item:menu->actions()) {
                    if (item->text()==command) choice=item;
                    if (item->text().contains("回收站")) destructive=true;
                }
                if (destructive || !choice || !choice->isEnabled()) menu->close();
                QVERIFY(!destructive && choice && choice->isEnabled());
                menu->setActiveAction(choice);
                QTest::keyClick(menu,Qt::Key_Return);
            });
            emit tabs->customContextMenuRequested(tabs->tabRect(i).center());
        };
        select(2,"关闭右侧标签页");
        QCOMPARE(tabs->count(),3);
        QCOMPARE(editor->source(),"note-0.md");
        select(1,"关闭左侧标签页");
        QCOMPARE(tabs->count(),2);
        QCOMPARE(editor->source(),"note-1.md");
        select(1,"关闭其他标签页");
        QCOMPARE(tabs->count(),1);
        QCOMPARE(editor->source(),"note-2.md");
    }

    void filterAndCloseWithoutLosingTheList()
    {
        openMany(14);
        QVERIFY(window->openPath(write("north/README.md")));
        QVERIFY(window->openPath(write("south/README.md")));
        auto *active=editor->document();
        QTest::mouseClick(all,Qt::LeftButton);
        auto *box=window->findChild<Dialog *>("tabList");
        QVERIFY(box);
        auto *filter=box->findChild<QLineEdit *>("tabSearch");
        auto *rows=box->findChild<QListWidget *>("openTabs");
        QTRY_VERIFY(box->isVisible() && filter && filter->hasFocus() && rows);
        QVERIFY(rows->verticalScrollBar()->maximum()>0);
        QVERIFY(rows->visualItemRect(rows->currentItem()).intersects(rows->viewport()->rect()));
        filter->setText("readme");
        QCOMPARE(rows->count(),2);
        QVERIFY(rows->item(0)->toolTip().contains("north"));
        QVERIFY(rows->item(1)->toolTip().contains("south"));
        filter->setText("north/read");
        QCOMPARE(rows->count(),1);
        QVERIFY(rows->item(0)->toolTip().contains("north"));
        filter->setText("NORTH");
        QCOMPARE(rows->count(),1);
        QTest::keySequence(filter,action("close")->shortcut());
        QCOMPARE(tabs->count(),15);
        QCOMPARE(editor->document(),active);
        QVERIFY(box->isVisible());
        QCOMPARE(filter->text(),"NORTH");
        QTest::keyClick(filter,Qt::Key_Return);
        QCOMPARE(tabs->count(),15);
        QVERIFY(box->isVisible());
        filter->setText("note-1");
        QCOMPARE(rows->count(),5);
        auto target=rows->visualItemRect(rows->item(0));
        QTest::mouseClick(rows->viewport(),Qt::LeftButton,{},QPoint(target.right()-16,target.center().y()));
        QCOMPARE(tabs->count(),14);
        QCOMPARE(rows->count(),4);
        QCOMPARE(editor->document(),active);
        QTest::mouseClick(rows->viewport(),Qt::MiddleButton,{},rows->visualItemRect(rows->item(1)).center());
        QCOMPARE(tabs->count(),13);
        QCOMPARE(rows->count(),3);
        QVERIFY(filter->hasFocus());
        QTest::keyClick(filter,Qt::Key_Down);
        const auto name=rows->currentItem()->text();
        QTest::keyClick(filter,Qt::Key_Return);
        QTRY_VERIFY(!all->isDown());
        QCOMPARE(editor->source(),name);
        QTRY_VERIFY(editor->hasFocus());
    }

    void searchHintFollowsTheWindowTheme()
    {
        openMany(2);
        for (const bool dark : {false,true}) {
            if (dark) run("theme");
            all->click();
            auto *filter=window->findChild<QLineEdit *>("tabSearch");
            QTRY_VERIFY(filter && filter->isVisible());
            const auto &theme=editor->writingStyle().colors;
            const auto hint=filter->palette().color(QPalette::PlaceholderText);
            QCOMPARE(theme.dark,dark);
            QVERIFY(qAbs(hint.lightness()-theme.paper.lightness())*hint.alphaF()>60);
            QTest::keyClick(filter,Qt::Key_Escape);
            QTRY_VERIFY(!all->isDown());
            QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        }
    }

#if QT_VERSION < QT_VERSION_CHECK(6,5,0)
    void followsSystemPaletteOnOlderQt()
    {
        QSettings().setValue("followSystem",true);
        const auto original=qApp->palette();
        auto palette=original;
        palette.setColor(QPalette::Window,Qt::black);
        qApp->setPalette(palette);
        const bool dark=editor->writingStyle().colors.dark;
        palette.setColor(QPalette::Window,Qt::white);
        qApp->setPalette(palette);
        const bool light=!editor->writingStyle().colors.dark;
        qApp->setPalette(original);
        QVERIFY(dark && light);
    }
#endif

    void batchCloseInList()
    {
        openMany(8);
        auto *front=editor->document();
        all->click();
        auto *rows=window->findChild<QListWidget *>("openTabs");
        auto *close=window->findChild<QToolButton *>("closeSelectedTabs");
        QVERIFY(rows && close && !close->isVisible());
        auto select=[rows](int row,Qt::KeyboardModifiers mods) {
            QTest::mouseClick(rows->viewport(),Qt::LeftButton,mods,rows->visualItemRect(rows->item(row)).center());
        };
        select(1,Qt::ControlModifier);
        select(3,Qt::ControlModifier);
        QTRY_VERIFY(close->isVisible());
        QCOMPARE(rows->selectedItems().size(),2);
        QCOMPARE(editor->document(),front);
        QTest::mouseClick(close,Qt::LeftButton);
        QCOMPARE(rows->count(),6);
        QCOMPARE(tabs->count(),6);
        QCOMPARE(editor->document(),front);
        QCOMPARE(rows->item(1)->text(),"note-2.md");
        QCOMPARE(rows->item(2)->text(),"note-4.md");
        QVERIFY(!close->isVisible());
        select(0,Qt::ControlModifier);
        select(2,Qt::ShiftModifier);
        QCOMPARE(rows->selectedItems().size(),3);
        QTest::mouseClick(close,Qt::LeftButton);
        QCOMPARE(tabs->count(),3);
        QCOMPARE(editor->document(),front);
        QCOMPARE(tabs->tabText(0),"note-5.md");
        auto *filter=window->findChild<QLineEdit *>("tabSearch");
        QTest::keyClick(filter,Qt::Key_Escape);
        QTRY_VERIFY(!all->isDown());
    }

    void keyboardRangeInFocusMode()
    {
        openMany(7);
        run("focus");
        QTRY_VERIFY(!all->isVisible());
        run("allTabs");
        auto *filter=window->findChild<QLineEdit *>("tabSearch");
        auto *rows=window->findChild<QListWidget *>("openTabs");
        QTRY_VERIFY(filter && filter->hasFocus() && rows);
        QTest::keyClick(filter,Qt::Key_Up);
        QTest::keyClick(filter,Qt::Key_Up,Qt::ShiftModifier);
        QTest::keyClick(filter,Qt::Key_Up,Qt::ShiftModifier);
        QCOMPARE(rows->selectedItems().size(),3);
        QTest::keyClick(filter,Qt::Key_Down,Qt::ShiftModifier);
        QCOMPARE(rows->selectedItems().size(),2);
        QTest::keySequence(filter,action("close")->shortcut());
        QCOMPARE(tabs->count(),5);
        QCOMPARE(rows->item(3)->text(),"note-3.md");
        QCOMPARE(rows->item(4)->text(),"note-6.md");
        QCOMPARE(editor->source(),"note-6.md");
        QTest::keyClick(filter,Qt::Key_Escape);
        QTRY_VERIFY(!all->isDown());
        run("focus");
        QTRY_VERIFY(all->isVisible());
    }

    void closingRangeKeepsItsImmediateSuccessor()
    {
        openMany(9);
        tabs->setCurrentIndex(1);
        all->click();
        auto *filter=window->findChild<QLineEdit *>("tabSearch");
        auto *rows=window->findChild<QListWidget *>("openTabs");
        QTRY_VERIFY(filter && filter->hasFocus() && rows);
        QTest::keyClick(filter,Qt::Key_Down,Qt::ShiftModifier);
        QTest::keyClick(filter,Qt::Key_Down,Qt::ShiftModifier);
        QCOMPARE(rows->selectedItems().size(),3);
        QTest::keySequence(filter,action("close")->shortcut());
        QCOMPARE(tabs->count(),6);
        QCOMPARE(rows->currentRow(),1);
        QCOMPARE(rows->currentItem()->text(),"note-4.md");
        QCOMPARE(editor->source(),"note-4.md");
        QTest::keySequence(filter,action("close")->shortcut());
        QCOMPARE(tabs->count(),5);
        QCOMPARE(rows->currentItem()->text(),"note-5.md");
        QCOMPARE(editor->source(),"note-5.md");
        QTest::keyClick(filter,Qt::Key_Escape);
    }

    void selectOnlyFilteredTabs()
    {
        openMany(3);
        for (auto path:{"north/release/README.md","south/release/README.md","north/review/README.md"})
            QVERIFY(window->openPath(write(path)));
        auto *front=editor->document();
        all->click();
        auto *filter=window->findChild<QLineEdit *>("tabSearch");
        auto *rows=window->findChild<QListWidget *>("openTabs");
        auto *select=window->findChild<QToolButton *>("selectMatchingTabs");
        auto *close=window->findChild<QToolButton *>("closeSelectedTabs");
        QTRY_VERIFY(filter && filter->hasFocus() && rows && select && close);
        QCOMPARE(QDir::fromNativeSeparators(tabs->tabText(3)),"README · north/release");
        QCOMPARE(QDir::fromNativeSeparators(tabs->tabText(4)),"README · south/release");
        QCOMPARE(tabs->tabText(5),"README · review");
        filter->setText("README   RELEASE");
        QCOMPARE(rows->count(),2);
        QTest::keySequence(filter,QKeySequence("Ctrl+Shift+A"));
        QCOMPARE(rows->selectedItems().size(),2);
        QVERIFY(close->isVisible());
        QTest::mouseClick(select,Qt::LeftButton);
        QCOMPARE(rows->selectedItems().size(),1);
        QVERIFY(!close->isVisible());
        QTest::mouseClick(select,Qt::LeftButton);
        QCOMPARE(rows->selectedItems().size(),2);
        filter->setText("north  readme");
        QCOMPARE(rows->count(),2);
        QVERIFY(!close->isVisible());
        QCOMPARE(rows->selectedItems().size(),1);
        filter->setText("release readme");
        QTest::mouseClick(select,Qt::LeftButton);
        QTest::mouseClick(close,Qt::LeftButton);
        QCOMPARE(tabs->count(),4);
        QCOMPARE(editor->document(),front);
        QCOMPARE(tabs->tabText(3),"README.md");
        QVERIFY(!select->isEnabled() && !close->isVisible());
        QTest::keySequence(filter,action("close")->shortcut());
        QCOMPARE(tabs->count(),4);
        filter->clear();
        QCOMPARE(rows->count(),4);
        QVERIFY(select->isEnabled());
        QTest::keyClick(filter,Qt::Key_Escape);
    }

    void customCloseShortcutTakesPrecedence()
    {
        openMany(8);
        const QKeySequence closeKey("Ctrl+Shift+A");
        action("close")->setShortcut(closeKey);
        all->click();
        auto *filter=window->findChild<QLineEdit *>("tabSearch");
        auto *rows=window->findChild<QListWidget *>("openTabs");
        auto *select=window->findChild<QToolButton *>("selectMatchingTabs");
        QTRY_VERIFY(filter && filter->hasFocus() && rows && select);
        QCOMPARE(select->toolTip(),select->accessibleName());
        QTest::keySequence(filter,closeKey);
        QCOMPARE(tabs->count(),7);
        QCOMPARE(rows->selectedItems().size(),1);
        QTest::mouseClick(select,Qt::LeftButton);
        QCOMPARE(rows->selectedItems().size(),7);
        QCOMPARE(select->toolTip(),select->accessibleName());
        QTest::keyClick(filter,Qt::Key_Escape);
    }

    void pageThroughOpenTabs()
    {
        openMany(25);
        all->click();
        auto *filter=window->findChild<QLineEdit *>("tabSearch");
        auto *rows=window->findChild<QListWidget *>("openTabs");
        QTRY_VERIFY(filter && filter->hasFocus() && rows);
        QTest::keyClick(filter,Qt::Key_PageDown);
        QCOMPARE(rows->currentRow(),24);
        QTest::keyClick(filter,Qt::Key_PageUp,Qt::ShiftModifier);
        const int first=rows->currentRow();
        QVERIFY(first<23 && first>0);
        QCOMPARE(rows->selectedItems().size(),25-first);
        QVERIFY(rows->visualItemRect(rows->currentItem()).intersects(rows->viewport()->rect()));
        QTest::keyClick(filter,Qt::Key_PageUp);
        QVERIFY(rows->currentRow()<first);
        QCOMPARE(rows->selectedItems().size(),1);
        const auto title=rows->currentItem()->text();
        QTest::keyClick(filter,Qt::Key_Return);
        QCOMPARE(editor->source(),title);
        QTRY_VERIFY(editor->hasFocus());
    }

    void batchCancelLeavesAllTabsIntact()
    {
        openMany(6);
        for (const int index : {0,2}) {
            tabs->setCurrentIndex(index);
            editor->insertPlainText("draft ");
        }
        tabs->setCurrentIndex(5);
        auto *front=editor->document();
        all->click();
        auto *rows=window->findChild<QListWidget *>("openTabs");
        auto *filter=window->findChild<QLineEdit *>("tabSearch");
        QVERIFY(rows && filter);
        for (const int index : {0,2,3})
            QTest::mouseClick(rows->viewport(),Qt::LeftButton,Qt::ControlModifier,
                              rows->visualItemRect(rows->item(index)).center());
        QCOMPARE(rows->selectedItems().size(),3);
        answer("dialogCancel",2);
        QTest::keySequence(filter,action("close")->shortcut());
        QCOMPARE(tabs->count(),6);
        QCOMPARE(editor->document(),front);
        QVERIFY(!all->isDown());
        for (const int index : {0,2}) {
            tabs->setCurrentIndex(index);
            QCOMPARE(editor->source(),QString("draft note-%1.md").arg(index));
        }
    }

    void duplicateNamesUseDistinctParentFolders()
    {
        const auto a=write("frontend/src/index.ts");
        const auto b=write("backend/src/index.ts");
        QVERIFY(window->openPath(a));
        QVERIFY(window->openPath(b));
        QVERIFY(tabs->tabText(0).contains("frontend"));
        QVERIFY(tabs->tabText(1).contains("backend"));
        run("close");
        QCOMPARE(tabs->tabText(0),"index.ts");
        QVERIFY(tabs->tabToolTip(0).contains("frontend"));
    }

    void browsingReusesOnlyUntouchedFiles()
    {
        const auto a=write("browse/a.md");
        const auto b=write("browse/b.md");
        const auto c=write("browse/c.md");
        QVERIFY(!a.isEmpty() && !b.isEmpty() && !c.isEmpty());
        run("panel");
        QVERIFY(window->openPath(sandbox.filePath("browse")));
        auto *tree=window->findChild<QTreeWidget *>("documents");
        QTRY_COMPARE(tree->topLevelItemCount(),3);
        auto click=[&](int index){
            auto *item=tree->topLevelItem(index);
            QTest::mouseClick(tree->viewport(),Qt::LeftButton,{},tree->visualItemRect(item).center());
        };
        click(0);
        QTRY_COMPARE(editor->source(),"browse/a.md");
        QVERIFY(!tabs->tabIcon(0).isNull());
        click(1);
        QCOMPARE(editor->source(),"browse/b.md");
        QCOMPARE(tabs->count(),1);
        QVERIFY(!action("reopenTab")->isEnabled());
        QTest::mouseDClick(tabs,Qt::LeftButton,{},tabs->tabRect(0).center());
        QVERIFY(tabs->tabIcon(0).isNull());
        click(2);
        QCOMPARE(tabs->count(),2);
        QCOMPARE(editor->source(),"browse/c.md");
        editor->insertPlainText("something");
        QVERIFY(tabs->tabIcon(1).isNull());
        editor->undo();
        QVERIFY(editor->document()->isRedoAvailable());
        click(0);
        QCOMPARE(tabs->count(),3);
        tabs->setCurrentIndex(1);
        editor->redo();
        QCOMPARE(editor->source(),"somethingbrowse/c.md");
        QVERIFY(window->openPath(a));
        QVERIFY(tabs->tabIcon(2).isNull());
        QCOMPARE(tabs->count(),3);
        run("new");
        click(1);
        QCOMPARE(tabs->count(),4);
        QCOMPARE(editor->source(),"browse/b.md");
    }

    void keepTransientInItsOwnSlot()
    {
        QVERIFY(!write("single/a.md").isEmpty());
        QVERIFY(!write("single/b.md").isEmpty());
        QVERIFY(!write("single/c.md").isEmpty());
        run("panel");
        QVERIFY(window->openPath(sandbox.filePath("single")));
        auto *tree=window->findChild<QTreeWidget *>("documents");
        QTRY_COMPARE(tree->topLevelItemCount(),3);
        emit tree->itemClicked(tree->topLevelItem(0),0);
        run("new");
        editor->insertPlainText("other");
        auto *doc=editor->document();
        emit tree->itemClicked(tree->topLevelItem(1),0);
        QCOMPARE(tabs->count(),2);
        QCOMPARE(tabs->currentIndex(),0);
        QCOMPARE(editor->source(),"single/b.md");
        QVERIFY(!tabs->tabIcon(0).isNull());
        emit tree->itemDoubleClicked(tree->topLevelItem(1),0);
        QVERIFY(tabs->tabIcon(0).isNull());
        emit tree->itemClicked(tree->topLevelItem(2),0);
        QCOMPARE(tabs->count(),3);
        tabs->setCurrentIndex(1);
        QCOMPARE(editor->document(),doc);
        QCOMPARE(editor->source(),"other");
        tabs->setCurrentIndex(2);
        editor->insertPlainText("changed");
        run("save");
        QCOMPARE(tabs->count(),3);
        QVERIFY(tabs->tabIcon(2).isNull());
        emit tree->itemClicked(tree->topLevelItem(0),0);
        QCOMPARE(tabs->count(),4);
    }

    void explicitTreeOpenKeepsThePreviousPreview()
    {
        for (const auto *name : {"a.md","b.md","c.md","d.md"})
            QVERIFY(!write(QString("explicit/")+name).isEmpty());
        run("panel");
        QVERIFY(window->openPath(sandbox.filePath("explicit")));
        auto *tree=window->findChild<QTreeWidget *>("documents");
        QTRY_COMPARE(tree->topLevelItemCount(),4);
        auto click=[tree](int index,Qt::KeyboardModifiers keys=Qt::NoModifier) {
            const auto at=tree->visualItemRect(tree->topLevelItem(index)).center();
            QTest::mouseClick(tree->viewport(),Qt::LeftButton,keys,at);
        };
        click(0);
        click(1,Qt::ControlModifier);
        QCOMPARE(tabs->count(),2);
        QVERIFY(!tabs->tabIcon(0).isNull() && tabs->tabIcon(1).isNull());
        QCOMPARE(editor->source(),"explicit/b.md");
        click(2);
        QCOMPARE(tabs->count(),2);
        QCOMPARE(editor->source(),"explicit/c.md");
        tree->setCurrentItem(tree->topLevelItem(3));
        tree->setFocus();
        QTest::keyClick(tree,Qt::Key_Return);
        QCOMPARE(tabs->count(),3);
        QCOMPARE(editor->source(),"explicit/d.md");
        QVERIFY(tabs->tabIcon(2).isNull());
    }

    void browsingCanBeDisabled()
    {
        QSettings().setValue("reuseTab",false);
        QVERIFY(!write("persisted/a.md").isEmpty());
        QVERIFY(!write("persisted/b.md").isEmpty());
        run("panel");
        QVERIFY(window->openPath(sandbox.filePath("persisted")));
        auto *tree=window->findChild<QTreeWidget *>("documents");
        QTRY_COMPARE(tree->topLevelItemCount(),2);
        emit tree->itemClicked(tree->topLevelItem(0),0);
        emit tree->itemClicked(tree->topLevelItem(1),0);
        QCOMPARE(tabs->count(),2);
        QVERIFY(tabs->tabIcon(0).isNull() && tabs->tabIcon(1).isNull());
    }

    void tabListCancelKeepsDirtyBackground()
    {
        openMany(3);
        tabs->setCurrentIndex(0);
        editor->insertPlainText("draft ");
        tabs->setCurrentIndex(2);
        auto *front=editor->document();
        all->click();
        auto *box=window->findChild<Dialog *>("tabList");
        QVERIFY(box);
        auto *rows=box->findChild<QListWidget *>("openTabs");
        QVERIFY(rows);
        answer("dialogCancel");
        QTest::mouseClick(rows->viewport(),Qt::MiddleButton,{},rows->visualItemRect(rows->item(0)).center());
        QCOMPARE(tabs->count(),3);
        QCOMPARE(editor->document(),front);
        QVERIFY(!all->isDown());
        tabs->setCurrentIndex(0);
        QCOMPARE(editor->source(),"draft note-0.md");
    }
};

int main(int argc,char **argv)
{
#ifdef Q_OS_WIN
    TestDesktop desktop;
    if (!desktop.isolated) qputenv("QT_QPA_PLATFORM","offscreen");
#endif
    QApplication app(argc,argv);
    TabsTest test;
    return QTest::qExec(&test,argc,argv);
}
#include "tabs_test.moc"
