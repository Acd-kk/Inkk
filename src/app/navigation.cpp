#include "mainwindow.h"
#include "ui/appearance.h"
#include "integrations/desktop.h"
#include "documents/guides.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "ui/dialog.h"
#include "ui/resultdelegate.h"
#include "ui/workspacetree.h"
#include "ui/workspacebrowser.h"
#include "workspace/notelinks.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QScreen>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QToolButton>
#include <QScopedValueRollback>
#include <QUrl>
#include <QVBoxLayout>

namespace inkk {
namespace {
constexpr int Type = Qt::UserRole;
constexpr int Value = Type + 1;
constexpr int FolderStatus = Qt::UserRole+4;
enum ListingStatus { Loaded, Deferred, Loading };

// Making a hidden child current causes QTreeView to scroll to it and
// expand its parents. A refresh must respect the user's collapsed folders.
QTreeWidgetItem *visibleAncestor(QTreeWidgetItem *item)
{
    for (auto *parent=item->parent();parent;parent=parent->parent())
        if (!parent->isExpanded()) item=parent;
    return item;
}
} // namespace

void MainWindow::openFolder(const QString &path)
{
    auto folder = path;
    if (folder.isEmpty()) folder = QFileDialog::getExistingDirectory(this,tr("打开工作区"),workspace.path());
    if (folder.isEmpty()) return;
    if (!QFileInfo(folder).isDir()) {
        Dialog::message(this,tr("无法打开"),tr("找不到文件夹 %1").arg(folder));
        return;
    }
    folder = QFileInfo(folder).absoluteFilePath();
    auto recent = settings.value("recentFolders").toStringList();
    recent.removeAll(folder);
    recent.prepend(folder);
    settings.setValue("recentFolders",recent.mid(0,20));
    const bool changed=workspace.path()!=folder;
    const bool overview=browsing() || (pristineLanding() && active->doc->isEmpty() &&
                                      settings.value("overviewOnOpen",true).toBool());
    if (changed) browser->reset();
    workspace.open(folder);
    showSidebar(0,isVisible());
    if (!isVisible()) panelVisible = true;
    if (active && !active->dirty() && active->path.isEmpty() && active->doc->isEmpty())
        active->home = folder;
    fitLayout();
    if (overview) browseFolder(folder);
}

QIcon MainWindow::fileIcon(const QString &path,bool folder)
{
    const auto suffix = QFileInfo(path).suffix().toLower();
    static const QHash<QString,Glyph> glyphs{
        {"doc",Glyph::Word},{"docx",Glyph::Word},{"docm",Glyph::Word},{"odt",Glyph::Word},{"rtf",Glyph::Word},
        {"pdf",Glyph::Pdf},{"xlsx",Glyph::Table},{"xls",Glyph::Table},{"ods",Glyph::Table},
        {"tsv",Glyph::Table},{"csv",Glyph::Table},{"pptx",Glyph::Slide},{"ppt",Glyph::Slide},{"odp",Glyph::Slide},
        {"zip",Glyph::Archive},{"tar",Glyph::Archive},{"rar",Glyph::Archive},{"7z",Glyph::Archive},{"gz",Glyph::Archive},
        {"png",Glyph::Image},{"jpg",Glyph::Image},{"jpeg",Glyph::Image},{"svg",Glyph::Image},
        {"gif",Glyph::Image},{"webp",Glyph::Image},{"bmp",Glyph::Image},{"ico",Glyph::Image},
        {"tiff",Glyph::Image},{"tif",Glyph::Image},{"exe",Glyph::File},{"dll",Glyph::File},{"bin",Glyph::File}
    };
    const auto symbol = folder ? Glyph::Folder : glyphs.value(suffix,
        textLanguage(path)=="plaintext" ? Glyph::Document : Glyph::Code);
    const auto tone=folder ? folderTone(QFileInfo(path).fileName()) : QColor{};
    const int key=folder ? int(tone.rgb()) : int(symbol);
    if (const auto it=fileIcons.constFind(key); it!=fileIcons.cend()) return *it;
    const auto &t=style.colors;
    auto color=t.subtle;
    if (symbol==Glyph::Document) color=t.mix(t.subtle,t.accent,.36);
    if (symbol==Glyph::Image) color=t.dark ? QColor("#bca7cf") : QColor("#86669b");
    if (symbol==Glyph::Code) color=t.dark ? QColor("#a2bbd1") : QColor("#526f88");
    if (symbol==Glyph::Word) color=t.dark ? QColor("#8cb7e3") : QColor("#4776a7");
    if (symbol==Glyph::Pdf) color=t.dark ? QColor("#e19b93") : QColor("#b35449");
    if (symbol==Glyph::Table) color=t.dark ? QColor("#83bf9d") : QColor("#3f805f");
    if (symbol==Glyph::Slide) color=t.dark ? QColor("#e8b483") : QColor("#b46e36");
    return *fileIcons.insert(key,folder ? folderIcon(t,tone,18) : icon(symbol,color,17,t.accent));
}

QTreeWidgetItem *MainWindow::makeWorkspaceItem(const QString &path,bool folder,bool deferred)
{
    auto *item = new QTreeWidgetItem;
    item->setText(0,QFileInfo(path).fileName());
    item->setData(0,Type,folder ? "folder" : "file");
    item->setData(0,Value,path);
    item->setIcon(0,fileIcon(path,folder));
    if (pins.contains(path)) item->setData(0,WorkspaceTree::Pinned,true);
    item->setToolTip(0,QDir::toNativeSeparators(path));
    if (folder) item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
    if (deferred) item->setData(0,FolderStatus,Deferred);
    treePaths.insert(QDir::cleanPath(path),item);
    return item;
}

void MainWindow::expandFolder(QTreeWidgetItem *item)
{
    if (!item || item->data(0,FolderStatus).toInt()!=Deferred) return;
    const QString path=item->data(0,Value).toString();
    const auto revision=treeRevision;
    const bool hidden=settings.value("hidden").toBool();
    item->setData(0,FolderStatus,Loading);
    auto *watch=new QFutureWatcher<QFileInfoList>(this);
    connect(watch,&QFutureWatcher<QFileInfoList>::finished,this,[this,watch,path,revision]{
        watch->deleteLater();
        appendFolderEntries(path,revision,watch->result(),0);
    });
    watch->setFuture(QtConcurrent::run([path,hidden,pinned=pins]{
        const QFileInfo dir(path);
        if (!dir.isDir() || dir.isSymLink() || dir.isJunction()) return QFileInfoList{};
        return folderEntries(path,hidden,pinned);
    }));
}

void MainWindow::appendFolderEntries(const QString &path,int revision,const QFileInfoList &entries,qsizetype first)
{
    // Each queued batch resolves the parent again: refreshing or switching
    // workspaces invalidates both the old tree items and the pending load.
    if (treeRevision!=revision) return;
    auto *folder=treePaths.value(path);
    if (!folder) return;
    const auto end=qMin(first+512,entries.size());
    if (!first && end<entries.size()) treePaths.reserve(treePaths.size()+entries.size());
    QList<QTreeWidgetItem *> children, reopen;
    children.reserve(end-first);
    for (auto i=first;i<end;++i) {
        const auto &fi=entries.at(i);
        const auto name=fi.absoluteFilePath();
        auto *child=makeWorkspaceItem(name,fi.isDir(),fi.isDir());
        children.append(child);
        if (fi.isDir() && expandedPaths.contains(name)) reopen.append(child);
    }
    folder->addChildren(children);
    for (auto *child:std::as_const(reopen)) child->setExpanded(true);
    if (end<entries.size()) {
        QTimer::singleShot(0,this,[this,path,revision,entries,end]{
            appendFolderEntries(path,revision,entries,end);
        });
        return;
    }
    folder->setData(0,FolderStatus,Loaded);
    const auto current=browsing() ? browser->directory() : active ? active->path : QString{};
    if (documents->hasFocus() || !current.startsWith(path+"/")) return;
    if (auto *target=treePaths.value(current);target && visibleAncestor(target)==target) {
        selectDocument(false);
        documents->scrollToItem(target);
    }
}

void MainWindow::populateDocuments()
{
    if (!documents) return;
    const auto &library = workspace.library();
    const bool sameRoot = documents->property("root").toString() == library.root;
    if (sameRoot && documents->deferRefresh()) return;
    const int scroll = documents->verticalScrollBar()->value();
    const bool workspaceOpen = !library.root.isEmpty();
    const auto saved=settings.value("workspacePins").toStringList();
    pins=workspaceOpen ? QSet<QString>(saved.begin(),saved.end()) : QSet<QString>{};
    ++treeRevision;
    const bool firstListing = !sameRoot || treePaths.isEmpty();
    if (!sameRoot) expandedPaths.clear();
    const bool followKeyboard = sameRoot && documents->hasFocus() && documents->currentItem();
    const auto keyboardPath = followKeyboard ? documents->currentItem()->data(0,Value).toString() : QString();
    documents->setProperty("root",library.root);
    const QSignalBlocker guard(documents);
    documents->setUpdatesEnabled(false);
    treePaths.clear();
    documents->clear();
    documents->setRootIsDecorated(!library.folders.isEmpty());
    if (workspaceOpen) {
        const QDir dir(library.root);
        QHash<QString,QTreeWidgetItem *> folders;
        QHash<QTreeWidgetItem *,int> firstFree;
        QList<QTreeWidgetItem *> roots;
        auto append = [&](const QString &rel,bool folder) {
            auto *item=makeWorkspaceItem(dir.filePath(rel),folder,folder && library.deferredFolders.contains(rel));
            const auto slash=rel.lastIndexOf('/');
            auto *parent=slash<0 ? nullptr : folders.value(rel.left(slash));
            if (item->data(0,WorkspaceTree::Pinned).toBool()) {
                const int pos=firstFree[parent]++;
                if (parent) parent->insertChild(pos,item);
                else roots.insert(pos,item);
            } else if (parent) parent->addChild(item);
            else roots.append(item);
            if (folder) folders.insert(rel,item);
        };
        // Build detached branches, then attach the complete listing in one model update.
        treePaths.reserve(library.folders.size()+library.paths.size());
        for (const auto &rel : library.folders) append(rel,true);
        for (const auto &rel : library.paths) append(rel,false);
        documents->addTopLevelItems(roots);
        for (auto it = folders.cbegin(); it != folders.cend(); ++it) {
            if (!expandedPaths.contains(dir.filePath(it.key()))) continue;
            it.value()->setExpanded(true);
            expandFolder(it.value());
        }
    } else {
        // A tab is the only representation of an untitled buffer. The sidebar
        // lists actual files, never a second copy of the open tabs or guides.
        const auto recent = settings.value("recent").toStringList();
        for (const auto &name : recent)
            if (!treePaths.contains(name) && QFileInfo(name).isFile())
                documents->addTopLevelItem(makeWorkspaceItem(name,false));
    }
    const bool empty = !workspaceOpen && treePaths.isEmpty();
    openFiles->setVisible(empty);
    filesTop->setVisible(!empty && fileSection->isChecked());
    sideTitle->setVisible(filesTop->isHidden());
    documents->setVisible(!empty);
    documents->setToolTip(library.limited ? tr("已达到索引上限，部分文件只按名称搜索。") : QString());
    if (sameRoot) documents->verticalScrollBar()->setValue(scroll);
    if (auto *item = treePaths.value(keyboardPath)) documents->setCurrentItem(visibleAncestor(item));
    else selectDocument(firstListing);
    documents->setUpdatesEnabled(true);
    action["closeFolder"]->setEnabled(workspaceOpen);
    action["browse"]->setEnabled(workspaceOpen);
    action["newFolder"]->setEnabled(workspaceOpen || (active && !active->directory().isEmpty()));
    fitLayout();
}

void MainWindow::selectDocument(bool reveal)
{
    QTreeWidgetItem *item = nullptr;
    const auto target=browsing() ? browser->directory() : active ? active->path : QString{};
    if (!target.isEmpty()) {
        const auto path = QDir::cleanPath(target);
        item = treePaths.value(path);
#ifdef Q_OS_WIN
        if (!item) {
            for (auto it = treePaths.cbegin(); it != treePaths.cend(); ++it) {
                if (it.key().compare(path,Qt::CaseInsensitive)==0) { item=it.value(); break; }
            }
        }
#endif
    }
    if (!item) {
        documents->clearSelection();
        documents->setCurrentItem(nullptr);
        // A path opened through a link, Ctrl+O or session restore may be
        // below a folder that has never been expanded. Load just its branch.
        if (reveal && !target.isEmpty() && !workspace.path().isEmpty()) {
            const auto root=QDir(workspace.path());
            const auto relative=root.relativeFilePath(QFileInfo(target).absolutePath());
            if (relative=="." || relative==".." || relative.startsWith("../") || QDir::isAbsolutePath(relative))
                return;
            QString parent=root.absolutePath();
            bool deferred=false;
            for (const auto &part:relative.split('/')) {
                parent=QDir(parent).filePath(part);
                auto *folder=treePaths.value(parent);
                if (folder && folder->data(0,FolderStatus).toInt()!=Loaded) deferred=true;
                if (!folder && !deferred) break;
                expandedPaths.insert(parent);
                if (folder) {
                    folder->setExpanded(true);
                    expandFolder(folder);
                }
            }
        }
        return;
    }
    if (reveal)
        for (auto *parent=item->parent(); parent; parent=parent->parent()) {
            expandedPaths.insert(parent->data(0,Value).toString());
            parent->setExpanded(true);
        }
    documents->setCurrentItem(reveal ? item : visibleAncestor(item));
    if (reveal) documents->scrollToItem(item);
}

void MainWindow::activateItem(QTreeWidgetItem *item, bool read, bool browse)
{
    if (!item) return;
    const auto type = item->data(0,Type).toString();
    const auto value = item->data(0,Value).toString();
    if (type == "folder") {
        item->setExpanded(!item->isExpanded());
        return;
    }
    if (type != "file") return;
    if (read) desktop->showPreview(value,style);
    else if (openPath(value,false,browse && !workspace.path().isEmpty() &&
                               settings.value("reuseTab",true).toBool())) focusWriting();
}

void MainWindow::jumpHeading(int row)
{
    if (refreshTimer.isActive()) refreshDocument();
    if (row<0 || row>=headingOffsets.size()) return;
    const int pos = headingOffsets.at(row);
    QScopedValueRollback guard(scrolling,true);
    if (view != Preview) editor->jumpTo(pos);
    if (view == Preview || view == Split) preview->scrollToHeading(row);
    outline->setCurrentRow(row);
    focusWriting();
}

void MainWindow::updateHistory()
{
    // Keep stable buffer IDs so reordering, renaming and saving do not break navigation.
    QSet<QString> open;
    for (const auto &note : std::as_const(notes)) open.insert(note->draftId);
    for (int i=history.size()-1; i>=0; --i) {
        if (open.contains(history[i])) continue;
        history.removeAt(i);
        if (i<=historyIndex) --historyIndex;
    }
    for (int i=history.size()-1; i>0; --i) {
        if (history[i]!=history[i-1]) continue;
        history.removeAt(i);
        if (i<=historyIndex) --historyIndex;
    }
    if (!navigating && active && history.value(historyIndex)!=active->draftId) {
        history.resize(historyIndex+1);
        history.append(active->draftId);
        if (history.size()>100) history.removeFirst();
        historyIndex=history.size()-1;
    }
    action["back"]->setEnabled(browsing() ? browser->canNavigate(-1) : historyIndex>0);
    action["forward"]->setEnabled(browsing() ? browser->canNavigate(1) : historyIndex+1<history.size());
}

void MainWindow::navigate(int direction)
{
    if (browsing()) {
        browser->navigate(direction);
        return;
    }
    const int next = historyIndex+direction;
    if (next<0 || next>=history.size()) return;
    for (int i=0; i<notes.size(); ++i) {
        if (notes[i]->draftId != history[next]) continue;
        QScopedValueRollback guard(navigating,true);
        historyIndex = next;
        switchTab(i);
        focusWriting();
        break;
    }
}

void MainWindow::treeContextMenu(QPoint point)
{
    auto *item = documents->itemAt(point);
    QMenu menu(this);
    QString path;
    if (item) {
        const auto type = item->data(0,Type).toString();
        const auto value = item->data(0,Value).toString();
        if (type == "folder" || type == "file") path = value;
        for (const auto &n : notes) {
            if (fileIdentity(n->path) == fileIdentity(path)) {
                menu.addAction(tr("关闭标签页"),this,[this,n]{closeTab(notes.indexOf(n));});
                break;
            }
        }
        if (type == "file")
            menu.addAction(tr("快速预览"),this,[this,path]{desktop->showPreview(path,style);});
        if (type == "folder")
            menu.addAction(tr("文件夹概览"),this,[this,path]{browseFolder(path);});
        addPinAction(menu,path);
    }
    if (!path.isEmpty()) addFileActions(menu,path);
    else if (!item && !workspace.path().isEmpty()) addFileActions(menu,workspace.path());
    menu.addAction(action["folder"]);
    menu.addAction(action["refresh"]);
    menu.addAction(action["hidden"]);
    menu.exec(documents->viewport()->mapToGlobal(point));
}

void MainWindow::openLink(const QString &target)
{
    if (target.isEmpty()) return;
    if (target.startsWith("#^")) {
        const auto &model=editor->manuscript();
        for (const auto &b : model.blocks)
            if (b.kind==Kind::Footnote && b.info==target.mid(2)) {
                editor->jumpTo(model.start(b));
                return;
            }
        notify(tr("未找到对应脚注"));
        return;
    }
    const auto url = QUrl(target);
    if ((url.scheme() == "https" || url.scheme() == "http") && !url.host().isEmpty()) {
        QDesktopServices::openUrl(url);
        return;
    }
    if (!url.scheme().isEmpty() || target.startsWith("//") || target.startsWith("\\\\")) {
        notify(tr("不支持此链接类型"));
        return;
    }
    const auto name = QUrl::fromPercentEncoding(target.section('#',0,0).toUtf8());
    const auto fragment = url.fragment(QUrl::FullyDecoded);
    if (!name.isEmpty()) {
        const auto library = navigationLibrary();
        const int index = library.resolve(active->path,target);
        const auto root = active->directory();
        QString file;
        if (index >= 0) file = library.files[index].path;
        else if (!root.isEmpty() && !QDir::isAbsolutePath(name)) {
            file = QDir::cleanPath(QDir(root).filePath(name));
            if (!QFileInfo::exists(file) && QFileInfo::exists(file+".md")) file += ".md";
        }
        if (!QFileInfo(file).isFile()) {
            notify(tr("未找到文档 %1").arg(name));
            return;
        }
        if (!openPath(file,view == Preview)) return;
    }
    if (fragment.isEmpty()) return;
    const int index = headingIndex(editor->headings(),fragment);
    if (index<0) notify(tr("未找到章节 %1").arg(fragment));
    else jumpHeading(index);
}

void MainWindow::paletteDialog(bool commandMode, bool fullText)
{
    struct Choice {
        QString title, detail, path, text;
        int tab = -1;
        QAction *action = nullptr;
    };
    QList<Choice> pool;
    if (!commandMode) {
        QSet<QString> seen;
        for (int i = 0; i < notes.size(); ++i) {
            const auto &n = notes[i];
            auto info=tr("已打开");
            if (!n->path.isEmpty()) info+="  ·  "+QDir::toNativeSeparators(QFileInfo(n->path).absolutePath());
            pool.append({n->title(),info,n->path,fullText ? n->text() : QString(),i});
            seen.insert(n->path);
        }
        for (const auto &entry : workspace.library().files) {
            if (seen.contains(entry.path)) continue;
            seen.insert(entry.path);
            pool.append({entry.title,entry.relative,entry.path,entry.text});
        }
        if (!fullText && !workspace.path().isEmpty()) {
            const QDir root(workspace.path());
            for (QTreeWidgetItemIterator it(documents); *it; ++it) {
                if ((*it)->data(0,Type)!="file") continue;
                const auto path=(*it)->data(0,Value).toString();
                if (seen.contains(path)) continue;
                seen.insert(path);
                pool.append({(*it)->text(0),root.relativeFilePath(path),path,{}});
            }
        }
        const auto recent = settings.value("recent").toStringList();
        if (!fullText) for (const auto &path : recent)
            if (!seen.contains(path)) pool.append({QFileInfo(path).fileName(),path,path,{}});
    }
    if (!fullText) {
        for (auto *a : commands) {
            if (!a->isEnabled() || a->property("key").toString()=="palette" ||
                a->property("key").toString()=="quick") continue;
            pool.append({a->text(),a->shortcut().toString(QKeySequence::NativeText),
                a->property("key").toString(),{},-1,a});
        }
    }
    Dialog box(this,action[commandMode ? "palette" : fullText ? "fullSearch" : "quick"]->text(),Dialog::Popover);
    box.setObjectName("commandPalette");
    auto *col=box.column();
    col->setSpacing(9);
    auto *query = new QLineEdit;
    query->setObjectName("commandSearch");
    query->setClearButtonEnabled(true);
    query->setMinimumHeight(30);
    query->setPlaceholderText(commandMode ? tr("搜索命令或快捷键") : fullText ?
        tr("搜索工作区正文") : tr("搜索文件或命令，输入 > 只看命令"));
    auto *results = new QListWidget;
    results->setObjectName("commandResults");
    results->setItemDelegate(new ResultDelegate(style.colors,results));
    results->setAccessibleName(box.windowTitle());
    results->setMouseTracking(true);
    results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    results->setFocusPolicy(Qt::NoFocus);
    results->setTextElideMode(Qt::ElideMiddle);
    results->setSpacing(0);
    results->viewport()->setCursor(Qt::PointingHandCursor);
    auto *hint = new QLabel;
    hint->setObjectName("status");
    col->addWidget(query);
    col->addWidget(results,1);
    col->addWidget(hint);
    auto refresh = [&] {
        struct Match { int id,score,pos; };
        QList<Match> matches;
        auto pattern = query->text().trimmed();
        const bool commandFilter=!fullText && pattern.startsWith('>');
        if (commandFilter) pattern=pattern.mid(1).trimmed();
        for (int i = 0; i < pool.size(); ++i) {
            const auto &e = pool[i];
            if (commandFilter && !e.action) continue;
            if (fullText && !pattern.isEmpty()) {
                int start = 0, found = 0;
                while ((start = e.text.indexOf(pattern,start,Qt::CaseInsensitive)) >= 0) {
                    matches.append({i,i,start});
                    start += pattern.length();
                    if (++found == 100 || matches.size() == 1000) break;
                }
                if (matches.size() >= 1000) break;
            } else {
                int score = fuzzyMatch(e.title+" "+e.detail+" "+e.path,pattern);
                if (score >= 0) matches.append({i,score,-1});
            }
        }
        std::stable_sort(matches.begin(),matches.end(),[](const Match &a,const Match &b){return a.score<b.score;});
        results->clear();
        const auto check = icon(Glyph::Check,style.colors.accent,17);
        for (const auto &m : matches.mid(0,250)) {
            const auto &e = pool[m.id];
            const auto desc = m.pos < 0 ? e.detail : e.text.mid(qMax(0,m.pos-14),70).simplified();
            auto *item = new QListWidgetItem(e.action ? e.action->isChecked() ? check : QIcon() : fileIcon(e.path),e.title,results);
            item->setData(Type,m.id);
            item->setData(Value,m.pos);
            item->setData(ResultDelegate::Detail,desc);
            item->setData(ResultDelegate::CommandRow,e.action!=nullptr);
            item->setData(Qt::AccessibleTextRole,e.title+" "+desc);
            const int line=results->fontMetrics().height();
            item->setSizeHint({0,e.action ? qMax(35,line+13) : qMax(52,2*line+12)});
            item->setToolTip(e.action ? e.title : e.path);
        }
        if (results->count()) results->setCurrentRow(0);
        hint->setText(matches.isEmpty() ? tr("没有匹配结果") :
            tr("  %1 项    ↑ ↓ 选择    Enter 打开    Esc 取消").arg(matches.size()));
    };
    QTimer debounce;
    debounce.setSingleShot(true);
    connect(&debounce,&QTimer::timeout,&box,refresh);
    connect(query,&QLineEdit::textChanged,&box,[&]{
        if (fullText && pool.size()>200) debounce.start(85);
        else refresh();
    });
    connect(query,&QLineEdit::returnPressed,&box,[&]{
        if (debounce.isActive()) refresh();
        if (results->currentItem()) box.accept();
    });
    connect(results,&QListWidget::itemClicked,&box,&QDialog::accept);
    for (auto key : {Qt::Key_Up,Qt::Key_Down})
        new QShortcut(key,&box,[&,key]{
            const int count = results->count();
            if (count) results->setCurrentRow((results->currentRow()+(key == Qt::Key_Up ? -1 : 1)+count)%count);
        });
    refresh();
    box.setPanelSize({qMin(630,width()-70),qMin(height()-115,485)},results);
    const auto area=screen()->availableGeometry();
    const auto at=mapToGlobal(QPoint((width()-box.width())/2,qMin(height()/6,95)-Dialog::Shadow));
    box.move(qBound(area.left(),at.x(),qMax(area.left(),area.right()+1-box.width())),
             qBound(area.top(),at.y(),qMax(area.top(),area.bottom()+1-box.height())));
    query->setFocus();
    if (box.exec() != QDialog::Accepted || !results->currentItem()) return;
    const auto *item = results->currentItem();
    const auto choice = pool[item->data(Type).toInt()];
    const int pos = item->data(Value).toInt();
    if (choice.action) {
        choice.action->trigger();
        return;
    }
    if (choice.tab >= 0) switchTab(choice.tab);
    else if (!openPath(choice.path)) return;
    if (pos >= 0 && active && !active->previewOnly) {
        if (view == Preview) switchView(View(active->editMode));
        editor->jumpTo(pos);
        auto c = editor->textCursor();
        c.setPosition(qMin(editor->document()->characterCount()-1,pos+int(query->text().trimmed().size())),
                      QTextCursor::KeepAnchor);
        editor->setTextCursor(c);
    }
}
} // namespace inkk
