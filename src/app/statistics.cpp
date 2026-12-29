#include "mainwindow.h"
#include "documents/textmetrics.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "ui/appearance.h"
#include "ui/dialog.h"

#include <QApplication>
#include <QClipboard>
#include <QGridLayout>
#include <QLabel>
#include <QLocale>
#include <QScreen>
#include <QToolButton>
#include <QVBoxLayout>

namespace inkk {

void MainWindow::showStatistics()
{
    if (!active || active->previewOnly) return;
    const bool reading=view==Preview || (view==Split && preview->textCursor().hasSelection() &&
        (preview->hasFocus() || !editor->textCursor().hasSelection()));
    const auto cursor=reading ? preview->textCursor() : editor->textCursor();
    const bool selection=cursor.hasSelection();
    const auto whole=measureText(editor->document()->toRawText());
    const auto part=selection ? measureText(cursor.selectedText()) : TextMetrics{};
    Dialog box(this,tr("文稿统计"),Dialog::Popover);
    box.setAttribute(Qt::WA_NoMouseReplay);
    box.setObjectName("documentStatistics");
    auto *column=box.column();
    column->setSpacing(9);
    auto *header=new QHBoxLayout;
    auto *title=new QLabel(box.windowTitle());
    auto font=title->font();
    font.setWeight(QFont::DemiBold);
    title->setFont(font);
    auto *copy=toolButton(Glyph::Copy,tr("复制统计"),16);
    copy->setObjectName("copyStatistics");
    copy->setFocusPolicy(Qt::TabFocus);
    auto *close=toolButton(Glyph::Close,tr("关闭"),16);
    close->setFocusPolicy(Qt::TabFocus);
    header->addWidget(title);
    header->addStretch();
    header->addWidget(copy);
    header->addWidget(close);
    column->addLayout(header);
    setGlyph(copy,Glyph::Copy);
    setGlyph(close,Glyph::Close);

    auto *table=new QGridLayout;
    table->setColumnStretch(0,1);
    table->setHorizontalSpacing(24);
    table->setVerticalSpacing(10);
    column->addLayout(table);
    auto cell=[&](int row,int col,const QString &label) {
        auto *text=new QLabel(label);
        text->setTextFormat(Qt::PlainText);
        text->setAlignment(Qt::AlignVCenter|(col ? Qt::AlignRight : Qt::AlignLeft));
        if (row==0 || col==0) text->setObjectName("status");
        table->addWidget(text,row,col);
    };
    QStringList lines;
    const auto addRow=[&](const QString &name,const QString &all,const QString &picked) {
        const int index=lines.size();
        cell(index,0,name);
        cell(index,1,all);
        QStringList fields{name,all};
        if (selection) {
            cell(index,2,picked);
            fields.append(picked);
        }
        lines.append(fields.join('\t'));
    };
    const QLocale locale;
    auto number=[&](const QString &name,int TextMetrics::*member) {
        addRow(name,locale.toString(whole.*member),locale.toString(part.*member));
    };
    addRow({},tr("全文"),tr("选区"));
    number(tr("字词"),&TextMetrics::words);
    number(tr("字符（不含空白）"),&TextMetrics::nonSpace);
    number(tr("字符（含空白）"),&TextMetrics::characters);
    number(tr("段落"),&TextMetrics::paragraphs);
    number(tr("行数"),&TextMetrics::lines);
    const auto minutes=[&](const TextMetrics &value){return tr("%1 分钟").arg(value.readingMinutes());};
    addRow(tr("预计阅读"),minutes(whole),minutes(part));
    connect(copy,&QToolButton::clicked,&box,[&] {
        QApplication::clipboard()->setText(lines.join('\n'));
        box.accept();
    });
    connect(close,&QToolButton::clicked,&box,&QDialog::reject);
    box.ensurePolished();
    box.adjustToContent();
    const auto size=box.sizeHint().expandedTo({(selection ? 324 : 268)+2*Dialog::Shadow,0});
    box.setPanelSize(size-QSize(2*Dialog::Shadow,2*Dialog::Shadow));
    const auto where=statsLabel->mapToGlobal(QPoint(0,0));
    const auto screen=statsLabel->screen()->availableGeometry();
    const int x=where.x()-Dialog::Shadow;
    const int y=where.y()-box.height()+Dialog::Shadow-5;
    box.move(qBound(screen.left(),x,qMax(screen.left(),screen.right()-box.width()+1)),
             qBound(screen.top(),y,qMax(screen.top(),screen.bottom()-box.height()+1)));
    box.exec();
}

} // namespace inkk
