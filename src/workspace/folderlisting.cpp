#include "folderlisting.h"
#include "documents/session.h"
#include "render/typeset.h"

#include <QDateTime>
#include <QDir>
#include <algorithm>

namespace inkk {
namespace {

bool imageFile(const QString &name)
{
    static const QSet<QString> formats{"jpg","jpeg","png","gif","webp","bmp"};
    return formats.contains(name.section('.',-1).toLower());
}

void summarize(const Entry &entry,FolderItem &item,const QSet<QString> &images)
{
    if (entry.text.isEmpty()) return;
    const auto start=entry.text.left(1536);
    if (!isMarkdown(entry.path)) {
        item.excerpt=start.simplified().left(200);
        return;
    }

    const auto book=Manuscript::parse(start);
    QStringList parts;
    int length=0;
    // Match inline/standalone local pictures against the workspace listing.
    // Do not fetch external links or reveal hidden and deferred assets.
    const auto picture=[&](const QString &target) {
        if (!item.thumbnail.isEmpty() || images.isEmpty() || !imageFile(target)) return;
        const auto path=localAssetPath(QFileInfo(entry.path).absolutePath(),target);
        if (images.contains(path)) item.thumbnail=path;
    };
    for (const auto &b:book.blocks) {
        if (b.kind==Kind::Image) picture(b.info);
        if (b.kind!=Kind::Text && b.kind!=Kind::Quote && !b.list()) continue;
        const auto line=book.content(b);
        if (line.contains("![") && item.thumbnail.isEmpty())
            for (const auto &span:inlineSpans(line))
                if (span.mark==Mark::Image) picture(span.target);
        if (length>=180 || parts.size()>=4) continue;
        const auto snippet=withoutMarkup(line).simplified();
        if (snippet.isEmpty()) continue;
        parts<<snippet;
        length+=snippet.size();
    }
    item.excerpt=parts.join(' ').left(200);
}

bool readableFolder(const QString &root,const QString &path,bool hidden)
{
    if (root.isEmpty() || path.isEmpty()) return false;
    const auto relative=QDir(root).relativeFilePath(path);
    if (relative==".." || relative.startsWith("../") || QDir::isAbsolutePath(relative)) return false;
    const QFileInfo base(root);
    if (!base.isDir() || !base.isReadable()) return false;
    if (relative==".") return true;
    QString parent=root;
    for (const auto &name:relative.split('/',Qt::SkipEmptyParts)) {
        const QFileInfo info(QDir(parent),name);
        if (info.isSymLink() || info.isJunction() || !info.isDir() || !info.isReadable()
            || (!hidden && (name.startsWith('.') || info.isHidden()))) return false;
        parent=info.absoluteFilePath();
    }
    return true;
}

bool prefer(const Entry &entry,const Entry *old,const QSet<QString> &pins)
{
    if (!old) return true;
    if (pins.contains(entry.path)!=pins.contains(old->path)) return pins.contains(entry.path);
    if (isMarkdown(entry.path)!=isMarkdown(old->path)) return isMarkdown(entry.path);
    return entry.stamp.modified>old->stamp.modified;
}
} // namespace

QFileInfoList folderEntries(const QString &path,bool hidden,const QSet<QString> &pins)
{
    const auto flags=QDir::Dirs|QDir::Files|QDir::NoDotAndDotDot|QDir::NoSymLinks|
                     (hidden ? QDir::Hidden : QDir::Filters{});
    auto entries=QDir(path).entryInfoList(flags,QDir::DirsFirst|QDir::Name|QDir::IgnoreCase);
    entries.removeIf([hidden](const QFileInfo &f){
        return f.isSymLink() || f.isJunction() || (!hidden && f.fileName().startsWith('.'));
    });
    if (!pins.isEmpty())
        std::stable_partition(entries.begin(),entries.end(),[&](const QFileInfo &f) {
            return pins.contains(f.absoluteFilePath());
        });
    return entries;
}

FolderListing listFolder(const Library &library,const QString &path,bool hidden,const QSet<QString> &pins)
{
    FolderListing out{path};
    if (!readableFolder(library.root,path,hidden)) return out;
    out.readable=true;
    const auto entries=folderEntries(path,hidden,pins);
    const QDir root(library.root);
    const auto here=root.relativeFilePath(path);
    const auto prefix=here=="." ? QString{} : here+'/';
    const auto childOf=[&](const QString &rel) {
        if (!rel.startsWith(prefix)) return QString();
        const auto slash=rel.indexOf('/',prefix.size());
        return slash>=0 && rel.indexOf('/',slash+1)<0 ? rel.left(slash) : QString();
    };

    QHash<QString,int> counts;
    QSet<QString> images;
    QHash<QString,QString> pictures;
    for (const auto &relative:library.paths) {
        if (!relative.startsWith(prefix) || !imageFile(relative)) continue;
        const auto image=root.filePath(relative);
        images.insert(image);
        const auto child=childOf(relative);
        if (!child.isEmpty() && !pictures.contains(child)) pictures.insert(child,image);
    }
    for (const auto &folder:library.folders)
        if (folder.startsWith(prefix) && !library.deferredFolders.contains(folder)) counts.insert(folder,0);
    for (const auto *list:{&library.folders,&library.paths})
        for (const auto &relative:*list)
            if (const auto key=childOf(relative); !key.isEmpty() && counts.contains(key)) ++counts[key];

    QHash<QString,const Entry *> covers;
    for (const auto &entry:library.files) {
        if (entry.nameOnly || !entry.relative.startsWith(prefix)) continue;
        const auto parent=childOf(entry.relative);
        if (!parent.isEmpty()) {
            if (prefer(entry,covers.value(parent),pins)) covers.insert(parent,&entry);
        } else if (entry.relative.indexOf('/',prefix.size())<0) {
            covers.insert(entry.relative,&entry);
        }
    }

    out.items.reserve(entries.size());
    for (const auto &fi:entries) {
        FolderItem item;
        item.path=fi.absoluteFilePath();
        item.name=fi.fileName();
        item.folder=fi.isDir();
        item.pinned=pins.contains(item.path);
        item.markdown=!item.folder && isMarkdown(item.name);
        item.modified=fi.lastModified().toMSecsSinceEpoch();
        const auto key=prefix+item.name;
        if (item.folder) item.children=counts.value(key,-1);
        if (const auto *cover=covers.value(key)) {
            item.source=cover->path;
            item.title=cover->title;
            summarize(*cover,item,images);
            if (item.folder) item.modified=qMax(item.modified,cover->stamp.modified);
        }
        if (item.folder && item.title.isEmpty()) item.thumbnail=pictures.value(key);
        if (!item.folder && imageFile(item.name)) item.thumbnail=item.path;
        out.items.append(std::move(item));
    }
    return out;
}

} // namespace inkk
