#pragma once

#include "markdown/markup.h"
#include <QObject>
#include <QHash>
#include <QSet>
#include <QTimer>

template<class T> class QFutureWatcher;

namespace inkk {

struct FileStamp {
    qint64 bytes = -1, modified = 0;
    bool operator==(const FileStamp &) const = default;
};

struct Reference {
    QString target;
    int position;
};

struct Entry {
    QString path;
    QString relative;
    QString title;
    QString text;
    QStringList links;
    QStringList tags;
    FileStamp stamp;
    bool nameOnly = false;
    QList<Heading> headings;
    QList<Reference> references;
};
struct Library {
    QString root;
    QList<Entry> files;
    QStringList folders;
    bool limited = false;
    // The directory listing is independent of the full-text search cache.
    QStringList paths;
    QSet<QString> deferredFolders;
    QHash<QString,FileStamp> skipped;
    int resolve(const QString &from, const QString &reference) const;
};
Entry indexText(const QString &path, const QString &relative, const QString &text);
Entry indexNoteOutline(const QString &path,const QString &relative,const QString &text,const Manuscript &book);
void indexNoteLinks(Entry &entry,const Manuscript &book);
Library scanFolder(const QString &folder, bool hidden, const Library &previous = {},
                   const QSet<QString> &invalidated = {});

class WorkspaceIndex final : public QObject
{
    Q_OBJECT
public:
    explicit WorkspaceIndex(QObject *parent);
    ~WorkspaceIndex() override;
    void open(const QString &folder);
    void refresh();
    void fileChanged(const QString &path);
    void rebuild();
    void setShowHidden(bool show);
    QString path() const { return folder; }
    const Library &library() const { return data; }
    quint64 directoryRevision() const { return publishedListing; }
signals:
    void changed();
private:
    void scheduleScan();
    void scan();
    QString folder;
    QTimer timer, maxWait;
    Library data;
    QFutureWatcher<Library> *scanning = nullptr;
    quint64 requestedListing = 0, publishedListing = 0;
    bool showHidden = false;
    bool queued = false, force = false;
    QSet<QString> dirty;
};

} // namespace inkk
