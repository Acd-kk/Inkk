#include "mainwindow.h"
#include "ui/appearance.h"
#include "integrations/desktop.h"
#include "documents/guides.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "ui/dialog.h"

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
#include <QPainter>
#include <QScreen>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QScopedValueRollback>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace inkk {
namespace {
constexpr int Type = Qt::UserRole;
constexpr int Value = Type + 1;
constexpr int Detail = Value + 1;
constexpr int Deferred = Detail + 2;
constexpr int CommandRow = Detail + 1;

// Keep shortcut labels on one right edge, independent of a command's name.
// File results use the same leading column with a second line for context.
class ResultDelegate final : public QStyledItemDelegate
{
public:
    ResultDelegate(const Theme &theme,QObject *parent) : QStyledItemDelegate(parent),colors(theme) {}

    void paint(QPainter *p,const QStyleOptionViewItem &opt,const QModelIndex &index) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const bool active=opt.state.testFlag(QStyle::State_Selected);
        const auto rect=opt.rect.adjusted(0,1,0,-1);
        if (active || opt.state.testFlag(QStyle::State_MouseOver)) {
            p->setPen(Qt::NoPen);
            p->setBrush(active ? colors.tint : colors.hover);
            p->drawRoundedRect(rect,6,6);
        }
        const bool command=index.data(CommandRow).toBool();
        const auto image=qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        if (!command) image.paint(p,rect.left()+10,rect.center().y()-8,17,17);
        auto title=rect.adjusted(command ? 12 : 37,0,-12,0);
        auto sub=title;
        auto small=opt.font;
        small.setPixelSize(qMax(11,small.pixelSize()-2));
        const auto meta=index.data(Detail).toString();
        const QFontMetrics fm(small);
        if (command && !meta.isEmpty()) {
            sub.setLeft(sub.right()-qMin(sub.width()/2,fm.horizontalAdvance(meta)+2));
            title.setRight(sub.left()-14);
        } else if (!command && !meta.isEmpty()) {
            const int top=rect.center().y()-(opt.fontMetrics.height()+fm.height()+2)/2;
            title.setTop(top);
            title.setHeight(opt.fontMetrics.height());
            sub.setTop(title.bottom()+3);
            sub.setHeight(fm.height());
        }
        if (command && !image.isNull()) {
            image.paint(p,title.right()-16,rect.center().y()-8,17,17);
            title.adjust(0,0,-23,0);
        }
        p->setFont(opt.font);
        p->setPen(active ? colors.accent : colors.ink);
        p->drawText(title,Qt::AlignVCenter | Qt::AlignLeft,
                    opt.fontMetrics.elidedText(index.data().toString(),Qt::ElideRight,title.width()));
        p->setFont(small);
        p->setPen(colors.subtle);
        p->drawText(sub,Qt::AlignVCenter | (command ? Qt::AlignRight : Qt::AlignLeft),
                    fm.elidedText(meta,Qt::ElideMiddle,sub.width()));
        p->restore();
    }

private:
    Theme colors;
};

int fuzzyMatch(const QString &title, const QString &pattern)
{
    if (pattern.isEmpty()) return 0;
    const auto exact = title.indexOf(pattern,0,Qt::CaseInsensitive);
    if (exact >= 0) return qMin(90,int(exact));
    int at = 0, score = 110;
    for (const auto ch : pattern) {
        const int found = title.indexOf(ch,at,Qt::CaseInsensitive);
        if (found < 0) return -1;
        score += found - at;
        at = found + 1;
    }
    return score;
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
    if (!watcher.directories().isEmpty()) watcher.removePaths(watcher.directories());
    watcher.addPath(folder);
    workspace.open(folder);
    showSidebar(0,isVisible());
    if (!isVisible()) panelVisible = true;
    if (active && !active->dirty() && active->path.isEmpty() && active->doc->isEmpty())
        active->home = folder;
    fitLayout();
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
    if (const auto it=fileIcons.constFind(int(symbol)); it!=fileIcons.cend()) return *it;
    const auto &t=style.colors;
    auto color=t.subtle;
    if (symbol==Glyph::Word) color=t.dark ? QColor("#8cb7e3") : QColor("#4776a7");
    if (symbol==Glyph::Pdf) color=t.dark ? QColor("#e19b93") : QColor("#b35449");
    if (symbol==Glyph::Table) color=t.dark ? QColor("#83bf9d") : QColor("#3f805f");
    if (symbol==Glyph::Slide) color=t.dark ? QColor("#e8b483") : QColor("#b46e36");
    return *fileIcons.insert(int(symbol),icon(symbol,color,16));
}

QTreeWidgetItem *MainWindow::addWorkspaceItem(QTreeWidgetItem *parent,const QString &path,bool folder,bool deferred)
{
    auto *item = new QTreeWidgetItem;
    item->setText(0,QFileInfo(path).fileName());
    item->setData(0,Type,folder ? "folder" : "file");
    item->setData(0,Value,path);
    item->setIcon(0,fileIcon(path,folder));
    item->setToolTip(0,QDir::toNativeSeparators(path));
    if (deferred) {
        item->setData(0,Deferred,true);
        item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
    }
    if (parent) parent->addChild(item);
    else documents->addTopLevelItem(item);
    treePaths.insert(QDir::cleanPath(path),item);
    return item;
}

void MainWindow::expandFolder(QTreeWidgetItem *item)
{
    if (!item || !item->data(0,Deferred).toBool()) return;
    const QString path=item->data(0,Value).toString();
    const auto revision=treeRevision;
    const bool hidden=settings.value("hidden").toBool();
    item->setData(0,Deferred,false);
    auto *watch=new QFutureWatcher<QFileInfoList>(this);
    connect(watch,&QFutureWatcher<QFileInfoList>::finished,this,[this,watch,path,revision]{
        watch->deleteLater();
        if (treeRevision!=revision) return;
        auto *folder=treePaths.value(path);
        if (!folder) return;
        const auto entries=watch->result();
        for (const auto &fi:entries) {
            auto *child=addWorkspaceItem(folder,fi.absoluteFilePath(),fi.isDir(),fi.isDir());
            if (fi.isDir() && expandedPaths.contains(fi.absoluteFilePath())) child->setExpanded(true);
        }
        folder->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicatorWhenChildless);
        if (active && !active->path.isEmpty() && treePaths.contains(active->path)
            && !documents->hasFocus() && active->path.startsWith(path+"/")) {
            selectDocument(false);
            if (folder->isExpanded()) documents->scrollToItem(treePaths.value(active->path));
        }
    });
    watch->setFuture(QtConcurrent::run([path,hidden]{
        const QFileInfo dir(path);
        if (!dir.isDir() || dir.isSymLink() || dir.isJunction()) return QFileInfoList{};
        const auto flags=QDir::Dirs|QDir::Files|QDir::NoDotAndDotDot|QDir::NoSymLinks|
                         (hidden ? QDir::Hidden : QDir::Filters{});
        auto entries=QDir(path).entryInfoList(flags,QDir::DirsFirst|QDir::Name|QDir::IgnoreCase);
        entries.removeIf([hidden](const QFileInfo &f){
            return f.isSymLink() || f.isJunction() || (!hidden && f.fileName().startsWith('.'));
        });
        return entries;
    }));
}

void MainWindow::populateDocuments()
{
    if (!documents) return;
    const int scroll = documents->verticalScrollBar()->value();
    const auto &library = workspace.library();
    const bool workspaceOpen = !library.root.isEmpty();
    ++treeRevision;
    const bool sameRoot = documents->property("root").toString() == library.root;
    if (!sameRoot) expandedPaths.clear();
    const bool followKeyboard = sameRoot && documents->hasFocus() && documents->currentItem();
    const auto keyboardPath = followKeyboard ? documents->currentItem()->data(0,Value).toString() : QString();
    documents->setProperty("root",library.root);
    const QSignalBlocker guard(documents);
    documents->setUpdatesEnabled(false);
    treePaths.clear();
    documents->clear();
    documents->setRootIsDecorated(!library.folders.isEmpty());
    fileIcons.clear();
    if (workspaceOpen) {
        const QDir dir(library.root);
        QHash<QString,QTreeWidgetItem *> folders;
        auto parentOf = [&](const QString &rel) {
            return folders.value(rel.left(qMax(0,rel.lastIndexOf('/'))));
        };
        for (const auto &rel : library.folders) {
            const auto path = dir.filePath(rel);
            auto *folder = addWorkspaceItem(parentOf(rel),path,true,library.deferredFolders.contains(rel));
            folders.insert(rel,folder);
        }
        for (const auto &rel : library.paths) addWorkspaceItem(parentOf(rel),dir.filePath(rel),false);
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
            if (!treePaths.contains(name) && QFileInfo(name).isFile()) addWorkspaceItem(nullptr,name,false);
    }
    const bool empty = !workspaceOpen && treePaths.isEmpty();
    openFiles->setVisible(empty);
    filesTop->setVisible(!empty);
    documents->setVisible(!empty);
    documents->setToolTip(library.limited ? tr("已达到索引上限，部分文件只按名称搜索。") : QString());
    if (sameRoot) documents->verticalScrollBar()->setValue(scroll);
    if (auto *item = treePaths.value(keyboardPath)) documents->setCurrentItem(item);
    else selectDocument(!sameRoot || expandedPaths.isEmpty());
    documents->setUpdatesEnabled(true);
    action["closeFolder"]->setEnabled(workspaceOpen);
    action["newFolder"]->setEnabled(workspaceOpen || (active && !active->directory().isEmpty()));
    fitLayout();
}

void MainWindow::selectDocument(bool reveal)
{
    QTreeWidgetItem *item = nullptr;
    if (active && !active->path.isEmpty()) {
        const auto path = QDir::cleanPath(active->path);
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
        if (reveal && active && !active->path.isEmpty() && !workspace.path().isEmpty()) {
            const auto root=QDir(workspace.path());
            const auto relative=root.relativeFilePath(QFileInfo(active->path).absolutePath());
            if (relative=="." || relative==".." || relative.startsWith("../") || QDir::isAbsolutePath(relative))
                return;
            QString parent=root.absolutePath();
            bool deferred=false;
            for (const auto &part:relative.split('/')) {
                parent=QDir(parent).filePath(part);
                auto *folder=treePaths.value(parent);
                if (folder && folder->childIndicatorPolicy()==QTreeWidgetItem::ShowIndicator) deferred=true;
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
    documents->setCurrentItem(item);
    if (reveal) documents->scrollToItem(item);
}

void MainWindow::activateItem(QTreeWidgetItem *item, bool read)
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
    else if (openPath(value)) focusWriting();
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
    action["back"]->setEnabled(historyIndex>0);
    action["forward"]->setEnabled(historyIndex+1<history.size());
}

void MainWindow::navigate(int direction)
{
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
    const auto fragment = url.fragment();
    if (!name.isEmpty()) {
        const auto &library = workspace.library();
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
    const auto headings = editor->headings();
    for (int i = 0; i < headings.size(); ++i) {
        if (slug(headings[i].text) == slug(fragment)) {
            if (view != Preview) editor->jumpTo(headings[i].position);
            if (view == Preview || view == Split) preview->scrollToHeading(i);
            return;
        }
    }
    notify(tr("未找到章节 %1").arg(fragment));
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
            item->setData(Detail,desc);
            item->setData(CommandRow,e.action!=nullptr);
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
