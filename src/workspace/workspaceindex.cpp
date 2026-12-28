#include "workspaceindex.h"
#include "markdown/markup.h"
#include "documents/session.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QRegularExpression>
#include <QUrl>
#include <QtConcurrentRun>

namespace inkk {

Entry indexText(const QString &path, const QString &relative, const QString &text)
{
    if (!isMarkdown(path)) return {path, relative, QFileInfo(path).fileName(), text};
    Entry entry{path, relative, QFileInfo(path).completeBaseName(), text};
    static const QRegularExpression tags(R"((?:^|[\s\(（])#([\p{L}\p{N}_/-]+))");
    const auto book = Manuscript::parse(text);
    bool found = false;
    for (const auto &b : book.blocks) {
        if (b.kind == Kind::Code || b.kind == Kind::Diagram || b.kind == Kind::Metadata || b.kind == Kind::Math)
            continue;
        if (!found && b.kind == Kind::Heading) {
            const auto title = withoutMarkup(book.content(b));
            if (!title.isEmpty()) {
                entry.title = title.left(140);
                found = true;
            }
        }
        for (int i = b.first; i <= b.last; ++i) {
            const auto &line = book.lines[i];
            const auto spans = inlineSpans(line);
            for (const auto &s : spans)
                if ((s.mark == Mark::Wiki || s.mark == Mark::Link)
                    && !s.target.startsWith('#') && !s.target.contains("://"))
                    entry.links.append(s.target);
            auto matches = tags.globalMatch(line);
            while (matches.hasNext()) {
                const auto m = matches.next();
                const bool markup = std::any_of(spans.cbegin(), spans.cend(), [&](const Span &s) {
                    return (s.mark == Mark::Link || s.mark == Mark::Code)
                        && m.capturedStart(1) >= s.start && m.capturedStart(1) < s.end;
                });
                if (!markup) entry.tags.append(m.captured(1));
            }
        }
    }
    entry.tags.removeDuplicates();
    entry.links.removeDuplicates();
    return entry;
}

int Library::resolve(const QString &from, const QString &reference) const
{
    auto ref = QUrl::fromPercentEncoding(reference.toUtf8()).section('#', 0, 0).trimmed();
    if (ref.isEmpty() || ref.contains("://")) return -1;
    const auto local = QDir::cleanPath(QFileInfo(from).absoluteDir().filePath(ref));
    int candidate = -1, best = 0;
    const bool explicitSuffix = !QFileInfo(ref).suffix().isEmpty();
    for (int i = 0; i < files.size(); ++i) {
        const auto &e = files[i];
        int score = 0;
        if (e.path.compare(local, Qt::CaseInsensitive) == 0) score = explicitSuffix ? 7 : 5;
        else if (e.path.compare(local + ".md", Qt::CaseInsensitive) == 0) score = 6;
        else if (e.relative.compare(ref, Qt::CaseInsensitive) == 0) score = explicitSuffix ? 5 : 3;
        else if (e.relative.compare(ref + ".md", Qt::CaseInsensitive) == 0) score = 4;
        else if (e.title.compare(ref, Qt::CaseInsensitive) == 0 ||
                 (isMarkdown(e.path) && QFileInfo(e.path).completeBaseName().compare(ref, Qt::CaseInsensitive) == 0))
            score = isMarkdown(e.path) ? 2 : 1;
        if (score > best) {
            candidate = i;
            best = score;
        }
    }
    return candidate;
}

Library scanFolder(const QString &folder, bool hidden, const Library &previous, const QSet<QString> &invalidated)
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
        if (++directories > 12000 || library.files.size() >= maxFiles) {
            library.limited = true;
            for (const auto &path : std::as_const(pending))
                library.deferredFolders.insert(root.relativeFilePath(path));
            break;
        }
        const QDir dir(pending.takeLast());
        const auto items = dir.entryInfoList(flags, QDir::Name | QDir::IgnoreCase | QDir::DirsFirst);
        for (const auto &fi : items) {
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
        if (library.files.size() >= maxFiles) { library.limited = true; break; }
        add(file);
    }
    std::sort(library.files.begin(), library.files.end(), [](const auto &a, const auto &b) {
        return a.relative.compare(b.relative, Qt::CaseInsensitive) < 0;
    });
    return library;
}

WorkspaceIndex::WorkspaceIndex(QObject *parent) : QObject(parent)
{
    timer.setInterval(140);
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &WorkspaceIndex::scan);
}

void WorkspaceIndex::open(const QString &path)
{
    ++revision;
    dirty.clear();
    busy = queued = force = false;
    folder = path.isEmpty() ? QString() : QDir(path).absolutePath();
    data = {folder};
    timer.stop();
    emit changed();
    if (!folder.isEmpty()) scan();
}

void WorkspaceIndex::refresh()
{
    if (!folder.isEmpty()) timer.start();
}

void WorkspaceIndex::fileChanged(const QString &path)
{
    if (folder.isEmpty()) return;
    dirty.insert(QDir::cleanPath(path));
    refresh();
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
    if (busy) { queued = true; return; }
    busy = true;
    queued = false;
    const int request = ++revision;
    auto *watch = new QFutureWatcher<Library>(this);
    connect(watch, &QFutureWatcher<Library>::finished, this, [this, watch, request] {
        watch->deleteLater();
        if (request != revision) return;
        busy = false;
        data = watch->result();
        emit changed();
        if (queued && !timer.isActive()) scan();
    });
    watch->setFuture(QtConcurrent::run(scanFolder, folder, showHidden, force ? Library{} : data, dirty));
    dirty.clear();
    force=false;
}

} // namespace inkk
