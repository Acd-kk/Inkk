#pragma once

#include "markdown/markup.h"
#include "ui/theme.h"
#include <QFontMetricsF>
#include <QPainter>
#include <QTextFormat>

namespace inkk::page {

// Both layouts measure from the first printable pixel. Only the editor has
// a separate gutter where the user can pick up a block.
inline constexpr int gutter = 26;
inline constexpr int sourcePadding = 24;
inline constexpr int sourceLine = QTextFormat::UserProperty + 23;
inline constexpr int horizontalRule = QTextFormat::UserProperty + 24;

inline int sideMargin(int width, int column)
{
    return qMax(qBound(32, width / 11, 78), (width - column) / 2);
}

inline int verticalMargin(int height)
{
    return qBound(28, height / 14, 62);
}

inline qreal lineHeight(const WritingStyle &style)
{
    return style.size * style.leading / 100.;
}

inline qreal paragraphGap(const WritingStyle &style)
{
    return qMax(8., style.size * .60);
}

inline QFont markerFont(const WritingStyle &style)
{
    auto font=style.body();
    font.setWeight(QFont::DemiBold);
    return font;
}

inline QString markerText(const Block &block)
{
    if (block.kind==Kind::Number) return QString::number(block.ordinal)+".";
    if (block.kind==Kind::Task) return block.info=="[ ]" ? QString("☐") : QString("☑");
    return QString("•");
}

struct ListMarker {
    QString text;
    qreal advance;
    qreal indent;
};

inline ListMarker listMarker(const Block &block,const WritingStyle &style,qreal width,const QPaintDevice *device)
{
    // The entire selectable prefix, including its gap, hangs outside the
    // text column. Use the actual marker font for wide numerals and fallback glyphs.
    const QString text=markerText(block)+"  ";
    const qreal advance=QFontMetricsF(markerFont(style),device).horizontalAdvance(text);
    const qreal base=qMax(26.,style.size*1.5);
    const qreal indent=qMax(base,qMin(width/3.,base+block.depth*style.size*1.25));
    return {text,advance,qMax(advance,indent)};
}

inline void drawRule(QPainter &painter, const QRectF &row, const QColor &color)
{
    // A rule occupies a line of layout, but only its center is inked.
    painter.fillRect(QRectF(row.left(), row.center().y() - .5, row.width(), 1.), color);
}

} // namespace inkk::page
