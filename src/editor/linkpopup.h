#pragma once

#include "workspace/notelinks.h"
#include <QFrame>
#include <QTimer>
#include <functional>

class QListWidget;
class QLabel;
class QTextBrowser;

namespace inkk {
class MarkdownEditor;

// A child of the document area, so typing and IME focus stay in QTextEdit.
class LinkPopup final : public QFrame
{
    Q_OBJECT
public:
    using Snapshot = std::function<QPair<QString,Library>()>;
    LinkPopup(MarkdownEditor *editor,QTextBrowser *preview,QWidget *parent,Snapshot data);
    void reset();
    void complete();

protected:
    bool eventFilter(QObject *target,QEvent *event) override;

private:
    void choose(bool section=false);
    void hover(QWidget *viewport,QPoint pos);
    void showExcerpt();
    void place(const QRect &anchor,QSize size);
    QRect caret() const;
    MarkdownEditor *editor;
    QTextBrowser *preview;
    Snapshot snapshot;
    QListWidget *list;
    QLabel *title,*body,*hint;
    QTimer delay;
    NoteLinks links;
    QString source;
    QString hovered;
    QPoint pointer;
    QWidget *hoverView = nullptr;
    QWidget *lastView = nullptr;
    QPoint lastPoint;
    int start = -1;
    int savedPosition = -1;
    bool suggesting = false;
    bool movedInList = false;
};
} // namespace inkk
