#pragma once
#include "workspace/folderlisting.h"
#include <QListView>
#include <array>
#include <functional>

namespace inkk {
class FolderModel;
struct Theme;

class FolderView final : public QListView
{
    Q_OBJECT
public:
    using IconProvider = std::function<QIcon(const QString &,bool)>;
    enum Scope { All, Folders, Files, PinnedOnly, ScopeCount };
    using Counts = std::array<int,ScopeCount>;
    struct Position {
        QString selected,top;
        int scroll=0,offset=0;
    };
    FolderView(const Theme &theme,IconProvider icon);
    void display(QList<FolderItem> items);
    Counts filter(const QString &text,bool byTime,Scope scope=All);
    void setCompact(bool compact);
    QModelIndex indexAt(const QPoint &pos) const override;
    QString currentPath() const;
    QSet<QString> visibleSources() const;
    Position position() const;
    void restore(const Position &position);
    static constexpr int Path = Qt::UserRole+1, Directory = Path+1, Pinned = Path+2;
signals:
    void openRequested(const QString &path,bool directory);
    void upRequested();
    void pinRequested(const QString &path);
protected:
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void changeEvent(QEvent *event) override;
private:
    void layoutCells();
    void open(const QModelIndex &index);
    FolderModel *entries;
    QPersistentModelIndex pressedItem;
    int columns=1;
    bool compact = false;
};

} // namespace inkk
