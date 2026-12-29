#pragma once
#include "folderview.h"
#include <QTimer>
#include <QWidget>
#include <optional>

class QToolButton;
class QLineEdit;
class QSettings;
class QTabBar;
class QLabel;
class QActionGroup;

namespace inkk {
class FolderTrail;

class WorkspaceBrowser final : public QWidget
{
    Q_OBJECT
public:
    WorkspaceBrowser(WorkspaceIndex &workspace,QSettings &settings,const QSet<QString> &pins,
                     const Theme &theme,FolderView::IconProvider icon);
    QString directory() const { return folder; }
    QWidget *caption() const { return tools; }
    QString currentPath() const;
    void visit(const QString &directory);
    void refresh();
    void reset();
    void navigate(int direction);
    bool canNavigate(int direction) const;
    void find(bool toggle=false);
    void focusItems();
    void remap(const QString &from,const QString &to);
signals:
    void openRequested(const QString &path);
    void pinRequested(const QString &path);
    void menuRequested(const QString &path,const QPoint &global);
    void newRequested(const QString &directory);
    void newFolderRequested(const QString &directory);
    void dismissRequested();
    void pathChanged();
    void visibleSourcesChanged(const QSet<QString> &files);
protected:
    bool eventFilter(QObject *object,QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
private:
    struct Location {
        QString path,filter;
        FolderView::Position position;
        std::optional<FolderView::Position> beforeFilter;
        FolderView::Scope scope = FolderView::All;
    };
    void saveLocation();
    void closeFilter();
    void showLocation();
    void layoutHeader();
    void layoutScopes();
    void updateList();
    void setCompact(bool compact);
    void setSort(bool time);
    QString sortKey() const;
    WorkspaceIndex &workspace;
    QSettings &settings;
    const QSet<QString> &pins;
    FolderView *items;
    QTimer visibleSources;
    QWidget *tools;
    FolderTrail *trail;
    QTabBar *scopes;
    QColor scopeInk;
    QStringList scopeLabels;
    FolderView::Counts counts{};
    QLabel *empty;
    QLineEdit *query;
    QToolButton *up, *grid, *sort, *create;
    QActionGroup *order;
    QString root,folder,loadingFolder;
    QList<Location> history;
    int cursor = -1;
    int revision = 0;
    bool pending = false, refreshAgain = false, byTime = false, compact = false;
};
} // namespace inkk
