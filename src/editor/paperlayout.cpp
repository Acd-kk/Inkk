#include "paperlayout.h"
#include "render/pagemetrics.h"
#include "render/publication.h"
#include "render/textstyle.h"

#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QTextDocument>
#include <QTimer>
#include <QVarLengthArray>
#include <algorithm>

namespace inkk {
namespace {

int columns(int n)
{
    int digits = 1;
    while (n >= 10) {
        ++digits;
        n /= 10;
    }
    return digits;
}

bool codeLike(const Block &b)
{
    return b.kind == Kind::Code || b.kind == Kind::Metadata || b.kind == Kind::Diagram || b.kind == Kind::Math;
}

// Qt permits a break between any two ideographs. When that would separate
// a short quantity from its unit, move the whole expression to the next run.
// Keep all offsets in the original document, including for hit testing.
void wrapQuantity(QTextLine &run,QStringView text,qreal available)
{
    const int end=run.textStart()+run.textLength();
    if (end>=text.size() || end-run.textStart()<5) return;
    const auto number=[](QChar c) {
        return c.isDigit() || QStringView(u"零〇一二两兩三四五六七八九十百千万萬亿億几幾半").contains(c);
    };
    if (!number(text[end-1])) return;
    int unit=end, start=end-1;
    while (unit<text.size() && unit-end<6 && number(text[unit])) ++unit;
    if (unit>=text.size() || !QStringView(u"年季月周週天日时時分秒次个個件本份位家元块塊公里米层層页頁台臺").contains(text[unit])) return;
    while (start>run.textStart() && unit-start<6 && number(text[start-1])) --start;
    if (start<=run.textStart() || number(text[start-1])) return;
    const qreal width=run.cursorToX(start)-run.cursorToX(run.textStart());
    if (width>=available*.6 && width<available) run.setLineWidth(width+.25);
}

// QTextLayout::drawCursor inverts a full font box, including the generous
// ascender space of CJK fallback fonts. Keep a one-DIP stroke between glyphs.
void drawCaret(QPainter *p, const QTextLayout *layout, int position, qreal em, qreal rowHeight, QColor color)
{
    const auto line = layout->lineForTextPosition(position);
    if (!line.isValid()) return;
    const auto device = p->deviceTransform();
    const auto sx = device.m11(), sy = device.m22();
    if (sx<=0 || sy<=0) return;
    const auto origin = layout->position();
    const auto x = origin.x()+line.cursorToX(position);
    const auto center = origin.y()+line.y()+line.height()/2+qMax(0.,line.height()-em)*.15;
    const int width = qMax(1,qRound(sx));
    const int height = qMax(1,qRound(qMin(em,rowHeight)*sy));
    const int left = qRound((x*sx+device.dx())-width/2.);
    const int top = qRound((center*sy+device.dy())-height/2.);
    p->setRenderHint(QPainter::Antialiasing,false);
    p->fillRect(QRectF((left-device.dx())/sx,(top-device.dy())/sy,width/sx,height/sy),color);
}

} // namespace

PaperLayout::PaperLayout(QTextDocument *doc, const QString &fileLanguage)
    : QAbstractTextDocumentLayout(doc), language(fileLanguage), visual(language.isEmpty())
{
    style.colors = themeFor(false);
    auto *batch = new QTimer(this);
    batch->setSingleShot(true);
    batch->setInterval(36);
    connect(&Typesetter::instance(), &Typesetter::ready, this, [this, batch] {
        if (visual && pendingFigures && !batch->isActive())
            batch->start();
    });
    connect(batch, &QTimer::timeout, this, &PaperLayout::refresh);
}

void PaperLayout::configure(const WritingStyle &next, const QString &directory, bool live, bool focusOn, int pad,int viewport,
                            const QString &fileLanguage)
{
    const auto width=qMax(80,viewport);
    const bool changed = next != style || base != directory || visual != live || padding != pad || pageWidth!=width
                         || language != fileLanguage;
    const bool reparse = language.isEmpty() != fileLanguage.isEmpty();
    language = fileLanguage;
    if (visual!=live) raw=-1;
    pageWidth=width;
    base = directory;
    style = next;
    padding = pad;
    visual = live;
    focus = focusOn;
    if (reparse) {
        reflow(true);
    } else if (changed) {
        refresh();
    } else {
        emit update();
    }
}

void PaperLayout::setRawBlock(int first)
{
    if (first == raw)
        return;
    raw = first;
    refresh();
}

void PaperLayout::setCaret(int offset)
{
    const int line = document()->findBlock(offset).blockNumber();
    if (!document()->isLayoutEnabled()) {
        activeLine=line;
        caret=offset;
        return;
    }
    if (line < 0 || line >= book.lines.size())
        return;
    const int previous = activeLine;
    const auto needsReveal = [&](int i, int pos) {
        if (!visual || i < 0 || i >= book.lines.size())
            return -1;
        const auto &block = book.at(i);
        if (block.kind == Kind::Code || block.figure() || block.kind == Kind::Table)
            return -1;
        const int local = pos - book.offsets[i];
        if (block.kind==Kind::Rule && local>0 && local<book.lines[i].size()) return 0;
        for (const auto &span : inlineSpans(book.lines[i])) {
            if (local > span.start && local < span.end)
                return span.start;
        }
        return -1;
    };
    const int last = needsReveal(previous, caret);
    const int next = needsReveal(line, offset);
    caret = offset;
    activeLine = line;
    if (raw >= 0 && book.at(line).first != raw) {
        raw = -1;
        refresh();
    } else if (previous != line || last != next) {
        if (last >= 0 && previous != line)
            reflow(false, previous);
        if (next >= 0 || (last >= 0 && previous == line))
            reflow(false, line);
        if (focus)
            emit update();
    }
}

QScopedValueRollback<int> PaperLayout::managingGeometry()
{
    return QScopedValueRollback<int>(geometryRevision,rows.isEmpty() ? -1 : document()->revision());
}

void PaperLayout::documentChanged(int position, int removed, int added)
{
    if (layingOut)
        return;
    // QTextEdit reports a full insert when rebinding a tab or resetting its
    // page width. configure() handles the real viewport and style changes.
    // Ignore only synthetic inserts while the text and shaped rows survive.
    if (geometryRevision>=0 && position==0 && !removed && added==document()->characterCount()
        && geometryRevision==document()->revision() && rows.size()==document()->blockCount()
        && document()->firstBlock().layout()->lineCount()>0)
        return;
    const auto block=document()->findBlock(position);
    const int i=block.blockNumber();
    const int count=document()->blockCount();
    const bool sameWidth=pageWidth==laidOutWidth;
    if (sameWidth && i>=0 && i<count && book.lines.size()==count && (added || removed) &&
        position+removed<=book.offsets[i]+book.lines[i].size()+1 &&
        position+added<=block.position()+block.length() && block.position()==book.offsets[i]) {
        const auto &b=book.at(i);
        if ((!b.figure() || raw==b.first || !visual) && b.kind!=Kind::Table
            && book.replaceSingleLine(i,block.text())) {
            reflow(false,i);
            return;
        }
    }
    const auto tail=document()->findBlock(qMin(position+added,document()->characterCount()-1));
    const bool partial=sameWidth && !book.lines.isEmpty() && rows.size()==book.lines.size()
        && i>=0 && tail.isValid() && (added || removed) && (i>0 || tail.blockNumber()+1<count);
    reflow(true,-1,partial ? i : -1,tail.blockNumber());
}

void PaperLayout::refresh()
{
    reflow(book.lines.isEmpty());
}

void PaperLayout::reflow(bool parse,int only,int changedFirst,int changedLast)
{
    if (layingOut || !document()->isLayoutEnabled())
        return;
    QScopedValueRollback guard(layingOut, true);
    Manuscript before;
    QList<Row> beforeRows;
    const bool reuse=changedFirst>=0 && changedLast>=changedFirst;
    const bool hadPending=pendingFigures;
    if (reuse) {
        before=std::move(book);
        beforeRows.swap(rows);
    }
    if (parse) {
        const int removed=changedLast-changedFirst+1+before.lines.size()-document()->blockCount();
        if (reuse && removed>=0 && changedFirst+removed<=before.lines.size() && changedLast<document()->blockCount()) {
            QStringList changed;
            changed.reserve(changedLast-changedFirst+1);
            auto block=document()->findBlockByNumber(changedFirst);
            for (int i=changedFirst;i<=changedLast;++i,block=block.next()) changed.append(block.text());
            book=before.replaceLines(changedFirst,removed,changed);
        } else {
            auto text = document()->toRawText();
            text.replace(QChar::ParagraphSeparator, '\n');
            book = Manuscript::parse(text,!language.isEmpty());
        }
        if (raw >= book.lines.size())
            raw = -1;
    }
    const qreal width = pageWidth;
    // Hold the previous frame's image leases until the new one is composed.
    decltype(cards) previousCards;
    decltype(pictures) previousPictures;
    if (only < 0 || only >= book.lines.size() || rows.size() != book.lines.size() || width != laidOutWidth) {
        only = -1;
        previousCards.swap(cards);
        previousPictures.swap(pictures);
        pendingFigures=reuse && hadPending;
        rows.resize(book.lines.size());
    }

    const int delta=book.lines.size()-before.lines.size();
    if (parse && (!columnWeights.isEmpty() || !rowSizes.isEmpty())) {
        auto widths=std::move(columnWeights);
        auto heights=std::move(rowSizes);
        columnWeights.clear();
        rowSizes.clear();
        if (reuse) for (const auto &b:std::as_const(book.blocks)) {
            if (b.kind!=Kind::Table) continue;
            const int prior=b.first>changedLast ? b.first-delta : b.first;
            if (widths.contains(prior)) columnWeights.insert(b.first,widths.value(prior));
            if (heights.contains(prior)) rowSizes.insert(b.first,heights.value(prior));
        }
    }
    int begin = qMax(0, only);
    if (reuse && changedFirst>1 && previousCards.isEmpty() && previousPictures.isEmpty()) {
        // Compare actual parsed blocks, so a newly closed fence or formula
        // can still invalidate earlier rows. Leave the adjacent block to Qt.
        int limit=changedFirst-1;
        if (activeLine>=0) limit=qMin(limit,activeLine);
        if (raw>=0) limit=qMin(limit,raw);
        const auto count=qMin(book.blocks.size(),before.blocks.size());
        for (int k=0;k<count;++k) {
            const auto &b=book.blocks.at(k);
            if (b.last>=limit || b!=before.blocks.at(k)) break;
            begin=b.last+1;
        }
        std::copy_n(beforeRows.cbegin(),begin,rows.begin());
    }
    auto option=document()->defaultTextOption();
    option.setWrapMode(visual || style.wrapSource ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::NoWrap);
    option.setTabStopDistance(QFontMetricsF(style.mono(visual ? 0 : style.size)).horizontalAdvance("    "));
    qreal y = begin == 0 ? padding : rows[begin - 1].y + rows[begin - 1].height;
    auto block = document()->findBlockByNumber(begin);
    bool propagate=false;
    for (int i = begin; i < rows.size() && block.isValid(); ++i, block = block.next()) {
        auto &row = rows[i];
        const qreal oldHeight = row.height, oldY=row.y;
        const auto oldState=row.continuation;
        row.y = y;
        bool retained=false;
        if (reuse && i!=activeLine) {
            const auto &b=book.at(i);
            const int shift=b.first>changedLast ? delta : 0;
            const int old=i-shift;
            if ((b.last<changedFirst || b.first>changedLast) && old>=0 && old<beforeRows.size()
                && old!=activeLine && before.lines.at(old)==book.lines.at(i) && block.layout()->lineCount()>0) {
                auto prior=before.at(old);
                prior.first+=shift;
                prior.last+=shift;
                if (prior==b && (old==0)==(i==0)
                    && (language.isEmpty() || i==0 || rows[i-1].continuation==beforeRows[old-1].continuation)
                    && (old==beforeRows.size()-1)==(i==rows.size()-1)
                    && raw!=b.first && raw!=prior.first-shift) {
                    row=beforeRows[old];
                    row.y=y;
                    if (i==b.first && previousCards.contains(old)) cards.insert(i,previousCards.take(old));
                    if (previousPictures.contains(old)) pictures.insert(i,previousPictures.take(old));
                    retained=true;
                }
            }
        }
        if (!retained && (only < 0 || only == i || propagate)) {
            pictures.remove(i);
            layoutLine(i,block,width,option);
            propagate=only>=0 && oldState!=row.continuation && (!language.isEmpty() || i<book.at(i).last);
        }
        block.layout()->setPosition({0, row.y});
        y += row.height;
        if (only>=0 && !propagate && oldY==row.y && oldHeight==row.height) {
            y = size.height() - padding;
            break;
        }
    }

    laidOutWidth=width;
    qreal extent=width;
    if (!visual && !style.wrapSource) {
        for (const auto &row:std::as_const(rows)) extent=qMax(extent,row.extent);
    }
    const QSizeF next(extent, y + padding);
    if (size != next) {
        size = next;
        emit documentSizeChanged(size);
        // A scrollbar can appear synchronously while the layout is guarded.
        if (laidOutWidth!=pageWidth)
            QTimer::singleShot(0,this,[this] {
                if (laidOutWidth!=pageWidth) refresh();
            });
    }
    emit update();
}

void PaperLayout::measureCard(const Block &b, qreal width)
{
    Card card;
    const qreal content = qMax(60., b.kind==Kind::Image ? width : width - 16.);
    if (b.kind == Kind::Table) {
        card.table = book.table(b);
        const int count=card.table.alignment.size();
        const auto rendered=composeTable(card.table,base,style,Resolve::Background);
        pendingFigures|=rendered.pending;
        for (const auto &asset:rendered.assets)
            if (asset.figure.lease) card.leases.append(asset.figure.lease);
        const auto &section=rendered.sections.first();
        const auto weights=columnWeights.value(b.first);
        card.columns.append(0.);
        if (weights.size()==count) {
            for (auto weight : weights) card.columns.append(card.columns.last()+weight*content);
        } else {
            for (auto width:tableWidths(rendered,section,content))
                card.columns.append(card.columns.last()+width);
        }
        for (auto &edge:card.columns) edge=qRound(edge);
        auto font=style.body(style.size - 1);
        const QFontMetrics regular(font);
        font.setWeight(QFont::DemiBold);
        const QFontMetrics heading(font);
        qreal h = 0;
        for (int row=0;row<card.table.rows.size();++row) {
            int tallest = 0;
            for (int col=0;col<count;++col) {
                const auto &cell=card.table.rows[row][col];
                const auto &runs=section.cells[row][col];
                const auto width=qMax(1,int(card.columns[col+1]-card.columns[col])-18);
                if (runs.size()==1 && !runs[0].marks && runs[0].text==cell) {
                    const auto &fm=row==0 ? heading : regular;
                    const auto rect=fm.boundingRect(QRect(0,0,width,10000),Qt::TextWrapAnywhere,cell);
                    tallest=qMax(tallest,rect.height());
                } else {
                    auto doc=layoutCell(rendered,runs,card.table.alignment[col],row==0,width);
                    tallest=qMax(tallest,qCeil(doc->size().height()));
                    card.richCells.insert({row,col},std::move(doc));
                }
            }
            int height = qMax(style.size+20,tallest+16);
            height = qMax(height,rowSizes.value(b.first).value(card.heights.size()));
            card.heights.append(height);
            h += height;
        }
        card.display = {content, h};
    } else {
        const bool image = b.kind == Kind::Image;
        const auto type = image ? FigureType::Image : b.kind == Kind::Diagram ? FigureType::Diagram : FigureType::Math;
        card.figure = Typesetter::instance().request(type, image ? b.info : book.content(b), base, style.colors);
        pendingFigures|=card.figure.pending;
        if (card.figure.valid()) {
            auto sz = card.figure.size;
            if (!image)
                sz *= style.size / 16.;
            sz *= std::min({1., content / sz.width(), 640. / sz.height()});
            card.display = sz;
        } else {
            card.display = {content,b.kind==Kind::Diagram && !card.figure.pending ? 86. : 56.};
        }
    }
    cards.insert(b.first, std::move(card));
}

bool PaperLayout::editingRule(int line) const
{
    return activeLine==line && book.at(line).kind==Kind::Rule && caret>book.offsets[line]
           && caret<book.offsets[line]+book.lines[line].size();
}

void PaperLayout::layoutLine(int i, QTextBlock block, qreal width, const QTextOption &option)
{
    auto &row = rows[i];
    const auto &b = book.at(i);
    const bool display = visual && b.first != raw;
    const bool first = i == b.first, last = i == b.last;
    const qreal lineHeight = page::lineHeight(style);
    const bool card = display && (b.kind == Kind::Table || (b.figure() && b.closed));
    const bool source = !display;
    const bool code = codeLike(b);
    const bool underline = display && b.kind == Kind::Heading && !first;
    block.setUserState(code && !(last && b.closed) ? 1 : 0);

    qreal before = 0, after = 0, x = 0, right = 0;
    row.skip = 0;
    row.extent = 0;
    if (source) {
        if (visual) { x = 16; right = 16; before = first ? 10 : 0; after = last ? 10 : 0; }
        else right=3;
    } else if (card) {
        if (first)
            measureCard(b, width - page::gutter);
    } else if (b.kind == Kind::Heading) {
        before = i && first ? style.size * .55 : 0;
        after = style.size * .25;
        // Keep a partly typed heading or #tag visible until the separator.
        row.skip = b.prefix==book.lines[i].size() && book.lines[i].endsWith('#') ? 0 : b.prefix;
    } else if (b.list()) {
        const auto label=page::listMarker(b,style,width-page::gutter,paintDevice());
        x = label.indent;
        row.markerWidth = label.advance;
        row.skip = b.prefix;
        before = 1;
        after = 1;
    } else if (b.kind == Kind::Quote || b.kind == Kind::Callout) {
        x = 18;
        right = 16;
        const int padding = b.kind == Kind::Quote ? 4 : 11;
        before = first ? padding : 0;
        after = last ? padding : 0;
        row.skip = quotePrefix(book.lines[i]);
        if (b.kind == Kind::Callout && first)
            row.skip = int(book.lines[i].size());
    } else if (code) {
        x = 16;
        right = 15;
        if (style.lineNumbers && !first && !(last && b.closed))
            x += qMax(22, columns(b.count()) * 10 + 13);
        if (first || (last && b.closed)) row.skip = int(book.lines[i].size());
        before = first ? 6 : 0;
        after = first ? 5 : 0;
    }

    if (visual) x += page::gutter;
    row.x = x;
    auto *layout = block.layout();
    const bool composing = !layout->preeditAreaText().isEmpty();
    if (!composing)
        layout->setFormats(styles(i, b, display));
    layout->setCacheEnabled(true);
    const bool wrap=option.wrapMode()!=QTextOption::NoWrap;
    layout->setTextOption(option);
    const bool hiddenLine = !composing && (card || underline || (display &&
        ((b.kind == Kind::Rule && !editingRule(i)) || (code && (first || (last && b.closed)))
         || (b.kind == Kind::Callout && first))));
    qreal h = before;
    const qreal available = qMax(16., width - x - right);
    const qreal initial=display && first && page::indented(style,b,book.lines[i])
        ? page::firstLineIndent(style,available) : 0;
    qreal continuation=0;
    const bool blank = display && b.kind == Kind::Blank && !composing;
    layout->beginLayout();
    for (;;) {
        const auto line = layout->createLine();
        if (!line.isValid())
            break;
        auto run = line;
        const qreal indent=run.textStart()>0 ? continuation : initial;
        run.setLineWidth(hiddenLine ? 1000000 : available-indent);
        if (wrap && !visual && !composing && !code && (language.isEmpty() || language=="plaintext"))
            wrapQuantity(run,book.lines[i],available-indent);
        if (!wrap) {
            row.extent=qMax(row.extent,qreal(qCeil(run.horizontalAdvance()+right+2)));
        } else if (!visual && !run.textStart() && run.textLength()<book.lines[i].size()) {
            // Keep the text after Markdown list markers and source indentation
            // aligned without inserting any new whitespace into the document.
            const auto &text=book.lines[i];
            int prefix=0;
            while (prefix<run.textLength() && text[prefix].isSpace()) ++prefix;
            if (b.list() && first) prefix=qMax(prefix,b.prefix);
            if (b.kind==Kind::Quote || b.kind==Kind::Callout) prefix=qMax(prefix,quotePrefix(text));
            const qreal advance=prefix>0 ? run.cursorToX(qMin(prefix,run.textLength())) : 0;
            continuation=qBound(0.,advance>0 ? advance : option.tabStopDistance()/2.,available*.32);
        }
        const qreal natural = run.height();
        qreal step = qMax(natural + 2, (code || source) ? lineHeight * .94 : lineHeight);
        if (display && b.kind == Kind::Heading)
            step = qMax(step, natural * 1.10);
        // An empty source line between paragraphs is a gap. The last empty
        // line is a writing position and must not jump when typing starts.
        if (blank && book.lines[i].isEmpty() && i+1 < book.lines.size())
            step = page::paragraphGap(style);
        if (pictures.contains(i)) {
            for (const auto &picture : std::as_const(pictures)[i])
                if (picture.start >= run.textStart() && picture.start < run.textStart() + run.textLength())
                    step = qMax(step, picture.size.height() + 4);
        }
        run.setPosition(QPointF(x+indent, h + (step - natural) / 2));
        h += step;
    }
    layout->endLayout();
    row.height = h + after;
    if (hiddenLine) {
        if (card)
            row.height = first ? cards[b.first].display.height() + 26 : 0;
        else if (underline)
            row.height = 0;
        else if (code)
            row.height = first ? 38 : 12;
        else if (b.kind == Kind::Rule)
            row.height = lineHeight;
        else
            row.height = 38;
    }
}

FormatList PaperLayout::styles(int i, const Block &b, bool display)
{
    rows[i].continuation=CodeState::None;
    FormatList formats;
    const auto &t = style.colors;
    const auto &line = book.lines[i];
    if (!language.isEmpty()) {
        if (language == "plaintext") return formats;
        auto &state = rows[i].continuation;
        if (i) state = rows[i-1].continuation;
        return codeFormats(line,language,style,&state);
    }
    const int n = int(line.size());
    const bool first = i == b.first;
    const bool edge = first || (b.closed && b.last == i);
    auto whole = [&](QTextCharFormat f) { if (n) formats.append({0, n, f}); };
    if (display && (b.kind == Kind::Table || (b.figure() && b.closed) ||
                      (b.kind == Kind::Rule && !editingRule(i)) || (b.kind == Kind::Heading && !first)
                      || (b.kind == Kind::Callout && first) || (codeLike(b) && edge))) {
        whole(hidden());
        return formats;
    }
    if (codeLike(b)) {
        auto f = ink(edge ? t.accent : t.ink);
        f.setFont(style.mono());
        whole(f);
        if (!edge) {
            auto &state=rows[i].continuation;
            state=rows[i-1].continuation;
            formats += codeFormats(line,b.info,style,&state);
        }
        return formats;
    }
    if (!display) {
        auto f = ink(t.ink);
        f.setFont(style.mono(style.size));
        whole(f);
    }
    if (display && b.kind==Kind::Heading && b.prefix && !rows[i].skip) {
        whole(ink(t.subtle));
        return formats;
    }
    if (b.kind == Kind::Heading) {
        whole(ink(t.title, display ? QFont::DemiBold : QFont::Bold,
                  display ? style.headingSize(b.depth) : style.size));
    } else if (b.kind == Kind::Quote || b.kind == Kind::Callout) {
        whole(ink(b.kind == Kind::Quote ? t.subtle : t.ink));
    } else if (b.kind == Kind::Task && b.info != "[ ]") {
        auto done = ink(t.subtle);
        if (display) done.setFontStrikeOut(true);
        whole(done);
    } else if (b.kind == Kind::Footnote) {
        whole(ink(t.subtle, QFont::Normal, style.size - 2));
    }
    if (b.prefix && b.kind != Kind::Footnote) {
        const int length = b.kind == Kind::Quote || b.kind == Kind::Callout ? quotePrefix(line) : b.prefix;
        formats.append({0, length, display ? hidden() : ink(t.accent, QFont::DemiBold)});
    }
    if (display && b.kind == Kind::Heading) {
        static const QRegularExpression suffix(R"(\s+#+\s*$)");
        if (auto match = suffix.match(line); match.hasMatch())
            formats.append({int(match.capturedStart()), int(match.capturedLength()), hidden()});
    }
    if (b.kind != Kind::Table)
        appendMarkup(i, formats, display);
    return formats;
}

void PaperLayout::appendMarkup(int i, FormatList &ranges, bool display)
{
    const auto &text = book.lines[i];
    const int pos = caret - book.offsets[i];
    for (const auto &span : inlineSpans(text)) {
        const bool inlineActive = activeLine == i && pos > span.start && pos < span.end;
        const bool hide = display && !inlineActive;
        if (hide && (span.mark == Mark::Math || span.mark == Mark::Image)) {
            const bool tex = span.mark == Mark::Math;
            const auto source = tex ? text.mid(span.innerStart, span.innerEnd - span.innerStart) : span.target;
            const auto graphic = Typesetter::instance().request(
                tex ? FigureType::InlineMath : FigureType::Image, source, base, style.colors);
            pendingFigures|=graphic.pending;
            if (graphic.valid()) {
                QSizeF box = graphic.size;
                const auto room=qMax(48.,pageWidth-70);
                if (tex) box=inlineMathSize(box,style.size,room);
                else box*=std::min({style.size/16.,room/box.width(),160./box.height()});
                pictures[i].append({span.start, box, graphic});
                ranges.append({span.start, 1, hidden(box.width() + 4)});
                ranges.append({span.start + 1, span.end - span.start - 1, hidden()});
                continue;
            }
        }
        const auto syntax = hide ? hidden() : ink(style.colors.subtle);
        if (span.innerStart > span.start)
            ranges.append({span.start, span.innerStart - span.start, syntax});
        ranges.append({span.innerStart, span.innerEnd - span.innerStart, emphasis(span.mark, style)});
        // A link occupies one span, so its label has no separate Escape
        // spans. Hide only the escapes consumed by unescapeLinkLabel().
        if (hide && (span.mark==Mark::Link || span.mark==Mark::Image)) {
            for (int j=span.innerStart;j+1<span.innerEnd;++j) {
                if (text[j]!='\\') continue;
                const auto next=text[j+1];
                if (next=='\\' || next=='[' || next==']') {
                    ranges.append({j,1,syntax});
                    ++j;
                }
            }
        }
        if (span.end > span.innerEnd)
            ranges.append({span.innerEnd, span.end - span.innerEnd, syntax});
    }
}

int PaperLayout::lineAt(qreal y) const
{
    if (rows.isEmpty()) return 0;
    const auto it = std::upper_bound(rows.cbegin(), rows.cend(), y,
                                    [](qreal pt, const Row &r) { return pt < r.y; });
    int i = qMax(0, int(it - rows.cbegin()) - 1);
    while (i && !rows[i].height)
        --i;
    return i;
}

QRectF PaperLayout::rectFor(int line) const
{
    if (line < 0 || line >= rows.size()) return {};
    return {0, rows[line].y, size.width(), rows[line].height};
}

QRectF PaperLayout::blockBoundingRect(const QTextBlock &block) const
{
    return rectFor(block.blockNumber());
}

QRectF PaperLayout::cardRect(const Block &block) const
{
    const auto card = cards.constFind(block.first);
    if (card == cards.cend())
        return {};
    return {13 + (size.width() - card->display.width()) / 2., rows[block.first].y + 13, card->display.width(), card->display.height()};
}

QRectF PaperLayout::cellRect(const Block &b, int row, int col) const
{
    const auto it = cards.constFind(b.first);
    if (it == cards.cend() || row < 0 || row >= it->heights.size() || it->table.alignment.isEmpty())
        return {};
    const auto grid = cardRect(b);
    if (col<0 || col>=it->columns.size()-1) return {};
    const qreal width = it->columns[col+1]-it->columns[col];
    qreal y = grid.top();
    for (int r = 0; r < row; ++r)
        y += it->heights[r];
    return {grid.x() + it->columns[col], y, width, qreal(it->heights[row])};
}

QPoint PaperLayout::cellAt(const Block &b, QPointF pos) const
{
    const auto it = cards.constFind(b.first);
    if (it == cards.cend())
        return {};
    const auto grid = cardRect(b);
    int row = 0;
    qreal y = pos.y() - grid.top();
    while (row + 1 < it->heights.size() && y > it->heights[row])
        y -= it->heights[row++];
    const auto itCol=std::upper_bound(it->columns.cbegin(),it->columns.cend(),pos.x()-grid.x());
    return {qBound(0,int(itCol-it->columns.cbegin())-1,qMax(0,int(it->columns.size())-2)),row};
}

void PaperLayout::resizeColumn(const Block &block,int column,qreal dx)
{
    const auto card=cards.value(block.first);
    const int count=card.table.alignment.size();
    if (column<0 || column+1>=count || card.display.width()<=0) return;
    auto &weights=columnWeights[block.first];
    if (weights.size()!=count) {
        weights.clear();
        for (int i=0;i<count;++i)
            weights.append((card.columns[i+1]-card.columns[i])/card.display.width());
    }
    const auto min = qMin(62./card.display.width(),.7/count);
    const auto total=weights[column]+weights[column+1];
    weights[column]=qBound(min,weights[column]+dx/card.display.width(),total-min);
    weights[column+1]=total-weights[column];
    refresh();
}

void PaperLayout::resizeRow(const Block &block,int row,int dy)
{
    const int height=cards.value(block.first).heights.value(row);
    if (!height) return;
    rowSizes[block.first][row]=qBound(style.size+20,height+dy,520);
    refresh();
}

void PaperLayout::resetTableSize(const Block &block)
{
    columnWeights.remove(block.first);
    rowSizes.remove(block.first);
    refresh();
}

QRectF PaperLayout::checkRect(int i) const
{
    const auto &row = rows.at(i);
    const auto line = document()->findBlockByNumber(i).layout()->lineAt(0);
    return page::taskBounds(row.x,row.y+line.y()+line.height()/2.,style.size);
}

QRectF PaperLayout::copyRect(const Block &block) const
{
    return {size.width() - 68, rows[block.first].y + 4, 60, 29};
}

Figure PaperLayout::figure(int line) const
{
    return cards.value(line).figure;
}

int PaperLayout::visibleStart(int line) const
{
    return line >= 0 && line < rows.size() ? rows[line].skip : 0;
}

int PaperLayout::wrappedLineAt(const QTextLayout &layout,qreal localY)
{
    // A single logical line can occupy thousands of screen rows, each
    // with its own height. Split each interline gap at the midpoint.
    int first=0, last=layout.lineCount()-1;
    if (last<0) return -1;
    while (first<last) {
        const int mid=first+(last-first)/2;
        const auto line=layout.lineAt(mid);
        const qreal boundary=(line.y()+line.height()+layout.lineAt(mid+1).y())/2.;
        if (localY<boundary) last=mid;
        else first=mid+1;
    }
    return first;
}

int PaperLayout::hitTest(const QPointF &point, Qt::HitTestAccuracy accuracy) const
{
    if (rows.isEmpty())
        return 0;
    if (point.y() < rows.first().y)
        return accuracy == Qt::ExactHit ? -1 : 0;
    if (point.y() >= rows.last().y + rows.last().height)
        return accuracy == Qt::ExactHit ? -1 : document()->characterCount() - 1;
    const int i = lineAt(point.y());
    const auto block = document()->findBlockByNumber(i);
    if (!block.isValid())
        return -1;
    const auto *layout = block.layout();
    const auto &row = rows[i];
    const int n=wrappedLineAt(*layout,point.y()-row.y);
    if (n<0) return block.position();
    const auto line=layout->lineAt(n);
    if (accuracy == Qt::ExactHit && !line.naturalTextRect().contains(point - QPointF(0, row.y)))
        return -1;
    const int pos=line.xToCursor(point.x(), accuracy==Qt::ExactHit
        ? QTextLine::CursorOnCharacter : QTextLine::CursorBetweenCharacters);
    return block.position()+qBound(row.skip,pos,block.length()-1);
}

QRectF PaperLayout::repairRect(const Block &b) const
{
    const auto card=cards.constFind(b.first);
    if (b.kind!=Kind::Diagram || card==cards.cend() || card->figure.error.isEmpty()) return {};
    const auto r=cardRect(b);
    const auto width=qMin(240.,r.width()-10);
    return QRectF(r.center().x()-width/2,r.bottom()-39,width,30);
}

void PaperLayout::drawCard(QPainter *p, const Block &b) const
{
    const auto it = cards.constFind(b.first);
    if (it == cards.cend())
        return;
    const auto &card = *it;
    const auto bounds = cardRect(b);
    const auto &t = style.colors;
    if (card.figure.valid()) {
        p->save();
        if (b.kind==Kind::Image && bounds.width()>=220 && bounds.height()>=100) {
            // Only soften standalone pictures on the writing surface. Code,
            // formulae, diagrams, original files and exports stay untouched.
            p->setRenderHint(QPainter::Antialiasing);
            QPainterPath frame;
            frame.addRoundedRect(bounds,7,7);
            p->setClipPath(frame,Qt::IntersectClip);
        }
        p->setRenderHint(QPainter::SmoothPixmapTransform);
        p->drawImage(bounds, card.figure.pixels);
        p->restore();
        return;
    }
    if (b.kind != Kind::Table) {
        p->setPen(Qt::NoPen);
        p->setBrush(t.card);
        p->drawRoundedRect(bounds, 8, 8);
        p->setFont(style.body(style.size - 2));
        p->setPen(t.subtle);
        const auto message = card.figure.pending ? tr("正在排版…") : card.figure.error;
        const auto repair=repairRect(b);
        p->drawText(bounds.adjusted(0,0,0,repair.isEmpty()?0:-36), Qt::AlignCenter,
                    p->fontMetrics().elidedText(message, Qt::ElideRight, int(bounds.width()) - 24));
        if (!repair.isEmpty()) {
            p->setPen(Qt::NoPen);
            p->setBrush(t.tint);
            p->drawRoundedRect(repair,6,6);
            p->setPen(t.accent);
            p->setFont(style.body(qMin(15,style.size)));
            p->drawText(repair,Qt::AlignCenter,tr("用助手修复图表…"));
        }
        return;
    }
    const auto &grid = card.table;
    qreal y = bounds.top();
    p->setClipRect(bounds, Qt::IntersectClip);
    for (int row = 0; row < grid.rows.size(); ++row) {
        const auto &cells = grid.rows[row];
        const auto h = card.heights[row];
        if (y + h < p->clipBoundingRect().top()) { y += h; continue; }
        if (y > p->clipBoundingRect().bottom()) break;
        for (int col = 0; col < cells.size(); ++col) {
            const auto w = card.columns[col+1]-card.columns[col];
            auto rect = QRectF(bounds.x() + card.columns[col], y, w, h);
            p->setPen(QPen(t.border, 1));
            p->setBrush(row == 0 ? t.card : t.paper);
            p->drawRect(rect);
            p->save();
            p->setClipRect(rect.adjusted(1,1,-1,-1),Qt::IntersectClip);
            const auto detail=card.richCells.constFind({row,col});
            if (detail!=card.richCells.cend()) {
                const auto &doc=*detail;
                p->setRenderHint(QPainter::SmoothPixmapTransform);
                p->translate(rect.x()+9,rect.y()+qFloor((h-doc->size().height())/2));
                doc->drawContents(p);
            } else {
                QFont font=style.body(style.size-1);
                if (!row) font.setWeight(QFont::DemiBold);
                p->setFont(font);
                p->setPen(t.ink);
                p->drawText(rect.adjusted(9,5,-9,-5),
                            int(grid.alignment[col] | Qt::AlignVCenter) | int(Qt::TextWrapAnywhere),cells[col]);
            }
            p->restore();
        }
        y += h;
    }
}

void PaperLayout::drawDecoration(QPainter *p, const Block &b, int i) const
{
    if (!visual) return;
    const bool first = i == b.first, last = i == b.last;
    const auto &t = style.colors;
    const auto rect = rectFor(i);
    const auto &row = rows[i];
    const auto *layout = document()->findBlockByNumber(i).layout();
    if (!layout->lineCount())
        return;
    const auto line = layout->lineAt(0);
    const qreal cy = row.y + line.y() + line.height() / 2.;
    const QRectF tag(0, cy - 11, row.x - 12, 22);
    const QRectF group(page::gutter, rows[b.first].y, size.width()-page::gutter,
                       rows[b.last].y+rows[b.last].height-rows[b.first].y);
    p->setPen(Qt::NoPen);
    if (b.first == raw) {
        if (first) {
            p->setBrush(t.card);
            p->drawRoundedRect(group, 7, 7);
        }
    } else if (cards.contains(b.first)) {
        if (first)
            drawCard(p, b);
    } else if (b.kind == Kind::Rule && !editingRule(b.first)) {
        page::drawRule(*p,rect.adjusted(page::gutter,0,0,0),t.border);
    } else if (b.kind == Kind::Quote || b.kind == Kind::Callout) {
        if (!first)
            return;
        const bool callout = b.kind == Kind::Callout;
        const auto tone = callout ? calloutColor(b.info, t) : t.mix(t.paper,t.accent,.54);
        if (callout) {
            p->setBrush(t.mix(t.paper, tone, t.dark ? .105 : .058));
            p->drawRoundedRect(group, 4, 4);
        }
        p->setBrush(tone);
        p->drawRoundedRect(QRectF(group.left(), group.y(), 3, group.height()), 1.5, 1.5);
        if (callout) {
            p->translate(page::gutter, 0);
            auto font = style.body(style.size - 2);
            font.setWeight(QFont::DemiBold);
            p->setFont(font);
            p->setPen(QPen(tone, 1.6));
            p->setBrush(Qt::NoBrush);
            p->drawEllipse(QPointF(26, rect.y() + 21), 7, 7);
            p->drawText(QRectF(18, rect.y() + 11, 16, 18), Qt::AlignCenter, b.info == "NOTE" ? "i" : "!");
            p->drawText(QRectF(42, rect.y() + 8, rect.width() - 55, 25),
                        Qt::AlignVCenter | Qt::AlignLeft, calloutLabel(b.info));
        }
    } else if (codeLike(b)) {
        if (first) {
            p->setBrush(t.card);
            p->drawRoundedRect(group, 4, 4);
            p->setPen(t.subtle);
            p->setFont(style.mono(13));
            p->drawText(rect.adjusted(42, 0, -80, 0), Qt::AlignLeft | Qt::AlignVCenter,
                        b.info.isEmpty() ? "text" : b.info.left(40));
            p->setFont(style.body(12));
            p->drawText(copyRect(b), Qt::AlignCenter, tr("复制"));
            p->fillRect(QRectF(40, rect.bottom() - 4, rect.width() - 54, 1), t.border);
        } else if (style.lineNumbers && !(last && b.closed)) {
            p->setFont(style.mono(style.size - 4));
            p->setPen(t.subtle);
            p->drawText(tag, Qt::AlignRight | Qt::AlignVCenter, QString::number(i - b.first));
        }
    } else if (b.kind == Kind::Bullet || b.kind == Kind::Number) {
        p->setFont(page::markerFont(style));
        p->setPen(t.accent);
        p->drawText(QPointF(row.x-row.markerWidth,row.y+line.y()+line.ascent()),page::markerText(b));
    } else if (b.kind == Kind::Task) {
        page::drawTask(*p,checkRect(i),b.info!="[ ]",t);
    }
}

void PaperLayout::draw(QPainter *p, const PaintContext &context)
{
    if (rows.isEmpty())
        return;
    const auto &t = style.colors;
    const QRectF clip = context.clip.isValid() ? context.clip : QRectF(QPointF(), size);
    const int top = lineAt(clip.top());
    const int bottom = lineAt(clip.bottom());
    auto block = document()->findBlockByNumber(top);
    // Search results can cover thousands of lines. Discard offscreen
    // matches once per paint, keeping the order of overlapping highlights.
    struct Highlight { int start, end; const QTextCharFormat *format; };
    QVarLengthArray<Highlight,16> visible;
    if (!context.selections.isEmpty()) {
        const auto &last=book.at(bottom);
        const int start=block.position();
        const int end=cards.contains(last.first) ? book.end(last)+1
            : book.offsets[bottom]+int(book.lines[bottom].size())+1;
        for (const auto &sel : context.selections) {
            const int a=sel.cursor.selectionStart(), z=sel.cursor.selectionEnd();
            if (z>start && a<end && a<z) visible.append({a,z,&sel.format});
        }
    }
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setClipRect(clip, Qt::IntersectClip);
    if (book.at(top).first < top) {
        p->save();
        drawDecoration(p, book.at(top), book.at(top).first);
        p->restore();
    }
    for (int i = top; i <= bottom && block.isValid(); ++i, block = block.next()) {
        if (rows[i].height <= 0)
            continue;
        const auto &b = book.at(i);
        p->save();
        if (focus && activeLine >= 0 && activeLine < rows.size() && book.owner[i] != book.owner[activeLine])
            p->setOpacity(.36);
        p->save();
        drawDecoration(p, b, i);
        p->restore();

        auto *layout = block.layout();
        const int at = block.position();
        // A rendered table or diagram occupies its first row. Selections
        // in the remaining zero-height source rows belong to the same card.
        const bool card=cards.contains(b.first);
        const int length=card ? book.end(b)+1-at : block.length();
        FormatList selections;
        for (const auto &sel : visible) {
            const int a=sel.start-at, end=sel.end-at;
            if (end<=0 || a>=length)
                continue;
            if (card) {
                auto fade=t.accent;
                fade.setAlpha(40);
                p->fillRect(cardRect(b),fade);
                break;
            }
            const int first = qMax(0, a);
            selections.append({first,qMin(length,end)-first,*sel.format});
        }
        if (card) {
            p->restore();
            continue;
        }
        p->setPen(t.ink);
        layout->draw(p, {}, selections, clip);
        if (const auto found = pictures.constFind(i); found != pictures.cend()) {
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            for (const auto &picture : *found) {
                const auto line = layout->lineForTextPosition(picture.start);
                if (!line.isValid()) continue;
                auto x = line.cursorToX(picture.start) + 2;
                auto y = rows[i].y + line.y() + (line.height() - picture.size.height()) / 2;
                p->drawImage(QRectF(QPointF(x, y), picture.size), picture.picture.pixels);
            }
        }
        int caretIndex = context.cursorPosition;
        if (caretIndex < -1 && !layout->preeditAreaText().isEmpty())
            caretIndex = at + layout->preeditAreaPosition() - (caretIndex + 2);
        if (caretIndex >= at && caretIndex < at + block.length() + layout->preeditAreaText().size()) {
            const auto &row = rows[i];
            const bool heading = visual && b.first!=raw && b.kind==Kind::Heading && row.skip;
            const int em = heading ? style.headingSize(b.depth) : style.size;
            drawCaret(p,layout,qMax(caretIndex-at,row.skip),em,row.height,t.accent);
        }
        p->restore();
    }
    p->restore();
}

} // namespace inkk
