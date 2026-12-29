#include "app/mainwindow.h"
#include "documents/textmetrics.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "ui/commandpalette.h"
#include "ui/resultdelegate.h"

#include <QAction>
#include <QClipboard>
#include <QFile>
#include <QInputMethodEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QSettings>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>

using namespace inkk;
using namespace inkk::palette;

class PaletteTest : public QObject
{
    Q_OBJECT
    QTemporaryDir sandbox;

    template<class Show, class Interact>
    void use(QWidget &parent,Show show,Interact interact)
    {
        bool opened=false;
        QTimer guard;
        guard.setSingleShot(true);
        connect(&guard,&QTimer::timeout,this,[&] {
            if (auto *box=parent.findChild<QDialog *>("commandPalette")) box->reject();
        });
        guard.start(12000);
        QTimer::singleShot(0,&guard,[&] {
            auto *box=parent.findChild<QDialog *>("commandPalette");
            QVERIFY(box);
            auto *query=box->findChild<QLineEdit *>("commandSearch");
            auto *list=box->findChild<QListView *>("commandResults");
            if (!query || !list) {box->reject(); QFAIL("Missing palette fields");}
            opened=true;
            interact(box,query,list);
            if (QTest::currentTestFailed()) box->reject();
        });
        show();
        QVERIFY(opened);
        QVERIFY(guard.isActive());
    }

private slots:
    void initTestCase()
    {
        QVERIFY(sandbox.isValid());
        qApp->setProperty("inkkDemo",true);
        QCoreApplication::setOrganizationName("InkkTests");
        QCoreApplication::setApplicationName("PaletteTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,sandbox.path());
    }
    void init()
    {
        QSettings().clear();
        QSettings().setValue("emptyStart",true);
    }

    void syntax()
    {
        const auto path=parse(Scope::Quick,R"( C:\My Notes\记录.md:12:4 )");
        QCOMPARE(path.term,"C:/My Notes/记录.md");
        QCOMPARE(path.line,12);
        QCOMPARE(path.column,4);
        QCOMPARE(parse(Scope::Quick,"：0").line,1);
        QCOMPARE(parse(Scope::Quick,"foo:bar.md").term,"foo:bar.md");
        QCOMPARE(parse(Scope::Quick,"  > Ctrl+N").scope,Scope::Commands);
        QCOMPARE(parse(Scope::Text,"> text:7").term,"> text:7");
        QCOMPARE(parse(Scope::Commands,"git:7").term,"git:7");
    }

    void rankingAndLines()
    {
        const QList<palette::Entry> entries{
            {"draft.md","ideas/draft.md","/ideas/draft.md","one\n\nfirst FIRST\nlast first","A",{},true},
            {"Ideas","Ideas.md","/Ideas.md","first"},
            {"command","Ctrl+Shift+P",{},{},{},"all"}
        };
        std::atomic_bool stop=false;
        const auto hits=search(entries,parse(Scope::Quick,"ideas"),stop);
        QCOMPARE(hits.rows.size(),2);
        QCOMPARE(hits.rows.first().item,1);
        const QList<palette::Entry> duplicates{
            {"foo.md","x/docs/foo.md","/library/x/docs/foo.md"},
            {"foo.md","已打开  ·  docs/foo.md","/library/docs/foo.md",{},"A",{},false,false,"docs/foo.md"}
        };
        QCOMPARE(search(duplicates,parse(Scope::Quick,"docs/foo.md:2"),stop).rows.first().item,1);
        auto paths=duplicates;
        paths.append({"Foo.md","docs","/library/docs/Foo.md",{},{},{},false,false,"docs/Foo.md"});
        paths.last().alias="草稿的第一行";
        QCOMPARE(search(paths,parse(Scope::Quick,"第一行"),stop).rows.first().item,2);
        QCOMPARE(search(paths,parse(Scope::Quick,"docs/Foo.md:5"),stop).rows.first().item,2);
        QCOMPARE(search(paths,parse(Scope::Quick,"foo.md:5"),stop).rows.first().item,0);
        palette::Entry command{"新建文档","⌘N",{},{},{},"new"};
        command.portableShortcut="Ctrl+N";
        QCOMPARE(search({command},parse(Scope::Quick,">Ctrl+N"),stop).rows.size(),1);
        palette::Entry image{"map.png",{},"/map.png"};
        image.previewOnly=image.current=true;
        QCOMPARE(search({image},parse(Scope::Quick,"map.png"),stop).rows.size(),1);
        QVERIFY(search({image},parse(Scope::Quick,":42"),stop).rows.isEmpty());
        QCOMPARE(search(entries,parse(Scope::Quick,":13"),stop).rows.size(),1);
        QCOMPARE(search(entries,parse(Scope::Quick,">Ctrl+Shift+P"),stop).rows.first().item,2);
        const auto text=search(entries,parse(Scope::Text,"FIRST"),stop);
        QCOMPARE(text.rows.size(),4);
        QCOMPARE(text.rows.at(1).line,3);
        QCOMPARE(text.rows.at(2).line,4);
        QCOMPARE(text.rows.at(3).line,1);
        const auto part=snippet(entries[0].text,text.rows.at(1).offset,5);
        QCOMPARE(part.text,"first FIRST");
        QCOMPARE(part.highlight,6);
        stop=true;
        QVERIFY(search(entries,parse(Scope::Text,"first"),stop).rows.isEmpty());
        QVERIFY(search(entries,parse(Scope::Quick,"draft"),stop).rows.isEmpty());
    }

    void manyMatches()
    {
        QWidget parent;
        parent.resize(760,580);
        parent.show();
        const auto theme=themeFor(false);
        const QString document=QString("prefix Needle!\n").repeated(50001);
        int icons=0;
        CommandPalette picker(&parent,theme,[&](Scope) {
            return QList<palette::Entry>{{"长文.md","笔记/长文.md","/长文.md",document}};
        },[&](const QString &){++icons;return QIcon{};},{});
        std::optional<CommandPalette::Selection> value;
        use(parent,[&] {value=picker.open(Scope::Text);},[&](QDialog *box,QLineEdit *query,QListView *list) {
            query->setText("prefix");
            query->setText("notthere");
            query->setText("needle");
            QTRY_COMPARE(list->model()->rowCount(),50000);
            QVERIFY(box->findChild<QLabel *>("paletteCount")->text().contains('+'));
            auto first=list->model()->index(0,0), next=list->model()->index(1,0);
            QVERIFY(first.data(ResultDelegate::GroupStart).toBool());
            QVERIFY(!next.data(ResultDelegate::GroupStart).toBool());
            QCOMPARE(next.data(ResultDelegate::LineNumber).toInt(),2);
            QVERIFY(list->visualRect(first).height()>list->visualRect(next).height());
            QTest::keyClick(query,Qt::Key_PageUp);
            QCOMPARE(list->currentIndex().row(),0);
            QTest::keyClick(query,Qt::Key_PageDown);
            const int page=list->currentIndex().row();
            QVERIFY(page>list->viewport()->height()/list->visualRect(first).height());
            QTest::keyClick(query,Qt::Key_PageUp);
            QCOMPARE(list->currentIndex().row(),0);
            QTest::keyClick(query,Qt::Key_Up);
            QCOMPARE(list->currentIndex().row(),49999);
            QTest::keyClick(query,Qt::Key_PageDown);
            QCOMPARE(list->currentIndex().row(),49999);
            QCOMPARE(list->currentIndex().data(ResultDelegate::Detail).toString(),"prefix Needle!");
            QVERIFY(icons<1000);
            QTest::keyClick(query,Qt::Key_Return);
        });
        QVERIFY(value);
        QCOMPARE(value->match.line,50000);
    }

    void sizeTracksMatches()
    {
        QWidget parent;
        parent.resize(800,620);
        parent.show();
        const auto theme=themeFor(false);
        CommandPalette picker(&parent,theme,[](Scope) {
            QList<palette::Entry> notes;
            for (int n=0;n<30;++n) notes.append({QString("note-%1.md").arg(n)});
            return notes;
        },[](const QString &){return QIcon{};},{});
        use(parent,[&]{picker.open(Scope::Quick);},[](QDialog *box,QLineEdit *query,QListView *list) {
            const auto original=box->geometry();
            const auto field=query->mapToGlobal(QPoint());
            query->setText("note-29.md");
            QCOMPARE(list->model()->rowCount(),1);
            QTRY_VERIFY(box->height()<original.height()/2);
            QCOMPARE(query->mapToGlobal(QPoint()),field);
            QVERIFY(list->viewport()->height()>=list->sizeHintForRow(0));
            query->clear();
            QTRY_COMPARE(box->geometry(),original);
            QCOMPARE(query->mapToGlobal(QPoint()),field);
            box->reject();
        });
    }

    void pendingEnterAndReload()
    {
        QWidget parent;
        parent.resize(700,510);
        parent.show();
        const auto theme=themeFor(false);
        QString document=QString(300000,'x')+"\n在这里\n在这里";
        CommandPalette picker(&parent,theme,[&](Scope) {
            return QList<palette::Entry>{{"文稿.md",{}, {},document}};
        },[](const QString &){return QIcon{};},{});
        std::optional<CommandPalette::Selection> value;
        use(parent,[&] {value=picker.open(Scope::Text);},[&](QDialog *,QLineEdit *query,QListView *) {
            query->setText("x");
            QTest::keyClick(query,Qt::Key_Return);
            query->setText("在这里");
            QTest::keyClick(query,Qt::Key_Down);
            QTest::keyClick(query,Qt::Key_Return);
            document.prepend("x\n");
            picker.reload();
        });
        QVERIFY(value);
        QCOMPARE(value->match.line,4);
        QCOMPARE(value->match.offset,300007);
    }

    void reloadMovedAndRemovedHit()
    {
        QWidget parent;
        parent.resize(720,480);
        parent.show();
        const auto theme=themeFor(false);
        QList<palette::Entry> data{
            {"first.md",{},"/first.md",QString(300000,'x')+"\n散步"},
            {"second.md",{},"/second.md","散步"}};
        CommandPalette picker(&parent,theme,[&](Scope){return data;},
                              [](const QString &){return QIcon{};},{});
        std::optional<CommandPalette::Selection> value;
        use(parent,[&]{value=picker.open(Scope::Text);},[&](QDialog *box,QLineEdit *query,QListView *list) {
            query->setText("散步");
            QTRY_COMPARE(list->model()->rowCount(),2);
            QTest::keyClick(query,Qt::Key_Down);
            QCOMPARE(list->currentIndex().data().toString(),"second.md");
            data.last().text.prepend("在河边\n");
            picker.reload();
            QTRY_COMPARE(list->currentIndex().data().toString(),"second.md");
            QCOMPARE(list->currentIndex().data(ResultDelegate::LineNumber).toInt(),2);
            data.removeLast();
            picker.reload();
            QTest::keyClick(query,Qt::Key_Return);
            QTRY_COMPARE(list->model()->rowCount(),1);
            QVERIFY(box->isVisible());
            box->reject();
        });
        QVERIFY(!value);
    }

    void composingCancelsPendingEnter()
    {
        QWidget parent;
        parent.resize(720,480);
        parent.show();
        const auto theme=themeFor(false);
        CommandPalette picker(&parent,theme,[](Scope) {
            return QList<palette::Entry>{{"路.md",{},"/路.md",QString(300000,'x')+"\n码头"}};
        },[](const QString &){return QIcon{};},{});
        std::optional<CommandPalette::Selection> value;
        use(parent,[&]{value=picker.open(Scope::Text);},[](QDialog *box,QLineEdit *query,QListView *list) {
            query->setText("码");
            QTest::keyClick(query,Qt::Key_Return);
            QInputMethodEvent composing("tou",{});
            QApplication::sendEvent(query,&composing);
            QTRY_COMPARE(list->model()->rowCount(),1);
            QVERIFY(box->isVisible());
            QInputMethodEvent commit;
            commit.setCommitString("头");
            QApplication::sendEvent(query,&commit);
            QCOMPARE(query->text(),"码头");
            QTest::keyClick(query,Qt::Key_Return);
        });
        QVERIFY(value);
        QCOMPARE(value->query.term,"码头");
    }

    void switchAndKeepResult()
    {
        QWidget parent;
        parent.resize(560,410);
        parent.show();
        const auto theme=themeFor(true);
        QList<palette::Entry> data{{"草稿.md",{},{},"第一个草稿","draft1"},
                          {"草稿.md",{},{},"第二个草稿","draft2"}};
        CommandPalette picker(&parent,theme,[&](Scope) {return data;},
                              [](const QString &){return QIcon{};},{});
        std::optional<CommandPalette::Selection> value;
        use(parent,[&] {value=picker.open(Scope::Quick);},[&](QDialog *box,QLineEdit *query,QListView *list) {
            query->setText("草稿");
            QTest::keyClick(query,Qt::Key_Tab);
            auto *bar=box->findChild<QTabBar *>("paletteScopes");
            QCOMPARE(bar->currentIndex(),int(Scope::Text));
            QTest::keyClick(query,Qt::Key_Backtab,Qt::ShiftModifier);
            QCOMPARE(bar->currentIndex(),int(Scope::Quick));
            QTest::keyClick(query,Qt::Key_Tab);
            QCOMPARE(bar->currentIndex(),int(Scope::Text));
            QCOMPARE(query->text(),"草稿");
            QTest::keyClick(query,Qt::Key_Down);
            QCOMPARE(list->currentIndex().row(),1);
            data.prepend({"草稿.md",{},{},"插入草稿","draft0"});
            picker.reload();
            QCOMPARE(list->currentIndex().row(),2);
            QTest::keyClick(query,Qt::Key_Return);
        });
        QVERIFY(value);
        QCOMPARE(value->entry.tabId,"draft2");
    }

    void writingMetrics()
    {
        const QString sample="星光 🌊\nInk\n \n𠀀";
        const auto stats=measureText(sample);
        QCOMPARE(stats.characters,12);
        QCOMPARE(stats.nonSpace,7);
        QCOMPARE(stats.words,4);
        QCOMPARE(stats.lines,4);
        QCOMPARE(stats.paragraphs,2);
        QCOMPARE(stats.readingMinutes(),1);
        for (int i=1;i<=stats.characters+1;++i) {
            const auto offset=columnOffset(sample,i);
            QCOMPARE(characterCount(QStringView(sample).left(offset)),i-1);
        }
        QCOMPARE(measureText({}).readingMinutes(),0);
        QCOMPARE(measureText(u" \n\n   ").paragraphs,0);
    }

    void statisticsAndPositionButtons()
    {
        MainWindow window;
        window.resize(980,660);
        window.show();
        window.activateWindow();
        auto *editor=window.findChild<MarkdownEditor *>();
        editor->load("🌊波浪\n\n另一个段落");
        window.findChild<QAction *>("action.source")->trigger();
        auto *stats=window.findChild<QToolButton *>("statisticsButton");
        auto *position=window.findChild<QToolButton *>("cursorButton");
        QTRY_VERIFY(stats && stats->isVisible() && position && position->isVisible());
        use(window,[&] {position->click();},[](QDialog *,QLineEdit *query,QListView *) {
            QVERIFY(query->text().startsWith(':'));
            QVERIFY(query->hasSelectedText());
            query->setText(":1:2");
            QTest::keyClick(query,Qt::Key_Return);
        });
        QCOMPARE(editor->textCursor().position(),2);
        QTRY_VERIFY(position->text().contains('2'));
        auto cursor=editor->textCursor();
        cursor.setPosition(4,QTextCursor::KeepAnchor);
        editor->setTextCursor(cursor);
        const auto copyStats=[&] {
            auto *box=window.findChild<QDialog *>("documentStatistics");
            if (!box) {
                if (auto *popup=QApplication::activePopupWidget()) popup->close();
                QFAIL("Statistics dialog did not open");
            }
            auto *copy=box->findChild<QToolButton *>("copyStatistics");
            if (!copy) {box->reject(); QFAIL("Missing copy statistics");}
            copy->click();
        };
        QTimer::singleShot(0,&window,copyStats);
        stats->click();
        const auto rows=QApplication::clipboard()->text().split('\n');
        QCOMPARE(rows.size(),7);
        QCOMPARE(rows.at(2).split('\t').last(),"2");
        QCOMPARE(editor->textCursor().selectedText(),"波浪");
        window.findChild<QAction *>("action.preview")->trigger();
        auto *preview=window.findChild<MarkdownPreview *>();
        QTRY_VERIFY(preview && preview->isVisible());
        QVERIFY(!position->isVisible());
        preview->setTextCursor(preview->document()->find("另一个"));
        QCOMPARE(preview->textCursor().selectedText(),"另一个");
        QTimer::singleShot(0,&window,copyStats);
        stats->click();
        const auto reading=QApplication::clipboard()->text().split('\n');
        QCOMPARE(reading.size(),7);
        QCOMPARE(reading.at(2).split('\t').last(),"3");
        window.findChild<QAction *>("action.source")->trigger();
        editor->jumpTo(0);
        window.resize(480,340);
        QTRY_VERIFY(!position->isVisible());
        editor->moveCursor(QTextCursor::End);
        window.resize(980,660);
        QTRY_VERIFY(position->isVisible());
        QCOMPARE(position->text(),MainWindow::tr("行 %1，列 %2").arg(3).arg(6));
    }

    void unsavedAndFileLocation()
    {
        QFile file(sandbox.filePath("笔记 one.txt"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("one\n🌊中文最后\ntail");
        file.close();
        MainWindow window;
        window.show();
        window.activateWindow();
        QTRY_VERIFY(window.isActiveWindow());
        QVERIFY(window.openPath(file.fileName()));
        auto *editor=window.findChild<MarkdownEditor *>();
        QVERIFY(editor);
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText(" 增补内容");
        const auto go=[&](const QString &action,const QString &input) {
            use(window,[&] {window.findChild<QAction *>("action."+action)->trigger();},
                [&](QDialog *,QLineEdit *query,QListView *) {
                    query->setText(input);
                    QTest::keyClick(query,Qt::Key_Return);
                });
        };
        go("quick",":2:2");
        QCOMPARE(editor->textCursor().blockNumber(),1);
        QCOMPARE(editor->textCursor().positionInBlock(),2);
        go("quick","笔记 one.txt:999:999");
        QCOMPARE(editor->textCursor().position(),editor->source().size());
        go("fullSearch","增补内容");
        QCOMPARE(editor->textCursor().selectedText(),"增补内容");
        QCOMPARE(editor->textCursor().blockNumber(),2);
        const auto cursor=editor->textCursor();
        use(window,[&] {window.findChild<QAction *>("action.quick")->trigger();},
            [](QDialog *,QLineEdit *query,QListView *) {
                query->setText(":1");
                QTest::keyClick(query,Qt::Key_Escape);
            });
        QCOMPARE(editor->textCursor().anchor(),cursor.anchor());
        QCOMPARE(editor->textCursor().position(),cursor.position());
    }
};

QTEST_MAIN(PaletteTest)
#include "palette_test.moc"
