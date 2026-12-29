#include "assistantpanel.h"
#include "editor/markdowneditor.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTextCursor>
#include <QTextDocument>
#include <algorithm>

namespace inkk {

bool Revision::matches(MarkdownEditor *editor) const
{
    const auto boundary=[&](int pos) {
        return pos==0 || pos==snapshot.size() || !snapshot.at(pos).isLowSurrogate();
    };
    return document && document==editor->document() && !editor->isReadOnly() &&
           start>=0 && end>=start && end<=snapshot.size() &&
           boundary(start) && boundary(end) && editor->source()==snapshot;
}

void Revision::compare(const QString &draft)
{
    proposal = draft;
    proposal.replace("\r\n","\n").replace('\r','\n');
    changes = lineDiff(QStringView(snapshot).mid(start,end-start).split('\n'),QStringView(proposal).split('\n'));
}

void Revision::compareRewrite(QString draft)
{
    // A model commonly adds a final newline to its answer. Preserve the
    // selected boundary so replacing a phrase does not split its paragraph.
    while (draft.endsWith('\r') || draft.endsWith('\n')) draft.chop(1);
    for (int i=end;i>start && snapshot.at(i-1)=='\n';--i) draft.append('\n');
    compare(draft);
}

QString Revision::numbered() const
{
    const QString source=original();
    QString out;
    out.reserve(source.size()+source.count('\n')*6);
    int line=lineOffset()+1;
    for (const auto part : QStringView(source).split('\n'))
        out.append(QString::number(line++)).append('|').append(part).append('\n');
    out.chop(1);
    return out;
}

bool Revision::compareEdits(const QString &json)
{
    proposal.clear();
    changes.clear();
    auto text=json.trimmed();
    const auto fence=QString(3,'\x60');
    if (text.startsWith(fence) && text.endsWith(fence)) {
        const auto first=text.indexOf('\n');
        if (first<0 || (text.left(first).trimmed().toLower()!=fence+"json" &&
                        text.left(first).trimmed()!=fence)) return false;
        text=text.mid(first+1,text.size()-first-4);
    }
    const auto root=QJsonDocument::fromJson(text.toUtf8()).object();
    if (root.size()!=1 || !root.value("edits").isArray()) return false;
    const auto edits=root.value("edits").toArray();
    if (edits.size()>500) return false;

    struct Edit { int first, size; QStringList next; };
    QList<Edit> sorted;
    const auto lines=original().split('\n');
    const int base=lineOffset()+1;
    for (const auto &entry : edits) {
        const auto item=entry.toObject();
        const int number=item.value("line").toInt(-1);
        const auto before=item.value("before"), after=item.value("after");
        if (item.size()!=3 || number<base || !before.isString() ||
            !(after.isString() || after.isNull())) return false;
        const auto replacement=after.toString();
        if (!replacement.isValidUtf16() || replacement.contains(QChar::Null) ||
            replacement.contains('\r') || replacement.contains(QChar::ParagraphSeparator)) return false;
        const int first=number-base, size=int(before.toString().count('\n'))+1;
        if (first>lines.size()-size || lines.mid(first,size).join('\n')!=before.toString())
            return false;
        sorted.append({first,size,after.isNull()?QStringList{}:replacement.split('\n')});
    }
    std::sort(sorted.begin(),sorted.end(),[](const Edit &a,const Edit &b){ return a.first<b.first; });
    QStringList result;
    QList<Change> hunks;
    int pos=0;
    for (const auto &edit : std::as_const(sorted)) {
        if (edit.first<pos) return false;
        result+=lines.mid(pos,edit.first-pos);
        if (lines.mid(edit.first,edit.size)!=edit.next)
            hunks.append({edit.first,edit.size,int(result.size()),int(edit.next.size())});
        result+=edit.next;
        pos=edit.first+edit.size;
    }
    result+=lines.mid(pos);
    proposal=result.join('\n');
    if (proposal!=original()) changes=std::move(hunks);
    return true;
}

bool Revision::apply(MarkdownEditor *editor,const QList<Change> &selected) const
{
    if (!matches(editor) || selected.isEmpty() || !proposal.isValidUtf16() || proposal.contains(QChar::Null))
        return false;
    const auto before=original();
    const auto next=proposal.split('\n');
    // Include one sentinel so inserting past the final line works without a final LF.
    QList<int> offsets{0};
    for (int i=0; i<before.size(); ++i)
        if (before.at(i)=='\n') offsets.append(i+1);
    const int total=int(offsets.size());
    offsets.append(int(before.size())+1);

    struct Span { int first,last; QStringList lines; };
    QList<Span> spans;
    for (const auto &h : selected) {
        if (h.oldStart<0 || h.oldCount<0 || h.oldStart>total-h.oldCount ||
            h.newStart<0 || h.newCount<0 || h.newStart>next.size()-h.newCount ||
            (!spans.isEmpty() && h.oldStart<spans.last().last)) return false;
        if (spans.isEmpty() || h.oldStart!=spans.last().last)
            spans.append({h.oldStart,h.oldStart,{}});
        auto &span=spans.last();
        span.last+=h.oldCount;
        span.lines+=next.mid(h.newStart,h.newCount);
    }
    if (applyChanges(before,proposal,selected)==before) return false;
    // Descending offsets keep the other edits valid and leave untouched blocks intact.
    QTextCursor cursor(document);
    cursor.beginEditBlock();
    for (auto it=spans.crbegin();it!=spans.crend();++it) {
        int from=offsets[it->first], to=offsets[it->last]-1;
        auto text=it->lines.join('\n');
        if (it->first==it->last || it->lines.isEmpty()) {
            if (it->first>0) {
                --from;
                if (!it->lines.isEmpty()) text.prepend('\n');
            } else if (it->last<total) {
                ++to;
                if (!it->lines.isEmpty()) text.append('\n');
            }
        }
        cursor.setPosition(start+from);
        cursor.setPosition(start+to,QTextCursor::KeepAnchor);
        cursor.insertText(text);
    }
    cursor.endEditBlock();
    editor->setTextCursor(cursor);
    editor->setFocus();
    editor->ensureWritingPosition();
    return true;
}

} // namespace inkk
