#include "markdowncommands.h"
#include "markup.h"

#include <QKeyEvent>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextEdit>

#include <algorithm>

namespace inkk {
namespace {

void selectRange(QTextCursor &cursor, int start, int end)
{
    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
}

QTextBlock lastBlock(const QTextCursor &cursor)
{
    // A selection ending at the next line's start excludes that line.
    return cursor.document()->findBlock(cursor.selectionEnd() - int(cursor.hasSelection()));
}

void toggleWrap(QTextCursor &cursor, const QString &mark, const QString &closing = {})
{
    const auto &suffix = closing.isEmpty() ? mark : closing;
    int start = cursor.selectionStart();
    const int end = cursor.selectionEnd();
    const int width = int(mark.size());
    QString text = cursor.selectedText();
    const auto wrapped = [&](const QString &value) {
        if (value.size() < width + suffix.size() || !value.startsWith(mark) || !value.endsWith(suffix))
            return false;
        // A bold selection is not already italic.
        return mark != "*" || !value.startsWith("**") || !value.endsWith("**")
            || (value.startsWith("***") && value.endsWith("***"));
    };
    const auto pairedStar = [&](int offset) {
        return start >= offset && end + offset < cursor.document()->characterCount()
            && cursor.document()->characterAt(start - offset) == '*'
            && cursor.document()->characterAt(end + offset - 1) == '*';
    };
    const bool boldOnly = mark == "*" && pairedStar(2) && !pairedStar(3);
    QTextCursor outside(cursor);
    const bool canExpand = !boldOnly && start >= width && end + suffix.size() < cursor.document()->characterCount();
    if (canExpand)
        selectRange(outside, start - width, end + int(suffix.size()));
    if (canExpand && wrapped(outside.selectedText())) {
        cursor = outside;
        start -= width;
        cursor.insertText(text);
    } else if (wrapped(text)) {
        text = text.sliced(width, text.size() - width - suffix.size());
        cursor.insertText(text);
    } else {
        cursor.insertText(mark + text + suffix);
        start += width;
    }
    selectRange(cursor, start, start + int(text.size()));
}

QString codeFence(const QString &text,int minimum)
{
    int ticks=0;
    for (const auto ch:text) {
        ticks=ch==QChar(96) ? ticks+1 : 0;
        minimum=qMax(minimum,ticks+1);
    }
    return QString(minimum,QChar(96));
}

void replaceAndSelect(QTextCursor &cursor,const QString &text)
{
    const int start=cursor.selectionStart();
    cursor.insertText(text);
    selectRange(cursor,start,cursor.position());
}

void toggleCode(QTextCursor &cursor)
{
    const auto text=cursor.selectedText();
    if (text.startsWith(QChar(96)) && text.endsWith(QChar(96))) {
        const auto spans=inlineSpans(text);
        if (spans.size()==1 && spans.first().mark==Mark::Code && spans.first().start==0 &&
            spans.first().end==text.size()) {
            const auto &code=spans.first();
            replaceAndSelect(cursor,text.mid(code.innerStart,code.innerEnd-code.innerStart));
            return;
        }
    }
    // A delimiter touching a literal backtick becomes part of that run.
    // Symmetric padding is removed by the inline code parser.
    const auto fence=codeFence(text,1);
    const bool pad=text.startsWith(QChar(96)) || text.endsWith(QChar(96)) ||
                   (text.startsWith(' ') && text.endsWith(' ') && !text.trimmed().isEmpty());
    if (pad) toggleWrap(cursor,fence+" "," "+fence);
    else toggleWrap(cursor,fence);
}

void toggleCodeBlock(QTextCursor &cursor)
{
    const auto last=lastBlock(cursor);
    selectRange(cursor,cursor.document()->findBlock(cursor.selectionStart()).position(),
                last.position()+last.length()-1);
    auto text=cursor.selectedText();
    if (text.startsWith("```") || text.startsWith("~~~")) {
        const auto doc=Manuscript::parse(text.replace(QChar::ParagraphSeparator,'\n'));
        const auto &block=doc.blocks.first();
        if (doc.blocks.size()==1 && block.kind==Kind::Code && block.closed) {
            replaceAndSelect(cursor,doc.content(block));
            return;
        }
    }
    const auto fence=codeFence(text,3);
    toggleWrap(cursor,fence+QChar::ParagraphSeparator,QChar::ParagraphSeparator+fence);
}

struct Prefix {
    QString indent;
    QString heading;
    QString quote;
    QString list;
    bool task;
    int length;

    bool ordered() const { return !list.isEmpty() && list.front().isDigit(); }

    bool matches(Command command) const
    {
        switch (command) {
        case Command::Heading1: return heading == "#";
        case Command::Heading2: return heading == "##";
        case Command::Heading3: return heading == "###";
        case Command::Heading4: return heading == "####";
        case Command::Heading5: return heading == "#####";
        case Command::Heading6: return heading == "######";
        case Command::Quote: return !quote.isEmpty();
        case Command::Task: return task;
        case Command::Numbered: return ordered() && !task;
        case Command::Bullet: return !list.isEmpty() && !ordered() && !task;
        default: return false;
        }
    }
};

Prefix parsePrefix(const QString &text)
{
    static const QRegularExpression pattern(
        R"(^([ \t]*)(?:(#{1,6})[ \t]+|(>+)[ \t]*|([-+*]|[0-9]{1,9}[.)])[ \t]+(?:(\[[ xX]\])(?:[ \t]+|$))?)?)");
    const auto m = pattern.match(text);
    return {m.captured(1), m.captured(2), m.captured(3), m.captured(4),
            m.hasCaptured(5), int(m.capturedLength())};
}

QString marker(Command command, int number)
{
    switch (command) {
    case Command::Heading1: return "# ";
    case Command::Heading2: return "## ";
    case Command::Heading3: return "### ";
    case Command::Heading4: return "#### ";
    case Command::Heading5: return "##### ";
    case Command::Heading6: return "###### ";
    case Command::Bullet: return "- ";
    case Command::Numbered: return QString::number(number) + ". ";
    case Command::Task: return "- [ ] ";
    case Command::Quote: return "> ";
    default: return {};
    }
}

struct Line {
    QTextBlock block;
    Prefix prefix;
};

QList<Line> selectedLines(const QTextCursor &cursor)
{
    const auto first = cursor.document()->findBlock(cursor.selectionStart());
    const auto after = lastBlock(cursor).next();
    QList<Line> lines;
    for (auto block = first; block != after; block = block.next()) {
        const auto text = block.text();
        if (first.next() != after && text.trimmed().isEmpty())
            continue;
        lines.append({block, parsePrefix(text)});
    }
    return lines;
}

void togglePrefix(const QTextCursor &cursor, Command command)
{
    const auto lines = selectedLines(cursor);
    const bool remove = std::all_of(lines.cbegin(), lines.cend(), [command](const Line &line) {
        return line.prefix.matches(command);
    });
    int number = 1;
    for (const auto &[block, prefix] : lines) {
        // Edit only the marker so Qt tracks both ends of the original selection.
        QTextCursor edit(block);
        selectRange(edit, block.position() + int(prefix.indent.size()), block.position() + prefix.length);
        if (remove || command == Command::Paragraph)
            edit.removeSelectedText();
        else if (command == Command::Numbered || !prefix.matches(command))
            edit.insertText(marker(command, number++));
    }
}

bool indentLines(QTextCursor &cursor, bool outdent)
{
    const auto lines = selectedLines(cursor);
    if (lines.isEmpty()) return cursor.hasSelection();
    if (!cursor.hasSelection()) {
        const auto &first=lines.first();
        if (!outdent && (first.prefix.list.isEmpty() || first.block.userState()>0)) return false;
        if (outdent && first.prefix.indent.isEmpty()) return true;
    }

    // In a selection Tab is a line operation, including code and plain text.
    // The QTextCursor tracks character changes made by the per-block cursors.
    cursor.beginEditBlock();
    for (const auto &[block, prefix] : lines) {
        QTextCursor edit(block);
        if (outdent) {
            const int count = prefix.indent.startsWith('\t') ? 1 : std::min(4, int(prefix.indent.size()));
            selectRange(edit, block.position(), block.position() + count);
            edit.removeSelectedText();
        } else {
            edit.insertText("    ");
        }
    }
    cursor.endEditBlock();
    return true;
}

bool continueList(QTextCursor &cursor)
{
    if (cursor.hasSelection() || cursor.block().userState() > 0)
        return false;
    const auto text = cursor.block().text();
    const auto prefix = parsePrefix(text);
    if ((prefix.list.isEmpty() && prefix.quote.isEmpty()) || cursor.positionInBlock() < prefix.length)
        return false;

    cursor.beginEditBlock();
    if (text.sliced(prefix.length).trimmed().isEmpty()) {
        cursor.movePosition(QTextCursor::StartOfBlock);
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
    } else {
        QString next = prefix.list.isEmpty() ? prefix.quote : prefix.list;
        if (prefix.ordered())
            next = QString::number(next.chopped(1).toInt() + 1) + next.back();
        cursor.insertText("\n" + prefix.indent + next + (prefix.task ? " [ ] " : " "));
    }
    cursor.endEditBlock();
    return true;
}

} // namespace

void applyCommand(QTextEdit *editor, Command command)
{
    if (editor->isReadOnly())
        return;
    auto cursor = editor->textCursor();
    cursor.beginEditBlock();
    switch (command) {
    case Command::Underline: toggleWrap(cursor,"<u>","</u>"); break;
    case Command::Highlight: toggleWrap(cursor,"=="); break;
    case Command::Super: toggleWrap(cursor,"^"); break;
    case Command::Sub: toggleWrap(cursor,"~"); break;
    case Command::Bold: toggleWrap(cursor, "**"); break;
    case Command::Italic: toggleWrap(cursor, "*"); break;
    case Command::Strike: toggleWrap(cursor, "~~"); break;
    case Command::Code: toggleCode(cursor); break;
    case Command::Link: {
        const int start = cursor.selectionStart();
        const auto text = cursor.selectedText();
        const QString url = "https://";
        cursor.insertText("[" + escapeLinkLabel(text) + "](" + url + ")");
        if (text.isEmpty())
            cursor.setPosition(start + 1);
        else
            selectRange(cursor, cursor.position() - 1 - int(url.size()), cursor.position() - 1);
        break;
    }
    case Command::CodeBlock: toggleCodeBlock(cursor); break;
    case Command::Rule:
        cursor.setPosition(cursor.selectionEnd());
        cursor.movePosition(QTextCursor::EndOfBlock);
        if (!cursor.atBlockStart())
            cursor.insertBlock();
        // A rule immediately after text would become a Setext heading.
        if (!cursor.atStart() && !cursor.block().previous().text().isEmpty())
            cursor.insertBlock();
        cursor.insertText("---\n\n");
        break;
    default: togglePrefix(cursor, command); break;
    }
    cursor.endEditBlock();
    editor->setTextCursor(cursor);
}

bool handleMarkdownKey(QTextEdit *editor, QKeyEvent *event)
{
    if (editor->isReadOnly())
        return false;
    const int key = event->key();
    const auto mods = event->modifiers() & ~Qt::KeypadModifier;
    auto cursor = editor->textCursor();
    bool handled = false;
    if ((key == Qt::Key_Return || key == Qt::Key_Enter) && mods == Qt::NoModifier)
        handled = continueList(cursor);
    else if ((key == Qt::Key_Tab || key == Qt::Key_Backtab)
             && (mods == Qt::NoModifier || mods == Qt::ShiftModifier))
        handled = indentLines(cursor, key == Qt::Key_Backtab || mods == Qt::ShiftModifier);
    if (handled)
        editor->setTextCursor(cursor);
    return handled;
}

} // namespace inkk
