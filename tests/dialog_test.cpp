#include "ui/appearance.h"
#include "ui/dialog.h"
#include "app/mainwindow.h"
#include "editor/markdowneditor.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QFileDialog>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QScopeGuard>
#include <QScreen>
#include <QScrollBar>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

using namespace inkk;

class DialogTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir sandbox;
    std::unique_ptr<MainWindow> window;
    MarkdownEditor *editor=nullptr;
    QTabBar *tabs=nullptr;
    int waiting=0;

    bool eventFilter(QObject *obj,QEvent *event) override
    {
        if (event->type()==QEvent::Show && obj->objectName()=="messageDialog") {
            auto *box=qobject_cast<Dialog *>(obj);
            if (box) {
                const auto *detail=box->findChild<QTextEdit *>();
                const auto text=box->windowTitle()+" "+(detail ? detail->toPlainText() : QString{});
                // A write failure can open a second dialog after the save
                // checklist closes. Report it instead of blocking the suite.
                QTimer::singleShot(3000,box,[box,text]{
                    if (box->isVisible()) {
                        box->reject();
                        QFAIL(qPrintable(text));
                    }
                });
            }
        }
        return QObject::eventFilter(obj,event);
    }

    static QPushButton *button(QWidget *box,const QString &name)
    {
        return box->findChild<QPushButton *>("dialog"+name);
    }

    void run(const QString &key)
    {
        auto *a=window->findChild<QAction *>("action."+key);
        QVERIFY2(a && a->isEnabled(),qPrintable(key));
        a->trigger();
    }

    // Drive actual modal event loops, including a second prompt opened by
    // saving from the first one. Ensure assertion failures cannot hang exec().
    template<typename Inspect>
    void next(const QString &name,Inspect inspect,bool shaded=true)
    {
        ++waiting;
        QTimer::singleShot(35,window.get(),[this,name,inspect,shaded] {
            --waiting;
            auto *modal=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            const auto leave=qScopeGuard([&]{ if (modal && modal->isVisible()) modal->reject(); });
            auto *box=qobject_cast<Dialog *>(modal);
            QVERIFY(box);
            QTRY_VERIFY_WITH_TIMEOUT(box->isActiveWindow(),1000);
            QCOMPARE(box->objectName(),name);
            QVERIFY(box->windowFlags().testFlag(Qt::FramelessWindowHint));
            QVERIFY(box->windowFlags().testFlag(Qt::NoDropShadowWindowHint));
            QVERIFY(box->testAttribute(Qt::WA_TranslucentBackground));
            QCOMPARE(bool(box->parentWidget()->findChild<QWidget *>("dialogShade",Qt::FindDirectChildrenOnly)),shaded);
            inspect(box);
        });
    }

    static QByteArray contents(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }

    void put(const QString &path,const QByteArray &data)
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly|QIODevice::Truncate));
        QCOMPARE(f.write(data),data.size());
    }

    void modified(const QString &path)
    {
        put(path,"disk");
        QVERIFY(window->openPath(path));
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText(" changed");
        QVERIFY(editor->document()->isModified());
    }

private slots:
    void initTestCase()
    {
        QVERIFY(sandbox.isValid());
        qApp->setOrganizationName("InkkTests");
        qApp->setApplicationName("DialogTest");
        qApp->installEventFilter(this);
        installInterfaceStyle();
        qApp->setFont(interfaceFont());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,sandbox.path());
    }

    void init()
    {
        waiting=0;
        QSettings().clear();
        window=std::make_unique<MainWindow>();
        window->resize(1090,700);
        window->show();
        window->activateWindow();
        editor=window->findChild<MarkdownEditor *>("editor");
        tabs=window->findChild<QTabBar *>("notebooks");
        QVERIFY(editor && tabs);
        QTRY_VERIFY(window->isActiveWindow());
    }

    void cleanup()
    {
        const bool shade=window->findChild<QWidget *>("dialogShade");
        window.reset();
        QCOMPARE(waiting,0);
        QVERIFY(!shade);
        QVERIFY(!QApplication::activeModalWidget());
    }

    void dismissKeepsSelectionAndUndo()
    {
        editor->insertPlainText("one two three");
        editor->selectAll();
        auto *doc=editor->document();
        for (int how=0;how<4;++how) {
            next("saveChanges",[&](Dialog *box) {
                auto *save=button(box,"Primary");
                auto *cancel=button(box,"Cancel");
                auto *discard=button(box,"Discard");
                auto *close=box->findChild<QToolButton *>("dialogClose");
                auto *detail=box->findChild<QTextEdit *>("dialogText");
                QVERIFY(save && cancel && discard && close && detail);
                QVERIFY(save->hasFocus() && save->isDefault() && !discard->isDefault());
                QVERIFY(detail->toPlainText().contains("未命名.md"));
                QCOMPARE(detail->verticalScrollBar()->maximum(),0);
                QVERIFY(discard->geometry().right()<cancel->geometry().left());
                QVERIFY(cancel->geometry().right()<save->geometry().left());
                QVERIFY(box->height()<=213);
                auto image=box->grab().toImage();
                for (auto p:{image.rect().topLeft(),image.rect().bottomLeft(),
                            image.rect().topRight(),image.rect().bottomRight()})
                    QCOMPARE(image.pixelColor(p).alpha(),0);
                if (how==0) QTest::keyClick(save,Qt::Key_Escape);
                if (how==1) close->click();
                if (how==2) cancel->click();
                if (how==3) box->close();
                QVERIFY(!box->isVisible());
                QCOMPARE(box->result(),QDialog::Rejected);
            });
            if (how%2) QVERIFY(!window->close());
            else run("close");
            QCOMPARE(tabs->count(),1);
            QCOMPARE(editor->document(),doc);
            QCOMPARE(editor->textCursor().selectedText(),"one two three");
            QVERIFY(doc->isModified() && doc->isUndoAvailable());
            QVERIFY(!window->findChild<QWidget *>("dialogShade"));
            if (how==1) run("theme");
        }
        editor->undo();
        QVERIFY(editor->source().isEmpty());
    }

    void saveAndExplicitDiscard()
    {
        const auto path=sandbox.filePath("计划 & 手记.md");
        modified(path);
        next("saveChanges",[](Dialog *box) {
            auto *detail=box->findChild<QTextEdit *>("dialogText");
            QVERIFY(detail && detail->toPlainText().contains("计划 & 手记.md"));
            QTest::keyClick(box->focusWidget(),Qt::Key_Return);
        });
        run("close");
        QCOMPARE(contents(path),"disk changed");
        QVERIFY(editor->source().isEmpty());
        modified(path);
        next("saveChanges",[](Dialog *box){ button(box,"Discard")->click(); });
        run("close");
        QCOMPARE(contents(path),"disk");
        QVERIFY(editor->source().isEmpty());
    }

    void cancelFilenamePicker()
    {
        editor->insertPlainText("# 未命名的信");
        bool picker=false;
        next("saveChanges",[&](Dialog *box){
            QTimer::singleShot(40,window.get(),[&] {
                auto *dialog=qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                picker=dialog && dialog->acceptMode()==QFileDialog::AcceptSave;
                if (auto *modal=QApplication::activeModalWidget()) modal->close();
            });
            button(box,"Primary")->click();
        });
        run("close");
        QVERIFY(picker);
        QCOMPARE(editor->source(),"# 未命名的信");
        QVERIFY(editor->document()->isModified());
    }

    void conflictDefaultsToCancel()
    {
        const auto file=sandbox.filePath("conflict.md");
        modified(file);
        put(file,"changed outside");
        next("confirmDialog",[](Dialog *box) {
            auto *cancel=button(box,"Cancel");
            QVERIFY(cancel->isDefault() && cancel->hasFocus());
            QVERIFY(!button(box,"Danger")->isDefault());
            QTest::keyClick(cancel,Qt::Key_Return);
        });
        run("save");
        QCOMPARE(contents(file),"changed outside");
        QVERIFY(editor->document()->isModified());
        next("confirmDialog",[](Dialog *box){button(box,"Danger")->click();});
        run("save");
        QCOMPARE(contents(file),"disk changed");
        QVERIFY(!editor->document()->isModified());
    }

    void saveConflictAsAnotherFile()
    {
        const auto original=sandbox.filePath("original.md");
        const auto copy=sandbox.filePath("saved-copy.md");
        const auto existing=sandbox.filePath("original (2).md");
        modified(original);
        put(original,"external");
        put(existing,"earlier copy");
        bool offered=false;
        QString suggested;
        next("confirmDialog",[&](Dialog *box) {
            auto *alternate=button(box,"Extra");
            QVERIFY(alternate && button(box,"Cancel")->isDefault());
            QTimer::singleShot(40,window.get(),[&] {
                auto *picker=qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                if (!picker) {
                    if (auto *w=QApplication::activeModalWidget()) w->close();
                    return;
                }
                // Once visible, Qt's picker can keep the focused filename
                // instead of applying selectFile(). Enter a new basename and
                // verify the path before accepting to avoid overwrite prompts.
                auto *name=picker->findChild<QLineEdit *>("fileNameEdit");
                if (!name || picker->acceptMode()!=QFileDialog::AcceptSave) {
                    picker->reject();
                    return;
                }
                suggested=picker->selectedFiles().value(0);
                name->setText(QFileInfo(copy).fileName());
                if (fileIdentity(picker->selectedFiles().value(0))!=fileIdentity(copy)
                    || QFileInfo::exists(copy)) {
                    picker->reject();
                    return;
                }
                offered=true;
                static_cast<QDialog *>(picker)->accept();
                if (picker->isVisible()) picker->reject();
            });
            alternate->click();
        });
        run("save");
        QVERIFY(offered);
        QCOMPARE(fileIdentity(suggested),fileIdentity(sandbox.filePath("original (3).md")));
        QCOMPARE(contents(original),"external");
        QCOMPARE(contents(existing),"earlier copy");
        QCOMPARE(contents(copy),"disk changed");
        QVERIFY(!editor->document()->isModified());
        QVERIFY(window->windowTitle().contains("saved-copy.md"));
    }

    void saveAsTextAndMarkdown()
    {
        const auto original=sandbox.filePath("original.txt");
        put(original,"# heading");
        QVERIFY(window->openPath(original));
        QVERIFY(editor->headings().isEmpty());
        auto saveTo=[&](const QString &name,const QString &expectedFilter) {
            bool correct=false;
            QTimer::singleShot(45,window.get(),[&]{
                auto *picker=qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                if (!picker) {
                    if (auto *w=QApplication::activeModalWidget()) w->close();
                    return;
                }
                auto *field=picker->findChild<QLineEdit *>("fileNameEdit");
                if (!field || !picker->selectedNameFilter().endsWith(expectedFilter)) {
                    picker->reject();
                    return;
                }
                correct=true;
                field->setText(name);
                static_cast<QDialog *>(picker)->accept();
                if (picker->isVisible()) picker->reject();
            });
            run("saveAs");
            QVERIFY(correct);
            QCOMPARE(contents(sandbox.filePath(name)),QByteArray("# heading"));
            QVERIFY(!editor->document()->isModified());
        };
        saveTo("LICENSE","(*)");
        QVERIFY(!QFileInfo::exists(sandbox.filePath("LICENSE.md")));
        QCOMPARE(editor->fileLanguage(),"plaintext");
        saveTo("heading.md","(*)");
        QVERIFY(editor->isVisual() && editor->fileLanguage().isEmpty());
        QCOMPARE(editor->headings().size(),1);
        saveTo("settings.toml","(*.md)");
        QCOMPARE(editor->fileLanguage(),"toml");
        QVERIFY(!editor->isVisual() && editor->headings().isEmpty());
        QCOMPARE(contents(original),QByteArray("# heading"));
    }

    void replacingAnExistingFileRequiresExplicitConsent_data()
    {
        QTest::addColumn<bool>("large");
        QTest::newRow("small")<<false;
        QTest::newRow("large")<<true;
    }

    void replacingAnExistingFileRequiresExplicitConsent()
    {
        QFETCH(bool,large);
        const auto previous=large ? QByteArray(8*1024*1024,'x') : QByteArray("earlier file");
        const auto original=sandbox.filePath("source.md");
        modified(original);
        for (int step=0;step<4;++step) {
            const bool exporting=step==0, replace=step==3;
            const QString name=exporting ? "existing.pdf" : "existing.md";
            const auto target=sandbox.filePath(name);
            put(target,previous);
            bool picked=false,confirmed=false;
            auto pick=[&] {
                auto *picker=qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                if (!picker) {
                    if (auto *w=QApplication::activeModalWidget()) w->close();
                    return;
                }
                auto *line=picker->findChild<QLineEdit *>("fileNameEdit");
                if (!line || !picker->testOption(QFileDialog::DontConfirmOverwrite)) {
                    picker->reject();
                    return;
                }
                line->setText(step==2 ? "existing" : name);
                if (QFileInfo(picker->selectedFiles().value(0)).absolutePath()!=sandbox.path()) {
                    picker->reject();
                    return;
                }
                picked=true;
                next("confirmDialog",[&](Dialog *warning) {
                    auto *text=warning->findChild<QTextEdit *>("dialogText");
                    QVERIFY(text && text->toPlainText().contains(name));
                    QVERIFY(button(warning,"Cancel")->isDefault());
                    QCOMPARE(contents(target),previous);
                    confirmed=true;
                    if (replace) button(warning,"Danger")->click();
                    else QTest::keyClick(warning,Qt::Key_Return);
                });
                static_cast<QDialog *>(picker)->accept();
                if (picker->isVisible()) picker->reject();
            };
            if (exporting) {
                next("publish",[&](Dialog *box) {
                    QTimer::singleShot(50,window.get(),pick);
                    button(box,"Primary")->click();
                });
                run("export");
            } else {
                QTimer::singleShot(50,window.get(),pick);
                run("saveAs");
            }
            QVERIFY(picked && confirmed);
            QCOMPARE(contents(target),replace ? QByteArray("disk changed") : previous);
            QCOMPARE(contents(original),"disk");
            QCOMPARE(editor->document()->isModified(),!replace);
        }
    }

    void oneChecklistSavesOnlyCheckedNotes()
    {
        const auto a=sandbox.filePath("first.md");
        const auto b=sandbox.filePath("second.md");
        const auto c=sandbox.filePath("third.md");
        modified(a);
        modified(b);
        modified(c);
        auto *front=editor->document();
        next("saveChanges",[](Dialog *box) {
            auto *list=box->findChild<QListWidget *>("changedNotes");
            QVERIFY(list);
            QCOMPARE(list->count(),3);
            for (int i=0;i<3;++i) {
                QCOMPARE(list->item(i)->checkState(),Qt::Checked);
                list->item(i)->setCheckState(Qt::Unchecked);
            }
            QVERIFY(!button(box,"Primary")->isEnabled());
            button(box,"Cancel")->click();
        });
        QVERIFY(!window->close());
        QCOMPARE(editor->document(),front);
        QCOMPARE(tabs->count(),3);
        for (const auto &path : {a,b,c}) QCOMPARE(contents(path),"disk");

        next("saveChanges",[](Dialog *box) {
            auto *list=box->findChild<QListWidget *>("changedNotes");
            QVERIFY(list);
            auto *item=list->item(1);
            QTest::mouseClick(list->viewport(),Qt::LeftButton,{},list->visualItemRect(item).center());
            QCOMPARE(item->checkState(),Qt::Unchecked);
            QCOMPARE(button(box,"Primary")->text(),"保存所选");
            button(box,"Primary")->click();
        });
        QVERIFY(window->close());
        QCOMPARE(contents(a),"disk changed");
        QCOMPARE(contents(b),"disk");
        QCOMPARE(contents(c),"disk changed");
    }

    void cancelConflictKeepsAllTabsAndFrontNote()
    {
        const auto a=sandbox.filePath("will-save.md");
        const auto b=sandbox.filePath("not-overwritten.md");
        const auto c=sandbox.filePath("keep-open.md");
        modified(a);
        modified(b);
        put(c,"front");
        QVERIFY(window->openPath(c));
        editor->selectAll();
        auto *front=editor->document();
        put(b,"external");
        next("saveChanges",[&](Dialog *box) {
            next("confirmDialog",[](Dialog *warning){button(warning,"Cancel")->click();});
            button(box,"Primary")->click();
        });
        QVERIFY(!window->close());
        QCOMPARE(contents(a),"disk changed");
        QCOMPARE(contents(b),"external");
        QCOMPARE(tabs->count(),3);
        QCOMPARE(editor->document(),front);
        QCOMPARE(editor->textCursor().selectedText(),"front");
        QVERIFY(window->openPath(b));
        QCOMPARE(editor->source(),"disk changed");
        QVERIFY(editor->document()->isModified());
    }

#ifdef Q_OS_WIN
    void failedBatchSaveDoesNotCloseAnyFile()
    {
        const auto a=sandbox.filePath("before-lock.md");
        const auto b=sandbox.filePath("held-by-reader.md");
        const auto c=sandbox.filePath("still-open.md");
        modified(a);
        modified(b);
        put(c,"unmodified");
        QVERIFY(window->openPath(c));
        auto *front=editor->document();
        const auto native=QDir::toNativeSeparators(b);
        const auto lock=CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()),GENERIC_READ,
                                    FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
        QVERIFY(lock!=INVALID_HANDLE_VALUE);
        const auto release=qScopeGuard([lock]{CloseHandle(lock);});
        next("saveChanges",[&](Dialog *box){
            next("messageDialog",[](Dialog *message){
                auto *detail=message->findChild<QTextEdit *>("dialogText");
                QVERIFY(detail && detail->toPlainText().contains("held-by-reader.md"));
                button(message,"Primary")->click();
            });
            button(box,"Primary")->click();
        });
        run("closeAll");
        QCOMPARE(tabs->count(),3);
        QCOMPARE(editor->document(),front);
        QCOMPARE(contents(a),"disk changed");
        QCOMPARE(contents(b),"disk");
        QVERIFY(window->openPath(b));
        QCOMPARE(editor->source(),"disk changed");
        QVERIFY(editor->document()->isModified());
    }
#endif

    void closingOtherTabsIsOneDecision()
    {
        editor->insertPlainText("first");
        run("new");
        editor->insertPlainText("second");
        run("new");
        editor->insertPlainText("third");
        auto *front=editor->document();
        for (const bool discard : {false,true}) {
            QTimer::singleShot(0,window.get(),[&]{
                auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget());
                QVERIFY(menu);
                for (auto *action:menu->actions()) {
                    if (action->text()!="关闭其他标签页") continue;
                    next("saveChanges",[discard](Dialog *box){
                        auto *list=box->findChild<QListWidget *>("changedNotes");
                        QVERIFY(list);
                        QCOMPARE(list->count(),2);
                        button(box,discard ? "Discard" : "Cancel")->click();
                    });
                    menu->setActiveAction(action);
                    QTest::keyClick(menu,Qt::Key_Return);
                    return;
                }
                menu->close();
                QFAIL("Missing Close Other Tabs action");
            });
            emit tabs->customContextMenuRequested(tabs->tabRect(2).center());
            QCOMPARE(tabs->count(),discard ? 1 : 3);
            QCOMPARE(editor->document(),front);
            QCOMPARE(editor->source(),"third");
        }
    }

    void repairInvalidNameWithoutReopening()
    {
        const auto original=sandbox.filePath("writer.notes.md");
        const auto taken=sandbox.filePath("exists.md");
        put(original,"original");
        put(taken,"existing");
        QVERIFY(window->openPath(original));
        next("nameDialog",[](Dialog *box) {
            auto *field=box->findChild<QLineEdit *>("entryName");
            auto *error=box->findChild<QLabel *>("dialogError");
            QVERIFY(field && error);
            QCOMPARE(field->selectedText(),"writer.notes");
            QStringList invalid{"../outside",".","..","exists"};
#ifdef Q_OS_WIN
            invalid << "NUL" << "reserved?";
#endif
            for (const auto &name : invalid) {
                field->setText(name);
                QTest::keyClick(field,Qt::Key_Return);
                QCOMPARE(QApplication::activeModalWidget(),box);
                QVERIFY(error->isVisible());
                QCOMPARE(field->text(),name);
                QVERIFY(field->hasFocus());
            }
            field->setText("after");
            QVERIFY(!error->isVisible());
            QVERIFY(box->accessibleDescription().isEmpty());
            QTest::keyClick(field,Qt::Key_Return);
        });
        run("rename");
        QVERIFY(!QFileInfo::exists(original));
        QCOMPARE(contents(taken),"existing");
        QCOMPARE(contents(sandbox.filePath("after.md")),"original");
#ifndef Q_OS_WIN
        // DOS device names and punctuation can be legal Unix filenames.
        next("nameDialog",[](Dialog *box) {
            auto *field=box->findChild<QLineEdit *>("entryName");
            QVERIFY(field);
            field->setText("NUL");
            QTest::keyClick(field,Qt::Key_Return);
        });
        run("rename");
        QCOMPARE(contents(sandbox.filePath("NUL.md")),"original");
#endif
    }

    void linkPopoverPreservesSelectionOnCancel()
    {
        editor->insertPlainText("Inkk");
        editor->selectAll();
        for (bool accept:{false,true}) {
            bool popup=false;
            QTimer::singleShot(35,window.get(),[&] {
                auto *box=window->findChild<Dialog *>("linkPopup");
                if (!box) {
                    if (auto *other=QApplication::activePopupWidget()) other->close();
                    return;
                }
                const auto leave=qScopeGuard([&]{if (box->isVisible()) box->reject();});
                popup=box->windowType()==Qt::Popup;
                QVERIFY(!window->findChild<QWidget *>("dialogShade"));
                auto *url=box->findChild<QLineEdit *>("linkUrl");
                QVERIFY(url);
                url->setText("notes/inbox.md");
                button(box,accept ? "Primary" : "Cancel")->click();
            });
            run("link");
            QVERIFY(popup);
            if (accept) QCOMPARE(editor->source(),"[Inkk](notes/inbox.md)");
            else {
                QCOMPARE(editor->source(),"Inkk");
                QCOMPARE(editor->textCursor().selectedText(),"Inkk");
            }
        }
    }

    void nestedDialogRestoresParent()
    {
        next("preferences",[&](Dialog *settings) {
            next("confirmDialog",[&](Dialog *confirmation) {
                QCOMPARE(confirmation->parentWidget(),settings);
                QVERIFY(settings->findChild<QWidget *>("dialogShade",Qt::FindDirectChildrenOnly));
                QTest::keyClick(confirmation,Qt::Key_Escape);
            });
            QVERIFY(!Dialog::confirm(window.get(),"移除设置？","测试内容","移除"));
            QCOMPARE(QApplication::activeModalWidget(),settings);
            QVERIFY(!settings->findChild<QWidget *>("dialogShade"));
            QVERIFY(window->findChild<QWidget *>("dialogShade",Qt::FindDirectChildrenOnly));
            settings->reject();
        });
        run("preferences");
        QVERIFY(!window->findChild<QWidget *>("dialogShade"));
    }

    void rewriteKeepsSelectionWhenSettingsAreCanceled()
    {
        editor->insertPlainText("留给明天的信");
        editor->selectAll();
        next("inlineRewrite",[&](Dialog *box) {
            auto *input=box->findChild<QLineEdit *>("rewritePrompt");
            auto *go=box->findChild<QPushButton *>("rewriteSend");
            QVERIFY(input && go);
            input->setText("精简第二句");
            next("dialog",[&](Dialog *settings){
                QCOMPARE(settings->parentWidget(),box);
                QVERIFY(settings->findChild<QLineEdit *>("chatModel"));
                QTest::keyClick(settings,Qt::Key_Escape);
            });
            go->click();
            QCOMPARE(QApplication::activeModalWidget(),box);
            QVERIFY(!box->findChild<QWidget *>("dialogShade"));
            QCOMPARE(input->text(),"精简第二句");
            QTest::keyClick(input,Qt::Key_Escape);
        },false);
        run("rewrite");
        QCOMPARE(editor->textCursor().selectedText(),"留给明天的信");
        QCOMPARE(editor->source(),"留给明天的信");
    }

    void errorsStayInTheFormAndClearWhenEdited()
    {
        for (const auto *key : {"assistantConfig","imageHost"}) {
            next("dialog",[](Dialog *box) {
                auto *edit=box->body()->findChild<QLineEdit *>();
                auto *error=box->findChild<QLabel *>("dialogError");
                QVERIFY(edit && error);
                edit->setText("wrong address");
                button(box,"Primary")->click();
                QCOMPARE(QApplication::activeModalWidget(),box);
                QVERIFY(error->isVisible() && !error->text().isEmpty());
                QCOMPARE(box->accessibleDescription(),error->text());
                QCOMPARE(edit->text(),"wrong address");
                edit->setText("https://example.org");
                QVERIFY(!error->isVisible());
                QVERIFY(box->accessibleDescription().isEmpty());
                button(box,"Cancel")->click();
            });
            run(key);
        }
        next("preferences",[](Dialog *box) {
            auto *recorder=box->findChild<QKeySequenceEdit *>("key.new");
            auto *error=box->findChild<QLabel *>("dialogError");
            QVERIFY(recorder && error);
            const auto original=recorder->keySequence();
            recorder->setKeySequence(QKeySequence::Save);
            button(box,"Primary")->click();
            QVERIFY(error->isVisible() && !error->text().isEmpty());
            QCOMPARE(QApplication::activeModalWidget(),box);
            recorder->setKeySequence(original);
            QVERIFY(!error->isVisible());
            button(box,"Cancel")->click();
        });
        run("preferences");
        QVERIFY(!QSettings().contains("uploads/endpoint"));
        QVERIFY(!QSettings().contains("chat/server"));
    }

    void formButtonsRemainReachable()
    {
        QSettings().setValue("uiSize",18);
        run("theme");
        auto check=[](Dialog *box) {
            const auto screen=box->screen()->availableGeometry();
            QVERIFY2(screen.contains(box->frameGeometry()),qPrintable(box->windowTitle()));
            auto *primary=button(box,"Primary"), *cancel=button(box,"Cancel");
            QVERIFY(primary && cancel && primary->isVisible() && cancel->isVisible());
            const auto panel=box->rect().adjusted(Dialog::Shadow,Dialog::Shadow,
                                                   -Dialog::Shadow,-Dialog::Shadow);
            QVERIFY(panel.contains(primary->geometry()));
            QVERIFY(panel.contains(cancel->geometry()));
            QVERIFY(!cancel->geometry().intersects(primary->geometry()));
            QVERIFY(!box->body()->visibleRegion().isEmpty());
        };
        for (const auto *key : {"assistantConfig","imageHost","preferences","export"}) {
            const QString action=key;
            next(action=="preferences" ? "preferences" : action=="export" ? "publish" : "dialog",
                 [&](Dialog *box) {
                check(box);
                if (auto *format=box->findChild<QComboBox *>("exportFormat")) {
                    for (int i=1;i<format->count();++i) {
                        format->setCurrentIndex(i);
                        QApplication::processEvents();
                        check(box);
                    }
                }
                button(box,"Cancel")->click();
            });
            run(action);
        }
    }

    void messagesArePlainTextAndBounded()
    {
        const QString message="<b>literal</b> & "+QString(2500,'a')+".md";
        next("messageDialog",[&](Dialog *box) {
            auto *detail=box->findChild<QTextEdit *>("dialogText");
            QVERIFY(detail && detail->isReadOnly());
            QCOMPARE(detail->toPlainText(),message);
            QVERIFY(detail->verticalScrollBar()->maximum()>0);
            QVERIFY(box->height()<=box->screen()->availableGeometry().height());
            QVERIFY(box->width()<=box->screen()->availableGeometry().width());
            QVERIFY(button(box,"Primary")->isDefault());
            QTest::keyClick(box,Qt::Key_Escape);
        });
        Dialog::message(window.get(),"无法打开",message);
    }
};

int main(int argc, char **argv)
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);
    DialogTest test;
    return QTest::qExec(&test,argc,argv);
}

#include "dialog_test.moc"
