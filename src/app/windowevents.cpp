#include "mainwindow.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "ui/appearance.h"

#include <QMouseEvent>
#include <QResizeEvent>
#include <QSizeGrip>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolButton>
#include <QWheelEvent>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <dwmapi.h>
#endif

namespace inkk {

namespace {
void updateFocusExit(QToolButton *exit,QObject *target,QEvent *event)
{
    auto *deck=exit->parentWidget();
    // Reveal on pointer motion only. A resize or a drag across the corner
    // should never put a control under the user's cursor.
    if (event->type()==QEvent::MouseMove) {
        const auto *mouse=static_cast<QMouseEvent *>(event);
        const auto *widget=qobject_cast<QWidget *>(target);
        if (!widget || widget->window()!=deck->window() || mouse->buttons()) return;
        const auto pos=deck->mapFromGlobal(mouse->globalPosition().toPoint());
        const QRect button(QPoint(deck->width()-exit->width()-18,10),exit->size());
        const bool inCorner=button.adjusted(-22,-10,8,14).contains(pos);
        if (inCorner && exit->isHidden()) {
            exit->move(button.topLeft());
            exit->show();
            exit->raise();
        } else if (!inCorner) exit->hide();
        return;
    }
    if (exit->isHidden()) return;
    if ((target==deck && (event->type()==QEvent::Leave || event->type()==QEvent::Resize)) ||
        (target==deck->window() && event->type()==QEvent::WindowDeactivate) ||
        (target->isWidgetType() && target!=exit && event->type()==QEvent::MouseButtonPress) ||
        event->type()==QEvent::KeyPress || event->type()==QEvent::Wheel)
        exit->hide();
}
} // namespace

bool MainWindow::eventFilter(QObject *obj,QEvent *event)
{
#ifdef Q_OS_WIN
    if (obj==this && (event->type()==QEvent::WinIdChange || event->type()==QEvent::Show))
        updateWindowFrame();
#endif
    if (focused) updateFocusExit(exitFocus,obj,event);
    if ((event->type()==QEvent::MouseButtonRelease || event->type()==QEvent::Resize
        || event->type()==QEvent::MouseButtonDblClick) && editor && obj==editor->viewport())
        QTimer::singleShot(0,this,&MainWindow::updateBubble);
    if (obj==deck && event->type()==QEvent::Resize && sideGrip) {
        if (overlayShade && (floating || floatingDrawer)) overlayShade->setGeometry(deck->rect());
        if (floating) sidebar->resize(sidebar->width(),deck->height());
        if (floatingDrawer) drawer->resize(drawer->width(),deck->height());
        sideGrip->resize(6,deck->height());
    }
    if (obj==sideGrip && sideGrip) {
        switch (event->type()) {
        case QEvent::MouseButtonDblClick:
            sideDrag = -1;
            setSideWidth(248);
            return true;
        case QEvent::MouseButtonPress: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button()!=Qt::LeftButton) break;
            sideDrag = mouse->pos().x();
            return true;
        }
        case QEvent::MouseMove:
            if (sideDrag>=0) {
                const auto screenPos = static_cast<QMouseEvent *>(event)->globalPosition().toPoint();
                setSideWidth(mapFromGlobal(screenPos).x()-sideDrag+3);
                return true;
            }
            break;
        case QEvent::MouseButtonRelease:
        case QEvent::UngrabMouse:
            sideDrag = -1;
            break;
        default: break;
        }
    }
    if (event->type()==QEvent::Wheel && (obj==editor || obj==preview ||
                                         obj==editor->viewport() || obj==preview->viewport())) {
        auto *wheel=static_cast<QWheelEvent *>(event);
        if (wheel->modifiers().testFlag(Qt::ControlModifier)) {
            const bool ui=wheel->modifiers().testFlag(Qt::AltModifier);
            if (scalingInterface!=ui || wheel->phase()==Qt::ScrollBegin) wheelRemainder=0;
            scalingInterface=ui;
            const int pixels=wheel->pixelDelta().y();
            const int amount=pixels ? pixels*3 : wheel->angleDelta().y();
            if (amount*wheelRemainder<0) wheelRemainder=0;
            wheelRemainder+=amount;
            const int steps=qBound(-3,wheelRemainder/120,3);
            wheelRemainder%=120;
            if (steps && ui) {
                const int size=qBound(12,settings.value("uiSize",14).toInt()+steps,18);
                settings.setValue("uiSize",size);
                updateAppearance();
                notify(tr("界面字号 %1 px").arg(size));
            } else if (steps && active && active->previewOnly) preview->zoomFile(steps);
            else if (steps) setSize(style.size+steps);
            wheel->accept();
            return true;
        }
    }
    if (obj==overlayShade && event->type()==QEvent::MouseButtonPress) {
        if (floatingDrawer) showDrawer(nullptr);
        if (floating) focusWriting();
        return true;
    }
    if (floatingDrawer && event->type()==QEvent::MouseButtonPress) {
        auto *widget=qobject_cast<QWidget *>(obj);
        if (widget && widget->window()==this && !drawer->isAncestorOf(widget) && widget!=drawer)
            showDrawer(nullptr);
    }
    if (floating && event->type()==QEvent::MouseButtonPress && sidebar) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        auto *widget = qobject_cast<QWidget *>(obj);
        if (widget && widget->window()==this && widget!=panelButton &&
            !sidebar->rect().contains(sidebar->mapFromGlobal(mouse->globalPosition().toPoint()))) {
            floating = false;
            fitLayout();
        }
    }
    return QMainWindow::eventFilter(obj,event);
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    fitLayout();
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::ActivationChange && isActiveWindow() && active) watchTimer.start();
    if (event->type() == QEvent::WindowStateChange && maximizeButton) {
        setGlyph(maximizeButton, isMaximized() ? Glyph::Restore : Glyph::Maximize);
        maximizeButton->setToolTip(isMaximized() ? tr("还原") : tr("最大化"));
        if (auto *grip = findChild<QSizeGrip *>("cornerGrip"))
            grip->setVisible(!isMaximized() && !isFullScreen());
    }
}

#ifdef Q_OS_WIN
void MainWindow::updateWindowFrame()
{
    if (!internalWinId() || QGuiApplication::platformName()!="windows") return;
    const auto handle = reinterpret_cast<HWND>(internalWinId());
    // Requesting these buttons through Qt adds a second title bar. Keep their
    // native capabilities for Snap, caption double-click and the system menu.
    const LONG flags = GetWindowLongW(handle, GWL_STYLE);
    const LONG desired = flags | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    if (flags != desired) SetWindowLongW(handle, GWL_STYLE, desired);

    // Older Windows SDKs (including MinGW) lack the Win11 DWMWA enum names.
    // Unsupported attributes are ignored on older releases of Windows.
    constexpr DWORD immersiveDarkMode = 20, captionColor = 35;
    const BOOL useDark = style.colors.dark;
    const auto &bar = focused ? style.colors.paper : style.colors.sidebar;
    const COLORREF color = RGB(bar.red(), bar.green(), bar.blue());
    DwmSetWindowAttribute(handle, immersiveDarkMode, &useDark, sizeof(useDark));
    DwmSetWindowAttribute(handle, captionColor, &color, sizeof(color));
}

bool MainWindow::nativeEvent(const QByteArray &type, void *message, qintptr *result)
{
    const auto *msg = static_cast<MSG *>(message);
    if (msg->message != WM_NCHITTEST)
        return QMainWindow::nativeEvent(type, message, result);

    // LPARAM contains signed physical screen pixels, including on monitors
    // left of the primary one. Sampling the current cursor can race the event.
    POINT point{static_cast<short>(LOWORD(msg->lParam)), static_cast<short>(HIWORD(msg->lParam))};
    RECT client{};
    if (!ScreenToClient(msg->hwnd, &point) || !GetClientRect(msg->hwnd, &client))
        return QMainWindow::nativeEvent(type, message, result);

    const bool restored = !isMaximized() && !isFullScreen() && !IsZoomed(msg->hwnd);
    if (!PtInRect(&client, point)) {
        *result = restored ? DefWindowProcW(msg->hwnd, msg->message, msg->wParam, msg->lParam) : HTCLIENT;
        return true;
    }
    const auto scale = devicePixelRatioF();
    const QPoint p(qFloor(point.x / scale), qFloor(point.y / scale));
    if (restored) {
        if (p.x()>=width()-24 && p.y()>=height()-24 && qobject_cast<QSizeGrip *>(childAt(p))) {
            *result = HTBOTTOMRIGHT;
            return true;
        }
        // Windows owns the full resize band outside the client. Also accept a
        // small inset so the visible edge works without taking the scrollbar.
        constexpr int edge = 2, corner = 12;
        const int right = width()-1-p.x(), bottom = height()-1-p.y();
        if (p.x()<edge || right<edge || bottom<edge || p.y()<edge) {
            const bool left = p.x()<corner, farRight = right<corner;
            *result = p.y()<corner ? (left ? HTTOPLEFT : farRight ? HTTOPRIGHT : HTTOP)
                    : bottom<corner ? (left ? HTBOTTOMLEFT : farRight ? HTBOTTOMRIGHT : HTBOTTOM)
                    : left ? HTLEFT : HTRIGHT;
            return true;
        }
    }
    *result = HTCLIENT;
    if (!focused && topBar && topBar->geometry().contains(p)) {
        auto *target = childAt(p);
        const bool tab = target==tabs && tabs->tabAt(tabs->mapFrom(this,p))>=0;
        if (!tab && !qobject_cast<QAbstractButton *>(target)) *result = HTCAPTION;
    }
    return true;
}
#endif
} // namespace inkk
