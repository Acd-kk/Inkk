#pragma once

class QKeyEvent;
class QTextEdit;

namespace inkk {

enum class Command {
    Heading1, Heading2, Heading3, Heading4, Heading5, Heading6, Paragraph,
    Bold, Italic, Strike, Underline, Highlight, Super, Sub, Code, Bullet, Numbered, Task, Quote,
    Link, CodeBlock, Rule
};

void applyCommand(QTextEdit *editor, Command command);
bool handleMarkdownKey(QTextEdit *editor, QKeyEvent *event);

} // namespace inkk
