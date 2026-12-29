#include "workspacewatcher.h"
#include "workspaceindex.h"

#include <QDir>
#include <utility>
#ifdef Q_OS_WIN
#include <QWinEventNotifier>
#include <qt_windows.h>
#include <array>
#endif

namespace inkk {

namespace {
void syncFiles(QFileSystemWatcher &watcher,QSet<QString> wanted)
{
    QStringList stale;
    for (const auto &path:watcher.files())
        if (!wanted.remove(path)) stale.append(path);
    if (!stale.isEmpty()) watcher.removePaths(stale);
    if (!wanted.isEmpty()) watcher.addPaths(wanted.values());
}
}

#ifdef Q_OS_WIN
// A directory handle in a *descendant* prevents Windows from moving the
// parent, even with FILE_SHARE_DELETE. Watch the workspace through one
// recursive root handle, including files open several levels down.
class WorkspaceWatcher::Tree
{
public:
    Tree(WorkspaceWatcher &owner,const QString &path) : owner(owner),root(path)
    {
        const auto native=QDir::toNativeSeparators(path).toStdWString();
        directory=CreateFileW(native.c_str(),FILE_LIST_DIRECTORY,
                              FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,nullptr);
        if (directory==INVALID_HANDLE_VALUE) return;
        event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if (!event || !arm()) return;
        notifier.setHandle(event);
        QObject::connect(&notifier,&QWinEventNotifier::activated,&notifier,[this]{changed();});
        notifier.setEnabled(true);
    }
    ~Tree()
    {
        notifier.setEnabled(false);
        if (pending) {
            CancelIoEx(directory,&request);
            DWORD ignored=0;
            GetOverlappedResult(directory,&request,&ignored,TRUE);
        }
        if (event) CloseHandle(event);
        if (directory!=INVALID_HANDLE_VALUE) CloseHandle(directory);
    }
    bool active() const { return pending; }
    bool contains(const QString &file) const
    {
        return file.startsWith(root.endsWith('/') ? root : root+'/',Qt::CaseInsensitive);
    }
    WorkspaceWatcher &owner;
    const QString root;
    QHash<QString,QString> visible,indexed;

private:
    bool arm()
    {
        ResetEvent(event);
        request={};
        request.hEvent=event;
        pending=ReadDirectoryChangesW(directory,buffer.data(),buffer.size(),TRUE,
            FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_DIR_NAME|FILE_NOTIFY_CHANGE_LAST_WRITE|
                FILE_NOTIFY_CHANGE_SIZE,nullptr,&request,nullptr)!=FALSE;
        return pending;
    }

    void changed()
    {
        DWORD size=0;
        if (!GetOverlappedResult(directory,&request,&size,FALSE)) size=0;
        pending=false;
        QSet<QString> files;
        bool relist=!size;
        const QDir base(root);
        for (DWORD pos=0;pos<size;) {
            const auto *item=reinterpret_cast<const FILE_NOTIFY_INFORMATION *>(buffer.data()+pos);
            const auto name=QString::fromWCharArray(item->FileName,item->FileNameLength/sizeof(wchar_t));
            const auto path=base.filePath(QDir::fromNativeSeparators(name));
            const bool rename=item->Action!=FILE_ACTION_MODIFIED;
            relist|=rename;
            // An in-place write does not change the directory listing. Keep
            // unseen notes searchable without opening one handle per file.
            const auto key=path.toCaseFolded();
            if (const auto source=visible.constFind(key); source!=visible.cend()) files.insert(*source);
            else if (const auto note=indexed.constFind(key); note!=indexed.cend()) files.insert(*note);
            for (const auto &file : std::as_const(owner.tracked)) {
                if (!file.compare(path,Qt::CaseInsensitive) ||
                    (rename && file.startsWith(path+'/',Qt::CaseInsensitive))) files.insert(file);
            }
            if (!item->NextEntryOffset) break;
            pos+=item->NextEntryOffset;
        }
        if (!arm()) {
            notifier.setEnabled(false);
            relist=true;
        }
        // On overflow recheck each open file, never infer that a file is gone.
        if (!size || !pending) files=owner.tracked;
        if (relist) emit owner.directoryChanged();
        for (const auto &file:std::as_const(files)) emit owner.fileChanged(file);
    }

    HANDLE directory=INVALID_HANDLE_VALUE,event=nullptr;
    OVERLAPPED request{};
    alignas(DWORD) std::array<unsigned char,32768> buffer{};
    QWinEventNotifier notifier;
    bool pending=false;
};
#endif

WorkspaceWatcher::WorkspaceWatcher()
{
    connect(&local,&QFileSystemWatcher::fileChanged,this,&WorkspaceWatcher::fileChanged);
    connect(&previews,&QFileSystemWatcher::fileChanged,this,&WorkspaceWatcher::fileChanged);
    connect(&indexed,&QFileSystemWatcher::fileChanged,this,&WorkspaceWatcher::fileChanged);
    connect(&local,&QFileSystemWatcher::directoryChanged,this,&WorkspaceWatcher::directoryChanged);
}

WorkspaceWatcher::~WorkspaceWatcher()=default;

void WorkspaceWatcher::setPreviews(const QSet<QString> &files)
{
    // Visible cards include images and late-loaded assets outside the index.
#ifdef Q_OS_WIN
    if (tree && tree->active()) {
        tree->visible.clear();
        for (const auto &path:files) tree->visible.insert(path.toCaseFolded(),path);
        if (!previews.files().isEmpty()) previews.removePaths(previews.files());
        return;
    }
#endif
    syncFiles(previews,files);
}

void WorkspaceWatcher::addPath(const QString &file)
{
#ifdef Q_OS_WIN
    if (tree && tree->active() && tree->contains(file)) {
        tracked.insert(file);
        return;
    }
#endif
    local.addPath(file);
}

void WorkspaceWatcher::removePath(const QString &file)
{
#ifdef Q_OS_WIN
    if (tracked.remove(file)) return;
#endif
    local.removePath(file);
}

bool WorkspaceWatcher::watches(const QString &file) const
{
#ifdef Q_OS_WIN
    if (tracked.contains(file)) return true;
#endif
    return local.files().contains(file);
}

void WorkspaceWatcher::setLibrary(const Library &library)
{
#ifdef Q_OS_WIN
    if (!tree || !tree->active() || tree->root!=library.root) {
        tree.reset();
        if (!library.root.isEmpty()) {
            tree=std::make_unique<Tree>(*this,library.root);
            if (!tree->active()) tree.reset();
        }
        // Migrate open files between the recursive watch and individual
        // watches when changing roots. External documents still use Qt.
        const auto previous=std::exchange(tracked,{});
        for (const auto &file:previous) addPath(file);
        if (tree) {
            for (const auto &file:local.files())
                if (tree->contains(file)) {
                    local.removePath(file);
                    tracked.insert(file);
                }
            if (!local.directories().isEmpty()) local.removePaths(local.directories());
            syncFiles(indexed,{});
        }
    }
    if (tree) {
        tree->indexed.clear();
        tree->indexed.reserve(library.files.size());
        for (const auto &entry:library.files)
            if (!entry.nameOnly) tree->indexed.insert(entry.path.toCaseFolded(),entry.path);
        return;
    }
#endif
    QStringList wanted;
    if (!library.root.isEmpty()) {
        wanted<<library.root;
        const QDir root(library.root);
        for (const auto &sub:library.folders.mid(0,192)) wanted<<root.filePath(sub);
    }
    QStringList extra;
    for (const auto &path:local.directories())
        if (!wanted.removeOne(path)) extra<<path;
    if (!extra.isEmpty()) local.removePaths(extra);
    if (!wanted.isEmpty()) local.addPaths(wanted);

    // Qt's directory watches do not report in-place writes on every OS.
    // Leave capacity for opened documents and visible previews on systems
    // where each watch consumes a file descriptor.
#ifdef Q_OS_LINUX
    constexpr int limit=1024;
#else
    constexpr int limit=48;
#endif
    QSet<QString> files;
    for (const auto &entry:library.files) {
        if (!entry.nameOnly) files.insert(entry.path);
        if (files.size()>=limit) break;
    }
    syncFiles(indexed,std::move(files));
}
} // namespace inkk
