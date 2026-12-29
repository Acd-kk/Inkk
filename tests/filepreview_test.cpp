#include "documents/archive.h"
#include "integrations/desktop.h"
#include "preview/filepreview.h"
#include "app/mainwindow.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "preview_samples.h"
#include <QAction>
#include <QBuffer>
#include <QDesktopServices>
#include <QLabel>
#include <QListWidget>
#include <QLineEdit>
#include <QSignalSpy>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>
#include <QTextDocument>
#include <QToolButton>
#include <QTreeWidget>
#include <QtConcurrent/QtConcurrentRun>

using namespace inkk;

class FilePreviewTest : public QObject {
    Q_OBJECT
    QTemporaryDir root;
    WritingStyle style;
    QString word,pdf,picture,other;

    FilePreview previewOf(const QString &name,const QByteArray &data)
    {
        const auto path=root.filePath(name);
        if (!samples::write(path,data)) return {};
        return loadFilePreview(path,style);
    }
private slots:
    void initTestCase()
    {
        QVERIFY(root.isValid());
        QCoreApplication::setOrganizationName("InkkTests");
        QCoreApplication::setApplicationName("FilePreviewTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,root.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,root.path());
        style.colors=themeFor(false);
        word=root.filePath("工程经济学.docx");
        pdf=root.filePath("上课安排.pdf");
        picture=root.filePath("示意图.png");
        other=root.filePath("不可执行.exe");
        QVERIFY(samples::write(word,samples::lecture(style)));
        QVERIFY(samples::pdf(pdf));
        QImage photo(640,360,QImage::Format_RGB32);
        photo.fill(QColor("#325b69"));
        QVERIFY(photo.save(picture));
        QVERIFY(samples::write(other,QByteArray("MZ\0\0\1",5)));
    }

    void officeTextAndImages()
    {
        const auto lecture=QtConcurrent::run(loadFilePreview,word,style,0).result();
        QCOMPARE(lecture.kind,PreviewKind::Word);
        QVERIFY2(lecture.html.contains("<h1"),qPrintable(lecture.html.left(400)));
        QCOMPARE(lecture.html.count("<table"),2);
        QVERIFY(lecture.html.contains("计息方式或问题"));
        QCOMPARE(lecture.images.size(),20);
        QTextDocument doc;
        showFilePreview(&doc,lecture,word,style,{680,400},1.);
        QVERIFY(doc.toPlainText().contains("已知还款能力"));
        QVERIFY(doc.firstBlock().blockFormat().headingLevel()==1);
        const auto image=doc.resource(QTextDocument::ImageResource,QUrl("inkk-file:/media/0"));
        QVERIFY(image.isValid() && !image.value<QImage>().isNull());
        QVERIFY(doc.size().height()>300);
        QVERIFY(!doc.isModified());

        QFile photo(picture);
        QVERIFY(photo.open(QIODevice::ReadOnly));
        Package docx;
        docx.add("word/document.xml","<w:document xmlns:w=\"urn:word\" xmlns:a=\"urn:drawing\" xmlns:r=\"urn:rel\"><w:body>"
                 "<w:p><w:r><w:rPr><w:b/></w:rPr><w:t>中文 &amp; &lt;文字&gt;</w:t></w:r>"
                 "<w:r><w:t xml:space=\"preserve\"> </w:t></w:r><w:r><w:t>text</w:t></w:r>"
                 "<w:del><w:r><w:t>已删</w:t></w:r></w:del><w:r><w:drawing><a:blip r:embed=\"pic\"/>"
                 "<a:blip r:embed=\"remote\"/></w:drawing></w:r></w:p></w:body></w:document>");
        docx.add("word/_rels/document.xml.rels","<Relationships><Relationship Id=\"pic\" Target=\"media/A.png\"/>"
                 "<Relationship Id=\"remote\" Target=\"https://example.invalid/image.png\" TargetMode=\"External\"/></Relationships>");
        docx.add("word/media/A.png",photo.readAll());
        auto illustrated=previewOf("图文.docx",docx.finish());
        QCOMPARE(illustrated.images.size(),1);
        QCOMPARE(illustrated.images[0].size(),QSize(640,360));
        QVERIFY(illustrated.html.contains("<b>中文 &amp; &lt;文字&gt;</b>"));
        QVERIFY2(illustrated.html.contains("&nbsp;text"),qPrintable(illustrated.html.left(320)));
        QVERIFY(!illustrated.html.contains("已删") && !illustrated.html.contains("https:"));
    }

    void documentsAndSlides()
    {
        auto sheet=previewOf("利率.xlsx",samples::spreadsheet());
        QCOMPARE(sheet.kind,PreviewKind::Spreadsheet);
        QVERIFY2(sheet.html.contains("还款计划") && sheet.html.contains("本金"),qPrintable(sheet.html));
        QVERIFY(sheet.html.contains("12000") && sheet.html.contains("首次还款"));
        QVERIFY(sheet.html.contains("<td></td>") && sheet.html.contains("&lt;更新&gt;"));
        const auto deck=previewOf("复习.pptx",samples::slides());
        QCOMPARE(deck.kind,PreviewKind::Slides);
        QVERIFY2(deck.html.contains("课程 2 讲义"),qPrintable(deck.html));
        QVERIFY(deck.html.indexOf("课程 2 讲义")<deck.html.indexOf("课程 10 讲义"));
        Package odt;
        odt.add("mimetype","application/vnd.oasis.opendocument.text");
        odt.add("content.xml","<office:document-content xmlns:office=\"urn:o\" xmlns:text=\"urn:t\">"
                 "<office:body><office:text><text:h>复习提纲</text:h><text:p>每月计息</text:p>"
                 "</office:text></office:body></office:document-content>");
        auto text=previewOf("提纲.odt",odt.finish());
        QCOMPARE(text.kind,PreviewKind::Word);
        QVERIFY(text.html.contains("复习提纲") && text.html.contains("每月计息"));
    }

    void wordListRoundTrip()
    {
        const auto book=compose("9. 开始\n1. 继续\n  5. 子项\n  1. 下一项\n7. 退出子项\n"
                                "- [x] 完成\n4. 新列表\n- 普通项目",{},style);
        const auto file=previewOf("编号.docx",wordFile(book));
        QCOMPARE(file.kind,PreviewKind::Word);
        QTextDocument doc;
        showFilePreview(&doc,file,{},style,{640,480},1.);
        const auto text=doc.toPlainText().simplified();
        for (const auto label:{"9. 开始","10. 继续","5. 子项","6. 下一项","7. 退出子项","4. 新列表","• 普通项目"})
            QVERIFY2(text.contains(label),qPrintable(text));
    }

    void emptyAndMixedListItems()
    {
        Package docx;
        docx.add("word/numbering.xml",R"(<w:numbering xmlns:w="urn:word">
            <w:abstractNum w:abstractNumId="1">
                <w:lvl w:ilvl="0"><w:numFmt w:val="bullet"/></w:lvl>
                <w:lvl w:ilvl="1"><w:numFmt w:val="decimal"/><w:start w:val="4"/></w:lvl>
            </w:abstractNum>
            <w:num w:numId="7"><w:abstractNumId w:val="1"/></w:num>
        </w:numbering>)");
        docx.add("word/document.xml",R"(<w:document xmlns:w="urn:word"><w:body>
            <w:p><w:pPr><w:numPr><w:numId w:val="7"/></w:numPr></w:pPr><w:r><w:t>A</w:t></w:r></w:p>
            <w:p><w:pPr><w:numPr><w:ilvl w:val="1"/><w:numId w:val="7"/></w:numPr></w:pPr></w:p>
            <w:p><w:pPr><w:numPr><w:ilvl w:val="1"/><w:numId w:val="7"/></w:numPr></w:pPr><w:r><w:t>B</w:t></w:r></w:p>
            <w:p><w:pPr><w:numPr><w:numId w:val="7"/></w:numPr></w:pPr><w:r><w:t>C</w:t></w:r></w:p>
            <w:p><w:pPr><w:numPr><w:ilvl w:val="1"/><w:numId w:val="7"/></w:numPr></w:pPr><w:r><w:t>D</w:t></w:r></w:p>
        </w:body></w:document>)");
        const auto file=previewOf("空编号.docx",docx.finish());
        QCOMPARE(file.kind,PreviewKind::Word);
        QTextDocument doc;
        showFilePreview(&doc,file,{},style,{640,480},1.);
        const auto text=doc.toPlainText().simplified();
        QVERIFY2(text.contains("• A 4. 5. B • C 4. D"),qPrintable(text));
    }

    void matrixKeepsRowsAndColumns()
    {
        Package docx;
        docx.add("word/document.xml",R"(<w:document xmlns:w="urn:word" xmlns:m="urn:math"><w:body>
            <w:p><m:oMath><m:m>
            <m:mr><m:e><m:r><m:t>1</m:t></m:r></m:e><m:e><m:r><m:t>2</m:t></m:r></m:e></m:mr>
            <m:mr><m:e><m:r><m:t>3</m:t></m:r></m:e><m:e><m:r><m:t>4</m:t></m:r></m:e></m:mr>
            </m:m></m:oMath></w:p></w:body></w:document>)");
        const auto file=previewOf("矩阵.docx",docx.finish());
        QCOMPARE(file.images.size(),1);
        const auto expected=renderFigure(FigureType::InlineMath,R"(\begin{matrix}1 & 2 \\ 3 & 4\end{matrix})",{},style.colors);
        QVERIFY2(expected.valid(),qPrintable(expected.error));
        QCOMPARE(file.images.first().size(),expected.pixels.size());
    }

    void archiveAndInvalidData()
    {
        QDir folder(root.path());
        QVERIFY(folder.mkdir("sub"));
        Package archive;
        archive.add("../outside.txt","unpacked");
        archive.add("<a&b>.txt","test");
        auto data=archive.finish();
        auto list=previewOf("sub/旧题.zip",data);
        QCOMPARE(list.kind,PreviewKind::Archive);
        QVERIFY(list.html.contains("&lt;a&amp;b&gt;.txt"));
        QVERIFY(!folder.exists("outside.txt"));
        Archive reader(root.filePath("sub/旧题.zip"));
        QVERIFY(reader.valid());
        QCOMPARE(reader.part("<a&b>.txt"),QByteArray("test"));
        QVERIFY(reader.part("<a&b>.txt",2).isEmpty());
        QCOMPARE(previewOf("坏.zip",data.chopped(14)).kind,PreviewKind::Details);
        const auto offset=data.indexOf("PK\x01\x02");
        QVERIFY(offset>0);
        data[offset+16]^=1;
        QVERIFY(samples::write(root.filePath("crc.zip"),data));
        Archive corrupt(root.filePath("crc.zip"));
        QVERIFY(corrupt.valid() && corrupt.part("../outside.txt").isEmpty());
        Package unsafe;
        unsafe.add("word/document.xml","<!DOCTYPE r [<!ENTITY e \"bad\">]><document><body><p><t>&e;</t></p></body></document>");
        auto blocked=previewOf("unsafe.docx",unsafe.finish());
        QVERIFY(blocked.html.isEmpty() && !blocked.message.isEmpty());
        QVERIFY(!previewFormat(other));
        QVERIFY(!openWithDefaultApplication(other));
        const auto binary=loadFilePreview(other,style);
        QCOMPARE(binary.kind,PreviewKind::Details);
        QTextDocument doc;
        showFilePreview(&doc,binary,other,style,{540,360},1.);
        QVERIFY(doc.toPlainText().contains("不可执行.exe") && !doc.toPlainText().contains("MZ"));
    }

    void pageRendering()
    {
        const auto photo=loadFilePreview(picture,style);
        QCOMPARE(photo.kind,PreviewKind::Picture);
        QCOMPARE(photo.page.size(),QSize(640,360));
#ifdef INKK_PDF_PREVIEW
        const auto first=QtConcurrent::run(loadFilePreview,pdf,style,0).result();
        QCOMPARE(first.kind,PreviewKind::Pdf);
        QVERIFY2(!first.page.isNull(),qPrintable(first.message));
        QCOMPARE(first.pages,2);
        QCOMPARE(first.pageNumber,0);
#ifndef Q_OS_WIN
        // Qt PDF renders into our pixel buffer. The Windows system renderer
        // can scale its output with the display.
        QVERIFY2(first.page.width()<=1800 && first.page.height()<=2500,
                 qPrintable(QString("%1 x %2").arg(first.page.width()).arg(first.page.height())));
#endif
        const auto last=QtConcurrent::run(loadFilePreview,pdf,style,5).result();
        QCOMPARE(last.pageNumber,1);
        QCOMPARE(last.page.size(),first.page.size());
        QVERIFY(first.page!=last.page);
#else
        const auto fallback=loadFilePreview(pdf,style);
        QCOMPARE(fallback.kind,PreviewKind::Pdf);
        QVERIFY(!fallback.message.isEmpty() && !fallback.paged() && fallback.page.isNull());
#endif
        const auto broken=previewOf("invalid.pdf","%PDF-1.7\nincomplete");
        QCOMPARE(broken.kind,PreviewKind::Pdf);
        QVERIFY(!broken.message.isEmpty() && !broken.paged() && broken.page.isNull());
    }

    void switchingTabsAndDocuments()
    {
        QSettings().clear();
        MainWindow window;
        window.resize(1060,720);
        window.show();
        auto *editor=window.findChild<MarkdownEditor *>("editor");
        auto *preview=window.findChild<MarkdownPreview *>();
        auto act=[&](QString key){return window.findChild<QAction *>("action."+key);};
        QVERIFY(editor && preview);
        const auto original=root.filePath("内容.md");
        QVERIFY(samples::write(original,"# 课堂记录\n"));
        QVERIFY(window.openPath(original));
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("未保存");
        QFile src(word);
        QVERIFY(src.open(QIODevice::ReadOnly));
        const auto bytes=src.readAll();
        src.close();
        QVERIFY(window.openPath(word));
        QTRY_VERIFY_WITH_TIMEOUT(!preview->loadingFile(),15000);
        QVERIFY(preview->isVisible() && editor->isHidden() && editor->isReadOnly());
        QVERIFY(preview->toPlainText().contains("资金的时间价值"));
        QVERIFY(!window.findChild<QToolButton *>("saveButton")->isVisible());
        auto *outline=window.findChild<QListWidget *>("outline");
        QVERIFY(outline && outline->count()==3);
        QCOMPARE(outline->item(2)->text(),"资金的时间价值");
        QCOMPARE(preview->headingPositions().size(),3);
        preview->scrollToHeading(2);
        QVERIFY(preview->verticalScrollBar()->value()>0);
        preview->verticalScrollBar()->setValue(0);
        for (auto key:{"edit","split","source","save","saveAs","export","assistant","replace","bold"}) {
            QVERIFY2(act(key) && !act(key)->isEnabled(),key);
            act(key)->trigger();
        }
        QCOMPARE(preview->filePath(),word);
        QTest::keyClick(preview,Qt::Key_1,Qt::ControlModifier);
        QVERIFY(editor->isHidden());
        QVERIFY(preview->find("每月计息"));
        auto *zoom=window.findChild<QToolButton *>("zoomIn");
        QVERIFY(zoom && zoom->isVisible());
        zoom->click();
        QVERIFY(preview->fileZoom()>1.);
        act("resetSize")->trigger();
        QCOMPARE(preview->fileZoom(),1.);
        QVERIFY(window.openPath(picture));
        QTRY_VERIFY(!preview->loadingFile());
        QCOMPARE(preview->fileContent().kind,PreviewKind::Picture);
        QVERIFY(!act("find")->isEnabled());
        for (int i=0;i<7;++i) zoom->click();
        QTRY_VERIFY(preview->horizontalScrollBar()->maximum()>0);
        QVERIFY(window.openPath(other));
        QTRY_VERIFY(!preview->loadingFile());
        QVERIFY(preview->toPlainText().contains("不可执行.exe"));
        QVERIFY(window.openPath(pdf));
        QVERIFY(window.openPath(original));
        QVERIFY(!editor->isReadOnly() && editor->isVisible());
        QVERIFY(act("save")->isEnabled() && act("source")->isEnabled());
        QVERIFY(act("find")->isEnabled() && window.findChild<QToolButton *>("saveButton")->isVisible());
        QCOMPARE(editor->source(),QString("# 课堂记录\n未保存"));
        QTest::qWait(180);
        QVERIFY(preview->filePath().isEmpty() && !preview->isVisible());
        QVERIFY(src.open(QIODevice::ReadOnly));
        QCOMPARE(src.readAll(),bytes);
#ifdef INKK_PDF_PREVIEW
        QVERIFY(window.openPath(pdf));
        QTRY_VERIFY_WITH_TIMEOUT(!preview->loadingFile(),15000);
        auto *next=window.findChild<QToolButton *>("pageNext");
        auto *back=window.findChild<QToolButton *>("pageBack");
        QVERIFY(next && back && next->isVisible() && !back->isEnabled());
        next->click();
        QTRY_VERIFY_WITH_TIMEOUT(!preview->loadingFile(),15000);
        QCOMPARE(preview->fileContent().pageNumber,1);
        QVERIFY(!next->isEnabled() && back->isEnabled());
        QVERIFY(window.openPath(original) && window.openPath(pdf));
        QTRY_VERIFY_WITH_TIMEOUT(!preview->loadingFile(),15000);
        QCOMPARE(preview->fileContent().pageNumber,1);
        QTest::keyClick(preview,Qt::Key_PageUp);
        QTRY_VERIFY_WITH_TIMEOUT(!preview->loadingFile(),15000);
        QCOMPARE(preview->fileContent().pageNumber,0);
#endif
    }

    void lazyWorkspace()
    {
        QTemporaryDir folder;
        QDir dir(folder.path());
        QVERIFY(dir.mkpath("web/node_modules/库") && dir.mkpath(".git") && dir.mkpath("api/node_modules/包/lib"));
        QVERIFY(samples::write(dir.filePath("api/node_modules/包/lib/another.js"),"// child"));
        QVERIFY(samples::write(dir.filePath("web/node_modules/库/入口.js"),"export default true"));
        QVERIFY(samples::write(dir.filePath("web/node_modules/库/资料.zip"),samples::materials()));
        QVERIFY(samples::write(dir.filePath("课件.docx"),samples::lecture(style)));
        QVERIFY(samples::write(dir.filePath(".git/config"),"[core]"));
        QSettings().clear();
        MainWindow window;
        window.show();
        auto *tree=window.findChild<QTreeWidget *>("documents");
        auto find=[tree](QString name){return tree->findItems(name,Qt::MatchExactly|Qt::MatchRecursive);};
        QVERIFY(window.openPath(dir.path()));
        QTRY_COMPARE(find("课件.docx").size(),1);
        QVERIFY(find(".git").isEmpty());
        QCOMPARE(find("node_modules").size(),2);
        QVERIFY(find("入口.js").isEmpty());
        tree->expandItem(find("web").first());
        tree->expandItem(find("web").first()->child(0));
        QTRY_COMPARE(find("库").size(),1);
        tree->expandItem(find("库").first());
        QTRY_COMPARE(find("入口.js").size(),1);
        QTRY_COMPARE(find("资料.zip").size(),1);
        auto *item=find("资料.zip").first();
        QTest::mouseClick(tree->viewport(),Qt::LeftButton,{},tree->visualItemRect(item).center());
        auto *preview=window.findChild<MarkdownPreview *>();
        QTRY_VERIFY(preview->toPlainText().contains("历年试题"));
        auto *index=window.findChild<WorkspaceIndex *>();
        QVERIFY(index);
        QSignalSpy rescanned(index,&WorkspaceIndex::changed);
        window.findChild<QAction *>("action.refresh")->trigger();
        QTRY_VERIFY(!rescanned.isEmpty());
        QTRY_COMPARE(find("资料.zip").size(),1);
        QVERIFY(window.openPath(dir.filePath("api/node_modules/包/lib/another.js")));
        QTRY_COMPARE(find("another.js").size(),1);
        QTRY_VERIFY(tree->currentItem() && tree->currentItem()->text(0)=="another.js");
        QVERIFY(find("another.js").first()->parent()->isExpanded());
        window.findChild<QAction *>("action.hidden")->trigger();
        QTRY_COMPARE(find(".git").size(),1);
        tree->expandItem(find(".git").first());
        QTRY_COMPARE(find("config").size(),1);
        window.findChild<QAction *>("action.hidden")->trigger();
        QTRY_VERIFY(find(".git").isEmpty());
        bool found=false;
        QTimer::singleShot(0,&window,[&]{
            auto *box=window.findChild<QDialog *>("commandPalette");
            if (!box) return;
            auto *query=box->findChild<QLineEdit *>("commandSearch");
            auto *items=box->findChild<QListView *>("commandResults");
            query->setText("课件.docx");
            found=items->model()->rowCount()==1;
            if (found) QTest::keyClick(query,Qt::Key_Return);
            else box->reject();
        });
        window.findChild<QAction *>("action.quick")->trigger();
        QVERIFY(found);
        QTRY_VERIFY(preview->toPlainText().contains("名义利率"));
    }

    void quickLook()
    {
        QuickLook look(nullptr);
        QVERIFY(look.openDocument(word,style));
        auto *preview=look.findChild<MarkdownPreview *>();
        QTRY_VERIFY(!preview->loadingFile());
        QVERIFY(preview->toPlainText().contains("计息方式或问题"));
        QVERIFY(look.openDocument(picture,style));
        QTRY_VERIFY(!preview->loadingFile());
        QCOMPARE(preview->fileContent().kind,PreviewKind::Picture);
    }
};
QTEST_MAIN(FilePreviewTest)
#include "filepreview_test.moc"
