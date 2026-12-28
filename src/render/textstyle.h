#pragma once

#include "ui/theme.h"
#include "markdown/markup.h"
#include <QTextLayout>

namespace inkk {

using FormatList = QList<QTextLayout::FormatRange>;
enum class CodeState : quint8 {
    None, Comment, Xml, PowerShell, Lua, Haskell, Single, Double, Template
};
QTextCharFormat ink(QColor color, int weight = QFont::Normal, int pixels = 0);
QTextCharFormat hidden(qreal advance = 0);
QTextCharFormat emphasis(Mark mark, const WritingStyle &s);
FormatList codeFormats(const QString &line, const QString &language, const WritingStyle &s, CodeState *state = nullptr);
QColor calloutColor(QString kind, const Theme &theme);
QString codeHtml(const QString &line, const QString &language, const WritingStyle &s, CodeState *state = nullptr);

} // namespace inkk
