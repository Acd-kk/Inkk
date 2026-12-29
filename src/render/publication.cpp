#include "publication.h"
#include <QBuffer>
#include <QRegularExpression>
#include <QUrl>

namespace inkk {

QByteArray pngBytes(const QImage &image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer,"PNG");
    return bytes;
}

QString safeUrl(QString raw)
{
    raw = raw.trimmed();
    const QUrl url(raw);
    if (raw.isEmpty() || !url.isValid() || raw.contains('\\') || raw.contains(QChar::Null)) return {};
    if (url.isRelative()) {
        if (!url.authority().isEmpty() || raw.startsWith('/')) return {};
    } else if (url.scheme() != "http" && url.scheme() != "https" && url.scheme() != "mailto") return {};
    return url.toString(QUrl::FullyEncoded);
}

namespace {
class Composer
{
public:
    Publication book;
    QString directory;
    Resolve method;
    QHash<QString,int> indices;
    qint64 cost = 0;
    bool localLinks = false;

    int asset(FigureType type, const QString &source)
    {
        const auto key = QString::number(int(type)) + "/" + source;
        if (auto it = indices.constFind(key); it != indices.cend()) return it.value();
        const bool sync = method == Resolve::Immediate || (method == Resolve::LocalImages && type == FigureType::Image);
        Figure fig;
        if (cost > 160*1024*1024 || book.assets.size() >= 512) {
            fig.error = QObject::tr("图片及图表总量超出限制");
        } else if (sync) {
            fig = renderFigure(type,source,directory,book.style.colors);
        } else {
            fig = Typesetter::instance().request(type,source,directory,book.style.colors);
        }
        cost += fig.pixels.sizeInBytes()+fig.svg.size();
        if (fig.pending) book.pending = true;
        if (!fig.error.isEmpty() && book.warnings.size() < 20)
            book.warnings.append(source.simplified().left(50)+" · "+fig.error);
        const int id = book.assets.size();
        book.assets.append({type,source,fig});
        indices.insert(key,id);
        return id;
    }

    QList<Run> runs(const QString &text)
    {
        const auto spans = inlineSpans(text);
        if (spans.isEmpty()) return {Run{text}};
        QList<Run> result;
        QList<Span> opened;
        int next = 0;
        auto add = [&](int until) {
            if (until <= next) return;
            Run r{text.mid(next,until-next)};
            for (const auto &m : std::as_const(opened)) {
                r.marks |= 1u << uint(m.mark);
                if (m.mark == Mark::Link || m.mark == Mark::Wiki) {
                    r.link = safeUrl(m.target);
                    if (m.mark==Mark::Link) r.text=unescapeLinkLabel(r.text);
                    if (r.link.startsWith('#')) localLinks=true;
                }
            }
            result.append(r);
            next = until;
        };
        auto close = [&](int before) {
            while (!opened.isEmpty() && opened.last().innerEnd <= before) {
                const auto m = opened.last();
                add(m.innerEnd);
                opened.removeLast();
                next = qMax(next,m.end);
            }
        };
        for (const auto &span : spans) {
            close(span.start);
            if (span.start < next && (opened.isEmpty() || opened.last().start != span.start)) continue;
            add(span.start);
            if (span.mark == Mark::Math || span.mark == Mark::Image) {
                auto visible = text.mid(span.innerStart,span.innerEnd-span.innerStart);
                const bool math = span.mark == Mark::Math;
                if (!math) visible=unescapeLinkLabel(visible);
                const int id = asset(math ? FigureType::InlineMath : FigureType::Image,math ? visible : span.target);
                if (visible.isEmpty()) visible = QObject::tr("[图片]");
                result.append({visible,{},1u << uint(span.mark),id});
                next = span.end;
            } else {
                opened.append(span);
                next = qMax(next,span.innerStart);
            }
        }
        close(int(text.size()));
        add(int(text.size()));
        return result;
    }

    void fillTable(Section &s,const TableData &table)
    {
        static const QRegularExpression lineBreak(R"(<br\s*/?>)",QRegularExpression::CaseInsensitiveOption);
        s.alignments=table.alignment;
        for (const auto &row:table.rows) {
            QList<QList<Run>> cells;
            cells.reserve(row.size());
            for (const auto &cell:row) {
                auto content=runs(cell);
                // Only convert visible prose. A literal <br> in a code sample,
                // formula or URL is part of the value, not a cell line break.
                if (cell.contains('<'))
                    for (auto &run:content)
                        if (!run.has(Mark::Code) && run.figure<0) run.text.replace(lineBreak,"\n");
                cells.append(std::move(content));
            }
            s.cells.append(std::move(cells));
        }
    }
};
} // namespace

Publication composeTable(const TableData &table,const QString &directory,const WritingStyle &style,Resolve mode)
{
    Composer c;
    c.book.style=style;
    c.directory=directory;
    c.method=mode;
    Section s;
    s.block.kind=Kind::Table;
    c.fillTable(s,table);
    c.book.sections.append(std::move(s));
    return std::move(c.book);
}

Publication composeText(const QString &source,const QString &language,const WritingStyle &style)
{
    Publication result;
    result.style = style;
    result.literal = true;
    Section text;
    text.block = {Kind::Code,0,int(source.count('\n'))};
    text.block.info = language;
    text.text = source;
    result.sections.append(std::move(text));
    return result;
}

Publication compose(const QString &source,const QString &directory,const WritingStyle &style,
                    Resolve mode,const QString &title)
{
    Composer c;
    c.book.style = style;
    c.book.title = title;
    c.directory = directory;
    c.method = mode;
    auto &parts = c.book.sections;
    const auto m = Manuscript::parse(source);
    QHash<QString,int> ids;
    QHash<QString,QString> titles;
    bool hasFootnotes = false;
    bool spaced = false;
    for (const auto &block : m.blocks) {
        if (block.kind == Kind::Blank) {
            spaced = true;
            continue;
        }
        Section s;
        s.block = block;
        s.spaced = spaced;
        s.text = m.content(block);
        if (block.kind == Kind::Number) s.block.info=QString::number(block.ordinal)+".";
        if (block.kind == Kind::Heading) {
            const auto text = withoutMarkup(s.text);
            if (!text.isEmpty()) {
                s.id=headingId(text,ids);
                const auto name=text.toCaseFolded();
                if (!titles.contains(name)) titles.insert(name,s.id);
                if (c.book.title.isEmpty()) c.book.title = text;
            }
        }
        if (block.kind == Kind::Footnote) hasFootnotes=true;
        if (block.kind == Kind::Table) {
            c.fillTable(s,m.table(block));
        } else if (block.figure() && block.closed) {
            const auto type = block.kind == Kind::Image ? FigureType::Image :
                block.kind == Kind::Diagram ? FigureType::Diagram : FigureType::Math;
            const int id = c.asset(type,block.kind == Kind::Image ? block.info : s.text);
            s.runs.append({s.text.isEmpty() ? QObject::tr("[图片]") : s.text,{},0,id});
        } else if (block.kind == Kind::Code || block.kind == Kind::Metadata || block.figure()) {
            s.runs.append(Run{s.text});
        } else if (block.kind != Kind::Rule) {
            s.runs = c.runs(s.text);
        }
        parts.append(std::move(s));
        spaced = false;
    }
    // A link can precede its heading. Resolve the human-readable fragment to
    // the actual bookmark once all heading IDs, including duplicates, exist.
    if (c.localLinks || hasFootnotes) {
        // Footnotes share the HTML/Word bookmark namespace with headings.
        // Give headings their normal IDs first, even when the note precedes them.
        QHash<QString,QString> notes;
        if (hasFootnotes) {
            for (auto &part : parts) {
                if (part.block.kind!=Kind::Footnote) continue;
                part.id=headingId("fn-"+part.block.info,ids);
                const auto label=part.block.info.toCaseFolded();
                if (!notes.contains(label)) notes.insert(label,part.id);
            }
        }
        auto resolve=[&](QList<Run> &runs) {
            for (auto &run : runs) {
                if (run.has(Mark::Footnote)) {
                    // A guessed slug could refer to an unrelated heading or note.
                    const auto note=notes.value(run.text.toCaseFolded());
                    if (!note.isEmpty()) run.link=safeUrl("#"+note);
                    continue;
                }
                if (!run.link.startsWith('#')) continue;
                const auto name=QUrl(run.link).fragment(QUrl::FullyDecoded).trimmed();
                if (name.isEmpty()) continue;
                auto id=titles.value(name.toCaseFolded());
                if (id.isEmpty()) id=slug(name);
                if (ids.contains(id)) run.link=safeUrl("#"+id);
            }
        };
        for (auto &part : parts) {
            resolve(part.runs);
            for (auto &row : part.cells)
                for (auto &cell : row) resolve(cell);
        }
    }
    if (c.book.title.isEmpty()) c.book.title = QObject::tr("未命名");
    return std::move(c.book);
}
} // namespace inkk
