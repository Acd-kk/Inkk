#include "app/mainwindow.h"
#include "editor/markdowneditor.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QSettings>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>
#include <cstdio>
#include <algorithm>

using namespace inkk;

// Measure opening successive files through the real window. Isolate recent files,
// drafts and settings from both the user's profile and other benchmark runs.
static int measureOpen(QApplication &app, const QString &text)
{
    QTemporaryDir temp;
    if (!temp.isValid()) return 1;
    qputenv("INKK_PROFILE",temp.path().toUtf8());
    app.setOrganizationName("InkkPerf");
    app.setApplicationName("OpenLong");
    app.setProperty("inkkDemo",true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
    QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,temp.path());
    QSettings().setValue("panel",false);

    MainWindow window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1050,720);
    window.show();
    app.processEvents();
    auto *editor=window.findChild<MarkdownEditor *>("editor");
    auto *tabs=window.findChild<QTabBar *>("notebooks");
    if (!editor || !tabs) return 1;
    const auto bytes=text.toUtf8();
    QList<QTextDocument *> documents;
    QElapsedTimer timer;
    const auto report=[&](const char *name) {
        const auto initial=timer.nsecsElapsed()/1e6;
        app.processEvents();
        const auto total=timer.nsecsElapsed()/1e6;
        auto *doc=editor->document();
        std::printf("%s %d lines initial %.1f total %.1fms\n",name,doc->blockCount(),initial,total);
        std::fflush(stdout);
        return doc->isLayoutEnabled() && editor->source()==text && !doc->isModified() &&
            !doc->isUndoAvailable() && editor->manuscript().lines.size()==doc->blockCount();
    };
    for (const auto *name : {"one.md","two.md","three.txt","four.md"}) {
        QFile file(temp.filePath(name));
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.flush())
            return 1;
        file.close();
        timer.start();
        if (!window.openPath(file.fileName()) || !report(name)) return 1;
        documents.append(editor->document());
    }
    if (tabs->count()!=documents.size()) return 1;
    for (int index : {0,1,2,3,2,0,3,1}) {
        const auto name=QByteArray("tab ")+QByteArray::number(index+1);
        timer.start();
        tabs->setCurrentIndex(index);
        if (!report(name.constData()) || editor->document()!=documents.at(index)) return 1;
    }
    return 0;
}

// Developer-only latency probe. No machine-specific timing assertion in CI.
int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    auto args=app.arguments();
    const bool open=args.removeAll("--open")>0;
    const int count=qBound(5,args.value(1,"600").toInt(),5000);
    const int iterations=qBound(3,args.value(2,"12").toInt(),200);
    QString text;
    for (int i=0;i<count;++i) {
        text+=QString("## 第 %1 节\n\n").arg(i);
        text+="静夜，路灯下的沙沙声来自 **尚未落尽的叶子**。Walking along the shore.\n";
        text+="- [ ] 一件小事\n";
        text+="\n~~~cpp\nint n = 42;\n~~~\n";
        text+="> 思考比答案更有趣。\n\n";
    }
    if (open) return measureOpen(app,text);
    MarkdownEditor editor;
    editor.resize(970,710);
    editor.setAttribute(Qt::WA_DontShowOnScreen);
    editor.show();
    editor.setFocus();
    app.processEvents();
    QElapsedTimer timer;
    timer.start();
    editor.load(text);
    app.processEvents();
    std::printf("%d lines, %lld characters, load %.1f ms\n",editor.document()->blockCount(),
                static_cast<long long>(text.size()),timer.nsecsElapsed()/1e6);
    auto measure=[&](const char *title,int line,Qt::Key key) {
        QList<double> durations;
        auto c=editor.textCursor();
        c.setPosition(editor.document()->findBlockByNumber(count/2*10+line).position());
        c.movePosition(QTextCursor::EndOfBlock);
        editor.setTextCursor(c);
        app.processEvents();
        for (int i=0;i<iterations;++i) {
            timer.restart();
            QTest::keyClick(&editor,key);
            app.processEvents();
            durations<<timer.nsecsElapsed()/1e6;
        }
        std::sort(durations.begin(),durations.end());
        std::printf("%-13s median %7.2f ms, max %7.2f ms\n",title,durations[iterations/2],durations.last());
        std::fflush(stdout);
    };
    measure("prose",2,Qt::Key_A);
    measure("heading",0,Qt::Key_A);
    measure("task",3,Qt::Key_A);
    measure("code",6,Qt::Key_A);
    measure("quote",8,Qt::Key_A);
    measure("new line",2,Qt::Key_Return);
    return editor.manuscript().lines.join('\n')==editor.source()?0:1;
}
