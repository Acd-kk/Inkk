#include "textstyle.h"
#include <QRegularExpression>

namespace inkk {

QTextCharFormat ink(QColor color, int weight, int pixels)
{
    QTextCharFormat f;
    f.setForeground(color);
    f.setFontWeight(weight);
    if (pixels)
        f.setProperty(QTextFormat::FontPixelSize, pixels);
    return f;
}

QTextCharFormat hidden(qreal advance)
{
    auto f = ink(Qt::transparent, QFont::Normal, 2);
    f.setVerticalAlignment(QTextCharFormat::AlignNormal);
    f.setFontLetterSpacingType(advance > 0 ? QFont::AbsoluteSpacing : QFont::PercentageSpacing);
    // Qt quantizes spacing. A value rounded down to zero restores normal
    // spacing and lets the hidden Markdown prefix indent the first line.
    f.setFontLetterSpacing(advance > 0 ? advance : 0.1);
    f.setFontUnderline(false);
    f.setFontItalic(false);
    f.setFontStrikeOut(false);
    f.setBackground(Qt::NoBrush);
    return f;
}

QTextCharFormat emphasis(Mark mark, const WritingStyle &s)
{
    const auto &t = s.colors;
    QTextCharFormat f;
    switch (mark) {
    case Mark::Bold:
        f.setFontWeight(QFont::Bold);
        f.setForeground(t.title);
        break;
    case Mark::Italic: f.setFontItalic(true); break;
    case Mark::Strike: f.setFontStrikeOut(true); f.setForeground(t.subtle); break;
    case Mark::Underline: f.setFontUnderline(true); break;
    case Mark::Highlight:
        f.setBackground(QColor(t.dark ? "#685129" : "#fff0ae"));
        break;
    case Mark::Code:
        f.setFont(s.mono());
        f.setForeground(t.link);
        f.setBackground(t.code);
        break;
    case Mark::Link: case Mark::Wiki: case Mark::Image:
        f.setForeground(t.link);
        f.setFontUnderline(true);
        break;
    case Mark::Math:
        f.setForeground(t.link);
        break;
    case Mark::Footnote: f.setForeground(t.accent); [[fallthrough]];
    case Mark::Super: f.setVerticalAlignment(QTextCharFormat::AlignSuperScript); break;
    case Mark::Sub: f.setVerticalAlignment(QTextCharFormat::AlignSubScript); break;
    case Mark::Escape: break;
    }
    return f;
}

QColor calloutColor(QString kind, const Theme &t)
{
    if (kind == "TIP") return QColor(t.dark ? "#70cdad" : "#116f53");
    if (kind == "CAUTION") return QColor(t.dark ? "#ff9895" : "#b0333c");
    if (kind == "WARNING") return QColor(t.dark ? "#edb556" : "#945807");
    if (kind == "NOTE") return QColor(t.dark ? "#7cbef6" : "#26639e");
    return t.accent;
}

QString codeHtml(const QString &line, const QString &language, const WritingStyle &s, CodeState *state)
{
    QString html;
    int start = 0;
    for (const auto &range : codeFormats(line, language, s, state)) {
        html += line.mid(start, range.start - start).toHtmlEscaped();
        html += QStringLiteral("<span style=\"color:%1\">%2</span>")
                    .arg(range.format.foreground().color().name(), line.mid(range.start, range.length).toHtmlEscaped());
        start = range.start + range.length;
    }
    return html + line.mid(start).toHtmlEscaped();
}

} // namespace inkk
