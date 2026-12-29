#include "mainwindow.h"
#include "editor/markdowneditor.h"
#include "editor/paperlayout.h"
#include "preview/markdownpreview.h"
#include "ui/appearance.h"
#include "ui/resultdelegate.h"
#include "workspace/notelinks.h"

#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QListWidget>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextBlock>
#include <QUrl>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>

namespace inkk {
namespace {
enum { Path = Qt::UserRole, Position, Target=Qt::UserRole+7, Group, Phrase };
enum LinkGroup { Incoming, Outgoing, Mentions };

struct Related {
    NoteLinks notes;
    Connections links;
};
} // namespace

// Everything that crosses the worker boundary is an implicitly shared value.
// Neither a QTextDocument nor a live editor layout may be used on a worker.
struct MainWindow::NoteSnapshot {
    Library library;
    QList<QPair<int,Manuscript>> changes;
    int current=-1;

    void overlay(int index,const Note &note,const QString &relative)
    {
        const auto *paper=qobject_cast<PaperLayout *>(note.doc->documentLayout());
        const auto text=note.text();
        const auto book=paper ? paper->model() : Manuscript::parse(text);
        auto entry=indexNoteOutline(note.path,relative,text,book);
        if (index==library.files.size()) library.files.append(std::move(entry));
        else library.files[index]=std::move(entry);
        changes.append({index,book});
    }

    void indexChanges()
    {
        for (const auto &[index,book] : std::as_const(changes))
            indexNoteLinks(library.files[index],book);
    }
};

MainWindow::NoteSnapshot MainWindow::captureNotes() const
{
    NoteSnapshot snapshot{workspace.library()};
    auto &library=snapshot.library;
    const QString base = library.root.isEmpty() && active ? active->directory() : library.root;
    const QDir root(base);
    // Reflect unsaved edits, including headings that only exist in another
    // open tab. Never turn an untitled buffer into a filename on disk.
    for (const auto &note : notes) {
        if (!note->markdown() || note->path.isEmpty()) continue;
        const auto relative = base.isEmpty() ? note->title() : root.relativeFilePath(note->path);
        const auto it = std::find_if(library.files.cbegin(),library.files.cend(),[&](const Entry &e) {
            return !e.path.compare(note->path,pathCase);
        });
        const int index=int(it-library.files.cbegin());
        if (note==active) snapshot.current=index;
        if (it==library.files.cend()) {
            if (note!=active && !library.root.isEmpty() &&
                (relative.startsWith("../") || !QDir::isRelativePath(relative))) continue;
        } else if (!note->dirty() && !it->nameOnly && it->text==note->file.text) {
            continue;
        }
        snapshot.overlay(index,*note,relative);
    }
    return snapshot;
}

Library MainWindow::navigationLibrary() const
{
    // Opening a link and completing a heading don't need any outgoing edges.
    return captureNotes().library;
}

Library MainWindow::graphLibrary() const
{
    auto snapshot=captureNotes();
    snapshot.indexChanges();
    return std::move(snapshot.library);
}

void MainWindow::refreshLinks()
{
    const int revision=++linkRevision;
    if (!active || sidePages->currentIndex()!=2 || sidebar->isHidden()) return;
    auto header = [this](const QString &title,int group=-1) {
        auto *item = new QListWidgetItem(title,linkList);
        if (group<0) item->setFlags(Qt::NoItemFlags);
        else {
            item->setData(Group,group);
            item->setIcon(icon(foldedLinks.contains(group) ? Glyph::Right : Glyph::Down,style.colors.subtle,15));
        }
        item->setData(ResultDelegate::Section,true);
        item->setSizeHint({0,linkList->fontMetrics().height()+16});
    };
    if (!active->markdown()) {
        linkList->clear();
        header(tr("请打开 Markdown 文稿"));
        return;
    }
    if (linkList->property("document").toString()!=active->draftId) {
        linkList->clear();
        foldedLinks={Mentions};
        linkList->setProperty("document",active->draftId);
    }
    // Coalesce edits while a scan is running, especially for unlinked mentions.
    if (linksBusy) return;
    linksBusy=true;
    auto snapshot=captureNotes();
    if (snapshot.current<0) {
        snapshot.current=snapshot.library.files.size();
        snapshot.overlay(snapshot.current,*active,{});
    }
    auto *work = new QFutureWatcher<Related>(this);
    connect(work,&QFutureWatcher<Related>::finished,this,[this,work,revision,header] {
        work->deleteLater();
        linksBusy=false;
        if (sidePages->currentIndex()!=2 || sidebar->isHidden()) return;
        if (revision!=linkRevision) {
            refreshLinks();
            return;
        }
        const auto result=work->result();
        const auto &links=result.links;
        const int scroll=linkList->verticalScrollBar()->value();
        // A newly added backlink may push a different note into the same
        // numbered row. Preserve the actual item, not its previous index.
        const auto *selection=linkList->currentItem();
        const auto selectedGroup=selection ? selection->data(Group).toInt() : -1;
        const auto selectedOffset=selection ? selection->data(Position) : QVariant{};
        const auto selectedPath=selection ? selection->data(Path).toString() : QString{};
        const auto selectedTarget=selection ? selection->data(Target).toString() : QString{};
        QListWidgetItem *restored=nullptr;
        linkList->setUpdatesEnabled(false);
        linkList->clear();
        const int itemHeight=linkList->fontMetrics().height()*2+15;
        auto group = [&](const QString &title,const QList<LinkMatch> &matches,LinkGroup group) {
            if (matches.isEmpty() && group!=Mentions) return;
            const auto count=QString::number(matches.size())+(matches.size()>=Connections::limit ? "+" : "");
            header(group==Mentions && foldedLinks.contains(group) ? tr("未链接提及") : title.arg(count),group);
            if (selectedGroup==group && !selectedOffset.isValid()) restored=linkList->item(linkList->count()-1);
            if (foldedLinks.contains(group)) return;
            const bool incoming=group!=Outgoing;
            for (const auto &match : matches) {
                const Entry *file=match.file<0 ? nullptr : &result.notes.entries().at(match.file);
                QString label = file ? result.notes.displayName(match.file) : QUrl::fromPercentEncoding(match.target.toUtf8());
                if (!incoming && file && match.target.contains('#'))
                    label += "  ›  " + QUrl::fromPercentEncoding(match.target.section('#',1).toUtf8());
                auto *item = new QListWidgetItem(label,linkList);
                const auto detail = match.ambiguous ? tr("同名文稿，请补全路径") :
                                    !file ? tr("未找到目标，定位到原文") : match.context;
                item->setData(ResultDelegate::Detail,detail);
                item->setData(ResultDelegate::Context,true);
                item->setData(Path,incoming && file ? file->path : QString());
                item->setData(Position,match.position);
                item->setData(Group,group);
                if (group==Mentions) item->setData(Phrase,match.target);
                if (!incoming && file) item->setData(Target,match.target);
                item->setData(Qt::AccessibleTextRole,label+"  "+detail);
                item->setToolTip(file ? file->relative : match.target);
                item->setSizeHint({0,itemHeight});
                if (selectedGroup==group && selectedOffset.isValid() && selectedOffset.toInt()==match.position &&
                    item->data(Path).toString()==selectedPath && item->data(Target).toString()==selectedTarget)
                    restored=item;
            }
        };
        group(tr("反向链接  %1"),links.incoming,Incoming);
        group(tr("出站链接  %1"),links.outgoing,Outgoing);
        if (links.incoming.isEmpty() && links.outgoing.isEmpty() && links.mentions.isEmpty()) {
            header(tr("暂无文档链接"));
            header(tr("输入 [[ 关联其他笔记"));
        }
        if (!active->path.isEmpty()) group(tr("未链接提及  %1"),links.mentions,Mentions);
        if (workspace.library().limited) header(tr("部分文件仅索引了名称"));
        if (restored) linkList->setCurrentItem(restored);
        else if (linkList->hasFocus() && linkList->item(1) && linkList->item(1)->data(Position).isValid())
            linkList->setCurrentRow(1);
        linkList->verticalScrollBar()->setValue(scroll);
        linkList->setUpdatesEnabled(true);
    });
    work->setFuture(QtConcurrent::run([snapshot=std::move(snapshot),mentions=!foldedLinks.contains(Mentions)]() mutable {
        snapshot.indexChanges();
        const auto &files=snapshot.library.files;
        Related result{NoteLinks(files),{}};
        result.links=result.notes.connections(snapshot.current,mentions);
        return result;
    }));
}

void MainWindow::followReference(QListWidgetItem *item)
{
    if (!item) return;
    if (item->data(Group).isValid() && item->data(ResultDelegate::Section).toBool()) {
        const int group=item->data(Group).toInt();
        if (!foldedLinks.remove(group)) foldedLinks.insert(group);
        refreshLinks();
        return;
    }
    if (!item->data(Position).isValid()) return;
    // Copy before changing tabs; switching the active file resets this list.
    const auto target=item->data(Target).toString();
    const auto path=item->data(Path).toString();
    const auto phrase=item->data(Phrase).toString();
    const int offset=item->data(Position).toInt();
    if (!target.isEmpty()) {
        openLink(target);
        focusWriting();
        return;
    }
    if (!path.isEmpty() && !openPath(path,view==Preview)) return;
    if (view!=Preview) {
        editor->jumpTo(offset);
        if (!phrase.isEmpty()) {
            auto cursor=editor->textCursor();
            cursor.setPosition(qMin(int(offset+phrase.size()),editor->document()->characterCount()-1),QTextCursor::KeepAnchor);
            if (cursor.selectedText()==phrase) editor->setTextCursor(cursor);
        }
    }
    if (view==Preview || view==Split) {
        const int line=editor->document()->findBlock(offset).blockNumber();
        const auto &anchors=preview->sourceAnchors();
        const auto after=std::upper_bound(anchors.cbegin(),anchors.cend(),line,
            [](int n,const MarkdownPreview::Anchor &a) { return n<a.line; });
        preview->verticalScrollBar()->setValue(after==anchors.cbegin() ? 0 : std::prev(after)->top-22);
    }
    focusWriting();
}
} // namespace inkk
