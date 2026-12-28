#include "traymenu.h"

#include <QApplication>
#include <QMouseEvent>
#include <QScreen>
#include <QStyle>
#include <QSystemTrayIcon>
#include <array>

namespace inkk {

QPoint trayMenuPosition(const QRect &work,const QRect &icon,const QRect &flyout,QSize size)
{
    const auto center=icon.center();
    const bool right=center.x()>=work.center().x();
    const bool bottom=center.y()>=work.center().y();
    auto bounded=[&](QPoint p) {
        return QPoint(qBound(work.left(),p.x(),qMax(work.left(),work.right()+1-size.width())),
                      qBound(work.top(),p.y(),qMax(work.top(),work.bottom()+1-size.height())));
    };

    // Prefer the side of the overflow panel. A pinned icon instead opens
    // towards the work area, perpendicular to its taskbar edge.
    const bool sideBar=center.x()<work.left() || center.x()>work.right();
    for (const auto &avoid : {flyout,icon}) {
        if (!avoid.isValid()) continue;
        auto beside=[&](bool left) {
            return bounded({left ? avoid.left()-size.width() : avoid.right()+1,
                            center.y()-size.height()/2});
        };
        auto aboveOrBelow=[&](bool above) {
            return bounded({right ? icon.right()+1-size.width() : icon.left(),
                            above ? avoid.top()-size.height() : avoid.bottom()+1});
        };
        const auto positions=sideBar || avoid==flyout
            ? std::array{beside(right),beside(!right),aboveOrBelow(bottom),aboveOrBelow(!bottom)}
            : std::array{aboveOrBelow(bottom),aboveOrBelow(!bottom),beside(right),beside(!right)};
        for (const auto &p:positions)
            if (!QRect(p,size).intersects(avoid)) return p;
    }
    return bounded(work.topLeft());
}

TrayMenu::TrayMenu(QSystemTrayIcon *icon,QWidget *owner) : QMenu(owner),tray(icon)
{
    setObjectName("trayMenu");
    setAttribute(Qt::WA_NoMouseReplay);
    connect(qApp,&QApplication::applicationStateChanged,this,[this](Qt::ApplicationState state) {
        if (state!=Qt::ApplicationActive && isVisible()) close();
    });
}

void TrayMenu::showEvent(QShowEvent *event)
{
    const auto cursor=QCursor::pos();
    auto anchor=tray ? tray->geometry() : QRect();
    auto *target=QGuiApplication::screenAt(cursor);
    auto flyout=platform::trayOverflow(target,cursor);
    // Shells may report the overflow chevron instead of the hidden icon.
    // Keep keyboard invocations anchored at the icon even if the pointer
    // is parked on another monitor.
    if (!anchor.isValid() || (flyout.isValid() && !flyout.contains(anchor.center())))
        anchor=QRect(cursor-QPoint(12,12),QSize(25,25));
    if (auto *monitor=QGuiApplication::screenAt(anchor.center())) target=monitor;
    if (!target) target=screen();
    if (!flyout.isValid()) flyout=platform::trayOverflow(target,anchor.center());
    QMenu::showEvent(event);
    move(trayMenuPosition(target->availableGeometry(),anchor,flyout,size()));
    setActiveAction(nullptr);
}

void TrayMenu::mousePressEvent(QMouseEvent *event)
{
    const int frame=style()->pixelMetric(QStyle::PM_MenuPanelWidth,nullptr,this);
    if (!rect().adjusted(frame,frame,-frame,-frame).contains(event->pos())) {
        close();
        event->accept();
        return;
    }
    QMenu::mousePressEvent(event);
}

} // namespace inkk
