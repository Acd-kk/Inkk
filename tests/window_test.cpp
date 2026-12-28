#include "app/mainwindow.h"
#include "editor/markdowneditor.h"
#include "ui/appearance.h"

#include <QApplication>
#include <QDir>
#include <QEnterEvent>
#include <QScrollBar>
#include <QSizeGrip>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QWindow>
#include <memory>
#include "testdesktop.h"

using namespace inkk;

namespace {
LRESULT hitAt(HWND hwnd, int x, int y)
{
    return SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(x, y));
}

POINT screenPosition(QWidget *widget, QPoint pos)
{
    auto *window = widget->window();
    const auto hwnd = reinterpret_cast<HWND>(window->winId());
    const auto local = widget->mapTo(window, pos) * window->devicePixelRatioF();
    POINT pt{local.x(), local.y()};
    ClientToScreen(hwnd, &pt);
    return pt;
}

LRESULT hitWidget(QWidget *widget, QPoint pos)
{
    const auto pt = screenPosition(widget, pos);
    return hitAt(reinterpret_cast<HWND>(widget->window()->winId()), pt.x, pt.y);
}

// QWidget::grab() excludes the Windows frame. Capture from the outside top
// edge to the last client column, omitting the invisible right sizing band.
QImage captionCorner(HWND hwnd, QSize size)
{
    RECT frame{}, client{};
    POINT origin{};
    if (!GetWindowRect(hwnd,&frame) || !GetClientRect(hwnd,&client) || !ClientToScreen(hwnd,&origin))
        return {};
    const int w = frame.right-frame.left, h = frame.bottom-frame.top;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    auto dc = CreateCompatibleDC(nullptr);
    if (!dc) return {};
    void *bits = nullptr;
    const auto bitmap = CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    QImage corner;
    if (bitmap) {
        const auto previous = SelectObject(dc,bitmap);
        if (PrintWindow(hwnd,dc,PW_RENDERFULLCONTENT)) {
            GdiFlush();
            const QImage snapshot(static_cast<const uchar *>(bits),w,h,QImage::Format_RGB32);
            const int right = origin.x-frame.left+client.right;
            corner = snapshot.copy(right-size.width(),0,size.width(),size.height());
        }
        SelectObject(dc,previous);
        DeleteObject(bitmap);
    }
    DeleteDC(dc);
    return corner;
}
} // namespace

// An offscreen QPA test can resize even a non-resizable HWND. Exercise the real
// Windows frame on a private desktop. Fall back to an invisible HWND if the
// host (e.g. a locked-down CI worker) disallows creating a desktop.
class WindowTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir sandbox;
    std::unique_ptr<MainWindow> window;
    HWND hwnd{};
    const bool isolated;
public:
    explicit WindowTest(bool privateDesktop) : isolated(privateDesktop) {}

private slots:
    void initTestCase()
    {
        QVERIFY(sandbox.isValid());
        qApp->setOrganizationName("InkkTests");
        qApp->setApplicationName("WindowFrame");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, sandbox.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, sandbox.path());
        installInterfaceStyle();
        qApp->setFont(interfaceFont());
    }

    void init()
    {
        QSettings().clear();
        window = std::make_unique<MainWindow>();
        window->setAttribute(Qt::WA_DontShowOnScreen, !isolated);
        window->setAttribute(Qt::WA_ShowWithoutActivating);
        window->setGeometry(64, 80, 1080, 680);
        window->show();
        hwnd = reinterpret_cast<HWND>(window->winId());
        QCoreApplication::processEvents();
        QVERIFY(IsWindow(hwnd));
        QCOMPARE(bool(IsWindowVisible(hwnd)), isolated);
    }

    void cleanup() { window.reset(); }

    void nativeFrame()
    {
        const DWORD style = GetWindowLongW(hwnd, GWL_STYLE);
        QVERIFY(style & WS_THICKFRAME);
        QVERIFY(style & WS_SYSMENU);
        QVERIFY(style & WS_MAXIMIZEBOX);
        QVERIFY(style & WS_MINIMIZEBOX);
        QVERIFY((style & WS_CAPTION) != WS_CAPTION);
        QVERIFY(window->minimumWidth() <= 480);
        QVERIFY(window->minimumHeight() <= 340);
    }

    void edgesAndCorners()
    {
        for (const auto &size : {QSize(1080, 680), QSize(750, 540), window->minimumSize()}) {
            window->resize(size);
            QCoreApplication::processEvents();
            RECT frame{};
            QVERIFY(GetWindowRect(hwnd, &frame));
            const int left = frame.left + 2, right = frame.right - 3, x = (left + right) / 2;
            const int top = frame.top + 2, bottom = frame.bottom - 3, y = (top + bottom) / 2;
            QCOMPARE(hitAt(hwnd, left, y), HTLEFT);
            QCOMPARE(hitAt(hwnd, right, y), HTRIGHT);
            QCOMPARE(hitAt(hwnd, x, top), HTTOP);
            QCOMPARE(hitAt(hwnd, x, bottom), HTBOTTOM);
            QCOMPARE(hitAt(hwnd, left, top), HTTOPLEFT);
            QCOMPARE(hitAt(hwnd, right, top), HTTOPRIGHT);
            QCOMPARE(hitAt(hwnd, left, bottom), HTBOTTOMLEFT);
            QCOMPARE(hitAt(hwnd, right, bottom), HTBOTTOMRIGHT);
        }
    }

    void captionButtons_data()
    {
        QTest::addColumn<bool>("dark");
        QTest::newRow("light") << false;
        QTest::newRow("dark") << true;
    }

    void captionButtons()
    {
        if (!isolated) QSKIP("Requires a private Windows desktop");
        QFETCH(bool, dark);
        if (dark) window->findChild<QToolButton *>("theme")->click();
        QVERIFY(QTest::qWaitForWindowExposed(window.get()));
        auto *close = window->findChild<QToolButton *>("close");
        QVERIFY(close);
        const QPoint center = close->rect().center();
        QEnterEvent enter(center,close->mapTo(window.get(),center),close->mapToGlobal(center));
        QApplication::sendEvent(close,&enter);
        close->repaint();
        QGuiApplication::sync();
        const auto scale = window->devicePixelRatioF();
        // The first PrintWindow on a newly created desktop may precede the
        // first presented frame. Wait for the paper below the toolbar to paint.
        const QSize extent = QSize(236,68)*scale;
        QImage capture;
        auto painted = [&] {
            capture = captionCorner(hwnd,extent);
            return !capture.isNull() && capture.pixelColor(8,extent.height()-5).value()>0;
        };
        QTRY_VERIFY_WITH_TIMEOUT(painted(),1500);
        if (qEnvironmentVariableIsSet("INKK_DUMP_SAMPLES")) {
            QDir().mkpath("gallery");
            QVERIFY(capture.save(dark ? "gallery/caption-dark.png" : "gallery/caption.png"));
        }
        RECT outer{};
        QVERIFY(GetWindowRect(hwnd,&outer));
        const auto origin = screenPosition(close,{});
        QVERIFY2(origin.y - outer.top <= 1,
                 qPrintable(QString("Extra band above caption: %1 px").arg(origin.y - outer.top)));
        const auto red = capture.pixelColor(capture.width()-qRound(9*scale),qRound(7*scale));
        QVERIFY(red.red()>140 && red.green()<85 && red.blue()<85);
        const int x = capture.width()-qRound(close->width()*scale/2);
        QCOMPARE(capture.pixelColor(x,1),red);
        const auto middle = qRound(close->height()*scale/2) + origin.y - outer.top;
        const auto whiteCross = [&](const QImage &image) {
            int white = 0;
            const int radius = qRound(6*scale);
            for (int y = middle-radius; y<=middle+radius; ++y)
                for (int i = x-radius; i<=x+radius; ++i)
                    if (qGray(image.pixel(i,y)) > 218) ++white;
            return white>5;
        };
        QVERIFY2(whiteCross(capture),"Missing white close glyph on hover");
        close->setDown(true);
        close->repaint();
        QGuiApplication::sync();
        const auto pressed = captionCorner(hwnd,extent);
        QVERIFY(!pressed.isNull());
        const auto pressedRed = pressed.pixelColor(x,1);
        QVERIFY(pressedRed.red() > 100 && pressedRed.red() < red.red() && pressedRed.green() < 85);
        QVERIFY2(whiteCross(pressed),"Missing white close glyph on press");
        close->setDown(false);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(close,&leave);
        close->repaint();
        QGuiApplication::sync();
        const auto idle = captionCorner(hwnd,extent);
        QVERIFY(!idle.isNull());
        QCOMPARE(idle.pixelColor(x,1), idle.pixelColor(8,1));

        // A keyboard or touch press may arrive without a preceding hover.
        QTest::keyPress(close, Qt::Key_Space);
        QVERIFY(close->isDown());
        close->repaint();
        QGuiApplication::sync();
        const auto keyboard = captionCorner(hwnd,extent);
        QVERIFY(!keyboard.isNull());
        QCOMPARE(keyboard.pixelColor(x,1), pressedRed);
        QVERIFY2(whiteCross(keyboard),"Missing white close glyph on keyboard press");
        QTest::keyClick(close, Qt::Key_Escape);
        QTest::keyRelease(close, Qt::Key_Space);
        QVERIFY(!close->isDown() && window->isVisible());
        for (const auto *name : {"minimize","maximize","close"}) {
            auto *button = window->findChild<QToolButton *>(name);
            QVERIFY(button && !button->accessibleName().isEmpty());
            QVERIFY(button->toolTip().isEmpty());
            QCOMPARE(button->mapTo(window.get(),QPoint()).y(),0);
            QCOMPARE(hitWidget(button,{button->width()/2,3}),HTTOP);
            QCOMPARE(hitWidget(button,button->rect().center()),HTCLIENT);
        }
    }

    void clientArea()
    {
        auto *tabs = window->findChild<QTabBar *>("notebooks");
        auto *strip = window->findChild<QWidget *>("tabs");
        QVERIFY(tabs && strip);
        QCOMPARE(hitWidget(tabs, tabs->tabRect(0).center()), HTCLIENT);
        const auto *close = tabs->tabButton(0, QTabBar::RightSide);
        QVERIFY(close);
        QCOMPARE(hitWidget(tabs, close->geometry().center()), HTCLIENT);
        QCOMPARE(hitWidget(strip, {strip->width() - 10, strip->height() / 2}), HTCAPTION);
        for (auto name : {"fileMenuButton", "newTab", "moreButton", "minimize", "maximize", "close"}) {
            auto *button = window->findChild<QToolButton *>(name);
            QVERIFY(button && button->isVisible());
            QCOMPARE(hitWidget(button, button->rect().center()), HTCLIENT);
        }
        auto *editor = window->findChild<MarkdownEditor *>("editor");
        QVERIFY(editor);
        editor->setPlainText(QString("Inkk\n").repeated(200));
        auto *bar = editor->verticalScrollBar();
        QTRY_VERIFY(bar->isVisible() && bar->isEnabled());
        QCOMPARE(hitWidget(bar, bar->rect().center()), HTCLIENT);
        QCOMPARE(hitWidget(bar, {bar->width() - 3, bar->height() / 2}), HTCLIENT);
        QCOMPARE(hitWidget(bar, {bar->width() - 1, bar->height() / 2}), HTRIGHT);
        auto *grip = window->findChild<QSizeGrip *>("cornerGrip");
        QVERIFY(grip && grip->isVisible());
        QCOMPARE(hitWidget(grip, grip->rect().center()), HTBOTTOMRIGHT);
    }

    void resizeViaWindows()
    {
        RECT outer{}, inner{};
        QVERIFY(GetWindowRect(hwnd, &outer));
        QVERIFY(GetClientRect(hwnd, &inner));
        const int frameWidth = outer.right - outer.left - inner.right;
        const int frameHeight = outer.bottom - outer.top - inner.bottom;
        const auto scale = window->devicePixelRatioF();
        const auto minimum = window->minimumSize();
        MINMAXINFO constraints{};
        SendMessageW(hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&constraints));
        QVERIFY(constraints.ptMinTrackSize.x <= qCeil(minimum.width() * scale) + frameWidth + 2);
        QVERIFY(constraints.ptMinTrackSize.y <= qCeil(minimum.height() * scale) + frameHeight + 2);
        for (const auto &size : {QSize(820, 460), minimum, QSize(1100, 710)}) {
            const auto extent = size * scale;
            QVERIFY(SetWindowPos(hwnd, nullptr, 0, 0, extent.width() + frameWidth,
                                 extent.height() + frameHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE));
            QCoreApplication::processEvents();
            if (isolated) QCOMPARE(window->size(), size);
            QVERIFY(GetClientRect(hwnd, &inner));
            QCOMPARE(QSize(inner.right, inner.bottom), extent);
        }
    }

    void systemSizingLoop_data()
    {
        QTest::addColumn<int>("dx");
        QTest::addColumn<int>("dy");
        QTest::addColumn<bool>("grow");
        QTest::addColumn<bool>("useGrip");
        for (const bool grow : {false, true}) {
            const char *name = grow ? "grow" : "shrink";
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (dx || dy) QTest::addRow("%s(%d,%d)", name, dx, dy) << dx << dy << grow << false;
            QTest::addRow("%s-grip", name) << 1 << 1 << grow << true;
        }
    }

    void systemSizingLoop()
    {
        if (!isolated) QSKIP("Requires a private Windows desktop");
        QFETCH(int, dx);
        QFETCH(int, dy);
        QFETCH(bool, grow);
        QFETCH(bool, useGrip);
        window->setGeometry(34, 40, 630, 400);
        QCoreApplication::processEvents();
        RECT before{}, after{};
        QVERIFY(GetWindowRect(hwnd, &before));
        int x = dx < 0 ? before.left + 2 : dx > 0 ? before.right - 3 : (before.left + before.right) / 2;
        int y = dy < 0 ? before.top + 2 : dy > 0 ? before.bottom - 3 : (before.top + before.bottom) / 2;
        if (useGrip) {
            auto *grip = window->findChild<QSizeGrip *>("cornerGrip");
            QVERIFY(grip && grip->isVisible());
            const auto center = screenPosition(grip, grip->rect().center());
            x = center.x;
            y = center.y;
        }
        const auto hit = hitAt(hwnd, x, y);
        QVERIFY(hit >= HTLEFT && hit <= HTBOTTOMRIGHT);

        // Enter the real modal resize loop at the hit-tested edge, then issue
        // sizing keys to this HWND only. No simulated system-wide mouse input.
        const auto size = window->size();
        const int direction = grow ? 1 : -1;
        if (dx) PostMessageW(hwnd, WM_KEYDOWN, dx * direction > 0 ? VK_RIGHT : VK_LEFT, 0);
        if (dy) PostMessageW(hwnd, WM_KEYDOWN, dy * direction > 0 ? VK_DOWN : VK_UP, 0);
        PostMessageW(hwnd, WM_KEYDOWN, VK_RETURN, 0);
        PostMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
        SendMessageW(hwnd, WM_NCLBUTTONDOWN, hit, MAKELPARAM(x, y));
        QCoreApplication::processEvents();
        QVERIFY(GetWindowRect(hwnd, &after));
        QCOMPARE((before.left - after.left) * direction > 0, dx < 0);
        QCOMPARE((before.top - after.top) * direction > 0, dy < 0);
        QCOMPARE((after.right - before.right) * direction > 0, dx > 0);
        QCOMPARE((after.bottom - before.bottom) * direction > 0, dy > 0);
        QCOMPARE((window->width() - size.width()) * direction > 0, dx != 0);
        QCOMPARE((window->height() - size.height()) * direction > 0, dy != 0);
    }

    void restoreFromCaption()
    {
        if (!isolated) QSKIP("Requires a private Windows desktop");
        const auto size = window->size();
        auto *grip = window->findChild<QSizeGrip *>("cornerGrip");
        QVERIFY(grip);
        for (const bool maximize : {true, false}) {
            POINT pos{int(window->width()*window->devicePixelRatioF()/2), 24};
            ClientToScreen(hwnd,&pos);
            const auto hit = hitAt(hwnd, pos.x, pos.y);
            QCOMPARE(hit, HTCAPTION);
            SendMessageW(hwnd, WM_NCLBUTTONDBLCLK, hit, MAKELPARAM(pos.x, pos.y));
            QTRY_COMPARE(window->isMaximized(), maximize);
            QCOMPARE(bool(IsZoomed(hwnd)), maximize);
            QTRY_COMPARE_WITH_TIMEOUT(grip->isVisible(), !maximize, 1000);
            QVERIFY(GetWindowLongW(hwnd, GWL_STYLE) & WS_THICKFRAME);
            if (maximize) QCOMPARE(hitWidget(window.get(), {0, 200}), HTCLIENT);
        }
        QCOMPARE(window->size(), size);
    }

    void restoreFrameGeometry()
    {
        if (!isolated) QSKIP("Requires a private Windows desktop");
        window->setGeometry(48, 56, 632, 412);
        QCoreApplication::processEvents();
        const auto initial = window->geometry();
        const auto saved = window->saveGeometry();
        auto *maximize = window->findChild<QToolButton *>("maximize");
        auto *minimize = window->findChild<QToolButton *>("minimize");
        QVERIFY(minimize && maximize);
        const auto label = maximize->accessibleName();
        for (int pass=0; pass<3; ++pass) {
            window->resize(window->minimumSize());
            QVERIFY(window->restoreGeometry(saved));
            maximize->click();
            QTRY_VERIFY(window->isMaximized());
            QVERIFY(maximize->accessibleName()!=label && maximize->toolTip().isEmpty());
            QCOMPARE(hitWidget(maximize,{10,2}),HTCLIENT);
            maximize->click();
            QTRY_VERIFY(!window->isMaximized());
            QCOMPARE(maximize->accessibleName(),label);
            minimize->click();
            QTRY_VERIFY(window->isMinimized());
            window->showNormal();
            QTRY_VERIFY(!window->isMinimized());
            QCoreApplication::processEvents();
            QCOMPARE(window->size(),initial.size());
            RECT frame{};
            QVERIFY(GetWindowRect(hwnd,&frame));
            const auto origin = screenPosition(maximize,{});
            QVERIFY(origin.y-frame.top<=1);
            QCOMPARE(hitWidget(maximize,{10,2}), HTTOP);
        }
    }
};

int main(int argc, char *argv[])
{
    TestDesktop desktop;
    QApplication app(argc, argv);
    WindowTest test(desktop.isolated);
    return QTest::qExec(&test, argc, argv);
}

#include "window_test.moc"
