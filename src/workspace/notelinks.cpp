#include "notelinks.h"
#include "documents/session.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>

namespace inkk {
namespace {
constexpr int ambiguous=-2;

void addName(QHash<QString,int> &index,const QString &name,int file)
{
    if (name.isEmpty()) return;
    auto it=index.find(name);
    if (it==index.end()) index.insert(name,file);
    else if (it.value()!=file) it.value()=ambiguous;
}

QString pathKey(const QString &name)
{
    return pathCase==Qt::CaseInsensitive ? name.toCaseFolded() : name;
}

QString decoded(const QString &value)
{
    if (!value.contains('%')) return value.trimmed();
    static const QRegularExpression literalPercent("%(?![0-9A-Fa-f]{2})");
    return QUrl::fromPercentEncoding(QString(value).replace(literalPercent,"%25").toUtf8()).trimmed();
}

QString snippet(const Entry &entry,int position)
{
    const auto &text = entry.text;
    const int start = position ? text.lastIndexOf('\n',position-1)+1 : 0;
    int end = text.indexOf('\n',position);
    if (end<0) end = text.size();
    const int left = qMax(start,position-38);
    return withoutMarkup(text.mid(left,qMin(end-left,165))).simplified();
}

// One result per source line. The extra pass is requested explicitly and
// runs on a worker, so ordinary typing doesn't reparse the whole workspace.
QList<LinkMatch> findMentions(const QList<Entry> &files,int current)
{
    const auto &note=files.at(current);
    if (note.path.isEmpty()) return {};
    QStringList names{QFileInfo(note.path).completeBaseName(),note.title.trimmed()};
    names.removeAll({});
    names.removeDuplicates();
    if (names.isEmpty()) return {};
    if (names.last().size()>names.first().size()) names.swapItemsAt(0,1);
    QStringList patterns;
    for (const auto &name : names) {
        const auto word=[](QChar c){return c.isDigit() || c.script()==QChar::Script_Latin || c=='_';};
        QString pattern=QRegularExpression::escape(name);
        if (word(name.front())) pattern.prepend(R"((?<![\p{Latin}\d_]))");
        if (word(name.back())) pattern.append(R"((?![\p{Latin}\d_]))");
        patterns.append(pattern);
    }
    const QRegularExpression terms(patterns.join('|'),QRegularExpression::CaseInsensitiveOption);
    QList<LinkMatch> result;
    for (int i=0;i<files.size();++i) {
        const auto &file=files.at(i);
        if (i==current || !isMarkdown(file.path) || file.text.isEmpty() || !file.text.contains(terms)) continue;
        const auto book=Manuscript::parse(file.text);
        for (int row=0;row<book.lines.size();++row) {
            const auto &block=book.at(row);
            if (block.kind==Kind::Code || block.kind==Kind::Metadata || block.figure()) continue;
            const auto &line=book.lines.at(row);
            if (line.size()>32768) continue;
            auto matches=terms.globalMatch(line);
            if (!matches.hasNext()) continue;
            const auto spans=inlineSpans(line);
            while (matches.hasNext()) {
                const auto match=matches.next();
                const bool linked=std::any_of(spans.cbegin(),spans.cend(),[&](const Span &span) {
                    const bool skip=span.mark==Mark::Code || span.mark==Mark::Math ||
                        span.mark==Mark::Image || span.mark==Mark::Link || span.mark==Mark::Wiki;
                    return skip && match.capturedStart()<span.end && match.capturedEnd()>span.start;
                });
                if (linked) continue;
                const int pos=book.offsets[row]+match.capturedStart();
                result.append({i,pos,match.captured(),snippet(file,pos)});
                if (result.size()>=Connections::limit) return result;
                break;
            }
        }
    }
    return result;
}
} // namespace

bool isNoteTarget(const QString &target)
{
    static const QRegularExpression external(R"(^([a-zA-Z][a-zA-Z\d+.-]*:|[/\\#]))");
    return !target.isEmpty() && !external.match(target).hasMatch();
}

NoteLinks::NoteLinks(const QList<Entry> &entries) : files(entries)
{
    for (int i=0;i<files.size();++i) {
        const auto &e = files.at(i);
        if (e.path.isEmpty()) continue;
        const QFileInfo info(e.path);
        const bool markdown=isMarkdown(e.path);
        const int extension=info.suffix().size()+1;
        for (const auto &path : {e.path,e.relative}) {
            if (path.isEmpty()) continue;
            const auto key=pathKey(QDir::fromNativeSeparators(path));
            addName(paths,key,i);
            if (markdown && key.size()>extension) addName(stems,key.chopped(extension),i);
        }
        addName(filenames,pathKey(info.fileName()),i);
        addName(titles,e.title.trimmed().toCaseFolded(),i);
        if (markdown) addName(names,info.completeBaseName().toCaseFolded(),i);
    }
}

int NoteLinks::resolve(const QString &from,const QString &target) const
{
    return qMax(-1,match(from,target));
}

int NoteLinks::match(const QString &from,const QString &target) const
{
    const auto ref = pathKey(decoded(target.section('#',0,0)).replace('\\','/'));
    // The fragment has already been removed. A leading %23 belongs to the
    // filename and must not become a second fragment separator after decoding.
    if (!ref.startsWith('#') && !isNoteTarget(ref)) return -1;
    const bool hasExtension = !QFileInfo(ref).suffix().isEmpty();
    auto lookup = [&](const QString &key) {
        const int exact = paths.value(key,-1);
        if (hasExtension && exact!=-1) return exact;
        // A .md sibling retains precedence over Foo.markdown or Foo.txt.
        return paths.value(key+".md",stems.value(key,exact));
    };
    if (!from.isEmpty()) {
        const auto near = pathKey(QDir::cleanPath(QFileInfo(from).absoluteDir().filePath(ref)));
        if (const int i=lookup(near); i!=-1) return i;
    }
    // An explicit ./ path must not silently jump to a root-level namesake.
    if (ref.startsWith("./") || ref.startsWith("../")) return -1;
    if (const int i=lookup(QDir::cleanPath(ref)); i!=-1) return i;
    if (ref.contains('/')) return -1;
    // A short link may use a unique filename (including its extension) or
    // a heading. A duplicated name is unresolved, independent of scan order.
    if (hasExtension)
        if (const int i=filenames.value(ref,-1); i!=-1) return i;
    const auto alias=ref.toCaseFolded();
    return names.value(alias,titles.value(alias,-1));
}

QString NoteLinks::reference(const QString &from,int index) const
{
    if (index<0 || index>=files.size()) return {};
    const auto &entry = files.at(index);
    const QFileInfo info(entry.path);
    const auto stem = info.completeBaseName();
    const auto encode = [](const QString &s) {
        QString name=s;
        return name.replace('%',"%25").replace('#',"%23").replace('[',"%5B").replace(']',"%5D").replace('|',"%7C");
    };
    if (names.value(stem.toCaseFolded(),-1)==index && resolve(from,encode(stem))==index)
        return encode(stem);
    auto name = entry.relative;
    if (name.endsWith(".md",Qt::CaseInsensitive)) name.chop(3);
    if (resolve(from,encode(name))==index) return encode(name);
    if (!from.isEmpty()) {
        const auto local = QFileInfo(from).absoluteDir().relativeFilePath(entry.path);
        if (resolve(from,encode(local))==index) return encode(local);
    }
    return encode(entry.relative);
}

QString NoteLinks::displayName(int index) const
{
    if (index<0 || index>=files.size()) return {};
    const auto &entry=files.at(index);
    if (titles.value(entry.title.trimmed().toCaseFolded())!=ambiguous || entry.relative.isEmpty())
        return entry.title;
    const QFileInfo path(entry.relative);
    if (names.value(path.completeBaseName().toCaseFolded(),-1)==ambiguous)
        return entry.relative;
    return entry.title+" · "+path.fileName();
}

Connections NoteLinks::connections(int current,bool mentions) const
{
    Connections result;
    if (current<0 || current>=files.size()) return result;
    for (int i=0;i<files.size();++i) {
        const auto &source = files.at(i);
        for (const auto &site : source.references) {
            if ((i==current ? result.outgoing : result.incoming).size()>=Connections::limit) break;
            const int to = match(source.path,site.target);
            if (i==current && to!=current) {
                result.outgoing.append({qMax(-1,to),site.position,site.target,snippet(source,site.position),to==ambiguous});
            } else if (to==current && i!=current) {
                result.incoming.append({i,site.position,site.target,snippet(source,site.position)});
            }
        }
    }
    if (mentions) result.mentions=findMentions(files,current);
    return result;
}

QString NoteLinks::excerpt(int index,const QString &fragment) const
{
    if (index<0 || index>=files.size()) return {};
    const auto &entry = files.at(index);
    const int section = headingIndex(entry.headings,fragment);
    if (!fragment.isEmpty() && section<0) return {};
    const int start = section<0 ? 0 : entry.headings[section].position;
    int limit=1600;
    if (section>=0 && section+1<entry.headings.size())
        limit=qMin(limit,entry.headings[section+1].position-start);
    QStringList excerpt;
    const auto model=Manuscript::parse(entry.text.mid(start,limit));
    for (const auto &block : model.blocks) {
        if (block.kind==Kind::Heading || block.kind==Kind::Metadata || block.kind==Kind::Rule ||
            block.kind==Kind::Blank || block.figure()) continue;
        const auto content = withoutMarkup(model.content(block)).simplified();
        if (!content.isEmpty()) excerpt.append(content);
        if (excerpt.size()==3 || content.size()>=200) break;
    }
    return excerpt.join(' ').left(240);
}

WikiQuery wikiQuery(const QString &line,int cursor)
{
    if (cursor<2 || cursor>line.size() || line.size()>32768) return {};
    const int start = line.lastIndexOf("[[",cursor-2);
    if (start<0 || cursor-start>320 || (start && line[start-1]=='!')) return {};
    int escapes=0;
    for (int i=start-1;i>=0 && line[i]=='\\';--i) ++escapes;
    if (escapes%2) return {};
    const auto typed = line.mid(start+2,cursor-start-2);
    if (typed.contains('[') || typed.contains(']') || typed.contains('|')) return {};
    const auto spans=inlineSpans(line);
    for (const auto &span : spans)
        if (span.start<start && span.end>start &&
            (span.mark==Mark::Code || span.mark==Mark::Math || span.mark==Mark::Link || span.mark==Mark::Image))
            return {};
    // While writing an inline code example the closing delimiter may not
    // exist yet. Ignore backticks already consumed by code or an escape.
    if (line.contains(QChar(0x60))) {
        int covered=0;
        for (const auto &span : spans) {
            if (span.start>=start) break;
            if (span.mark!=Mark::Code && span.mark!=Mark::Escape) continue;
            if (span.start>covered && QStringView(line).mid(covered,span.start-covered).contains(QChar(0x60)))
                return {};
            covered=qMax(covered,span.end);
        }
        if (covered<start && QStringView(line).mid(covered,start-covered).contains(QChar(0x60))) return {};
    }
    const int end = line.indexOf("]]",cursor);
    if (end>=0) {
        const auto rest = line.mid(cursor,end-cursor);
        if (!rest.contains('[') && !rest.contains(']')) {
            const int bar = rest.indexOf('|');
            return {start,end+2,typed,bar<0 ? QString{} : rest.mid(bar)};
        }
    }
    return {start,cursor+(line.mid(cursor,1)=="]"),typed,{}};
}
} // namespace inkk
