#include "app/fileopenevents.h"
#include "app/mainwindow.h"
#include "documents/guides.h"
#include "editor/markdowneditor.h"
#include "integrations/desktop.h"
#include "integrations/vault.h"
#include "preview/markdownpreview.h"
#include "ui/appearance.h"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QFileOpenEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSystemTrayIcon>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QtConcurrentRun>

using namespace inkk;

class DesktopTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir root;

private slots:
    void initTestCase()
    {
        QVERIFY(root.isValid());
        qApp->setOrganizationName("InkkTests");
        qApp->setApplicationName("DesktopTest");
        qputenv("INKK_PROFILE",root.path().toUtf8());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,root.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,root.path());
        installInterfaceStyle();
    }

    void init() { QSettings().clear(); }

#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    void forwardToCurrentWindow()
    {
        const auto first=root.filePath("已打开 #1.md");
        const auto second=root.filePath("two & 二.md");
        const auto third=root.filePath("line + 3.txt");
        TextFile one{"# First"},two{"# Second"},three{"Final file"};
        QString error;
        QVERIFY(writeFile(first,one,error));
        QVERIFY(writeFile(second,two,error));
        QVERIFY(writeFile(third,three,error));
        FileOpenEvents receiver;
        QVERIFY(receiver.listenForDocuments());
        {
            FileOpenEvents other;
            QVERIFY(!other.listenForDocuments());
        }
        QVERIFY(!FileOpenEvents::forwardDocuments({}));
        QVERIFY(!FileOpenEvents::forwardDocuments({first,root.path()}));
        QVERIFY(!FileOpenEvents::forwardDocuments({first,root.filePath("absent.md")}));

        MainWindow window;
        QVERIFY(window.openPath(first));
        window.show();
        receiver.attach(window);
        auto *editor=window.findChild<MarkdownEditor *>();
        auto *tabs=window.findChild<QTabBar *>("notebooks");
        QVERIFY(editor && tabs);
        editor->insertPlainText("draft ");
        const auto draft=editor->source();
        QDialog modal(&window);
        modal.setModal(true);
        modal.show();
        QTRY_COMPARE(QApplication::activeModalWidget(),&modal);
        auto send=QtConcurrent::run([=]{
            return FileOpenEvents::forwardDocuments({first,second,third});
        });
        QTRY_VERIFY(send.isFinished());
        QVERIFY(send.result());
        QVERIFY(receiver.hasPendingFiles());
        QCOMPARE(tabs->count(),1);
        QCOMPARE(editor->source(),draft);
        modal.reject();
        QTRY_COMPARE(tabs->count(),3);
        QCOMPARE(editor->source(),three.text);
        window.hide();
        auto reopen=QtConcurrent::run([first]{return FileOpenEvents::forwardDocuments({first});});
        QTRY_VERIFY(reopen.isFinished());
        QVERIFY(reopen.result());
        QTRY_VERIFY(window.isVisible());
        QCOMPARE(tabs->count(),3);
        QCOMPARE(editor->source(),draft);
        QVERIFY(editor->document()->isModified());
    }

    void forwardingWhileClosing()
    {
        const auto first=root.filePath("accepted.md");
        const auto second=root.filePath("after-cancel.md");
        TextFile one{"# Accepted"},two{"# After cancel"};
        QString error;
        QVERIFY(writeFile(first,one,error));
        QVERIFY(writeFile(second,two,error));
        FileOpenEvents receiver;
        QVERIFY(receiver.listenForDocuments());
        MainWindow window;
        receiver.attach(window);
        window.show();
        auto *editor=window.findChild<MarkdownEditor *>();
        QVERIFY(editor);

        // A batch already acknowledged behind a modal must not be abandoned
        // if Close arrives before the queued opening can run.
        QDialog modal(&window);
        modal.setModal(true);
        modal.show();
        QTRY_COMPARE(QApplication::activeModalWidget(),&modal);
        auto send=QtConcurrent::run([first]{return FileOpenEvents::forwardDocuments({first});});
        QTRY_VERIFY(send.isFinished());
        QVERIFY(send.result() && receiver.hasPendingFiles());
        modal.reject();
        QVERIFY(!window.close());
        QTRY_COMPARE(editor->source(),one.text);

        editor->insertPlainText("draft ");
        const auto draft=editor->source();
        bool checked=false;
        QTimer::singleShot(0,&window,[&] {
            auto *prompt=window.findChild<QDialog *>("saveChanges");
            const auto cancel=qScopeGuard([&]{
                if (prompt) prompt->reject();
                else if (auto *other=QApplication::activeModalWidget()) other->close();
            });
            QVERIFY(prompt && prompt->isVisible());
            auto during=QtConcurrent::run([second]{return FileOpenEvents::forwardDocuments({second});});
            QTRY_VERIFY(during.isFinished());
            QVERIFY(!during.result());
            QVERIFY(!receiver.hasPendingFiles());
            checked=true;
        });
        QVERIFY(!window.close());
        QVERIFY(checked);
        QCOMPARE(editor->source(),draft);
        // The deferred dispatcher re-enables the receiver once the nested
        // modal event loop has returned.
        QTest::qWait(180);
        auto after=QtConcurrent::run([second]{return FileOpenEvents::forwardDocuments({second});});
        QTRY_VERIFY(after.isFinished());
        QVERIFY(after.result());
        QTRY_COMPARE(editor->source(),two.text);
    }
#endif

    void restoreWindowAndProtectDialog()
    {
        QWidget owner;
        Desktop desktop(&owner);
        owner.showMaximized();
        QTRY_VERIFY(owner.isMaximized());
        owner.showMinimized();
        QTRY_VERIFY(owner.isMinimized());
        desktop.showWindow();
        QTRY_VERIFY(owner.isVisible() && owner.isMaximized() && !owner.isMinimized());
        auto *tray=desktop.findChild<QSystemTrayIcon *>();
        QVERIFY(tray && tray->contextMenu());
        auto *menu=tray->contextMenu();
        QDialog modal(&owner);
        modal.setModal(true);
        modal.show();
        QTRY_COMPARE(QApplication::activeModalWidget(),&modal);
        QVERIFY(QMetaObject::invokeMethod(menu,"aboutToShow",Qt::DirectConnection));
        QVERIFY(menu->actions().first()->isEnabled());
        QVERIFY(!menu->actions().at(1)->isEnabled());
        QVERIFY(!menu->actions().last()->isEnabled());
        modal.reject();
        QVERIFY(QMetaObject::invokeMethod(menu,"aboutToShow",Qt::DirectConnection));
        QVERIFY(menu->actions().at(1)->isEnabled());
        QVERIFY(menu->actions().last()->isEnabled());
    }

    void previewKeyboardAndFileChanges()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto longName=QString("Reading notes ").repeated(6)+".md";
        const auto first=folder.filePath(longName);
        TextFile note{QString("A long line of text.\n\n").repeated(180)};
        QString error;
        QVERIFY(writeFile(first,note,error));
        QuickLook look(nullptr);
        look.resize(490,350);
        WritingStyle style;
        style.colors=themeFor(false);
        QVERIFY(look.openDocument(first,style));
        QTRY_VERIFY(look.isActiveWindow());
        auto *title=look.findChild<QLabel *>("filename");
        auto *preview=look.findChild<MarkdownPreview *>();
        QVERIFY(title && preview);
        QCOMPARE(title->accessibleName(),longName);
        QVERIFY(title->text().endsWith(".md"));
        QVERIFY(title->text().size()<longName.size());
        auto *scroll=preview->verticalScrollBar();
        QTRY_VERIFY(scroll->maximum()>0);
        QTest::keyClick(&look,Qt::Key_End);
        QCOMPARE(scroll->value(),scroll->maximum());
        QTest::keyClick(&look,Qt::Key_Home);
        QCOMPARE(scroll->value(),0);
        const auto picture=folder.filePath("photo.png");
        QImage image(16,16,QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(picture));
        QTest::keyClick(&look,Qt::Key_Right);
        QCOMPARE(look.path(),picture);
        QTRY_VERIFY(!preview->loadingFile());
        QCOMPARE(preview->fileContent().page.pixelColor(0,0),QColor(Qt::red));
        image.fill(Qt::blue);
        QVERIFY(image.save(picture));
        QVERIFY(look.openDocument(picture,style));
        QTRY_VERIFY(!preview->loadingFile());
        QCOMPARE(preview->fileContent().page.pixelColor(0,0),QColor(Qt::blue));
        QSignalSpy requested(&look,&QuickLook::editRequested);
        QTest::keyClick(&look,Qt::Key_Enter);
        QTRY_COMPARE(requested.count(),1);
        QCOMPARE(requested.at(0).first().toString(),picture);
    }

    void openDocuments()
    {
        const auto first=root.filePath("首篇 # 1.md");
        const auto second=root.filePath("another & 2.md");
        TextFile one{"# One"},two{"# Two"};
        QString error;
        QVERIFY(writeFile(first,one,error));
        QVERIFY(writeFile(second,two,error));

        FileOpenEvents events;
        QFileOpenEvent remote(QUrl("https://example.invalid/file.md"));
        QApplication::sendEvent(qApp,&remote);
        QFileOpenEvent missing(root.filePath("missing.md"));
        QApplication::sendEvent(qApp,&missing);
        QVERIFY(!events.hasPendingFiles());

        QFileOpenEvent startup(first);
        QApplication::sendEvent(qApp,&startup);
        QApplication::processEvents();
        QVERIFY(events.hasPendingFiles());
        MainWindow window;
        auto *tabs=window.findChild<QTabBar *>("notebooks");
        auto *editor=window.findChild<MarkdownEditor *>();
        auto *preview=window.findChild<MarkdownPreview *>();
        QVERIFY(tabs && editor && preview);
        events.attach(window);
        QTRY_VERIFY(window.isVisible() && editor->source()==one.text);
        QCOMPARE(tabs->count(),1);
        editor->insertPlainText("draft ");
        const auto draft=editor->source();

        QDialog modal(&window);
        modal.setModal(true);
        modal.show();
        QTRY_COMPARE(QApplication::activeModalWidget(),&modal);
        QSettings().setValue("readExternal",true);
        QFileOpenEvent open(QUrl::fromLocalFile(second));
        QApplication::sendEvent(qApp,&open);
        QApplication::processEvents();
        QVERIFY(events.hasPendingFiles());
        QCOMPARE(editor->source(),draft);
        modal.reject();
        QTRY_COMPARE(tabs->count(),2);
        QTRY_VERIFY(preview->isVisible());
        QCOMPARE(editor->source(),two.text);

        QSettings().setValue("readExternal",false);
        window.hide();
        QFileOpenEvent reopen(first);
        QApplication::sendEvent(qApp,&reopen);
        QTRY_VERIFY(window.isVisible() && editor->isVisible());
        QCOMPARE(tabs->count(),2);
        QCOMPARE(editor->source(),draft);
        QVERIFY(editor->document()->isModified());
        QFileOpenEvent folder(root.path());
        QApplication::sendEvent(qApp,&folder);
        QTRY_COMPARE(QSettings().value("recentFolders").toStringList().value(0),root.path());
        QCOMPARE(tabs->count(),2);
    }

    void restoreOnlyWithoutExternalFiles()
    {
        const auto previous=root.filePath("previous.md"), external=root.filePath("external.md");
        TextFile old{"# Previous"},requested{"# Requested"};
        QString error;
        QVERIFY(writeFile(previous,old,error));
        QVERIFY(writeFile(external,requested,error));
        QSettings().setValue("restoreSession",true);
        QSettings().setValue("session/paths",QStringList{previous});
        for (const bool explicitOpen : {false,true}) {
            FileOpenEvents events;
            MainWindow window;
            events.attach(window,true);
            if (explicitOpen) {
                QFileOpenEvent open(external);
                QApplication::sendEvent(qApp,&open);
            }
            auto *editor=window.findChild<MarkdownEditor *>();
            auto *tabs=window.findChild<QTabBar *>("notebooks");
            QVERIFY(editor && tabs);
            QTRY_COMPARE(editor->source(),explicitOpen ? requested.text : old.text);
            QCOMPARE(tabs->count(),1);
        }
    }

    void defaultShortcuts()
    {
        MainWindow window;
        auto keys=[&](const QString &key) {
            return window.findChild<QAction *>("action."+key)->shortcut().toString(QKeySequence::PortableText);
        };
        QCOMPARE(keys("save"),"Ctrl+S");
        QCOMPARE(keys("links"),"Ctrl+Shift+3");
        QCOMPARE(keys("jumpHeading"),"Ctrl+G");
#ifdef Q_OS_MACOS
        QCOMPARE(keys("replace"),"Ctrl+Alt+F");
        QCOMPARE(keys("nextTab"),"Meta+Tab");
        QCOMPARE(keys("back"),"Ctrl+[");
        QVERIFY(guides().last().body.contains("Option + Command + F"));
        QVERIFY(!guides().last().body.contains("Ctrl + "));
#else
        QCOMPARE(keys("replace"),"Ctrl+H");
        QCOMPARE(keys("nextTab"),"Ctrl+Tab");
        QCOMPARE(keys("back"),"Alt+Left");
#endif
        QSettings().setValue("keys/replace","F12");
        MainWindow customized;
        QCOMPARE(customized.findChild<QAction *>("action.replace")->shortcut(),QKeySequence(Qt::Key_F12));
        QVERIFY(icon(Glyph::Logo,Qt::white).pixmap(32).toImage().pixelColor(16,16).alpha()>0);
    }

#ifdef Q_OS_MACOS
    void nativeMenus()
    {
        if (QGuiApplication::platformName()!="cocoa") QSKIP("Requires Cocoa");
        MainWindow window;
        window.show();
        auto *bar=window.menuBar();
        QVERIFY(bar->isNativeMenuBar());
        QList<QAction *> actions;
        for (auto *top : bar->actions())
            if (auto *menu=top->menu()) actions.append(menu->actions());
        auto *preferences=window.findChild<QAction *>("action.preferences");
        QVERIFY(actions.contains(preferences));
        QVERIFY(actions.contains(window.findChild<QAction *>("action.links")));
        QVERIFY(actions.contains(window.findChild<QAction *>("action.jumpHeading")));
        QCOMPARE(preferences->menuRole(),QAction::PreferencesRole);
        int quits=0;
        for (const auto *action : actions)
            if (action->menuRole()==QAction::QuitRole) ++quits;
        QCOMPARE(quits,1);
        const auto path=root.filePath("Menu test.md");
        TextFile file{"# Cocoa"};
        QString error;
        QVERIFY(writeFile(path,file,error));
        QVERIFY(window.openPath(path));
        QCOMPARE(window.windowFilePath(),path);
        QVERIFY(!window.isWindowModified());
        auto *editor=window.findChild<MarkdownEditor *>();
        QVERIFY(editor);
        editor->insertPlainText("draft ");
        QTRY_VERIFY(window.isWindowModified());
        auto *save=window.findChild<QAction *>("action.save");
        QVERIFY(actions.contains(save));
        save->trigger();
        QTRY_VERIFY(!window.isWindowModified());
        QVERIFY(readFile(path,file,error));
        QCOMPARE(file.text,editor->source());
    }
#endif

    void sessionCredentials()
    {
        qApp->setProperty("inkkDemo",true);
        const auto restore=qScopeGuard([]{ qApp->setProperty("inkkDemo",false); });
        QVERIFY(!vault::persistent());
        const QString token="temporary-密钥";
        QVERIFY(vault::write("chat","account",token,false));
        QCOMPARE(vault::read("chat","account",false),token);
        QVERIFY(!vault::write("chat","account",{},false,{"account",true}));
        QCOMPARE(vault::read("chat","account",false),token);
        QVERIFY(vault::read("uploads","account",true).isEmpty());
        QVERIFY(vault::read("chat","other",true).isEmpty());
        qputenv("INKK_PROFILE",root.filePath("other").toUtf8());
        const auto profile=qScopeGuard([this]{ qputenv("INKK_PROFILE",root.path().toUtf8()); });
        QVERIFY(vault::read("chat","account",true).isEmpty());
        qputenv("INKK_PROFILE",root.path().toUtf8());
        QVERIFY(vault::write("chat","account",{},false));
        QVERIFY(vault::read("chat","account",true).isEmpty());
        QVERIFY(QSettings().allKeys().isEmpty());
    }

    void systemCredentials()
    {
        // Never unlock or modify a developer's keychain in a normal test run.
        if (!qEnvironmentVariableIsSet("INKK_TEST_VAULT")) QSKIP("Requires an isolated, unlocked test keyring");
        QVERIFY(vault::persistent());
        const QString account="inkk-test";
        const auto cleanup=qScopeGuard([&]{
            for (const auto &id : {account,QString("other")})
                vault::write("chat",id,{},false,{id,true});
        });
        QVERIFY(vault::write("chat",account,"first",true));
        QCOMPARE(vault::read("chat",account,true),"first");
        QVERIFY(vault::read("chat",account,false).isEmpty());
        QVERIFY(vault::read("uploads",account,true).isEmpty());
        QVERIFY(vault::write("chat",account,"新密钥",true,{account,true}));
        QCOMPARE(vault::read("chat",account,true),"新密钥");
        QVERIFY(vault::write("chat","other","moved",true,{account,true}));
        QVERIFY(vault::read("chat",account,true).isEmpty());
        QCOMPARE(vault::read("chat","other",true),"moved");
        QVERIFY(vault::write("chat","other","session",false,{"other",true}));
        QCOMPARE(vault::read("chat","other",false),"session");
        QVERIFY(vault::write("chat","other",{},false));
        QVERIFY(vault::read("chat","other",true).isEmpty());
        QVERIFY(QSettings().allKeys().isEmpty());
    }
};

QTEST_MAIN(DesktopTest)
#include "desktop_test.moc"
