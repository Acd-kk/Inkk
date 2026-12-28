#pragma once

#include <QMenu>
#include <QPointer>

class QSystemTrayIcon;

namespace inkk {

// The menu's outer size includes its transparent shadow.
QPoint trayMenuPosition(const QRect &work,const QRect &icon,const QRect &flyout,QSize size);

class TrayMenu final : public QMenu
{
public:
    TrayMenu(QSystemTrayIcon *tray,QWidget *owner);
protected:
    void showEvent(QShowEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
private:
    QPointer<QSystemTrayIcon> tray;
};

namespace platform {
QRect trayOverflow(QScreen *screen,QPoint anchor);
}
} // namespace inkk
