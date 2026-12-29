#pragma once

#include <QTimer>
#include <memory>

namespace inkk {
class MainWindow;

// Finder and the desktop launcher can supply documents before the first
// window is ready, or while a save/replace prompt is active.
class FileOpenEvents final : public QObject
{
public:
    FileOpenEvents();
    ~FileOpenEvents() override;
    bool listenForDocuments();
    static bool forwardDocuments(const QStringList &paths);
    bool hasPendingFiles() const { return !pending.isEmpty(); }
    void attach(MainWindow &window,bool restoreIfEmpty=false);

private:
    struct Receiver;
    std::unique_ptr<Receiver> receiver;
    bool eventFilter(QObject *receiver,QEvent *event) override;
    QStringList pending;
    QTimer dispatch;
};
} // namespace inkk
