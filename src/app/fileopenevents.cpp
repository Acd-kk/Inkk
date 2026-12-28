#include "fileopenevents.h"
#include "mainwindow.h"

#include <QApplication>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <utility>

namespace inkk {
FileOpenEvents::FileOpenEvents()
{
    dispatch.setSingleShot(true);
    qApp->installEventFilter(this);
}

bool FileOpenEvents::eventFilter(QObject *receiver,QEvent *event)
{
    if (receiver!=qApp || event->type()!=QEvent::FileOpen) return false;
    const auto url=static_cast<QFileOpenEvent *>(event)->url();
    if (!url.isLocalFile() || !url.host().isEmpty()) return false;
    const QFileInfo info(url.toLocalFile());
    if (!info.isFile() && !info.isDir()) return false;
    pending.append(info.absoluteFilePath());
    dispatch.start(0);
    event->accept();
    return true;
}

void FileOpenEvents::attach(MainWindow &window,bool restoreIfEmpty)
{
    connect(&dispatch,&QTimer::timeout,&window,[this,&window,restoreIfEmpty]() mutable {
        // Don't change tabs behind a save prompt or file chooser.
        if (QApplication::activeModalWidget()) {
            dispatch.start(100);
            return;
        }
        const auto paths=std::exchange(pending,{});
        // A cold launch from Finder can supply the first document as the
        // event loop starts. Restore only when there was no explicit request.
        if (std::exchange(restoreIfEmpty,false) && paths.isEmpty()) window.resumeSession();
        for (const auto &path : paths) window.openExternalFile(path);
    });
    if (restoreIfEmpty || hasPendingFiles()) dispatch.start(0);
}
} // namespace inkk
