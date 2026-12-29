#include "publication.h"
#include "pagemetrics.h"
#include "textstyle.h"
#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QSvgRenderer>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextTable>

namespace inkk {

// Keep generated TeX and diagrams as paths up to the final paint device.
// Real photographs stay on Qt's standard raster image path.
class VectorIllustration final : public QObject, public QTextObjectInterface
{
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)
public:
    using QObject::QObject;
    static constexpr int type = QTextFormat::UserObject+1;
    static constexpr int svgData = QTextFormat::UserProperty+2;

    QSizeF intrinsicSize(QTextDocument *,int,const QTextFormat &format) override
    {
        return {format.doubleProperty(QTextFormat::ImageWidth),format.doubleProperty(QTextFormat::ImageHeight)};
    }

    void drawObject(QPainter *painter,const QRectF &rect,QTextDocument *doc,int,
                    const QTextFormat &format) override
    {
        // A block at a page break can be offered to both paint passes. SVG
        // markers can reset clipping, so skip objects outside this page before
        // invoking the renderer. This also avoids duplicate PDF text.
        if (painter->hasClipping() && !painter->clipBoundingRect().intersects(rect)) return;
        QSvgRenderer renderer;
        painter->save();
        if (renderer.load(format.property(svgData).toByteArray())) {
            renderer.render(painter,rect);
        } else {
            const QUrl name(format.stringProperty(QTextFormat::ImageName));
            painter->drawImage(rect,doc->resource(QTextDocument::ImageResource,name).value<QImage>());
        }
        painter->restore();
    }
};

namespace {
enum class Surface { Export, Preview, EditorCell };

void renderRuns(QTextCursor &cursor, const Publication &book, const QList<Run> &runs,
                QTextCharFormat base, qreal width, Surface surface, int sourceLine=0)
{
    const auto &s = book.style;
    const bool quote=cursor.blockFormat().intProperty(QTextFormat::BlockQuoteLevel)>0;
    for (const auto &run : runs) {
        auto fmt = base;
        for (int i = 0; i <= int(Mark::Footnote); ++i)
            if (run.has(Mark(i))) fmt.merge(emphasis(Mark(i),s));
        // An inline code font can override the strike on a completed task.
        if (base.fontStrikeOut() || run.has(Mark::Strike)) fmt.setFontStrikeOut(true);
        if (!run.link.isEmpty()) {
            fmt.setAnchor(true);
            fmt.setAnchorHref(run.link);
        }
        if (run.figure >= 0) {
            const auto &item = book.assets[run.figure];
            const auto &fig = item.figure;
            if (fig.valid()) {
                auto size = fig.size;
                if (item.type == FigureType::InlineMath) {
                    size = inlineMathSize(size,s.size,width);
                } else if (item.type == FigureType::Math) size *= s.size/17.;
                else if (item.type == FigureType::Image && item.figure.pixels.devicePixelRatio() > 1)
                    size /= item.figure.pixels.devicePixelRatio();
                if (size.width() > width || size.height() > 850)
                    size.scale(qMax(1.,width),850,Qt::KeepAspectRatio);
                QTextImageFormat image;
                image.setName("inkk:/figure/"+QString::number(run.figure));
                image.setWidth(size.width());
                image.setHeight(size.height());
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
                image.setMaximumWidth(QTextLength(QTextLength::PercentageLength,100));
#endif
                image.setProperty(QTextFormat::ImageAltText,run.text);
                image.setVerticalAlignment(QTextCharFormat::AlignMiddle);
                if (surface==Surface::Preview) {
                    image.setAnchor(true);
                    // Asset IDs are shared by identical images and equations. A
                    // source jump must point to the occurrence that was clicked.
                    image.setAnchorHref(QString("inkk-figure:%1#%2").arg(run.figure).arg(sourceLine));
                    image.setToolTip(QObject::tr("点击放大"));
                }
                if (surface==Surface::EditorCell)
                    cursor.document()->addResource(QTextDocument::ImageResource,QUrl(image.name()),fig.pixels);
                if (surface==Surface::Export && item.type!=FigureType::Image && !fig.svg.isEmpty()) {
                    image.setObjectType(VectorIllustration::type);
                    image.setProperty(VectorIllustration::svgData,fig.svg);
                    cursor.insertText(QString(QChar::ObjectReplacementCharacter),image);
                } else cursor.insertImage(image);
                continue;
            }
            fmt.setForeground(s.colors.subtle);
            fmt.setToolTip(fig.error);
            if (fig.pending) {
                cursor.insertText(QObject::tr("正在排版…"),fmt);
                continue;
            }
        }
        cursor.insertText(QString(run.text).replace('\n',QChar::LineSeparator),fmt);
        if (quote) sourceLine+=run.text.count('\n');
    }
}

void renderTable(QTextCursor &cursor, const Section &part, const Publication &book, qreal width, bool interactive)
{
    const auto &s = book.style;
    const auto &t = s.colors;
    QTextTableFormat format;
    format.setWidth(QTextLength(QTextLength::PercentageLength,100));
    format.setBorder(1);
    format.setBorderBrush(t.border);
    format.setBorderCollapse(true);
    format.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
    format.setCellPadding(8);
    format.setCellSpacing(0);
    format.setHeaderRowCount(1);
    // The interactive code panel extends 8 px above its first text line.
    format.setBottomMargin(interactive ? 8+page::paragraphGap(s) : 8);
    const int columns = part.alignments.size();
    if (!columns || part.cells.isEmpty()) return;
    const auto widths=tableWidths(book,part,width);
    QList<QTextLength> constraints;
    for (auto w:widths)
        constraints.append(QTextLength(QTextLength::PercentageLength,100.*w/qMax(1.,width)));
    format.setColumnWidthConstraints(constraints);
    auto *table = cursor.insertTable(part.cells.size(),columns,format);
    for (int i=0;i<part.cells.size();++i) {
        const int sourceLine=part.block.first+i+(i>0 ? 1 : 0); // skip the delimiter row
        for (int j=0;j<columns;++j) {
            auto cell = table->cellAt(i,j);
            auto cellformat = cell.format();
            cellformat.setBackground(i == 0 ? t.card : t.paper);
            cell.setFormat(cellformat);
            auto cur = cell.firstCursorPosition();
            auto block = cur.blockFormat();
            block.setAlignment(part.alignments[j]);
            block.setLineHeight(120,QTextBlockFormat::ProportionalHeight);
            if (interactive) block.setProperty(page::sourceLine,sourceLine);
            cur.setBlockFormat(block);
            auto text = ink(t.ink,i == 0 ? QFont::DemiBold : QFont::Normal,s.size-1);
            renderRuns(cur,book,part.cells[i][j],text,qMax(1.,widths[j]-20),
                       interactive ? Surface::Preview : Surface::Export,sourceLine);
        }
    }
    cursor.setPosition(table->lastPosition()+1);
}

void renderCode(QTextCursor &cursor, const Section &part, int index, const Publication &book, bool interactive)
{
    const auto &s = book.style;
    const auto &t = s.colors;
    auto block = cursor.blockFormat();
    if (!book.literal) {
        block.setBackground(t.card);
        block.setLeftMargin(15);
        block.setRightMargin(15);
        block.setProperty(QTextFormat::BlockCodeLanguage,part.block.info);
    }
    block.setBottomMargin(0);
    block.setLineHeight(150,QTextBlockFormat::ProportionalHeight);
    cursor.setBlockFormat(block);
    if (!book.literal) {
        auto label = ink(t.subtle,QFont::Normal,13);
        cursor.insertText(part.block.info.isEmpty() ? "text" : part.block.info,label);
        if (interactive) {
            label.setForeground(t.accent);
            label.setAnchor(true);
            label.setAnchorHref("inkk-copy:"+QString::number(index));
            cursor.insertText(QObject::tr("     复制"),label);
        }
    }
    block.setTopMargin(0);
    const auto lines = part.text.split('\n');
    CodeState state=CodeState::None;
    for (int i=0;i<lines.size();++i) {
        if (i+1 == lines.size()) block.setBottomMargin(9);
        if (book.literal && interactive) block.setProperty(page::sourceLine,i);
        if (i || !book.literal) cursor.insertBlock(block);
        else cursor.setBlockFormat(block);
        const auto &line = lines[i];
        QTextCharFormat fmt;
        fmt.setFont(s.mono());
        fmt.setForeground(t.ink);
        int pos = 0;
        const auto ranges = codeFormats(line,part.block.info,s,&state);
        for (const auto &range : ranges) {
            if (range.start > pos) cursor.insertText(line.mid(pos,range.start-pos),fmt);
            auto span = fmt;
            span.merge(range.format);
            cursor.insertText(line.mid(range.start,range.length),span);
            pos = range.start+range.length;
        }
        cursor.insertText(line.mid(pos),fmt);
    }
}
} // namespace

QList<qreal> tableWidths(const Publication &book,const Section &table,qreal available)
{
    const int count=table.alignments.size();
    if (!count || available<=0) return {};
    const auto &s=book.style;
    const qreal average=available/count;
    const qreal floor=qMin(average*.75,qMax(76.,s.size*4.5));
    QList<qreal> widths(count,floor);
    auto bold=s.body(s.size-1);
    bold.setWeight(QFont::DemiBold);
    const QFontMetricsF plain(s.body(s.size-1)), strong(bold), mono(s.mono());
    for (int row=0;row<table.cells.size();++row) {
        for (int col=0;col<count;++col) {
            qreal line=0,widest=0;
            for (const auto &run:table.cells[row][col]) {
                if (run.figure>=0) {
                    const auto &asset=book.assets[run.figure];
                    const auto &fig=asset.figure;
                    if (fig.pending) { line+=s.size*5; continue; }
                    if (fig.valid()) {
                        line+=asset.type==FigureType::InlineMath
                            ? inlineMathSize(fig.size,s.size,available).width() : qMin(average,fig.size.width());
                        continue;
                    }
                }
                const auto &metrics=run.has(Mark::Code) ? mono : row==0 || run.has(Mark::Bold) ? strong : plain;
                if (!run.text.contains('\n')) line+=metrics.horizontalAdvance(run.text);
                else {
                    const auto parts=run.text.split('\n');
                    for (int i=0;i<parts.size();++i) {
                        if (i) { widest=qMax(widest,line); line=0; }
                        line+=metrics.horizontalAdvance(parts[i]);
                    }
                }
            }
            widths[col]=qMax(widths[col],qMin(available,qCeil(qMax(line,widest))+23.));
        }
    }
    // Preserve a usable minimum in every column. Share spare space equally
    // or compress only the part above that minimum when wrapping is needed.
    qreal total=0;
    for (const auto w:std::as_const(widths)) total+=w;
    for (auto &w:widths) {
        if (total<=available) w+=(available-total)/count;
        else w=floor+(w-floor)*(available-count*floor)/(total-count*floor);
    }
    return widths;
}

std::shared_ptr<QTextDocument> layoutCell(const Publication &book,const QList<Run> &runs,
                                          Qt::Alignment alignment,bool header,qreal width)
{
    auto doc=std::make_shared<QTextDocument>();
    doc->setUndoRedoEnabled(false);
    doc->setLayoutEnabled(false);
    doc->setDocumentMargin(0);
    doc->setDefaultFont(book.style.body(book.style.size-1));
    doc->setTextWidth(width);
    QTextOption option;
    option.setAlignment(alignment);
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    doc->setDefaultTextOption(option);
    QTextCursor cursor(doc.get());
    QTextBlockFormat block;
    block.setAlignment(alignment);
    cursor.setBlockFormat(block);
    auto base=ink(book.style.colors.ink,header ? QFont::DemiBold : QFont::Normal,book.style.size-1);
    renderRuns(cursor,book,runs,base,width,Surface::EditorCell);
    doc->setLayoutEnabled(true);
    return doc;
}

void typesetDocument(QTextDocument *doc,const Publication &book,qreal width,bool interactive,int verticalMargin)
{
    const auto &s = book.style;
    const auto &t = s.colors;
    doc->setUndoRedoEnabled(false);
    doc->setLayoutEnabled(false);
    doc->clear();
    doc->setDocumentMargin(0);
    doc->setDefaultFont(s.body());
    doc->setTextWidth(width);
    auto frame=doc->rootFrame()->frameFormat();
    frame.setTopMargin(verticalMargin);
    frame.setBottomMargin(verticalMargin);
    doc->rootFrame()->setFrameFormat(frame);
    const auto *device=doc->documentLayout()->paintDevice();
    const auto bodyHeight=qMax(page::lineHeight(s),QFontMetricsF(s.body(),device).height()+2);
    if (!interactive && !doc->documentLayout()->handlerForObject(VectorIllustration::type))
        doc->documentLayout()->registerHandler(VectorIllustration::type,new VectorIllustration(doc->documentLayout()));
    doc->setMetaInformation(QTextDocument::DocumentTitle,book.title);
    for (int i=0; i<book.assets.size();++i) {
        const auto &fig = book.assets[i].figure;
        if (fig.valid()) doc->addResource(QTextDocument::ImageResource,QUrl("inkk:/figure/"+QString::number(i)),fig.pixels);
    }
    QTextCursor cursor(doc);
    bool needBlock = false;
    for (int i=0;i<book.sections.size();++i) {
        const auto &part = book.sections[i];
        const auto &b = part.block;
        const auto kind = b.kind;
        QTextBlockFormat block;
        if (interactive) block.setProperty(page::sourceLine,b.first);
        block.setLineHeight(bodyHeight,QTextBlockFormat::MinimumHeight);
        const qreal gap=i && part.spaced ? page::paragraphGap(s) : 0;
        block.setTopMargin(gap);
        if (page::indented(s,b,part.text)) block.setTextIndent(page::firstLineIndent(s,width));
        QString marker;
        auto text = ink(t.ink);
        if (kind == Kind::Heading) {
            if (!part.id.isEmpty()) block.setHeadingLevel(b.depth);
            const auto height=QFontMetricsF(s.body(s.headingSize(b.depth)),device).height();
            block.setLineHeight(qMax(bodyHeight,height*1.10),QTextBlockFormat::MinimumHeight);
            block.setTopMargin(i ? gap+s.size*.55 : 0);
            block.setBottomMargin(s.size*.25);
            text = ink(t.title,QFont::DemiBold,s.headingSize(b.depth));
        } else if (b.list()) {
            const auto label=page::listMarker(b,s,width,device);
            marker=label.text;
            block.setLeftMargin(label.indent);
            block.setTextIndent(-label.advance);
            block.setTopMargin(i ? gap+2 : 1);
            block.setBottomMargin(1);
            if (kind==Kind::Task)
                block.setProperty(page::taskChecked,b.info!="[ ]");
            if (kind == Kind::Task && b.info != "[ ]") {
                text.setFontStrikeOut(true);
                text.setForeground(t.subtle);
            }
        } else if (kind == Kind::Quote || kind == Kind::Callout) {
            const auto accent = calloutColor(b.info,t);
            block.setLeftMargin(17);
            block.setRightMargin(8);
            block.setProperty(QTextFormat::BlockQuoteLevel,1);
            block.setProperty(QTextFormat::UserProperty+1,accent);
            block.setTopMargin(16);
            block.setBottomMargin(14);
            if (kind==Kind::Callout || !interactive)
                block.setBackground(t.mix(t.paper,accent,t.dark ? .12 : .055));
            text.setForeground(kind == Kind::Quote ? t.subtle : t.ink);
        } else if (kind == Kind::Table) {
            block.setLineHeight(1,QTextBlockFormat::FixedHeight);
            block.setBottomMargin(0);
        } else if (b.figure()) {
            block.setAlignment(Qt::AlignCenter);
            block.setTopMargin(14);
            block.setBottomMargin(12);
            block.setLineHeight(100,QTextBlockFormat::ProportionalHeight);
        } else if (kind == Kind::Footnote) {
            text = ink(t.subtle,QFont::Normal,s.size-2);
        } else if (kind == Kind::Rule) {
            block.setProperty(page::horizontalRule,true);
            block.setLineHeight(page::lineHeight(s),QTextBlockFormat::FixedHeight);
        }
        if (!part.id.isEmpty()) text.setAnchorNames({part.id});
        if (needBlock) cursor.insertBlock(block,text);
        else cursor.setBlockFormat(block);
        needBlock = true;
        if (kind == Kind::Table) {
            renderTable(cursor,part,book,width,interactive);
            needBlock = false;
            continue;
        }
        if (kind == Kind::Code || kind == Kind::Metadata) {
            renderCode(cursor,part,i,book,interactive);
            continue;
        }
        if (b.list()) {
            // Keep the selectable prefix and its advance for plain-text copy.
            // Paint the box independently of font fallback in the reader, PDF and PNG.
            const QColor color=block.hasProperty(page::taskChecked) ? QColor(Qt::transparent) : t.accent;
            cursor.insertText(marker,ink(color,QFont::DemiBold));
        } else if (kind == Kind::Callout) {
            cursor.insertText(calloutLabel(b.info)+QChar::LineSeparator,ink(calloutColor(b.info,t),QFont::DemiBold));
        } else if (kind == Kind::Footnote) {
            auto label = ink(t.accent,QFont::DemiBold,s.size-2);
            label.setAnchorNames({part.id});
            cursor.insertText("["+b.info+"]  ",label);
        }
        const auto room=qMax(1.,width-block.leftMargin()-block.rightMargin()-8);
        renderRuns(cursor,book,part.runs,text,room,interactive ? Surface::Preview : Surface::Export,
                   b.first+(kind==Kind::Callout ? 1 : 0));
    }
    doc->setLayoutEnabled(true);
    doc->setModified(false);
}
} // namespace inkk

#include "documentlayout.moc"
