#include "markup.h"

#include <QCoreApplication>
#include <algorithm>
#include <QRegularExpression>

namespace inkk {
namespace {

bool escaped(QStringView s, int i)
{
    int count = 0;
    while (i > 0 && s[--i] == '\\')
        ++count;
    return count % 2;
}

bool rule(QStringView text)
{
    if (text.size() < 3 || !QStringView(u"-*_").contains(text.front()))
        return false;
    int count = 0;
    for (const auto c : text) {
        if (c == text.front()) ++count;
        else if (!c.isSpace()) return false;
    }
    return count >= 3;
}

bool tableStart(const QString &line, const QString &next)
{
    if (!line.contains('|') || !next.contains('|') || !next.contains('-'))
        return false;
    const auto separators = splitRow(next);
    if (separators.isEmpty() || separators.size()>TableData::maxColumns || separators.size()!=splitRow(line).size())
        return false;
    static const QRegularExpression delimiter("^:?-+:?$");
    for (const auto &piece : separators)
        if (!delimiter.match(piece).hasMatch())
            return false;
    return true;
}

bool tableRow(QStringView text)
{
    const auto row=text.trimmed();
    if (!row.contains('|')) return false;
    // Do not absorb a following paragraph whose only pipes are inside
    // inline code, a wiki alias, a formula or an escaped sequence.
    if (row.startsWith('|') && row.count('|')<=TableData::maxColumns) return true;
    const auto cells=tableCellRanges(row);
    return cells.size()<=TableData::maxColumns &&
           (cells.size()>1 || cells.first().begin>0 || cells.last().end<row.size());
}

Block parseBlock(const QStringList &lines, int pos)
{
    static const QRegularExpression fence(R"(^ {0,3}(\x60{3,}|~{3,})(.*)$)");
    static const QRegularExpression heading(R"(^ {0,3}(#{1,6})(?:[ \t]+|$))");
    static const QRegularExpression list(R"(^([ \t]*)([-+*]|\d{1,9}[.)])[ \t]+(?:(\[[ xX]\])(?:[ \t]+|$))?)");
    static const QRegularExpression callout(R"(^ {0,3}>\s*\[!(NOTE|TIP|IMPORTANT|CAUTION|WARNING)\]\s*$)",
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression note(R"(^ {0,3}\[\^([^\]\s]+)\]:\s*)");
    static const QRegularExpression setext(R"(^ {0,3}(=+|-+)\s*$)");
    const int n = int(lines.size());
    const auto &line = lines[pos];
    const auto text = line.trimmed();
    Block b{Kind::Text, pos, pos};
    if (text.isEmpty()) {
        b.kind = Kind::Blank;
        return b;
    }
    if (pos == 0 && (text == "---" || text == "+++")) {
        for (int j = 1; j < qMin(256, n); ++j) {
            const auto end = lines[j].trimmed();
            if (end == text || (end == "..." && text == "---")) {
                if (j > 1)
                    return {Kind::Metadata, pos, j, 0, 0, text == "---" ? "YAML" : "TOML"};
                break;
            }
        }
    }
    if (const auto m = fence.match(line); m.hasMatch() &&
        !(m.capturedView(1).startsWith(QChar(96)) && m.capturedView(2).contains(QChar(96)))) {
        const auto tag = m.captured(1);
        b.info = m.captured(2).simplified().section(' ', 0, 0).toLower();
        b.kind = b.info == "mermaid" ? Kind::Diagram :
                 b.info == "math" || b.info == "latex" || b.info == "tex" ? Kind::Math : Kind::Code;
        b.closed = false;
        while (b.last < n - 1) {
            const auto &candidate = lines[++b.last];
            if (!candidate.contains(tag.front()))
                continue;
            const auto end = fence.match(candidate);
            if (end.hasMatch() && end.captured(1).startsWith(tag)
                && end.capturedView(2).trimmed().isEmpty()) {
                b.closed = true;
                break;
            }
        }
        return b;
    }
    if (text.startsWith("$$")) {
        if (text.size() > 4 && text.endsWith("$$"))
            return {Kind::Math, pos, pos, 2};
        if (text == "$$")
            for (int i = pos + 1; i < qMin(n, pos + 401); ++i)
                if (lines[i].trimmed() == "$$")
                    return {Kind::Math, pos, i};
    }
    if (const auto m = heading.match(line); m.hasMatch())
        return {Kind::Heading, pos, pos, int(m.capturedLength()), int(m.capturedLength(1))};
    if (rule(text))
        return {Kind::Rule, pos, pos};
    if (const int prefix = quotePrefix(line)) {
        const auto m = callout.match(line);
        b.kind = m.hasMatch() ? Kind::Callout : Kind::Quote;
        b.info = m.captured(1).toUpper();
        b.prefix = prefix;
        while (b.last + 1 < n && quotePrefix(lines[b.last + 1]) && !callout.match(lines[b.last + 1]).hasMatch())
            ++b.last;
        return b;
    }
    if (const auto m = list.match(line); m.hasMatch()) {
        b.kind = m.hasCaptured(3) ? Kind::Task : m.captured(2).size() > 1 ? Kind::Number : Kind::Bullet;
        b.info = b.kind == Kind::Task ? m.captured(3) : m.captured(2);
        b.depth = int(m.captured(1).replace("\t", "    ").size()) / 2;
        b.prefix = int(m.capturedLength());
        return b;
    }
    if (text.startsWith("![") && text.endsWith(')')) {
        const auto spans=inlineSpans(text);
        if (spans.size()==1 && spans.first().mark==Mark::Image && spans.first().start==0 &&
            spans.first().end==text.size())
            return {Kind::Image,pos,pos,0,0,spans.first().target};
    }
    if (const auto m = note.match(line); m.hasMatch())
        return {Kind::Footnote, pos, pos, int(m.capturedLength()), 0, m.captured(1)};
    if (pos + 1 < n) {
        const auto &next = lines[pos + 1];
        if (tableStart(line, next)) {
            b.kind = Kind::Table;
            ++b.last;
            while (b.last+1<n && b.count()<=TableData::maxRows && tableRow(lines[b.last+1]))
                ++b.last;
            return b;
        }
        const auto m = setext.match(next);
        if (m.hasMatch() && !line.startsWith("    "))
            return {Kind::Heading, pos, pos + 1, 0, m.captured(1).startsWith('=') ? 1 : 2};
    }
    return b;
}

// A block which is detached from the edit can be reused after renumbering.
// Reparse the preceding block because the next line can turn it into a table,
// a setext heading or a longer quote. Also account for look-ahead in a still
// open display equation and a possible front matter delimiter at the start.
void parseBlocks(Manuscript &result, const Manuscript *before=nullptr, int first=0, int after=0)
{
    const int n=result.lines.size();
    const int delta=before ? n-int(before->lines.size()) : 0;
    result.offsets.reserve(n);
    result.owner.reserve(n);
    result.blocks.reserve(n);
    int offset = 0;
    for (int i = 0; i < n;) {
        Block b;
        bool reuse=false;
        const int old=i>=after ? i-delta : i;
        if (result.literal) {
            b = {Kind::Text,i,i};
            reuse = true;
        } else if (before && i>0 && old>0 && old<before->lines.size() && (i<first || i>=after)) {
            const auto &prior=before->at(old);
            if (prior.first==old && (i>=after || (prior.last+1<first &&
                (first-i>400 || result.lines.at(i).trimmed()!="$$")))) {
                b=prior;
                b.first+=i-old;
                b.last+=i-old;
                reuse=true;
            }
        }
        if (!reuse) b=parseBlock(result.lines,i);
        if (b.kind==Kind::Number) {
            const auto &previous=result.blocks;
            const bool continuing=!previous.isEmpty() && previous.constLast().kind==Kind::Number &&
                                  previous.constLast().depth==b.depth;
            b.ordinal=continuing ? previous.constLast().ordinal+1 : b.info.chopped(1).toInt();
        }
        for (; i <= b.last; ++i) {
            result.owner.append(int(result.blocks.size()));
            result.offsets.append(offset);
            offset += int(result.lines[i].size()) + 1;
        }
        result.blocks.append(std::move(b));
    }
}
} // namespace

Manuscript Manuscript::parse(const QString &source, bool literal)
{
    Manuscript result;
    result.literal = literal;
    result.lines = source.split('\n');
    parseBlocks(result);
    return result;
}

Manuscript Manuscript::replaceLines(int first, int count, const QStringList &inserted) const
{
    Q_ASSERT(first>=0 && count>=0 && first+count<=lines.size());
    Manuscript result;
    result.literal = literal;
    result.lines.reserve(lines.size()+inserted.size()-count);
    for (int i=0;i<first;++i) result.lines.append(lines.at(i));
    result.lines.append(inserted);
    for (int i=first+count;i<lines.size();++i) result.lines.append(lines.at(i));
    parseBlocks(result,this,first,first+int(inserted.size()));
    return result;
}

bool Manuscript::replaceSingleLine(int index,const QString &text)
{
    if (index<0 || index>=lines.size() || text.contains('\n')) return false;
    const auto original=lines[index];
    if (original==text) return true;
    if (literal) {
        lines[index]=text;
        if (const int delta=text.size()-original.size();delta)
            for (int i=index+1;i<offsets.size();++i) offsets[i]+=delta;
        return true;
    }
    auto &b=blocks[owner[index]];
    const auto next=text.trimmed();
    const auto prev=original.trimmed();
    const auto boundary=[](const QString &s) {
        // A newly closed fence, metadata header or setext underline can
        // retroactively change the interpretation of several earlier lines.
        return s=="$$" || s=="+++" || s=="..." || s.startsWith("---") ||
               s.startsWith("~~~") || s.startsWith(QString(3,QChar(96))) ||
               s.startsWith('=') || s=="-" || s=="--";
    };
    if (boundary(prev) || boundary(next)) return false;
    if (b.kind==Kind::Code || b.kind==Kind::Metadata || b.kind==Kind::Diagram || b.kind==Kind::Math) {
        if (b.first==index || (b.closed && b.last==index)) return false;
    } else if (b.kind==Kind::Quote || b.kind==Kind::Callout) {
        const auto prefix=quotePrefix(text);
        if (!prefix || next.contains("[!") || (index==b.first && b.kind==Kind::Callout)) return false;
        if (index==b.first) b.prefix=prefix;
    } else {
        if (b.count()!=1 || b.figure() || next.startsWith('>') || next.contains('|') || prev.contains('|'))
            return false;
        lines[index]=text;
        auto candidate=parseBlock(lines,index);
        if (b.kind==Kind::Number || candidate.kind==Kind::Number) {
            // Changing a marker or its nesting can renumber subsequent rows.
            if (b.kind!=candidate.kind || b.depth!=candidate.depth || b.info!=candidate.info) {
                lines[index]=original;
                return false;
            }
            candidate.ordinal=b.ordinal;
        }
        if (candidate.count()!=1 || candidate.figure() || candidate.kind==Kind::Code ||
            candidate.kind==Kind::Table || candidate.kind==Kind::Metadata) {
            lines[index]=original;
            return false;
        }
        b=candidate;
    }
    lines[index]=text;
    if (const int delta=text.size()-original.size();delta)
        for (int i=index+1;i<offsets.size();++i) offsets[i]+=delta;
    return true;
}

QString Manuscript::raw(const Block &b) const
{
    return lines.mid(b.first, b.count()).join('\n');
}

QString Manuscript::content(const Block &b) const
{
    if (b.kind == Kind::Math && b.count() == 1 && b.closed) {
        const auto s = lines[b.first].trimmed();
        return s.mid(2, s.size() - 4).trimmed();
    }
    if (b.kind == Kind::Code || b.kind == Kind::Math || b.kind == Kind::Diagram || b.kind == Kind::Metadata)
        return lines.mid(b.first + 1, b.count() - 1 - int(b.closed)).join('\n');
    if (b.kind == Kind::Quote || b.kind == Kind::Callout) {
        QStringList parts;
        for (int i = b.first + int(b.kind == Kind::Callout); i <= b.last; ++i)
            parts << lines[i].mid(quotePrefix(lines[i]));
        return parts.join('\n');
    }
    if (b.kind == Kind::Heading) {
        static const QRegularExpression hashes("\\s+#+\\s*$");
        return lines[b.first].mid(b.prefix).remove(hashes).trimmed();
    }
    if (b.kind == Kind::Image) {
        const auto line=lines[b.first].trimmed();
        const auto spans=inlineSpans(line);
        if (spans.isEmpty()) return line;
        const auto &image=spans.first();
        return unescapeLinkLabel(line.mid(image.innerStart,image.innerEnd-image.innerStart));
    }
    return lines[b.first].mid(b.prefix);
}

QList<Heading> Manuscript::headings() const
{
    QList<Heading> result;
    QHash<QString,int> ids;
    for (const auto &b : blocks) {
        if (b.kind != Kind::Heading)
            continue;
        const auto title = withoutMarkup(content(b));
        if (!title.isEmpty())
            result.append({b.depth, offsets[b.first], title,headingId(title,ids)});
    }
    return result;
}

QList<CellRange> tableCellRanges(QStringView row)
{
    int a=0,b=int(row.size());
    while (a<b && row[a].isSpace()) ++a;
    while (b>a && row[b-1].isSpace()) --b;
    if (a<b && row[a]=='|') ++a;
    else a=0;
    // Literal pipes in a formula, code span or wiki alias are not column
    // separators. Editing, pasting and rendering must agree on these offsets.
    QList<Span> spans;
    if (row.contains('$') || row.contains(QChar(96)) || row.contains(u"[[") || row.contains(u"]("))
        spans=inlineSpans(row.toString());
    auto span=spans.cbegin();
    QList<CellRange> cells;
    for (int i=a;i<b;++i) {
        if (row[i]!='|' || escaped(row,i)) continue;
        while (span!=spans.cend() && (span->end<=i ||
               (span->mark!=Mark::Math && span->mark!=Mark::Code && span->mark!=Mark::Wiki &&
                span->mark!=Mark::Link && span->mark!=Mark::Image))) ++span;
        if (span!=spans.cend() && span->start<i) continue;
        cells.append({a,i});
        a=i+1;
    }
    if (a<b || cells.isEmpty()) cells.append({a,int(row.size())});
    return cells;
}

namespace {
QString tablePipes(const QString &text,bool encode)
{
    if (!text.contains('|')) return text;
    // TeX uses \| for a norm. Its pipes are already protected by the
    // formula span and must survive cell edits and table serialization.
    const auto spans=text.contains('$') ? inlineSpans(text) : QList<Span>{};
    auto span=spans.cbegin();
    QString out;
    int begin=0;
    for (int i=0;i<text.size();++i) {
        if (text[i]!='|') continue;
        while (span!=spans.cend() && (span->end<=i || span->mark!=Mark::Math)) ++span;
        if (span!=spans.cend() && span->start<i) continue;
        int slash=i;
        while (slash>begin && text[slash-1]=='\\') --slash;
        // A structural separator has an even number of backslashes before
        // it. Encode n literal backslashes and a pipe as 2n+1 backslashes.
        const int n=i-slash;
        out+=QStringView(text).mid(begin,slash-begin);
        out+=QString(encode ? 2*n+1 : n/2,'\\');
        out+='|';
        begin=i+1;
    }
    out+=QStringView(text).mid(begin);
    return out;
}
} // namespace

QString encodeTableCell(const QString &value)
{
    return tablePipes(value,true).replace('\n',"<br>");
}

QString decodeTableCell(const QString &value)
{
    return tablePipes(value,false);
}

QStringList splitRow(QStringView row)
{
    QStringList cells;
    for (const auto [start,end] : tableCellRanges(row))
        cells.append(decodeTableCell(row.mid(start,end-start).trimmed().toString()));
    return cells;
}

TableData Manuscript::table(const Block &b) const
{
    TableData t;
    if (b.kind != Kind::Table)
        return t;
    for (const auto &part : splitRow(lines[b.first + 1])) {
        auto align = part.endsWith(':') ? part.startsWith(':') ? Qt::AlignHCenter : Qt::AlignRight : Qt::AlignLeft;
        t.alignment.append(align);
    }
    for (int i = b.first; i <= b.last; ++i) {
        if (i == b.first + 1)
            continue;
        auto cells = splitRow(lines[i]);
        while (cells.size() > t.alignment.size())
            t.alignment.append(Qt::AlignLeft);
        t.rows.append(cells);
    }
    for (auto &row : t.rows)
        row.resize(t.alignment.size());
    return t;
}

QString TableData::markdown() const
{
    QStringList out, marker;
    for (auto align : alignment)
        marker.append(align == Qt::AlignHCenter ? ":---:" : align == Qt::AlignRight ? "---:" : "---");
    for (auto row : rows) {
        for (auto &value : row)
            value=encodeTableCell(value);
        out << "| " + row.join(" | ") + " |";
        if (out.size() == 1)
            out << "| " + marker.join(" | ") + " |";
    }
    return out.join('\n');
}

int quotePrefix(const QString &text)
{
    static const QRegularExpression quote(R"(^ {0,3}(?:>[ \t]?)+)");
    return int(quote.match(text).capturedLength());
}

QString calloutLabel(const QString &kind)
{
    if (kind == "TIP") return QObject::tr("提示");
    if (kind == "IMPORTANT") return QObject::tr("重要");
    if (kind == "WARNING") return QObject::tr("警告");
    if (kind == "CAUTION") return QObject::tr("注意");
    return QObject::tr("笔记");
}

QString slug(const QString &heading)
{
    static const QRegularExpression punctuation(R"([^\p{L}\p{N} _-])");
    return heading.simplified().toLower().remove(punctuation).replace(' ', '-');
}

QString headingId(const QString &text,QHash<QString,int> &used)
{
    auto base=slug(text);
    if (base.isEmpty()) base="section";
    auto id=base;
    int next=used.value(base,1);
    while (used.contains(id)) id=base+"-"+QString::number(next++);
    used.insert(base,next);
    if (base!=id) used.insert(id,1);
    return id;
}

int headingIndex(const QList<Heading> &headings,const QString &fragment)
{
    const auto name=fragment.trimmed();
    if (name.isEmpty()) return -1;
    for (int i=0;i<headings.size();++i)
        if (!headings[i].text.compare(name,Qt::CaseInsensitive)) return i;
    const auto id=slug(name);
    if (!id.isEmpty()) {
        for (int i=0;i<headings.size();++i)
            if (headings[i].id==id) return i;
    }
    return -1;
}

QString escapeLinkLabel(QString text)
{
    return text.replace("\\","\\\\").replace("[","\\[").replace("]","\\]");
}

QString unescapeLinkLabel(QString text)
{
    static const QRegularExpression escaped(R"(\\([\\\[\]]))");
    return text.replace(escaped,"\\1");
}

QList<Span> inlineSpans(const QString &text)
{
    QList<Span> spans;
    if (text.isEmpty() || text.size() > 32768)
        return spans;
    static const QRegularExpression tokens(
        R"rx(\\([\\_*\x60!$#\[\]<>~|^])|(?<!\x60)(\x60++)([^\n]+?)(?<!\x60)\2(?!\x60))rx"
        R"rx(|\$([^$\s](?:[^$\n]*?[^$\s])?)\$)rx"
        R"rx(|(!?)\[((?:\\[^\n]|[^\]\\\n])*+)\]\((<[^>\n]+>|(?:\\[^\n]|[^()\\\s]|\((?:\\[^\n]|[^()\\\n])*\))+))rx"
        R"rx((?:[ \t]+(?:"[^"\n]*"|'[^'\n]*'))?\))rx"
        R"rx(|\[\[([^|\]\n]+)(?:\|([^\]\n]+))?\]\]|\[\^([^\]\s]+)\]|<(https?://[^>\s]+)>|\*{1,3}|_{1,3}|~~|==|~|\^|</?(?:u|mark|sub|sup)>)rx");
    struct Open { QString marker; int start, length; };
    QList<Open> stack;
    auto matches = tokens.globalMatch(text);
    while (matches.hasNext()) {
        const auto match = matches.next();
        const int a = int(match.capturedStart()), b = int(match.capturedEnd());
        auto add = [&](Mark mark, int visible, const QString &dest = {}) {
            spans.append({mark, a, b, int(match.capturedStart(visible)), int(match.capturedEnd(visible)), dest});
        };
        if (match.hasCaptured(1)) { add(Mark::Escape, 1); continue; }
        if (match.hasCaptured(2)) {
            add(Mark::Code,3);
            const auto code=match.capturedView(3);
            if (code.startsWith(' ') && code.endsWith(' ') && !code.trimmed().isEmpty()) {
                ++spans.last().innerStart;
                --spans.last().innerEnd;
            }
            continue;
        }
        if (match.hasCaptured(4)) { add(Mark::Math, 4); continue; }
        if (match.hasCaptured(5)) {
            auto url = match.captured(7);
            if (url.startsWith('<'))
                url = url.mid(1, url.size() - 2);
            url.replace("\\(","(").replace("\\)",")");
            add(match.captured(5).isEmpty() ? Mark::Link : Mark::Image, 6, url);
            continue;
        }
        if (match.hasCaptured(8)) { add(Mark::Wiki, match.hasCaptured(9) ? 9 : 8, match.captured(8)); continue; }
        if (match.hasCaptured(10)) { add(Mark::Footnote, 10, match.captured(10)); continue; }
        if (match.hasCaptured(11)) { add(Mark::Link, 11, match.captured(11)); continue; }

        QString token = match.captured();
        const bool tag = token.startsWith('<'), closing = token.startsWith("</");
        if (closing)
            token.remove(1, 1);
        const auto prior = a ? text.at(a - 1) : QChar(' ');
        const auto next = b < text.size() ? text.at(b) : QChar(' ');
        if (token.startsWith('_') && prior.isLetterOrNumber() && next.isLetterOrNumber())
            continue;
        if (!stack.isEmpty() && stack.last().marker == token && (closing || (!tag && !prior.isSpace()))) {
            const auto open = stack.takeLast();
            if (a <= open.start + open.length)
                continue;
            const int inner = open.start + open.length;
            Mark mode = Mark::Italic;
            if (token == "~~") mode = Mark::Strike;
            else if (token == "==" || token == "<mark>") mode = Mark::Highlight;
            else if (token == "<u>") mode = Mark::Underline;
            else if (token == "^" || token == "<sup>") mode = Mark::Super;
            else if (token == "~" || token == "<sub>") mode = Mark::Sub;
            else if (token.size() >= 2) mode = Mark::Bold;
            spans.append({mode, open.start, b, inner, a, {}});
            if (mode == Mark::Bold && token.size() == 3)
                spans.append({Mark::Italic, open.start, b, inner, a, {}});
        } else if (!closing && !next.isSpace() && stack.size() < 64) {
            stack.append({token, a, b - a});
        }
    }
    std::stable_sort(spans.begin(), spans.end(), [](const Span &a, const Span &b) { return a.start < b.start; });
    return spans;
}

QString withoutMarkup(const QString &text)
{
    const auto spans = inlineSpans(text);
    if (spans.isEmpty())
        return text;
    QString result;
    int pos = 0;
    for (const auto &span : spans) {
        if (span.start < pos)
            continue;
        result.append(text.mid(pos, span.start - pos));
        auto inner = text.mid(span.innerStart, span.innerEnd - span.innerStart);
        if (span.mark != Mark::Code && span.mark != Mark::Math && span.mark != Mark::Escape)
            inner = withoutMarkup(inner);
        result.append(inner);
        pos = span.end;
    }
    return result + text.mid(pos);
}

} // namespace inkk
