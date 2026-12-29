#pragma once

#include "workspaceindex.h"

namespace inkk {

// All lookups use a single, immutable view of saved and open notes. In
// particular, drawing the graph or finding backlinks never reads the disk.
bool isNoteTarget(const QString &target);

struct LinkMatch {
    int file = -1;
    int position = -1;
    QString target;
    QString context;
    bool ambiguous = false;
};

struct Connections {
    QList<LinkMatch> incoming, outgoing, mentions;
    static constexpr int limit=250;
};

class NoteLinks
{
public:
    explicit NoteLinks(const QList<Entry> &entries = {});
    const QList<Entry> &entries() const { return files; }
    int resolve(const QString &from,const QString &target) const;
    QString reference(const QString &from,int index) const;
    QString displayName(int index) const;
    Connections connections(int current,bool mentions=false) const;
    QString excerpt(int index,const QString &fragment) const;

private:
    QList<Entry> files;
    int match(const QString &from,const QString &target) const;
    QHash<QString,int> paths, stems, filenames, names, titles;
};

struct WikiQuery {
    int first = -1;
    int last = -1;
    QString typed;
    QString alias;
    bool valid() const { return first>=0; }
};

WikiQuery wikiQuery(const QString &line,int cursor);
} // namespace inkk
