#include "editor/markdowneditor.h"
#include "editor/paperlayout.h"
#include "export/export.h"
#include "preview/markdownpreview.h"
#include "render/pagemetrics.h"
#include "ui/appearance.h"
#include "reading_sample.h"

#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>
#include <QtConcurrentRun>

using namespace inkk;

namespace {
// Sample the middle half at several points, avoiding glyphs at either edge.
// A paragraph-wide fill, a missing rule and a doubled rule all fail this test.
void checkRules(const QImage &image,qreal scale)
{
    QVERIFY(!image.isNull());
    const auto paper=image.pixelColor(image.width()/2,0);
    QList<int> thickness;
    bool inRule=false;
    for (int y=0;y<image.height();++y) {
        bool matches=true;
        for (int i=2;i<=6 && matches;++i) {
            const auto c=image.pixelColor(image.width()*i/8,y);
            matches=qAbs(c.red()-paper.red())+qAbs(c.green()-paper.green())+
                    qAbs(c.blue()-paper.blue())>8;
        }
        if (matches) {
            if (!inRule) thickness.append(0);
            ++thickness.last();
        }
        inRule=matches;
    }
    QCOMPARE(thickness.size(),2);
    for (const int rows:thickness) {
        QVERIFY2(rows<=qCeil(scale)+1,qPrintable(QString("Rule covers %1 raster rows").arg(rows)));
    }
}

void prepare(QTextEdit &area,const WritingStyle &style,QSize size)
{
    area.setAttribute(Qt::WA_DontShowOnScreen);
    auto palette=area.palette();
    palette.setColor(QPalette::Base,style.colors.paper);
    area.setPalette(palette);
    area.resize(size);
    area.show();
}
}

class ReadingTest final : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        installInterfaceStyle();
        qApp->setFont(interfaceFont());
    }

    void separators_data()
    {
        QTest::addColumn<int>("pixels");
        QTest::addColumn<bool>("dark");
        QTest::newRow("small") << 12 << false;
        QTest::newRow("normal") << 18 << false;
        QTest::newRow("large-dark") << 32 << true;
    }

    void separators()
    {
        QFETCH(int,pixels);
        QFETCH(bool,dark);
        WritingStyle style;
        style.size=pixels;
        style.colors=themeFor(dark);
        const QString source="A\n\n---\n\nB\n\n***\n\nC";
        MarkdownEditor editor;
        prepare(editor,style,{760,640});
        editor.configure(style,{},true,false,false);
        editor.load(source);
        editor.moveCursor(QTextCursor::Start);
        MarkdownPreview preview(nullptr,MarkdownPreview::Column::Centered);
        prepare(preview,style,editor.size());
        preview.display(source,{},style);
        for (auto *area:{static_cast<QTextEdit *>(&editor),static_cast<QTextEdit *>(&preview)}) {
            const auto capture=area->viewport()->grab();
            checkRules(capture.toImage(),capture.devicePixelRatio());
        }
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        for (int scale:{1,2}) {
            const auto path=temp.filePath("rule.png");
            const auto result=exportFile(path,source,{},style,{.imageWidth=640,.scale=scale});
            QVERIFY2(result.ok(),qPrintable(result.error));
            checkRules(QImage(path),scale);
        }
#ifdef INKK_PDF_PREVIEW
        if (pixels==18) {
            const auto path=temp.filePath("rule.pdf");
            const auto result=exportFile(path,source,{},style);
            QVERIFY2(result.ok(),qPrintable(result.error));
            const auto pdf=QtConcurrent::run(loadFilePreview,path,style,0).result();
            QVERIFY2(!pdf.page.isNull(),qPrintable(pdf.message));
            checkRules(pdf.page,pdf.page.width()/794.);
        }
#endif
    }

    void taskMarks()
    {
        for (bool dark:{false,true}) {
            WritingStyle style;
            style.colors=themeFor(dark);
            style.size=18;
            MarkdownPreview preview(nullptr,MarkdownPreview::Column::Centered);
            prepare(preview,style,{600,420});
            preview.display("- [ ] Plan\n  - [x] Finished",{},style);
            const auto image=preview.viewport()->grab().toImage();
            preview.selectAll();
            const auto text=preview.textCursor().selectedText();
            QVERIFY(text.contains("☐  Plan") && text.contains("☑  Finished"));
            int tasks=0;
            for (auto b=preview.document()->begin();b.isValid();b=b.next()) {
                if (!b.blockFormat().hasProperty(page::taskChecked)) continue;
                const bool done=b.blockFormat().boolProperty(page::taskChecked);
                QCOMPARE(done,tasks==1);
                // Measure the filled area to the left of the first word.
                // A missing mark or a fallback text glyph cannot fill the box.
                QTextCursor word(b);
                word.setPosition(b.position()+3);
                const auto caret=preview.cursorRect(word);
                const auto dpr=image.devicePixelRatio();
                int ink=0;
                for (int y=caret.center().y()-11;y<=caret.center().y()+11;++y)
                    for (int x=caret.left()-26;x<caret.left()-3;++x)
                        if (image.pixelColor(qRound(x*dpr),qRound(y*dpr))==style.colors.accent) ++ink;
                if (done) QVERIFY2(ink>110,qPrintable(QString::number(ink)));
                else QCOMPARE(ink,0);
                ++tasks;
            }
            QCOMPARE(tasks,2);
        }
    }

    void exportedTaskMarks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        for (bool dark:{false,true}) {
            WritingStyle style;
            style.colors=themeFor(dark);
            style.size=18;
            const auto source=QStringLiteral("- [ ] Plan\n- [x] Finished `code`");
            QTextDocument doc;
            typesetDocument(&doc,compose(source,{},style),538);
            QVERIFY(doc.find("code").charFormat().fontStrikeOut());
            QVERIFY(!doc.begin().blockFormat().boolProperty(page::taskChecked));
            QVERIFY(doc.lastBlock().blockFormat().boolProperty(page::taskChecked));
            // Marker width depends on fallback fonts, including the box font
            // used by the offscreen platform when no fonts are installed.
            const int textX=qRound(640*.08+doc.lastBlock().blockFormat().leftMargin());
            for (int scale:{1,2}) {
                const auto path=dir.filePath("tasks.png");
                auto result=exportFile(path,source,{},style,{.imageWidth=640,.scale=scale});
                QVERIFY2(result.ok(),qPrintable(result.error));
                const QImage image(path);
                QVERIFY(!image.isNull());
                // The checked square has a solid fill even when the selected
                // typeface lacks ballot-box glyphs. No other accent is present
                // in the gutter to the left of the first character.
                int solid=0;
                for (int y=0;y<image.height();++y)
                    for (int x=(textX-26)*scale;x<textX*scale;++x)
                        if (image.pixelColor(x,y)==style.colors.accent) ++solid;
                QVERIFY2(solid>110*scale*scale,qPrintable(QString("ink=%1 x=%2 scale=%3 dark=%4")
                    .arg(solid).arg(textX).arg(scale).arg(dark)));
                QVERIFY(solid<360*scale*scale);
            }
        }
    }

    void missingFootnotesDoNotGuessBookmarks()
    {
        WritingStyle style;
        style.colors=themeFor(false);
        const auto heading=compose("# fn-c\n\n正文[^C++]",{},style);
        const auto &missing=heading.sections.last().runs.last();
        QVERIFY(missing.has(Mark::Footnote));
        QVERIFY(missing.link.isEmpty());
        QVERIFY(webPage(heading,false).contains("正文<sup>C++</sup>"));
        const auto notes=compose("正文[^C++] 和 [^C#]\n\n[^C++]: 有定义",{},style);
        const auto html=webPage(notes,false);
        QCOMPARE(html.count("href=\"#fn-c\""),1);
        QVERIFY(html.contains("<sup>C#</sup>"));
        QVERIFY(notes.sections.first().runs.last().link.isEmpty());
    }

    void sourceJumpUsesClickedOccurrence()
    {
        MarkdownPreview preview;
        WritingStyle style;
        style.colors=themeFor(false);
        prepare(preview,style,{720,650});
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QImage image(30,20,QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(dir.filePath("图 1.png")));
        preview.display("![首图](图%201.png)\n"
                        "正文 $x$\n"
                        "> [!TIP]\n"
                        "> 提示\n"
                        "> 重复 $x$\n\n"
                        "| 表头 | 另一列 |\n"
                        "| --- | --- |\n"
                        "| ![图](图%201.png) | $x$ |\n"
                        "| 第二行 | $x$ |\n\n"
                        "![末图](图%201.png)",dir.path(),style,Resolve::Immediate);
        QList<int> lines;
        connect(&preview,&MarkdownPreview::figureRequested,this,
                [&](const Figure &,const QString &,int line){lines.append(line);});
        for (auto b=preview.document()->begin();b.isValid();b=b.next()) {
            for (auto it=b.begin();!it.atEnd();++it) {
                const auto fmt=it.fragment().charFormat();
                if (fmt.isImageFormat()) preview.anchorClicked(QUrl(fmt.anchorHref()));
            }
        }
        QCOMPARE(lines,QList<int>({0,1,4,8,8,9,11}));
        QList<int> anchors;
        for (const auto &entry:preview.sourceAnchors()) anchors.append(entry.line);
        QVERIFY(anchors.contains(8) && anchors.contains(9));
    }

    void wrappedLists_data()
    {
        QTest::addColumn<int>("pixels");
        QTest::addColumn<int>("width");
        QTest::newRow("narrow") << 16 << 465;
        QTest::newRow("normal") << 18 << 850;
        QTest::newRow("large") << 30 << 660;
    }

    void wrappedLists()
    {
        QFETCH(int,pixels);
        QFETCH(int,width);
        WritingStyle style;
        style.size=pixels;
        style.colors=themeFor(false);
        const auto tail=QString("alpha beta 测试换行 ").repeated(14);
        QString source;
        for (const auto &marker:{"- ","  - ","    - ","123. ","1. ","- [ ] ","- [x] "})
            source+=marker+tail+"\n";
        MarkdownEditor editor;
        prepare(editor,style,{width,610});
        editor.configure(style,{},true,false,false);
        editor.load(source);
        MarkdownPreview preview(nullptr,MarkdownPreview::Column::Centered);
        prepare(preview,style,editor.size());
        preview.display(source,{},style);
        QCOMPARE(preview.viewport()->width(),editor.viewport()->width()-page::gutter);
        int count=0;
        for (auto b=preview.document()->begin();b.isValid();b=b.next()) {
            const auto line=b.blockFormat().intProperty(page::sourceLine);
            const auto src=editor.document()->findBlockByNumber(line);
            QVERIFY(b.text().contains("alpha") && src.isValid());
            if (line==4) {
                QVERIFY(b.text().startsWith("124.  "));
                QVERIFY(src.text().startsWith("1. "));
                QCOMPARE(editor.manuscript().at(line).ordinal,124);
            }
            const auto start=[](const QTextBlock &block) {
                const auto layout=block.layout();
                if (layout->lineCount()<2) return qMakePair(-1.,-1.);
                const auto first=layout->lineAt(0),next=layout->lineAt(1);
                return qMakePair(first.cursorToX(block.text().indexOf("alpha")),next.cursorToX(next.textStart()));
            };
            const auto [a,bx]=start(b);
            const auto [c,dx]=start(src);
            QVERIFY2(a>=0 && c>=0,qPrintable(b.text().left(12)));
            QVERIFY2(qAbs(a-bx)<1.1,qPrintable(QString("Reading %1: %2 vs %3").arg(line).arg(a).arg(bx)));
            QVERIFY2(qAbs(c-dx)<1.1,qPrintable(QString("Writing %1: %2 vs %3").arg(line).arg(c).arg(dx)));
            QVERIFY2(qAbs(a+page::gutter-c)<1.1,qPrintable(QString("Switching %1: %2 vs %3").arg(line).arg(a).arg(c)));
            ++count;
        }
        QCOMPARE(count,7);
    }

    void changingAnOrderedList()
    {
        auto doc=Manuscript::parse("9. first\n1. next\n1. last\n\n3. start");
        QCOMPARE(doc.at(1).ordinal,10);
        QCOMPARE(doc.at(2).ordinal,11);
        QCOMPARE(doc.at(4).ordinal,3);
        QVERIFY(doc.replaceSingleLine(1,"1. edited"));
        QCOMPARE(doc.at(1).ordinal,10);
        QVERIFY(!doc.replaceSingleLine(0,"99. first"));
        doc=doc.replaceLines(0,1,{"99. first"});
        QCOMPARE(doc.at(1).ordinal,100);
        QCOMPARE(doc.at(2).ordinal,101);
        doc=doc.replaceLines(1,1,{"- different"});
        QCOMPARE(doc.at(2).ordinal,1);
        QCOMPARE(doc.at(4).ordinal,3);
    }

    void reflowKeepsTheVisibleSentence()
    {
        MarkdownPreview preview(nullptr,MarkdownPreview::Column::Centered);
        WritingStyle style;
        style.colors=themeFor(false);
        prepare(preview,style,{1120,680});
        const auto text=QString("An unusually long paragraph with more than a screen of text. ").repeated(145);
        preview.display(text,{},style);
        auto *bar=preview.verticalScrollBar();
        QVERIFY(bar->maximum()>1200);
        bar->setValue(bar->maximum()/2);
        const auto anchor=preview.cursorForPosition({8,style.size});
        const int offset=anchor.position();
        const int screenY=preview.cursorRect(anchor).top();
        for (int width:{524,910,670,1040,612}) {
            QSignalSpy complete(&preview,&MarkdownPreview::laidOut);
            preview.resize(width,680);
            QTRY_VERIFY_WITH_TIMEOUT(complete.count()>0,1000);
            QTextCursor cursor(preview.document());
            cursor.setPosition(offset);
            const auto shift=preview.cursorRect(cursor).top()-screenY;
            QVERIFY2(qAbs(shift)<=1,qPrintable(QString("Reading moved %1 pixels at width %2").arg(shift).arg(width)));
        }
        bar->setValue(bar->maximum());
        QSignalSpy reflow(&preview,&MarkdownPreview::laidOut);
        preview.resize(480,680);
        QTRY_VERIFY_WITH_TIMEOUT(reflow.count()>0,1000);
        QCOMPARE(bar->value(),bar->maximum());
    }

    void literalTextStaysLiteral()
    {
        MarkdownPreview preview(nullptr,MarkdownPreview::Column::Centered);
        WritingStyle style;
        style.colors=themeFor(false);
        prepare(preview,style,{650,530});
        preview.display(samples::reading,{},style);
        const auto plain=QString("hello\n\n---\n\n* world");
        preview.display(plain,{},style,Resolve::LocalImages,"plaintext");
        QCOMPARE(preview.toPlainText(),plain);
        for (auto b=preview.document()->begin();b.isValid();b=b.next())
            QVERIFY(!b.blockFormat().boolProperty(page::horizontalRule));
    }
};

QTEST_MAIN(ReadingTest)
#include "reading_test.moc"
