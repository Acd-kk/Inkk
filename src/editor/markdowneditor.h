#pragma once

#include <QTextEdit>
#include "markdown/markup.h"
#include "ui/theme.h"
#include "render/typeset.h"

namespace inkk {
class PaperLayout;
class SourceGutter;

class MarkdownEditor final : public QTextEdit
{
    Q_OBJECT
public:
    explicit MarkdownEditor(QWidget *parent = nullptr);
    void load(const QString &text);
    QString source() const;
    QList<Heading> headings() const;
    void setAppearance(bool dark, int pixels);
    void configure(const WritingStyle &style, const QString &directory, bool visual,
                   bool focusParagraph, bool typewriter, bool pair = true, const QString &fileLanguage = {});
    void attach(QTextDocument *doc, const QString &fileLanguage = {}, const QString &base = {}, bool live = true);
    QString fileLanguage() const { return language; }
    const Manuscript &manuscript() const;
    const WritingStyle &writingStyle() const { return style; }
    bool isVisual() const { return visual; }
    void revealSource(int first);
    void replaceRange(int start, int end, const QString &text, int caret = -1);
    void moveBlock(int from, int to);
    void moveCurrent(int direction);
    void editTable(int line, QPoint cell = {});
    void finishCell();
    void showTableEditor(int line, QPoint cell);
    void ensureWritingPosition();
    void pastePlainText();
    void showBlockTools(const QPoint &point, int line);
    void jumpTo(int position);
    QString linkAtPosition(QPointF viewportPoint) const;

signals:
    void slashRequested();
    void diagramRepairRequested();
    void figureRequested(const inkk::Figure &figure, const QString &source, int line);
    void assetPasted(QImage image);
    void localLinkRequested(const QString &target);
    void inputEdited();
    void editLinkRequested();
    void openDocumentRequested(const QString &path);
    void zoomRequested(int delta);

protected:
    bool event(QEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    bool canInsertFromMimeData(const QMimeData *source) const override;
    void resizeEvent(QResizeEvent *event) override;
    void insertFromMimeData(const QMimeData *source) override;

private:
    void updatePage();
    void avoidHiddenPrefix();
    void leaveBlock(int line);
    bool paired(const QString &text, bool backspace = false);
    bool handleBlockKey(QKeyEvent *event);
    enum class GridDrag { None, Select, MoveRow, MoveColumn, Width, Height };
    GridDrag tableTarget(int line,QPointF position,QPoint &cell) const;
    bool startTableDrag(QMouseEvent *event);
    bool moveTableDrag(QMouseEvent *event);
    bool finishTableDrag(QMouseEvent *event);
    void paintTableTools(QPainter &p);
    bool gridKey(QKeyEvent *event);
    void copyGrid(bool markdown = false);
    void pasteGrid(QString text,bool clear = false);
    QPointF toDocument(const QPointF &point) const;
    QString linkAt(QPointF position) const;
    QRect handleRect(int line) const;
    PaperLayout *paper = nullptr;
    SourceGutter *numbers = nullptr;
    QMetaObject::Connection lineCountConnection;
    WritingStyle style;
    QString directory;
    QString language; // Empty for Markdown, including its source view.
    bool visual = true;
    bool focusParagraph = false;
    bool typewriter = false;
    bool autoPair = true;
    bool pairedFence = false;
    int hovered = -1;
    QPoint gripPointer{-1,-1};
    int dragFrom = -1;
    int dragTo = -1;
    QPoint pressed;
    GridDrag gridDrag = GridDrag::None;
    int gridLine = -1;
    QPoint gridStart,gridEnd,gridCursor;
    bool gridSelected = false;
    bool changing = false;
};

} // namespace inkk
