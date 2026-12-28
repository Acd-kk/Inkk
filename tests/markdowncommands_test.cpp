#include "markdown/markdowncommands.h"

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
