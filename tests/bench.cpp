#include "editor/markdowneditor.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QTest>
#include <QTextBlock>
#include <cstdio>
#include <algorithm>

using namespace inkk;

// Developer-only latency probe. Time the actual widget's input path, without
// an OS window or file watchers. No machine-specific timing assertion in CI.
int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    const int count=qBound(5,app.arguments().value(1,"600").toInt(),5000);
    const int iterations=qBound(3,app.arguments().value(2,"12").toInt(),200);
    MarkdownEditor editor;
    editor.resize(970,710);
    editor.setAttribute(Qt::WA_DontShowOnScreen);
    editor.show();
    editor.setFocus();
    app.processEvents();
    QString text;
    for (int i=0;i<count;++i) {
        text+=QString("## 第 %1 节\n\n").arg(i);
        text+="静夜，路灯下的沙沙声来自 **尚未落尽的叶子**。Walking along the shore.\n";
        text+="- [ ] 一件小事\n";
        text+="\n~~~cpp\nint n = 42;\n~~~\n";
        text+="> 思考比答案更有趣。\n\n";
    }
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
