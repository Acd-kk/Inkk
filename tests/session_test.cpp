#include "documents/session.h"
#include "workspace/graph.h"
#include "workspace/workspaceindex.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLockFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QTest>

using namespace inkk;

class SessionTest : public QObject
{
    Q_OBJECT
private slots:
    void recoveredSourcePreservation()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto source=QStringLiteral("\ufeff*   列表项 \u00a0\r\n\r\n~~~cpp title=sample\n"
                                         "auto x = 1;\r~~~\u2029可改\n\t尾段  ").toUtf8();
        QFile note(folder.filePath("来源.md"));
        QVERIFY(note.open(QIODevice::WriteOnly));
        QCOMPARE(note.write(source),source.size());
        note.close();
        Note n;
        QString error;
        QVERIFY(readFile(note.fileName(),n.file,error));
        QTextDocument doc;
        n.doc=&doc;
        doc.setPlainText(n.file.text);
        auto cursor=doc.find("可改");
        QVERIFY(cursor.hasSelection());
        cursor.insertText("修改完成");
        auto restored=Note::restore(n.snapshot());
        QFile copy(folder.filePath("恢复.md"));
        QVERIFY(writeFile(copy.fileName(),restored.file,error));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(),QByteArray(source).replace("可改","修改完成"));
        QVERIFY(note.open(QIODevice::ReadOnly));
        QCOMPARE(note.readAll(),source);
    }

    void recoverWithoutClaimingLiveSessions()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        Journal observer(root.path());
        {
            Journal writer(root.path());
            QTextDocument doc;
            doc.setPlainText("弯月\n第二段🌙");
            Note n;
            n.doc = &doc;
            n.path = "C:/notes/中文.md";
            n.draftId = "a9";
            n.file.bom = true;
            n.file.encoding = TextEncoding::Utf16LE;
            n.file.breaks = {LineEnding::CRLF,LineEnding::LF};
            n.file.baseline = "弯月\n第二段\n";
            n.file.digest = QByteArray::fromHex("a7f0c932");
            n.cursor = 1;
            n.mode = 3;
            QVERIFY(writer.checkpoint(n));
            QVERIFY(observer.available().isEmpty());
            n.draftId = "temp";
            QVERIFY(writer.checkpoint(n));
            writer.forget(n.draftId);
        }
        const auto all = observer.available();
        QCOMPARE(all.size(),1);
        const auto &n = all.front().note;
        QCOMPARE(n.file.bom,true);
        QCOMPARE(n.file.encoding,TextEncoding::Utf16LE);
        QCOMPARE(n.file.breaks.size(),2);
        QCOMPARE(n.file.digest,QByteArray::fromHex("a7f0c932"));
        QCOMPARE(n.cursor,1);
        QCOMPARE(n.mode,3);
        QCOMPARE(n.file.text,"弯月\n第二段🌙");
        QVERIFY(observer.discard(all.front()));
        QVERIFY(observer.available().isEmpty());
        QVERIFY(!observer.discard(all.front()));
    }

    void oversizedDraftPreservesLastRecovery()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        Journal reader(root.path(),1024);
        {
            Journal writer(root.path(),1024);
            Note n;
            n.draftId="large";
            n.file.text="saved checkpoint";
            QVERIFY(writer.checkpoint(n));
            n.file.text=QString(400,QChar(u'中')); // under the character limit, over the JSON byte limit
            QVERIFY(!writer.checkpoint(n));
            QVERIFY(!writer.error().isEmpty());
            n.file.text=QString(2048,'a');
            QVERIFY(!writer.checkpoint(n));
            QVERIFY(!writer.error().isEmpty());
        }
        const auto drafts=reader.available();
        QCOMPARE(drafts.size(),1);
        QCOMPARE(drafts.front().note.file.text,"saved checkpoint");
        QVERIFY(reader.discard(drafts.front()));
    }

    void deletingDraftRechecksLockAndContent()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        Journal reader(root.path());
        {
            Journal writer(root.path());
            Note n;
            n.draftId="shared";
            n.file.text="old draft";
            QVERIFY(writer.checkpoint(n));
        }
        const auto drafts=reader.available();
        QCOMPARE(drafts.size(),1);
        auto stale=drafts.front();
        QLockFile other(QFileInfo(stale.path).absoluteDir().filePath("active.lock"));
        QVERIFY(other.tryLock());
        QVERIFY(!reader.discard(stale));
        QVERIFY(QFileInfo::exists(stale.path));
        other.unlock();

        auto replacement=stale.note;
        replacement.file.text="new draft";
        const auto bytes=QJsonDocument(replacement.snapshot()).toJson(QJsonDocument::Compact);
        QFile file(stale.path);
        QCOMPARE(bytes.size(),file.size());
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes),bytes.size());
        file.close();
        // Simulate two writes in one tick of a coarse filesystem clock.
        stale.modified=QFileInfo(file).lastModified();
        QVERIFY(!reader.discard(stale));
        const auto updated=reader.available();
        QCOMPARE(updated.size(),1);
        QCOMPARE(updated.front().note.file.text,replacement.file.text);
        QVERIFY(reader.discard(updated.front()));
        QVERIFY(!QFileInfo::exists(stale.path));
    }

    void mixedProject()
    {
        QTemporaryDir folder;
        QDir root(folder.path());
        QVERIFY(root.mkpath("web/src") && root.mkpath("server"));
        auto write = [&](const QString &name,const QByteArray &bytes) {
            QFile f(root.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(bytes),bytes.size());
        };
        const QStringList paths{
            "web/src/index.ts","web/src/App.vue","web/src/site.css","web/package.json","server/main.go",
            "server/config.yaml","Makefile","LICENSE","empty.unknown","说明.txt","main.md","main",
            "sample.custom","app.log","data.csv","config.ini","style.xml","CMakeLists.txt"
        };
        const auto content=QStringLiteral("# text\n#ignore [[main]]\n查找这段文本").toUtf8();
        for (const auto &path : paths) write(path,path=="empty.unknown" ? QByteArray() : content);
        write("large.log",QByteArray(2*1024*1024+4,'a'));
        write(".env","X=1");
        write("icon.png",QByteArray::fromHex("89504e470d0a1a0a0000"));
        write("invalid.txt",QByteArray("a\0b",3));
        write("invalid.md",QByteArray::fromHex("c080"));
        write("invalid.log",QByteArray(8400,'x')+QByteArray(1,'\0'));
        const auto library = scanFolder(folder.path(),false);
        QVERIFY(library.limited);
        QCOMPARE(library.files.size(),paths.size()+1);
        QCOMPARE(library.paths.size(),paths.size()+5);
        QVERIFY(library.paths.contains("icon.png") && library.paths.contains("invalid.md"));
        QVERIFY(!library.paths.contains(".env"));
        const auto from=root.filePath("README.md");
        QCOMPARE(library.files.at(library.resolve(from,"main")).relative,"main.md");
        QCOMPARE(library.files.at(library.resolve(from,"server/main.go")).relative,"server/main.go");
        for (const auto &file : library.files) {
            if (file.relative=="large.log") { QVERIFY(file.text.isEmpty()); continue; }
            QVERIFY2(paths.contains(file.relative),qPrintable(file.relative));
            if (file.relative=="main.md") continue;
            QCOMPARE(file.title,QFileInfo(file.relative).fileName());
            QVERIFY(file.links.isEmpty() && file.tags.isEmpty());
            if (file.relative!="empty.unknown") QVERIFY(file.text.contains("查找这段文本"));
        }
        QCOMPARE(linksFor(library,from,{},false,false).vertices.size(),1);
        QCOMPARE(scanFolder(folder.path(),true).files.size(),paths.size()+2);
    }

    void pathResolution()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto write=[&](const QString &name,const QString &body) {
            TextFile file{body};
            QString error;
            QVERIFY2(writeFile(folder.filePath(name),file,error),qPrintable(error));
        };
        write("Foo.md","# Upper");
        write("part #1.md","# One");
        write("start.md","[chapter](part%20%231.md#one) [upper](Foo.md)");
        const auto start=folder.filePath("start.md");
        const auto upper=folder.filePath("Foo.md"), lower=folder.filePath("foo.md");
        const bool distinct=!QFileInfo::exists(lower);
        if (distinct) {
            write("foo.md","# Lower");
            QVERIFY(fileIdentity(upper)!=fileIdentity(lower));
        }
        const auto library=scanFolder(folder.path(),false);
        const auto chapter=library.resolve(start,"part%20%231.md#one");
        QVERIFY(chapter>=0);
        QCOMPARE(library.files.at(chapter).title,"One");
        const int a=library.resolve(start,"Foo.md");
        QVERIFY(a>=0);
        QCOMPARE(library.files.at(a).title,"Upper");
        if (distinct) {
            const int b=library.resolve(start,"foo.md");
            QVERIFY(b>=0 && b!=a);
            QCOMPARE(library.files.at(b).title,"Lower");
        }
        const auto graph=linksFor(library,upper,{},false,false);
        QCOMPARE(graph.edges.size(),2);
        int selected=0;
        for (const auto &v : graph.vertices) {
            if (v.selected) ++selected;
            if (v.label=="Upper") { QVERIFY(v.selected); QCOMPARE(v.degree,1); }
            if (v.label=="Lower") QCOMPARE(v.degree,0);
        }
        QCOMPARE(selected,1);
    }

    void incrementalFileIndex()
    {
        QTemporaryDir folder;
        const auto path=folder.filePath("template.vue");
        const auto cfg=folder.filePath("config.yml");
        const auto img=folder.filePath("image.bin");
        auto write=[&](const QString &file,const QByteArray &bytes) {
            QFile out(file);
            QVERIFY(out.open(QIODevice::WriteOnly));
            QCOMPARE(out.write(bytes),bytes.size());
        };
        write(path,"<template>1</template>");
        write(cfg,"port: 8080");
        write(img,QByteArray("a\0b",3));
        const auto first=scanFolder(folder.path(),false);
        QCOMPARE(first.files.size(),2);
        QCOMPARE(first.skipped.size(),1);
        const auto second=scanFolder(folder.path(),false,first);
        QCOMPARE(second.files.size(),2);
        for (int i=0;i<2;++i) QVERIFY(second.files[i].text.isSharedWith(first.files[i].text));
        write(path,"<template>2</template>");
        write(img,"abc");
        const auto next=scanFolder(folder.path(),false,second,{path,img});
        QCOMPARE(next.files.size(),3);
        QVERIFY(next.skipped.isEmpty());
        QCOMPARE(next.files.last().text,"<template>2</template>");
        QVERIFY(next.files.first().text.isSharedWith(first.files.first().text));
        WorkspaceIndex index(this);
        QSignalSpy changes(&index,&WorkspaceIndex::changed);
        index.open(folder.path());
        QTRY_COMPARE(index.library().files.size(),3);
        changes.clear();
        write(path,"<template>3</template>");
        index.fileChanged(path);
        QTRY_COMPARE(index.library().files.last().text,QString("<template>3</template>"));
        QVERIFY(!changes.isEmpty());
        write(cfg,QByteArray("a\0",2));
        index.rebuild();
        QTRY_COMPARE(index.library().files.size(),2);
        QCOMPARE(index.library().skipped.size(),1);
        index.open({});
        QVERIFY(index.library().files.isEmpty() && index.library().skipped.isEmpty());
    }

    void referencesAndHiddenFiles()
    {
        QTemporaryDir folder;
        QDir root(folder.path());
        QVERIFY(root.mkpath("notes") && root.mkpath(".git") && root.mkpath("node_modules"));
        auto write = [&](const QString &name,const QString &body) {
            TextFile f{body};
            QString error;
            QVERIFY(writeFile(root.filePath(name),f,error));
        };
        write("start.md","# 起点\n\n[[旅行|去旅行]] [第二篇](notes/b.md#section) #随笔\n"
            "\n~~~cpp\n# 人工标题\n[[错误]] #ignore\n~~~\n\n"+QString(1,QChar(96))+"#code"+QChar(96));
        write("notes/a.md","# 旅行\n\n#随笔 #春天");
        write("notes/b.md","# Section\n\n[开始](../start.md)");
        write(".secret.md","隐藏");
        write("node_modules/info.md","隐藏");
        write(".git/todo.md","隐藏");
        const auto library = scanFolder(folder.path(),false);
        QCOMPARE(library.files.size(),3);
        QVERIFY(library.deferredFolders.contains("node_modules"));
        QVERIFY(!library.deferredFolders.contains(".git"));
        QVERIFY(scanFolder(folder.path(),true).deferredFolders.contains(".git"));
        const int start = library.resolve(root.filePath("notes/b.md"),"../start.md");
        QVERIFY(start>=0);
        const auto &e = library.files[start];
        QCOMPARE(e.title,"起点");
        QCOMPARE(e.tags,QStringList{"随笔"});
        QCOMPARE(e.links.size(),2);
        const int a = library.resolve(e.path,e.links[0]);
        QVERIFY(a>=0);
        QCOMPARE(library.files[a].relative,"notes/a.md");
        const int b = library.resolve(e.path,e.links[1]);
        QVERIFY(b>=0);
        QCOMPARE(library.files[b].relative,"notes/b.md");
        auto graph=linksFor(library,e.path,{},false,true);
        QCOMPARE(graph.vertices.size(),5);
        QCOMPARE(graph.edges.size(),5);
        arrange(graph);
        for (const auto &v : graph.vertices) {
            QVERIFY(qIsFinite(v.pos.x()));
            QVERIFY(qIsFinite(v.pos.y()));
        }
        QCOMPARE(linksFor(library,e.path,{},true,true).vertices.size(),4);
        QCOMPARE(linksFor(library,e.path,"#春天",false,true).vertices.size(),2);
        QCOMPARE(linksFor(library,e.path,{},false,false).vertices.size(),3);
        QCOMPARE(scanFolder(folder.path(),true).files.size(),4);
    }
};

QTEST_MAIN(SessionTest)
#include "session_test.moc"
