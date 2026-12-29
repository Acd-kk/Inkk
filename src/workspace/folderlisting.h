#pragma once
#include "workspaceindex.h"
#include <QFileInfo>

namespace inkk {

struct FolderItem {
    QString path, name, title, excerpt, thumbnail, source;
    qint64 modified = 0;
    int children = -1;
    bool folder = false, pinned = false, markdown = false;
    bool operator==(const FolderItem &) const = default;
};

struct FolderListing {
    QString directory;
    QList<FolderItem> items;
    bool readable = false;
};

// Directory names and timestamps come from a shallow listing, including
// folders outside the full-text budget. Only indexed notes supply excerpts.
QFileInfoList folderEntries(const QString &path,bool hidden,const QSet<QString> &pins);
FolderListing listFolder(const Library &library,const QString &path,bool hidden,const QSet<QString> &pins);

} // namespace inkk
