#pragma once

#include "markdown/markup.h"
#include "typeset.h"

#include <QHash>
class QTextDocument;

namespace inkk {

struct Run {
    QString text;
    QString link;
    uint marks = 0;
    int figure = -1;
    bool has(Mark flag) const { return marks & (1u << uint(flag)); }
};

struct Section {
    Block block;
    QString text;
    QString id;
    QList<Run> runs;
    QList<QList<QList<Run>>> cells;
    QList<Qt::Alignment> alignments;
    bool spaced = false;
};

struct Illustration {
    FigureType type;
    QString source;
    Figure figure;
};

struct Publication {
    WritingStyle style;
    QString title;
    QList<Section> sections;
    QList<Illustration> assets;
    bool pending = false;
    QStringList warnings;
    bool literal = false;
};

enum class Resolve { Background, Immediate, LocalImages };
Publication composeText(const QString &source, const QString &language, const WritingStyle &style);
Publication compose(const QString &source, const QString &directory, const WritingStyle &style,
                    Resolve mode = Resolve::Immediate, const QString &title = {});
Publication composeTable(const TableData &table, const QString &directory, const WritingStyle &style,
                         Resolve mode);
QList<qreal> tableWidths(const Publication &book,const Section &table,qreal available);
std::shared_ptr<QTextDocument> layoutCell(const Publication &book,const QList<Run> &runs,
                                          Qt::Alignment alignment,bool header,qreal width);
QString webPage(const Publication &publication, bool toc = true);
void typesetDocument(QTextDocument *doc, const Publication &publication, qreal width,
                     bool interactive = false, int verticalMargin = 0);
QByteArray pngBytes(const QImage &image);
QString safeUrl(QString raw);

} // namespace inkk
