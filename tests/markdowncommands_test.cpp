#include "markdown/markdowncommands.h"
#include "markdown/markup.h"
#include "markdown/tableops.h"

#include <QTextBlock>
#include <QTextEdit>
#include <QTest>

using namespace inkk;

class MarkdownCommandsTest : public QObject {
    Q_OBJECT

    static bool key(QTextEdit &editor, Qt::Key key, Qt::KeyboardModifiers mods = {})
    {
        QKeyEvent event(QEvent::KeyPress, key, mods);
        return handleMarkdownKey(&editor, &event);
    }

private slots:
    void inlineFormatting()
    {
        QTextEdit editor;
        editor.setPlainText("墨水🌱");
        editor.selectAll();
        applyCommand(&editor, Command::Bold);
        QCOMPARE(editor.toPlainText(), "**墨水🌱**");
        QCOMPARE(editor.textCursor().selectedText(), "墨水🌱");
        applyCommand(&editor, Command::Italic);
        QCOMPARE(editor.toPlainText(), "***墨水🌱***");
        applyCommand(&editor, Command::Italic);
        applyCommand(&editor, Command::Bold);
        QCOMPARE(editor.toPlainText(), "墨水🌱");
        editor.undo();
        QCOMPARE(editor.toPlainText(), "**墨水🌱**");
        editor.selectAll();
        applyCommand(&editor, Command::Bold);
        QCOMPARE(editor.toPlainText(), "墨水🌱");
    }

    void emptySelection()
    {
        QTextEdit editor;
        applyCommand(&editor, Command::Strike);
        QCOMPARE(editor.toPlainText(), "~~~~");
        QCOMPARE(editor.textCursor().position(), 2);
        applyCommand(&editor, Command::Strike);
        QCOMPARE(editor.toPlainText(), "");
        applyCommand(&editor, Command::Code);
        editor.insertPlainText("示例");
        QCOMPARE(editor.toPlainText(), "`示例`");
    }

    void link()
    {
        QTextEdit editor;
        editor.setPlainText("链接");
        editor.selectAll();
        applyCommand(&editor, Command::Link);
        QCOMPARE(editor.toPlainText(), "[链接](https://)");
        QCOMPARE(editor.textCursor().selectedText(), "https://");
    }

    void linkEscaping()
    {
        const QString title=QStringLiteral(R"(第 [2] 组 C:\目录\ 末尾])");
        QCOMPARE(unescapeLinkLabel(escapeLinkLabel(title)),title);
        QTextEdit editor;
        editor.setPlainText(title);
        editor.selectAll();
        applyCommand(&editor,Command::Link);
        editor.insertPlainText(R"(笔记/例\(1\).md)");
        const auto spans=inlineSpans(editor.toPlainText());
        QCOMPARE(spans.size(),1);
        QCOMPARE(spans.first().mark,Mark::Link);
        QCOMPARE(spans.first().target,QString("笔记/例(1).md"));
        QCOMPARE(withoutMarkup(editor.toPlainText()),title);
        const auto source="!["+escapeLinkLabel(title)+"](<插图 A.png> '注解')";
        const auto image=Manuscript::parse(source);
        QCOMPARE(image.at(0).kind,Kind::Image);
        QCOMPARE(image.at(0).info,QString("插图 A.png"));
        QCOMPARE(image.content(image.at(0)),title);
        const auto pair=Manuscript::parse("![甲](a.png)![乙](b.png)");
        QCOMPARE(pair.at(0).kind,Kind::Text);
        QCOMPARE(inlineSpans(pair.lines[0]).size(),2);
    }

    void multiLinePrefix()
    {
        QTextEdit editor;
        editor.setPlainText("甲\n乙\n丙");
        auto cursor = editor.textCursor();
        cursor.setPosition(4, QTextCursor::KeepAnchor);
        editor.setTextCursor(cursor);
        applyCommand(&editor, Command::Numbered);
        QCOMPARE(editor.toPlainText(), "1. 甲\n2. 乙\n丙");
        applyCommand(&editor, Command::Task);
        QCOMPARE(editor.toPlainText(), "- [ ] 甲\n- [ ] 乙\n丙");
        applyCommand(&editor, Command::Task);
        QCOMPARE(editor.toPlainText(), "甲\n乙\n丙");
        editor.undo();
        QCOMPARE(editor.toPlainText(), "- [ ] 甲\n- [ ] 乙\n丙");
    }

    void blockCommands()
    {
        QTextEdit editor;
        editor.setPlainText("## 标题");
        editor.moveCursor(QTextCursor::End);
        applyCommand(&editor, Command::Heading1);
        QCOMPARE(editor.toPlainText(), "# 标题");
        QCOMPARE(editor.textCursor().position(), 4);
        applyCommand(&editor, Command::Paragraph);
        QCOMPARE(editor.toPlainText(), "标题");
        applyCommand(&editor, Command::Rule);
        QCOMPARE(editor.toPlainText(), "标题\n\n---\n\n");
        editor.setPlainText("标题\n");
        editor.moveCursor(QTextCursor::End);
        applyCommand(&editor, Command::Rule);
        QCOMPARE(editor.toPlainText(), "标题\n\n---\n\n");
        editor.clear();
        applyCommand(&editor, Command::Rule);
        QCOMPARE(editor.toPlainText(), "---\n\n");
    }

    void codeBlock()
    {
        QTextEdit editor;
        editor.setPlainText("a();\nb();");
        editor.selectAll();
        applyCommand(&editor, Command::CodeBlock);
        QCOMPARE(editor.toPlainText(), "```\na();\nb();\n```");
        applyCommand(&editor, Command::CodeBlock);
        QCOMPARE(editor.toPlainText(), "a();\nb();");
    }

    void embeddedBackticks()
    {
        QTextEdit editor;
        for (const QString text:{"print(`x`)","a``b","`起始","尾部`"," 保留空格 "}) {
            editor.setPlainText(text);
            editor.selectAll();
            applyCommand(&editor,Command::Code);
            const auto wrapped=editor.toPlainText();
            QCOMPARE(Manuscript::parse(wrapped).at(0).kind,Kind::Text);
            QCOMPARE(withoutMarkup(wrapped),text);
            QCOMPARE(editor.textCursor().selectedText(),text);
            applyCommand(&editor,Command::Code);
            QCOMPARE(editor.toPlainText(),text);
        }
        const QString sample="示例\n```cpp\nint x;\n```\n结束";
        editor.setPlainText(sample);
        editor.selectAll();
        applyCommand(&editor,Command::CodeBlock);
        const auto wrapped=Manuscript::parse(editor.toPlainText());
        QCOMPARE(wrapped.blocks.size(),1);
        QCOMPARE(wrapped.at(0).kind,Kind::Code);
        QVERIFY(wrapped.at(0).closed);
        QCOMPARE(wrapped.content(wrapped.at(0)),sample);
        applyCommand(&editor,Command::CodeBlock);
        QCOMPARE(editor.toPlainText(),sample);
        editor.setPlainText("~~~cpp\nint main() {}\n~~~");
        editor.selectAll();
        applyCommand(&editor,Command::CodeBlock);
        QCOMPARE(editor.toPlainText(),"int main() {}");
    }

    void tableEscaping()
    {
        const QString norm=QStringLiteral(R"($\|x\|+|y|$)");
        const auto table=Manuscript::parse("|A|B|\n|---|---|\n|"+norm+"|[甲|乙](a.md)|");
        const auto &b=table.at(0);
        const auto data=table.table(b);
        QCOMPARE(data.rows.size(),2);
        QCOMPARE(data.rows.last(),QStringList({norm,"[甲|乙](a.md)"}));
        const auto serialized=Manuscript::parse(data.markdown());
        QCOMPARE(serialized.table(serialized.at(0)).rows,data.rows);
        const QString path=QStringLiteral("C:\\材料\\");
        const auto changed=Manuscript::parse(changeCell(table,b,{0,1},path,false));
        QCOMPARE(changed.table(changed.at(0)).rows.last(),QStringList({path,"[甲|乙](a.md)"}));
        const QString raw=QStringLiteral(R"(a\|b)");
        const auto pasted=Manuscript::parse(pasteCells(table,b,{1,1},{{raw}}));
        QCOMPARE(pasted.table(pasted.at(0)).rows.last(),QStringList({norm,raw}));
        const auto open=Manuscript::parse("A|B\n---|---\nx|"+path);
        const auto expanded=Manuscript::parse(pasteCells(open,open.at(0),{2,1},{{"new"}}));
        QCOMPARE(expanded.table(expanded.at(0)).rows.last(),QStringList({"x",path,"new"}));
        const auto moved=Manuscript::parse(reorderTable(open,open.at(0),true,1,0));
        QCOMPARE(moved.table(moved.at(0)).rows.last(),QStringList({path,"x"}));
    }

    void pasteFitsBeforeWriting()
    {
        const auto x=TableData::maxColumns-1;
        const auto y=TableData::maxRows-1;
        const QSize size(2,2);
        QCOMPARE(tablePasteRows("a\tb\r\nc\td\r\n",{x-1,0},size),
                 QList<QStringList>({{"a","b"},{"c","d"}}));
        QCOMPARE(tablePasteRows("a\rb\n",{0,y-1},size).size(),2);
        QVERIFY(tablePasteRows("a\tb",{x,0},size).isEmpty());
        QVERIFY(tablePasteRows("a\nb",{0,y},size).isEmpty());
        QVERIFY(tablePasteRows("a",{x,y},size).isEmpty());
        const auto m=Manuscript::parse("| A | B |\n|---|---|\n|1|2|");
        QCOMPARE(pasteCells(m,m.at(0),{x,1},{{"3","4"}}),m.raw(m.at(0)));
    }

    void tableStopsAtProse()
    {
        for (const QString text:{"见 [[笔记|别名]]","例 `a|b`","计算 $|x|$","转义 \\|","[甲|乙](a.md)"}) {
            const auto doc=Manuscript::parse("A | B\n--- | ---\n1 | 2\n"+text);
            QCOMPARE(doc.at(0).kind,Kind::Table);
            QCOMPARE(doc.at(0).last,2);
            QCOMPARE(doc.at(3).kind,Kind::Text);
        }
    }

    void continuation()
    {
        QTextEdit editor;
        editor.setPlainText("  - [x] 完成");
        editor.moveCursor(QTextCursor::End);
        QVERIFY(key(editor, Qt::Key_Return));
        QCOMPARE(editor.toPlainText(), "  - [x] 完成\n  - [ ] ");
        QVERIFY(key(editor, Qt::Key_Return));
        QCOMPARE(editor.toPlainText(), "  - [x] 完成\n");
        QVERIFY(!key(editor, Qt::Key_Return));
        editor.insertPlainText("9) 项");
        QVERIFY(key(editor, Qt::Key_Enter, Qt::KeypadModifier));
        QCOMPARE(editor.textCursor().block().text(), "10) ");
        editor.setPlainText("> 引用");
        editor.moveCursor(QTextCursor::End);
        QVERIFY(key(editor, Qt::Key_Return));
        QCOMPARE(editor.toPlainText(), "> 引用\n> ");
    }

    void listIndent()
    {
        QTextEdit editor;
        editor.setPlainText("- 甲\n- 乙");
        editor.selectAll();
        QVERIFY(key(editor, Qt::Key_Tab));
        QCOMPARE(editor.toPlainText(), "    - 甲\n    - 乙");
        QVERIFY(key(editor, Qt::Key_Backtab, Qt::ShiftModifier));
        QCOMPARE(editor.toPlainText(), "- 甲\n- 乙");
        editor.undo();
        QCOMPARE(editor.toPlainText(), "    - 甲\n    - 乙");
    }

    void indentSelectionNeverReplacesText()
    {
        QTextEdit editor;
        editor.setPlainText("first\ncode();\n\n- third");
        editor.document()->findBlockByNumber(1).setUserState(1);
        editor.selectAll();
        QVERIFY(key(editor,Qt::Key_Tab));
        QCOMPARE(editor.toPlainText(),"    first\n    code();\n\n    - third");
        QVERIFY(editor.textCursor().hasSelection());
        QVERIFY(key(editor,Qt::Key_Backtab,Qt::ShiftModifier));
        QCOMPARE(editor.toPlainText(),"first\ncode();\n\n- third");
        editor.undo();
        QCOMPARE(editor.toPlainText(),"    first\n    code();\n\n    - third");
        editor.undo();
        QCOMPARE(editor.toPlainText(),"first\ncode();\n\n- third");
    }

    void ignoreKeys()
    {
        QTextEdit editor;
        editor.setPlainText("- 项");
        editor.moveCursor(QTextCursor::End);
        QVERIFY(!key(editor, Qt::Key_Return, Qt::ShiftModifier));
        editor.textCursor().block().setUserState(1); // Fenced code
        QVERIFY(!key(editor, Qt::Key_Return));
        QVERIFY(!key(editor, Qt::Key_Tab));
        editor.setReadOnly(true);
        applyCommand(&editor, Command::Task);
        QCOMPARE(editor.toPlainText(), "- 项");
    }
};

QTEST_MAIN(MarkdownCommandsTest)
#include "markdowncommands_test.moc"
