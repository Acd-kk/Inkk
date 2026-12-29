#pragma once

#include <QFileSystemWatcher>
#include <QSet>
#include <memory>

namespace inkk {
struct Library;

// Watch open documents and the folder tree independently of search indexing.
class WorkspaceWatcher final : public QObject
{
    Q_OBJECT
public:
    WorkspaceWatcher();
    ~WorkspaceWatcher() override;
    void setLibrary(const Library &library);
    void setPreviews(const QSet<QString> &files);
    void addPath(const QString &file);
    void removePath(const QString &file);
    bool watches(const QString &file) const;
signals:
    void fileChanged(const QString &path);
    void directoryChanged();
private:
    QFileSystemWatcher local,previews,indexed;
#ifdef Q_OS_WIN
    class Tree;
    std::unique_ptr<Tree> tree;
    QSet<QString> tracked;
#endif
};
} // namespace inkk
