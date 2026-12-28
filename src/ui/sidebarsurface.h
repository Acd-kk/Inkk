#pragma once

#include "theme.h"
#include <QImage>
#include <QPointer>
#include <QWidget>

class QAbstractItemView;

namespace inkk {

// Two adjacent surfaces share the same sky in a docked window. The title
// section can become plain paper when the sidebar is floating or closed.
class SidebarSurface final : public QWidget
{
public:
    enum Placement { Panel, Caption, Preview };
    SidebarSurface(const QString &name,const Theme &theme,Placement placement=Panel);
    enum Mode { Plain, Mountains, Photo };
    static QImage sample(const QString &path);
    static QIcon swatch(Mode mode,const Theme &colors,const QImage &sample={});
    void setScene(Mode mode,const QImage &sample);
    void setDocked(bool attached);
    void track(QAbstractItemView *view);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    const Theme &colors;
    QList<QPointer<QAbstractItemView>> views;
    int contentBottom() const;
    QImage wash;
    QImage landscape;
    bool night = false;
    Mode mode = Mountains;
    Placement placement;
    bool docked = true;
};

} // namespace inkk
