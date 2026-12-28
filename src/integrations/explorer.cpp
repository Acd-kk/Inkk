#include "desktop.h"
#include "traymenu.h"
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QToolTip>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QScreen>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <exdisp.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shobjidl.h>
#include <servprov.h>
#include <shellapi.h>
#endif

namespace inkk::platform {
void dictate(QWidget *field)
{
    if (!field || !field->isVisible() || !field->isEnabled() || !field->window()->isActiveWindow()) return;
    if (auto *text=qobject_cast<QPlainTextEdit *>(field)) {
        if (text->isReadOnly()) return;
        text->moveCursor(QTextCursor::End);
    }
    if (auto *line=qobject_cast<QLineEdit *>(field)) {
        if (line->isReadOnly()) return;
        if (!line->hasSelectedText()) line->end(false);
    }
    field->setFocus(Qt::OtherFocusReason);
#ifdef Q_OS_WIN
    // Let Windows operate its own dictation UI. No app microphone session.
    if (!field->hasFocus() || GetForegroundWindow()!=reinterpret_cast<HWND>(field->window()->winId())) return;
    INPUT keys[4]{};
    for (int i=0;i<4;++i) {
        keys[i].type=INPUT_KEYBOARD;
        keys[i].ki.wVk=(i==0 || i==3)? VK_LWIN : 'H';
        keys[i].ki.dwFlags=i>=2 ? KEYEVENTF_KEYUP : 0;
    }
    if ((GetAsyncKeyState(VK_CONTROL)&0x8000) || (GetAsyncKeyState(VK_MENU)&0x8000)
        || (GetAsyncKeyState(VK_SHIFT)&0x8000) || SendInput(4,keys,sizeof(INPUT))!=4)
        QToolTip::showText(field->mapToGlobal(QPoint(0,0)),QObject::tr("请按 Win+H 启动系统听写。"),field);
#endif
}
#ifdef Q_OS_WIN
namespace {
template<typename T> struct ComPtr {
    T *p = nullptr;
    ComPtr() = default;
    ComPtr(const ComPtr &)=delete;
    ComPtr &operator=(const ComPtr &)=delete;
    ~ComPtr() { if(p) p->Release(); }
    T *operator->() const { return p; }
};

QString windowClass(HWND window)
{
    wchar_t name[100]{};
    GetClassNameW(window,name,100);
    return QString::fromWCharArray(name);
}

QString selectedFile(IDispatch *window)
{
    if (!window) return {};
    ComPtr<IServiceProvider> services;
    if (FAILED(window->QueryInterface(IID_PPV_ARGS(&services.p)))) return {};
    ComPtr<IShellBrowser> browser;
    if (FAILED(services->QueryService(SID_STopLevelBrowser,IID_PPV_ARGS(&browser.p)))) return {};
    ComPtr<IShellView> view;
    if (FAILED(browser->QueryActiveShellView(&view.p))) return {};
    HWND pane=nullptr;
    if (SUCCEEDED(view->GetWindow(&pane)) && pane && !IsWindowVisible(pane)) return {};
    ComPtr<IDataObject> selection;
    if (FAILED(view->GetItemObject(SVGIO_SELECTION,IID_PPV_ARGS(&selection.p)))) return {};
    FORMATETC format{CF_HDROP,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};
    STGMEDIUM data{};
    if (FAILED(selection->GetData(&format,&data))) return {};
    QString path;
    auto drop = static_cast<HDROP>(data.hGlobal);
    if (DragQueryFileW(drop,0xffffffff,nullptr,0)==1) {
        const auto length = DragQueryFileW(drop,0,nullptr,0);
        if (length>0 && length<32767) {
            std::wstring buffer(length+1,L'\0');
            if (DragQueryFileW(drop,0,buffer.data(),length+1)==length)
                path = QString::fromWCharArray(buffer.c_str());
        }
    }
    ReleaseStgMedium(&data);
    if (path.startsWith("\\\\")) return {};
    return QDir::fromNativeSeparators(path);
}

QString selectionFromShell(HWND front,bool desktop)
{
    ComPtr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows,nullptr,CLSCTX_LOCAL_SERVER,IID_PPV_ARGS(&windows.p)))) return {};
    if (desktop) {
        VARIANT empty{};
        long id=0;
        ComPtr<IDispatch> item;
        if (FAILED(windows->FindWindowSW(&empty,&empty,SWC_DESKTOP,&id,SWFO_NEEDDISPATCH,&item.p))) return {};
        return selectedFile(item.p);
    }
    long n = 0;
    if (FAILED(windows->get_Count(&n))) return {};
    for (long i=0;i<n;++i) {
        VARIANT index{};
        index.vt=VT_I4;
        index.lVal=i;
        ComPtr<IDispatch> disp;
        if (FAILED(windows->Item(index,&disp.p)) || !disp.p) continue;
        ComPtr<IWebBrowser2> browser;
        if (FAILED(disp->QueryInterface(IID_PPV_ARGS(&browser.p)))) continue;
        SHANDLE_PTR handle=0;
        if (FAILED(browser->get_HWND(&handle)) || reinterpret_cast<HWND>(handle)!=front) continue;
        auto path = selectedFile(disp.p);
        if (!path.isEmpty()) return path;
    }
    return {};
}

QString menuKey(bool background)
{
    return "HKEY_CURRENT_USER\\Software\\Classes\\Directory\\"+
        QString(background?"Background\\":"")+"shell\\Inkk.OpenFolder";
}
QString executable() { return QDir::toNativeSeparators(QCoreApplication::applicationFilePath()); }
} // namespace

QRect trayOverflow(QScreen *screen,QPoint anchor)
{
    if (!screen) return {};
    // On Windows only the screen-relative offset is scaled by Qt. Keep
    // negative monitor origins intact when converting the shell's pixels.
    const QPoint origin=screen->geometry().topLeft();
    const auto scale=screen->devicePixelRatio();
    const auto point=origin+(anchor-origin)*scale;
    for (auto name : {L"TopLevelWindowForOverflowXamlIsland",L"NotifyIconOverflowWindow"}) {
        HWND panel=nullptr;
        while ((panel=FindWindowExW(nullptr,panel,name,nullptr))) {
            RECT r{};
            if (!IsWindowVisible(panel) || !GetWindowRect(panel,&r) ||
                !PtInRect(&r,{point.x(),point.y()})) continue;
            const QPoint topLeft=origin+(QPoint(r.left,r.top)-origin)/scale;
            return {topLeft,QSize(qRound((r.right-r.left)/scale),qRound((r.bottom-r.top)/scale))};
        }
    }
    return {};
}

QString explorerSelection(bool &held)
{
    // Opt-in only. Check Space exclusively while a shell file pane owns focus.
    // No keyboard hook, key suppression, clipboard, or global shortcut registration.
    const auto front = GetForegroundWindow();
    const auto klass = windowClass(front);
    const bool desktop = klass=="Progman" || klass=="WorkerW";
    if (!desktop && klass!="CabinetWClass" && klass!="ExploreWClass") {held=false;return {};}
    GUITHREADINFO gui{};
    gui.cbSize=sizeof(gui);
    if (!GetGUIThreadInfo(GetWindowThreadProcessId(front,nullptr),&gui) || !gui.hwndFocus ||
        gui.hwndCaret || gui.flags & (GUI_INMENUMODE|GUI_POPUPMENUMODE|GUI_INMOVESIZE)) return {};
    const auto focus = windowClass(gui.hwndFocus);
    if (focus!="DirectUIHWND" && focus!="SysListView32" && focus!="SHELLDLL_DefView") return {};
    if (!(GetAsyncKeyState(VK_SPACE)&0x8000)) {held=false;return {};}
    if (held) return {};
    held=true;
    if (GetKeyState(VK_CONTROL)<0 || GetKeyState(VK_SHIFT)<0 || GetKeyState(VK_MENU)<0) return {};
    auto file = selectionFromShell(front,desktop);
    return GetForegroundWindow()==front ? file : QString();
}

bool hasContextMenu()
{
    QSettings key(menuKey(false),QSettings::NativeFormat);
    return key.value("InkkOwner").toString()==executable();
}

bool contextMenu(bool enabled)
{
    const auto exe=executable();
    for (bool background : {false,true}) {
        QSettings key(menuKey(background),QSettings::NativeFormat);
        const auto owner = key.value("InkkOwner").toString();
        if (!owner.isEmpty() && owner!=exe && !enabled) continue;
        if (owner.isEmpty() && (!key.allKeys().isEmpty() || !key.childGroups().isEmpty())) return false;
        if (enabled) {
            key.setValue("InkkOwner",exe);
            key.setValue("Default",QObject::tr("用 Inkk 打开文件夹"));
            key.setValue("Icon","\""+exe+"\",0");
            key.setValue("command/Default","\""+exe+"\" \""+QString(background?"%V":"%1")+"\"");
        } else if (owner==exe) {
            key.remove("command");
            key.remove("Icon");
            key.remove("Default");
            key.remove("InkkOwner");
        }
        key.sync();
        if (key.status()!=QSettings::NoError) return false;
        if (!enabled && owner==exe) {
            const auto sub=menuKey(background).section('\\',1).toStdWString();
            RegDeleteKeyW(HKEY_CURRENT_USER,sub.c_str());
        }
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED,SHCNF_IDLIST,nullptr,nullptr);
    return true;
}
#else
QRect trayOverflow(QScreen *,QPoint) {return {};}
QString explorerSelection(bool &) {return {};}
bool hasContextMenu() {return false;}
bool contextMenu(bool) {return false;}
#endif
} // namespace inkk::platform
