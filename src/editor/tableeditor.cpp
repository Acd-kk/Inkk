#include "markdowneditor.h"
#include "paperlayout.h"
#include "markdown/tableops.h"
#include "ui/dialog.h"
#include "ui/shortcuts.h"

#include <QApplication>
#include <QClipboard>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <functional>

namespace inkk {
namespace {

class CellInput final : public QLineEdit
{
public:
    using QLineEdit::QLineEdit;
    std::function<void(QString, int)> commit;
    std::function<void(QString)> pasteRange;

    void finish(int step)
    {
        if (!commit) return;
        auto callback = std::move(commit);
        setObjectName({});
        hide();
        deleteLater();
        if (step != -2)
            callback(text(), step);
    }

protected:
    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::ShortcutOverride) {
            auto *key = static_cast<QKeyEvent *>(e);
            if (key->key() == Qt::Key_Escape || (!key->modifiers().testFlag(Qt::ControlModifier)
                && (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab))) {
                e->accept();
                return true;
            }
        }
        if (e->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(e);
            if (key->matches(QKeySequence::Paste) && pasteRange) {
                const auto text = QApplication::clipboard()->text();
                if (text.contains('\t') || text.trimmed().contains('\n')) {
                    finish(-2);
                    pasteRange(text);
                    return true;
                }
            }
            switch (key->key()) {
            case Qt::Key_Escape: finish(-2); return true;
            case Qt::Key_Tab: finish(1); return true;
            case Qt::Key_Backtab: finish(-1); return true;
            case Qt::Key_Return: case Qt::Key_Enter:
                finish(key->modifiers().testFlag(Qt::ControlModifier) ? 3 : 2);
                return true;
            default: break;
            }
        }
        return QLineEdit::event(e);
    }
    void focusOutEvent(QFocusEvent *event) override
    {
        QLineEdit::focusOutEvent(event);
        if (event->reason() != Qt::PopupFocusReason)
            finish(0);
    }
};

QString cell(QTableWidget *grid, int r, int c)
{
    const auto *item = grid->item(r, c);
    return item ? item->text() : QString();
}

TableData collect(QTableWidget *grid, const QList<Qt::Alignment> &align, bool selection)
{
    TableData out;
    QList<int> rows, cols;
    const auto *selected = grid->selectionModel();
    for (int i = 0; i < grid->rowCount(); ++i) {
        const int r = grid->verticalHeader()->logicalIndex(i);
        if (!selection || selected->rowIntersectsSelection(r))
            rows << r;
    }
    for (int j = 0; j < grid->columnCount(); ++j) {
        const int c = grid->horizontalHeader()->logicalIndex(j);
        if (!selection || selected->columnIntersectsSelection(c)) {
            cols << c;
            out.alignment << align.at(c);
        }
    }
    for (int r : rows) {
        QStringList values;
        for (int c : cols)
            values << ((!selection || selected->isSelected(grid->model()->index(r,c))) ? cell(grid,r,c) : QString());
        out.rows.append(values);
    }
    return out;
}

void copyCells(QTableWidget *grid, const QList<Qt::Alignment> &align, bool markdown)
{
    copyTableSelection(collect(grid, align, true),markdown);
}
} // namespace

void copyTableSelection(const TableData &table, bool markdown)
{
    if (table.rows.isEmpty()) return;
    QStringList plain;
    QString html = "<table>";
    for (const auto &row : table.rows) {
        html += "<tr>";
        QStringList cells;
        int col = 0;
        for (const auto &text : row) {
            const auto alignment = table.alignment[col++];
            const auto a = alignment == Qt::AlignHCenter ? "center" : alignment == Qt::AlignRight ? "right" : "left";
            QTextDocument formatted;
            formatted.setMarkdown(text, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub)
                                         | QTextDocument::MarkdownNoHTML);
            const auto body = formatted.toHtml().section("<body", -1).section('>', 1).section("</body>", 0, 0);
            html += "<td align=\"" + QString(a) + "\">" + body + "</td>";
            cells << formatted.toPlainText();
        }
        html += "</tr>";
        plain << cells.join('\t');
    }
    auto *mime = new QMimeData;
    mime->setText(markdown ? table.markdown() : plain.join('\n'));
    if (!markdown) mime->setHtml(html + "</table>");
    QApplication::clipboard()->setMimeData(mime);
}

void MarkdownEditor::finishCell()
{
    if (auto *input = findChild<QLineEdit *>("cellInput"))
        static_cast<CellInput *>(input)->finish(0);
}

void MarkdownEditor::editTable(int line, QPoint pos)
{
    finishCell();
    const auto &book = manuscript();
    if (line < 0 || line >= book.lines.size()) return;
    const auto b = book.at(line);
    if (b.kind != Kind::Table) return;
    const auto t = book.table(b);
    const int col = qBound(0, pos.x(), int(t.alignment.size()) - 1);
    const int row = qBound(0, pos.y(), int(t.rows.size()) - 1);
    const auto rect = paper->cellRect(b, row, col);
    if (rect.width() < 68) {
        showTableEditor(line, pos);
        return;
    }
    auto *bar = verticalScrollBar();
    if (rect.bottom() > bar->value() + viewport()->height())
        bar->setValue(qCeil(rect.bottom()) - viewport()->height() + 10);
    if (rect.top() < bar->value())
        bar->setValue(qFloor(rect.top()) - 10);
    auto *input = new CellInput(viewport());
    input->setObjectName("cellInput");
    input->setAccessibleName(tr("第 %1 行，第 %2 列").arg(row+1).arg(col+1));
    input->setGeometry(rect.translated(0, -bar->value()).toAlignedRect());
    // Formula measurements may arrive while this cell is being edited.
    connect(paper,&QAbstractTextDocumentLayout::update,input,[this,b,row,col,input,bar] {
        if (!input->isVisible()) return;
        const auto rect=paper->cellRect(b,row,col);
        if (rect.isValid()) input->setGeometry(rect.translated(0,-bar->value()).toAlignedRect());
    });
    input->setFont(style.body(style.size - 1));
    input->setText(t.rows[row][col]);
    input->show();
    input->setFocus();
    input->selectAll();
    input->pasteRange = [this,b,row,col,doc=document(),rev=document()->revision()](QString text) {
        if (document()!=doc || document()->revision()!=rev) return;
        gridLine=b.first;
        gridStart=gridEnd=QPoint(col,row);
        gridSelected=true;
        pasteGrid(std::move(text));
        setFocus();
    };
    connect(bar, &QScrollBar::valueChanged, input, [input] { input->finish(0); });
    input->commit = [this, b, row, col, doc=document(), rev = document()->revision()](const QString &value, int step) {
        if (document()!=doc || document()->revision() != rev || b.first >= manuscript().lines.size()) return;
        auto data = manuscript().table(b);
        if (row >= data.rows.size() || col >= data.alignment.size()) return;
        const bool edit = data.rows[row][col] != value;
        int r = row + (step == 2), c = col + (step >= 2 ? 0 : step);
        if (c < 0) { --r; c = data.alignment.size() - 1; }
        if (c >= data.alignment.size()) { ++r; c = 0; }
        const bool add = r == data.rows.size();
        if (edit || add) {
            const auto start = manuscript().start(b);
            const auto text = changeCell(manuscript(),b,{col,row},value,add);
            replaceRange(start, manuscript().end(b), text, start);
        }
        if (step==3) {
            leaveBlock(b.first);
            return;
        }
        if (step && r >= 0)
            QTimer::singleShot(0, this, [this, b, r, c, doc=document(),revision=document()->revision()] {
                if (doc==document() && doc->revision()==revision) editTable(b.first, {c,r});
            });
        else if (step)
            setFocus();
    };
}

void MarkdownEditor::showTableEditor(int line, QPoint pos)
{
    finishCell();
    const auto &m = manuscript();
    if (line < 0 || line >= m.lines.size() || m.at(line).kind != Kind::Table) return;
    const auto b = m.at(line);
    const auto data = m.table(b);
    auto align = data.alignment;
    Dialog dialog(this,tr("表格布局"));
    dialog.resize(812,510);
    auto *column = dialog.column();
    column->setSpacing(12);
    auto *tools = new QHBoxLayout;
    column->addLayout(tools);
    auto *grid = new QTableWidget(data.rows.size(), align.size());
    grid->setAlternatingRowColors(true);
    grid->setSelectionMode(QAbstractItemView::ExtendedSelection);
    grid->setSelectionBehavior(QAbstractItemView::SelectItems);
    grid->setWordWrap(true);
    grid->horizontalHeader()->setDefaultSectionSize(150);
    grid->verticalHeader()->setDefaultSectionSize(38);
    for (auto *header : {grid->horizontalHeader(), grid->verticalHeader()}) {
        header->setSectionsMovable(true);
        header->setFirstSectionMovable(true);
        header->setSectionResizeMode(QHeaderView::Interactive);
        connect(header, &QHeaderView::sectionHandleDoubleClicked, &dialog, [header](int section) {
            header->resizeSection(section, header->defaultSectionSize());
        });
    }
    const auto setAlignment = [&](int col, Qt::Alignment alignment) {
        align[col] = alignment;
        for (int i = 0; i < grid->rowCount(); ++i) {
            if (!grid->item(i,col))
                grid->setItem(i,col,new QTableWidgetItem);
            grid->item(i,col)->setTextAlignment(alignment | Qt::AlignVCenter);
        }
    };
    for (int j = 0; j < align.size(); ++j) {
        for (int i = 0; i < data.rows.size(); ++i)
            grid->setItem(i, j, new QTableWidgetItem(data.rows[i][j]));
        setAlignment(j, align[j]);
    }
    grid->setCurrentCell(qBound(0, pos.y(), grid->rowCount()-1), qBound(0, pos.x(), grid->columnCount()-1));
    const auto add = [&](const QString &text, auto callback) {
        auto *button = new QPushButton(text);
        button->setAutoDefault(false);
        tools->addWidget(button);
        connect(button, &QPushButton::clicked, &dialog, callback);
    };
    add(tr("+ 行"), [=] { grid->insertRow(grid->currentRow()+1); });
    add(tr("− 行"), [=] { if (grid->rowCount() > 1) grid->removeRow(grid->currentRow()); });
    add(tr("+ 列"), [&] {
        if (grid->columnCount() >= 100) return;
        const int c = grid->currentColumn()+1;
        grid->insertColumn(c);
        align.insert(c, Qt::AlignLeft);
    });
    add(tr("− 列"), [&] {
        if (grid->columnCount() <= 1 || grid->currentColumn() < 0) return;
        align.removeAt(grid->currentColumn());
        grid->removeColumn(grid->currentColumn());
    });
    tools->addStretch();
    const auto apply = [&](Qt::Alignment a) {
        for (int c = 0; c < grid->columnCount(); ++c)
            if (grid->selectionModel()->columnIntersectsSelection(c)) setAlignment(c, a);
    };
    add(tr("左对齐"), [&] { apply(Qt::AlignLeft); });
    add(tr("居中"), [&] { apply(Qt::AlignHCenter); });
    add(tr("右对齐"), [&] { apply(Qt::AlignRight); });
    column->addWidget(grid, 1);
    auto *hint = new QLabel(tr("拖动行列标题可排序，拖动边界调整大小。%1 或 Shift 可多选。").arg(shortcuts::primary));
    hint->setObjectName("status");
    column->addWidget(hint);
    auto *copy = dialog.addButton(Dialog::Extra,tr("复制 Markdown"));
    connect(copy, &QPushButton::clicked, &dialog, [&] { copyCells(grid, align, true); });
    new QShortcut(QKeySequence::Copy, grid, [&] { copyCells(grid, align, false); }, Qt::WidgetShortcut);
    new QShortcut(QKeySequence::Paste, grid, [&] {
        const auto values = QApplication::clipboard()->text().split('\n');
        int r = grid->currentRow();
        const int first = grid->currentColumn();
        if (r < 0 || first < 0) return;
        for (const auto &line : values) {
            if (r >= 1999) break;
            if (r >= grid->rowCount()) grid->insertRow(r);
            int c = first;
            for (auto value : line.split('\t')) {
                if (c >= 100) break;
                if (c == grid->columnCount()) { grid->insertColumn(c); align << Qt::AlignLeft; }
                grid->setItem(r,c++,new QTableWidgetItem(value.remove('\r')));
            }
            ++r;
        }
    }, Qt::WidgetShortcut);
    dialog.addButton(Dialog::Cancel);
    dialog.acceptButton();
    if (dialog.exec() == QDialog::Accepted) {
        const auto next = collect(grid, align, false);
        if (next.rows != data.rows || next.alignment != data.alignment)
            replaceRange(m.start(b), m.end(b), next.markdown(), m.start(b));
    }
}
} // namespace inkk
