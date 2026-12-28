#include "mainwindow.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "ui/documenttabs.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QMenu>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QTabBar>
#include <QUrl>
#include <algorithm>

namespace inkk {

QHash<QString,QString> MainWindow::tabFolders() const
{
    // Only duplicate names need labels. Include as few parent directories
    // as possible to distinguish e.g. app/src/index.ts and web/src/index.ts.
    QHash<QString,QStringList> groups;
    for (const auto &note:notes)
        if (!note->path.isEmpty()) groups[note->title()].append(note->directory());
    QHash<QString,QString> labels;
    for (const auto &note:notes) {
        if (note->path.isEmpty()) continue;
        const auto &dirs=groups.constFind(note->title()).value();
        if (dirs.size()<2) continue;
        const auto dir=note->directory();
        int from=dir.lastIndexOf('/');
        while (from>=0) {
            const auto suffix=dir.mid(from);
            if (std::none_of(dirs.cbegin(),dirs.cend(),[&](const QString &other){
                return dir!=other && other.endsWith(suffix,pathCase);
            })) break;
            from=from ? dir.lastIndexOf('/',from-1) : -1;
        }
        auto shortName=dir.mid(from+1);
        if (shortName.isEmpty()) shortName=dir;
        labels.insert(note->draftId,QDir::toNativeSeparators(shortName));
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
    QList<NotePtr> saved;
    for (const auto &note:std::as_const(notes))
        if (!note->path.isEmpty() && !note->dirty() && !note->conflict) saved.append(note);
    closeNotes(saved);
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
