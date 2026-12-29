#include "app/mainwindow.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "ui/appearance.h"
#include "ui/dialog.h"
#include "workspace/graph.h"
#include "workspace/notelinks.h"
#include "testdesktop.h"

#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QInputMethodEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QTreeWidget>

using namespace inkk;

class NoteLinksTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir sandbox;
    std::unique_ptr<MainWindow> w;
    MarkdownEditor *editor=nullptr;
    QListWidget *suggestions=nullptr,*references=nullptr;
    QString root;
    const QString startText=QStringLiteral("# 操作系统\n\n## 内存管理\n\n固定大小划分，按需分配内存。\n\n"
        "回顾 [[进程#状态转换|进程状态]]，对照 [缺页处理](虚拟内存.md)。\n\n"
        "## 复习计划\n\n- 查看进程的就绪和阻塞状态\n- 梳理页面置换的过程\n\n");
    const QString processText=QStringLiteral("# 进程与线程\n\n## 状态转换\n\n进程在就绪、运行与阻塞之间切换。\n\n"
        "## 线程调度\n\n参考 [[操作系统#内存管理|本章笔记]]。\n\n");
    void write(const QString &name,const QString &text)
    {
        QFile file(root+"/"+name);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(text.toUtf8()),text.toUtf8().size());
    }

    void run(const QString &id)
    {
        auto *action=w->findChild<QAction *>("action."+id);
        QVERIFY(action && action->isEnabled());
        action->trigger();
    }

    void window()
    {
        QSettings().clear();
        QSettings().setValue("panel",true);
        w=std::make_unique<MainWindow>();
        w->resize(1120,720);
        w->show();
        w->activateWindow();
        editor=w->findChild<MarkdownEditor *>("editor");
        suggestions=w->findChild<QListWidget *>("noteSuggestions");
        references=w->findChild<QListWidget *>("documentLinks");
        QVERIFY(editor && suggestions && references);
        QVERIFY(w->openPath(root));
        QTRY_COMPARE(w->findChild<WorkspaceIndex *>()->library().files.size(),4);
        QVERIFY(w->openPath(root+"/操作系统.md"));
        QCOMPARE(editor->source(),startText);
        QTRY_VERIFY(editor->hasFocus());
        editor->moveCursor(QTextCursor::End);
        QCoreApplication::processEvents();
    }

    void picture(const QString &name)
    {
        if (!qEnvironmentVariableIsSet("INKK_DUMP_SAMPLES")) return;
        QDir().mkpath("gallery");
        QCoreApplication::processEvents();
        QVERIFY(w->grab().save("gallery/"+name+".png"));
    }

    void commit(const QString &text)
    {
        QInputMethodEvent event;
        event.setCommitString(text);
        QApplication::sendEvent(editor,&event);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(sandbox.isValid());
        qApp->setOrganizationName("InkkTests");
        qApp->setApplicationName("NoteLinks");
        installInterfaceStyle();
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,sandbox.path());
        root=sandbox.filePath("课堂笔记");
        QVERIFY(QDir().mkpath(root));
        write("操作系统.md",startText);
        write("进程.md",processText);
        write("虚拟内存.md","# 虚拟内存\n\n缺页后需要从磁盘调入相应页。");
        write("面试清单.md","# 面试清单\n\n复习 [[操作系统]] 中的常见问题。\n\n整理操作系统的错题。");
    }

    void cleanup() { w.reset(); }

    void pathsAndReferences()
    {
        const auto make=[&](QString path,QString text){return indexText(root+"/"+path,path,text);};
        const QList<Entry> files{
            make("教材/A.md","# 重复\n\n## C++\n\n正文\n\n## C#\n\n另一段"),
            make("A.md","# 重复"),
            make("教材/导读.md","# 开始\n\n[[A#C++|章节]] 和 [[A]]\n\n[入口](../A.md)\n\n"
                "\x60[[A]]\x60\n\n~~~\n[[A]]\n~~~\n\n[站外](https://example.com)\n\n[[缺失]]"),
            make("教材/页 #1.md","# 记录"),make("教材/特殊.markdown","# 标题"),
            make("教材/#第1章.md","# 第 1 章")};
        const NoteLinks index(files);
        const auto from=files[2].path;
        QCOMPARE(index.resolve(from,"A"),0);
        QCOMPARE(index.resolve(from,"../A.md"),1);
        QCOMPARE(index.resolve(from,"页%20%231.md#记录"),3);
        QCOMPARE(index.resolve(from,"%23第1章#第 1 章"),5);
        QCOMPARE(index.resolve(from,"#第1章"),-1);
        QCOMPARE(index.resolve(from,"https://example.com/A"),-1);
        for (int i=0;i<files.size();++i)
            QCOMPARE(index.resolve(from,index.reference(from,i)),i);
        QCOMPARE(headingIndex(files[0].headings,"C#"),2);
        QCOMPARE(headingIndex(files[0].headings,"C++"),1);
        QCOMPARE(index.connections(0).incoming.size(),2);
        QCOMPARE(index.connections(1).incoming.size(),1);
        QCOMPARE(index.connections(0).incoming[0].position,files[2].text.indexOf("[[A"));
        QCOMPARE(index.connections(2).outgoing.size(),4);
        QCOMPARE(index.connections(2).outgoing.last().file,-1);
        QCOMPARE(files[2].links.size(),4);
        Library library{root,files};
        QCOMPARE(linksFor(library,from,{},false,false).edges.size(),2);
    }

    void pathCaseAndAliases()
    {
        const auto make=[&](QString path,QString text){return indexText(root+"/"+path,path,text);};
        QList<Entry> files{
            make("Docs/Note.md","# Study Guide"),
            make("source/Start.md","[read](../Docs/Note.md)"),
        };
#ifndef Q_OS_WIN
        files.append(make("docs/Note.md","# Other"));
#endif
        const NoteLinks index(files);
        const auto from=files[1].path;
        QCOMPARE(index.resolve(from,"../Docs/Note.md"),0);
        QCOMPARE(index.resolve(from,"Docs/Note"),0);
        QCOMPARE(index.resolve(from,"study guide"),0);
        QCOMPARE(index.connections(0).incoming.size(),1);
#ifdef Q_OS_WIN
        QCOMPARE(index.resolve(from,"../DOCS/NOTE.MD"),0);
        QCOMPARE(index.resolve(from,"docs/note"),0);
#else
        QCOMPARE(index.resolve(from,"../docs/Note.md"),2);
        QCOMPARE(index.resolve(from,"docs/Note"),2);
        QCOMPARE(index.resolve(from,"DOCS/NOTE.MD"),-1);
        QCOMPARE(index.resolve(from,index.reference(from,0)),0);
        QCOMPARE(index.resolve(from,index.reference(from,2)),2);
        QVERIFY(index.connections(2).incoming.isEmpty());
#endif
    }

    void shortReferencesAndNameCollisions()
    {
        const auto make=[&](QString path,QString text){return indexText(root+"/"+path,path,text);};
        QList<Entry> files{
            make("入口/开始.md","[[重复]] [[章节]] [[唯一.markdown#开头]] [[缺失]]"),
            make("甲/章节.md","# 重复"),
            make("乙/章节.md","# 重复"),
            make("甲/唯一.markdown","# 开头"),
            make("目录.md","# 入口"),
            make("丙/报价 100% 完成.md","# 开头"),
            make("甲/说明.md","# 唯一"),
            make("附件/笔记.txt","正文")
        };
        const QString from=files.first().path;
        for (int pass=0;pass<2;++pass) {
            const NoteLinks links(files);
            QCOMPARE(links.resolve(from,"章节"),-1);
            QCOMPARE(links.resolve(from,"重复"),-1);
            QCOMPARE(links.resolve(from,"章节.md"),-1);
            QCOMPARE(links.resolve(from,"目录"),4);
            QCOMPARE(links.resolve(from,"./目录"),-1);
            QCOMPARE(links.resolve(from,"../甲/唯一"),3);
            QCOMPARE(links.resolve(from,"唯一"),3);
            QCOMPARE(links.resolve(from,"唯一.markdown#开头"),3);
            QCOMPARE(links.resolve(from,"报价 100% 完成"),5);
            QCOMPARE(links.resolve(from,"笔记.txt"),7);
            QCOMPARE(links.resolve(from,"乙/章节.md"),pass==0 ? 2 : 1);
            QCOMPARE(links.resolve(root+"/甲/导读.md","章节"),pass==0 ? 1 : 2);
            QVERIFY(links.displayName(1)!=links.displayName(2));
            for (int i=0;i<files.size();++i)
                QCOMPARE(links.resolve(from,links.reference(from,i)),i);
            const auto outgoing=links.connections(0).outgoing;
            QCOMPARE(outgoing.size(),4);
            QVERIFY(outgoing.at(0).ambiguous);
            QVERIFY(outgoing.at(1).ambiguous);
            QVERIFY(!outgoing.at(2).ambiguous);
            QVERIFY(!outgoing.at(3).ambiguous);
            QCOMPARE(outgoing.at(2).file,3);
            QVERIFY(links.connections(1).incoming.isEmpty());
            QVERIFY(links.connections(2).incoming.isEmpty());
            files.swapItemsAt(1,2);
        }
    }

    void graphUsesResolvedNotesAndLocalMatches()
    {
        const auto make=[&](QString path,QString text){return indexText(root+"/"+path,path,text);};
        Library library{root,{
            make("入口.md","# 导航\n[[甲/章节]] [[笔记.txt]]"),
            make("笔记.txt","Some text"),
            make("乙/章节.md","# 重复\n[[甲/章节]]"),
            make("甲/章节.md","# 重复"),
            make("其他.md","# 笔记.txt")
        }};
        const auto current=library.files.at(0).path;
        const auto all=linksFor(library,current,{},false,false);
        QCOMPARE(all.vertices.size(),4);
        QCOMPARE(all.edges.size(),2);
        QCOMPARE(all.vertices.first().degree,1);
        QVERIFY(linksFor(library,current,"乙/",true,false).vertices.isEmpty());
        const auto matching=linksFor(library,current,"重复",false,false);
        QCOMPARE(matching.vertices.size(),3);
        QCOMPARE(matching.vertices.at(0).matched,false);
        QVERIFY(matching.vertices.at(1).matched && matching.vertices.at(2).matched);
        QVERIFY(matching.vertices.at(1).label!=matching.vertices.at(2).label);
    }

    void graphKeyboardNavigation()
    {
        const auto make=[&](QString path,QString text){return indexText(root+"/"+path,path,text);};
        Library library{root,{
            make("入口.md","# 导航\n[[甲/章节]]"),
            make("甲/章节.md","# 课堂笔记"),
            make("乙/章节.md","# 课堂笔记")
        }};
        GraphPanel panel;
        panel.resize(420,480);
        panel.show();
        panel.activateWindow();
        auto *query=panel.findChild<QLineEdit *>("graphFilter");
        auto *canvas=panel.findChild<QWidget *>("graphCanvas");
        QVERIFY(query && canvas);
        query->setFocus();
        QTRY_VERIFY(query->hasFocus());
        QSignalSpy opened(&panel,&GraphPanel::openRequested);
        panel.display(library,library.files.first().path,themeFor(false));
        query->setText("甲");
        query->setText("乙/");
        QTest::keyClick(query,Qt::Key_Return);
        QTRY_COMPARE(opened.size(),1);
        QCOMPARE(opened.first().at(0).toString(),library.files.at(2).path);
        query->setText("课堂笔记");
        QTest::keyClick(query,Qt::Key_Return);
        QTRY_VERIFY(canvas->hasFocus());
        QCOMPARE(opened.size(),1);
        QTest::keyClick(canvas,Qt::Key_Right);
        QTest::keyClick(canvas,Qt::Key_Return);
        QCOMPARE(opened.size(),2);
        QCOMPARE(opened.last().at(0).toString(),library.files.at(2).path);
    }

    void typingContext()
    {
        const auto alias=wikiQuery("在 [[进程|进程管理]] 里",6);
        QVERIFY(alias.valid());
        QCOMPARE(alias.alias,"|进程管理");
        QCOMPARE(alias.first,2);
        QCOMPARE(alias.last,13);
        QVERIFY(wikiQuery("[[",2).valid());
        QVERIFY(!wikiQuery("[[a|",4).valid());
        QVERIFY(!wikiQuery("\\[[",3).valid());
        QVERIFY(!wikiQuery("\x60[[ab]]\x60",5).valid());
        QVERIFY(!wikiQuery("\x60[[",3).valid());
        QVERIFY(wikiQuery("\\\x60[[",4).valid());
        QVERIFY(wikiQuery("\x60x\x60 [[",6).valid());
        QVERIFY(!wikiQuery("[[a]]",5).valid());
        const auto headings=Manuscript::parse("# 课堂笔记\n\n## 小结\n\n## 小结").headings();
        QCOMPARE(headings.last().id,"小结-1");
        QCOMPARE(headingIndex(headings,"小结-1"),2);
    }

    void mentionsIgnoreCodeAndExplicitLinks()
    {
        const auto note=indexText(root+"/ABC.md","ABC.md","# 内存分区");
        const auto source=indexText(root+"/B.md","B.md","---\ntags: ABC\n---\n\n"
            "ABC123 preABC\n\n[ABC](ABC.md) 与 [[ABC|内存分区]]\n"
            "\x60内存分区\x60 $ABC$\n~~~\nABC\n~~~\n\nabc\n\n手写内存分区的例子");
        const NoteLinks model({note,source});
        QVERIFY(model.connections(0).mentions.isEmpty());
        const auto hits=model.connections(0,true).mentions;
        QCOMPARE(hits.size(),2);
        QCOMPARE(hits.front().target,"abc");
        QCOMPARE(hits.back().target,"内存分区");
        QCOMPARE(hits.back().position,source.text.lastIndexOf("内存分区"));
    }

    void mentionsAreOptIn()
    {
        window();
        run("links");
        QTRY_COMPARE(references->count(),7);
        auto click=[&](int index){
            QTest::mouseClick(references->viewport(),Qt::LeftButton,{},
                              references->visualItemRect(references->item(index)).center());
        };
        click(0);
        QTRY_COMPARE(references->count(),5);
        click(0);
        QTRY_COMPARE(references->count(),7);
        QCOMPARE(references->item(6)->text(),"未链接提及");
        click(6);
        QTRY_COMPARE(references->count(),8);
        QCOMPARE(references->item(7)->text(),"面试清单");
        picture("note-mentions");
        click(7);
        QTRY_COMPARE(editor->textCursor().selectedText(),"操作系统");
        QCOMPARE(editor->textCursor().selectionStart(),editor->source().lastIndexOf("操作系统"));
        QVERIFY(!editor->document()->isModified());
    }

    void completionAndIme()
    {
        window();
        QTest::keyClicks(editor,"[[");
        QTRY_VERIFY(suggestions->isVisible());
        QCOMPARE(suggestions->count(),3);
        QVERIFY(editor->hasFocus());
        QTest::keyClick(editor,Qt::Key_PageDown);
        QCOMPARE(suggestions->currentRow(),2);
        QTest::keyClick(editor,Qt::Key_PageUp);
        QCOMPARE(suggestions->currentRow(),0);
        QTest::qWait(125);
        QVERIFY(suggestions->isVisible());
        picture("link-suggestions");
        QCoreApplication::processEvents();
        QVERIFY(suggestions->isVisible());
        const auto original=editor->source();
        QInputMethodEvent preedit("jin",{});
        QApplication::sendEvent(editor,&preedit);
        QVERIFY(!suggestions->isVisible());
        QCOMPARE(editor->source(),original);
        commit("进");
        QTRY_VERIFY(suggestions->isVisible());
        QCOMPARE(suggestions->count(),1);
        QCOMPARE(suggestions->item(0)->data(Qt::UserRole).toString(),"进程");
        QTest::keyClicks(editor,"#");
        QVERIFY(editor->source().endsWith("[[进程#]]"));
        QTRY_COMPARE(suggestions->count(),3);
        commit("状");
        QCOMPARE(suggestions->count(),1);
        QTest::keyClick(editor,Qt::Key_Return);
        QVERIFY(!suggestions->isVisible());
        QCOMPARE(editor->source(),startText+"[[进程#状态转换]]");
        QVERIFY(editor->textCursor().atEnd());
        editor->undo();
        QCOMPARE(editor->source(),startText+"[[进程#状]]");
        editor->redo();
        QVERIFY(!suggestions->isVisible());
        QTest::keyClicks(editor," [[#");
        QTRY_VERIFY(suggestions->isVisible());
        commit("复习");
        QCOMPARE(suggestions->count(),1);
        QTest::keyClick(editor,Qt::Key_Tab);
        QVERIFY(editor->source().endsWith("[[#复习计划]]"));
        QVERIFY(editor->hasFocus());
    }

    void slashCommandAndRepeatedHeadings()
    {
        window();
        QTest::keyClicks(editor,"/");
        auto *menu=w->findChild<Dialog *>("insertMenu");
        QTRY_VERIFY(menu && menu->isVisible());
        QVERIFY(QTest::qWaitForWindowExposed(menu));
        auto *filter=menu->findChild<QLineEdit *>("slashFilter");
        QVERIFY(filter);
        QTRY_VERIFY_WITH_TIMEOUT(filter->hasFocus(),1000);
        filter->setText("wiki");
        QTest::keyClick(filter,Qt::Key_Return);
        QVERIFY(editor->source().endsWith("[[]]"));
        QTRY_VERIFY_WITH_TIMEOUT(editor->hasFocus(),1000);
        QTRY_VERIFY_WITH_TIMEOUT(suggestions->isVisible(),1000);
        QTest::keyClick(editor,Qt::Key_Down);
        QTest::keyClicks(editor,"#");
        QVERIFY(editor->source().endsWith("[[进程#]]"));
        QTest::keyClick(editor,Qt::Key_Escape);
        editor->load("# 课堂笔记\n\n## 小结\n\n## 小结\n\n");
        editor->moveCursor(QTextCursor::End);
        QTest::keyClicks(editor,"[[#");
        QTRY_VERIFY(suggestions->isVisible());
        QCOMPARE(suggestions->count(),3);
        QTest::keyClick(editor,Qt::Key_Up);
        QTest::keyClick(editor,Qt::Key_Return);
        QVERIFY(editor->source().endsWith("[[#小结-1]]"));
        emit editor->localLinkRequested("#小结-1");
        QCOMPARE(editor->textCursor().position(),editor->source().lastIndexOf("## 小结"));
    }

    void cancellationAndLiteralText()
    {
        window();
        w->resize(480,340);
        QCoreApplication::processEvents();
        QTest::keyClicks(editor,"[[");
        QTRY_VERIFY(suggestions->isVisible());
        auto *popup=w->findChild<QFrame *>("notePopup");
        QVERIFY(popup->parentWidget()->rect().contains(popup->geometry()));
        picture("suggestions-narrow");
        const auto local=editor->viewport()->mapTo(popup->parentWidget(),editor->cursorRect().center());
        QVERIFY(!popup->geometry().contains(local));
        const auto prior=editor->source();
        QTest::keyClick(editor,Qt::Key_Escape);
        QVERIFY(!suggestions->isVisible());
        QCOMPARE(editor->source(),prior);
        editor->load("~~~\n\n~~~");
        editor->jumpTo(4);
        QTest::keyClicks(editor,"[[");
        QVERIFY(!suggestions->isVisible());
        editor->load("前文 [[|别名]]。");
        editor->jumpTo(5);
        commit("虚");
        QTRY_VERIFY(suggestions->isVisible());
        QTest::mouseClick(suggestions->viewport(),Qt::LeftButton,{},suggestions->visualItemRect(suggestions->item(0)).center());
        QCOMPARE(editor->source(),"前文 [[虚拟内存|别名]]。");
        QVERIFY(editor->hasFocus());
        run("source");
        editor->moveCursor(QTextCursor::End);
        QTest::keyClicks(editor," [[");
        QTRY_VERIFY(suggestions->isVisible());
        run("new");
        QVERIFY(!suggestions->isVisible());
    }

    void plainTextAndDraft()
    {
        window();
        const auto path=sandbox.filePath("说明.txt");
        QFile text(path);
        QVERIFY(text.open(QIODevice::WriteOnly));
        text.write("# A literal heading\n\n");
        text.close();
        QVERIFY(w->openPath(path));
        editor->moveCursor(QTextCursor::End);
        QTest::keyClicks(editor,"[[");
        QVERIFY(!suggestions->isVisible());
        run("links");
        QTRY_COMPARE(references->count(),1);
        QVERIFY(references->item(0)->text().contains("Markdown"));
        run("new");
        editor->insertPlainText("# 草稿\n\n参见 [[进程]]。");
        QTRY_VERIFY(references->count()==2 && references->item(1)->text()=="进程与线程");
        QVERIFY(!QFileInfo::exists(root+"/draft.md"));
    }

    void linkedNotesAndOpenEdits()
    {
        window();
        run("links");
        QTRY_VERIFY(references->isVisible());
        QTRY_COMPARE(references->count(),7);
        QVERIFY(references->item(0)->text().contains("反向链接"));
        QVERIFY(references->item(3)->text().contains("出站链接"));
        auto *process=references->item(1);
        if (process->text()!="进程与线程") process=references->item(2);
        QCOMPARE(process->text(),"进程与线程");
        QVERIFY(process->data(Qt::AccessibleTextRole).toString().contains("本章笔记"));
        picture("related-notes");
        references->setCurrentItem(process);
        QTest::keyClick(references,Qt::Key_Return);
        QTRY_COMPARE(editor->source(),processText);
        QCOMPARE(editor->textCursor().position(),processText.indexOf("[[操作系统"));
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("## 新增章节\n\n再次阅读 [[操作系统]]。");
        run("back");
        QTRY_COMPARE(editor->source(),startText);
        QTRY_COMPARE(references->count(),8);
        editor->moveCursor(QTextCursor::End);
        QTest::keyClicks(editor,"[[");
        commit("进程#新增");
        QTRY_VERIFY(suggestions->isVisible());
        QCOMPARE(suggestions->count(),1);
        QCOMPARE(suggestions->currentItem()->text(),"新增章节");
        QTest::keyClick(editor,Qt::Key_Return);
        QTRY_COMPARE(references->count(),9);
        auto *out=references->item(7);
        QVERIFY(out->text().contains("新增章节"));
        QTest::mouseClick(references->viewport(),Qt::LeftButton,{},references->visualItemRect(out).center());
        QTRY_VERIFY(editor->source().startsWith(processText));
        QCOMPARE(editor->textCursor().position(),processText.size());
        QFile original(root+"/进程.md");
        QVERIFY(original.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(original.readAll()),processText);
    }

    void previewDoesNotNavigate()
    {
        window();
        auto *panel=w->findChild<QFrame *>("notePopup");
        auto *tabs=w->findChild<QTabBar *>("notebooks");
        const auto tabsBefore=tabs->count();
        const auto old=editor->textCursor();
        auto cursor=old;
        cursor.setPosition(startText.indexOf("进程状态")+1);
        const auto point=editor->cursorRect(cursor).center();
        QCOMPARE(editor->linkAtPosition(point),"进程#状态转换");
        auto *area=editor->viewport();
        QMouseEvent hover(QEvent::MouseMove,point,area->mapToGlobal(point),Qt::NoButton,{},Qt::ControlModifier);
        QApplication::sendEvent(area,&hover);
        QTRY_VERIFY_WITH_TIMEOUT(panel->isVisible(),2000);
        QCOMPARE(panel->findChild<QLabel *>("peekTitle")->text(),"状态转换");
        QVERIFY(panel->findChild<QLabel *>("peekText")->text().contains("阻塞"));
        QVERIFY(!panel->findChild<QLabel *>("peekText")->text().contains("本章笔记"));
        QVERIFY(panel->parentWidget()->rect().contains(panel->geometry()));
        picture("note-preview");
        QTest::keyRelease(editor,Qt::Key_Control);
        QVERIFY(!panel->isVisible());
        QCOMPARE(editor->textCursor().position(),old.position());
        QCOMPARE(editor->source(),startText);
        QCOMPARE(tabs->count(),tabsBefore);
        QTest::keyPress(editor,Qt::Key_Control);
        QTRY_VERIFY_WITH_TIMEOUT(panel->isVisible(),1200);
        QTest::keyRelease(editor,Qt::Key_Control);
        QVERIFY(!panel->isVisible());
        QTest::mouseClick(area,Qt::LeftButton,Qt::ControlModifier,point);
        QCOMPARE(editor->source(),processText);
        QCOMPARE(editor->textCursor().position(),processText.indexOf("## 状态转换"));
    }

    void longDocumentLinks()
    {
        window();
        QString chapters;
        for (int n=0;n<600;++n)
            chapters+=QString("## 第 %1 节\n\n固定大小划分，按需分配内存。**页表** 放在哪里？\n"
                              "- [ ] 复习页面置换\n\n~~~cpp\nint a = 1;\n~~~\n> 继续整理\n\n").arg(n);
        editor->insertPlainText(chapters+"参见 [[进程#线程调度]]");
        QElapsedTimer timer;
        timer.start();
        run("links");
        const auto opened=timer.nsecsElapsed();
        QTRY_COMPARE(references->count(),8);
        QVERIFY(references->item(6)->text().contains("线程调度"));
        if (qEnvironmentVariableIsSet("INKK_DUMP_SAMPLES"))
            qInfo()<<"links 6000+ lines, dispatch ms"<<opened/1e6<<"ready (incl. polling) ms"<<timer.elapsed();
        // Switch tabs before the old results can be delivered.
        run("outline");
        run("links");
        QVERIFY(w->openPath(root+"/虚拟内存.md"));
        QTRY_COMPARE(references->count(),3);
        QCOMPARE(references->item(1)->text(),"操作系统");
    }

    void revealLinksAfterResizeAndFocus()
    {
        window();
        run("links");
        QTRY_COMPARE(references->count(),7);
        w->resize(600,470);
        QTRY_VERIFY(!references->isVisible());
        QVERIFY(w->openPath(root+"/虚拟内存.md"));
        QTRY_VERIFY(editor->source().startsWith("# 虚拟内存"));
        w->resize(1120,720);
        QTRY_VERIFY(references->isVisible());
        QTRY_COMPARE(references->count(),3);
        QCOMPARE(references->item(1)->text(),"操作系统");
        run("focus");
        QTRY_VERIFY(!references->isVisible());
        run("links");
        QTRY_VERIFY(references->isVisible() && references->hasFocus());
        QTRY_COMPARE(references->count(),3);
    }

    void readingAndSplitPreview()
    {
        window();
        auto *panel=w->findChild<QFrame *>("notePopup");
        auto *preview=w->findChild<MarkdownPreview *>("preview");
        auto *tabs=w->findChild<QTabBar *>("notebooks");
        const int before=tabs->count();
        run("theme");
        for (auto mode : {"split","preview"}) {
            run(mode);
            QTRY_VERIFY(preview->isVisible());
            auto position=preview->document()->find("进程状态");
            QVERIFY(!position.isNull());
            position.setPosition(position.selectionStart()+1);
            auto *area=preview->viewport();
            const auto point=preview->cursorRect(position).center();
            QVERIFY(!preview->anchorAt(point).isEmpty());
            QMouseEvent hover(QEvent::MouseMove,point,area->mapToGlobal(point),Qt::NoButton,{},Qt::ControlModifier);
            QApplication::sendEvent(area,&hover);
            QTRY_VERIFY_WITH_TIMEOUT(panel->isVisible(),2000);
            QCOMPARE(panel->findChild<QLabel *>("peekTitle")->text(),"状态转换");
            QCOMPARE(tabs->count(),before);
            QCOMPARE(editor->source(),startText);
            QTest::keyRelease(preview,Qt::Key_Control);
            QVERIFY(!panel->isVisible());
            if (!editor->isVisible())
                QTest::mouseClick(area,Qt::LeftButton,{},point);
        }
        QTRY_COMPARE(editor->source(),processText);
        QVERIFY(preview->isVisible() && !editor->isVisible());
        QTRY_VERIFY(preview->toPlainText().contains("线程调度"));
        run("links");
        QTRY_VERIFY(references->isVisible() && references->count()>=4);
        picture("note-links-dark");
    }

    void jumpToRepeatedHeading()
    {
        window();
        QString draft="# 笔记\n\n## 小结与讨论\n\n";
        for (int i=0;i<24;++i) draft+=QString("### 阅读 %1\n\n").arg(i);
        draft+="## 小结\n\n最后一段\n\n## 小结\n";
        editor->load(draft);
        editor->moveCursor(QTextCursor::Start);
        bool paged=false,ranked=false,distinguished=false;
        QTimer::singleShot(50,w.get(),[&]{
            auto *dialog=w->findChild<Dialog *>("quickOutline");
            if (!dialog) return;
            auto *query=dialog->findChild<QLineEdit *>("headingSearch");
            auto *rows=dialog->findChild<QListWidget *>("headingResults");
            if (!query || !rows) {dialog->reject();return;}
            QTest::keyClick(query,Qt::Key_PageDown);
            paged=rows->currentRow()>1;
            query->setText("小结");
            ranked=rows->count()==3 && rows->item(0)->text().trimmed()=="小结" &&
                    rows->item(1)->text().trimmed()=="小结";
            if (!ranked) {dialog->reject();return;}
            distinguished=rows->item(0)->toolTip()!=rows->item(1)->toolTip();
            QTest::keyClick(query,Qt::Key_Down);
            QTest::keyClick(query,Qt::Key_Return);
        });
        run("jumpHeading");
        QVERIFY(paged && ranked && distinguished);
        QCOMPARE(editor->textCursor().position(),draft.lastIndexOf("## 小结"));
    }

    void jumpAndCancel()
    {
        window();
        auto *tree=w->findChild<QTreeWidget *>("documents");
        auto *button=w->findChild<QToolButton *>("sectionJump");
        QTRY_VERIFY(button->isVisible() && tree->isVisible());
        const auto original=editor->textCursor();
        bool inspected=false;
        QTimer::singleShot(50,w.get(),[&]{
            auto *dialog=w->findChild<Dialog *>("quickOutline");
            if (!dialog) return;
            auto *query=dialog->findChild<QLineEdit *>("headingSearch");
            auto *rows=dialog->findChild<QListWidget *>("headingResults");
            if (!query || !rows) { dialog->reject(); return; }
            if (qEnvironmentVariableIsSet("INKK_DUMP_SAMPLES")) {
                QDir().mkpath("gallery");
                dialog->grab().save("gallery/quick-outline.png");
            }
            query->setText("内管");
            inspected=rows->count()==1 && rows->currentItem() && rows->currentItem()->text().contains("内存管理");
            QTest::keyClick(query,Qt::Key_Escape);
        });
        button->click();
        QVERIFY(inspected && tree->isVisible());
        QCOMPARE(editor->textCursor().position(),original.position());
        QTimer::singleShot(50,w.get(),[&]{
            auto *dialog=w->findChild<Dialog *>("quickOutline");
            if (!dialog) return;
            auto *query=dialog->findChild<QLineEdit *>("headingSearch");
            if (!query) { dialog->reject(); return; }
            query->setText("内存");
            QTest::keyClick(query,Qt::Key_Return);
        });
        run("jumpHeading");
        QCOMPARE(editor->textCursor().position(),startText.indexOf("## 内存管理"));
        QVERIFY(tree->isVisible());
        QVERIFY(!editor->document()->isModified());
    }
};
int main(int argc,char **argv)
{
#ifdef Q_OS_WIN
    TestDesktop desktop;
    if (!desktop.isolated) qputenv("QT_QPA_PLATFORM","offscreen");
#endif
    QApplication app(argc,argv);
    NoteLinksTest test;
    return QTest::qExec(&test,argc,argv);
}
#include "notelinks_test.moc"
