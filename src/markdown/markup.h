#pragma once

#include <QHash>
#include <QStringList>
#include <Qt>

namespace inkk {

struct Heading {
    int level;
    int position;
    QString text;
    QString id;
};

enum class Kind {
    Blank, Text, Heading, Bullet, Number, Task, Quote, Callout, Rule,
    Table, Code, Math, Diagram, Image, Metadata, Footnote
};

struct Block {
    Kind kind = Kind::Text;
    int first = 0;
    int last = 0; // Inclusive source line numbers.
    int prefix = 0;
    int depth = 0;
    QString info;
    bool closed = true;
    int ordinal = -1; // Display number in a consecutive ordered list. info keeps the source marker.
    int count() const { return last - first + 1; }
    bool list() const { return kind == Kind::Bullet || kind == Kind::Number || kind == Kind::Task; }
    bool figure() const { return kind == Kind::Math || kind == Kind::Diagram || kind == Kind::Image; }
    bool operator==(const Block &) const = default;
};

struct TableData {
    static constexpr int maxColumns=100;
    static constexpr int maxRows=1999; // Header included, excluding the separator.
    QList<QStringList> rows;
    QList<Qt::Alignment> alignment;
    QString markdown() const;
};

struct Manuscript {
    QStringList lines;
    QList<int> offsets;
    QList<Block> blocks;
    QList<int> owner;
    bool literal = false;
    const Block &at(int line) const { return blocks[owner[line]]; }
    int end(const Block &b) const { return offsets[b.last] + int(lines[b.last].size()); }
    int start(const Block &b) const { return offsets[b.first]; }
    QString raw(const Block &block) const;
    QString content(const Block &block) const;
    TableData table(const Block &block) const;
    QList<Heading> headings() const;
    bool replaceSingleLine(int index,const QString &text);
    Manuscript replaceLines(int first, int count, const QStringList &inserted) const;
    static Manuscript parse(const QString &source, bool literal = false);
};

enum class Mark {
    Bold, Italic, Strike, Underline, Highlight, Code, Link, Wiki, Image,
    Math, Super, Sub, Escape, Footnote
};

struct Span {
    Mark mark;
    int start, end;           // Entire [start, end) including punctuation.
    int innerStart, innerEnd; // Visible portion.
    QString target;           // Optional URL, wiki name or footnote.
};

QList<Span> inlineSpans(const QString &line);
QString escapeLinkLabel(QString text);
QString unescapeLinkLabel(QString text);
QString withoutMarkup(const QString &text);
int quotePrefix(const QString &text);
struct CellRange { int begin, end; };
QList<CellRange> tableCellRanges(QStringView row);
QString encodeTableCell(const QString &value);
QString decodeTableCell(const QString &value);
QStringList splitRow(QStringView row);
QString calloutLabel(const QString &kind);
QString slug(const QString &heading);
QString headingId(const QString &text,QHash<QString,int> &used);
int headingIndex(const QList<Heading> &headings,const QString &fragment);

} // namespace inkk
