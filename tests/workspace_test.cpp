#include "app/mainwindow.h"
#include "integrations/desktop.h"
#include "editor/paperlayout.h"
#include "markdown/tableops.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "ui/dialog.h"
#include "formula_tables.h"

#include <QFile>
#include <QInputMethodEvent>
#include <QMenu>
#include <QSignalSpy>
#include <QAction>
#include <QClipboard>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTabBar>
#include <QTableWidget>
#include <QTreeWidget>
#include <QUrl>
#include <QLineEdit>
#include <QMimeData>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QToolButton>

#include <memory>

using namespace inkk;

class WorkspaceTest : public QObject
{
    Q_OBJECT

    QTemporaryDir sandbox;
    std::unique_ptr<MainWindow> window;
    MarkdownEditor *editor = nullptr;
    const QString original = "# 夜空 🌌\n\n星光\u00a0星光\n";

private slots:
    void initTestCase()
    {
        QVERIFY(sandbox.isValid());
        QCoreApplication::setOrganizationName("InkkTests");
        QCoreApplication::setApplicationName("WorkspaceTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, sandbox.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, sandbox.path());
    }

    void init()
    {
        QSettings().clear();
        window = std::make_unique<MainWindow>();
        editor = window->findChild<MarkdownEditor *>();
        QVERIFY(editor);
        window->show();
        window->activateWindow();
        QTRY_VERIFY(window->isActiveWindow());
    }

    void cleanup() { window.reset(); }

    void renameAndRefreshWorkspace()
    {
        QTemporaryDir work;
        QVERIFY(work.isValid());
        QDir root(work.path());
        QVERIFY(root.mkdir("子目录"));
        QFile note(root.filePath("子目录/原名.md"));
        QVERIFY(note.open(QIODevice::WriteOnly));
        note.write("first");
        note.close();
        QVERIFY(window->openPath(root.path()));
        QVERIFY(window->openPath(note.fileName()));
        auto *tree=window->findChild<QTreeWidget *>("documents");
        QVERIFY(tree);
        QTRY_COMPARE(tree->findItems("原名.md",Qt::MatchRecursive|Qt::MatchExactly).size(),1);
        QVERIFY(tree->currentItem());
        QCOMPARE(tree->currentItem()->text(0),"原名.md");
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText(" - changed");
        auto inputName=[&](QString name){
            QTimer::singleShot(35,this,[name]{
                auto *box=qobject_cast<Dialog *>(QApplication::activeModalWidget());
                auto *input=box ? box->findChild<QLineEdit *>("entryName") : nullptr;
                if (!input) {if (auto *w=QApplication::activeModalWidget()) w->close();return;}
                const bool focused=QTest::qWaitFor([input]{return input->hasFocus();},2000);
                const auto selected=input->selectedText();
                input->setText(name);
                QTest::keyClick(input,Qt::Key_Return);
                if (box->isVisible()) box->reject();
                QVERIFY(focused);
                if (name=="笔记") QCOMPARE(selected,"原名");
            });
        };
        inputName("笔记");
        window->findChild<QAction *>("action.rename")->trigger();
        const auto newPath=root.filePath("子目录/笔记.md");
        QVERIFY(QFileInfo::exists(newPath));
        QVERIFY(!QFileInfo::exists(note.fileName()));
        QVERIFY(QSettings().value("recent").toStringList().contains(newPath));
        QVERIFY(editor->document()->isModified());
        QCOMPARE(editor->source(),QString("first - changed"));
        window->activateWindow();
        editor->setFocus();
        QTRY_VERIFY(window->isActiveWindow());
        QTest::keyClick(editor,Qt::Key_S,Qt::ControlModifier);
        QTRY_VERIFY(!editor->document()->isModified());
        QFile renamed(newPath);
        QVERIFY(renamed.open(QIODevice::ReadOnly));
        QCOMPARE(renamed.readAll(),QByteArray("first - changed"));
        renamed.close();
        window->findChild<QAction *>("action.close")->trigger();
        QVERIFY(window->openPath(newPath));
        QCOMPARE(editor->source(),QString("first - changed"));
        inputName("新资料");
        window->findChild<QAction *>("action.newFolder")->trigger();
        QVERIFY(root.exists("新资料"));
        QTRY_VERIFY(!tree->findItems("新资料",Qt::MatchRecursive|Qt::MatchExactly).isEmpty());
        QFile incoming(root.filePath("新资料/外部.md"));
        QVERIFY(incoming.open(QIODevice::WriteOnly));
        incoming.write("incoming");
        incoming.close();
        QTRY_VERIFY(!tree->findItems("外部.md",Qt::MatchRecursive|Qt::MatchExactly).isEmpty());
        QVERIFY(window->openPath(incoming.fileName()));
        window->findChild<QAction *>("action.close")->trigger();
        QVERIFY(window->findChild<QAction *>("action.reopenTab")->isEnabled());
        // On a narrow screen opening the document has dismissed the file drawer.
        window->activateWindow();
        QTRY_VERIFY(window->isActiveWindow());
        QTest::keyClick(editor,Qt::Key_1,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(tree->isVisible() && tree->hasFocus());
        auto *item=tree->findItems("笔记.md",Qt::MatchRecursive|Qt::MatchExactly).first();
        tree->scrollToItem(item);
        const auto at=tree->visualItemRect(item).center();
        bool canceled=false;
        QTimer::singleShot(0,this,[&]{
            auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu) return;
            for (auto *action:menu->actions()) if (action->text().startsWith("移到回收站")) {
                QTimer::singleShot(35,this,[&] {
                    if (auto *box=qobject_cast<Dialog *>(QApplication::activeModalWidget())) {
                        auto *button=box->findChild<QPushButton *>("dialogCancel");
                        // Closing a popup and activating its modal prompt are
                        // separate window-system events, notably on Linux.
                        canceled=button && button->isDefault() && box->objectName()=="confirmDialog"
                            && QTest::qWaitFor([button]{return button->hasFocus();},2000);
                        if (!canceled) { box->reject(); return; }
                        QTest::keyClick(box,Qt::Key_Return);
                        canceled=canceled && !box->isVisible() && box->result()==QDialog::Rejected;
                        if (box->isVisible()) box->reject();
                    }
                });
                menu->setActiveAction(action);
                QTest::keyClick(menu,Qt::Key_Return);
                break;
            }
            menu->close();
        });
        emit tree->customContextMenuRequested(at);
        QVERIFY(canceled);
        QVERIFY(QFileInfo::exists(newPath));
        window->activateWindow();
        tree->setFocus();
        QTRY_VERIFY(tree->hasFocus());
        tree->setCurrentItem(tree->findItems("新资料",Qt::MatchRecursive|Qt::MatchExactly).first());
        inputName("素材库");
        QTest::keyClick(tree,Qt::Key_F2);
        QTRY_VERIFY(root.exists("素材库/外部.md"));
        QVERIFY(QFileInfo::exists(newPath));
        QCOMPARE(editor->source(),QString("first - changed"));
        // Reopening follows the renamed folder even when the old name is reused.
        QVERIFY(root.mkdir("新资料"));
        QVERIFY(incoming.open(QIODevice::WriteOnly));
        incoming.write("unrelated");
        incoming.close();
        window->findChild<QAction *>("action.reopenTab")->trigger();
        QCOMPARE(editor->source(),"incoming");
        window->findChild<QAction *>("action.close")->trigger();
        window->findChild<QAction *>("action.closeFolder")->trigger();
        window->findChild<QAction *>("action.close")->trigger();
    }

    void plainFilesAndWorkspaceSearch()
    {
        QTemporaryDir folder;
        QDir root(folder.path());
        QVERIFY(root.mkpath("web/src"));
        auto write = [&](const QString &name,const QByteArray &data) {
            QFile file(root.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(data),data.size());
        };
        const auto notes=QStringLiteral("# 原稿\n\n- 苹果");
        write("原稿.txt",QByteArray::fromHex("efbbbf")+QString(notes).replace("\n","\r\n").toUtf8());
        write("README.md",notes.toUtf8());
        write("web/src/app.ts","// # heading\nconst greeting = 'uniqueQueryText';\n");
        write("Makefile","all:\n\t@echo ok\n");
        write("bad.png",QByteArray::fromHex("89504e470d0a1a0a0000"));
        QVERIFY(window->openPath(folder.path()));
        auto *tree=window->findChild<QTreeWidget *>("documents");
        auto *tabs=window->findChild<QTabBar *>("notebooks");
        auto *preview=window->findChild<MarkdownPreview *>("preview");
        const auto find=[&](const QString &name) {return tree->findItems(name,Qt::MatchRecursive|Qt::MatchExactly);};
        QTRY_COMPARE(find("原稿.txt").size(),1);
        QCOMPARE(find("app.ts").size(),1);
        QCOMPARE(find("Makefile").size(),1);
        QCOMPARE(find("bad.png").size(),1);
        tree->expandAll();
        auto *item=find("原稿.txt").first();
        tree->scrollToItem(item);
        QTest::mouseClick(tree->viewport(),Qt::LeftButton,{},tree->visualItemRect(item).center());
        QTRY_COMPARE(editor->fileLanguage(),QString("plaintext"));
        QCOMPARE(editor->source(),notes);
        QVERIFY(editor->headings().isEmpty() && !editor->isVisual() && editor->manuscript().literal);
        editor->moveCursor(QTextCursor::End);
        QTest::keyClick(editor,Qt::Key_Return);
        QTest::keyClicks(editor,"*");
        QTest::keyClick(editor,Qt::Key_Return,Qt::ShiftModifier);
        QCOMPARE(editor->source(),notes+"\n*\n");
        window->findChild<QAction *>("action.save")->trigger();
        QFile after(root.filePath("原稿.txt"));
        QVERIFY(after.open(QIODevice::ReadOnly));
        QCOMPARE(after.readAll(),QByteArray::fromHex("efbbbf")+QString(notes).replace("\n","\r\n").toUtf8()+"\r\n*\r\n");
        after.close();
        window->findChild<QAction *>("action.preview")->trigger();
        QCOMPARE(preview->toPlainText(),notes+"\n*\n");
        QVERIFY(preview->headingPositions().isEmpty());
        QTest::keyClick(preview,Qt::Key_Escape);
        QTRY_VERIFY(editor->isVisible());
        QCOMPARE(editor->fileLanguage(),"plaintext");
        QVERIFY(window->openPath(root.filePath("README.md")));
        QVERIFY(editor->isVisual() && editor->fileLanguage().isEmpty());
        QCOMPARE(editor->headings().size(),1);
        tabs->setCurrentIndex(0);
        QCOMPARE(editor->fileLanguage(),"plaintext");
        QCOMPARE(editor->source(),notes+"\n*\n");
        auto search=[&](const QString &action,const QString &pattern) {
            bool found=false;
            QTimer::singleShot(0,this,[&]{
                auto *box=window->findChild<QDialog *>("commandPalette");
                if (!box) { if (auto *popup=QApplication::activePopupWidget()) popup->close(); return; }
                auto *query=box->findChild<QLineEdit *>("commandSearch");
                auto *items=box->findChild<QListView *>("commandResults");
                query->setText(pattern);
                found=items->model()->rowCount()>0;
                if (found) QTest::keyClick(query,Qt::Key_Return);
                else box->reject();
            });
            window->findChild<QAction *>("action."+action)->trigger();
            QVERIFY(found);
        };
        search("fullSearch","uniqueQueryText");
        QCOMPARE(editor->fileLanguage(),"ts");
        QCOMPARE(editor->textCursor().selectedText(),"uniqueQueryText");
        QVERIFY(!editor->document()->findBlockByNumber(1).layout()->formats().isEmpty());
        search("quick","Makefile");
        QCOMPARE(editor->source(),"all:\n\t@echo ok\n");
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("# end");
        window->findChild<QAction *>("action.save")->trigger();
        QVERIFY(!root.exists("Makefile.md"));
        QFile makefile(root.filePath("Makefile"));
        QVERIFY(makefile.open(QIODevice::ReadOnly));
        QCOMPARE(makefile.readAll(),QByteArray("all:\n\t@echo ok\n# end"));
        window->findChild<QAction *>("action.edit")->trigger();
        QCOMPARE(editor->headings().size(),1);
        window->findChild<QAction *>("action.source")->trigger();
        QCOMPARE(editor->fileLanguage(),"plaintext");
        QVERIFY(editor->headings().isEmpty());
        QVERIFY(!editor->document()->isModified());
    }

    void formulaCells()
    {
        window->resize(1180,820);
        editor->load(samples::conversions);
        auto *paper=qobject_cast<PaperLayout *>(editor->document()->documentLayout());
        QVERIFY(paper);
        QTRY_VERIFY_WITH_TIMEOUT(!paper->hasPendingFigures(),12000);
        const auto b=paper->model().at(0);
        QCOMPARE(b.kind,Kind::Table);
        const auto fraction=paper->cellRect(b,3,1);
        QVERIFY(fraction.height()>paper->cellRect(b,1,1).height());
        QVERIFY(paper->cellRect(b,0,0).width()<paper->cellRect(b,0,2).width());
        QCOMPARE(paper->cellAt(b,fraction.center()),QPoint(1,3));
        const auto hit=fraction.center().toPoint()-QPoint(0,editor->verticalScrollBar()->value());
        QTest::mouseClick(editor->viewport(),Qt::LeftButton,{},hit);
        auto *input=editor->findChild<QLineEdit *>("cellInput");
        QVERIFY(input);
        QCOMPARE(input->text(),QString(R"math($F=A\dfrac{(1+i)^n-1}{i}$)math"));
        input->setText("cancel");
        QTest::keyClick(input,Qt::Key_Escape);
        QCOMPARE(editor->source(),samples::conversions);
        QVERIFY(!editor->document()->isModified());
        window->resize(620,780);
        QTRY_VERIFY_WITH_TIMEOUT(!paper->hasPendingFigures(),12000);
        QVERIFY(paper->cellRect(b,3,1).width()<fraction.width());
        QVERIFY(paper->cellRect(b,4,1).top()>=paper->cellRect(b,3,1).bottom()-0.1);
        QCOMPARE(editor->source(),samples::conversions);
        editor->load(samples::rates);
        QTRY_VERIFY_WITH_TIMEOUT(!paper->hasPendingFigures(),12000);
        QCOMPARE(editor->source(),samples::rates);
    }

    void formulaAndCodePipes()
    {
        const auto raw=QStringLiteral("| 公式 | 代码 | 链接 | 备注 |\n| --- | --- | --- | --- |\n"
                                      "| $|x|+|y|$ | \x60" "a|b\x60 | [[文档|说明]] | 甲\\|乙 |");
        const auto m=Manuscript::parse(raw);
        const auto b=m.at(0);
        QCOMPARE(b.kind,Kind::Table);
        const auto row=m.table(b).rows.last();
        QCOMPARE(row.size(),4);
        QCOMPARE(row[0],QString("$|x|+|y|$"));
        QCOMPARE(row[3],QString("甲|乙"));
        QCOMPARE(changeCell(m,b,{3,1},"新值",false),QString(raw).replace("甲\\|乙","新值"));
        QCOMPARE(pasteCells(m,b,{3,1},{{"新值"}}),QString(raw).replace("甲\\|乙","新值"));
        const auto reordered=Manuscript::parse(reorderTable(m,b,true,0,3));
        QCOMPARE(reordered.table(reordered.at(0)).rows.last()[3],row[0]);
    }

    void gridOperations()
    {
        const QString note="| 年份 | 城市  | 标签 |\n|:---| ---: |:---:|\n|2026|西宁| A\\|B |\n|2027|昆明|春天|\n\n正文";
        editor->load(note);
        editor->setFocus();
        auto *layout=qobject_cast<PaperLayout *>(editor->document()->documentLayout());
        QVERIFY(layout);
        const auto b=editor->manuscript().at(0);
        QCOMPARE(b.kind,Kind::Table);
        auto rect=[&](int col,int row) {
            return layout->cellRect(b,row,col).translated(0,-editor->verticalScrollBar()->value()).toRect();
        };
        auto drag=[&](QPoint start,QPoint end) {
            QTest::mousePress(editor->viewport(),Qt::LeftButton,{},start);
            QTest::mouseMove(editor->viewport(),end);
            QTest::mouseRelease(editor->viewport(),Qt::LeftButton,{},end);
        };
        QVERIFY(rect(0,0).width()>75);
        drag(rect(1,1).center(),rect(2,2).center());
        QTest::keyClick(editor,Qt::Key_C,Qt::ControlModifier);
        QCOMPARE(QApplication::clipboard()->text(),QString("西宁\tA|B\n昆明\t春天"));
        QVERIFY(QApplication::clipboard()->mimeData()->hasHtml());
        QApplication::clipboard()->setText("杭州\t夜|雨\n长安\t清风\n");
        QTest::keyClick(editor,Qt::Key_V,Qt::ControlModifier);
        QCOMPARE(editor->source(),QString("| 年份 | 城市  | 标签 |\n|:---| ---: |:---:|\n|2026|杭州| 夜\\|雨 |\n|2027|长安|清风|\n\n正文"));
        editor->undo();
        QCOMPARE(editor->source(),note);
        const auto rowHandle=[&](int r) {return QPoint(rect(0,r).left()-6,rect(0,r).center().y());};
        drag(rowHandle(2),rowHandle(1));
        QVERIFY(editor->source().contains("|2027|昆明|春天|\n|2026|西宁| A\\|B |"));
        editor->undo();
        const auto colHandle=[&](int c) {return QPoint(rect(c,0).center().x(),rect(c,0).top()-6);};
        drag(colHandle(2),colHandle(1));
        QVERIFY(editor->source().contains("|:---|:---:| ---: |\n|2026| A\\|B |西宁|"));
        editor->undo();
        const auto first=rect(0,0);
        const QPoint x(first.right(),first.center().y());
        drag(x,x+QPoint(30,0));
        QVERIFY(rect(0,0).width()>first.width()+27);
        const QPoint y(first.center().x(),first.bottom());
        drag(y,y+QPoint(0,30));
        QVERIFY(rect(0,0).height()>first.height()+27);
        QCOMPARE(editor->source(),note);
        QTest::mouseClick(editor->viewport(),Qt::LeftButton,{},rect(2,2).center());
        auto *input=editor->findChild<QLineEdit *>("cellInput");
        QVERIFY(input);
        QApplication::clipboard()->setText("a\tb\nc\td");
        QTest::keyClick(input,Qt::Key_V,Qt::ControlModifier);
        const auto updated=editor->manuscript().table(editor->manuscript().at(0));
        QCOMPARE(updated.rows.size(),4);
        QCOMPARE(updated.alignment.size(),4);
        QCOMPARE(updated.rows.last().last(),QString("d"));
        editor->undo();
        QCOMPARE(editor->source(),note);
    }

    void oversizedGridPaste()
    {
        const QString note="| A | B |\n|---|---|\n|1|2|";
        editor->load(note);
        editor->editTable(0,{1,1});
        auto *input=editor->findChild<QLineEdit *>("cellInput");
        QVERIFY(input);
        input->setText("还没提交");
        QApplication::clipboard()->setText(QString("x\t").repeated(TableData::maxColumns-1)+"y");
        QTest::keySequence(input,QKeySequence::Paste);
        QCOMPARE(editor->source(),note);
        QCOMPARE(editor->findChild<QLineEdit *>("cellInput"),input);
        QCOMPARE(input->text(),QString("还没提交"));
        editor->finishCell();
        QCOMPARE(editor->source(),QString("| A | B |\n|---|---|\n|1|还没提交|"));
    }

    void longCellRoundTrip()
    {
        const QString text(33000,'x');
        const auto note="| A |\n|---|\n|"+text+"|";
        editor->load(note);
        editor->editTable(0,{0,1});
        auto *input=editor->findChild<QLineEdit *>("cellInput");
        QVERIFY(input);
        QCOMPARE(input->text(),text);
        editor->finishCell();
        QCOMPARE(editor->source(),note);
        QVERIFY(!editor->document()->isModified());
    }

    void lastTableRow()
    {
        const QString full="| A |\n|---|"+QString("\n|x|").repeated(TableData::maxRows-1);
        editor->load(full);
        editor->editTable(0,{0,TableData::maxRows-1});
        auto *input=editor->findChild<QLineEdit *>("cellInput");
        QVERIFY(input);
        QTest::keyClick(input,Qt::Key_Tab);
        QCoreApplication::processEvents();
        QVERIFY(!editor->findChild<QLineEdit *>("cellInput"));
        QCOMPARE(editor->source(),full);
        QVERIFY(!editor->document()->isModified());
    }

    void pasteInVisualTableOrder()
    {
        editor->load("| A | B |\n|---|---|\n|1|2|");
        bool found=false,rejected=false,unchanged=false;
        QStringList pasted;
        QTimer::singleShot(35,editor,[&] {
            // Dialog attaches to the top-level window, not the editor widget.
            auto *box=qobject_cast<Dialog *>(QApplication::activeModalWidget());
            if (!box) {
                if (auto *active=QApplication::activeModalWidget()) active->close();
                else if (auto *pending=window->findChild<Dialog *>()) pending->reject();
                return;
            }
            auto *grid=box->findChild<QTableWidget *>();
            if (!grid) {box->reject(); return;}
            found=true;
            grid->horizontalHeader()->moveSection(1,0);
            grid->setCurrentCell(1,1);
            grid->setFocus();
            QApplication::clipboard()->setText(QString("x\t").repeated(TableData::maxColumns)+"y");
            QTest::keySequence(grid,QKeySequence::Paste);
            auto *error=box->findChild<QLabel *>("dialogError");
            rejected=error && error->isVisible() && !error->text().isEmpty();
            unchanged=grid->columnCount()==2 && grid->item(1,1)->text()=="2" && grid->item(1,0)->text()=="1";
            QApplication::clipboard()->setText("左\t右\r\n");
            QTest::keySequence(grid,QKeySequence::Paste);
            pasted<<grid->item(1,1)->text()<<grid->item(1,0)->text();
            box->accept();
        });
        editor->showTableEditor(0,{1,1});
        QVERIFY(found);
        QVERIFY(rejected);
        QVERIFY(unchanged);
        QCOMPARE(pasted,QStringList({"左","右"}));
        const auto &model=editor->manuscript();
        QCOMPARE(model.table(model.at(0)).rows,QList<QStringList>({{"B","A"},{"左","右"}}));
    }

    void smartPunctuation()
    {
        editor->load("");
        editor->setFocus();
        QTest::keyClicks(editor,"==ABC");
        QCOMPARE(editor->source(),QString("==ABC=="));
        QTest::keyClick(editor,Qt::Key_Right);
        QTest::keyClicks(editor,"!");
        QCOMPARE(editor->source(),QString("==ABC==!"));
        editor->load("# 标题");
        QTest::keyClicks(editor,"in");
        QCOMPARE(editor->source(),QString("# in标题"));
        editor->load("\x60" "echo\x60");
        auto cursor=editor->textCursor();
        cursor.setPosition(5);
        editor->setTextCursor(cursor);
        QTest::keyClick(editor,Qt::Key_Space);
        QCOMPARE(editor->source(),QString("\x60" "echo\x60 "));
        editor->load("$$\nx+1\n$$");
        editor->revealSource(0);
        auto *layout=qobject_cast<PaperLayout *>(editor->document()->documentLayout());
        QCOMPARE(layout->rawBlock(),0);
        QTest::keyClick(editor,Qt::Key_Escape);
        QCOMPARE(layout->rawBlock(),-1);
    }

    void autosaveOnSwitch()
    {
        const auto path=sandbox.filePath("auto.md");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("old");
        f.close();
        QVERIFY(window->openPath(path));
        QSettings().setValue("autosave",true);
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("-change");
        QTest::keyClick(editor,Qt::Key_N,Qt::ControlModifier);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(),QByteArray("old-change"));
    }

    void commandPalette()
    {
        QTimer::singleShot(0,this,[this] {
            auto *box=window->findChild<QDialog *>("commandPalette");
            if (!box) {QApplication::activePopupWidget()->close(); QFAIL("palette missing");}
            auto *query=box->findChild<QLineEdit *>("commandSearch");
            auto *items=box->findChild<QListView *>("commandResults");
            if (!query || !items) {box->reject(); QFAIL("search missing");}
            query->setText("> 新建文档");
            if (!items->model()->rowCount()) query->setText("> Ctrl+N");
            if (!items->model()->rowCount()) {box->reject();QFAIL("command missing");}
            QTest::keyClick(query,Qt::Key_Return);
        });
        QTest::keyClick(editor,Qt::Key_P,Qt::ControlModifier);
        QTRY_VERIFY(editor->source().isEmpty());
    }

    void saveAndNew()
    {
        QFile note(sandbox.filePath("中文笔记.md"));
        const QByteArray bytes = QByteArray::fromHex("efbbbf") + original.toUtf8().replace("\n", "\r\n");
        QVERIFY(note.open(QIODevice::WriteOnly));
        QCOMPARE(note.write(bytes), bytes.size());
        note.close();

        QVERIFY(window->openPath(note.fileName()));
        QCOMPARE(editor->source(), original);
        QVERIFY(!editor->document()->isModified());
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("清晨\n");
        QVERIFY(editor->document()->isModified());
        QTest::keyClick(editor, Qt::Key_S, Qt::ControlModifier);
        QTRY_VERIFY(!editor->document()->isModified());
        QVERIFY(note.open(QIODevice::ReadOnly));
        QCOMPARE(note.readAll(), bytes + QStringLiteral("清晨\r\n").toUtf8());
        note.close();

        QTest::keyClick(editor, Qt::Key_N, Qt::ControlModifier);
        QTRY_VERIFY(editor->source().isEmpty());
        QVERIFY(!editor->document()->isModified());
        QVERIFY(!editor->document()->isUndoAvailable());
    }

    void viewsAndLivePreview()
    {
        auto *preview = window->findChild<MarkdownPreview *>("preview");
        QVERIFY(preview);
        QTest::keyClick(window.get(), Qt::Key_1, Qt::ControlModifier);
        QTRY_VERIFY(editor->isVisible() && !preview->isVisible());
        QTest::keyClick(window.get(), Qt::Key_2, Qt::ControlModifier);
        QTRY_VERIFY(editor->isVisible() && preview->isVisible());
        editor->load(original);
        QTRY_VERIFY(preview->toPlainText().contains("夜空"));
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("**清晨**");
        QTRY_VERIFY(preview->toPlainText().contains("清晨"));
        QVERIFY(!preview->toPlainText().contains("**清晨**"));
        QTest::keyClick(window.get(), Qt::Key_3, Qt::ControlModifier);
        QTRY_VERIFY(!editor->isVisible() && preview->isVisible());
        QTest::keyClick(window.get(), Qt::Key_1, Qt::ControlModifier);
        QTRY_VERIFY(editor->isVisible() && !preview->isVisible());
        QCOMPARE(editor->source(), original + "**清晨**");
    }

    void previewLoadsOnlyLocalImages()
    {
        QImage sample(4, 4, QImage::Format_RGB32);
        sample.fill(Qt::blue);
        QVERIFY(sample.save(sandbox.filePath("图片 1.png")));
        MarkdownPreview pane;
        pane.render("![本地](图片%201.png)\n\n![远程](https://example.com/file.png)\n\n"
                    "![上级目录](../other.png)", sandbox.path(), false, 17);
        QVERIFY(pane.toPlainText().contains(QChar::ObjectReplacementCharacter));
        QVERIFY(pane.toPlainText().contains("远程"));
        QVERIFY(pane.toPlainText().contains("上级目录"));
    }

    void outlineSkipsFencedCode()
    {
        const QString text = "# 开始\n```md\n## 示例\n```\n~~~\n# 示例\n~~~\n### 结尾";
        editor->load(text);
        QTRY_COMPARE(editor->headings().size(), 2);
        const auto headings = editor->headings();
        QCOMPARE(headings.first().text, "开始");
        QCOMPARE(headings.last().level, 3);
        QCOMPARE(headings.last().text, "结尾");
        QCOMPARE(headings.last().position, text.indexOf("###"));
        editor->jumpTo(headings.last().position);
        QCOMPARE(editor->textCursor().position(), headings.last().position);
        editor->load("章节\n===\n\n正文\n\n# 标题\n\n---\n");
        QCOMPARE(editor->headings().size(), 2);
        QCOMPARE(editor->headings().first().text, "章节");
    }

    void themeAndFormatShortcuts()
    {
        QVERIFY(!editor->document()->isModified());
        auto *theme = window->findChild<QToolButton *>("theme");
        QVERIFY(theme);
        theme->click();
        QVERIFY(!editor->document()->isModified());
        QTest::keyClick(editor, Qt::Key_N, Qt::ControlModifier);
        editor->insertPlainText("一行字");
        editor->selectAll();
        QTest::keyClick(editor, Qt::Key_B, Qt::ControlModifier);
        QCOMPARE(editor->source(), "**一行字**");
        theme->click();
        QVERIFY(editor->document()->isModified());
        editor->undo();
        QCOMPARE(editor->source(), "一行字");
        editor->undo();
        QVERIFY(!editor->document()->isModified());
    }

    void multipleNotesKeepUndoAndView()
    {
        auto *tabs = window->findChild<QTabBar *>("notebooks");
        QVERIFY(tabs);
        QCOMPARE(tabs->count(),1);
        QVERIFY(tabs->isVisible());
        editor->insertPlainText("向左走");
        editor->moveCursor(QTextCursor::Left);
        auto *first = editor->document();
        QTest::keyClick(editor,Qt::Key_M,Qt::ControlModifier|Qt::ShiftModifier);
        QVERIFY(!editor->isVisual());
        QTest::keyClick(editor,Qt::Key_N,Qt::ControlModifier);
        QCOMPARE(tabs->count(),2);
        QVERIFY(tabs->isVisible());
        QVERIFY(editor->isVisual());
        QVERIFY(first!=editor->document());
        editor->insertPlainText("向右走");
        const auto second = editor->document();
        tabs->setCurrentIndex(0);
        QCOMPARE(editor->document(),first);
        QCOMPARE(editor->source(),"向左走");
        QCOMPARE(editor->textCursor().position(),2);
        QVERIFY(!editor->isVisual());
        editor->undo();
        QVERIFY(editor->source().isEmpty());
        QVERIFY(!editor->document()->isModified());
        tabs->moveTab(0,1);
        QCOMPARE(editor->document(),first);
        tabs->setCurrentIndex(0);
        QCOMPARE(editor->document(),second);
        QCOMPARE(editor->source(),"向右走");
        QVERIFY(second->isModified());
        editor->undo();
        QVERIFY(editor->source().isEmpty());
        QTest::keyClick(editor,Qt::Key_W,Qt::ControlModifier);
        QCOMPARE(tabs->count(),1);
        QCOMPARE(editor->document(),first);
        editor->redo();
        QCOMPARE(editor->source(),"向左走");
    }

    void externalUpdate()
    {
        const auto path = sandbox.filePath("revisions.md");
        TextFile file{"今天下雨。"};
        QString error;
        QVERIFY(writeFile(path,file,error));
        QVERIFY(window->openPath(path));
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("记得带伞。");
        file.text = "今天晴天。";
        QVERIFY(writeFile(path,file,error));
        window->findChild<QAction *>("action.refresh")->trigger();
        auto *reload = window->findChild<QPushButton *>("review");
        QTRY_VERIFY(reload->isVisible());
        reload->click();
        QCOMPARE(editor->source(),"今天晴天。");
        QVERIFY(!editor->document()->isModified());
        editor->undo();
        QCOMPARE(editor->source(),"今天下雨。记得带伞。");
        QVERIFY(editor->document()->isModified());
        QVERIFY(!changedOnDisk(path,file.digest));
    }

    void slashAndSelection()
    {
        QTest::keyClick(editor,Qt::Key_N,Qt::ControlModifier);
        QTest::keyClick(editor,Qt::Key_Slash);
        auto *filter = window->findChild<QLineEdit *>("slashFilter");
        QVERIFY(filter);
        filter->setText("todo");
        QTest::keyClick(filter,Qt::Key_Return);
        QTRY_COMPARE(editor->source(),"- [ ] ");
        editor->insertPlainText("保留中文");
        QTest::keyClick(editor,Qt::Key_Return);
        QCOMPARE(editor->source(),"- [ ] 保留中文\n- [ ] ");
        editor->selectAll();
        QVERIFY(window->findChild<QFrame *>("bubble")->isVisible());
        editor->undo();
        QCOMPARE(editor->source(),"- [ ] 保留中文");
    }

    void pasteImage()
    {
        const auto path = sandbox.filePath("图片.md");
        TextFile file;
        QString error;
        QVERIFY(writeFile(path,file,error));
        QVERIFY(window->openPath(path));
        QImage image(60,50,QImage::Format_ARGB32);
        image.fill(Qt::green);
        emit editor->assetPasted(image);
        QVERIFY(editor->source().startsWith("![图片](assets/"));
        const auto asset = editor->source().section('(',1).chopped(1);
        QVERIFY(QFileInfo::exists(sandbox.filePath(asset)));
        QCOMPARE(QImage(sandbox.filePath(asset)).pixelColor(2,2),QColor(Qt::green));
        editor->undo();
        QVERIFY(editor->source().isEmpty());
    }

    void regexSelectionAndUndo()
    {
        editor->load("ID-7 ID-12 id-8 ID-9");
        auto c=editor->textCursor();
        c.setPosition(15,QTextCursor::KeepAnchor);
        editor->setTextCursor(c);
        QTest::keySequence(editor,window->findChild<QAction *>("action.replace")->shortcut());
        for (const auto *id : {"regex","matchCase","inSelection"})
            window->findChild<QToolButton *>(id)->click();
        auto *query=window->findChild<QLineEdit *>("query");
        auto *replacement=window->findChild<QLineEdit *>("replacement");
        query->setText(R"(ID-(\d+))");
        QCOMPARE(editor->extraSelections().size(),2);
        replacement->setText("编号 $1");
        auto *all=window->findChild<QToolButton *>("replaceAll");
        QVERIFY(all);
        all->click();
        QCOMPARE(editor->source(),"编号 7 编号 12 id-8 ID-9");
        editor->undo();
        QCOMPARE(editor->source(),"ID-7 ID-12 id-8 ID-9");
        query->setText("[");
        QCOMPARE(editor->extraSelections().size(),0);
    }

    void previewNavigation()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto first = dir.filePath("a.md");
        const auto second = dir.filePath("b.md");
        QString err;
        TextFile a{"# 一"},b{"# 二"};
        QVERIFY(writeFile(first,a,err));
        QVERIFY(writeFile(second,b,err));
        QFile binary(dir.filePath("c.bin"));
        QVERIFY(binary.open(QIODevice::WriteOnly));
        binary.write(QByteArray::fromHex("89504e470d0a1a0a0000"));
        binary.close();
        const auto plain = dir.filePath("config.txt");
        TextFile config{"# 配置\n- 文字 **星号**"};
        QVERIFY(writeFile(plain,config,err));
        QuickLook look(window.get());
        QSignalSpy accepted(&look,&QuickLook::editRequested);
        QVERIFY(look.openDocument(first,editor->writingStyle()));
        QTRY_VERIFY(look.isActiveWindow());
        QTest::keyClick(&look,Qt::Key_Right);
        QCOMPARE(look.path(),second);
        QTest::keyClick(&look,Qt::Key_Right);
        QCOMPARE(look.path(),plain);
        QCOMPARE(look.findChild<MarkdownPreview *>()->toPlainText(),config.text);
        QTest::keyClick(&look,Qt::Key_Left);
        QCOMPARE(look.path(),second);
        QCOMPARE(look.findChild<MarkdownPreview *>()->toPlainText(),QString("二"));
        QTest::keyClick(&look,Qt::Key_Left);
        QCOMPARE(look.path(),first);
        QTest::keyClick(&look,Qt::Key_Return);
        QTRY_COMPARE(accepted.size(),1);
        QCOMPARE(accepted.first().first().toString(),first);
        QVERIFY(!changedOnDisk(first,a.digest));
        QVERIFY(!changedOnDisk(second,b.digest));
    }

    void composingChinese()
    {
        editor->load("# 早晨\n\n**风**");
        editor->moveCursor(QTextCursor::End);
        QInputMethodEvent preedit("lai",{});
        QApplication::sendEvent(editor,&preedit);
        QCOMPARE(editor->source(),"# 早晨\n\n**风**");
        QInputMethodEvent commit;
        commit.setCommitString("来了");
        QApplication::sendEvent(editor,&commit);
        QCOMPARE(editor->source(),"# 早晨\n\n**风**来了");
        QCOMPARE(editor->textCursor().position(),editor->source().size());
        editor->undo();
        QCOMPARE(editor->source(),"# 早晨\n\n**风**");
    }

    void changeCheckbox()
    {
        editor->load("- [ ] 一个任务\n- [x] 第二个任务");
        auto *paper=qobject_cast<PaperLayout *>(editor->document()->documentLayout());
        QVERIFY(paper);
        auto at=paper->checkRect(0).center().toPoint();
        QTest::mouseClick(editor->viewport(),Qt::LeftButton,Qt::NoModifier,at);
        QCOMPARE(editor->source(),"- [x] 一个任务\n- [x] 第二个任务");
        editor->undo();
        QCOMPARE(editor->source(),"- [ ] 一个任务\n- [x] 第二个任务");
    }

    void cancelDiscard()
    {
        editor->load(original);
        editor->insertPlainText("新");
        QTimer::singleShot(0, this, [] {
            auto *box = qobject_cast<Dialog *>(QApplication::activeModalWidget());
            if (box)
                box->reject();
        });
        QTest::keyClick(editor, Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(editor->source(), "新" + original);
        QVERIFY(editor->document()->isModified());
    }

    void replaceAndUndo()
    {
        editor->load(original);
        QTest::keySequence(editor,window->findChild<QAction *>("action.replace")->shortcut());
        auto *query = window->findChild<QLineEdit *>("query");
        auto *replacement = window->findChild<QLineEdit *>("replacement");
        QVERIFY(query && replacement);
        QTRY_VERIFY(query->isVisible() && replacement->isVisible());
        query->setText("星光");
        QCOMPARE(editor->extraSelections().size(), 2);
        QCOMPARE(editor->textCursor().selectedText(), "星光");
        QTest::keyClick(query, Qt::Key_Return);
        QCOMPARE(editor->textCursor().selectionStart(), original.lastIndexOf("星光"));
        replacement->setFocus();
        replacement->setText("晨雾");
        QTest::keyClick(replacement, Qt::Key_Return);
        QCOMPARE(editor->source(), "# 夜空 🌌\n\n星光\u00a0晨雾\n");
        QTest::keyClick(replacement, Qt::Key_Escape);
        QTRY_VERIFY(!query->isVisible());
        QVERIFY(editor->extraSelections().isEmpty());
        QTest::keyClick(editor, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(editor->source(), original);
        QVERIFY(!editor->document()->isModified());
    }
};

QTEST_MAIN(WorkspaceTest)
#include "workspace_test.moc"
