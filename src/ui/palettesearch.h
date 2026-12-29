#pragma once

#include <QList>
#include <QString>
#include <atomic>

namespace inkk::palette {

enum class Scope { Quick, Text, Commands };

// A snapshot contains only values. A background search never dereferences a
// widget, a note document or the workspace while it is being reindexed.
struct Entry {
    QString title, detail, path, text;
    QString tabId, command;
    bool current=false, checked=false;
    QString relative;
    QString portableShortcut;
    bool previewOnly=false;
    QString alias;
};

struct Query {
    Scope scope;
    QString term;
    int line=0, column=0;
};
struct Match {
    int item, offset=-1, line=0;
};
struct Matches {
    QList<Match> rows;
    bool limited=false;
};
struct Snippet {
    QString text;
    int highlight;
};

Query parse(Scope scope,const QString &input);
Matches search(const QList<Entry> &entries,const Query &query,const std::atomic_bool &cancelled);
Snippet snippet(const QString &text,int at,int length);

} // namespace inkk::palette
