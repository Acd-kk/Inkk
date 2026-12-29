#pragma once

#include "markdown/markup.h"
#include "ui/theme.h"
#include "render/textstyle.h"
#include "render/typeset.h"
#include <QAbstractTextDocumentLayout>
#include <QScopedValueRollback>
#include <QTextBlock>

namespace inkk {

// Geometry and all display-only formatting live outside the character stream.
// The document stays plain Markdown, even while drawing tables and equations.
class PaperLayout final : public QAbstractTextDocumentLayout
{
    Q_OBJECT
public:
    explicit PaperLayout(QTextDocument *document, const QString &fileLanguage = {});
    [[nodiscard]] QScopedValueRollback<int> managingGeometry();
    void draw(QPainter *p, const PaintContext &context) override;
    int hitTest(const QPointF &point, Qt::HitTestAccuracy accuracy) const override;
    int pageCount() const override { return 1; }
    QSizeF documentSize() const override { return size; }
    QRectF frameBoundingRect(QTextFrame *) const override { return {{}, size}; }
    QRectF blockBoundingRect(const QTextBlock &block) const override;

    void configure(const WritingStyle &style, const QString &base, bool visual, bool focus, int pad, int viewport,
                   const QString &fileLanguage = {});
    void setCaret(int offset);
    void setRawBlock(int first);
    int rawBlock() const { return raw; }
    bool isVisual() const { return visual; }
    bool hasPendingFigures() const { return pendingFigures; }
    const Manuscript &model() const { return book; }
    int lineAt(qreal y) const;
    static int wrappedLineAt(const QTextLayout &layout,qreal localY);
    QRectF rectFor(int line) const;
    QRectF cardRect(const Block &block) const;
    QRectF cellRect(const Block &block, int row, int column) const;
    QPoint cellAt(const Block &block, QPointF pos) const;
    void resizeColumn(const Block &block,int column,qreal dx);
    void resizeRow(const Block &block,int row,int dy);
    void resetTableSize(const Block &block);
    QRectF checkRect(int line) const;
    QRectF copyRect(const Block &block) const;
    QRectF repairRect(const Block &block) const;
    Figure figure(int line) const;
    int visibleStart(int line) const;
    void refresh();

protected:
    void documentChanged(int position, int removed, int added) override;

private:
    bool editingRule(int line) const;
    struct Row {
        qreal y = 0, height = 0, x = 0, markerWidth = 0, extent = 0;
        int skip = 0;
        CodeState continuation = CodeState::None;
    };
    struct InlinePicture {
        int start;
        QSizeF size;
        Figure picture;
    };
    struct Card {
        Figure figure;
        QSizeF display;
        TableData table;
        QList<int> heights;
        QList<qreal> columns;
        QHash<QPair<int,int>,std::shared_ptr<QTextDocument>> richCells;
        QList<std::shared_ptr<const Figure>> leases;
    };
    void reflow(bool parse, int onlyLine = -1, int changedFirst = -1, int changedLast = -1);
    void layoutLine(int index, QTextBlock block, qreal width, const QTextOption &option);
    void measureCard(const Block &b, qreal width);
    void drawCard(QPainter *p, const Block &b) const;
    void drawDecoration(QPainter *p, const Block &b, int i) const;
    QList<QTextLayout::FormatRange> styles(int i, const Block &b, bool display);
    void appendMarkup(int i, QList<QTextLayout::FormatRange> &ranges, bool display);

    WritingStyle style;
    QString base;
    Manuscript book;
    QList<Row> rows;
    QHash<int, Card> cards;
    QHash<int, QList<qreal>> columnWeights;
    QHash<int, QHash<int,int>> rowSizes;
    QHash<int, QList<InlinePicture>> pictures;
    QSizeF size;
    int raw = -1;
    int caret = -1;
    int activeLine = -1;
    int geometryRevision = -1;
    int padding = 0;
    qreal pageWidth = 640;
    qreal laidOutWidth = 0;
    QString language;
    bool visual = true;
    bool focus = false;
    bool layingOut = false;
    bool pendingFigures = false;
};
} // namespace inkk
