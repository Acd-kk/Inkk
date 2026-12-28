#include "editor/markdowneditor.h"
#include "editor/paperlayout.h"
#include <QRandomGenerator>
#include <QScrollBar>
#include <QTest>

using namespace inkk;

class LayoutTest: public QObject
{
    Q_OBJECT
private slots:
    void syntaxFamilies()
    {
        WritingStyle style;
        style.colors=themeFor(false);
        const auto &t=style.colors;
        for (const auto &language : {"py","Python","python3"}) {
            const auto ranges=codeFormats("return 16 // 2 # example",language,style);
            QCOMPARE(ranges.size(),4);
            QCOMPARE(ranges.last().start,15);
            QCOMPARE(ranges.last().format.foreground().color(),t.subtle);
        }
        auto json=codeFormats("\"url\": \"https://inkk.test/\"", "json",style);
        QCOMPARE(json.size(),2);
        QVERIFY(json.first().format.foreground()!=json.last().format.foreground());
        QVERIFY(codeFormats("const 0 #", "text",style).isEmpty());
        QCOMPARE(codeFormats("SELECT id FROM data WHERE id = 7 -- key","SQL",style).size(),5);
        QCOMPARE(codeFormats("Write-Output $x # note","pwsh",style).size(),3);
        for (const auto &test : QList<QStringList>{
                {"cpp","auto x = 5; /*","*/","const int a = 4;"},
                {"py","'''","'''","def func(a):"},
                {"ts","const x = \x60","\x60","let x = 1"},
                {"html","<!--","-->","<a href='test'>"},
                {"lua","--[[","]]","local a = 3"}}) {
            auto state=CodeState::None;
            codeFormats(test.at(1),test.first(),style,&state);
            QVERIFY(state!=CodeState::None);
            const auto middle=codeFormats("text if 42",test.first(),style,&state);
            QCOMPARE(middle.size(),1);
            QCOMPARE(middle.first().length,10);
            const auto html=codeHtml(test.at(2)+" "+test.at(3),test.first(),style,&state);
            QVERIFY(html.count("<span")>=2);
            QVERIFY(!html.contains("<a href="));
            QCOMPARE(state,CodeState::None);
        }
    }

    void updateCommentExtent()
    {
        MarkdownEditor ed;
        WritingStyle style;
        style.colors=themeFor(false);
        ed.configure(style,{},true,false,false);
        ed.load("~~~cpp\n// opening\nconst int i=3;\n// closing\nconst int j=4;\n~~~\nplain");
        auto firstColor=[&](int line){
            const auto ranges=ed.document()->findBlockByNumber(line).layout()->formats();
            for (const auto &range : ranges) if (range.start==0 && range.format.foreground().color()!=style.colors.ink)
                return range.format.foreground().color();
            return QColor();
        };
        QCOMPARE(firstColor(2),style.colors.accent);
        ed.replaceRange(8,9,"*");
        QCOMPARE(firstColor(2),style.colors.subtle);
        QCOMPARE(firstColor(4),style.colors.subtle);
        const int closing=ed.document()->findBlockByNumber(3).position();
        ed.replaceRange(closing,closing+1,"*");
        QCOMPARE(firstColor(2),style.colors.subtle);
        QCOMPARE(firstColor(4),style.colors.accent);
        ed.undo();
        QCOMPARE(firstColor(4),style.colors.subtle);
        ed.undo();
        QCOMPARE(firstColor(2),style.colors.accent);
    }

    void compareIncrementalParser()
    {
        QRandomGenerator rng(7231);
        const QStringList lines{"# 标题","=== ","A | B","-|-","---","+++","...",
            "- [ ] 清单","> 引用","> [!NOTE]","~~~","~~~cpp","$$","plain","中文","","","[x](#标题)"};
        const QString longGap=QString("middle\n").repeated(393);
        for (const auto &start : QStringList{"---\ntext\n---\nHeading\n===\n","~~~\ncpp\n","$$\n"+longGap+"end\n$$\n"}) {
            auto current=Manuscript::parse(start);
            for (int i=0;i<650;++i) {
                const int at=rng.bounded(int(current.lines.size()));
                const int count=qMin(int(current.lines.size())-at,rng.bounded(1,5));
                QStringList insert;
                const int n=rng.bounded(1,5);
                for (int k=0;k<n;++k) insert.append(lines.at(rng.bounded(int(lines.size()))));
                current=current.replaceLines(at,count,insert);
                const auto full=Manuscript::parse(current.lines.join('\n'));
                QCOMPARE(current.blocks,full.blocks);
                QCOMPARE(current.owner,full.owner);
                QCOMPARE(current.offsets,full.offsets);
            }
        }
    }

    void editSequences_data() {
        QTest::addColumn<bool>("visual");
        QTest::addColumn<uint>("seed");
        QTest::newRow("visual")<<true<<32472u;
        QTest::newRow("source")<<false<<92410u;
        QTest::newRow("boundaries")<<true<<8749u;
    }
    void editSequences()
    {
        QFETCH(bool,visual);
        QFETCH(uint,seed);
        QRandomGenerator random(seed);
        MarkdownEditor live,clean;
        WritingStyle s;
        s.colors=themeFor(false);
        s.size=16;
        const QString initial="---\ntitle: sample\n---\n\n# 片段\n文稿中有 **加粗** 与 _斜体_。\n\n"
            "- [ ] 任务\n1. 有序列表\n\n> [!TIP]\n> 示例\n> 引用\n\n"
            "Heading\n===\n\n|left|right|\n|:---|---:|\n|A|B|\n"
            "\n~~~cpp\nint local = 7;\n~~~\n\n小结\n\n";
        const QStringList changes{"a","📝","中","= ","- ","- [x] ","1. ","\n","\n\n","\n> ","\n## ","# ",
            "~~","~~~","~~~cpp","  ","\x60z\x60","**","---","+++","[!NOTE]","|:","> ",":--:|","|a|b|",
            "text\nnew\nline","---\n\n","==","_mark_","尾"," ","", "", ""};
        for (auto *ed:{&live,&clean}) {
            ed->setAttribute(Qt::WA_DontShowOnScreen);
            ed->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
            ed->resize(782,480);
            ed->configure(s,{},visual,false,false);
            ed->show();
            ed->load(initial);
        }
        auto *a=qobject_cast<PaperLayout *>(live.document()->documentLayout());
        auto *b=qobject_cast<PaperLayout *>(clean.document()->documentLayout());
        QVERIFY(a && b);
        QCoreApplication::processEvents();
        for (int i=0;i<350;++i) {
            if (i%75==74) live.load(initial);
            const int n=live.document()->characterCount()-1;
            int pos=random.bounded(n+1);
            int end=qMin(n,pos+random.bounded(5));
            const auto before=live.source();
            if (pos<n && before[pos].isLowSurrogate()) --pos;
            if (end<n && before[end].isLowSurrogate()) ++end;
            const auto text=changes.at(random.bounded(int(changes.size())));
            if (i%11==9 && live.document()->isUndoAvailable()) live.undo();
            else if (i%11==10 && live.document()->isRedoAvailable()) live.redo();
            else live.replaceRange(pos,end,text);
            const auto expected=Manuscript::parse(live.source());
            const auto &result=live.manuscript();
            const auto message=QString("Step %1, [%2..%3], '%4'\n%5").arg(i).arg(pos).arg(end).arg(text,live.source()).toUtf8();
            QVERIFY2(result.lines==expected.lines,message.constData());
            QVERIFY2(result.offsets==expected.offsets,message.constData());
            QVERIFY2(result.owner==expected.owner,message.constData());
            QVERIFY2(result.blocks==expected.blocks,message.constData());
            clean.load(live.source());
            auto c=clean.textCursor();
            c.setPosition(live.textCursor().position());
            clean.setTextCursor(c);
            b->refresh();
            QVERIFY2(a->documentSize()==b->documentSize(),message.constData());
            for (int j=0;j<expected.lines.size();++j) {
                QVERIFY2(a->rectFor(j)==b->rectFor(j),message.constData());
                QCOMPARE(a->visibleStart(j),b->visibleStart(j));
                const auto x=live.document()->findBlockByNumber(j),y=clean.document()->findBlockByNumber(j);
                QCOMPARE(x.userState(),y.userState());
                QCOMPARE(x.layout()->lineCount(),y.layout()->lineCount());
                if (a->model().at(j).kind==Kind::Code)
                    QVERIFY2(x.layout()->formats()==y.layout()->formats(),message.constData());
                if (a->model().at(j).kind==Kind::Table)
                    QCOMPARE(a->cardRect(a->model().at(j)),b->cardRect(b->model().at(j)));
            }
        }
    }
};
QTEST_MAIN(LayoutTest)
#include "layout_test.moc"
