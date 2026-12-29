#include "editor/markdowneditor.h"
#include "editor/paperlayout.h"
#include <QDir>
#include <QInputMethodEvent>
#include <QPainter>
#include <QRandomGenerator>
#include <QScrollBar>
#include <QTest>

using namespace inkk;

namespace {
QImage renderPage(PaperLayout *paper, int caret, qreal scale, const QColor &background,
                  const QTextCursor &selection={})
{
    QImage image((paper->documentSize()*scale).toSize(),QImage::Format_RGB32);
    image.setDevicePixelRatio(scale);
    image.fill(background);
    QPainter painter(&image);
    QAbstractTextDocumentLayout::PaintContext context;
    context.cursorPosition=caret;
    if (selection.hasSelection()) {
        QTextCharFormat highlight;
        highlight.setBackground(Qt::yellow);
        context.selections.append({selection,highlight});
    }
    paper->draw(&painter,context);
    return image;
}

QRect changedPixels(const QImage &a,const QImage &b)
{
    QRect result;
    for (int y=0;y<a.height();++y) {
        const auto *p=reinterpret_cast<const QRgb *>(a.constScanLine(y));
        const auto *q=reinterpret_cast<const QRgb *>(b.constScanLine(y));
        for (int x=0;x<a.width();++x)
            if (p[x]!=q[x]) result|=QRect(x,y,1,1);
    }
    return result;
}
} // namespace

class LayoutTest: public QObject
{
    Q_OBJECT
private slots:
    void textCaret()
    {
        MarkdownEditor edit;
        edit.setAttribute(Qt::WA_DontShowOnScreen);
        edit.resize(530,300);
        edit.show();
        const QString text="固定大小划分，按需分配内存。";
        edit.load(text);
        auto *paper=static_cast<PaperLayout *>(edit.document()->documentLayout());
        for (bool dark : {false,true}) {
            edit.setAppearance(dark,18);
            QCoreApplication::processEvents();
            const auto theme=edit.writingStyle().colors;
            const auto line=edit.document()->begin().layout()->lineAt(0);
            const auto mid=paper->rectFor(0).top()+line.y()+line.height()/2;
            for (qreal scale : {1.5,1.,1.25,1.75,2.}) {
                const auto base=renderPage(paper,-1,scale,theme.paper);
                const auto on=renderPage(paper,3,scale,theme.paper);
                auto stroke=changedPixels(base,on);
                if (scale==1.5 && qEnvironmentVariableIsSet("INKK_DUMP_SAMPLES")) {
                    QDir().mkpath("gallery");
                    const auto sample=on.copy(0,qRound(mid*scale)-38,qRound(305*scale),76);
                    QVERIFY(sample.save(dark?"gallery/caret-dark.png":"gallery/caret.png"));
                    qInfo() << "caret" << stroke << "line" << line.height() << "ascent" << line.ascent()
                            << "midpoint" << mid*scale << "x" << line.cursorToX(3)*scale;
                }
                QCOMPARE(stroke.width(),qRound(scale));
                QVERIFY(qAbs(stroke.height()-18*scale)<=2);
                QVERIFY(qAbs(stroke.center().y()-mid*scale)<3*scale);
                QVERIFY(qAbs(stroke.center().x()-line.cursorToX(3)*scale)<=1.5);
                QCOMPARE(on.pixelColor(stroke.center()),theme.accent);
            }
        }
        QCOMPARE(edit.source(),text);
        QVERIFY(!edit.document()->isModified());
    }

    void paragraphIndent()
    {
        MarkdownEditor edit;
        edit.setAttribute(Qt::WA_DontShowOnScreen);
        edit.resize(420,480);
        edit.show();
        const auto body=QStringLiteral("一条很长的正文，用于检查首行和自动换行后的对齐。").repeated(4);
        const auto source="# 标题\n\n"+body+"\n\n- 列表\n\n　　保留已有缩进";
        edit.load(source);
        auto *paper=static_cast<PaperLayout *>(edit.document()->documentLayout());
        auto line=[&](int row,int n=0){return edit.document()->findBlockByNumber(row).layout()->lineAt(n);};
        const auto base=line(2).x(), heading=line(0).x(), bullet=line(4).x(), spaces=line(6).x();
        auto style=edit.writingStyle();
        style.indentParagraphs=true;
        edit.configure(style,{},true,false,false);
        QCOMPARE(line(2).x(),base+style.size*2);
        QCOMPARE(line(2,1).x(),base);
        QCOMPARE(line(0).x(),heading);
        QCOMPARE(line(4).x(),bullet);
        QCOMPARE(line(6).x(),spaces);
        const auto block=edit.document()->findBlockByNumber(2);
        const auto y=paper->rectFor(2).y()+line(2).y()+line(2).height()*.5;
        QCOMPARE(paper->hitTest({base,y},Qt::FuzzyHit),block.position());
        QCOMPARE(paper->hitTest({line(2).cursorToX(3),y},Qt::FuzzyHit),block.position()+3);
        edit.configure(style,{},false,false,false);
        QCOMPARE(line(2).x(),0.);
        QCOMPARE(edit.source(),source);
        QVERIFY(!edit.document()->isModified() && !edit.document()->isUndoAvailable());
    }

    void caretFollowsLayout()
    {
        MarkdownEditor edit;
        edit.setAttribute(Qt::WA_DontShowOnScreen);
        edit.resize(370,440);
        edit.show();
        const QString text="# 内存分配\n\n- 第一项\n\n"+QString("内存与线程 memory ").repeated(9);
        edit.load(text);
        auto *paper=static_cast<PaperLayout *>(edit.document()->documentLayout());
        auto strokeAt=[&](int cursor) {
            const auto background=edit.writingStyle().colors.paper;
            const auto blank=renderPage(paper,-1,1.5,background);
            return changedPixels(blank,renderPage(paper,cursor,1.5,background));
        };
        for (int em : {12,18,26,36}) {
            edit.setAppearance(false,em);
            const auto heading=strokeAt(2);
            QCOMPARE(heading.height(),qRound(edit.writingStyle().headingSize(1)*1.5));
            const int gap=edit.document()->findBlockByNumber(1).position();
            const auto blank=strokeAt(gap);
            QVERIFY(blank.height()>0 && blank.height()<=qCeil(paper->rectFor(1).height()*1.5));
            const auto item=strokeAt(gap+3);
            QCOMPARE(item.height(),qRound(em*1.5));
            const auto tail=edit.document()->lastBlock();
            const auto last=tail.layout()->lineForTextPosition(tail.length()-1);
            QVERIFY(last.lineNumber()>0);
            const auto end=strokeAt(text.size());
            QVERIFY(qAbs(end.center().x()-last.cursorToX(tail.length()-1)*1.5)<2);
            QVERIFY(qAbs(end.center().y()-(paper->rectFor(4).top()+last.y()+last.height()/2)*1.5)<em*.25);
        }
        edit.configure(edit.writingStyle(),{},false,false,false);
        QCOMPARE(strokeAt(2).height(),54);
        edit.setAppearance(false,18);
        edit.load("正文");
        edit.moveCursor(QTextCursor::End);
        QInputMethodEvent preedit("pin",{{QInputMethodEvent::Cursor,2,1,{}}});
        QApplication::sendEvent(&edit,&preedit);
        const auto stroke=strokeAt(-4);
        const auto line=edit.document()->begin().layout()->lineAt(0);
        QCOMPARE(stroke.width(),2);
        QCOMPARE(stroke.height(),27);
        QVERIFY(qAbs(stroke.center().x()-line.cursorToX(4)*1.5)<2);
        QCOMPARE(edit.source(),"正文");
    }

    void selectionInsideTable()
    {
        MarkdownEditor editor;
        editor.load("| 城市 | 日期 |\n| --- | --- |\n| 上海 | 周五 |");
        auto *layout=static_cast<PaperLayout *>(editor.document()->documentLayout());
        const auto bg=editor.writingStyle().colors.paper;
        const auto empty=renderPage(layout,-1,1.,bg);
        const auto title=renderPage(layout,-1,1.,bg,editor.document()->find("城市"));
        const auto body=renderPage(layout,-1,1.,bg,editor.document()->find("上海"));
        QVERIFY(title!=empty);
        QCOMPARE(body,title);
        QVERIFY(!editor.document()->isModified());
    }

    void escapedLinkLabel()
    {
        MarkdownEditor editor;
        const QString title=QStringLiteral(R"(接口[0]，C:\目录\[1] 和 ])");
        const auto source="见 ["+escapeLinkLabel(title)+"](note.md) 与 [a\\q](other.md)";
        editor.load(source);
        const auto visible=[&] {
            auto text=editor.document()->firstBlock().text();
            const auto ranges=editor.document()->firstBlock().layout()->formats();
            for (const auto &r:ranges) {
                if (r.format.foreground().color().alpha()!=0) continue;
                for (int j=r.start;j<r.start+r.length;++j) text[j]=QChar::Null;
            }
            return text.remove(QChar::Null);
        };
        QCOMPARE(visible(),"见 "+title+" 与 a\\q");
        QCOMPARE(visible(),withoutMarkup(source));
        auto cursor=editor.textCursor();
        cursor.setPosition(source.indexOf("接口"));
        editor.setTextCursor(cursor);
        QCOMPARE(visible(),source.left(source.indexOf(" 与 "))+" 与 a\\q");
        editor.moveCursor(QTextCursor::End);
        QCOMPARE(visible(),withoutMarkup(source));
        editor.configure(editor.writingStyle(),{},false,false,false);
        QCOMPARE(visible(),source);
        QCOMPARE(editor.source(),source);
        QVERIFY(!editor.document()->isModified() && !editor.document()->isUndoAvailable());
    }

    void composingInsideTable()
    {
        MarkdownEditor editor;
        const QString before="| A | B |\n| --- | --- |\n| 一 | 二 |";
        editor.load(before);
        auto *layout=static_cast<PaperLayout *>(editor.document()->documentLayout());
        auto cursor=editor.textCursor();
        cursor.setPosition(before.indexOf("一"));
        editor.setTextCursor(cursor);
        QCOMPARE(layout->rectFor(2).height(),0.);
        QInputMethodEvent compose("di",{});
        QApplication::sendEvent(&editor,&compose);
        QCOMPARE(editor.source(),before);
        QVERIFY(layout->rectFor(2).height()>0);
        QCOMPARE(cursor.block().layout()->preeditAreaText(),"di");
        QInputMethodEvent commit;
        commit.setCommitString("第");
        QApplication::sendEvent(&editor,&commit);
        QCOMPARE(editor.source(),QString(before).replace("一","第一"));
        editor.undo();
        QCOMPARE(editor.source(),before);
    }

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

    void closeFormulaAfterLongList()
    {
        MarkdownEditor live,clean;
        WritingStyle style;
        style.colors=themeFor(false);
        for (auto *ed : {&live,&clean}) {
            ed->setAttribute(Qt::WA_DontShowOnScreen);
            ed->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
            ed->resize(760,480);
            ed->configure(style,{},true,false,false);
            ed->show();
        }
        const auto prefix=QString("1. 周记 **笔记**\n1. _回顾_\n").repeated(50)+"\n";
        live.load(prefix+"$$\n"+QString("a +\n").repeated(30)+"b");
        live.moveCursor(QTextCursor::End);
        const int start=live.source().size();
        auto *a=qobject_cast<PaperLayout *>(live.document()->documentLayout());
        auto *b=qobject_cast<PaperLayout *>(clean.document()->documentLayout());
        QVERIFY(a && b);
        const int opening=prefix.count('\n');
        QCOMPARE(a->model().at(opening).kind,Kind::Text);
        live.replaceRange(start,start,"\n$$\n\n## 附录");
        for (int i=0;i<3;++i) {
            if (i==1) live.undo();
            if (i==2) live.redo();
            QCOMPARE(a->model().at(opening).kind,i==1 ? Kind::Text : Kind::Math);
            clean.load(live.source());
            auto cursor=clean.textCursor();
            cursor.setPosition(live.textCursor().position());
            clean.setTextCursor(cursor);
            b->refresh();
            QCOMPARE(a->model().blocks,b->model().blocks);
            QCOMPARE(a->documentSize(),b->documentSize());
            for (int row=0;row<live.document()->blockCount();++row) {
                QCOMPARE(a->rectFor(row),b->rectFor(row));
                QCOMPARE(a->visibleStart(row),b->visibleStart(row));
                const auto x=live.document()->findBlockByNumber(row);
                const auto y=clean.document()->findBlockByNumber(row);
                QCOMPARE(x.layout()->lineCount(),y.layout()->lineCount());
                QCOMPARE(x.layout()->formats(),y.layout()->formats());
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
