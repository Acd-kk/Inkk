#pragma once
#include "ui/theme.h"
#include <QDialog>
#include <QLockFile>
#include <QPointer>
#include <QTimer>
#include <memory>

class QLabel;
class QSystemTrayIcon;

namespace inkk {
class MarkdownPreview;

class QuickLook final : public QDialog
{
    Q_OBJECT
public:
    explicit QuickLook(QWidget *parent);
    bool openDocument(const QString &path,const WritingStyle &style);
    QString path() const { return current; }
signals:
    void editRequested(const QString &path);
private:
    void resizeEvent(QResizeEvent *event) override;
    void updateName();
    void step(int direction);
    bool load(const QString &path);
    MarkdownPreview *preview;
    QLabel *name;
    WritingStyle style;
    QString current;
    QStringList siblings;
    qint64 folderStamp=-1;
};

class Desktop final : public QObject
{
    Q_OBJECT
public:
    explicit Desktop(QWidget *owner);
    void configure(bool stay,bool peek);
    bool canHide() const;
    bool shellMenu() const;
    bool setShellMenu(bool enabled);
    void showPreview(const QString &file,const WritingStyle &style);
    void showWindow();

signals:
    void openRequested(const QString &path);
    void previewRequested(const QString &path);
    void newRequested();
    void exitRequested();

private:
    void pollExplorer();
    QWidget *owner;
    QSystemTrayIcon *tray;
    QPointer<QuickLook> look;
    QTimer tick;
    std::unique_ptr<QLockFile> lock;
    bool stay = false;
    bool held = false;
};
namespace platform {
QString explorerSelection(bool &held);
bool hasContextMenu();
bool contextMenu(bool enabled);
void dictate(QWidget *field);
} // namespace platform
} // namespace inkk
