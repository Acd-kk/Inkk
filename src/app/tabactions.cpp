#include "mainwindow.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "ui/dialog.h"
#include "ui/documenttabs.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoop>
#include <QFutureWatcher>
#include <QMenu>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QTabBar>
#include <QUrl>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>

namespace inkk {

QHash<QString,QString> MainWindow::tabFolders() const
{
    // Only duplicate names need labels. Include as few parent directories
    // as possible to distinguish e.g. app/src/index.ts and web/src/index.ts.
    const auto key=[](const QString &text) {
        return pathCase==Qt::CaseInsensitive ? text.toCaseFolded() : text;
    };
    QHash<QString,QList<const Note *>> groups;
    for (const auto &note:notes)
        if (!note->path.isEmpty()) groups[key(note->title())].append(note.get());
    QHash<QString,QString> labels;
    for (const auto &duplicates:std::as_const(groups)) {
        if (duplicates.size()<2) continue;
        // Count equal suffixes once per level instead of comparing every
        // pair of README files on every title update and search keystroke.
        struct Folder {
            QString id, dir, suffix;
            qsizetype from;
        };
        QList<Folder> pending;
        for (const auto &note:duplicates) {
            const auto dir=note->directory();
            pending.append({note->draftId,dir,{},dir.lastIndexOf('/')});
        }
        while (!pending.isEmpty()) {
            QHash<QString,int> counts;
            for (auto &folder:pending) {
                folder.suffix=key(folder.dir.mid(folder.from+1));
                ++counts[folder.suffix];
            }
            QList<Folder> remaining;
            for (auto &folder:pending) {
                if (folder.from>=0 && counts.value(folder.suffix)>1) {
                    folder.from=folder.from ? folder.dir.lastIndexOf('/',folder.from-1) : -1;
                    remaining.append(std::move(folder));
                    continue;
                }
                const auto name=folder.suffix.isEmpty() ? folder.dir : folder.dir.mid(folder.from+1);
                labels.insert(folder.id,QDir::toNativeSeparators(name));
            }
            pending.swap(remaining);
        }
    }
    return labels;
}

void MainWindow::keepTab(int index)
{
    if (index<0 || index>=notes.size() || notes[index]!=browsingTab.lock()) return;
    browsingTab.reset();
    updateTitle();
}

bool MainWindow::closeTab(int index)
{
    return index>=0 && index<notes.size() && closeNotes({notes[index]});
}

void MainWindow::closeSaved()
{
    // A pending table cell can turn a clean document into a modified one.
    editor->finishCell();
    struct Candidate {
        QString path;
        QByteArray digest;
        bool previewOnly;
    };
    QHash<QString,Candidate> candidates;
    for (const auto &note:std::as_const(notes))
        if (!note->path.isEmpty() && !note->dirty() && !note->conflict)
            candidates.insert(note->draftId,{note->path,note->file.digest,note->previewOnly});
    if (candidates.isEmpty()) return;

    // The watcher checks only the active tab. Verify background copies too,
    // without hashing large documents on the GUI thread or reading binaries.
    QFutureWatcher<QSet<QString>> task;
    QEventLoop delay;
    connect(&task,&QFutureWatcher<QSet<QString>>::finished,&delay,&QEventLoop::quit);
    task.setFuture(QtConcurrent::run([candidates] {
        QSet<QString> changed;
        for (auto it=candidates.cbegin();it!=candidates.cend();++it)
            if (it->previewOnly ? !QFileInfo(it->path).isFile() : changedOnDisk(it->path,it->digest))
                changed.insert(it.key());
        return changed;
    }));
    QTimer::singleShot(220,&delay,&QEventLoop::quit);
    if (!task.isFinished()) delay.exec(QEventLoop::ExcludeUserInputEvents);
    if (!task.isFinished()) {
        Dialog busy(this,action["closeSaved"]->text(),Dialog::Busy);
        busy.addProgress();
        busy.adjustToContent();
        connect(&task,&QFutureWatcher<QSet<QString>>::finished,&busy,&QDialog::accept);
        if (!task.isFinished()) busy.exec();
    }

    const auto changed=task.result();
    QList<NotePtr> saved;
    for (const auto &note:std::as_const(notes)) {
        const auto it=candidates.constFind(note->draftId);
        if (it==candidates.cend() || note->path!=it->path || note->file.digest!=it->digest ||
            note->dirty() || note->conflict) continue;
        if (!changed.contains(note->draftId)) saved.append(note);
        else if (!note->previewOnly) {
            note->conflict=true;
            if (active==note) {
                noticeHidden=false;
                updateNotice();
            }
        }
    }
    if (saved.isEmpty()) updateTitle();
    else closeNotes(saved);
}

bool MainWindow::closeNotes(QList<NotePtr> targets)
{
    // Take a snapshot even for "close all": removing from notes must not
    // invalidate the set of documents awaiting confirmation and cleanup.
    if (targets.isEmpty()) return true;
    editor->finishCell();
    const bool confirmed=confirmChanges(targets);
    // A native or offscreen modal can leave the editor with no active
    // window, swallowing the next shortcut after either Save or Cancel.
    if (isVisible() && !QApplication::activeWindow() && !QApplication::activeModalWidget())
        activateWindow();
    if (!confirmed) return false;
    const bool switching=targets.contains(active);
    if (switching) storePosition();
    QSet<QString> ids;
    for (const auto &note:std::as_const(targets)) ids.insert(note->draftId);
    // Store locations, never buffers. Reopen the active file first even
    // when the batch exceeds the history limit. Its slot is relative to
    // the surviving tabs. The remainder are restored from left to right.
    QList<ClosedTab> batch;
    int survivors=0;
    for (const auto &note:std::as_const(notes)) {
        if (!ids.contains(note->draftId)) {
            ++survivors;
            continue;
        }
        if (note->path.isEmpty() && note->guide<0) continue;
        const int slot=survivors+(note==active ? 0 : int(batch.size()));
        ClosedTab tab{note->path,note->guide,slot,note->mode,note->editMode,note->cursor,
                      note->scroll,note->horizontalScroll,note->previewScroll};
        if (note==active) batch.prepend(tab);
        else batch.append(tab);
    }
    for (auto it=batch.crbegin();it!=batch.crend();++it) closedTabs.append(*it);
    if (closedTabs.size()>50) closedTabs.remove(0,closedTabs.size()-50);
    for (int i=int(notes.size())-1;i>=0;--i) {
        const auto note=notes[i];
        if (!ids.contains(note->draftId)) continue;
        if (note==browsingTab.lock()) browsingTab.reset();
        journal.forget(note->draftId);
        if (!note->path.isEmpty()) watcher.removePath(note->path);
        tabStrip->removeDocument(i);
        notes.removeAt(i);
    }
    action["reopenTab"]->setEnabled(!closedTabs.isEmpty());
    if (switching) {
        active.reset();
        if (notes.isEmpty()) {
            newDocument();
            started=false;
        } else switchTab(qMax(0,tabs->currentIndex()));
    } else {
        updateHistory();
        updateTitle();
    }
    for (const auto &note:std::as_const(targets)) note->doc->deleteLater();
    return true;
}

void MainWindow::reopenTab()
{
    while (!closedTabs.isEmpty()) {
        const auto tab=closedTabs.takeLast();
        action["reopenTab"]->setEnabled(!closedTabs.isEmpty());
        if (tab.guide>=0) openGuide(tab.guide);
        else {
            if (!QFileInfo(tab.path).isFile()) continue;
            const auto key=fileIdentity(tab.path);
            if (std::any_of(notes.cbegin(),notes.cend(),[&](const NotePtr &note){
                return fileIdentity(note->path)==key;
            })) continue;
            if (!openPath(tab.path,tab.mode==Preview)) return;
        }
        if (!active->previewOnly && tab.editMode!=Preview) {
            active->editMode=tab.editMode;
            if (tab.mode!=view) switchView(View(tab.mode));
            QScopedValueRollback guard(scrolling,true);
            auto cursor=editor->textCursor();
            cursor.setPosition(qBound(0,tab.cursor,active->doc->characterCount()-1));
            editor->setTextCursor(cursor);
            editor->verticalScrollBar()->setValue(tab.scroll);
            editor->horizontalScrollBar()->setValue(tab.horizontalScroll);
            if (view==Split || view==Preview) preview->verticalScrollBar()->setValue(tab.previewScroll);
        }
        tabs->moveTab(tabs->currentIndex(),qMin(tab.index,tabs->count()-1));
        tabStrip->arrange(true);
        return;
    }
    notify(tr("没有可重新打开的文件"));
}

void MainWindow::tabMenu(QPoint at)
{
    const int index=tabs->tabAt(at);
    if (index<0 || index>=notes.size()) return;
    const auto keep=notes[index];
    QMenu menu(this);
    menu.setObjectName("tabMenu");
    if (keep==browsingTab.lock()) {
        menu.addAction(tr("保留标签页"),this,[this,keep]{keepTab(notes.indexOf(keep));});
        menu.addSeparator();
    }
    if (keep==active) menu.addAction(action["close"]);
    else menu.addAction(tr("关闭标签页"),this,[this,keep]{closeTab(notes.indexOf(keep));});
    menu.addAction(tr("关闭其他标签页"),this,[this,keep]{
        if (!notes.contains(keep)) return;
        auto others=notes;
        others.removeAll(keep);
        closeNotes(others);
    })->setEnabled(notes.size()>1);
    menu.addAction(tr("关闭左侧标签页"),this,[this,keep]{
        const int pos=notes.indexOf(keep);
        if (pos>0) closeNotes(notes.mid(0,pos));
    })->setEnabled(index>0);
    menu.addAction(tr("关闭右侧标签页"),this,[this,keep]{
        const int pos=notes.indexOf(keep);
        if (pos>=0) closeNotes(notes.mid(pos+1));
    })->setEnabled(index+1<notes.size());
    menu.addSeparator();
    menu.addAction(action["closeSaved"]);
    menu.addAction(action["closeAll"]);
    menu.addSeparator();
    menu.addAction(action["reopenTab"]);
    if (!keep->path.isEmpty()) {
        menu.addSeparator();
        menu.addAction(tr("复制路径"),this,[keep]{
            QApplication::clipboard()->setText(QDir::toNativeSeparators(keep->path));
        });
        menu.addAction(tr("在文件管理器中打开目录"),this,[keep]{
            QDesktopServices::openUrl(QUrl::fromLocalFile(keep->directory()));
        });
    }
    menu.exec(tabs->mapToGlobal(at));
}

} // namespace inkk
