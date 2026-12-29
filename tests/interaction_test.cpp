#include "app/mainwindow.h"
#include "ui/appearance.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "editor/paperlayout.h"
#include "render/pagemetrics.h"
#include "ui/dialog.h"
#include "reading_sample.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDropEvent>
#include <QMimeData>
#include <QFile>
#include <QInputMethodEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QTabBar>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>
#include <QTreeWidget>
#include <QWheelEvent>

using namespace inkk;

class InteractionTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir sandbox;
    std::unique_ptr<MainWindow> w;
    MarkdownEditor *editor = nullptr;
    MarkdownPreview *preview = nullptr;
    QTabBar *tabs = nullptr;
    QListWidget *outline = nullptr;
    QTreeWidget *tree = nullptr;

    QAction *action(const QString &key) const {return w->findChild<QAction *>("action."+key);}
    QToolButton *button(const QString &key) const {return w->findChild<QToolButton *>(key);}
    void run(const QString &key) const
    {
        auto *a=action(key);
        QVERIFY2(a && a->isEnabled(),qPrintable(key));
        a->trigger();
    }

    void answer(const QString &expected)
    {
        QTimer::singleShot(0,this,[expected]{
            auto *box=qobject_cast<Dialog *>(QApplication::activeModalWidget());
            auto *choice=box ? box->findChild<QPushButton *>(expected) : nullptr;
            if (choice) choice->click();
            else if (auto *dialog=QApplication::activeModalWidget()) dialog->close();
        });
    }

    template<typename Fill>
    void editLink(Fill fill)
    {
        bool accepted=false;
        QObject context;
        QTimer::singleShot(0,&context,[&] {
            auto *box=w->findChild<Dialog *>("linkPopup");
            if (!box) {
                if (auto *other=QApplication::activePopupWidget()) other->close();
                return;
            }
            auto *text=box->findChild<QLineEdit *>("linkLabel");
            auto *address=box->findChild<QLineEdit *>("linkUrl");
            if (!text || !address) { box->reject(); return; }
            fill(text,address);
            accepted=true;
            box->accept();
        });
        run("link");
        QVERIFY(accepted);
    }

    QString chapters(int count=22) const
    {
        QString text;
        for (int i=1; i<=count; ++i) {
            text+=QString("## 第 %1 章\n\n").arg(i);
            text+="在码头等早班船。风从江面吹来，报纸翻了一页。\n\n";
            if (i==3)
                text+="| 地点 | 时间 |\n| --- | --- |\n"+QString("| 西门 | 六点 |\n").repeated(18)+"\n";
            if (i==7)
                text+="```cpp\n"+QString("int water = 12;\n").repeated(24)+"```\n\n";
        }
        return text;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(sandbox.isValid());
        qApp->setOrganizationName("InkkTests");
        qApp->setApplicationName("Interaction");
        installInterfaceStyle();
        qApp->setFont(interfaceFont());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,sandbox.path());
    }

    void init()
    {
        QSettings().clear();
        w=std::make_unique<MainWindow>();
        w->resize(1220,790);
        w->show();
        w->activateWindow();
        QTRY_VERIFY(w->isActiveWindow());
        editor=w->findChild<MarkdownEditor *>("editor");
        preview=w->findChild<MarkdownPreview *>("preview");
        tabs=w->findChild<QTabBar *>("notebooks");
        tree=w->findChild<QTreeWidget *>("documents");
        outline=w->findChild<QListWidget *>("outline");
        QVERIFY(editor && preview && tabs && outline && tree);
        QTRY_VERIFY(editor->hasFocus());
    }

    void cleanup() {w.reset();}

    void firstLayoutAcrossFileTypes()
    {
        const auto source=chapters(50)+"> 最后一个引用\n\n"+
            QString("沿河散步，walk back home。").repeated(60)+"\n\n## 到家 🌙";
        const auto bytes=source.toUtf8();
        QList<QTextDocument *> opened;
        auto verify=[&](bool markdown) {
            auto *doc=editor->document();
            QVERIFY(doc->isLayoutEnabled());
            QCOMPARE(editor->source(),source);
            QCOMPARE(editor->isVisual(),markdown);
            QVERIFY(!doc->isModified() && !doc->isUndoAvailable() && !doc->isRedoAvailable());
            auto *layout=qobject_cast<PaperLayout *>(doc->documentLayout());
            QVERIFY(layout);
            const auto &book=layout->model();
            QCOMPARE(book.lines.size(),doc->blockCount());
            QCOMPARE(book.lines.join('\n'),source);
            const int last=doc->blockCount()-1;
            for (int row : {0,last-2,last}) {
                const auto block=doc->findBlockByNumber(row);
                QCOMPARE(book.offsets.at(row),block.position());
                QVERIFY(block.layout()->lineCount()>0);
                QVERIFY(layout->rectFor(row).height()>0);
            }
            if (markdown) {
                QVERIFY(doc->findBlockByNumber(last-2).layout()->lineCount()>1);
                QCOMPARE(book.at(last).kind,Kind::Heading);
            }
            QVERIFY(layout->rectFor(last).top()>=layout->rectFor(last-2).bottom());
        };
        QVERIFY(QDir(sandbox.path()).mkpath("异地"));
        for (const auto *name : {"一.md","二.txt","异地/一.md"}) {
            QFile file(sandbox.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(bytes),bytes.size());
            file.close();
            QVERIFY(w->openPath(file.fileName()));
            opened.append(editor->document());
            verify(file.fileName().endsWith(".md"));
        }
        QCOMPARE(tabs->count(),3);
        auto *first=opened.first();
        const auto wide=first->documentLayout()->documentSize();
        const int longLine=first->blockCount()-3;
        const int wideLines=first->findBlockByNumber(longLine).layout()->lineCount();
        const auto originalSize=editor->writingStyle().size;
        for (int index : {1,0,2}) {
            tabs->setCurrentIndex(index);
            QCOMPARE(editor->document(),opened.at(index));
            verify(index!=1);
            if (index!=1) QCOMPARE(editor->document()->documentLayout()->documentSize(),wide);
        }
        auto *paper=static_cast<PaperLayout *>(editor->document()->documentLayout());
        const int table=paper->model().lines.indexOf("| 地点 | 时间 |");
        QVERIFY(table>0);
        editor->revealSource(table);
        const int inTable=editor->textCursor().position();
        QCOMPARE(paper->rawBlock(),table);
        tabs->setCurrentIndex(1);
        tabs->setCurrentIndex(2);
        QCOMPARE(editor->textCursor().position(),inTable);
        QCOMPARE(paper->rawBlock(),table);
        QTest::keyClick(editor,Qt::Key_Escape);
        QCOMPARE(paper->rawBlock(),-1);
        // The cached first tab must still catch up with changes made while
        // another document was visible.
        w->resize(640,540);
        run("larger");
        tabs->setCurrentIndex(0);
        verify(true);
        QCOMPARE(editor->writingStyle().size,originalSize+1);
        QTRY_VERIFY(first->findBlockByNumber(longLine).layout()->lineCount()>wideLines);
        QVERIFY(first->documentLayout()->documentSize().height()>wide.height());
        QCoreApplication::processEvents();
        editor->moveCursor(QTextCursor::End);
        editor->ensureCursorVisible();
        QTRY_VERIFY(editor->verticalScrollBar()->value()>0);
        const int previousY=editor->verticalScrollBar()->value();
        tabs->setCurrentIndex(1);
        tabs->setCurrentIndex(0);
        QCOMPARE(editor->verticalScrollBar()->value(),previousY);
        QVERIFY(editor->textCursor().atEnd());
        const auto *firstPaper=static_cast<PaperLayout *>(first->documentLayout());
        auto *bar=editor->verticalScrollBar();
        bar->setValue(qRound(firstPaper->rectFor(120).top())+3);
        const auto row=firstPaper->lineAt(bar->value());
        tabs->setCurrentIndex(1);
        w->resize(1220,790);
        run("smaller");
        QCoreApplication::processEvents();
        tabs->setCurrentIndex(0);
        QCOMPARE(firstPaper->lineAt(bar->value()),row);
        bar->setValue(bar->maximum());
        tabs->setCurrentIndex(1);
        run("larger");
        tabs->setCurrentIndex(0);
        QCOMPARE(bar->value(),bar->maximum());
        tabs->setCurrentIndex(2);
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("。");
        tabs->setCurrentIndex(1);
        tabs->setCurrentIndex(2);
        QCOMPARE(editor->source(),source+"。");
        editor->undo();
        QCOMPARE(editor->source(),source);
        QVERIFY(!editor->document()->isModified());
        QVERIFY(!editor->document()->isUndoAvailable());
    }

    void tableSizeSurvivesGeometryChanges()
    {
        editor->load("# 检查\n\n| 甲 | 乙 |\n| ---- | ---- |\n| A | B |\n\n正文");
        auto *layout=static_cast<PaperLayout *>(editor->document()->documentLayout());
        const auto block=layout->model().at(2);
        QCOMPARE(block.kind,Kind::Table);
        auto left=[&]{ return layout->cellRect(block,0,0); };
        auto portion=[&]{ return left().width()/layout->cardRect(block).width(); };
        const auto initial=left();
        layout->resizeColumn(block,0,65);
        layout->resizeRow(block,0,41);
        const auto fraction=portion();
        const auto height=left().height();
        QVERIFY(left().width()>initial.width()+50);
        QVERIFY(height>initial.height()+35);
        run("larger");
        w->resize(650,550);
        QCoreApplication::processEvents();
        QVERIFY(qAbs(portion()-fraction)<0.01);
        QCOMPARE(left().height(),height);
        QVERIFY(!editor->document()->isModified());
        // A different document body must not inherit the old table settings.
        editor->load("# 第二篇\n\n| 丙 | 丁 |\n| ---- | ---- |\n| C | D |\n\n正文");
        QVERIFY(left().height()<height);
    }

    void compactMenuNavigation()
    {
        auto *files=w->findChild<QMenu *>("fileMenu");
        auto *menu=w->findChild<QMenu *>("moreMenu");
        auto *find=w->findChild<QMenu *>("findMenu");
        auto *views=w->findChild<QMenu *>("viewMenu");
        QVERIFY(files && menu && find && views);
        QSet<QAction *> entries;
        for (auto *sub : menu->findChildren<QMenu *>()) {
            for (auto *item : sub->actions()) entries.insert(item);
        }
        int count=0;
        for (auto *item : menu->actions()) {
            entries.insert(item);
            if (!item->isSeparator()) ++count;
        }
        QVERIFY(count<=10);
        QVERIFY(!entries.contains(action("export")));
        count=0;
        for (auto *item : files->actions()) {
            if (item->isSeparator()) continue;
            QVERIFY2(!entries.contains(item),qPrintable(item->text()));
            entries.insert(item);
            ++count;
        }
        QVERIFY(count<=11);
        for (auto key : {"new","newWindow","open","folder","save","saveAs","rename","export","drafts","close"})
            QVERIFY(files->actions().contains(action(key)));
        for (const auto *key : {"find","replace","fullSearch","quick","palette","graph","insert","bold",
                                "preview","source","paragraph","typewriter","focus","assistant","rewrite",
                                "export","keys","preferences","guide0"})
            QVERIFY2(entries.contains(action(key)),key);
        QTest::mouseClick(button("moreButton"),Qt::LeftButton);
        QTRY_VERIFY(menu->isVisible());
        QVERIFY(menu->height()<=420);
        QVERIFY(button("moreButton")->isDown());
        menu->setActiveAction(find->menuAction());
        QTest::keyClick(menu,Qt::Key_Right);
        QTRY_VERIFY(find->isVisible());
        QTest::keyClick(find,Qt::Key_Escape);
        QTRY_VERIFY(menu->isVisible() && !find->isVisible());
        menu->setActiveAction(find->menuAction());
        QTest::keyClick(menu,Qt::Key_Right);
        QTRY_VERIFY(find->isVisible());
        find->setActiveAction(action("replace"));
        QTest::keyClick(find,Qt::Key_Return);
        QTRY_VERIFY(!menu->isVisible() && !find->isVisible());
        QVERIFY(!button("moreButton")->isDown());
        auto *query=w->findChild<QLineEdit *>("query");
        QVERIFY(query && query->isVisible());
        QTest::keyClick(query,Qt::Key_Escape);
        run("theme");
        run("preview");
        QTest::mouseClick(button("moreButton"),Qt::LeftButton);
        QTRY_VERIFY(menu->isVisible());
        menu->setActiveAction(views->menuAction());
        QTest::keyClick(menu,Qt::Key_Right);
        QTRY_VERIFY(views->isVisible());
        QVERIFY(action("preview")->isChecked() && !action("edit")->isChecked());
        QVERIFY(!action("replace")->isEnabled() && !action("bold")->isEnabled());
        views->setActiveAction(action("edit"));
        QTest::keyClick(views,Qt::Key_Return);
        QTRY_VERIFY(editor->isVisible() && action("replace")->isEnabled());
    }

    void popupFrameAndContents()
    {
        for (bool night : {false,true}) {
            if (editor->writingStyle().colors.dark!=night) run("theme");
            for (auto *name : {"moreMenu","fileMenu","viewMenu","formatMenu","findMenu"}) {
                auto *menu=w->findChild<QMenu *>(name);
                QVERIFY(menu);
                menu->popup(w->mapToGlobal(QPoint(20,40)));
                QTRY_VERIFY(menu->isVisible());
                QVERIFY(menu->windowFlags().testFlag(Qt::FramelessWindowHint));
                QVERIFY(menu->windowFlags().testFlag(Qt::NoDropShadowWindowHint));
                QVERIFY(menu->testAttribute(Qt::WA_TranslucentBackground));
                const QImage image=menu->grab().toImage();
                const qreal scale=image.devicePixelRatio();
                const int frame=menu->style()->pixelMetric(QStyle::PM_MenuPanelWidth,nullptr,menu);
                QVERIFY(frame>0);
                for (const auto &pt : {image.rect().topLeft(),image.rect().topRight(),
                                       image.rect().bottomLeft(),image.rect().bottomRight()})
                    QVERIFY(image.pixelColor(pt).alpha()<12);
                const int x=qRound((frame+2)*scale);
                QCOMPARE(image.pixelColor(x,image.height()/2),editor->writingStyle().colors.paper);
                const auto surface=menu->rect().adjusted(frame,frame,-frame,-frame);
                for (auto *item : menu->actions()) {
                    const auto row=menu->actionGeometry(item);
                    QVERIFY2(surface.contains(row),qPrintable(item->text()));
                    QCOMPARE(menu->actionAt(row.center()),item);
                }
                menu->hide();
            }
        }
    }

    void longMenuScrollsToSelection()
    {
        QMenu list(w.get());
        for (int i=1;i<=80;++i) list.addAction(QString("Chapter %1").arg(i));
        list.popup(w->mapToGlobal(QPoint(20,40)));
        QTRY_VERIFY(list.isVisible());
        const int frame=list.style()->pixelMetric(QStyle::PM_MenuPanelWidth,nullptr,&list);
        const auto surface=list.rect().adjusted(frame,frame,-frame,-frame);
        for (auto key : {Qt::Key_End,Qt::Key_Home}) {
            QTest::keyClick(&list,key);
            auto *expected=key==Qt::Key_End ? list.actions().last() : list.actions().first();
            QTRY_COMPARE(list.activeAction(),expected);
            QTRY_VERIFY(surface.contains(list.actionGeometry(expected)));
            QCOMPARE(list.actionAt(list.actionGeometry(expected).center()),expected);
        }
        QTest::keyClick(&list,Qt::Key_Escape);
        QTRY_VERIFY(!list.isVisible());
    }

    void recentFilesEmptyStateAndOpening()
    {
        auto *recent=w->findChild<QMenu *>("recentMenu");
        QVERIFY(recent);
        recent->popup(w->mapToGlobal(QPoint(25,40)));
        QTRY_VERIFY(recent->isVisible());
        QCOMPARE(recent->actions().size(),1);
        QVERIFY(!recent->actions().first()->isEnabled());
        recent->hide();
        const auto path=sandbox.filePath("notes & drafts.md");
        QFile note(path);
        QVERIFY(note.open(QIODevice::WriteOnly));
        note.write("# File menu");
        note.close();
        QSettings().setValue("recent",QStringList{path});
        recent->popup(w->mapToGlobal(QPoint(25,40)));
        QTRY_VERIFY(recent->isVisible());
        auto *first=recent->actions().first();
        QVERIFY(first->text().contains("&&"));
        QVERIFY(first->toolTip().endsWith("notes & drafts.md"));
        QVERIFY(QTest::qWaitForWindowExposed(recent));
        const auto row=recent->actionGeometry(first);
        // Move into the submenu like a pointer would. Qt can dismiss an
        // immediate stationary click as a repeat of the opening gesture.
        for (int i=1;i<=12 && recent->activeAction()!=first;++i)
            QTest::mouseMove(recent->windowHandle(),{row.left()+i*row.width()/24,row.center().y()});
        QCOMPARE(recent->activeAction(),first);
        QTest::mouseClick(recent,Qt::LeftButton,{},row.center());
        QTRY_COMPARE(editor->source(),"# File menu");
        QVERIFY(!recent->isVisible());
    }

    void menusFollowShortcutsAndModeChanges()
    {
        auto *menu=w->findChild<QMenu *>("moreMenu");
        QVERIFY(menu);
        const auto standard=menu->sizeHint().width();
        auto *quick=action("quick");
        quick->setShortcut(QKeySequence("Ctrl+Alt+Shift+F12"));
        QTest::mouseClick(button("moreButton"),Qt::LeftButton);
        QTRY_VERIFY(menu->isVisible());
        QVERIFY(menu->width()>standard);
        const auto assigned=quick->shortcut().toString(QKeySequence::NativeText);
        QVERIFY(menu->actionGeometry(quick).width() > menu->fontMetrics().horizontalAdvance(assigned+quick->text())+35);
        QTest::keyClick(menu,Qt::Key_Escape);
        QTRY_VERIFY(!menu->isVisible());
        quick->setShortcut({});
        QVERIFY(menu->sizeHint().width()<=standard);
        run("source");
        QVERIFY(action("source")->isChecked() && !action("edit")->isChecked());
        run("source");
        QVERIFY(!action("source")->isChecked() && action("edit")->isChecked());
        const bool wasDark=editor->writingStyle().colors.dark;
        run("theme");
        QCOMPARE(action("theme")->isChecked(),!wasDark);
        run("focus");
        QVERIFY(action("focus")->isChecked() && !action("panel")->isChecked());
        QTest::keyClick(editor,Qt::Key_Escape);
        QVERIFY(!action("focus")->isChecked() && action("panel")->isChecked());
    }

    void paragraphRhythmAndComposition()
    {
        const QString copy="\n# ADA AWD\nDADADADADA\n\nDAD\n\nDA";
        editor->load(copy);
        auto *paper=static_cast<PaperLayout *>(editor->document()->documentLayout());
        const auto style=editor->writingStyle();
        QCOMPARE(style.size,WritingStyle::DefaultSize);
        QVERIFY(style.headingSize(1)>style.headingSize(2));
        QVERIFY(style.headingSize(1)<style.size*1.7);
        const auto pitch=paper->rectFor(4).center().y()-paper->rectFor(2).center().y();
        QVERIFY(pitch>style.size*1.9 && pitch<style.size*2.45);
        QVERIFY(qAbs(pitch-(paper->rectFor(6).center().y()-paper->rectFor(4).center().y()))<.5);
        const auto compact=paper->rectFor(3).height();
        QVERIFY(compact>=8 && compact<style.size);
        run("source");
        QVERIFY(paper->rectFor(3).height()>style.size);
        QCOMPARE(editor->source(),copy);
        run("source");
        QCOMPARE(paper->rectFor(3).height(),compact);
        QTest::mouseClick(editor->viewport(),Qt::LeftButton,{},paper->rectFor(3).center().toPoint());
        QCOMPARE(editor->textCursor().blockNumber(),3);
        QInputMethodEvent compose("pin",{});
        QApplication::sendEvent(editor,&compose);
        QCOMPARE(editor->source(),copy);
        QVERIFY(paper->rectFor(3).height()>compact);
        QInputMethodEvent commit;
        commit.setCommitString("拼");
        QApplication::sendEvent(editor,&commit);
        QCOMPARE(editor->source(),QString(copy).replace("DADADADADA\n\n","DADADADADA\n拼\n"));
        editor->undo();
        QCOMPARE(editor->source(),copy);
        editor->moveCursor(QTextCursor::End);
        QTest::keyClick(editor,Qt::Key_Return);
        const auto caret=editor->cursorRect().center().y();
        QVERIFY(paper->rectFor(7).height()>style.size);
        QTest::keyClicks(editor,"next");
        QVERIFY(qAbs(editor->cursorRect().center().y()-caret)<=1);
        QCOMPARE(editor->source(),copy+"\nnext");
        run("larger");
        run("resetSize");
        QCOMPARE(editor->writingStyle().size,WritingStyle::DefaultSize);
    }

    void inputMethodPunctuation()
    {
        auto commit=[this](const QString &text) {
            QInputMethodEvent input;
            input.setCommitString(text);
            QApplication::sendEvent(editor,&input);
        };
        editor->load("- [ ] ");
        commit("（");
        QCOMPARE(editor->source(),"- [ ] （）");
        QCOMPARE(editor->textCursor().positionInBlock(),7);
        QInputMethodEvent compose("pin",{});
        QApplication::sendEvent(editor,&compose);
        QCOMPARE(editor->source(),"- [ ] （）");
        commit("拼");
        commit("）");
        QCOMPARE(editor->source(),"- [ ] （拼）");
        QVERIFY(editor->textCursor().atEnd());

        editor->load("书名");
        editor->selectAll();
        commit("《");
        QCOMPARE(editor->source(),"《书名》");
        QCOMPARE(editor->textCursor().selectedText(),"书名");
        editor->undo();
        QCOMPARE(editor->source(),"书名");
        QVERIFY(!editor->document()->isModified());

        editor->load("");
        commit("【完整】");
        QCOMPARE(editor->source(),"【完整】");
        editor->configure(editor->writingStyle(),{},true,false,false,false);
        commit("（");
        QCOMPARE(editor->source(),"【完整】（");
    }

    void gutterIsContextualAndMovementsPreserveBreaks()
    {
        const QString original="intro\n\n# A\n\nB\n\n\nC";
        editor->load(original);
        auto *paper=static_cast<PaperLayout *>(editor->document()->documentLayout());
        auto *page=editor->viewport();
        const auto first=editor->document()->findBlockByNumber(2).layout()->lineAt(0);
        const QPoint grip(10,qRound(paper->rectFor(2).top()+first.y()+first.height()/2));
        const QPoint destination(60,qRound(paper->rectFor(7).center().y()));
        const auto move=[page](QPoint p,Qt::MouseButtons buttons=Qt::NoButton) {
            QMouseEvent event(QEvent::MouseMove,p,page->mapToGlobal(p),Qt::NoButton,buttons,{});
            QApplication::sendEvent(page,&event);
        };
        const auto gutter=[page,grip] {return page->grab(QRect(0,grip.y()-14,23,28)).toImage();};
        move({80,grip.y()});
        const auto blank=gutter();
        move(grip);
        QCOMPARE(page->cursor().shape(),Qt::OpenHandCursor);
        QVERIFY(gutter()!=blank);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(page,&leave);
        QCOMPARE(gutter(),blank);
        move(grip);
        move({80,grip.y()});
        QCOMPARE(gutter(),blank);
        move({10,qRound(paper->rectFor(3).center().y())});
        QVERIFY(page->cursor().shape()!=Qt::OpenHandCursor);
        run("paragraph");
        move(grip);
        QCOMPARE(gutter(),blank);
        run("paragraph");
        for (const bool cancel : {true,false}) {
            move(grip);
            QTest::mousePress(page,Qt::LeftButton,{},grip);
            move(destination,Qt::LeftButton);
            if (cancel) QTest::keyClick(editor,Qt::Key_Escape);
            QTest::mouseRelease(page,Qt::LeftButton,{},destination);
            if (cancel) QCOMPARE(editor->source(),original);
        }
        QCOMPARE(editor->source(),"intro\n\nB\n\nC\n\n\n# A");
        editor->undo();
        QCOMPARE(editor->source(),original);
        QTextCursor cursor(editor->document()->findBlockByNumber(2));
        editor->setTextCursor(cursor);
        QTest::keyClick(editor,Qt::Key_Down,Qt::AltModifier);
        QCOMPARE(editor->source(),"intro\n\nB\n\n# A\n\n\nC");
        QTest::keyClick(editor,Qt::Key_Up,Qt::AltModifier);
        QCOMPARE(editor->source(),original);
    }

    void tabsHistoryAndClose()
    {
        QVERIFY(editor->source().isEmpty());
        QCOMPARE(tabs->count(),1);
        auto *first=editor->document();
        auto *add=button("newTab");
        QVERIFY(add && add->isVisible());
        QTest::mouseClick(add,Qt::LeftButton);
        QCOMPARE(tabs->count(),2);
        auto *second=editor->document();
        QVERIFY(first!=second);
        editor->insertPlainText("next");
        run("new");
        auto *third=editor->document();
        tabs->moveTab(2,0);
        QCOMPARE(editor->document(),third);
        QTest::keySequence(editor,action("back")->shortcut());
        QCOMPARE(editor->document(),second);
        QTest::mouseClick(button("back"),Qt::LeftButton);
        QCOMPARE(editor->document(),first);
        QVERIFY(!action("back")->isEnabled());
        run("forward");
        QCOMPARE(editor->document(),second);
        QCOMPARE(editor->source(),"next");
        run("forward");
        QCOMPARE(editor->document(),third);
        QVERIFY(!action("forward")->isEnabled());
        // A close on a dirty background tab must never steal the active tab.
        answer("dialogCancel");
        QTest::mouseClick(tabs,Qt::MiddleButton,{},tabs->tabRect(2).center());
        QCOMPARE(tabs->count(),3);
        QCOMPARE(editor->document(),third);
        answer("dialogDiscard");
        QTest::mouseClick(tabs->tabButton(2,QTabBar::RightSide),Qt::LeftButton);
        QCOMPARE(tabs->count(),2);
        QCOMPARE(editor->document(),third);
        run("back");
        QCOMPARE(editor->document(),first);
        QTest::mouseClick(tabs,Qt::MiddleButton,{},tabs->tabRect(0).center());
        QCOMPARE(tabs->count(),1);
        QCOMPARE(editor->document(),first);
        QVERIFY(!action("back")->isEnabled());
        QVERIFY(!action("forward")->isEnabled());
    }

    void overflowKeepsCurrentTabAccessible()
    {
        w->resize(625,510);
        for (int i=0;i<8;++i) run("new");
        auto *clip=w->findChild<QWidget *>("tabViewport");
        auto *all=button("allTabs");
        QVERIFY(clip && all);
        QTRY_VERIFY(all->isVisible());
        auto fullyVisible=[&] {
            const auto rect=tabs->tabRect(tabs->currentIndex()).translated(tabs->pos());
            return clip->rect().contains(rect);
        };
        QTRY_VERIFY(fullyVisible());
        tabs->setCurrentIndex(0);
        QTRY_VERIFY(fullyVisible());
        const auto completeTabs=[&]{
            for (int i=0;i<tabs->count();++i) {
                const auto rect=tabs->tabRect(i).translated(tabs->pos());
                if (clip->rect().intersects(rect) && !clip->rect().contains(rect)) return false;
            }
            return true;
        };
        const auto wheel=[&](int amount) {
            const QPoint local=clip->rect().center()-tabs->pos();
            QWheelEvent evt(local,tabs->mapToGlobal(local),{},QPoint(0,amount),Qt::NoButton,
                            Qt::NoModifier,Qt::NoScrollPhase,false);
            QApplication::sendEvent(tabs,&evt);
        };
        QVERIFY(completeTabs());
        wheel(-120);
        QCOMPARE(tabs->x(),-tabs->tabRect(0).width());
        QCOMPARE(tabs->currentIndex(),0);
        QVERIFY(completeTabs());
        wheel(120);
        QCOMPARE(tabs->x(),0);
        for (int width : {480,519,520,554,555,600,645,700,749,750,847,848,1024,1100,1296,625}) {
            w->resize(width,510);
            QCoreApplication::processEvents();
            QVERIFY2(completeTabs(),qPrintable(QString::number(width)));
            QVERIFY2(fullyVisible(),qPrintable(QString::number(width)));
            QCOMPARE(w->width(),width);
            QVERIFY(clip->width()>=102);
            if (width==645) QVERIFY(clip->width()>=tabs->tabRect(0).width()*2);
            QVERIFY(all->parentWidget()->rect().contains(all->geometry()));
            QCOMPARE(all->text(),QString::number(tabs->count()));
            QCOMPARE(all->toolButtonStyle(),Qt::ToolButtonTextBesideIcon);
        }
        QTest::mouseClick(all,Qt::LeftButton);
        auto *list=w->findChild<Dialog *>("tabList");
        QTRY_VERIFY(list && list->isVisible());
        auto *rows=list->findChild<QListWidget *>("openTabs");
        QVERIFY(rows);
        QCOMPARE(rows->count(),tabs->count());
        QCOMPARE(rows->currentRow(),0);
        rows->scrollToItem(rows->item(8));
        QTest::mouseClick(rows->viewport(),Qt::LeftButton,{},rows->visualItemRect(rows->item(8)).center());
        QVERIFY(!list->isVisible());
        QCOMPARE(tabs->currentIndex(),8);
        QTRY_VERIFY(fullyVisible());
        while (tabs->count()>1) run("close");
        QTRY_VERIFY(!all->isVisible());
        QVERIFY(fullyVisible());

        w->resize(600,440);
        // A native title bar leaves room for one more tab on Linux and macOS.
        for (const auto &topic : {QString("录音"),QString("旅行"),QString("随笔")}) {
            QFile file(sandbox.filePath(topic+"-写在十二月最后一场雨之前的备忘录.md"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("notes");
            file.close();
            QVERIFY(w->openPath(file.fileName()));
            QTRY_VERIFY(fullyVisible());
        }
        QVERIFY(all->isVisible());
#ifdef Q_OS_WIN
        QVERIFY(button("saveButton")->mapTo(w.get(),QPoint()).x()-all->mapTo(w.get(),QPoint()).x()-all->width()>=32);
#endif
        w->resize(1230,800);
        QTRY_VERIFY(fullyVisible());
    }

    void sectionButtonDoesNotCoverViewControls()
    {
        const QString source="# A\n\n正文\n\n## "+QString("中文与 English 的长标题 ").repeated(12);
        editor->insertPlainText(source);
        auto *section=button("sectionJump");
        auto *mode=button("mode0");
        QTRY_VERIFY(section->isVisible() && outline->count()==2);
        const auto separated=[&] {
            return section->geometry().right()<mode->geometry().left();
        };
        editor->jumpTo(0);
        QCoreApplication::processEvents();
        QVERIFY(separated());
        // An immediate click must still reach the mode button before the next
        // event loop iteration lays out newly visible or wider controls.
        editor->jumpTo(source.indexOf("##"));
        QCOMPARE(outline->currentRow(),1);
        QVERIFY(separated());
        w->resize(480,340);
        QCoreApplication::processEvents();
        QCOMPARE(section->toolButtonStyle(),Qt::ToolButtonIconOnly);
        QVERIFY(separated());
        w->resize(1220,340);
        QCOMPARE(section->toolButtonStyle(),Qt::ToolButtonTextBesideIcon);
        QVERIFY(separated());
    }

    void keepSearchWhenWindowHides()
    {
        editor->insertPlainText("one two three");
        editor->jumpTo(0);
        run("find");
        auto *query=w->findChild<QLineEdit *>("query");
        QVERIFY(query);
        query->setText("two");
        QTRY_COMPARE(editor->textCursor().selectedText(),"two");
        w->hide();
        QCOMPARE(editor->textCursor().selectedText(),"two");
        w->show();
        QTRY_VERIFY(query->isVisible());
        QCOMPARE(editor->textCursor().selectedText(),"two");
        // Destruction with a match must not send cursor signals to the window.
        QSignalSpy moved(editor,&QTextEdit::cursorPositionChanged);
        w.reset();
        QCOMPARE(moved.count(),0);
    }

    void narrowWindowControls()
    {
        for (int i=0; i<7; ++i) run("new");
        editor->insertPlainText(chapters());
        const auto before=editor->source();
        run("toolbar");
        run("replace");
        auto *query=w->findChild<QLineEdit *>("query");
        auto *replace=w->findChild<QLineEdit *>("replacement");
        QVERIFY(query && replace);
        query->setText("码头");
        replace->setText("渡口");
        QTRY_VERIFY(query->hasFocus());
        const auto selection=editor->textCursor();
        QVERIFY(selection.hasSelection());
        for (const int width : {600,555,520,480,848,1220,480}) {
            w->resize(width,340);
            QCoreApplication::processEvents();
            QCOMPARE(w->size(),QSize(width,340));
            QVERIFY(query->hasFocus());
            QCOMPARE(editor->textCursor().anchor(),selection.anchor());
            QCOMPARE(editor->textCursor().position(),selection.position());
            QCOMPARE(button("saveButton")->isVisible(),width>=520);
            QCOMPARE(button("findButton")->isVisible(),width>=555);
            QVERIFY(button("moreButton")->isVisible());
            QVERIFY(editor->viewport()->height()>=105);
            for (const auto *field : {query,replace}) {
                QVERIFY(field->isVisible());
                QVERIFY(field->width()>=104);
            }
            for (auto name : {"topbar","toolbar","searchbar","statusbar"}) {
                auto *bar=w->findChild<QWidget *>(name);
                QVERIFY(bar && bar->isVisible());
                const QRect bounds(bar->mapTo(w.get(),QPoint()),bar->size());
                QVERIFY2(w->rect().contains(bounds),name);
                QList<QRect> occupied;
                for (auto *b : bar->findChildren<QToolButton *>()) {
                    if (!b->isVisible() || b->window()!=w.get() || tabs->isAncestorOf(b)) continue;
                    const QRect area(b->mapTo(w.get(),QPoint()),b->size());
                    const auto detail=QString("%1 %2 %3: %4+%5").arg(width).arg(name,b->toolTip())
                                      .arg(area.x()).arg(area.width());
                    QVERIFY2(bounds.contains(area),qPrintable(detail));
                    for (const auto &other : occupied)
                        QVERIFY2(!area.intersects(other),qPrintable(detail));
                    occupied << area;
                }
            }
        }
        QCOMPARE(editor->source(),before);
        QTest::mouseClick(button("replaceOne"),Qt::LeftButton);
        QVERIFY(editor->source().contains("在渡口"));
        QTest::mouseClick(button("closeSearch"),Qt::LeftButton);
        run("toolbar");
        w->resize(1200,720);
        QTRY_VERIFY(button("findButton")->isVisible());
        QTRY_VERIFY(button("saveButton")->isVisible());
    }

    void previewSelectionFollowsItsTab()
    {
        editor->insertPlainText("tea on a cloudy morning");
        run("preview");
        auto c=preview->document()->find("cloudy");
        QVERIFY(!c.isNull());
        preview->setTextCursor(c);
        run("new");
        editor->insertPlainText("a different paragraph of similar length");
        run("preview");
        QVERIFY(!preview->textCursor().hasSelection());
        preview->setTextCursor(preview->document()->find("paragraph"));
        run("prevTab");
        QCOMPARE(preview->textCursor().selectedText(),"cloudy");
        run("nextTab");
        QCOMPARE(preview->textCursor().selectedText(),"paragraph");
    }

    void zoomKeepsReadingPosition()
    {
        editor->load(chapters());
        auto *bar=editor->verticalScrollBar();
        auto *paper=static_cast<PaperLayout *>(editor->document()->documentLayout());
        QTRY_VERIFY(bar->maximum()>1200);
        bar->setValue(bar->maximum()/2);
        const int row=paper->lineAt(bar->value());
        for (int i=0;i<6;++i) run("larger");
        QTRY_VERIFY(qAbs(row-paper->lineAt(bar->value()))<=1);
        w->resize(850,650);
        QTRY_VERIFY(qAbs(row-paper->lineAt(bar->value()))<=1);
        run("panel");
        QTRY_VERIFY(qAbs(row-paper->lineAt(bar->value()))<=1);
        run("resetSize");
        QTRY_VERIFY(qAbs(row-paper->lineAt(bar->value()))<=1);
        bar->setValue(bar->maximum());
        run("larger");
        QCOMPARE(bar->value(),bar->maximum());
    }

    void editingShortcutsStayInEditor()
    {
        const QString initial="lighthouse morning";
        editor->load(initial);
        run("find");
        auto *q=w->findChild<QLineEdit *>("query");
        QVERIFY(q && q->hasFocus());
        q->setText("morning");
        QTest::keyClick(q,Qt::Key_B,Qt::ControlModifier);
        QCOMPARE(editor->source(),initial);
        QVERIFY(q->hasFocus());
        QTest::keyClick(q,Qt::Key_Escape);
        QTRY_VERIFY(editor->hasFocus());
        run("source");
        QVERIFY(!editor->isVisual());
        run("preview");
        QVERIFY(preview->isVisible() && preview->hasFocus());
        QVERIFY(!action("bold")->isEnabled());
        QTest::keyClick(preview,Qt::Key_B,Qt::ControlModifier);
        QTest::keySequence(preview,action("replace")->shortcut());
        QVERIFY(!editor->isVisible());
        run("find");
        q->setText("morning");
        QCOMPARE(preview->textCursor().selectedText(),"morning");
        QTest::keyClick(q,Qt::Key_Escape);
        QVERIFY(preview->hasFocus());
        QTest::keyClick(preview,Qt::Key_Escape);
        QVERIFY(!editor->isVisual() && editor->hasFocus());
        QCOMPARE(editor->source(),initial);
        editor->selectAll();
        QTest::keyClick(editor,Qt::Key_B,Qt::ControlModifier);
        QCOMPARE(editor->source(),"**"+initial+"**");
        editor->undo();
        run("assistant");
        auto *prompt=w->findChild<QPlainTextEdit *>("assistantPrompt");
        QVERIFY(prompt && prompt->isVisible());
        prompt->setFocus();
        QTest::keyClick(prompt,Qt::Key_I,Qt::ControlModifier);
        QCOMPARE(editor->source(),initial);
        QTest::keyClick(prompt,Qt::Key_Escape);
        QVERIFY(!prompt->isVisible());
        QVERIFY(editor->hasFocus());
    }

    void sidebarResizeAndOverlay()
    {
        auto *side=w->findChild<QWidget *>("sidebar");
        auto *grip=w->findChild<QWidget *>("sideGrip");
        QVERIFY(side && side->isVisible() && grip && grip->isVisible());
        const int initial=side->width();
        QTest::mousePress(grip,Qt::LeftButton,{},QPoint(3,70));
        QTest::mouseMove(grip,QPoint(67,70));
        QTest::mouseRelease(grip,Qt::LeftButton,{},QPoint(3,70));
        QCOMPARE(side->width(),initial+64);
        QCOMPARE(QSettings().value("sideWidth").toInt(),side->width());
        QTest::mouseDClick(grip,Qt::LeftButton,{},QPoint(3,70));
        QCOMPARE(side->width(),initial);
        editor->load(chapters());
        w->resize(660,505);
        QTRY_VERIFY(!side->isVisible());
        QTRY_COMPARE(editor->width(),w->width());
        const int width=editor->width();
        run("outline");
        QTRY_COMPARE(outline->count(),22);
        QVERIFY(!tree->isVisible() && outline->isVisible());
        QCOMPARE(editor->width(),width);
        const auto rect=outline->visualItemRect(outline->item(3));
        QTest::mouseClick(outline->viewport(),Qt::LeftButton,{},rect.center());
        QVERIFY(!side->isVisible());
        QVERIFY(editor->hasFocus());
        QCOMPARE(editor->textCursor().block().text(),"## 第 4 章");
        QTest::mouseClick(button("panelButton"),Qt::LeftButton);
        QVERIFY(side->isVisible());
        QVERIFY(outline->hasFocus());
        QTest::keyClick(outline,Qt::Key_Escape);
        QVERIFY(!side->isVisible());
        editor->selectAll();
        auto *shade=w->findChild<QWidget *>("overlayShade");
        run("files");
        QVERIFY(side->isVisible());
        QVERIFY(shade && shade->isVisible());
        QCOMPARE(w->childAt(shade->mapTo(w.get(),QPoint(400,90))),shade);
        QTest::mouseClick(shade,Qt::LeftButton,{},QPoint(400,90));
        QVERIFY(editor->hasFocus() && editor->textCursor().hasSelection());
        QVERIFY(!side->isVisible() && !shade->isVisible());
        run("files");
        run("new");
        QVERIFY(!shade->isVisible() && editor->hasFocus() && editor->source().isEmpty());
        QVERIFY(!side->isVisible());
        w->resize(1190,720);
        QTRY_VERIFY(side->isVisible());
        QCOMPARE(side->width(),initial);
    }

    void firstLineKeepsItsMargin()
    {
        editor->load(chapters(30));
        editor->moveCursor(QTextCursor::End);
        QVERIFY(editor->verticalScrollBar()->value()>0);
        editor->moveCursor(QTextCursor::Start);
        run("split");
        QTRY_VERIFY(preview->sourceAnchors().size()>20);
        QCOMPARE(editor->verticalScrollBar()->value(),0);
        QCOMPARE(preview->verticalScrollBar()->value(),0);
        QVERIFY(editor->cursorRect().top()>=20);
        editor->moveCursor(QTextCursor::End);
        QTest::keySequence(editor,QKeySequence::MoveToStartOfDocument);
        QVERIFY(editor->textCursor().atStart());
        QCOMPARE(editor->verticalScrollBar()->value(),0);
        run("edit");
        QCOMPARE(editor->verticalScrollBar()->value(),0);
    }

    void splitSyncAndPreviewRoundTrip()
    {
        // Give the last measured heading a full screen of following content
        // in both panes. The final half-page clamps to the scrollbar maximum.
        editor->load(chapters(30));
        run("split");
        QTRY_VERIFY(preview->sourceAnchors().size()>30);
        auto *sourceBar=editor->verticalScrollBar();
        auto *readingBar=preview->verticalScrollBar();
        const auto &anchors=preview->sourceAnchors();
        auto *paper=static_cast<PaperLayout *>(editor->document()->documentLayout());
        auto check=[&](int i) {
            const auto heading=editor->headings().at(i);
            const auto line=editor->document()->findBlock(heading.position).blockNumber();
            int y=-1;
            for (const auto &anchor:anchors)
                if (anchor.line==line) y=anchor.top;
            QVERIFY(y>0 && y<readingBar->maximum());
            const int top=qRound(paper->rectFor(line).top());
            QVERIFY(top<sourceBar->maximum());
            sourceBar->setValue(top);
            QCOMPARE(readingBar->value(),y);
            readingBar->setValue(0);
            QCOMPARE(sourceBar->value(),0);
            readingBar->setValue(y);
            QCOMPARE(sourceBar->value(),top);
        };
        check(4);
        check(9);
        check(15);
        readingBar->setValue(readingBar->maximum());
        QCOMPARE(sourceBar->value(),sourceBar->maximum());
        run("preview");
        preview->scrollToHeading(9);
        QTest::keyClick(preview,Qt::Key_Escape);
        QVERIFY(preview->isVisible() && editor->isVisible());
        const auto line=editor->document()->findBlock(editor->headings()[9].position).blockNumber();
        QVERIFY(qAbs(paper->rectFor(line).top()-sourceBar->value())<60);
        sourceBar->setValue(sourceBar->maximum());
        QCOMPARE(readingBar->value(),readingBar->maximum());
    }

    void previewMeasuresAfterSplitterOpens()
    {
        // On first split, a hidden pane can still be zero pixels wide when
        // the document is composed. Cached illustrations must expand later.
        MarkdownPreview pane;
        QImage asset(480,120,QImage::Format_RGB32);
        asset.fill(Qt::blue);
        QVERIFY(asset.save(sandbox.filePath("width.png")));
        pane.resize(0,320);
        pane.show();
        pane.display("![sample](width.png)",sandbox.path(),editor->writingStyle(),Resolve::LocalImages);
        auto imageWidth=[&] {
            for (auto b=pane.document()->begin();b.isValid();b=b.next())
                for (auto it=b.begin();!it.atEnd();++it) {
                    const auto fmt=it.fragment().charFormat();
                    if (fmt.hasProperty(QTextFormat::ImageWidth)) return fmt.doubleProperty(QTextFormat::ImageWidth);
                }
            return 0.;
        };
        QVERIFY(imageWidth()>0 && imageWidth()<100);
        pane.resize(400,320);
        QTRY_VERIFY_WITH_TIMEOUT(imageWidth()>350,1000);
        pane.resize(240,320);
        QTRY_VERIFY_WITH_TIMEOUT(imageWidth()<=240 && imageWidth()>190,1000);
    }

    void previewRespectsWritingWidth()
    {
        editor->load("# Chapter\n\nThe first paragraph.");
        QSettings().setValue("width",520);
        run("theme");
        run("preview");
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(preview->viewport()->width()-520)<=12,1000);
        QCOMPARE(preview->geometry().center().x(),preview->parentWidget()->rect().center().x());
        QSettings().setValue("width",640);
        run("theme");
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(preview->viewport()->width()-640)<=12,1000);
        QCOMPARE(preview->geometry().center().x(),preview->parentWidget()->rect().center().x());
    }

    void keepsReadingPositionAcrossViewChanges()
    {
        if (w->findChild<QWidget *>("sidebar")->isVisible()) run("panel");
        editor->load(samples::reading.repeated(7));
        w->resize(1120,810);
        QTRY_COMPARE(editor->width(),w->width());
        auto *paper=static_cast<PaperLayout *>(editor->document()->documentLayout());
        const int section=7;
        const int line=editor->document()->findBlock(editor->headings()[section].position).blockNumber();
        const auto headingInEditor=[&] { return qRound(paper->rectFor(line).top()); };
        const auto headingInPreview=[&] {
            for (const auto &anchor:preview->sourceAnchors())
                if (anchor.line==line) return anchor.top;
            return -10000;
        };
        auto *write=editor->verticalScrollBar(), *read=preview->verticalScrollBar();
        write->setValue(headingInEditor()-12);
        for (int round=0;round<2;++round) {
            run("preview");
            QTRY_COMPARE(preview->width(),w->width());
            QTest::qWait(150); // Include the delayed measurement of a previously hidden page.
            const auto error=headingInPreview()-read->value()-12;
            QVERIFY2(qAbs(error)<6,qPrintable(QString("Reading shifted %1 pixels").arg(error)));
            run("focus");
            QTest::qWait(150);
            const auto immersive=headingInPreview()-read->value()-12;
            QVERIFY2(qAbs(immersive)<12,qPrintable(QString("Focus shifted %1 pixels").arg(immersive)));
            run("focus");
            QTest::qWait(150);
            preview->scrollToHeading(section);
            w->resize(round ? 1120 : 670,810);
            QTest::qWait(150);
            const auto reflow=headingInPreview()-read->value()-12;
            QVERIFY2(qAbs(reflow)<12,qPrintable(QString("Reflow shifted %1 pixels").arg(reflow)));
            run("edit");
            QTRY_COMPARE(editor->width(),w->width());
            const auto back=headingInEditor()-write->value()-12;
            QVERIFY2(qAbs(back)<12,qPrintable(QString("Return shifted %1 pixels").arg(back)));
        }
    }

    void centeredPageAndEdgeScroll()
    {
        if (w->findChild<QWidget *>("sidebar")->isVisible()) run("panel");
        editor->load(samples::reading.repeated(5));
        editor->moveCursor(QTextCursor::Start);
        auto verifyEdge=[](QTextEdit *area) {
            auto *bar=area->verticalScrollBar();
            QVERIFY(bar->isVisible() && bar->maximum()>0);
            QCOMPARE(bar->mapTo(area,QPoint()).x()+bar->width(),area->width());
            QCOMPARE(bar->height(),area->height());
        };
        auto wheel=[](QTextEdit *area,Qt::KeyboardModifiers modifiers={}) {
            const QPoint position(8,area->height()/2);
            QVERIFY(position.x()<area->viewport()->geometry().left());
            QWheelEvent event(position,area->mapToGlobal(position),{},QPoint(0,-120),
                              Qt::NoButton,modifiers,Qt::NoScrollPhase,false);
            QApplication::sendEvent(area,&event);
        };
        for (const int width : {1120,810,626}) {
            w->resize(width,780);
            run("edit");
            QTRY_COMPARE(editor->width(),w->width());
            verifyEdge(editor);
            const auto column=editor->viewport()->geometry().adjusted(page::gutter,0,0,0);
            run("preview");
            QTRY_COMPARE(preview->viewport()->geometry(),column);
            verifyEdge(preview);
            QCOMPARE(preview->mapTo(w.get(),QPoint()).x()+preview->width(),w->width());
            QVERIFY(!preview->sourceAnchors().isEmpty());
            QTRY_VERIFY(qAbs(preview->sourceAnchors().first().top-page::verticalMargin(preview->height()))<=2);
            auto *bar=preview->verticalScrollBar();
            bar->setValue(0);
            const auto grip=QPoint(bar->width()-3,8);
            QCOMPARE(w->childAt(bar->mapTo(w.get(),grip)),bar);
            QTest::mousePress(bar,Qt::LeftButton,{},grip);
            QVERIFY(bar->isSliderDown());
            const auto down=grip+QPoint(0,60);
            QMouseEvent move(QEvent::MouseMove,down,bar->mapToGlobal(down),
                             Qt::NoButton,Qt::LeftButton,{});
            QApplication::sendEvent(bar,&move);
            QTest::mouseRelease(bar,Qt::LeftButton,{},down);
            QVERIFY(bar->value()>0);
            bar->setValue(0);
            wheel(preview);
            QVERIFY(bar->value()>0);
            bar->setValue(0);
        }
        const int original=editor->writingStyle().size;
        wheel(preview,Qt::ControlModifier);
        QCOMPARE(editor->writingStyle().size,original-1);
        w->resize(1190,780);
        run("split");
        QTRY_VERIFY(editor->width()>300 && preview->width()>300);
        verifyEdge(editor);
        verifyEdge(preview);
        const auto *paper=static_cast<PaperLayout *>(editor->document()->documentLayout());
        QVERIFY(qAbs(preview->sourceAnchors().first().top-paper->rectFor(0).top())<=2);
        run("focus");
        verifyEdge(preview);
        run("focus");
        run("edit");
        QTRY_COMPARE(editor->width(),w->width());
        editor->verticalScrollBar()->setValue(0);
        wheel(editor);
        QVERIFY(editor->verticalScrollBar()->value()>0);
    }

    void findReplaceAndCancel()
    {
        editor->load("one two one three\n\n"+QString("another line\n").repeated(65)+"tail");
        auto c=editor->textCursor();
        c.setPosition(4);
        c.setPosition(7,QTextCursor::KeepAnchor);
        editor->setTextCursor(c);
        run("replace");
        auto *query=w->findChild<QLineEdit *>("query");
        auto *replace=w->findChild<QLineEdit *>("replacement");
        QVERIFY(query && replace && query->hasFocus());
        QCOMPARE(query->text(),"two");
        QTest::keyClick(query,Qt::Key_Tab);
        QVERIFY(replace->hasFocus());
        QTest::keyClick(replace,Qt::Key_Backtab,Qt::ShiftModifier);
        QVERIFY(query->hasFocus());
        query->setText("tail");
        QVERIFY(editor->verticalScrollBar()->value()>0);
        query->setText("absent");
        QTest::keyClick(query,Qt::Key_Escape);
        QVERIFY(editor->hasFocus());
        QCOMPARE(editor->textCursor().selectedText(),"two");
        QCOMPARE(editor->verticalScrollBar()->value(),0);
        editor->moveCursor(QTextCursor::Start);
        run("find");
        query->setText("one");
        QCOMPARE(editor->textCursor().selectionStart(),0);
        QTest::keyClick(query,Qt::Key_F3);
        QCOMPARE(editor->textCursor().selectionStart(),8);
        QTest::keyClick(query,Qt::Key_F3,Qt::ShiftModifier);
        QCOMPARE(editor->textCursor().selectionStart(),0);
        QTest::keyClick(query,Qt::Key_Escape);
        QVERIFY(!editor->document()->isModified());
    }

    void outlineKeepsKeyboardNavigation()
    {
        editor->load(chapters(80));
        run("outline");
        QTRY_COMPARE(outline->count(),80);
        auto *entry=outline->item(48);
        outline->setCurrentRow(48);
        outline->scrollToItem(entry,QAbstractItemView::PositionAtCenter);
        const int scroll=outline->verticalScrollBar()->value();
        QVERIFY(scroll>0);
        QTextCursor c(editor->document());
        c.movePosition(QTextCursor::EndOfBlock);
        c.movePosition(QTextCursor::NextBlock);
        c.insertText("文字");
        QTest::qWait(190);
        QCOMPARE(outline->currentRow(),48);
        QCOMPARE(outline->item(48),entry);
        QCOMPARE(outline->verticalScrollBar()->value(),scroll);
        QTest::keyClick(outline,Qt::Key_Return);
        QCOMPARE(editor->textCursor().block().text(),"## 第 49 章");
        QVERIFY(editor->hasFocus());
        run("preview");
        run("outline");
        outline->setCurrentRow(45);
        QTest::keyClick(outline,Qt::Key_Return);
        QVERIFY(preview->hasFocus());
        QCOMPARE(outline->currentRow(),45);
        const auto pos=preview->headingPositions().at(45);
        const auto block=preview->document()->findBlock(pos);
        QCOMPARE(block.text(),"第 46 章");
        QVERIFY(preview->verticalScrollBar()->value()>0);
    }

    void dragDocumentKeepsSelection_data()
    {
        QTest::addColumn<QString>("fileName");
        QTest::addColumn<QString>("language");
        QTest::newRow("markdown") << QString("dropped.md") << QString();
        QTest::newRow("source") << QString("main.go") << QString("go");
        QTest::newRow("extensionless") << QString("Dockerfile") << QString("plaintext");
    }

    void dragDocumentKeepsSelection()
    {
        QFETCH(QString,fileName);
        QFETCH(QString,language);
        const auto path=sandbox.filePath(fileName);
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("dropped");
        file.close();
        editor->insertPlainText("keep this selection");
        editor->selectAll();
        const auto *first=editor->document();
        QMimeData data;
        data.setUrls({QUrl::fromLocalFile(path)});
        QDragEnterEvent enter({45,100},Qt::CopyAction|Qt::MoveAction,&data,Qt::LeftButton,{});
        QApplication::sendEvent(editor->viewport(),&enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop({45.,100.},Qt::CopyAction|Qt::MoveAction,&data,Qt::LeftButton,{});
        QApplication::sendEvent(editor->viewport(),&drop);
        QVERIFY(drop.isAccepted());
        QCOMPARE(drop.dropAction(),Qt::CopyAction);
        QCOMPARE(editor->source(),"dropped");
        QCOMPARE(editor->fileLanguage(),language);
        run("back");
        QCOMPARE(editor->document(),first);
        QCOMPARE(editor->textCursor().selectedText(),"keep this selection");
    }

    void readOnlyRejectsDroppedImages()
    {
        const auto path=sandbox.filePath("readonly.png");
        QImage sample(8,8,QImage::Format_ARGB32);
        sample.fill(Qt::blue);
        QVERIFY(sample.save(path));
        editor->insertPlainText("keep this passage");
        editor->selectAll();
        run("preview");
        QMimeData data;
        data.setUrls({QUrl::fromLocalFile(path)});
        QDragEnterEvent enter({45,100},Qt::CopyAction,&data,Qt::LeftButton,{});
        QApplication::sendEvent(w.get(),&enter);
        QVERIFY(!enter.isAccepted());
        QVERIFY(preview->isVisible());
        QCOMPARE(editor->source(),"keep this passage");
        QCOMPARE(editor->textCursor().selectedText(),"keep this passage");
    }

    void linkEditsPreserveMarkup_data()
    {
        QTest::addColumn<QString>("original");
        QTest::addColumn<QString>("label");
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("expected");
        const auto unchanged=[](const char *name,const QString &source) {
            QTest::newRow(name)<<source<<QString{}<<QString{}<<source;
        };
        unchanged("title","[例](doc.md \"说明\")");
        unchanged("autolink","<https://example.org/a>");
        unchanged("wiki","[[笔记|笔记]]");
        QTest::newRow("autolink-label")<<QString("<https://example.org/a(b)>")
            <<QString("示例")<<QString{}<<QString("[示例](<https://example.org/a(b)>)");
        QTest::newRow("label")<<QString("[例](guide\\(1\\).md  \"标题\")")
            <<QString("新[例]")<<QString{}<<QString("[新\\[例\\]](guide\\(1\\).md  \"标题\")");
        QTest::newRow("angle-url")<<QString("[a\\*b](<old name.md>\t'说明')")
            <<QString{}<<QString("new (v2).md")<<QString("[a\\*b](<new (v2).md>\t'说明')");
        QTest::newRow("escaped-url")<<QString("[](file\\(1\\).md \"a ) title\")")
            <<QString{}<<QString("next(2).md")<<QString("[](next\\(2\\).md \"a ) title\")");
        QTest::newRow("both")<<QString("[旧](a(b c).md \"说明\")")
            <<QString("新")<<QString("new file.md")<<QString("[新](new%20file.md \"说明\")");
    }

    void linkEditsPreserveMarkup()
    {
        QFETCH(QString,original);
        QFETCH(QString,label);
        QFETCH(QString,url);
        QFETCH(QString,expected);
        const QString prefix="前言\n正文 ";
        const auto source=prefix+original+"。";
        editor->load(source);
        auto cursor=editor->textCursor();
        cursor.setPosition(prefix.size()+2);
        editor->setTextCursor(cursor);
        const auto revision=editor->document()->revision();
        editLink([&](QLineEdit *text,QLineEdit *address) {
            if (!label.isNull()) text->setText(label);
            if (!url.isNull()) address->setText(url);
        });
        QCOMPARE(editor->source(),prefix+expected+"。");
        if (original==expected) {
            QCOMPARE(editor->document()->revision(),revision);
            QVERIFY(!editor->document()->isModified());
            QVERIFY(!editor->document()->isUndoAvailable());
            QCOMPARE(editor->textCursor().position(),cursor.position());
        } else {
            editor->undo();
            QCOMPARE(editor->source(),source);
        }
    }

    void linkEditsIgnoreStaleContent()
    {
        editor->load("[old](one.md)");
        editLink([this](QLineEdit *,QLineEdit *address) {
            address->setText("two.md");
            editor->selectAll();
            editor->insertPlainText("replacement");
        });
        QCOMPARE(editor->source(),"replacement");
        editor->undo();
        QCOMPARE(editor->source(),"[old](one.md)");
    }

    void pasteUsesWritingContext()
    {
        if (QGuiApplication::platformName()!="offscreen")
            QSKIP("This test requires an isolated clipboard");
        const QString url="https://example.org/hello";
        QApplication::clipboard()->setText(url);
        editor->insertPlainText("reading list");
        editor->selectAll();
        QTest::keyClick(editor,Qt::Key_V,Qt::ControlModifier);
        QCOMPARE(editor->source(),"[reading list]("+url+")");
        editor->selectAll();
        QTest::keyClick(editor,Qt::Key_V,Qt::ControlModifier|Qt::ShiftModifier);
        QCOMPARE(editor->source(),url);
        editor->load("接口[0]\\返回]");
        editor->selectAll();
        editor->paste();
        QCOMPARE(editor->source(),"[接口\\[0\\]\\\\返回\\]]("+url+")");
        const auto links=inlineSpans(editor->source());
        QCOMPARE(links.size(),1);
        QCOMPARE(links.first().target,url);
        editor->load("here: `link`");
        editor->moveCursor(QTextCursor::End);
        editor->moveCursor(QTextCursor::Left);
        editor->paste();
        QCOMPARE(editor->source(),"here: `link"+url+"`");
        editor->load("```text\n\n```");
        editor->moveCursor(QTextCursor::NextBlock);
        editor->paste();
        QCOMPARE(editor->source(),"```text\n"+url+"\n```");
        run("source");
        editor->load("url");
        editor->selectAll();
        editor->paste();
        QCOMPARE(editor->source(),url);
        run("edit");
        editor->load("");
        editor->paste();
        QCOMPARE(editor->source(),"<"+url+">");

        const auto article=url+"\n\n"+QString("测试段落，含有空格 和标点。\n").repeated(80);
        QApplication::clipboard()->setText(article);
        editor->selectAll();
        editor->paste();
        QCOMPARE(editor->source(),article);
        QApplication::clipboard()->setText(url);
        editor->moveCursor(QTextCursor::Start,QTextCursor::KeepAnchor);
        editor->paste();
        QCOMPARE(editor->source(),url);
        editor->undo();
        QCOMPARE(editor->source(),article);
    }

    void cancelCloseDefersAutosave()
    {
        const auto path=sandbox.filePath("delayed.md");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("original");
        file.close();
        QVERIFY(w->openPath(path));
        run("autosave");
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText(" changed");
        QByteArray pending;
        QTimer::singleShot(1950,&file,[&file,&pending] {
            if (file.open(QIODevice::ReadOnly)) {
                pending=file.readAll();
                file.close();
            }
            if (auto *dialog=QApplication::activeModalWidget()) dialog->close();
        });
        run("close");
        QCOMPARE(pending,QByteArray("original"));
        QCOMPARE(editor->source(),"original changed");
        QTRY_VERIFY_WITH_TIMEOUT(!editor->document()->isModified(),5500);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(),QByteArray("original changed"));
    }

    void undoHistorySurvivesOpeningFiles()
    {
        editor->insertPlainText("recover this");
        editor->undo();
        QVERIFY(editor->document()->isEmpty());
        QVERIFY(editor->document()->isRedoAvailable());
        const auto first=editor->document();
        const auto path=sandbox.filePath("untouched.md");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("document");
        f.close();
        QVERIFY(w->openPath(path));
        QCOMPARE(tabs->count(),2);
        run("back");
        QCOMPARE(editor->document(),first);
        editor->redo();
        QCOMPARE(editor->source(),"recover this");
        auto *close=tabs->tabButton(0,QTabBar::RightSide);
        QVERIFY(close->property("dirty").toBool());
        const int width=tabs->tabRect(0).width();
        editor->undo();
        QVERIFY(!close->property("dirty").toBool());
        QCOMPARE(tabs->tabRect(0).width(),width);
    }

    void bubbleAndFocusMode()
    {
        editor->load("a short line of text");
        editor->selectAll();
        auto *bubble=w->findChild<QWidget *>("bubble");
        QVERIFY(bubble && bubble->isVisible());
        QVERIFY(editor->viewport()->rect().contains(bubble->geometry()));
        QVERIFY(!bubble->geometry().intersects(editor->cursorRect()));
        run("focus");
        QVERIFY(!bubble->isVisible());
        QVERIFY(!tabs->isVisible());
        auto *exit=button("exitFocus");
        QVERIFY(exit && !exit->isVisible());
        QTRY_COMPARE(editor->width(),w->width());
        QVERIFY(editor->hasMouseTracking());
        auto move=[](QWidget *target,QPoint local,Qt::MouseButtons held={}) {
            QMouseEvent event(QEvent::MouseMove,local,target->mapToGlobal(local),Qt::NoButton,held,{});
            QApplication::sendEvent(target,&event);
        };
        const auto corner=QPoint(editor->width()-32,22);
        move(editor,corner,Qt::LeftButton);
        QVERIFY(!exit->isVisible());
        move(editor,corner);
        QVERIFY(exit->isVisible());
        QVERIFY(exit->geometry().contains(exit->parentWidget()->mapFromGlobal(editor->mapToGlobal(corner))));
        QVERIFY(exit->geometry().right()<exit->parentWidget()->width()-editor->verticalScrollBar()->width());
        move(editor->viewport(),QPoint(11,110));
        QVERIFY(!exit->isVisible());
        move(editor,corner);
        QVERIFY(exit->isVisible());
        QTest::mouseClick(exit,Qt::LeftButton);
        QVERIFY(tabs->isVisible());
        QTRY_VERIFY(bubble->isVisible());
        QTest::keyClick(editor,Qt::Key_Escape);
        QVERIFY(!editor->textCursor().hasSelection());
        QVERIFY(!bubble->isVisible());
        run("find");
        QVERIFY(w->findChild<QLineEdit *>("query")->isVisible());
        run("focus");
        QVERIFY(!w->findChild<QLineEdit *>("query")->isVisible());
        QVERIFY(editor->hasFocus());
        QTest::keyClick(editor,Qt::Key_Escape);
        QVERIFY(tabs->isVisible());
        run("preview");
        run("focus");
        QVERIFY(!exit->isVisible());
        QTRY_COMPARE(preview->width(),w->width());
        QVERIFY(preview->hasMouseTracking());
        move(preview,QPoint(preview->width()-31,20));
        QVERIFY(exit->isVisible());
        QTest::keyClick(preview,Qt::Key_Down);
        QVERIFY(!exit->isVisible());
        QTest::keyClick(preview,Qt::Key_Escape);
        QVERIFY(tabs->isVisible() && preview->isVisible());
    }

    void writingEdges()
    {
        QTest::keyClicks(editor,"##");
        auto *layout=static_cast<PaperLayout *>(editor->document()->documentLayout());
        QCOMPARE(layout->visibleStart(0),0);
        QTest::keyClick(editor,Qt::Key_Backspace);
        QCOMPARE(editor->source(),"#");
        QTest::keyClicks(editor,"tag");
        QCOMPARE(editor->source(),"#tag");
        editor->load("");
        QTest::keyClicks(editor,"## ");
        QCOMPARE(layout->visibleStart(0),3);
        editor->load("start\n## heading");
        editor->moveCursor(QTextCursor::EndOfBlock);
        QTest::keyClick(editor,Qt::Key_Right);
        QCOMPARE(editor->textCursor().positionInBlock(),3);
        QTest::keyClick(editor,Qt::Key_Left);
        QCOMPARE(editor->textCursor().position(),5);
        QTest::keyClick(editor,Qt::Key_Right);
        QTest::keyClick(editor,Qt::Key_Backspace);
        QCOMPARE(editor->source(),"start\nheading");
        editor->undo();
        QCOMPARE(editor->source(),"start\n## heading");
        editor->load("## ");
        editor->moveCursor(QTextCursor::End);
        QTest::keyClick(editor,Qt::Key_Return);
        QCOMPARE(editor->source(),"");
        editor->load("    - [ ] a");
        editor->moveCursor(QTextCursor::End);
        QTest::keyClick(editor,Qt::Key_Home);
        QTest::keyClick(editor,Qt::Key_Backspace);
        QCOMPARE(editor->source(),"- [ ] a");
        QCOMPARE(editor->textCursor().position(),6);
        QTest::keyClick(editor,Qt::Key_Backspace);
        QCOMPARE(editor->source(),"a");
        editor->load("");
        QTest::keyClick(editor,Qt::Key_B,Qt::ControlModifier);
        QTest::keyClicks(editor,"good");
        QTest::keyClick(editor,Qt::Key_Return);
        QCOMPARE(editor->source(),"**good**\n");
        auto *paper=static_cast<PaperLayout *>(editor->document()->documentLayout());
        QCOMPARE(paper->rawBlock(),-1);
        editor->load("```cpp\nint a;\n```");
        editor->moveCursor(QTextCursor::NextBlock);
        QTest::keyClick(editor,Qt::Key_Return,Qt::ControlModifier);
        QCOMPARE(editor->source(),"```cpp\nint a;\n```\n");
        QCOMPARE(editor->textCursor().blockNumber(),3);
        editor->load("");
        run("source");
        QTest::keyClicks(editor,"/notes/path");
        QCOMPARE(editor->source(),"/notes/path");
        QVERIFY(!w->findChild<QDialog *>("insertMenu"));
    }

    void typedFences_data()
    {
        QTest::addColumn<QString>("indent");
        QTest::addColumn<QString>("fence");
        QTest::addColumn<bool>("visual");
        QTest::newRow("live") << QString() << QString(3,QChar(96)) << true;
        QTest::newRow("source") << QString() << QString("~~~") << false;
        QTest::newRow("indented") << QString("  ") << QString(3,QChar(96)) << true;
    }

    void typedFences()
    {
        QFETCH(QString,indent);
        QFETCH(QString,fence);
        QFETCH(bool,visual);
        if (!visual) run("source");
        const QString opening=indent+fence+"cpp";
        QTest::keyClicks(editor,opening);
        QCOMPARE(editor->source(),opening);
        QTest::keyClick(editor,Qt::Key_Return);
        QCOMPARE(editor->source(),opening+"\n"+indent+"\n"+indent+fence);
        QCOMPARE(editor->textCursor().blockNumber(),1);
        QCOMPARE(editor->textCursor().positionInBlock(),indent.size());
        QVERIFY(editor->manuscript().at(1).closed);
        editor->undo();
        QCOMPARE(editor->source(),opening);
    }

    void codeAndMathNewlines()
    {
        editor->load("~~~text\n    左右\n$$\n~~~");
        editor->moveCursor(QTextCursor::NextBlock);
        editor->moveCursor(QTextCursor::EndOfBlock);
        editor->moveCursor(QTextCursor::Left);
        QTest::keyClick(editor,Qt::Key_Return);
        QCOMPARE(editor->source(),"~~~text\n    左\n    右\n$$\n~~~");
        QCOMPARE(editor->textCursor().positionInBlock(),4);
        editor->moveCursor(QTextCursor::NextBlock);
        editor->moveCursor(QTextCursor::EndOfBlock);
        QTest::keyClick(editor,Qt::Key_Return);
        QCOMPARE(editor->source(),"~~~text\n    左\n    右\n$$\n\n~~~");
        run("source");
        editor->load("$$\nx\n$$");
        editor->moveCursor(QTextCursor::End);
        QTest::keyClick(editor,Qt::Key_Return);
        QCOMPARE(editor->source(),"$$\nx\n$$\n");
        editor->load("$$");
        editor->moveCursor(QTextCursor::End);
        QTest::keyClick(editor,Qt::Key_Return);
        QCOMPARE(editor->source(),"$$\n\n$$");
    }

    void literalCodeDelimiters()
    {
        run("source");
        const QString original="~~~~\nx**y\n~~~~";
        editor->load(original);
        editor->jumpTo(2);
        QTest::keyClicks(editor,"~");
        QCOMPARE(editor->source(),"~~~~~\nx**y\n~~~~");
        editor->undo();
        QCOMPARE(editor->source(),original);
        editor->jumpTo(original.indexOf("**")+1);
        QTest::keyClick(editor,Qt::Key_Backspace);
        QCOMPARE(editor->source(),"~~~~\nx*y\n~~~~");
    }

    void typedTasksAndCellExit()
    {
        QTest::keyClicks(editor,"- [ ] one");
        QCOMPARE(editor->source(),"- [ ] one");
        QTest::keyClick(editor,Qt::Key_Return);
        QTest::keyClicks(editor,"two");
        QCOMPARE(editor->source(),"- [ ] one\n- [ ] two");
        QTest::keyClick(editor,Qt::Key_Return,Qt::ControlModifier);
        QCOMPARE(editor->source(),"- [ ] one\n- [ ] two\n");
        QTest::keyClicks(editor,"- [x] done");
        QCOMPARE(editor->textCursor().block().text(),"- [x] done");
        editor->load("| A | B |\n| --- | --- |\n| one | two |\n\nafter");
        editor->editTable(0,{1,1});
        auto *input=editor->findChild<QLineEdit *>("cellInput");
        QVERIFY(input && input->hasFocus());
        QTest::keyClicks(input,"done");
        QTest::keyClick(input,Qt::Key_Return,Qt::ControlModifier);
        QTRY_VERIFY(editor->hasFocus());
        QCOMPARE(editor->textCursor().blockNumber(),3);
        QCOMPARE(editor->source(),"| A | B |\n| --- | --- |\n| one | done |\n\nafter");
        editor->undo();
        QVERIFY(editor->source().contains("| one | two |"));
    }

    void drawerAdaptsWithoutLosingFocus()
    {
        w->resize(684,510);
        QTRY_COMPARE(editor->width(),w->width());
        run("assistant");
        auto *drawer=w->findChild<QWidget *>("drawer");
        auto *prompt=w->findChild<QPlainTextEdit *>("assistantPrompt");
        QTRY_VERIFY(prompt->hasFocus());
        QCOMPARE(drawer->parentWidget()->objectName(),"deck");
        QCOMPARE(editor->width(),w->width());
        QTest::keyClicks(prompt,"draft");
        w->resize(w->minimumSize());
        auto *compare=w->findChild<QPushButton *>("compareDraft");
        auto *answer=w->findChild<QTextBrowser *>("assistantAnswer");
        QVERIFY(compare && answer);
        QTRY_VERIFY(!answer->isVisible());
        QVERIFY(prompt->hasFocus());
        QVERIFY(w->rect().contains(QRect(compare->mapTo(w.get(),QPoint()),compare->size())));
        QVERIFY(prompt->mapTo(w.get(),prompt->rect().bottomLeft()).y()<compare->mapTo(w.get(),QPoint()).y());
        answer->setPlainText("Reply");
        QTRY_VERIFY(answer->isVisible());
        answer->clear();
        QTRY_VERIFY(!answer->isVisible());
        w->resize(1240,760);
        QTRY_VERIFY(answer->isVisible());
        QTRY_COMPARE(drawer->parentWidget()->objectName(),QString("body"));
        QTRY_VERIFY(prompt->hasFocus());
        QCOMPARE(prompt->toPlainText(),"draft");
        w->resize(684,550);
        QTRY_COMPARE(drawer->parentWidget()->objectName(),QString("deck"));
        QTRY_COMPARE(editor->width(),w->width());
        QTest::mouseClick(editor->viewport(),Qt::LeftButton,{},QPoint(20,120));
        QVERIFY(!drawer->isVisible());
        QVERIFY(editor->hasFocus());
        run("graph");
        auto *filter=w->findChild<QLineEdit *>("graphFilter");
        QVERIFY(filter->hasFocus());
        QTest::keyClick(filter,Qt::Key_Escape);
        QVERIFY(!drawer->isVisible());
        QVERIFY(editor->hasFocus());
    }

    void folderActivationAndFocus()
    {
        QTemporaryDir work;
        QDir root(work.path());
        QVERIFY(root.mkdir("a"));
        const auto path=root.filePath("a/test.md");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("# A\n\nbody\n");
        file.close();
        QVERIFY(w->openPath(work.path()));
        QTRY_COMPARE(tree->topLevelItemCount(),1);
        auto *folder=tree->topLevelItem(0);
        QCOMPARE(folder->text(0),"a");
        QVERIFY(!folder->isExpanded());
        QTest::mouseClick(tree->viewport(),Qt::LeftButton,{},tree->visualItemRect(folder).center());
        QVERIFY(folder->isExpanded());
        QTest::keyClick(tree,Qt::Key_Down);
        QTest::keyClick(tree,Qt::Key_Return);
        QTRY_COMPARE(editor->source(),"# A\n\nbody\n");
        QVERIFY(editor->hasFocus());
        QCOMPARE(tabs->count(),1);
        QCOMPARE(tree->findItems("test.md",Qt::MatchRecursive|Qt::MatchExactly).size(),1);
        QVERIFY(tree->currentItem());
        QCOMPARE(tree->currentItem()->text(0),"test.md");
        run("new");
        QVERIFY(!tree->currentItem());
        run("back");
        QCOMPARE(editor->source(),"# A\n\nbody\n");
        QCOMPARE(tree->currentItem()->text(0),"test.md");
        run("closeFolder");
        QTRY_COMPARE(tree->topLevelItemCount(),1);
        QCOMPARE(tree->topLevelItem(0)->text(0),"test.md");
        w.reset();
    }
};

QTEST_MAIN(InteractionTest)
#include "interaction_test.moc"
