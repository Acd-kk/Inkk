#include "app/mainwindow.h"
#include "ui/dialog.h"
#include "assistant/assistantpanel.h"
#include "editor/markdowneditor.h"
#include "editor/paperlayout.h"
#include "ui/theme.h"
#include "ui/sidebarsurface.h"
#include "ui/folderview.h"
#include "ui/appearance.h"
#include "app/language.h"
#include "formula_tables.h"
#include "preview_samples.h"
#include "reading_sample.h"
#include "field_sample.h"
#include "export/export.h"
#include "preview/markdownpreview.h"

#include <QPainter>
#include <QBuffer>
#include <QDataStream>
#include <QSaveFile>
#include <QApplication>
#include <QAction>
#include <QTabBar>
#include <QTextBrowser>
#include <QFile>
#include <QLineEdit>
#include <QListWidget>
#include <QTreeWidget>
#include <QDir>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QMenu>
#include <QScreen>
#include <QScrollBar>
#include <QMouseEvent>
#include <cstring>

using namespace inkk;

static bool exportIcon()
{
    const QList<int> sizes{16,20,24,32,40,48,64,128,256};
    QByteArray payload;
    QSaveFile out("gallery/inkk.ico");
    if (!out.open(QIODevice::WriteOnly)) return false;
    QDataStream header(&out);
    header.setByteOrder(QDataStream::LittleEndian);
    header << quint16(0) << quint16(1) << quint16(sizes.size());
    for (const int size : sizes) {
        const auto image=icon(Glyph::Logo,Qt::white,size).pixmap(QSize(size,size),1.0);
        if (image.width()!=size) return false;
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        if (!image.save(&buffer,"PNG")) return false;
        if (size==128) image.save("gallery/icon.png");
        header << quint8(size) << quint8(size) << quint16(0) << quint16(1) << quint16(32)
               << quint32(data.size()) << quint32(6+16*sizes.size()+payload.size());
        payload.append(data);
    }
    return out.write(payload)==payload.size() && out.commit();
}

// A short manuscript and the actual popup windows, at the desktop scale.
static int details(MainWindow &window)
{
    auto *editor = window.findChild<MarkdownEditor *>();
    editor->load("\n# ADA AWD\nDADADADADA\n\nDAD\n\nDA");
    auto *paper = static_cast<PaperLayout *>(editor->document()->documentLayout());
    auto *page = editor->viewport();
    auto capture = [](QWidget *w, QString name, QRect clip = {}) {
        if (clip.isEmpty()) clip = w->rect();
        return w->grab(clip).save("gallery/" + name + ".png");
    };
    QTest::qWait(140);
    const int top = qRound(paper->rectFor(1).top()) - editor->verticalScrollBar()->value();
    auto hover = [&](int x) {
        QPointF pos(x,top + 27);
        QMouseEvent move(QEvent::MouseMove,pos,page->mapToGlobal(pos),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(page,&move);
    };
    QRect crop(page->x()-22, page->y()+top-6, 282, 252);
    hover(42);
    if (!capture(editor, "typing", crop)) return 3;
    hover(16);
    if (!capture(editor, "grip", crop)) return 3;
    for (auto *menu : window.findChildren<QMenu *>()) menu->setAttribute(Qt::WA_DontShowOnScreen);
    auto popup = [&](const char *button, QString name) {
        window.findChild<QToolButton *>(button)->click();
        QTest::qWait(50);
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!menu) {
            for (auto *candidate : window.findChildren<QMenu *>())
                if (candidate->isVisible()) { menu = candidate; break; }
        }
        if (!menu) return false;
        const bool ok = capture(menu,name);
        menu->setActiveAction(menu->actions().at(1));
        capture(menu,name+"-active");
        menu->hide();
        for (auto *child : menu->findChildren<QMenu *>()) {
            if (child->objectName()=="recentMenu") continue;
            child->popup(window.mapToGlobal(QPoint(30,30)));
            QCoreApplication::processEvents();
            capture(child,name+"-"+child->objectName());
            child->hide();
        }
        return ok;
    };
    if (!popup("moreButton","menu") || !popup("fileMenuButton","file-menu")) return 4;
    auto context = [&](QString name) {
        std::unique_ptr<QMenu> menu(editor->createStandardContextMenu());
        menu->setAttribute(Qt::WA_DontShowOnScreen);
        menu->popup(window.mapToGlobal(QPoint(30,30)));
        QCoreApplication::processEvents();
        capture(menu.get(),name);
        menu->hide();
    };
    context("context");
    window.findChild<QAction *>("action.theme")->trigger();
    context("context-dark");
    if (!popup("moreButton","menu-dark") || !capture(editor, "typing-dark", crop)) return 5;
    return 0;
}

// QWidget::grab() alone cannot see the platform popup's frame or its
// composition against the app. This opt-in check samples just our test menu.
static int screenMenus(MainWindow &window)
{
    auto capture = [&window](const char *buttonName, QString name) {
        auto *button=window.findChild<QToolButton *>(buttonName);
        button->click();
        QTest::qWait(170);
        auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!menu || !menu->isVisible() || menu->parentWidget()!=&window) return false;
        const int outset=6-menu->style()->pixelMetric(QStyle::PM_MenuPanelWidth,nullptr,menu);
        const QRect area=menu->frameGeometry().adjusted(-outset,-outset,outset,outset);
        const QRect client(window.mapToGlobal(QPoint()),window.size());
        if (!client.contains(area) || !menu->screen()->geometry().contains(area)) return false;
        if (QApplication::topLevelAt(area.center())!=menu) return false;
        for (const auto &corner : {area.topLeft(),area.topRight(),area.bottomLeft(),area.bottomRight()}) {
            auto *owner=QApplication::topLevelAt(corner);
            if (owner!=&window && owner!=menu) return false;
        }
        auto *screen=menu->screen();
        const auto origin=area.topLeft()-screen->geometry().topLeft();
        const auto pixels=screen->grabWindow(0,origin.x(),origin.y(),area.width(),area.height());
        const bool saved=!pixels.isNull() && pixels.save("gallery/screen-"+name+".png");
        if (!saved) return false;
        // Inspect the display pixels just inside all four rounded corners.
        // A black rectangle outside the radius is invisible to QWidget::grab.
        const auto image=pixels.toImage();
        const int offset=qRound(6*pixels.devicePixelRatio());
        const auto face=image.rect().adjusted(offset,offset,-offset,-offset);
        for (const auto &point : {face.topLeft(),face.topRight(),face.bottomLeft(),face.bottomRight()}) {
            if (image.pixelColor(point).lightness() < (name.endsWith("-dark") ? 8 : 160)) return false;
        }
        if (name=="more") {
            auto *sub=window.findChild<QMenu *>("findMenu");
            menu->setActiveAction(sub->menuAction());
            QTest::keyClick(menu,Qt::Key_Right);
            QTest::qWait(110);
            if (!sub->isVisible()) return false;
            const auto subArea=sub->frameGeometry().adjusted(-outset,-outset,outset,outset);
            const auto pair=area.united(subArea);
            if (!client.contains(pair) || QApplication::topLevelAt(subArea.center())!=sub) return false;
            const auto pos=pair.topLeft()-screen->geometry().topLeft();
            if (!screen->grabWindow(0,pos.x(),pos.y(),pair.width(),pair.height()).save("gallery/screen-nested.png"))
                return false;
            QTest::keyClick(sub,Qt::Key_Escape);
        }
        menu->hide();
        QTest::qWait(45);
        return true;
    };
    QApplication::setEffectEnabled(Qt::UI_AnimateMenu,false);
    QApplication::setEffectEnabled(Qt::UI_FadeMenu,false);
    QTest::qWait(200);
    if (!capture("fileMenuButton","file") || !capture("moreButton","more")) return 6;
    window.findChild<QAction *>("action.theme")->trigger();
    if (!capture("fileMenuButton","file-dark") || !capture("moreButton","more-dark")) return 7;
    return 0;
}

// Drive the same actions as a real close request. In screen mode only
// capture pixels owned by the test window and its current modal.
static int dialogs(MainWindow &window, bool onScreen)
{
    auto *editor=window.findChild<MarkdownEditor *>();
    auto trigger=[&](QString key) { window.findChild<QAction *>("action."+key)->trigger(); };
    auto sample=[&](QString name,auto open) {
        bool ok=false;
        QTimer capture;
        capture.setSingleShot(true);
        QObject::connect(&capture,&QTimer::timeout,&window,[&] {
            auto *box=qobject_cast<Dialog *>(QApplication::activeModalWidget());
            if (!box) box=qobject_cast<Dialog *>(QApplication::activePopupWidget());
            if (!box) {
                for (auto *child:window.findChildren<Dialog *>())
                    if (child->isVisible()) { box=child; break; }
            }
            if (!box) {
                if (auto *other=QApplication::activeModalWidget()) other->close();
                return;
            }
            const auto panel=box->frameGeometry();
            const auto client=QRect(window.mapToGlobal(QPoint()),window.size());
            const auto clip=panel.adjusted(-14,-12,14,12);
            QPixmap pixels;
            if (!onScreen) {
                const auto scale=box->devicePixelRatioF();
                pixels=QPixmap(clip.size()*scale);
                pixels.setDevicePixelRatio(scale);
                pixels.fill(window.palette().color(QPalette::Window));
                QPainter p(&pixels);
                if (client.contains(clip))
                    p.drawPixmap(QPoint(),window.grab(clip.translated(-client.topLeft())));
                p.drawPixmap(panel.topLeft()-clip.topLeft(),box->grab());
            } else if (client.contains(clip) && QApplication::topLevelAt(panel.center())==box) {
                auto *screen=box->screen();
                bool own=screen->geometry().contains(clip);
                for (auto p : {clip.topLeft(),clip.topRight(),clip.bottomLeft(),clip.bottomRight()})
                    own=own && QApplication::topLevelAt(p)==&window;
                if (own) {
                    const auto pos=clip.topLeft()-screen->geometry().topLeft();
                    pixels=screen->grabWindow(0,pos.x(),pos.y(),clip.width(),clip.height());
                }
            }
            const QString path=QString("gallery/")+(onScreen?"screen-":"")+"dialog-"+name+".png";
            ok=!pixels.isNull() && pixels.save(path);
            qInfo()<<name<<panel.size()<<ok;
            if (onScreen && ok) {
                const auto im=pixels.toImage();
                const int dx=qRound(30*pixels.devicePixelRatio()),dy=qRound(28*pixels.devicePixelRatio());
                const auto face=im.rect().adjusted(dx,dy,-dx,-dy);
                for (auto p : {face.topLeft(),face.topRight(),face.bottomLeft(),face.bottomRight()}) {
                    if (im.pixelColor(p).lightness()<(box->property("dark").toBool() ? 8 : 108)) ok=false;
                }
            }
            box->reject();
        });
        capture.start(onScreen ? 185 : 65);
        open();
        return ok;
    };
    QTest::qWait(140);
    editor->insertPlainText("# 雨过南桥\n\n末班渡船刚刚离开，岸边的灯亮了。");
    if (!sample("save",[&]{trigger("close");})) return 10;
    if (onScreen) {
        if (!sample("trash",[&]{ Dialog::confirm(&window,QStringLiteral("将文件移到回收站？"),
            QStringLiteral("D:\\手记\\四月的雨.md"),QStringLiteral("移到回收站")); })) return 11;
    } else {
        for (const auto *key : {"export","preferences","assistantConfig","imageHost","quick","palette","link"}) {
            if (!sample(key,[&]{trigger(key);})) return 12;
        }
        if (!sample("insert",[&]{trigger("insert"); QTest::qWait(110);})) return 16;
        editor->moveCursor(QTextCursor::End);
        editor->moveCursor(QTextCursor::StartOfBlock,QTextCursor::KeepAnchor);
        if (!sample("rewrite",[&]{trigger("rewrite");})) return 17;
        editor->moveCursor(QTextCursor::End);
        if (!sample("long",[&]{ Dialog::message(&window,QStringLiteral("无法打开"),
               QStringLiteral("D:\\手记\\")+QString(230,'a')+".md"); })) return 13;
    }
    trigger("theme");
    if (!sample("save-dark",[&]{window.close();})) return 14;
    trigger("theme");
    QTemporaryDir notes;
    if (!notes.isValid()) return 18;
    for (const auto &title:QStringList{"四月的雨","南桥渡口"}) {
        QFile file(notes.filePath(title+".md"));
        if (!file.open(QIODevice::WriteOnly) || file.write(("# "+title+"\n\n").toUtf8())<0) return 18;
        file.close();
        if (!window.openPath(file.fileName())) return 18;
        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("清晨，河面升起薄雾。");
    }
    if (!sample("multiple",[&]{window.close();})) return 15;
    if (!sample("rename",[&]{trigger("rename");})) return 19;
    return 0;
}

static int workspaceText(MainWindow &window,const QTemporaryDir &project)
{
    QDir root(project.filePath("Go-IM"));
    if (!project.isValid() || !root.mkpath("server") || !root.mkpath("web/src") ||
        !root.mkpath("web/dist/assets") || !root.mkpath("web/public")) return 30;
    const QString source=QStringLiteral(
        "package main\n\n"
        "import (\n    \"fmt\"\n    \"time\"\n)\n\n"
        "// Message 记录一条会话消息。\n"
        "type Message struct {\n    From string\n    Body string\n    Sent time.Time\n}\n\n"
        "func (m Message) String() string {\n"
        "    stamp := m.Sent.Format(\"15:04\")\n"
        "    return fmt.Sprintf(\"%s  %s · %s\", stamp, m.From, m.Body)\n"
        "}\n\n"
        "func main() {\n"
        "    msg := Message{\"小川\", \"明天见！\", time.Now()}\n"
        "    fmt.Println(msg)\n}\n");
    const auto notes=QStringLiteral("# 迭代记录\n\n- 统一时间显示格式\n- 在历史记录中保留原始换行\n\n"
                                    "配置示例\n\n[server]\nport = 8080\nname = \"Go-IM\"\n");
    const QList<QPair<QString,QString>> files{
        {"server/main.go",source},{"server/config.yaml","port: 8080\n"},{"server/go.mod","module go-im\n"},
        {"web/dist/assets/index.js","const title = 'Go-IM'\n"},{"web/public/robots.txt","User-agent: *\n"},
        {"web/src/App.vue","<template>会话列表</template>\n"},{"web/src/main.ts","import App from './App.vue'\n"},
        {"web/src/style.css","body { margin: 0; }\n"},{"web/package.json","{\"name\":\"go-im\"}\n"},
        {"web/index.html","<!doctype html>\n"},{"LICENSE","MIT\n"},{"Makefile","build:\n\tgo build\n"},
        {"README.md","# Go-IM\n\n消息服务\n"},{"迭代记录.txt",notes},{"消息记录.csv","时间,来源,正文\n"}
    };
    for (const auto &[name,text] : files) {
        QFile file(root.filePath(name));
        if (!file.open(QIODevice::WriteOnly) || file.write(text.toUtf8())<0) return 31;
    }
    QImage icon(32,32,QImage::Format_RGB32);
    icon.fill(QColor("#225b63"));
    if (!icon.save(root.filePath("web/public/icon.png"))) return 31;
    window.resize(1070,910);
    auto *tree=window.findChild<QTreeWidget *>("documents");
    auto *editor=window.findChild<MarkdownEditor *>("editor");
    if (!window.openPath(root.path())) return 32;
    for (int i=0;i<100 && tree->findItems("main.go",Qt::MatchExactly|Qt::MatchRecursive).isEmpty();++i)
        QTest::qWait(20);
    if (tree->findItems("main.go",Qt::MatchExactly|Qt::MatchRecursive).size()!=1 ||
        tree->findItems("icon.png",Qt::MatchExactly|Qt::MatchRecursive).size()!=1) return 33;
    tree->expandAll();
    if (!window.openPath(root.filePath("README.md")) || !window.openPath(root.filePath("server/main.go")) ||
        editor->source()!=source || editor->fileLanguage()!="go") return 34;
    auto sample=[&](const QString &name){
        QTest::qWait(230);
        return window.grab().save("gallery/"+name+".png");
    };
    if (!sample("text-files")) return 35;
    if (!window.openPath(root.filePath("迭代记录.txt")) || editor->source()!=notes ||
        editor->fileLanguage()!="plaintext" || !sample("plain-text")) return 36;
    window.findChild<QAction *>("action.preview")->trigger();
    if (window.findChild<MarkdownPreview *>()->toPlainText()!=notes) return 37;
    return 0;
}

static int formulaTables(MainWindow &window)
{
    auto *editor=window.findChild<MarkdownEditor *>("editor");
    auto *paper=static_cast<PaperLayout *>(editor->document()->documentLayout());
    auto action=[&](QString key){window.findChild<QAction *>("action."+key)->trigger();};
    auto sample=[&](const QString &key,const QString &text) {
        editor->load(text+"\n\n");
        auto *page=editor->viewport();
        QTest::qWait(100);
        for (int i=0;paper->hasPendingFigures() && i<250;++i) QTest::qWait(40);
        if (paper->hasPendingFigures() || editor->source()!=text+"\n\n") return false;
        const auto &table=paper->model().at(0);
        const auto r=paper->cardRect(table).translated(0,-editor->verticalScrollBar()->value());
        qInfo()<<key<<r<<paper->cellRect(table,0,0)<<paper->cellRect(table,1,1);
        return r.isValid() && page->grab(r.adjusted(-14,-12,8,12).toAlignedRect())
            .save("gallery/"+key+".png");
    };
    window.resize(1190,860);
    if (!sample("conversions",samples::conversions) || !sample("rates",samples::rates)) return 20;
    action("theme");
    if (!sample("conversions-dark",samples::conversions)) return 21;
    action("theme");
    action("preview");
    QTest::qWait(300);
    if (!window.findChild<MarkdownPreview *>()->grab().save("gallery/conversions-preview.png")) return 22;
    action("edit");
    window.resize(620,810);
    if (!sample("conversions-narrow",samples::conversions)) return 23;
    return 0;
}

// Developer-only native screenshots. Does not change a user's preferences.
static int attachments(MainWindow &window,const QTemporaryDir &project)
{
    QDir root(project.filePath("课程资料"));
    if (!root.mkpath("历年试题") || !root.mkpath("课堂笔记") || !root.mkpath("参考资料")) return 41;
    auto *editor=window.findChild<MarkdownEditor *>("editor");
    auto *tree=window.findChild<QTreeWidget *>("documents");
    auto *preview=window.findChild<MarkdownPreview *>();
    if (!editor || !tree || !preview) return 42;
    const auto style=editor->writingStyle();
    if (!samples::write(root.filePath("工程经济学.docx"),samples::lecture(style)) ||
        !samples::write(root.filePath("课堂笔记/第一讲.md"),"# 资金的时间价值\n") ||
        !samples::write(root.filePath("课堂笔记/第二讲.md"),"# 现金流量分析\n") ||
        !samples::write(root.filePath("历年试题/计算题.zip"),samples::materials()) ||
        !samples::write(root.filePath("参考资料/利率换算.pptx"),samples::slides()) ||
        !samples::write(root.filePath("参考资料/还款计划.xlsx"),samples::spreadsheet()) ||
        !samples::write(root.filePath("复习提纲.md"),"# 工程经济学\n\n## 名义利率与有效利率\n") ||
        !samples::write(root.filePath("作业要求.txt"),"请完成以下习题。\n") ||
        !samples::pdf(root.filePath("课程安排.pdf"))) return 43;
    QImage plot(1080,560,QImage::Format_RGB32);
    plot.fill(QColor("#f5f8fc"));
    QPainter painter(&plot);
    painter.setPen(QColor("#1b3e5e"));
    painter.setFont(interfaceFont({},33));
    painter.drawText(72,82,"年度现金流量图");
    painter.setPen(QPen(QColor("#859eae"),2));
    painter.drawLine(72,332,1010,332);
    painter.setFont(interfaceFont({},24));
    for (int i=0;i<6;++i) {
        const int x=116+166*i, amount=i ? 55+18*i : -130;
        painter.fillRect(x,332-qMax(0,amount),45,qAbs(amount),QColor(i?"#397b7a":"#be6b48"));
        painter.drawText(x-3,amount>0?310-amount:500,QString::number(amount*10));
        painter.drawText(x-20,i?379:312,QString("第 %1 年").arg(i));
    }
    painter.end();
    if (!plot.save(root.filePath("现金流量图.png"))) return 44;
    window.resize(1110,835);
    if (!window.openPath(root.path())) return 45;
    for (int i=0;i<150 && tree->findItems("工程经济学.docx",Qt::MatchExactly|Qt::MatchRecursive).isEmpty();++i)
        QTest::qWait(20);
    tree->expandAll();
    if (!window.openPath(root.filePath("复习提纲.md"))) return 46;
    auto sample=[&](const QString &name,PreviewKind kind) {
        for (int i=0;i<800 && preview->loadingFile();++i) QTest::qWait(20);
        QTest::qWait(320);
        return preview->fileContent().kind==kind && preview->fileContent().message.isEmpty() &&
               window.grab().save("gallery/"+name+".png");
    };
    auto toggle=[&]{ window.findChild<QAction *>("action.theme")->trigger(); };
    if (!window.openPath(root.filePath("工程经济学.docx")) || !sample("word-preview",PreviewKind::Word)) return 47;
    toggle();
    if (!sample("word-dark",PreviewKind::Word)) return 48;
    toggle();
    if (!window.openPath(root.filePath("课程安排.pdf")) || !sample("pdf-preview",PreviewKind::Pdf)) return 49;
    preview->filePage(1);
    window.resize(625,610);
    if (!sample("pdf-small",PreviewKind::Pdf)) return 50;
    window.resize(1110,835);
    if (!window.openPath(root.filePath("现金流量图.png")) || !sample("picture-preview",PreviewKind::Picture)) return 51;
    if (!window.openPath(root.filePath("历年试题/计算题.zip")) || !sample("archive-preview",PreviewKind::Archive)) return 52;
    if (!window.openPath(root.filePath("参考资料/还款计划.xlsx")) || !sample("sheet-preview",PreviewKind::Spreadsheet)) return 53;
    return 0;
}

static int readingPages(MainWindow &window,const QTemporaryDir &temporary)
{
    window.resize(1120,810);
    auto *editor=window.findChild<MarkdownEditor *>("editor");
    auto *preview=window.findChild<MarkdownPreview *>("preview");
    auto action=[&](QString key){window.findChild<QAction *>("action."+key)->trigger();};
    if (window.findChild<QWidget *>("sidebar")->isVisible()) action("panel");
    QSaveFile note(temporary.filePath("操作系统面试高频知识点.md"));
    const auto text=samples::reading.repeated(4).toUtf8();
    if (!note.open(QIODevice::WriteOnly) || note.write(text)!=text.size() || !note.commit() ||
        !window.openPath(note.fileName())) return 59;
    editor->moveCursor(QTextCursor::Start);
    editor->verticalScrollBar()->setValue(0);
    auto capture=[&](QString name) {
        QTest::qWait(320);
        auto *widget=preview->isVisible() ? static_cast<QTextEdit *>(preview) : editor;
        auto *scroll=widget->verticalScrollBar();
        qInfo()<<name<<window.size()<<"text"<<widget->viewport()->mapTo(&window,QPoint())<<widget->viewport()->size()
               <<"scrollbar"<<scroll->mapTo(&window,QPoint())<<scroll->size()<<scroll->value();
        return window.grab().save("gallery/"+name+".png");
    };
    if (!capture("reading-write")) return 60;
    action("focus");
    if (!capture("reading-zen")) return 66;
    action("focus");
    action("preview");
    if (!capture("reading-preview")) return 61;
    const auto style=editor->writingStyle();
    for (const auto &name:{"gallery/reading-export.png","gallery/reading-export.pdf"}) {
        if (!exportFile(name,samples::reading,temporary.path(),style,{.imageWidth=850,.scale=1}).ok()) return 67;
    }
    preview->verticalScrollBar()->setValue(384);
    if (!capture("reading-scrolled")) return 68;
    preview->verticalScrollBar()->setValue(0);
    action("focus");
    if (!capture("reading-focus")) return 62;
    action("focus");
    action("split");
    if (!capture("reading-split")) return 63;
    action("preview");
    window.resize(626,750);
    if (!capture("reading-narrow")) return 64;
    action("theme");
    if (!capture("reading-dark")) return 65;
    return 0;
}

static int documentTabs(MainWindow &window,const QTemporaryDir &temporary)
{
    auto action=[&](QString key){window.findChild<QAction *>("action."+key)->trigger();};
    if (window.findChild<QWidget *>("sidebar")->isVisible()) action("panel");
    auto *editor=window.findChild<MarkdownEditor *>("editor");
    auto *bar=window.findChild<QTabBar *>("notebooks");
    auto capture=[&](const QString &name, QWidget *widget=nullptr, int height=0) {
        QTest::qWait(120);
        if (!widget) widget=&window;
        auto area=widget->rect();
        if (height) area.setHeight(height);
        return widget->grab(area).save("gallery/tabs-"+name+".png");
    };
    window.resize(1060,510);
    action("theme");
    if (!capture("single",nullptr,84)) return 71;
    const QString source=QString("\n").repeated(92)
        +"## 回访记录\n"
         "上周我们在两家门店试着调整了午间备餐时间。店员每天记下第一笔订单的时间、顾客等候的时长和剩余份数。过了一周，大家对照原始记录，商量下次该从几点开始备餐。\n\n"
         "- 下周再看一次回访数据，记录各门店在工作日与周末的实际销量。梳理反馈后，把需要继续跟进的问题交给对应的负责人。\n"
         "- [ ] 汇总每家门店的日均销售额与客单价，核对活动前后的变化，在周会上逐一确认。\n\n"
         "    const average = orders.filter(order => order.shop === store).map(order => order.total).reduce((a, b) => a + b, 0) / count;\n\n"
         "下次回访时，优先核实尚未解决的问题。\n\n"
         "## 跟进事项\n\n"
         "1. 与店长确认下周的活动安排。\n"
         "2. 和运营同事核对订单数据，补齐缺少的日期。\n\n"
         "## 备注\n\n活动期间的数据单独统计。\n";
    for (const auto &path : {"项目/README.md","调研计划.md","回访记录.md","周报.md","分店/README.md",
                            "orders.csv","费用明细.txt","门店清单.md","运营/十二月回访记录.md","工作小结.md"}) {
        const auto file=temporary.filePath(path);
        QDir().mkpath(QFileInfo(file).absolutePath());
        QSaveFile out(file);
        if (!out.open(QIODevice::WriteOnly) || out.write(source.toUtf8())<0 || !out.commit() ||
            !window.openPath(file)) return 72;
        if (path==QString("调研计划.md")) editor->insertPlainText(" ");
    }
    bar->setCurrentIndex(2);
    action("source");
    QTextCursor cursor(editor->document()->findBlockByNumber(93));
    cursor.setPosition(cursor.position()+8);
    editor->setTextCursor(cursor);
    auto align=[&] {
        QCoreApplication::processEvents();
        editor->verticalScrollBar()->setValue(qRound(editor->document()->documentLayout()
            ->blockBoundingRect(editor->document()->findBlockByNumber(92)).top())-2);
    };
    align();
    if (!capture("dark")) return 73;
    auto *all=window.findChild<QToolButton *>("allTabs");
    all->click();
    auto *popup=window.findChild<QWidget *>("tabList");
    if (!popup || !popup->isVisible() || !capture("list",popup)) return 74;
    auto *rows=popup->findChild<QListWidget *>("openTabs");
    if (!rows || rows->count()<6) return 77;
    for (const int index : {1,3,5})
        QTest::mouseClick(rows->viewport(),Qt::LeftButton,Qt::ControlModifier,
                          rows->visualItemRect(rows->item(index)).center());
    if (rows->selectedItems().size()!=3 || !capture("selected",popup)) return 78;
    popup->close();
    action("theme");
    align();
    if (!capture("light")) return 75;
    window.resize(555,530);
    align();
    if (!capture("narrow")) return 76;
    return 0;
}

int main(int argc, char **argv)
{
    const bool fullScale = argc > 1 && std::strcmp(argv[1],"--details")==0;
    const bool screenDialogs = argc > 1 && std::strcmp(argv[1],"--screen-dialogs")==0;
    const bool onScreen = screenDialogs || (argc > 1 && std::strcmp(argv[1],"--screen-menus")==0);
    const bool dialogSamples = argc > 1 && std::strcmp(argv[1],"--dialogs")==0;
    const bool tables = argc > 1 && std::strcmp(argv[1],"--tables")==0;
    const bool textFiles = argc > 1 && std::strcmp(argv[1],"--text-files")==0;
    const bool withFiles = argc > 1 && std::strcmp(argv[1],"--attachments")==0;
    const bool reading = argc > 1 && std::strcmp(argv[1],"--reading")==0;
    const bool tabs = argc > 1 && std::strcmp(argv[1],"--tabs")==0;
    if (!fullScale && !onScreen && !dialogSamples && !tables && !textFiles && !withFiles && !reading && !tabs)
        QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::RoundPreferFloor);
    QApplication app(argc,argv);
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    app.setOrganizationName("InkkTests");
    app.setApplicationName("Screens");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, temporary.path());
    installInterfaceStyle();
    app.setFont(interfaceFont());
    installLanguage(app,"zh_CN");
    QDir().mkpath("gallery");
    if (app.arguments().contains("--icon")) return exportIcon() ? 0 : 2;
    if (reading && app.arguments().contains("--large")) QSettings().setValue("font",18);
    MainWindow w;
    if (onScreen) {
        w.setWindowFlag(Qt::WindowStaysOnTopHint);
        w.setAttribute(Qt::WA_ShowWithoutActivating);
        w.resize(QSize(920,650).boundedTo(w.screen()->availableGeometry().size()));
        const auto desktop=w.screen()->availableGeometry();
        w.move(qMax(desktop.left(),desktop.right()-w.width()-12),desktop.center().y()-w.rect().center().y());
        w.show();
        return screenDialogs ? dialogs(w,true) : screenMenus(w);
    }
    w.setAttribute(Qt::WA_DontShowOnScreen);
    w.resize(1270,830);
    w.show();
    if (fullScale) return details(w);
    if (dialogSamples) return dialogs(w,false);
    if (tables) return formulaTables(w);
    if (textFiles) return workspaceText(w,temporary);
    if (withFiles) return attachments(w,temporary);
    if (reading) return readingPages(w,temporary);
    if (tabs) return documentTabs(w,temporary);
    auto capture = [&](QString name, int delay=260) {
        QTest::qWait(delay);
        w.grab().save("gallery/" + name + ".png");
    };
    capture("blank");
    w.findChild<QAction *>("action.guide0")->trigger();
    capture("guide");
    w.findChild<QAction *>("action.outline")->trigger();
    capture("edit");
    auto *ed = w.findChild<MarkdownEditor *>();
    ed->load(QStringLiteral(R"md(# 光与纸的实验

这里有一行 **加粗**、*斜体*、`inline code` 以及 ==高亮== 文本，还有行内公式 $x^2+y^2$。

> [!TIP]
> 选中文字，就能修改样式。用斜杠可以插入新的内容块。

## 周三的安排
- [x] 写完一篇随笔
- [ ] 整理出行计划

| 笔记 | 类型 | 日期 |
| :--- | :---: | ---: |
| **春日来信** | 随笔 | 4 月 6 日 |
| 四月的风 | 诗歌 | 4 月 7 日 |

```cpp
auto note = "Hello, Inkk!";
int total = 100;
```

$$
\int_0^1 \frac{x^2}{\sqrt{1+x}}\, dx
$$

```mermaid
flowchart LR
 A[灵感] --> B[初稿] --> C{审阅}
 C -->|通过| D[发布]
 C -->|修改| B
```
)md"));
    capture("rich",3500);
    ed->moveCursor(QTextCursor::End);
    capture("figures");
    ed->moveCursor(QTextCursor::Start);
    w.findChild<QToolButton *>("mode1")->click();
    capture("split");
    w.findChild<QToolButton *>("mode2")->click();
    auto *render = w.findChild<QTextBrowser *>("preview");
    for(int i=0;i<75 && render->toPlainText().contains("正在排版");++i) QTest::qWait(100);
    capture("preview");
    w.findChild<QToolButton *>("mode0")->click();
    w.findChild<QToolButton *>("theme")->click();
    capture("dark");
    w.resize(780,540);
    capture("compact");
    w.resize(1270,830);
    w.findChild<QToolButton *>("theme")->click();
    // A small workspace built entirely under the temporary profile.
    w.findChild<QAction *>("action.close")->trigger();
    QDir dir(temporary.filePath("城市录音"));
    dir.mkpath("采访");
    dir.mkpath("散步路线");
    dir.mkpath("设备");
    auto write=[&](QString name,QString text) {
        QFile file(dir.filePath(name+".md"));
        if (file.open(QIODevice::WriteOnly)) file.write(("# "+name.section('/',-1)+"\n\n"+text).toUtf8());
    };
    write("沿河街的声音",QStringLiteral(R"md(去楼下买早点，顺手把录音笔塞进了外套口袋。回来听的时候，头三分钟全是钥匙和硬币碰在一起的声音。

## 早市，六点一刻

卷帘门一扇接一扇往上卷。卖豆腐的师傅已经到了，他把两块木板架在三轮车边上，拿一根细线把整板豆腐割开。

我问隔壁修车的大爷，每天这么早，靠什么起床。

> 我就听这扇门。老陈开门的时候，我差不多该烧水了。

## 走到渡口

往北拐进小巷，车声一下子远了。隔着一排屋顶，能听到对岸的船碰在木桩上。翻了一下 [[上次的录音]]，冬天这里还有一群野鸭。

## 回去剪辑

- [x] 标出第一声卷帘门的位置
- [ ] 把渡口的两段录音接起来，留几秒空白
- [ ] 给修车铺送一份录音
)md"));
    write("上次的录音","去年十二月，第一次到 [[北渡口]]。 #冬天");
    write("散步路线/北渡口","沿 [[沿河街的声音]] 的路线向北，走到 [[旧粮站]]。 #路线");
    write("设备/录音笔","备用电池放在侧袋。 #设备");
    write("采访/修车铺","[[沿河街的声音]]\n\n和老赵约好周四去取车。 #口述");
    write("采访/豆腐摊","[[修车铺]] 隔壁。 #口述");
    write("旧粮站","旧粮站与 [[北渡口]] 之间的小路。 #路线");
    write("三月选题","[[修车铺]]、[[豆腐摊]]、[[旧粮站]]。");
    write("声音索引","[[三月选题]]\n\n[[上次的录音]]\n\n[[沿河街的声音]]");
    if (app.arguments().contains("--library")) {
        dir.mkpath("田野笔记");
        if (!samples::riverMorning().save(dir.filePath("田野笔记/渡船.png"))) return 69;
        if (!QFile::copy(":/ui/jiang-night.png",dir.filePath("散步路线/月下.png"))) return 71;
        write("田野笔记/早班船",QStringLiteral(R"md(![渡船](渡船.png)

五点四十，到北渡口。卖早点的摊子还没支起来，台阶上已经停了三辆自行车。车筐里各放着一只空篮子，篮子上盖着同样的蓝布。

## 等船的人

我把录音笔搁在石阶上，想录船靠岸的声音。旁边的阿婆指了指脚下那根铁链，叫我把录音笔往前挪半尺，挨着拴船的木桩放。

> 你听，头一声是链子响。船还在拐弯呢。

回家重听 [[上次的录音]]，才发现那一声也在，比马达声早了整整四秒。)md"));
        write("上次的录音","![渡船](田野笔记/渡船.png)\n\n去年十二月，我第一次坐早班船过江。");
        write("夜渡","![月下](散步路线/月下.png)\n\n末班船开走后，江面上还留着一盏灯。");
        write("桥洞里的回声","录了两遍。站在桥下拍手，尾音拖得很长。再往前走几步，回声就消失了。");
        write("雨天备忘","带上雨衣，给录音笔套好防风罩。去趟菜场，听一听雨点落在不同的棚顶上。");
        write("三月选题","老街的早点铺和清晨第一班船，哪一个更早醒来？\n\n去 [[修车铺]] 找老赵聊聊，也顺便问问 [[豆腐摊]] 的师傅。");
        write("旧粮站","沿着河向东走，从旧粮站穿过铁轨就到了北渡口。傍晚再走一次，记下涨潮时的水位。");
        write("声音索引","六点是开门声，七点是自行车铃。八点以后，几乎就只剩下人声了。");
        write("采访/修车铺","老赵修了三十年自行车，他凭轮子的转动声就知道是哪里出了问题。");
        write("设备/录音笔","风罩和两节备用电池，放在背包左边的侧袋里。");
        QSettings().setValue("workspacePins",QStringList{dir.filePath("采访")});
    }
    w.openPath(dir.path());
    w.openPath(dir.filePath("声音索引.md"));
    w.openPath(dir.filePath("沿河街的声音.md"));
    auto *files=w.findChild<QTreeWidget *>("documents");
    if (!files || !QTest::qWaitFor([&]{return files->topLevelItemCount()>0;})) return 64;
    auto *interviews=files->findItems("采访",Qt::MatchExactly).value(0);
    if (!interviews) return 65;
    interviews->setExpanded(true);
    capture("workspace");
    if (app.arguments().contains("--folders")) {
        // The index may have been refreshed while the editor was rendering.
        auto *folder=files->findItems("采访",Qt::MatchExactly).value(0);
        auto *sidebar=w.findChild<QWidget *>("sidebar");
        if (!folder || !sidebar || !sidebar->isAncestorOf(files)) return 66;
        files->setCurrentItem(folder);
        auto area=sidebar->rect();
        const auto last=files->visualItemRect(folder->child(folder->childCount()-1));
        area.setBottom(files->viewport()->mapTo(sidebar,last.bottomLeft()).y()+3);
        return sidebar->grab(area).save("gallery/folders.png") ? 0 : 67;
    }
    auto run=[&](QString key){w.findChild<QAction *>("action."+key)->trigger();};
    if (app.arguments().contains("--search")) {
        auto sample=[&](const QString &name,const QString &query,auto open) {
            bool saved=false;
            QTimer shot;
            shot.setSingleShot(true);
            QObject::connect(&shot,&QTimer::timeout,&w,[&] {
                for (auto *box:w.findChildren<Dialog *>()) {
                    if (!box->isVisible()) continue;
                    if (auto *input=box->findChild<QLineEdit *>("commandSearch")) input->setText(query);
                    QTest::qWait(120);
                    auto image=w.grab();
                    QPainter painter(&image);
                    painter.drawPixmap(w.mapFromGlobal(box->mapToGlobal(QPoint())),box->grab());
                    painter.end();
                    saved=image.save("gallery/"+name+".png");
                    box->reject();
                    return;
                }
            });
            shot.start(100);
            open();
            return saved;
        };
        w.resize(1024,720);
        if (!sample("quick","",[&]{run("quick");})) return 72;
        if (!sample("commands","插入",[&]{run("palette");})) return 73;
        if (!sample("search","录音",[&]{run("fullSearch");})) return 74;
        auto *stats=w.findChild<QToolButton *>("statisticsButton");
        ed->setTextCursor(ed->document()->find("卷帘门一扇接一扇往上卷"));
        if (!stats || !sample("statistics","",[&]{stats->click();})) return 75;
        ed->moveCursor(QTextCursor::Start);
        run("theme");
        if (!sample("search-dark","录音",[&]{run("fullSearch");})) return 76;
        w.resize(480,345);
        if (!sample("search-compact","录音",[&]{run("fullSearch");})) return 77;
        return 0;
    }
    if (app.arguments().contains("--library")) {
        run("browse");
        auto *view=w.findChild<QListView *>("folderItems");
        if (!view || !QTest::qWaitFor([&]{return view->isVisible() && view->model()->rowCount()>=8;})) return 68;
        capture("library");
        auto *scopes=w.findChild<QTabBar *>("folderScopes");
        if (!scopes) return 72;
        scopes->setCurrentIndex(FolderView::Files);
        capture("library-files");
        scopes->setCurrentIndex(FolderView::All);
        run("theme");
        capture("library-night");
        w.findChild<QToolButton *>("folderLayout")->click();
        capture("list-night");
        w.findChild<QToolButton *>("folderLayout")->click();
        run("theme");
        w.resize(480,340);
        capture("library-small");
        const auto index=view->model()->match(view->model()->index(0,0),Qt::DisplayRole,"田野笔记",1,Qt::MatchExactly);
        if (index.isEmpty()) return 70;
        view->scrollTo(index.first());
        QTest::mouseClick(view->viewport(),Qt::LeftButton,{},view->visualRect(index.first()).center());
        capture("library-nested");
        w.resize(1270,830);
        run("browse");
        run("closeAll");
        w.openPath(dir.filePath("采访/修车铺.md"));
        capture("single");
        run("closeAll");
        w.openPath(dir.filePath("田野笔记/早班船.md"));
        capture("picture-note");
        w.resize(1030,540);
        capture("picture-crowded");
        w.resize(1270,830);
        run("theme");
        capture("picture-night");
        QSettings().setValue("sidebarScene",int(SidebarSurface::Photo));
        QSettings().setValue("sidebarSample",SidebarSurface::sample(dir.filePath("田野笔记/渡船.png")));
        QSettings().setValue("indentParagraphs",true);
        run("theme");
        capture("picture-background");
        w.resize(808,600);
        capture("picture-narrow");
        return 0;
    }
    if (app.arguments().contains("--windows")) {
        run("theme");
        capture("workspace-night");
        run("theme");
        w.resize(w.minimumSize());
        capture("minimum");
        run("toolbar");
        run("replace");
        w.findChild<QLineEdit *>("query")->setText("录音");
        capture("minimum-replace");
        w.resize(600,440);
        capture("compact-replace");
        w.resize(800,550);
        capture("medium-replace");
        w.findChild<QToolButton *>("closeSearch")->click();
        run("toolbar");
        w.resize(w.minimumSize());
        run("files");
        capture("minimum-files");
        run("panel");
        run("assistant");
        capture("minimum-assistant");
        run("assistant");
        run("graph");
        capture("minimum-graph");
        run("graph");
        run("split");
        capture("minimum-split");
        return 0;
    }
    run("outline");
    ed->setFocus();
    capture("edit");
    auto selection=ed->document()->find("卷帘门一扇接一扇往上卷");
    ed->setTextCursor(selection);
    capture("selection");
    ed->moveCursor(QTextCursor::Start);
    run("focus");
    capture("focus");
    run("focus");
    run("find");
    w.findChild<QLineEdit *>("query")->setText("录音");
    capture("find");
    w.findChild<QToolButton *>("closeSearch")->click();
    run("theme");
    capture("night");
    run("theme");
    w.resize(700,565);
    capture("narrow");
    run("outline");
    capture("overlay");
    run("panel");
    run("assistant");
    capture("smallDrawer");
    run("assistant");
    w.resize(1270,830);
    run("files");
    w.findChild<QAction *>("action.graph")->trigger();
    capture("graph",800);
    w.findChild<QAction *>("action.graph")->trigger();
    auto *assistant = w.findChild<AssistantPanel *>();
    w.findChild<QAction *>("action.assistant")->trigger();
    capture("assistant");
    auto revised = ed->source().replace("去楼下买早点，顺手把录音笔塞进了外套口袋。","下楼买早点时，我顺手把录音笔塞进了衣兜。")
                   .replace("往北拐进小巷，车声一下子远了。","往北一拐，巷子里听不见车声了。");
    assistant->compare(revised);
    capture("review");
    run("assistant");
    for (const auto &name : {"采访/修车铺","三月选题","旧粮站","上次的录音","设备/录音笔","采访/豆腐摊"})
        w.openPath(dir.filePath(QString(name)+".md"));
    run("toolbar");
    w.resize(645,525);
    capture("crowded");
    run("replace");
    capture("compactSearch");
    return 0;
}
