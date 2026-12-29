#include "mainwindow.h"
#include "markdown/markup.h"
#include "ui/appearance.h"
#include "editor/markdowneditor.h"
#include "editor/linkpopup.h"
#include "ui/searchbar.h"
#include "ui/dialog.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QPushButton>
#include <QSaveFile>
#include <QScreen>
#include <QScrollArea>
#include <QShortcut>
#include <QTextBlock>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <limits>

namespace inkk {
namespace {
QString assetName(const QString &root, const QString &extension)
{
    auto dir = QDir(root);
    if (!dir.mkpath("assets") || !dir.cd("assets") || QFileInfo(dir.path()).isSymLink()
        || QFileInfo(dir.path()).isJunction() || !dir.canonicalPath().startsWith(QDir(root).canonicalPath()))
        return {};
    return dir.filePath("inkk-" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(12) + "." + extension);
}

// body is the original text inside ](...), including the optional title.
QString linkDestination(QString next, const QString &body, const QString &previous)
{
    if (!body.isEmpty() && next==previous) return body;
    // inlineSpans decodes escaped parentheses. Walk the corresponding source
    // units to keep the title, its quotes and the exact separating whitespace.
    const auto destinationEnd=[&](qsizetype end) {
        for (const auto ch:previous) {
            if (end>=body.size()) break;
            if ((ch=='(' || ch==')') && body.at(end)=='\\') ++end;
            ++end;
        }
        return end;
    };
    if (body.startsWith('<')) {
        const auto close=destinationEnd(1);
        if (close<body.size() && body.at(close)=='>')
            return "<"+next.replace("<","%3C").replace(">","%3E")+body.mid(close);
    }
    const auto end=destinationEnd(0);
    next.replace(" ","%20");
    const bool escaped=end>previous.size();
    next.replace("(",escaped ? "\\(" : "%28").replace(")",escaped ? "\\)" : "%29");
    return next+body.mid(end);
}

} // namespace

void MainWindow::insertAssetPath(QString relative, QString alt)
{
    if (view == Preview) switchView(Edit);
    alt=escapeLinkLabel(alt);
    const auto url = QString::fromLatin1(QUrl::toPercentEncoding(relative,"/","()"));
    auto c = editor->textCursor();
    const auto prefix = c.atBlockStart() ? "" : "\n";
    const auto suffix = c.atBlockEnd() ? "" : "\n";
    c.insertText(QString("%1![%2](%3)%4").arg(prefix,alt,url,suffix));
    editor->setTextCursor(c);
    editor->setFocus();
}

void MainWindow::insertImage(const QString &name)
{
    auto path = name;
    if (path.isEmpty())
        path = QFileDialog::getOpenFileName(this,tr("插入图片"),active->directory(),
            tr("图片 (*.png *.jpg *.jpeg *.gif *.webp *.bmp *.tif *.tiff)"));
    if (path.isEmpty()) return;
    const QFileInfo file(path);
    if (!file.isFile() || file.size() > 64*1024*1024 || QImageReader::imageFormat(path).isEmpty()) {
        notify(tr("无法读取此图片或文件超过 64 MB"));
        return;
    }
    if (active->path.isEmpty() && !save()) return;
    const QDir base(active->directory());
    auto relative = base.relativeFilePath(file.canonicalFilePath());
    if (relative.startsWith("../") || QDir::isAbsolutePath(relative)) {
        const auto destination = assetName(base.path(),file.suffix().toLower());
        if (destination.isEmpty() || !QFile::copy(file.absoluteFilePath(),destination)) {
            Dialog::message(this,tr("插入失败"),tr("无法复制图片到文稿旁的 assets 目录。"));
            return;
        }
        relative = base.relativeFilePath(destination);
    }
    insertAssetPath(relative,file.completeBaseName());
}

void MainWindow::pasteAsset(const QImage &image)
{
    if (image.isNull() || (active->path.isEmpty() && !save())) return;
    const auto root = active->directory();
    const auto path = assetName(root,"png");
    QSaveFile target(path);
    if (path.isEmpty() || !target.open(QIODevice::WriteOnly) || !image.save(&target,"PNG") || !target.commit()) {
        Dialog::message(this,tr("粘贴失败"),tr("无法在 assets 目录保存图片。"));
        return;
    }
    insertAssetPath(QDir(root).relativeFilePath(path),tr("图片"));
}

void MainWindow::updateBubble()
{
    if (!editor || !active) return;
    if (!editor->textCursor().hasSelection() || !editor->fileLanguage().isEmpty() || loading || view == Preview || focused
        || QApplication::mouseButtons().testFlag(Qt::LeftButton) || expandedGraph
        || browsing() || !search->isHidden() || !settings.value("bubble",true).toBool()) {
        if (bubble) bubble->hide();
        return;
    }
    if (!bubble) {
        bubble = new QFrame(editor->viewport());
        bubble->setObjectName("bubble");
        auto *row = new QHBoxLayout(bubble);
        row->setContentsMargins(5,4,5,4);
        row->setSpacing(0);
        const QList<QPair<Glyph,QString>> items{
            {Glyph::Bold,"bold"}, {Glyph::Italic,"italic"}, {Glyph::Underline,"underline"},
            {Glyph::Strike,"strike"}, {Glyph::Marker,"highlight"}, {Glyph::Code,"code"}, {Glyph::Link,"link"},
            {Glyph::Chat,"rewrite"}
        };
        for (const auto &[glyph,key] : items) {
            auto *a = action[key];
            auto *button = toolButton(glyph,a->text()+"\t"+a->shortcut().toString(),17);
            row->addWidget(button);
            setGlyph(button,glyph);
            connect(button,&QToolButton::clicked,a,&QAction::trigger);
        }
        bubble->adjustSize();
    }
    auto c=editor->textCursor();
    const auto end=c.selectionEnd();
    c.setPosition(c.selectionStart());
    const auto first=editor->cursorRect(c);
    c.setPosition(end);
    const auto last=editor->cursorRect(c);
    const auto bounds=editor->viewport()->rect();
    if (bubble->width()>bounds.width() || last.bottom()<0 || first.top()>bounds.bottom()) {
        bubble->hide();
        return;
    }
    const int center=qAbs(first.center().y()-last.center().y())<=4
        ? (first.x()+last.x())/2 : first.x()+bubble->width()/2;
    const int x=qBound(0,center-bubble->width()/2,bounds.width()-bubble->width());
    const int y=first.top()>=bubble->height()+8 ? first.top()-bubble->height()-7 : last.bottom()+7;
    if (y+bubble->height()>bounds.height()) {
        bubble->hide();
        return;
    }
    bubble->move(x,y);
    bubble->show();
    bubble->raise();
}

void MainWindow::editLink()
{
    if (view == Preview) switchView(Edit);
    auto c = editor->textCursor();
    auto title = c.selectedText();
    const auto revision=editor->document()->revision();
    QString target,rawLabel,body;
    bool wiki = false;
    const auto block = c.block();
    const auto line = block.text();
    for (const auto &span : inlineSpans(line)) {
        if ((span.mark == Mark::Link || span.mark == Mark::Wiki) &&
            c.selectionStart() >= block.position()+span.start && c.selectionEnd() <= block.position()+span.end) {
            title = line.mid(span.innerStart,span.innerEnd-span.innerStart);
            target = span.target;
            wiki = span.mark == Mark::Wiki;
            if (!wiki) {
                rawLabel=title;
                if (line.at(span.start)=='<') body=line.mid(span.start,span.end-span.start);
                else {
                    title=unescapeLinkLabel(title);
                    body=line.mid(span.innerEnd+2,span.end-span.innerEnd-3);
                }
            }
            c.setPosition(block.position()+span.start);
            c.setPosition(block.position()+span.end,QTextCursor::KeepAnchor);
            break;
        }
    }
    Dialog popup(this,tr("插入或编辑链接…"),Dialog::Popover);
    popup.setObjectName("linkPopup");
    auto *form = new QFormLayout(popup.body());
    form->setContentsMargins(0,0,0,0);
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(10);
    auto *label = new QLineEdit;
    auto *url = new QLineEdit;
    for (auto *field:{label,url}) field->setMaxLength(std::numeric_limits<int>::max());
    label->setText(title);
    url->setText(target);
    label->setObjectName("linkLabel");
    url->setObjectName("linkUrl");
    url->setPlaceholderText(wiki ? tr("文档标题") : tr("https:// 或 相对路径.md"));
    form->addRow(tr("显示文字"),label);
    form->addRow(tr("链接地址"),url);
    if (!target.isEmpty()) {
        auto *remove = popup.addButton(Dialog::Discard,tr("移除链接"));
        connect(remove,&QPushButton::clicked,&popup,[&]{popup.done(Dialog::Alternate);});
    }
    popup.addButton(Dialog::Cancel);
    popup.acceptButton();
    popup.adjustSize();
    popup.placeAtCursor(editor);
    if (!title.isEmpty()) {url->setFocus();url->selectAll();}
    const auto result = popup.exec();
    if (!result || c.document()!=editor->document() || revision!=editor->document()->revision()) return;
    const bool sameLabel=label->text()==title;
    const bool sameUrl=url->text()==target;
    if (result==QDialog::Accepted && sameLabel && sameUrl) {
        editor->setFocus();
        return;
    }
    const auto next=sameUrl ? target : url->text().trimmed();
    if (!sameLabel) title=label->text().trimmed();
    if (title.isEmpty()) title=next;
    if (result == Dialog::Alternate || next.isEmpty()) c.insertText(title);
    else if (wiki) c.insertText("[["+next+(title == next ? "" : "|"+title)+"]]");
    else {
        const auto text=sameLabel && !body.isEmpty() ? rawLabel : escapeLinkLabel(title);
        c.insertText("["+text+"]("+linkDestination(next,body,target)+")");
    }
    editor->setTextCursor(c);
    editor->setFocus();
}

void MainWindow::showFigure(const Figure &fig,const QString &source,int line)
{
    Dialog box(this,tr("查看图像"));
    auto *col = box.column();
    auto *view = new QScrollArea;
    view->setAlignment(Qt::AlignCenter);
    auto *image = new QLabel;
    image->setScaledContents(true);
    image->setPixmap(QPixmap::fromImage(fig.pixels));
    view->setWidget(image);
    col->addWidget(view,1);
    auto *row = new QHBoxLayout;
    col->addLayout(row);
    auto *level = new QLabel;
    double scale = 1;
    auto resize = [&](double zoom) {
        scale = qBound(.05,zoom,10.);
        image->resize((fig.size*scale).toSize());
        level->setText(QString::number(qRound(100*scale))+"%");
    };
    auto fit = [&] {
        resize(qMin(1.,qMin((view->viewport()->width()-12)/fig.size.width(),(view->viewport()->height()-12)/fig.size.height())));
    };
    auto button = [&](QString text,auto run) {
        auto *b = new QPushButton(text);
        row->addWidget(b);
        connect(b,&QPushButton::clicked,&box,run);
    };
    button("−",[&]{resize(scale/1.3);});
    row->addWidget(level);
    button("+",[&]{resize(scale*1.3);});
    button(tr("适应"),fit);
    button("100%",[&]{resize(1);});
    row->addStretch();
    button(tr("复制图像"),[&]{
        auto *mime = new QMimeData;
        mime->setImageData(fig.pixels);
        if (!fig.svg.isEmpty()) mime->setData("image/svg+xml",fig.svg);
        QApplication::clipboard()->setMimeData(mime);
    });
    button(tr("复制源码"),[&]{QApplication::clipboard()->setText(source);});
    button(tr("编辑源码"),[&]{box.accept();});
    box.resize(qMin(width()-40,1120),qMin(height()-35,850));
    QTimer::singleShot(0,&box,fit);
    if (box.exec() == QDialog::Accepted) {
        if (this->view == Preview) switchView(Edit);
        editor->revealSource(line);
    }
}

void MainWindow::showInsertMenu()
{
    if (view == Preview) switchView(Edit);
    struct Option {
        QString name, keywords;
        Glyph glyph;
        QString insert, example;
    };
    const QString fence(3,QChar(96));
    QList<Option> items{
        {tr("一级标题"),"heading h1 #",Glyph::Heading,"# |","# "+tr("一级标题")},
        {tr("二级标题"),"heading h2 ##",Glyph::Heading,"## |","## "+tr("二级标题")},
        {tr("三级标题"),"heading h3 ###",Glyph::Heading,"### |","### "+tr("三级标题")},
        {tr("任务清单"),"todo check task",Glyph::Task,"- [ ] |",tr("- [x] 收集资料\n- [ ] 整理笔记")},
        {tr("无序列表"),"list bullet",Glyph::List,"- |",tr("- 第一项\n- 第二项")},
        {tr("有序列表"),"number list",Glyph::Numbered,"1. |",tr("1. 准备\n2. 开始")},
        {tr("引用"),"quote",Glyph::Quote,"> |",tr("> 记录一句值得回味的话。")},
        {tr("表格"),"table grid",Glyph::Table,tr("| 项目 | 说明 |\n| --- | --- |\n|  |  |\n"),{}},
        {tr("代码块"),"code",Glyph::Code,fence+"\n|\n"+fence+"\n",fence+"cpp\nint n = 42;\n"+fence},
        {tr("数学公式"),"math latex tex",Glyph::Formula,"$$\nE=mc^2|\n$$\n","$$\nE=mc^2\n$$"},
        {tr("流程图"),"diagram mermaid flowchart",Glyph::Diagram,fence+"mermaid\nflowchart LR\n  A --> B|\n"+fence+"\n",{}},
        {tr("插入图片"),"image photo",Glyph::Image,{},tr("选择本地图片，或直接粘贴截图。")},
        {tr("分隔线"),"rule horizontal",Glyph::Minimize,"\n---\n|","---"},
        {tr("脚注"),"footnote",Glyph::Block,"[^1]: |",tr("[^1]: 补充说明")},
        {tr("双向链接"),"wiki link",Glyph::Link,"[[|]]",tr("[[关联笔记]]")},
        {tr("备注"),"note callout",Glyph::Quote,"> [!NOTE]\n> |",tr("> [!NOTE]\n> 记录背景信息。")},
        {tr("提示"),"tip callout",Glyph::Quote,"> [!TIP]\n> |",tr("> [!TIP]\n> 一个小技巧。")},
        {tr("重要"),"important callout",Glyph::Quote,"> [!IMPORTANT]\n> |",tr("> [!IMPORTANT]\n> 请先阅读。")},
        {tr("警告"),"warning callout",Glyph::Quote,"> [!WARNING]\n> |",tr("> [!WARNING]\n> 留意这一步。")},
        {tr("注意"),"caution callout",Glyph::Quote,"> [!CAUTION]\n> |",tr("> [!CAUTION]\n> 操作不可撤销。")}
    };
    const auto chart=[&](QString name,QString content) {
        const auto keywords="mermaid diagram "+content.section('\n',0,0);
        items.append({name,keywords,Glyph::Diagram,fence+"mermaid\n"+content+"|\n"+fence+"\n",{}});
    };
    chart(tr("时序图"),"sequenceDiagram\n  A->>B: Hello\n  B-->>A: Hi");
    chart(tr("思维导图"),"mindmap\n  root((Idea))\n    Story\n      A\n      B\n    Art");
    chart(tr("饼图"),"pie showData\n  \"A\" : 6\n  \"B\" : 3\n  \"C\" : 1");
    chart(tr("甘特图"),"gantt\n  dateFormat YYYY-MM-DD\n  section Plan\n  Draft :a1, 2026-01-01, 3d\n  Review :after a1, 2d");
    chart(tr("时间线"),"timeline\n  2025 : A\n  2026 : B\n  2027 : C");
    chart(tr("用户旅程"),"journey\n  section Edit\n  Write: 5: A\n  Review: 3: B\n  Publish: 5: A, B");
    chart(tr("象限图"),"quadrantChart\n  A: [0.25, 0.3]\n  B: [0.7, 0.8]");
    chart(tr("桑基图"),"sankey-beta\nA,B,75\nA,C,25\nB,D,75\nC,D,25");
    chart(tr("柱状图"),"xychart-beta\n  x-axis [Jan, Feb, Mar]\n  bar [12, 20, 15]");
    chart(tr("类图"),"classDiagram\n  Media <|-- Book\n  Book : +String title");
    chart(tr("实体关系图"),"erDiagram\n  AUTHOR ||--o{ BOOK : writes");
    chart(tr("状态图"),"stateDiagram-v2\n  [*] --> Draft\n  Draft --> Public\n  Public --> [*]");
    chart(tr("Git 分支图"),"gitGraph\n  commit\n  branch draft\n  commit\n  checkout main\n  merge draft");
    auto *popup = new Dialog(this,tr("搜索内容块    /"),Dialog::Popover);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setObjectName("insertMenu");
    auto *layout = popup->column();
    auto *query = new QLineEdit;
    query->setObjectName("slashFilter");
    query->setPlaceholderText(popup->windowTitle());
    layout->addWidget(query);
    auto *row = new QHBoxLayout;
    layout->addLayout(row,1);
    auto *list = new QListWidget;
    list->setObjectName("slashList");
    list->setFocusPolicy(Qt::NoFocus);
    list->setFixedWidth(qBound(148,editor->screen()->availableGeometry().width()/3,192));
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setIconSize({17,17});
    list->viewport()->setCursor(Qt::PointingHandCursor);
    row->addWidget(list);
    auto *example = new MarkdownEditor;
    auto sample = style;
    sample.size = 14;
    example->configure(sample,{},true,false,false);
    example->setAttribute(Qt::WA_TransparentForMouseEvents);
    example->setReadOnly(true);
    example->setFocusPolicy(Qt::NoFocus);
    row->addWidget(example,1);
    auto choose = [=](int index) {
        if (index < 0) {
            example->load(tr("按 Enter 插入输入的文字。"));
            return;
        }
        const auto &item = items.at(list->item(index)->data(Qt::UserRole).toInt());
        auto content = item.example.isEmpty() ? item.insert : item.example;
        if (item.glyph != Glyph::Table && content.contains('|')) content.remove(content.lastIndexOf('|'),1);
        example->load(content);
    };
    connect(list,&QListWidget::currentRowChanged,popup,choose);
    auto refresh = [=,this](QString filter) {
        list->clear();
        for (int i = 0; i < items.size(); ++i) {
            const auto &op = items[i];
            if (!(op.name + " " + op.keywords).contains(filter,Qt::CaseInsensitive)) continue;
            auto *it = new QListWidgetItem(icon(op.glyph,style.colors.subtle,17),op.name,list);
            it->setSizeHint({0,qMax(34,list->fontMetrics().height()+10)});
            it->setToolTip(op.name);
            it->setData(Qt::UserRole,i);
        }
        list->setCurrentRow(0);
        if (!list->count()) choose(-1);
    };
    connect(query,&QLineEdit::textChanged,popup,refresh);
    for (auto key : {Qt::Key_Up,Qt::Key_Down})
        new QShortcut(key,popup,[=] {
            if (list->count())
                list->setCurrentRow((list->currentRow()+(key == Qt::Key_Up ? -1 : 1)+list->count())%list->count());
        });
    connect(list,&QListWidget::itemClicked,popup,&QDialog::accept);
    connect(query,&QLineEdit::returnPressed,popup,&QDialog::accept);
    connect(popup,&QDialog::accepted,this,[=,this] {
        // The popup can still own the active window when accepted. Restore
        // the document window before the queued note completion runs.
        if (QApplication::focusWindow()!=windowHandle()) activateWindow();
        editor->setFocus(Qt::PopupFocusReason);
        if (!list->currentItem()) {
            editor->insertPlainText("/"+query->text());
            return;
        }
        auto item = items[list->currentItem()->data(Qt::UserRole).toInt()];
        if (item.glyph == Glyph::Image) {
            QTimer::singleShot(0,this,[this]{insertImage();});
            return;
        }
        const auto c = editor->textCursor();
        const auto before = c.atBlockStart() ? QString() : QString("\n");
        auto text = before + item.insert;
        const int offset = item.glyph == Glyph::Table ? int(before.size()) : int(text.lastIndexOf('|'));
        if (item.glyph != Glyph::Table && offset>=0) text.remove(offset,1);
        const int line = c.blockNumber()+int(!before.isEmpty());
        editor->replaceRange(c.selectionStart(),c.selectionEnd(),text,c.selectionStart()+offset);
        // Popovers post focus changes while closing. Complete only once the
        // slash menu has gone, so that those events don't dismiss the list.
        if (item.glyph==Glyph::Link)
            connect(popup,&QObject::destroyed,linkPopup,&LinkPopup::complete,Qt::QueuedConnection);
        if (editor->isVisual()) {
            if (item.glyph == Glyph::Table) editor->editTable(line,{0,1});
            if (item.glyph == Glyph::Formula || item.glyph == Glyph::Diagram) editor->revealSource(line);
        }
    });
    refresh({});
    popup->setPanelSize({514,352},list);
    popup->placeAtCursor(editor);
    popup->show();
    query->setFocus();
}

} // namespace inkk
