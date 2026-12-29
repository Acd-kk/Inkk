#include "app/mainwindow.h"
#include "editor/markdowneditor.h"
#include "editor/paperlayout.h"
#include "ui/appearance.h"
#include "testdesktop.h"

#include <QAction>
#include <QApplication>
#include <QFile>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>
#include <QWheelEvent>

using namespace inkk;

class SourceTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir sandbox;
    std::unique_ptr<MainWindow> window;
    MarkdownEditor *editor=nullptr;
    QWidget *gutter=nullptr;

    QAction *action(const QString &key) const
    {
        return window->findChild<QAction *>("action."+key);
    }

    PaperLayout *paper() const
    {
        return static_cast<PaperLayout *>(editor->document()->documentLayout());
    }

    int center(int block,int line=0) const
    {
        const auto run=editor->document()->findBlockByNumber(block).layout()->lineAt(line);
        return qRound(paper()->rectFor(block).top()+run.y()+run.height()/2.)-editor->verticalScrollBar()->value();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(sandbox.isValid());
        qApp->setOrganizationName("InkkTests");
        qApp->setApplicationName("SourceTest");
        installInterfaceStyle();
        qApp->setFont(interfaceFont());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,sandbox.path());
    }

    void init()
    {
        QSettings().clear();
        QSettings().setValue("panel",false);
        window=std::make_unique<MainWindow>();
        window->resize(710,620);
        window->show();
        window->activateWindow();
        editor=window->findChild<MarkdownEditor *>("editor");
        gutter=window->findChild<QWidget *>("sourceGutter");
        QVERIFY(editor && gutter);
        QTRY_VERIFY(editor->hasFocus());
        QVERIFY(!gutter->isVisible());
        QVERIFY(!action("wrapSource")->isEnabled());
        action("source")->trigger();
        QTRY_VERIFY(gutter->isVisible());
        QVERIFY(action("wrapSource")->isEnabled());
        QVERIFY(action("wrapSource")->isChecked());
    }

    void cleanup() { window.reset(); }

    void wrappedLineNumbersAndHitTesting()
    {
        const QString prose=QString("过了一周，回头核对店主的意见与实际结果。").repeated(6);
        const auto text=QString("\n").repeated(93)+prose+"\n\n最后一行";
        editor->load(text);
        auto *doc=editor->document();
        QCOMPARE(doc->blockCount(),96);
        const auto block=doc->findBlockByNumber(93);
        editor->moveCursor(QTextCursor::End);
        editor->verticalScrollBar()->setValue(editor->verticalScrollBar()->maximum());
        QTRY_VERIFY(block.layout()->lineCount()>1);
        const auto next=block.layout()->lineAt(1);
        const auto y=center(93,1);
        QVERIFY(next.x()>block.layout()->lineAt(0).x());
        const auto point=QPoint(qRound(next.cursorToX(next.textStart()+2)),y);
        QCOMPARE(editor->cursorForPosition(point).position(),block.position()+next.textStart()+2);
        QTest::mouseClick(editor->viewport(),Qt::LeftButton,{},point);
        QCOMPARE(editor->textCursor().blockNumber(),93);
        QCOMPARE(editor->textCursor().positionInBlock(),next.textStart()+2);
        QTest::mouseClick(gutter,Qt::LeftButton,{},QPoint(gutter->width()/2,y));
        QCOMPARE(editor->textCursor().selectionStart(),block.position());
        QCOMPARE(editor->textCursor().selectionEnd(),block.next().position());
        QTest::mouseClick(gutter,Qt::LeftButton,Qt::ShiftModifier,QPoint(12,center(95)));
        QCOMPARE(editor->textCursor().selectionStart(),block.position());
        QCOMPARE(editor->textCursor().selectionEnd(),doc->characterCount()-1);
        QCOMPARE(editor->source(),text);
        QVERIFY(!doc->isModified());
    }

    void keepShortQuantitiesTogether()
    {
        for (const QString &quantity : {QString("一周"),QString("12天"),QString("两次")}) {
            const QString prefix="向店主核对当初建议，过了";
            const QString text=prefix+quantity+"，再回头看结果。";
            editor->load(text);
            const auto *layout=editor->document()->begin().layout();
            QCOMPARE(layout->lineCount(),1);
            const int cut=prefix.size()+quantity.size()-1;
            const int width=qCeil(layout->lineAt(0).cursorToX(cut))+3;
            paper()->configure(editor->writingStyle(),{},false,false,10,width,{});
            QVERIFY(layout->lineCount()>1);
            const auto next=layout->lineAt(1);
            QCOMPARE(next.textStart(),prefix.size());
            QVERIFY(next.textLength()>=quantity.size());
            QCOMPARE(editor->source(),text);
            QVERIFY(!editor->document()->isModified());
            paper()->configure(editor->writingStyle(),{},false,false,10,editor->viewport()->width(),{});
        }
    }

    void selectingVeryLongLinesDoesNotJump()
    {
        editor->load(QString("一段很长的文字，").repeated(400)+"\n第二段");
        auto *vertical=editor->verticalScrollBar();
        QVERIFY(vertical->maximum()>100);
        vertical->setValue(100);
        QTest::mouseClick(gutter,Qt::LeftButton,{},QPoint(10,80));
        QCOMPARE(vertical->value(),100);
        QCOMPARE(editor->textCursor().selectionStart(),0);
        QCOMPARE(editor->textCursor().selectionEnd(),editor->document()->lastBlock().position());
        action("wrapSource")->trigger();
        auto *horizontal=editor->horizontalScrollBar();
        QTRY_VERIFY(horizontal->maximum()>100);
        horizontal->setValue(100);
        QTest::mouseClick(gutter,Qt::LeftButton,{},QPoint(10,center(0)));
        QCOMPARE(horizontal->value(),100);
    }

    void reverseShiftSelectionAndGutterScroll()
    {
        editor->load(QString("line\n").repeated(150));
        auto *doc=editor->document();
        for (const int index : {5,3,2}) {
            QTest::mouseClick(gutter,Qt::LeftButton,index==5 ? Qt::NoModifier : Qt::ShiftModifier,
                              QPoint(10,center(index)));
            QCOMPARE(editor->textCursor().selectionStart(),doc->findBlockByNumber(index).position());
            QCOMPARE(editor->textCursor().selectionEnd(),doc->findBlockByNumber(6).position());
        }
        const QPoint pos(10,60);
        QWheelEvent wheel(pos,gutter->mapToGlobal(pos),{},QPoint(0,-120),Qt::NoButton,
                          Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(gutter,&wheel);
        QTRY_VERIFY(editor->verticalScrollBar()->value()>0);
    }

    void continuedIndentAndDragSelection()
    {
        const auto text=QString("- [ ] ")+QString("核对门店反馈，").repeated(12)+
                        "\n    "+QString("variable + ").repeated(11)+"\nlast";
        editor->load(text);
        auto *doc=editor->document();
        for (int i=0;i<=1;++i) {
            const auto *layout=doc->findBlockByNumber(i).layout();
            QVERIFY(layout->lineCount()>1);
            const auto first=layout->lineAt(0);
            const auto next=layout->lineAt(1);
            QVERIFY(qAbs(next.x()-first.cursorToX(i==0 ? 6 : 4))<1.);
            QVERIFY(next.naturalTextRect().right()<=editor->viewport()->width()+1);
        }
        QTest::mousePress(gutter,Qt::LeftButton,{},QPoint(10,center(1)));
        QTest::mouseMove(gutter,QPoint(10,center(0)));
        QTest::mouseRelease(gutter,Qt::LeftButton,{},QPoint(10,center(0)));
        QCOMPARE(editor->textCursor().selectionStart(),0);
        QCOMPARE(editor->textCursor().selectionEnd(),doc->lastBlock().position());
        QCOMPARE(editor->source(),text);
    }

    void toggleWrapKeepsSourceAndUndo()
    {
        const QString text=QString("你好，Inkk testing. ").repeated(23);
        editor->load(text);
        auto *doc=editor->document();
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("!");
        const int caret=editor->textCursor().position();
        const auto before=gutter->geometry();
        QVERIFY(doc->begin().layout()->lineCount()>1);
        QTest::keySequence(editor,QKeySequence("Alt+Z"));
        QTRY_VERIFY(!action("wrapSource")->isChecked());
        QVERIFY(!QSettings().value("wrapSource",true).toBool());
        QTRY_COMPARE(doc->begin().layout()->lineCount(),1);
        auto *bar=editor->horizontalScrollBar();
        QTRY_VERIFY(bar->isVisible() && bar->maximum()>0);
        QVERIFY(editor->viewport()->rect().intersects(editor->cursorRect()));
        QCOMPARE(editor->textCursor().position(),caret);
        bar->setValue(bar->maximum()/2);
        QCOMPARE(gutter->x(),before.x());
        QCOMPARE(gutter->width(),before.width());
        QCOMPARE(editor->source(),text+"!");
        action("wrapSource")->trigger();
        QTRY_VERIFY(!bar->isVisible());
        QCOMPARE(bar->value(),0);
        QTRY_VERIFY(doc->begin().layout()->lineCount()>1);
        QCOMPARE(editor->textCursor().position(),caret);
        QVERIFY(doc->isUndoAvailable());
        editor->undo();
        QCOMPARE(editor->source(),text);
        QVERIFY(!doc->isModified());
    }

    void plainTextAndWideLines()
    {
        const auto path=sandbox.filePath("long.txt");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        const QString text=QString("word").repeated(200)+"\n# plain text";
        file.write(text.toUtf8());
        file.close();
        QVERIFY(window->openPath(path));
        QVERIFY(!editor->isVisual());
        auto *doc=editor->document();
        action("wrapSource")->trigger();
        QVERIFY(!action("wrapSource")->isChecked());
        QTRY_VERIFY(editor->horizontalScrollBar()->maximum()>0);
        const auto first=doc->begin();
        QTextCursor cursor(first);
        cursor.movePosition(QTextCursor::EndOfBlock,QTextCursor::KeepAnchor);
        cursor.insertText("short");
        QTRY_COMPARE(editor->horizontalScrollBar()->maximum(),0);
        editor->undo();
        QTRY_VERIFY(editor->horizontalScrollBar()->maximum()>0);
        QCOMPARE(editor->source(),text);
        action("split")->trigger();
        QTRY_VERIFY(gutter->isVisible());
        QCOMPARE(first.layout()->lineCount(),1);
        action("edit")->trigger();
        QVERIFY(!gutter->isVisible());
        QVERIFY(!editor->horizontalScrollBar()->isVisible());
        QVERIFY(first.layout()->lineCount()>1);
        action("source")->trigger();
        QTRY_VERIFY(gutter->isVisible());
        QCOMPARE(first.layout()->lineCount(),1);
        QCOMPARE(editor->source(),text);
    }

    void indentSelectedSourceLines_data()
    {
        QTest::addColumn<QString>("name");
        QTest::newRow("code") << QString("sample.cpp");
        QTest::newRow("plain") << QString("sample.txt");
    }

    void indentSelectedSourceLines()
    {
        QFETCH(QString,name);
        QFile file(sandbox.filePath(name));
        const QString source="一\n\n- 二\nlast";
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(source.toUtf8());
        file.close();
        QVERIFY(window->openPath(file.fileName()));
        QVERIFY(!editor->fileLanguage().isEmpty());
        auto cursor=QTextCursor(editor->document()->lastBlock());
        cursor.setPosition(0,QTextCursor::KeepAnchor);
        editor->setTextCursor(cursor);
        QTest::keyClick(editor,Qt::Key_Tab);
        const QString indented="    一\n\n    - 二\nlast";
        QCOMPARE(editor->source(),indented);
        QVERIFY(editor->textCursor().hasSelection());
        QTest::keyClick(editor,Qt::Key_Backtab,Qt::ShiftModifier);
        QCOMPARE(editor->source(),source);
        editor->undo();
        QCOMPARE(editor->source(),indented);
        editor->undo();
        QCOMPARE(editor->source(),source);
        QVERIFY(!editor->document()->isModified());
    }

    void horizontalPositionBelongsToDocument()
    {
        editor->load(QString("data,").repeated(240));
        action("wrapSource")->trigger();
        auto *bar=editor->horizontalScrollBar();
        QTRY_VERIFY(bar->maximum()>500);
        bar->setValue(425);
        auto *first=editor->document();
        action("new")->trigger();
        QCOMPARE(bar->value(),0);
        QVERIFY(!bar->isVisible());
        action("prevTab")->trigger();
        QCOMPARE(editor->document(),first);
        QTRY_COMPARE(bar->value(),425);
    }

    void reopeningRestoresSourceViewport()
    {
        const auto path=sandbox.filePath("reopen.md");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write((QString("记录明细").repeated(100)+"\n").repeated(100).toUtf8());
        file.close();
        QVERIFY(window->openPath(path));
        action("source")->trigger();
        action("wrapSource")->trigger();
        QVERIFY(!action("wrapSource")->isChecked());
        auto cursor=QTextCursor(editor->document()->findBlockByNumber(47));
        cursor.setPosition(cursor.position()+67);
        editor->setTextCursor(cursor);
        const int pos=cursor.position();
        editor->verticalScrollBar()->setValue(910);
        editor->horizontalScrollBar()->setValue(425);
        action("close")->trigger();
        QSettings().remove("positions");
        action("reopenTab")->trigger();
        QTRY_VERIFY(!editor->isVisual());
        QCOMPARE(editor->textCursor().position(),pos);
        QCOMPARE(editor->verticalScrollBar()->value(),910);
        QCOMPARE(editor->horizontalScrollBar()->value(),425);
    }

    void numberWidthAndVisibility()
    {
        editor->load(QString("\n").repeated(97));
        const int width=gutter->width();
        editor->insertPlainText("\n\n");
        QCOMPARE(gutter->width(),width);
        editor->insertPlainText(QString("\n").repeated(900));
        QTRY_VERIFY(gutter->width()>width);
        editor->undo();
        QTRY_COMPARE(gutter->width(),width);
        auto style=editor->writingStyle();
        style.lineNumbers=false;
        editor->configure(style,{},false,false,false);
        QVERIFY(!gutter->isVisible());
        QVERIFY(editor->viewport()->x()<width);
        style.lineNumbers=true;
        style.size=32;
        editor->configure(style,{},false,false,false);
        QTRY_VERIFY(gutter->isVisible());
        QVERIFY(gutter->width()>width);
        QVERIFY(gutter->geometry().right()<editor->viewport()->x());
    }
};

int main(int argc,char **argv)
{
#ifdef Q_OS_WIN
    TestDesktop desktop;
    if (!desktop.isolated) qputenv("QT_QPA_PLATFORM","offscreen");
#endif
    QApplication app(argc,argv);
    SourceTest test;
    return QTest::qExec(&test,argc,argv);
}
#include "source_test.moc"
