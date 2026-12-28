#pragma once

#include "theme.h"
#include <QTreeWidget>

namespace inkk {

class WorkspaceTree final : public QTreeWidget
{
    Q_OBJECT
public:
    static constexpr int Pinned = Qt::UserRole+5;
    explicit WorkspaceTree(const Theme &theme);
    bool deferRefresh();

signals:
    void refreshRequested();

protected:
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void drawRow(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override;
    void drawBranches(QPainter *p,const QRect &rect,const QModelIndex &index) const override;

private:
    const Theme &colors;
    mutable QIcon pin;
    mutable QColor pinColor;
    int hoverY = -1;
    bool folderPressed = false;
    bool refreshPending = false;
};

} // namespace inkk
