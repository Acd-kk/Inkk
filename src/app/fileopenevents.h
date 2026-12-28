#pragma once

#include <QTimer>

namespace inkk {
class MainWindow;

// Finder can send one event per document before the first window is ready.
class FileOpenEvents final : public QObject
{
public:
    FileOpenEvents();
    bool hasPendingFiles() const { return !pending.isEmpty(); }
    void attach(MainWindow &window,bool restoreIfEmpty=false);

private:
    bool eventFilter(QObject *receiver,QEvent *event) override;
    QStringList pending;
    QTimer dispatch;
};
} // namespace inkk
