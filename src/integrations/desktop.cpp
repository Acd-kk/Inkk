#include "desktop.h"
#include "traymenu.h"
#include "ui/appearance.h"
#include "documents/documentio.h"
#include "preview/markdownpreview.h"
#include "documents/session.h"

#include <QAction>
#include <QApplication>
#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QScrollBar>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QToolButton>
#include <algorithm>

namespace inkk {

namespace {
void activate(QWidget *window)
{
    // showNormal() would also drop the maximized/full-screen state.
    if (window->isMinimized()) window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
    window->show();
    window->raise();
    window->activateWindow();
}
}

QuickLook::QuickLook(QWidget *parent) : QDialog(parent)
{
    setObjectName("quickLook");
    setWindowFlags(Qt::Dialog|Qt::WindowTitleHint|Qt::WindowCloseButtonHint|Qt::WindowMaximizeButtonHint);
    setMinimumSize(470,315);
    auto *col = new QVBoxLayout(this);
    col->setContentsMargins(20,13,20,16);
    col->setSpacing(10);
    auto *row = new QHBoxLayout;
    auto *previous = toolButton(Glyph::Left,tr("上一篇"),16);
    auto *next = toolButton(Glyph::Right,tr("下一篇"),16);
    row->addWidget(previous);
    row->addWidget(next);
    name = new QLabel;
    name->setObjectName("filename");
    name->setTextFormat(Qt::PlainText);
    name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    row->addWidget(name,1);
    auto *open = new QPushButton(tr("在标签页中打开"));
    open->setDefault(true);
    row->addWidget(open);
    col->addLayout(row);
    preview = new MarkdownPreview;
    preview->setFocusPolicy(Qt::NoFocus);
    col->addWidget(preview,1);
    auto *keys=new QLabel(tr("← → 切换文件     Enter 打开     空格关闭"));
    keys->setObjectName("status");
    keys->setAlignment(Qt::AlignCenter);
    col->addWidget(keys);
    connect(previous,&QToolButton::clicked,this,[this]{ step(-1); });
    connect(next,&QToolButton::clicked,this,[this]{ step(1); });
    connect(open,&QPushButton::clicked,this,[this]{
        const auto file = current;
        accept();
        emit editRequested(file);
    });
    new QShortcut(Qt::Key_Left,this,previous,&QToolButton::click);
    new QShortcut(Qt::Key_Right,this,next,&QToolButton::click);
    new QShortcut(Qt::Key_Up,this,previous,&QToolButton::click);
    new QShortcut(Qt::Key_Down,this,next,&QToolButton::click);
    for (const int direction : {-1,1}) {
        new QShortcut(direction<0 ? Qt::Key_Home : Qt::Key_End,this,[this,direction] {
            preview->verticalScrollBar()->triggerAction(direction<0
                ? QAbstractSlider::SliderToMinimum : QAbstractSlider::SliderToMaximum);
        });
        new QShortcut(direction<0 ? Qt::Key_PageUp : Qt::Key_PageDown,this,[this,direction] {
            if (preview->fileContent().paged()) preview->filePage(direction);
            else preview->verticalScrollBar()->triggerAction(direction<0
                ? QAbstractSlider::SliderPageStepSub : QAbstractSlider::SliderPageStepAdd);
        });
    }
    new QShortcut(Qt::Key_Space,this,this,&QDialog::reject);
    new QShortcut(Qt::Key_Return,this,open,&QPushButton::click);
    new QShortcut(Qt::Key_Enter,this,open,&QPushButton::click);
    const auto area=screen()->availableGeometry();
    resize(QSize(860,770).boundedTo(area.size()-QSize(80,85)));
}

void QuickLook::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    updateName();
}

void QuickLook::updateName()
{
    const auto full=QFileInfo(current).fileName();
    name->setAccessibleName(full);
    name->setText(name->fontMetrics().elidedText(full,Qt::ElideMiddle,name->contentsRect().width()));
}

bool QuickLook::load(const QString &path)
{
    TextFile file;
    QString err;
    const auto info = QFileInfo(path);
    if (!info.isFile() || !info.isReadable()) return false;
    const bool text=readFile(path,file,err);
    current = info.absoluteFilePath();
    setWindowTitle(tr("快速预览 · %1").arg(info.fileName()));
    updateName();
    name->setToolTip(current);
    if (text) preview->display(file.text,info.absolutePath(),style,Resolve::Background,
                               isMarkdown(path) ? QString() : textLanguage(path));
    else preview->displayFile(current,style,0,0,0,0,true);
    preview->moveCursor(QTextCursor::Start);
    preview->verticalScrollBar()->setValue(0);
    return true;
}

void QuickLook::step(int direction)
{
    // Don't enumerate the entire folder just to show one document. Rebuild
    // the list on first navigation and when files are added or removed.
    const auto folder=QFileInfo(current).absoluteDir();
    const auto stamp=QFileInfo(folder.absolutePath()).lastModified().toMSecsSinceEpoch();
    if (siblings.isEmpty() || folderStamp!=stamp) {
        folderStamp=stamp;
        siblings=folder.entryList(QDir::Files|QDir::NoSymLinks|QDir::Readable,QDir::Unsorted);
        const auto file=QFileInfo(current).fileName();
        if (!siblings.contains(file)) siblings.append(file);
        QCollator collator;
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        collator.setNumericMode(true);
        std::sort(siblings.begin(),siblings.end(),[&](const auto &left,const auto &right){
            const int order=collator.compare(left,right);
            return order==0 ? left<right : order<0;
        });
        for (auto &entry:siblings) entry=folder.absoluteFilePath(entry);
    }
    const int index = siblings.indexOf(current);
    if (index<0 || siblings.size()<2) return;
    for (int i=1;i<siblings.size();++i) {
        const int next = (index+direction*i+siblings.size())%siblings.size();
        if ((previewFormat(siblings[next]) || isTextFile(siblings[next])) && load(siblings[next])) break;
    }
}

bool QuickLook::openDocument(const QString &path,const WritingStyle &appearance)
{
    style=appearance;
    applyTheme(this,style.colors);
    if (!load(path)) return false;
    siblings.clear();
    activate(this);
    return true;
}

Desktop::Desktop(QWidget *widget) : QObject(widget), owner(widget), tray(new QSystemTrayIcon(this))
{
    tray->setIcon(icon(Glyph::Logo,Qt::white,32));
    tray->setToolTip("Inkk");
    auto *menu = new TrayMenu(tray,widget);
    menu->addAction(tr("显示 Inkk"),this,&Desktop::showWindow);
    auto *create=menu->addAction(tr("新建文稿"),this,[this]{showWindow();emit newRequested();});
    menu->addSeparator();
    auto *quit=menu->addAction(tr("退出 Inkk"),this,&Desktop::exitRequested);
    connect(menu,&QMenu::aboutToShow,this,[create,quit]{
        const bool ready=!QApplication::activeModalWidget();
        create->setEnabled(ready);
        quit->setEnabled(ready);
    });
    tray->setContextMenu(menu);
    connect(tray,&QSystemTrayIcon::activated,this,[this](auto reason) {
        if (reason==QSystemTrayIcon::Trigger || reason==QSystemTrayIcon::DoubleClick) showWindow();
    });
    connect(&tick,&QTimer::timeout,this,&Desktop::pollExplorer);
}

void Desktop::showWindow()
{
    activate(owner);
    if (auto *dialog=QApplication::activeModalWidget();dialog && owner->isAncestorOf(dialog))
        activate(dialog);
}

void Desktop::configure(bool enabled,bool peek)
{
    stay = enabled && QSystemTrayIcon::isSystemTrayAvailable();
    tray->setVisible(stay);
    tick.stop();
    held=false;
#ifdef Q_OS_WIN
    if (peek) {
        if (!lock) {
            const auto dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
            if (dir.isEmpty() || !QDir().mkpath(dir)) return;
            lock = std::make_unique<QLockFile>(dir+"/quicklook.lock");
            lock->setStaleLockTime(0);
        }
        tick.start(lock->isLocked() || lock->tryLock() ? 55 : 2000);
    } else lock.reset();
#endif
}

void Desktop::pollExplorer()
{
    if (!lock) return;
    if (!lock->isLocked()) {
        if (!lock->tryLock()) return;
        tick.setInterval(55);
    }
    if (QApplication::activeModalWidget()) return;
    const auto path=platform::explorerSelection(held);
    if (!path.isEmpty() && (previewFormat(path) || isTextFile(path))) emit previewRequested(path);
}

bool Desktop::canHide() const { return stay && tray->isVisible() && QSystemTrayIcon::isSystemTrayAvailable(); }
bool Desktop::shellMenu() const { return platform::hasContextMenu(); }
bool Desktop::setShellMenu(bool enabled) { return platform::contextMenu(enabled); }

void Desktop::showPreview(const QString &file,const WritingStyle &style)
{
    if (!look) {
        look = new QuickLook(owner);
        connect(look,&QuickLook::editRequested,this,[this](const QString &path) {
            showWindow();
            emit openRequested(path);
        });
    }
    look->openDocument(file,style);
}
} // namespace inkk
