#include "mainwindow.h"
#include "export/export.h"
#include "editor/markdowneditor.h"
#include "ui/dialog.h"
#include "ui/formcontrols.h"

#include <QCheckBox>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QThreadPool>
#include <QtConcurrentRun>

namespace inkk {

void MainWindow::publish(const QString &format)
{
    if (!active || active->previewOnly) return;
    editor->finishCell();
    Dialog box(this,tr("导出文稿"));
    box.setObjectName("publish");
    box.setMinimumWidth(476);
    auto *layout = new QFormLayout(box.body());
    layout->setContentsMargins(0,0,0,0);
    layout->setHorizontalSpacing(22);
    layout->setLabelAlignment(Qt::AlignLeft|Qt::AlignVCenter);
    layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    layout->setVerticalSpacing(15);
    auto *label = new QLabel(active->title());
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setObjectName("status");
    label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    layout->addRow(label);
    auto *type = new ChoiceField;
    type->setObjectName("exportFormat");
    type->addItem(tr("PDF 文档"),"pdf");
    type->addItem(tr("Word 文档"),"docx");
    type->addItem(tr("独立 HTML 网页"),"html");
    type->addItem(tr("PNG 长图"),"png");
    layout->addRow(tr("文件格式"),type);
    auto *theme = new ChoiceField;
    theme->addItems({tr("浅色纸张"),tr("当前主题")});
    theme->setCurrentIndex(settings.value("export/theme",0).toInt());
    layout->addRow(tr("排版配色"),theme);
    auto *toc = new QCheckBox(tr("生成章节目录"));
    toc->setChecked(settings.value("export/toc",true).toBool());
    layout->addRow(toc);
    auto *width = new NumberField("exportWidth",tr("长图宽度"),480,1920,
                                  settings.value("export/width",1080).toInt()," px",40);
    auto *widthRow = new QHBoxLayout;
    widthRow->setSpacing(14);
    widthRow->addWidget(new ValueSlider(width),1);
    widthRow->addWidget(width);
    auto *scale = new ChoiceField;
    scale->addItems({"1×","2×","3×"});
    scale->setCurrentIndex(settings.value("export/scale",1).toInt());
    layout->addRow(tr("长图宽度"),widthRow);
    layout->addRow(tr("清晰度"),scale);
    auto *tip = new QLabel;
    tip->setObjectName("status");
    tip->setWordWrap(true);
    layout->addRow(tip);
    const QHash<QString,QString> descriptions{
        {"pdf",tr("A4 纸张，自动分页。标题可生成分级书签。")},
        {"docx",tr("标题、表格和常用公式可以在 Word 中继续编辑。图表以图片嵌入。")},
        {"html",tr("本地图片与图表内嵌在一个离线网页中。")},
        {"png",tr("输出一张连续图片。长文建议使用 1× 或 PDF。")}
    };
    auto update = [&] {
        const auto key = type->currentData().toString();
        tip->setText(descriptions.value(key));
        layout->setRowVisible(widthRow,key=="png");
        layout->setRowVisible(scale,key=="png");
        layout->setRowVisible(toc,key=="pdf" || key=="html");
        toc->setText(key=="pdf" ? tr("生成章节书签") : tr("包含可跳转的目录"));
        box.adjustToContent();
    };
    connect(type,&QComboBox::currentIndexChanged,&box,update);
    box.addButton(Dialog::Cancel);
    box.acceptButton(tr("选择位置…"));
    type->setCurrentIndex(qMax(0,type->findData(format.isEmpty() ? settings.value("export/type","pdf").toString() : format)));
    update();
    if (box.exec() != QDialog::Accepted) return;

    const auto ext = type->currentData().toString();
    const auto home = active->directory();
    const auto folder = home.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) : home;
    auto name = QFileInfo(active->title()).completeBaseName();
    if (name.isEmpty()) name = "Inkk";
    QFileDialog target(this,tr("导出文稿"),folder,type->currentText()+" (*."+ext+")");
    target.setOption(QFileDialog::DontConfirmOverwrite);
    target.setAcceptMode(QFileDialog::AcceptSave);
    target.setDefaultSuffix(ext);
    target.selectFile(name+"."+ext);
    if (target.exec()!=QDialog::Accepted) return;
    const auto file = target.selectedFiles().value(0);
    if (file.isEmpty()) return;
    if (QFileInfo(file).suffix().toLower()!=ext) {
        Dialog::message(this,tr("无法导出"),tr("文件扩展名应为 .%1").arg(ext));
        return;
    }
    for (const auto &n : std::as_const(notes)) {
        if (fileIdentity(n->path)==fileIdentity(file)) {
            Dialog::message(this,tr("无法导出"),tr("不能覆盖正在编辑的文件。"));
            return;
        }
    }
    if (!confirmReplacement(file)) return;
    settings.setValue("export/type",ext);
    settings.setValue("export/theme",theme->currentIndex());
    settings.setValue("export/toc",toc->isChecked());
    settings.setValue("export/width",width->value());
    settings.setValue("export/scale",scale->currentIndex());
    WritingStyle appearance = style;
    if (theme->currentIndex()==0) appearance.colors = themeFor(false,settings.value("family",DefaultFamily).toInt());
    ExportSettings options{toc->isChecked(),width->value(),scale->currentIndex()+1,editor->fileLanguage()};

    Dialog busy(this,tr("正在导出"),Dialog::Busy);
    busy.addText(tr("正在排版 %1").arg(QFileInfo(file).fileName()));
    busy.addProgress();
    QThreadPool workers;
    workers.setMaxThreadCount(1);
    workers.setStackSize(8*1024*1024);
    QFutureWatcher<ExportResult> task;
    connect(&task,&QFutureWatcher<ExportResult>::finished,&busy,&QDialog::accept);
    task.setFuture(QtConcurrent::run(&workers,exportFile,file,editor->source(),home,appearance,options));
    if (!task.isFinished()) {
        // Most documents finish faster than a dialog could be read.
        QEventLoop delay;
        connect(&task,&QFutureWatcher<ExportResult>::finished,&delay,&QEventLoop::quit);
        QTimer::singleShot(220,&delay,&QEventLoop::quit);
        if (!task.isFinished()) delay.exec(QEventLoop::ExcludeUserInputEvents);
        if (!task.isFinished()) busy.exec();
    }
    const auto result = task.result();
    if (!result.ok()) Dialog::message(this,tr("导出失败"),result.error);
    else if (!result.warnings.isEmpty())
        Dialog::message(this,tr("已导出，部分内容使用了文字替代"),result.warnings.join("\n"));
    else notify(tr("已导出 %1").arg(QFileInfo(file).fileName()));
}
} // namespace inkk
