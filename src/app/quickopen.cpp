#include "mainwindow.h"
#include "documents/textmetrics.h"
#include "editor/markdowneditor.h"
#include "editor/paperlayout.h"
#include "ui/commandpalette.h"
#include "ui/workspacetree.h"

#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QTextBlock>
#include <QTreeWidgetItemIterator>
#include <algorithm>
#include <utility>

namespace inkk {
namespace {
QString pathKey(const QString &path)
{
#ifdef Q_OS_WIN
    return QDir::fromNativeSeparators(path).toCaseFolded();
#else
    return path;
#endif
}

int lineOffset(const QTextDocument &document,int line,int column)
{
    const auto block=document.findBlockByNumber(qBound(0,line-1,document.blockCount()-1));
    return block.position()+columnOffset(block.text(),column);
}

QString firstHeading(const Note &note)
{
    if (!note.doc || !note.markdown()) return {};
    const auto *paper=qobject_cast<PaperLayout *>(note.doc->documentLayout());
    if (!paper) return {};
    // The layout already parsed the live text, including unsaved changes.
    const auto &book=paper->model();
    for (const auto &block:book.blocks) {
        if (block.kind!=Kind::Heading) continue;
        const auto title=withoutMarkup(book.content(block));
        if (!title.isEmpty()) return title.left(140);
    }
    return {};
}
}

void MainWindow::paletteDialog(bool commandMode,bool fullText,int line)
{
    using palette::Scope;
    editor->finishCell();
    QTimer treeUpdate;
    treeUpdate.setSingleShot(true);
    bool quick=false;
    auto collect=[this,&quick,&treeUpdate](Scope scope) {
        treeUpdate.stop();
        quick=scope==Scope::Quick;
        QList<palette::Entry> pool;
        if (scope!=Scope::Commands) {
            const bool content=scope==Scope::Text;
            QSet<QString> seen;
            const auto &library=workspace.library();
            const QDir root(workspace.path());
            // The index skips links below the root. Resolve only the root and
            // open tabs, never each indexed file, to suppress stale disk text.
            auto canonicalRoot=content && !library.files.isEmpty() ? fileIdentity(library.root) : QString{};
            if (!canonicalRoot.isEmpty() && !canonicalRoot.endsWith('/')) canonicalRoot+='/';
            const auto relative=[&](const QString &file) {
                const QString path=workspace.path().isEmpty() ? file : root.relativeFilePath(file);
                return QDir::toNativeSeparators(path.startsWith("../") ? file : path);
            };
            const auto folderOf=[&](const QString &file) {
                const auto path=QDir::fromNativeSeparators(file);
                const int slash=path.lastIndexOf('/');
                return slash<0 ? root.dirName() : QDir::toNativeSeparators(path.left(slash));
            };
            // Prefer in-memory documents to their last indexed version. Each
            // untitled buffer remains distinct, even if titles coincide.
            const auto addOpen=[&](const NotePtr &n) {
                if (!n || (content && n->previewOnly)) return;
                palette::Entry row{n->title(),tr("已打开"),n->path};
                row.tabId=n->draftId;
                row.current=active==n;
                row.previewOnly=n->previewOnly;
                if (content) row.text=n->text();
                else row.alias=firstHeading(*n);
                if (!n->path.isEmpty()) {
                    row.relative=relative(n->path);
                    const auto folder=folderOf(row.relative);
                    if (!folder.isEmpty()) row.detail+="  ·  "+folder;
                    seen.insert(pathKey(n->path));
                    if (!canonicalRoot.isEmpty()) {
                        const auto target=fileIdentity(n->path);
                        if (target.startsWith(canonicalRoot,pathCase))
                            seen.insert(pathKey(root.filePath(target.mid(canonicalRoot.size()))));
                    }
                }
                pool.append(std::move(row));
            };
            addOpen(active);
            for (const auto &n:std::as_const(notes)) if (n!=active) addOpen(n);
            for (const auto &entry:library.files) {
                const auto key=pathKey(entry.path);
                if (seen.contains(key) || (content && entry.nameOnly)) continue;
                seen.insert(key);
                const auto path=QDir::toNativeSeparators(entry.relative);
                // Keep the same name before and after a file is opened.
                palette::Entry row{entry.path.section('/',-1),folderOf(path),entry.path};
                row.relative=path;
                if (content) row.text=entry.text;
                else row.alias=entry.title;
                pool.append(std::move(row));
            }
            if (!content) {
                // Include ordinary files and folders whose children have only
                // been loaded in the tree, outside the full-text index.
                for (QTreeWidgetItemIterator it(documents); *it; ++it) {
                    if ((*it)->data(0,Qt::UserRole)!="file") continue;
                    const auto path=(*it)->data(0,Qt::UserRole+1).toString();
                    const auto key=pathKey(path);
                    if (seen.contains(key)) continue;
                    seen.insert(key);
                    palette::Entry row{(*it)->text(0),{},path};
                    row.relative=relative(path);
                    row.detail=folderOf(row.relative);
                    pool.append(std::move(row));
                }
                const auto recent=settings.value("recent").toStringList();
                for (const auto &path:recent) {
                    const auto key=pathKey(path);
                    if (seen.contains(key)) continue;
                    seen.insert(key);
                    palette::Entry row{QFileInfo(path).fileName(),{},path};
                    row.relative=relative(path);
                    row.detail=folderOf(row.relative);
                    pool.append(std::move(row));
                }
            }
        }
        if (scope!=Scope::Text) {
            for (auto *a:std::as_const(commands)) {
                const auto key=a->property("key").toString();
                if (!a->isEnabled() || key=="palette" || key=="quick" || key=="fullSearch") continue;
                palette::Entry row{a->text(),a->shortcut().toString(QKeySequence::NativeText)};
                row.command=key;
                row.checked=a->isChecked();
                row.portableShortcut=a->shortcut().toString(QKeySequence::PortableText);
                pool.append(std::move(row));
            }
        }
        return pool;
    };
    const auto result=[&] {
        CommandPalette picker(this,style.colors,collect,[this](const auto &path){return fileIcon(path);},
                              {action["quick"]->shortcut(),action["fullSearch"]->shortcut(),action["palette"]->shortcut()});
        connect(&workspace,&WorkspaceIndex::changed,&picker,&CommandPalette::reload);
        // Deferred folders append batches after the index has been published.
        connect(documents->model(),&QAbstractItemModel::rowsInserted,&picker,[&](const QModelIndex &parent) {
            if (quick && parent.isValid()) treeUpdate.start(40);
        });
        connect(&treeUpdate,&QTimer::timeout,&picker,&CommandPalette::reload);
        return picker.open(commandMode ? Scope::Commands : fullText ? Scope::Text : Scope::Quick,line);
    }();
    if (!result) return;
    const auto &choice=result->entry;
    if (!choice.command.isEmpty()) {
        if (auto *a=action.value(choice.command);a && a->isEnabled()) a->trigger();
        return;
    }
    if (!choice.tabId.isEmpty()) {
        const auto note=std::find_if(notes.cbegin(),notes.cend(),[&](const NotePtr &n){return n->draftId==choice.tabId;});
        if (note==notes.cend()) return;
        const int index=int(note-notes.cbegin());
        keepTab(index);
        switchTab(index);
    } else if (!openPath(choice.path)) return;
    if (!active || !result->match.line) return;
    if (active->previewOnly) {
        notify(tr("此文件不支持按行跳转"));
        return;
    }
    if (view==Preview) switchView(View(active->editMode));
    if (result->query.line) {
        editor->jumpTo(lineOffset(*editor->document(),result->query.line,result->query.column));
        return;
    }
    const QString &term=result->query.term;
    const auto source=active->text();
    int position=result->match.offset;
    if (QStringView(source).mid(position,term.size()).compare(term,Qt::CaseInsensitive)!=0) {
        // The file may have changed between indexing it and accepting a hit.
        const int after=source.indexOf(term,position,Qt::CaseInsensitive);
        const int before=source.lastIndexOf(term,qMin(position,int(source.size())-1),Qt::CaseInsensitive);
        position=after<0 || (before>=0 && position-before<=after-position) ? before : after;
        if (position<0) {
            notify(tr("文件内容已变化，请重新搜索"));
            return;
        }
    }
    editor->jumpTo(position);
    auto cursor=editor->textCursor();
    cursor.setPosition(position+term.size(),QTextCursor::KeepAnchor);
    editor->setTextCursor(cursor);
}

} // namespace inkk
