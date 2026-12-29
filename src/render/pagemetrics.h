#pragma once

#include "markdown/markup.h"
#include "ui/theme.h"
#include <QFontMetricsF>
#include <QPainter>
#include <QTextBlock>
#include <QTextFormat>
#include <QTextLayout>

namespace inkk::page {

// Both layouts measure from the first printable pixel. Only the editor has
// a separate gutter where the user can pick up a block.
inline constexpr int gutter = 26;
inline constexpr int sourcePadding = 24;
inline constexpr int sourceLine = QTextFormat::UserProperty + 23;
inline constexpr int horizontalRule = QTextFormat::UserProperty + 24;
inline constexpr int taskChecked = QTextFormat::UserProperty + 25;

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

// Leave explicit whitespace, lists and structural blocks alone. Avoid adding
// characters to the source (or shifting offsets for search and selection).
inline bool indented(const WritingStyle &style,const Block &block,QStringView text)
{
    return style.indentParagraphs && block.kind==Kind::Text && !text.isEmpty() && !text.front().isSpace();
}

inline qreal firstLineIndent(const WritingStyle &style,qreal width)
{
    return qMin(style.size*2.,width/3.);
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

inline QRectF taskBounds(qreal textX,qreal centerY,int pixels)
{
    const qreal half=qMin(10.,pixels*.47);
    return {textX-25,centerY-half,half*2,half*2};
}

inline void drawTask(QPainter &p,const QRectF &box,bool done,const Theme &colors)
{
    p.save();
    p.setBrush(done ? colors.accent : colors.paper);
    p.setPen(QPen(done ? colors.accent : colors.muted,1.45));
    p.drawRoundedRect(box,4,4);
    if (done) {
        p.translate(box.center());
        p.scale(box.width()/16.,box.height()/16.);
        p.setPen(QPen(colors.paper,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPolyline(QPolygonF{{-4,0},{-1,3},{4.5,-3}});
    }
    p.restore();
}

inline void drawTaskMarker(QPainter &p,const QTextBlock &block,const QRectF &bounds,const WritingStyle &style)
{
    if (!block.layout()->lineCount()) return;
    const auto line=block.layout()->lineAt(0);
    const auto format=block.blockFormat();
    const qreal center=bounds.top()+line.y()+line.height()/2;
    const auto box=taskBounds(bounds.left()+format.leftMargin(),center,style.size);
    drawTask(p,box,format.boolProperty(taskChecked),style.colors);
}

inline void drawRule(QPainter &painter, const QRectF &row, const QColor &color)
{
    // A rule occupies a line of layout, but only its center is inked.
    painter.fillRect(QRectF(row.left(), row.center().y() - .5, row.width(), 1.), color);
}

} // namespace inkk::page
