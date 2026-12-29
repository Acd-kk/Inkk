#include "ui/searchbar.h"

#include <QLabel>
#include <QLineEdit>
#include <QTest>
#include <QTextEdit>
#include <QToolButton>

using namespace inkk;

class FindTest : public QObject
{
    Q_OBJECT
    QTextEdit document;
    SearchBar bar{&document};
    QLineEdit *query=bar.findChild<QLineEdit *>("query");
    QLineEdit *replace=bar.findChild<QLineEdit *>("replacement");
    QToolButton *button(const char *name) {return bar.findChild<QToolButton *>(name);}

private slots:
    void init()
    {
        bar.hide();
        document.clear();
        query->clear();
        replace->clear();
        for (auto name:{"matchCase","wholeWords","regex","inSelection"})
            button(name)->setChecked(false);
        bar.resize(680,130);
    }

    void keepOrigin()
    {
        document.setPlainText("far near far only");
        auto c=document.textCursor();
        c.setPosition(5);
        document.setTextCursor(c);
        bar.open(true);
        query->setText("only");
        QCOMPARE(document.textCursor().selectionStart(),13);
        query->setText("far");
        QCOMPARE(document.textCursor().selectionStart(),9);
        query->clear();
        QCOMPARE(document.textCursor().position(),5);
        QVERIFY(!button("nextMatch")->isEnabled());
        QVERIFY(!button("replaceAll")->isEnabled());
    }

    void manualJumpWithoutMatches()
    {
        document.setPlainText("first\nlast");
        bar.open(false);
        query->setText("missing");
        document.moveCursor(QTextCursor::End);
        bar.dismiss();
        QVERIFY(document.textCursor().atEnd());

        // A selection can change its anchor alone in the reading pane.
        QTextEdit preview;
        preview.setReadOnly(true);
        preview.setPlainText("first\nlast");
        preview.moveCursor(QTextCursor::End);
        SearchBar find(&document);
        find.open(false,&preview);
        find.findChild<QLineEdit *>("query")->setText("missing");
        auto c=preview.textCursor();
        c.setPosition(6);
        c.movePosition(QTextCursor::End,QTextCursor::KeepAnchor);
        preview.setTextCursor(c);
        find.dismiss();
        QCOMPARE(preview.textCursor().selectedText(),"last");
    }

    void manualSelectionDuringSearch_data()
    {
        QTest::addColumn<bool>("pendingStep");
        QTest::newRow("delayed")<<false;
        QTest::newRow("queued-step")<<true;
    }

    void manualSelectionDuringSearch()
    {
        QFETCH(bool,pendingStep);
        const auto input="渡口 选中 "+QString("abcdefg\n").repeated(18000)+"第二个渡口";
        document.setPlainText(input);
        bar.open(false);
        query->setText("渡口");
        if (pendingStep) bar.step(false);
        auto c=document.textCursor();
        c.setPosition(3);
        c.setPosition(5,QTextCursor::KeepAnchor);
        document.setTextCursor(c);
        QTRY_COMPARE(document.extraSelections().size(),2);
        QCOMPARE(document.textCursor().selectedText(),"选中");
        bar.step(false);
        QCOMPARE(document.textCursor().selectionStart(),input.lastIndexOf("渡口"));
        bar.step(true);
        QCOMPARE(document.textCursor().selectionStart(),0);
        query->clear();
        QCOMPARE(document.textCursor().selectedText(),"选中");
    }

    void regexAndBulkUndo()
    {
        const QString original=QString("编号 ID-456 # 文字 🌊\n").repeated(600);
        document.setPlainText(original);
        bar.open(true);
        button("regex")->click();
        query->setText(R"(ID-\K(\d+))");
        QCOMPARE(document.textCursor().selectedText(),"456");
        replace->setText("[[$1]]");
        button("replaceAll")->click();
        QCOMPARE(document.toPlainText(),QString("编号 ID-[[456]] # 文字 🌊\n").repeated(600));
        document.undo();
        QCOMPARE(document.toPlainText(),original);
        QVERIFY(!document.document()->isUndoAvailable());
    }

    void boundedRegexAndInvalidGroups()
    {
        document.setPlainText("before ABC DEF after");
        auto c=document.textCursor();
        c.setPosition(7);
        c.setPosition(14,QTextCursor::KeepAnchor);
        document.setTextCursor(c);
        bar.open(true);
        button("inSelection")->click();
        button("regex")->click();
        query->setText("^(ABC).*");
        QCOMPARE(document.textCursor().selectedText(),"ABC DEF");
        replace->setText("$10:$2:$0");
        button("replaceAll")->click();
        QCOMPARE(document.toPlainText(),"before ABC0:$2:ABC DEF after");
        document.undo();
        QCOMPARE(document.toPlainText(),"before ABC DEF after");
    }

    void rapidSearch()
    {
        const QString input=QString("abcdefg\n").repeated(18000)+"前 终点 后 终点";
        document.setPlainText(input);
        bar.open(false);
        query->setText("abcdefg");
        bar.step(true);
        query->setText("终点");
        QTest::keyClick(query,Qt::Key_Return);
        QTRY_COMPARE(document.textCursor().selectionStart(),input.lastIndexOf("终点"));
        QCOMPARE(document.extraSelections().size(),2);
        query->setText("abc");
        bar.step(true);
        bar.dismiss();
        QTest::qWait(100);
        QVERIFY(document.extraSelections().isEmpty());
        QVERIFY(!document.textCursor().hasSelection());
    }

    void previewLoadsWhileWindowIsHidden()
    {
        QWidget window;
        QTextEdit preview(&window);
        SearchBar find(&document,&window);
        window.show();
        find.open(false,&preview);
        find.findChild<QLineEdit *>("query")->setText("渡口");
        auto *next=find.findChild<QToolButton *>("nextMatch");
        QVERIFY(!next->isEnabled());
        window.hide();
        preview.setPlainText("街道\n渡口\n渡口");
        find.previewChanged();
        window.show();
        QVERIFY(next->isEnabled());
        QCOMPARE(preview.extraSelections().size(),2);
        find.step(false);
        QCOMPARE(preview.textCursor().selectedText(),"渡口");
        find.dismiss();
        QVERIFY(preview.extraSelections().isEmpty());
    }

    void staleReplace()
    {
        document.setPlainText(QString("a b c d\n").repeated(17000));
        bar.open(true);
        query->setText("b");
        QTRY_VERIFY(button("replaceAll")->isEnabled());
        replace->setText("A");
        document.setPlainText("b 新内容");
        button("replaceAll")->click();
        QCOMPARE(document.toPlainText(),"A 新内容");
        query->setText("不存在");
        QVERIFY(!button("replaceAll")->isEnabled());
    }

    void narrowAndWide()
    {
        bar.open(true);
        auto *tools=bar.findChild<QWidget *>("searchOptions");
        QVERIFY(tools);
        bar.resize(356,160);
        QTRY_VERIFY(tools->y()>query->y());
        QVERIFY(query->width()>=160 && replace->width()>=104);
        bar.resize(495,120);
        QTRY_VERIFY(qAbs(tools->geometry().center().y()-query->geometry().center().y())<4);
        QVERIFY(query->width()>=160 && replace->width()>=104);
        bar.resize(900,130);
        QTRY_VERIFY(qAbs(tools->geometry().center().y()-query->geometry().center().y())<4);
        QVERIFY(query->width()>=350);
        QVERIFY(button("replaceOne")->width()<120);
    }
};

QTEST_MAIN(FindTest)
#include "find_test.moc"
