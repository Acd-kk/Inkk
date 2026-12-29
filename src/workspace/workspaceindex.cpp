#include "workspaceindex.h"
#include "notelinks.h"
#include "markdown/markup.h"
#include "documents/session.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QPromise>
#include <QRegularExpression>
#include <QtConcurrentRun>

namespace inkk {

Entry indexText(const QString &path, const QString &relative, const QString &text)
{
    if (!isMarkdown(path)) return {path, relative, QFileInfo(path).fileName(), text};
    const auto book = Manuscript::parse(text);
    auto entry = indexNoteOutline(path,relative,text,book);
    indexNoteLinks(entry,book);
    return entry;
}

Entry indexNoteOutline(const QString &path,const QString &relative,const QString &text,const Manuscript &book)
{
    Entry entry{path,relative,QFileInfo(path).completeBaseName(),text};
    entry.headings = book.headings();
    if (!entry.headings.isEmpty())
        entry.title = entry.headings.front().text.left(140);
    return entry;
}

void indexNoteLinks(Entry &entry,const Manuscript &book)
{
    static const QRegularExpression tags(R"((?:^|[\s\(（])#([\p{L}\p{N}_/-]+))");
    entry.tags.clear();
    entry.references.clear();
    entry.links.clear();
    for (const auto &b : book.blocks) {
        if (b.kind == Kind::Code || b.kind == Kind::Diagram || b.kind == Kind::Metadata || b.kind == Kind::Math)
            continue;
        for (int i = b.first; i <= b.last; ++i) {
            const auto &line = book.lines[i];
            if (!line.contains('[') && !line.contains('#')) continue;
            const auto spans = inlineSpans(line);
            for (const auto &s : spans)
                if ((s.mark == Mark::Wiki || s.mark == Mark::Link) && isNoteTarget(s.target)) {
                    entry.links.append(s.target);
                    entry.references.append({s.target,book.offsets[i]+s.start});
                }
            auto matches = tags.globalMatch(line);
            while (matches.hasNext()) {
                const auto m = matches.next();
                const bool markup = std::any_of(spans.cbegin(), spans.cend(), [&](const Span &s) {
                    return (s.mark == Mark::Link || s.mark == Mark::Wiki || s.mark == Mark::Code)
                        && m.capturedStart(1) >= s.start && m.capturedStart(1) < s.end;
                });
                if (!markup) entry.tags.append(m.captured(1));
            }
        }
    }
    entry.tags.removeDuplicates();
    entry.links.removeDuplicates();
}

int Library::resolve(const QString &from, const QString &reference) const
{
    return NoteLinks(files).resolve(from,reference);
}

static Library readWorkspace(const QString &folder,bool hidden,const Library &previous,
                             const QSet<QString> &invalidated,const QPromise<Library> *task)
{
    Library library{folder};
    const QDir root(folder);
    if (folder.isEmpty() || !root.exists()) return library;
    constexpr int maxFiles = 10000;
    constexpr qint64 maxBody = 2 * 1024 * 1024;
    qint64 budget = 40 * 1024 * 1024;
    QHash<QString,const Entry *> known;
    if (previous.root == folder)
        for (const auto &file : previous.files) known.insert(file.path,&file);
    struct Candidate {
        QString path;
        FileStamp stamp;
        const Entry *cached;
    };
    QList<Candidate> others;
    auto skip = [&](const Candidate &item) {
        if (library.skipped.size() < maxFiles) library.skipped.insert(item.path,item.stamp);
    };
    bool probed = false;
    auto binary = [&](const Candidate &item) {
        if (item.cached || isTextFile(item.path)) return false;
        skip(item);
        return true;
    };
    auto add = [&](const Candidate &item) {
        const auto &[path,stamp,cached] = item;
        const bool nameOnly = stamp.bytes > qMin(maxBody,budget);
        if (cached && cached->nameOnly == nameOnly) {
            library.files.append(*cached);
        } else if (nameOnly) {
            if ((!probed || isMarkdown(path)) && binary(item)) return;
            const QFileInfo fi(path);
            library.files.append({path,root.relativeFilePath(path),
                                  isMarkdown(path) ? fi.completeBaseName() : fi.fileName()});
        } else {
            TextFile f;
            QString error;
            if (!readFile(path,f,error)) { skip(item); return; }
            library.files.append(indexText(path,root.relativeFilePath(path),f.text));
        }
        auto &entry=library.files.last();
        entry.stamp=stamp;
        entry.nameOnly=nameOnly;
        if (nameOnly) library.limited=true;
        else budget-=stamp.bytes;
    };

    // Do not follow junctions. Keep source files for a second pass so that a
    // large generated directory cannot use up the text budget before notes.
    QStringList pending{root.absolutePath()};
    int directories = 0;
    const auto flags = QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks |
        (hidden ? QDir::Hidden : QDir::Filters{});
    while (!pending.isEmpty()) {
        if (task && task->isCanceled()) return {};
        if (++directories > 12000 || library.files.size() >= maxFiles) {
            library.limited = true;
            for (const auto &path : std::as_const(pending))
                library.deferredFolders.insert(root.relativeFilePath(path));
            break;
        }
        const QDir dir(pending.takeLast());
        const auto items = dir.entryInfoList(flags, QDir::Name | QDir::IgnoreCase | QDir::DirsFirst);
        for (const auto &fi : items) {
            if (task && task->isCanceled()) return {};
            const auto name = fi.fileName();
            if (fi.isSymLink() || fi.isJunction() || (!hidden && name.startsWith('.')))
                continue;
            const auto path = fi.absoluteFilePath();
            if (fi.isDir()) {
                const auto relative = root.relativeFilePath(path);
                library.folders << relative;
                if (name.compare(".git",Qt::CaseInsensitive)==0 || name=="node_modules" ||
                    name==".venv" || name=="__pycache__")
                    library.deferredFolders.insert(relative);
                else pending << path;
                continue;
            }
            if (!fi.isFile()) continue;
            library.paths.append(root.relativeFilePath(path));
            if (library.files.size() >= maxFiles) { library.limited = true; continue; }
            const FileStamp stamp{fi.size(),fi.lastModified().toMSecsSinceEpoch()};
            const bool changed = invalidated.contains(path);
            if (!changed && previous.skipped.value(path)==stamp) {
                skip({path,stamp,nullptr});
                continue;
            }
            const auto *old=known.value(path);
            const Candidate item{path,stamp,!changed && old && old->stamp==stamp ? old : nullptr};
            if (isMarkdown(path)) {
                add(item);
            } else {
                // Usually each file needs only one open. Probe separately only
                // if binary assets would otherwise consume the file limit.
                if (!probed && others.size()>=maxFiles) {
                    others.removeIf(binary);
                    probed=true;
                }
                if (others.size()>=maxFiles) library.limited=true;
                else if (!probed || !binary(item)) others.append(item);
            }
        }
    }
    for (const auto &file : std::as_const(others)) {
        if (task && task->isCanceled()) return {};
        if (library.files.size() >= maxFiles) { library.limited = true; break; }
        add(file);
    }
    std::sort(library.files.begin(), library.files.end(), [](const auto &a, const auto &b) {
        return a.relative.compare(b.relative, Qt::CaseInsensitive) < 0;
    });
    return library;
}

Library scanFolder(const QString &folder,bool hidden,const Library &previous,const QSet<QString> &invalidated)
{
    return readWorkspace(folder,hidden,previous,invalidated,nullptr);
}

WorkspaceIndex::WorkspaceIndex(QObject *parent) : QObject(parent)
{
    timer.setInterval(140);
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &WorkspaceIndex::scan);
    // Index a burst once it settles, but keep making progress while a build,
    // sync client or log file is continuously modifying the workspace.
    maxWait.setInterval(750);
    maxWait.setSingleShot(true);
    connect(&maxWait,&QTimer::timeout,this,&WorkspaceIndex::scan);
}

WorkspaceIndex::~WorkspaceIndex()
{
    if (scanning) scanning->cancel();
}

void WorkspaceIndex::open(const QString &path)
{
    if (scanning) {
        scanning->cancel();
        scanning=nullptr;
    }
    dirty.clear();
    queued = force = false;
    folder = path.isEmpty() ? QString() : QDir(path).absolutePath();
    data = {folder};
    publishedListing=++requestedListing;
    timer.stop();
    maxWait.stop();
    emit changed();
    if (!folder.isEmpty()) scan();
}

void WorkspaceIndex::refresh()
{
    ++requestedListing;
    scheduleScan();
}

void WorkspaceIndex::scheduleScan()
{
    if (folder.isEmpty()) return;
    timer.start();
    if (!maxWait.isActive()) maxWait.start();
}

void WorkspaceIndex::fileChanged(const QString &path)
{
    if (folder.isEmpty()) return;
    const auto clean=QDir::cleanPath(path);
    const auto base=folder.endsWith('/') ? folder : folder+'/';
    if (!clean.startsWith(base,pathCase)) return;
    dirty.insert(clean);
    // Indexed paths get a normal diff. For a save into a deferred subtree
    // even a new filename is absent from that diff, so relist its contents.
    if (!data.deferredFolders.isEmpty()) {
        auto relative=clean.mid(base.size());
        for (auto slash=relative.lastIndexOf('/');slash>=0;slash=relative.lastIndexOf('/')) {
            relative.truncate(slash);
            if (data.deferredFolders.contains(relative)) {
                refresh();
                return;
            }
        }
    }
    scheduleScan();
}

void WorkspaceIndex::rebuild()
{
    force = true;
    refresh();
}

void WorkspaceIndex::setShowHidden(bool next)
{
    if (showHidden != next) {
        showHidden = next;
        refresh();
    }
}

void WorkspaceIndex::scan()
{
    maxWait.stop();
    timer.stop();
    if (scanning) { queued = true; return; }
    queued = false;
    auto *watch = scanning = new QFutureWatcher<Library>(this);
    connect(watch, &QFutureWatcher<Library>::finished, this, [this, watch, listing=requestedListing] {
        watch->deleteLater();
        if (watch!=scanning) return;
        scanning = nullptr;
        data = watch->result();
        publishedListing=listing;
        emit changed();
        if (queued) scan();
    });
    watch->setFuture(QtConcurrent::run([root=folder,hidden=showHidden,previous=force ? Library{} : data,
                                       changedFiles=dirty](QPromise<Library> &task) {
        auto result=readWorkspace(root,hidden,previous,changedFiles,&task);
        if (!task.isCanceled()) task.addResult(std::move(result));
    }));
    dirty.clear();
    force=false;
}

} // namespace inkk
