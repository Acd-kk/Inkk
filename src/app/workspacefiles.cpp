#include "mainwindow.h"
#include "editor/markdowneditor.h"
#include "ui/dialog.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QMenu>
#include <QRegularExpression>
#include <QUrl>

namespace inkk {
namespace {
bool inside(const QString &path,const QString &root)
{
    if (root.isEmpty() || path.isEmpty()) return false;
#ifdef Q_OS_WIN
    constexpr auto sensitivity=Qt::CaseInsensitive;
#else
    constexpr auto sensitivity=Qt::CaseSensitive;
#endif
    return !root.compare(path,sensitivity) || path.startsWith(root+'/',sensitivity);
}

bool validName(const QString &s)
{
    static const QRegularExpression bad(R"re([\\/:*?"<>|\x00-\x1f])re");
    static const QRegularExpression device(R"(^(con|nul|prn|aux|com\d|lpt\d)(\.|$))",
                                             QRegularExpression::CaseInsensitiveOption);
    return !s.isEmpty() && !s.endsWith('.') && !bad.match(s).hasMatch() && !device.match(s).hasMatch();
}
// Keep a rejected name editable. Selecting the stem avoids changing a
// Markdown extension when the user starts typing immediately after F2.
template<typename Commit>
bool requestName(QWidget *owner,const QString &title,const QString &label,const QString &action,
                 const QString &initial,int selection,Commit commit)
{
    Dialog box(owner,title,Dialog::Prompt);
    box.setObjectName("nameDialog");
    auto *name=new QLineEdit(initial);
    name->setObjectName("entryName");
    name->setPlaceholderText(label);
    name->setAccessibleName(label);
    name->setMinimumHeight(34);
    box.column()->addWidget(name);
    box.addButton(Dialog::Cancel);
    auto *submit=box.addButton(Dialog::Primary,action);
    auto update=[&] {
        const auto text=name->text().trimmed();
        submit->setEnabled(!text.isEmpty() && text!=initial);
        box.setError({});
    };
    update();
    QObject::connect(name,&QLineEdit::textChanged,&box,update);
    QObject::connect(submit,&QPushButton::clicked,&box,[&]{
        const auto value=name->text().trimmed();
        const QString problem=validName(value) ? commit(value)
            : MainWindow::tr("名称不能包含路径分隔符、保留字符或末尾的句点。");
        if (problem.isEmpty()) box.accept();
        else {
            box.setError(problem);
            name->setFocus();
        }
    });
    name->setFocus();
    if (selection>0) name->setSelection(0,selection);
    return box.exec()==QDialog::Accepted;
}
} // namespace

void MainWindow::watchFolders()
{
    const auto &library=workspace.library();
    QStringList wanted;
    if (!library.root.isEmpty()) {
        wanted<<library.root;
        const QDir dir(library.root);
        for (const auto &sub:library.folders.mid(0,192)) wanted<<dir.filePath(sub);
    }
    QStringList extra;
    for (const auto &path:watcher.directories())
        if (!wanted.removeOne(path)) extra<<path;
    if (!extra.isEmpty()) watcher.removePaths(extra);
    if (!wanted.isEmpty()) watcher.addPaths(wanted);
}

void MainWindow::addFileActions(QMenu &menu,const QString &path)
{
    const QFileInfo info(path);
    const auto folder=info.isDir()?path:info.absolutePath();
    menu.addAction(tr("在这里新建文档"),this,[this,folder]{newDocument(folder);});
    menu.addAction(tr("新建文件夹…"),this,[this,folder]{createFolder(folder);});
    menu.addAction(tr("在文件管理器中打开目录"),this,[folder]{QDesktopServices::openUrl(QUrl::fromLocalFile(folder));});
    menu.addAction(tr("复制路径"),this,[path]{QApplication::clipboard()->setText(QDir::toNativeSeparators(path));});
    if (info.isDir() && fileIdentity(workspace.path())==fileIdentity(path)) {
        menu.addAction(action["closeFolder"]);
    } else if (info.exists() && !info.isSymLink() && !info.isJunction() && !info.isRoot()) {
        menu.addSeparator();
        menu.addAction(tr("重命名…"),this,[this,path]{renameEntry(path);});
        menu.addAction(tr("移到回收站…"),this,[this,path]{trashEntry(path);});
    }
    menu.addSeparator();
}

void MainWindow::createFolder(const QString &directory)
{
    if (requestName(this,tr("新建文件夹"),tr("文件夹名称"),tr("创建"),{},0,
        [&](const QString &name) -> QString {
            const QDir folder(directory);
            if (folder.exists(name)) return tr("此位置已有同名文件或文件夹。");
            if (!folder.mkdir(name)) return tr("无法创建文件夹，请检查写入权限。");
            return {};
        })) workspace.refresh();
}

void MainWindow::renameEntry(const QString &source)
{
    editor->finishCell();
    const QFileInfo info(source);
    if (!info.exists() || info.isRoot() || info.isSymLink() || info.isJunction()) return;
    const auto current=info.fileName();
    const auto stem=info.completeBaseName();
    QString target;
    const bool renamed=requestName(this,tr("重命名"),tr("新名称"),tr("重命名"),current,
        info.isFile() && !stem.isEmpty() ? stem.size() : current.size(),[&](QString name) -> QString {
            if (info.isFile() && QFileInfo(name).suffix().isEmpty() && !info.suffix().isEmpty())
                name+="."+info.suffix();
            target=info.absoluteDir().filePath(name);
            if (name==current) return {};
            if (QFileInfo::exists(target) || QFileInfo(target).isSymLink())
                return tr("此位置已有同名文件或文件夹。");
            if (!info.absoluteDir().rename(current,name)) return tr("无法重命名，请检查写入权限。");
            return {};
        });
    if (!renamed || target.isEmpty() || target==info.absoluteFilePath()) return;
    // The caller may have passed the current note's path by reference.
    remapPaths(info.absoluteFilePath(),target);
    checkpoint();
    workspace.refresh();
}

void MainWindow::trashEntry(const QString &source)
{
    editor->finishCell();
    const QFileInfo info(source);
    if (!info.exists() || info.isRoot() || info.isSymLink() || info.isJunction()
        || fileIdentity(workspace.path())==fileIdentity(source)) return;
    const auto title=tr("移到回收站");
    QList<NotePtr> affected;
    for (const auto &note:std::as_const(notes)) {
        if (!inside(note->path,source)) continue;
        if (note->dirty() || note->conflict ||
            (!note->previewOnly && changedOnDisk(note->path,note->file.digest))) {
            Dialog::message(this,title,tr("请先保存或关闭「%1」再继续。").arg(note->title()));
            return;
        }
        affected<<note;
    }
    if (!Dialog::confirm(this,info.isDir() ? tr("将文件夹及其全部内容移到回收站？")
                                           : tr("将文件移到回收站？"),
                         QDir::toNativeSeparators(source),title)) return;
    if (!QFile::moveToTrash(source)) {
        Dialog::message(this,title,tr("移动失败。请在文件管理器中检查该项目。"));
        return;
    }
    for (const auto &note:affected) closeTab(notes.indexOf(note));
    remapPaths(source,{});
    workspace.refresh();
}

void MainWindow::remapPaths(const QString &from,const QString &to)
{
    const auto replace=[&](const QString &path) {
        if (!inside(path,from)) return path;
        return to.isEmpty()?QString():to+path.mid(from.size());
    };
    for (const auto &note:std::as_const(notes)) {
        note->home=replace(note->home);
        if (inside(note->path,from)) {
            if (watcher.files().contains(note->path)) watcher.removePath(note->path);
            const bool wasMarkdown=note->markdown();
            note->path=replace(note->path);
            if (!note->path.isEmpty() && wasMarkdown!=note->markdown()) resetFileView(*note);
            if (!note->path.isEmpty()) watcher.addPath(note->path);
            note->lastDraftRevision=-1;
        }
    }
    for (const auto *key:{"recent","recentFolders","session/paths"}) {
        auto names=settings.value(key).toStringList();
        for (auto &path:names) path=replace(path);
        names.removeAll(QString());
        names.removeDuplicates();
        settings.setValue(key,names);
    }
    for (const auto *key:{"session/front","session/folder"})
        if (settings.contains(key)) settings.setValue(key,replace(settings.value(key).toString()));
    auto positions=settings.value("positions").toMap();
    for (const auto &key:positions.keys()) {
        if (!inside(key,from)) continue;
        auto pos=positions.take(key);
        if (!to.isEmpty()) positions.insert(fileIdentity(replace(key)),pos);
    }
    settings.setValue("positions",positions);
    populateDocuments();
    configureEditor();
    updateAssistant();
    updateTitle();
    refreshDocument();
}
} // namespace inkk
