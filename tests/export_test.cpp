#include "export/export.h"
#include "documents/package.h"
#include "documents/archive.h"
#include "formula_tables.h"
#include <QTextBlock>
#include <QTextImageFormat>
#include <QAbstractTextDocumentLayout>
#include <QCryptographicHash>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QPainter>
#include <QPicture>
#include <QTemporaryDir>
#include <QTest>
#include <QTextCursor>
#include <QTextDocument>
#include <QUrl>

using namespace inkk;
class ExportTest : public QObject
{
    Q_OBJECT
    QTemporaryDir temporary;
    QDir dir;
    WritingStyle style;
    QString source;
private slots:
    void initTestCase()
    {
        QVERIFY(temporary.isValid());
        dir = QDir(temporary.path());
        if (qEnvironmentVariableIsSet("INKK_EXPORT_SAMPLES")) {
            dir = QDir("published");
            QVERIFY(dir.mkpath("."));
        }
        style.colors = themeFor(false);
        source = QStringLiteral(R"md(# 四月的笔记

一段 **中文** 与 *English*，还有 ==重点== 和 [链接](https://example.org/doc?q=1&x=2)。

> [!TIP]
> 选中文字试试。行内公式 $x_i^2 + y^2$。

## 准备工作

- [x] 记下灵感
- [ ] 写好初稿
- [ ] 检查排版

| 项目 | 数量 | 说明 |
| :--- | ---: | :---: |
| 咖啡 | 2 | 无糖 |
| 花 | 3 | **玫瑰** |

~~~cpp
int total = 2 + 3;
~~~

## 数学公式与图表

$$
\int_0^1 \frac{x^2}{\sqrt{1+x}}\,dx
$$

~~~mermaid
flowchart LR
    A[灵感] --> B[写作] --> C[审阅]
~~~

### 新的一页

)md");
        source += QString("春日的风吹过窗前，带来花香。窗台上那盆薄荷长出了新芽。\n\n").repeated(23);
        source += "## 结尾\n\n最后一段。[^1]\n\n[^1]: 这是一则脚注。";
    }

    void inlineText()
    {
        const auto book = compose("# A\n\n**加粗 *斜体* 结尾**，***一二***。",{},style);
        QString plain;
        for (const auto &r : book.sections[1].runs) plain+=r.text;
        QCOMPARE(plain,"加粗 斜体 结尾，一二。");
        const auto more = compose("[安全](https://example.org) [拒绝](javascript:bad) <script>alert(1)</script>",{},style);
        const auto page = webPage(more);
        QVERIFY(!page.contains("javascript:"));
        QVERIFY(!page.contains("<script>"));
        QVERIFY(page.contains("&lt;script&gt;"));
        const auto doc=compose("# 章节\n\n## 示例\n\n</script><script>window.bad()</script>\n\n## 示例",{},style);
        const auto html=webPage(doc);
        QCOMPARE(html.count("<script>"),1);
        QVERIFY(html.contains("#示例-"));
        const auto js=html.section("<script>",1,1).section("</script>",0,0);
        QVERIFY(!js.contains("window.bad"));
        QVERIFY(js.contains("aria-current"));
        const auto digest=QCryptographicHash::hash(js.toUtf8(),QCryptographicHash::Sha256).toBase64();
        QVERIFY(html.contains("script-src 'sha256-"+QString::fromLatin1(digest)+"'"));
        const auto withoutToc=webPage(doc,false);
        QVERIFY(!withoutToc.contains("<nav>"));
        QVERIFY(!withoutToc.contains("<script>"));
    }

    void localHeadingLinks()
    {
        const auto book=compose("# 操作系统\n\n[[#内存 管理|管理]]、[[#C++|语言]]、[[#小结-1|第二处]]。\n\n"
            "| 章节 |\n| --- |\n| [标题](#C%23) |\n\n"
            "## 内存 管理\n\n## C++\n\n## C#\n\n## 小结\n\n## 小结",{},style);
        QStringList fragments;
        const auto collect=[&](const QList<Run> &runs) {
            for (const auto &run : runs)
                if (!run.link.isEmpty()) fragments.append(QUrl(run.link).fragment(QUrl::FullyDecoded));
        };
        for (const auto &part : book.sections) {
            collect(part.runs);
            for (const auto &row : part.cells)
                for (const auto &cell : row) collect(cell);
        }
        QCOMPARE(fragments,QStringList({"内存-管理","c","小结-1","c-1"}));
        const auto html=webPage(book,false);
        for (const auto &fragment : fragments) {
            QVERIFY(html.contains("id=\""+fragment+"\""));
            QVERIFY(html.contains("href=\""+safeUrl("#"+fragment)+"\""));
        }
    }

    void distinctFootnoteBookmarks()
    {
        const auto book=compose("#\n# Section\n\n正文[^C++]、[^C#]\n\n"
                                "[^C++]: 第一条\n[^C#]: 第二条\n\n## fn-c\n\n"
                                "| 备注 |\n| --- |\n| [^C#] |",{},style);
        QCOMPARE(book.sections[1].id,QString("section"));
        QCOMPARE(book.sections[5].id,QString("fn-c"));
        QCOMPARE(book.sections[3].id,QString("fn-c-1"));
        QCOMPARE(book.sections[4].id,QString("fn-c-2"));
        const auto html=webPage(book,false);
        QCOMPARE(html.count("id=\"fn-c\""),1);
        QCOMPARE(html.count("href=\"#fn-c-1\""),1);
        QCOMPARE(html.count("href=\"#fn-c-2\""),2);
        QFile file(temporary.filePath("footnotes.docx"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(wordFile(book))>0);
        file.close();
        const auto xml=Archive(file.fileName()).part("word/document.xml");
        QCOMPARE(xml.count("w:anchor=\"Inkk2\""),1);
        QCOMPARE(xml.count("w:anchor=\"Inkk3\""),2);
    }

    void literalLineBreakInTable()
    {
        const auto book=compose("| 写法 | 说明 |\n| --- | --- |\n"
                                "| `<br>`<BR />示例 | **上行<br/>下行** |",{},style);
        const auto &row=book.sections.first().cells.last();
        QCOMPARE(row[0].first().text,QString("<br>"));
        QVERIFY(row[0].first().has(Mark::Code));
        QCOMPARE(row[0].last().text,QString("\n示例"));
        QCOMPARE(row[1].first().text,QString("上行\n下行"));
        const auto html=webPage(book,false);
        QVERIFY(html.contains("<code>&lt;br&gt;</code><br>示例"));
        QVERIFY(html.contains("<strong>上行<br>下行</strong>"));
    }

    void wordUsesMeasuredTableAndImageDescriptions()
    {
        QImage image(24,24,QImage::Format_RGB32);
        image.fill(Qt::gray);
        QVERIFY(image.save(temporary.filePath("示例 1.png")));
        const auto book=compose("| 项 | 较长的内容需要更宽的列标题 |\n| --- | --- |\n"
                                "| 1 | ![说明 A & B](示例%201.png) |\n\n"
                                "![同图不同说明](示例%201.png)",temporary.path(),style);
        QCOMPARE(book.assets.size(),1);
        QVERIFY(book.assets.first().figure.valid());
        QFile file(temporary.filePath("columns.docx"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(wordFile(book))>0);
        file.close();
        QDomDocument doc;
        QVERIFY(doc.setContent(Archive(file.fileName()).part("word/document.xml")));
        const auto columns=doc.elementsByTagName("w:gridCol");
        const auto cells=doc.elementsByTagName("w:tcW");
        QCOMPARE(columns.count(),2);
        QCOMPARE(cells.count(),4);
        const auto width=[&](int column) {return columns.at(column).toElement().attribute("w:w").toInt();};
        QVERIFY(width(0)>0 && width(0)<width(1));
        QCOMPARE(width(0)+width(1),11906-2*1320);
        for (int i=0;i<cells.count();++i)
            QCOMPARE(cells.at(i).toElement().attribute("w:w").toInt(),width(i%2));
        const auto descriptions=doc.elementsByTagName("wp:docPr");
        QCOMPARE(descriptions.count(),2);
        QCOMPARE(descriptions.at(0).toElement().attribute("descr"),QString("说明 A & B"));
        QCOMPARE(descriptions.at(1).toElement().attribute("descr"),QString("同图不同说明"));
    }

    void formulasInTables()
    {
        const auto source=Manuscript::parse(samples::conversions);
        const auto table=source.table(source.at(0));
        QCOMPARE(table.rows.size(),7);
        QCOMPARE(table.alignment.size(),3);
        const auto book=composeTable(table,{},style,Resolve::Immediate);
        QVERIFY(!book.pending);
        QVERIFY2(book.warnings.isEmpty(),qPrintable(book.warnings.join('\n')));
        QCOMPARE(book.assets.size(),12);
        const auto &section=book.sections.first();
        for (int row=1;row<=6;++row) {
            for (int column=0;column<2;++column) {
                const auto &runs=section.cells[row][column];
                QCOMPARE(runs.size(),1);
                QVERIFY(runs[0].figure>=0 && runs[0].has(Mark::Math));
                const auto &asset=book.assets[runs[0].figure];
                QVERIFY(asset.figure.valid());
                const auto doc=layoutCell(book,runs,Qt::AlignLeft,false,220);
                const auto fmt=doc->begin().begin().fragment().charFormat();
                QVERIFY(fmt.isImageFormat());
                const auto image=fmt.toImageFormat();
                QVERIFY(image.width()>0 && image.width()<=220.01 && image.height()>0);
                QVERIFY(doc->resource(QTextDocument::ImageResource,QUrl(image.name())).isValid());
                QCOMPARE(doc->toPlainText(),QString(QChar::ObjectReplacementCharacter));
                if (row>=3 && column==1)
                    QVERIFY(officeMath(asset.figure.mathml,false).contains("<m:f>"));
            }
        }
        for (const auto width : {300.,710.,1024.}) {
            const auto widths=tableWidths(book,section,width);
            QCOMPARE(widths.size(),3);
            QVERIFY(qAbs(widths[0]+widths[1]+widths[2]-width)<.05);
            QVERIFY(widths[0]>0 && widths[1]>0 && widths[2]>0);
        }
        const auto rates=compose(samples::rates,{},style);
        QCOMPARE(rates.assets.size(),8);
        const auto &mixed=rates.sections.first().cells[2][2];
        QCOMPARE(mixed.size(),2);
        QCOMPARE(mixed[0].text,QString("约 "));
        QVERIFY(mixed[1].figure>=0);
        const auto cell=layoutCell(rates,mixed,Qt::AlignLeft,false,175);
        QCOMPARE(cell->toPlainText(),QString("约 ")+QChar::ObjectReplacementCharacter);
        QTextDocument rendered;
        typesetDocument(&rendered,rates,710,true);
        QCOMPARE(rendered.toPlainText().count(QChar::ObjectReplacementCharacter),8);
        QVERIFY(!rendered.toPlainText().contains("\\%"));
        const auto html=webPage(rates);
        QCOMPARE(html.count("class=\"inline\""),8);
        QVERIFY(html.contains("约 <img"));
    }

    void paragraphIndent()
    {
        auto writing=style;
        writing.indentParagraphs=true;
        const auto book=compose("# 标题\n\n这是一段正文。\n\n　　自带空格\n\n- 列表\n\n> 引用",{},writing);
        for (const bool preview:{false,true}) {
            QTextDocument doc;
            typesetDocument(&doc,book,600,preview);
            QCOMPARE(doc.find("这是一段正文").blockFormat().textIndent(),writing.size*2.);
            QCOMPARE(doc.find("自带空格").blockFormat().textIndent(),0.);
            QCOMPARE(doc.find("标题").blockFormat().textIndent(),0.);
            QVERIFY(doc.find("列表").blockFormat().textIndent()<0);
        }
        const auto html=webPage(book);
        QCOMPARE(html.count("text-indent:2em"),1);
        QFile file(temporary.filePath("paragraph.docx"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(wordFile(book))>0);
        file.close();
        Archive docx(file.fileName());
        QVERIFY(docx.valid());
        QCOMPARE(docx.part("word/document.xml").count("w:firstLineChars=\"200\""),1);
        QVERIFY(!webPage(compose("正文",{},style)).contains("text-indent:2em"));
    }

    void literalExport()
    {
        const auto text=QStringLiteral("# Not a title\n| a | b |\n|---|---|\n| $x^2$ | **hello** |\n");
        const auto book=composeText(text,"plaintext",style);
        QVERIFY(book.assets.isEmpty());
        QCOMPARE(book.sections.size(),1);
        QTextDocument rendered;
        typesetDocument(&rendered,book,400,true);
        QCOMPARE(rendered.toPlainText(),text);
        const auto html=webPage(book);
        QVERIFY(!html.contains("<table>") && !html.contains("<h1"));
        QVERIFY(html.contains("$x^2$") && html.contains("**hello**"));
    }

    void nativeMath()
    {
        const auto fig = renderFigure(FigureType::Math,R"(\frac{x^2}{\sqrt{1+y}})",{},style.colors);
        QVERIFY2(fig.valid(),qPrintable(fig.error));
        auto math = officeMath(fig.mathml,true);
        QVERIFY2(math.contains("<m:f>") && math.contains("<m:rad>") && math.contains("<m:sSup>"),qPrintable(fig.mathml));
        QVERIFY(officeMath("<math><unknown>1</unknown></math>",true).isEmpty());
        const auto fraction=[](QString thickness) {
            return officeMath(QString("<math><mfrac linethickness=\"%1\"><mi>a</mi><mi>b</mi>"
                                      "</mfrac></math>").arg(thickness),false);
        };
        QVERIFY(fraction("0.5pt").contains("m:val=\"bar\""));
        QVERIFY(fraction("0.00em").contains("m:val=\"noBar\""));
    }

    void diagramIsPaintedOnlyOnItsPage()
    {
        const auto book=compose("~~~mermaid\nflowchart LR\nA[Start] --> B[Finish]\n~~~",{},style);
        QCOMPARE(book.assets.size(),1);
        QTextDocument doc;
        typesetDocument(&doc,book,560);
        QTextCursor cursor=doc.find(QString(QChar::ObjectReplacementCharacter));
        QVERIFY(!cursor.isNull());
        const auto fmt=cursor.charFormat();
        auto *handler=doc.documentLayout()->handlerForObject(fmt.objectType());
        QVERIFY(handler);
        const auto size=handler->intrinsicSize(&doc,cursor.selectionStart(),fmt);
        QVERIFY(size.width()>0 && size.height()>0);
        const auto paint=[&](int y) {
            QPicture picture;
            QPainter painter(&picture);
            painter.translate(66,66-800);
            painter.setClipRect(QRectF(0,800,560,800));
            if (y>=0)
                handler->drawObject(&painter,QRectF(QPointF(0,y),size),&doc,cursor.selectionStart(),fmt);
            painter.end();
            return picture.size();
        };
        const auto empty=paint(-1);
        QCOMPARE(paint(1600),empty);
        QCOMPARE(paint(20),empty);
        QVERIFY(paint(800)>empty);
    }

    void generate_data()
    {
        QTest::addColumn<QString>("extension");
        for (const auto *type : {"html","docx","pdf","png"}) QTest::newRow(type)<<QString(type);
    }

    void generate()
    {
        QFETCH(QString,extension);
        const auto path = dir.filePath("article."+extension);
        auto result = exportFile(path,source,dir.absolutePath(),style,{true,980,1});
        QVERIFY2(result.ok(),qPrintable(result.error));
        QVERIFY2(result.warnings.isEmpty(),qPrintable(result.warnings.join("\n")));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const auto data = f.readAll();
        QVERIFY(data.size()>1200);
        if (extension=="pdf") {
            QVERIFY(data.startsWith("%PDF-"));
            QVERIFY(data.contains("/Outlines"));
            QVERIFY(data.contains("/UseOutlines"));
            QVERIFY(data.contains("/Title <FEFF"));
            // This fixture has equations and a diagram but no raster photos.
            QVERIFY(!data.contains("/Subtype /Image"));
        } else if (extension=="docx") {
            QVERIFY(data.startsWith("PK"));
            QVERIFY(data.contains("word/document.xml"));
            QVERIFY(data.contains("word/media/image"));
            // ZIP catalog entries are plain text. The OOXML payload is DEFLATE
            // compressed and its relationships are checked by check_docx.py.
            QVERIFY(data.contains(".svg") && data.contains(".png"));
        } else if (extension=="html") {
            QVERIFY(data.contains("<nav>"));
            QVERIFY(data.contains("data:image/svg+xml;base64,"));
            QVERIFY(!data.contains("src=\"http"));
            QVERIFY(!data.contains("%11"));
        } else {
            const auto im = QImage::fromData(data);
            QCOMPARE(im.width(),980);
            QVERIFY(im.height()>1500);
        }
    }

    void paginateLongDocument()
    {
        // A heading near a page edge must not invalidate still-unlaid-out
        // paragraphs. Exercise several such breaks with and without bookmarks.
        QString markdown;
        for (int n=1;n<=160;++n)
            markdown+=QString("## Section %1\n\nParagraph %1 alpha beta gamma alpha beta."
                              "\n\nThird paragraph in chapter %1\n\n").arg(n);
        for (bool contents:{false,true}) {
            const auto path=dir.filePath(contents ? "chapters.pdf" : "plain-chapters.pdf");
            ExportSettings options;
            options.contents=contents;
            const auto result=exportFile(path,markdown,dir.absolutePath(),style,options);
            QVERIFY2(result.ok(),qPrintable(result.error));
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto data=file.readAll();
            const auto pages=data.count("/Type /Page")-data.count("/Type /Pages");
            // Even with zero paragraph gaps, 480 lines of at least 26 px
            // need 13 or more pages in the 990.5 px printable A4 area.
            QVERIFY2(pages>=13,qPrintable(QString("PDF truncated to %1 pages").arg(pages)));
            QCOMPARE(data.contains("/UseOutlines"),contents);
        }
    }

    void noClobber()
    {
        QFile file(dir.filePath("unchanged.xyz"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("keep");
        file.close();
        QVERIFY(!exportFile(file.fileName(),"text",{},style).ok());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(),"keep");
    }
};
QTEST_MAIN(ExportTest)
#include "export_test.moc"
