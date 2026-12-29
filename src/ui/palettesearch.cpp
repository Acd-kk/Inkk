#include "palettesearch.h"
#include "resultdelegate.h"

#include <QDir>
#include <QRegularExpression>
#include <algorithm>

namespace inkk::palette {

Query parse(Scope scope,const QString &input)
{
    Query query{scope,input.trimmed()};
    if (scope==Scope::Text) return query;
    if (query.term.startsWith('>')) {
        query.scope=Scope::Commands;
        query.term=query.term.mid(1).trimmed();
    }
    if (query.scope!=Scope::Quick) return query;

    // Only a trailing numeric suffix is a location. Keep Windows drive
    // letters, paths containing spaces and colons in other scopes intact.
    static const QRegularExpression location(R"([:：]([0-9]{1,9})(?:[:：]([0-9]{1,9}))?$)");
    const auto match=location.match(query.term);
    if (match.hasMatch()) {
        query.line=qMax(1,match.captured(1).toInt());
        query.column=qMax(1,match.captured(2).toInt());
        query.term=query.term.left(match.capturedStart()).trimmed();
    }
    query.term.replace('\\','/');
    return query;
}

namespace {
int rank(const Entry &entry,const QString &term)
{
    if (term.isEmpty()) return 0;
    const bool command=!entry.command.isEmpty();
    const auto name=command ? entry.command : entry.path.mid(entry.path.lastIndexOf('/')+1);
    const auto extra=command ? entry.detail : QDir::fromNativeSeparators(
        entry.relative.isEmpty() ? entry.detail : entry.relative);
    if (!command && term.contains('/')) {
        if (extra==term || entry.path==term) return 0;
        if (extra.compare(term,Qt::CaseInsensitive)==0 || entry.path.compare(term,Qt::CaseInsensitive)==0) return 1;
    }
    // Exact names and exact shortcut strings outrank an incidental match in
    // a parent folder. Don't join unrelated fields into a single fuzzy word.
    if (entry.title==term || name==term || entry.alias==term) return 0;
    if (command && (extra.compare(term,Qt::CaseInsensitive)==0 ||
                    entry.portableShortcut.compare(term,Qt::CaseInsensitive)==0)) return 1;
    if (name.compare(term,Qt::CaseInsensitive)==0 || entry.alias.compare(term,Qt::CaseInsensitive)==0 ||
        entry.title.compare(term,Qt::CaseInsensitive)==0) return 1;
    const int title=fuzzyMatch(entry.title,term);
    const int file=fuzzyMatch(name,term);
    int score=title<0 ? -1 : title+2;
    if (file>=0 && (score<0 || file+3<score)) score=file+3;
    if (!entry.alias.isEmpty()) {
        const int alias=fuzzyMatch(entry.alias,term);
        if (alias>=0 && (score<0 || alias+3<score)) score=alias+3;
    }
    if (score>=0 && score<12) return score;
    const int path=fuzzyMatch(extra,term);
    if (path>=0 && (score<0 || path+12<score)) score=path+12;
    if (!command && score<0 && term.contains('/')) {
        const int full=fuzzyMatch(entry.path,term);
        if (full>=0) score=full+18;
    }
    return score;
}
}

Matches search(const QList<Entry> &entries,const Query &query,const std::atomic_bool &cancelled)
{
    Matches hits;
    const auto &term=query.term;
    if (query.scope==Scope::Text) {
        if (term.isEmpty()) return {};
        const int internalBreaks=term.count('\n');
        // Count newlines only once per file, even when every line matches.
        for (int i=0;i<entries.size();++i) {
            const auto &text=entries.at(i).text;
            qsizetype from=0;
            int line=1;
            while (from<text.size()) {
                if (cancelled.load(std::memory_order_relaxed)) return {};
                const auto at=text.indexOf(term,from,Qt::CaseInsensitive);
                if (at<0) break;
                if (hits.rows.size()>=50000) {
                    hits.limited=true;
                    return hits;
                }
                line+=QStringView(text).mid(from,at-from).count('\n');
                hits.rows.append({i,int(at),line});
                from=at+term.size();
                line+=internalBreaks;
            }
        }
    } else {
        struct Scored { int item,score; };
        QList<Scored> matches;
        for (int i=0;i<entries.size();++i) {
            if (cancelled.load(std::memory_order_relaxed)) return {};
            const auto &entry=entries.at(i);
            const bool command=!entry.command.isEmpty();
            if (query.scope==Scope::Commands && !command) continue;
            if (query.scope==Scope::Quick && command && (term.isEmpty() || query.line)) continue;
            if (query.line && entry.previewOnly) continue;
            if (query.line && term.isEmpty() && !entry.current) continue;
            const auto score=rank(entry,term);
            if (score>=0) matches.append({i,score});
        }
        if (!term.isEmpty())
            std::stable_sort(matches.begin(),matches.end(),[](const Scored &a,const Scored &b){
                return a.score<b.score;
            });
        for (const auto &match:matches) hits.rows.append({match.item,-1,query.line});
    }
    return hits;
}

Snippet snippet(const QString &text,int at,int length)
{
    // Bound work on minified files and preserve whitespace inside the match.
    int start=qMax(0,at-22);
    if (start>0 && text.at(start).isLowSurrogate()) --start;
    const auto before=QStringView(text).mid(start,at-start);
    auto after=QStringView(text).mid(at+length,96);
    if (!after.isEmpty() && after.back().isHighSurrogate()) after.chop(1);
    const auto left=before.lastIndexOf('\n');
    const auto right=after.indexOf('\n');
    auto prefix=before.mid(left+1);
    while (!prefix.isEmpty() && prefix.front().isSpace()) prefix=prefix.mid(1);
    auto line=prefix.toString();
    if (left<0 && start>0) line.prepend(QChar(0x2026));
    const int mark=line.size();
    line+=text.mid(at,length);
    line+=after.left(right<0 ? after.size() : right);
    if (right<0 && at+length+after.size()<text.size()) line.append(QChar(0x2026));
    return {line.replace('\t',' '),mark};
}

} // namespace inkk::palette
