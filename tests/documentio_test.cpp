#include "documents/documentio.h"
#include "documents/linediff.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <thread>
#endif
#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

using namespace inkk;

class DocumentIoTest : public QObject
{
    Q_OBJECT

private slots:
#ifdef Q_OS_WIN
    void transientReplaceLock()
    {
        QTemporaryDir dir;
        const auto path=dir.filePath("locked.md");
        const auto native=QDir::toNativeSeparators(path);
        auto denyReplacement=[&]{
            return CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()),GENERIC_READ,
                               FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
        };
        TextFile doc{"initial"};
        QString error;
        QVERIFY2(writeFile(path,doc,error),qPrintable(error));
        doc.text="edited";
        auto handle=denyReplacement();
        QVERIFY(handle!=INVALID_HANDLE_VALUE);
        std::jthread release([handle]{
            QThread::msleep(14);
            CloseHandle(handle);
        });
        QVERIFY2(writeFile(path,doc,error),qPrintable(error));
        release.join();
        TextFile read;
        QVERIFY(readFile(path,read,error));
        QCOMPARE(read.text,doc.text);
        const auto digest=doc.digest;
        handle=denyReplacement();
        QVERIFY(handle!=INVALID_HANDLE_VALUE);
        doc.text="still editing";
        const bool written=writeFile(path,doc,error);
        CloseHandle(handle);
        QVERIFY(!written && !error.isEmpty());
        QCOMPARE(digest,doc.digest);
        QVERIFY(readFile(path,read,error));
        QCOMPARE(read.text,"edited");
    }
#endif

#ifdef Q_OS_UNIX
    void rejectNamedPipe()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto path=root.filePath("pipe.md");
        QCOMPARE(::mkfifo(QFile::encodeName(path).constData(),0600),0);
        TextFile file{"preserve"};
        QString error;
        QVERIFY(!isTextFile(path));
        QVERIFY(!readFile(path,file,error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(file.text,"preserve");
        QVERIFY(!writeFile(path,file,error));
        QVERIFY(changedOnDisk(path,{}));
        QVERIFY(!QFileInfo(path).isFile());
    }
#endif

    void roundTrip_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("ending");
        QTest::addColumn<bool>("bom");

        const QByteArray bom("\xef\xbb\xbf");
        const QString title = QStringLiteral("# 写作 📝");
        const QString lf = QStringLiteral("LF");
        QTest::newRow("empty") << QByteArray() << QString() << lf << false;
        QTest::newRow("bom only") << bom << QString() << lf << true;
        QTest::newRow("utf16le mixed") << QByteArray::fromHex("fffe2d4e0d000a003dd8dddc0a006100")
            << QStringLiteral("中\n📝\na") << QStringLiteral("CRLF") << true;
        QTest::newRow("utf16be mixed") << QByteArray::fromHex("feff4e2d000d000ad83ddcdd000a0061")
            << QStringLiteral("中\n📝\na") << QStringLiteral("CRLF") << true;
        QTest::newRow("utf16 empty") << QByteArray::fromHex("fffe") << QString() << lf << true;
        QTest::newRow("gbk chinese") << QByteArray::fromHex("d6d0cec40d0acec4b1be0a")
            << QStringLiteral("中文\n文本\n") << QStringLiteral("CRLF") << false;
        QTest::newRow("gbk single") << QByteArray::fromHex("d6d0") << QStringLiteral("中") << lf << false;
        QTest::newRow("gb18030 supplementary") << QByteArray::fromHex("d6d0cec4953282369439df35")
            << QStringLiteral("中文𠀀📝") << lf << false;
        QTest::newRow("gb18030 long") << QByteArray::fromHex("d6d0cec4").repeated(8193)
            << QStringLiteral("中文").repeated(8193) << lf << false;
        QTest::newRow("single line") << title.toUtf8() << title << lf << false;
        QTest::newRow("lf") << title.toUtf8() + "\n\n" << title + QStringLiteral("\n\n") << lf << false;
        QTest::newRow("crlf and bom") << bom + title.toUtf8() + "\r\n\r\nbody"
                                     << title + QStringLiteral("\n\nbody") << QStringLiteral("CRLF") << true;
        QTest::newRow("cr") << QByteArray("a\rb\r") << QStringLiteral("a\nb\n") << QStringLiteral("CR") << false;
        QTest::newRow("paragraph separators") << QStringLiteral("段落\u2029换段\u2029").toUtf8()
            << QStringLiteral("段落\n换段\n") << QStringLiteral("PS") << false;
    }

    void roundTrip()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(QString, text);
        QFETCH(QString, ending);
        QFETCH(bool, bom);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("笔记.md"));
        QFile source(path);
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCOMPARE(source.write(bytes), bytes.size());
        source.close();

        TextFile file;
        QString error;
        QVERIFY(isTextFile(path));
        QVERIFY2(readFile(path, file, error), qPrintable(error));
        QCOMPARE(file.text, text);
        QCOMPARE(lineEndingName(file.ending), ending);
        QCOMPARE(file.bom, bom);
        QVERIFY(!file.digest.isEmpty());
        QVERIFY(!changedOnDisk(path, file.digest));
        QVERIFY2(writeFile(path, file, error), qPrintable(error));
        QVERIFY(source.open(QIODevice::ReadOnly));
        QCOMPARE(source.readAll(), bytes);
    }

    void prefixAndFullValidation()
    {
        QTemporaryDir dir;
        QFile file(dir.filePath("config.custom"));
        auto write=[&](const QByteArray &bytes) {
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(bytes),bytes.size());
            file.close();
        };
        QString error;
        TextFile text;
        write(QByteArray(8191,'x')+QStringLiteral("中文").toUtf8());
        QVERIFY(isTextFile(file.fileName()));
        QVERIFY(readFile(file.fileName(),text,error));
        QVERIFY(text.text.endsWith("中文"));
        write(QByteArray::fromHex("feff")+QByteArray::fromHex("0061").repeated(4094)+QByteArray::fromHex("d83ddcdd"));
        QVERIFY(isTextFile(file.fileName()));
        QVERIFY(readFile(file.fileName(),text,error));
        QCOMPARE(encodingName(text),"UTF-16 BE");
        QVERIFY(text.text.endsWith("📝"));
        write(QByteArray(8189,'x')+QByteArray::fromHex("d6d0cec4"));
        QVERIFY(isTextFile(file.fileName()));
        QVERIFY(readFile(file.fileName(),text,error));
        QCOMPARE(encodingName(text),"GB18030");
        QVERIFY(text.text.endsWith("中文"));
        text.text+=" 📝";
        QVERIFY2(writeFile(file.fileName(),text,error),qPrintable(error));
        TextFile edited;
        QVERIFY(readFile(file.fileName(),edited,error));
        QCOMPARE(edited.text,text.text);
        QCOMPARE(edited.encoding,TextEncoding::Gb18030);
        write(QByteArray(8400,'x')+QByteArray(1,'\0'));
        QVERIFY(!readFile(file.fileName(),text,error));
        QVERIFY(text.text.endsWith("📝"));
        QVERIFY(!isTextFile(dir.path()));
    }

    void mixedEndings()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile source(dir.filePath(QStringLiteral("mixed.md")));
        QVERIFY(source.open(QIODevice::WriteOnly));
        const QByteArray bytes("a\r\nb\nc\r");
        QCOMPARE(source.write(bytes), bytes.size());
        source.close();

        TextFile file;
        QString error;
        QVERIFY2(readFile(source.fileName(), file, error), qPrintable(error));
        QCOMPARE(file.text, QStringLiteral("a\nb\nc\n"));
        QCOMPARE(file.ending, LineEnding::CRLF);
        QVERIFY(writeFile(source.fileName(), file, error));
        QVERIFY(source.open(QIODevice::ReadOnly));
        QCOMPARE(source.readAll(), bytes);
        source.close();
        file.text = "a\nchanged\nc\n";
        QVERIFY(writeFile(source.fileName(), file, error));
        file.text.prepend("new\n");
        QVERIFY(writeFile(source.fileName(), file, error));
        QVERIFY(source.open(QIODevice::ReadOnly));
        QCOMPARE(source.readAll(), QByteArray("new\r\na\r\nchanged\nc\r"));
    }

    void reviewSegments()
    {
        const QString before = "a\nb\nc\nd\ne\n";
        const QString after = "z\nb\nc\n+1\n+2\nd\ne\nend";
        const auto segments = lineDiff(before.split('\n'), after.split('\n'));
        QCOMPARE(segments.size(), 3);
        QCOMPARE(applyChanges(before, after, segments), after);
        QCOMPARE(applyChanges(before, after, {segments[1]}), "a\nb\nc\n+1\n+2\nd\ne\n");

        QStringList original;
        for (int i = 0; i < 4000; ++i)
            original << QString::number(i);
        auto edited = original;
        edited.insert(12, "a");
        edited[2050] = "b";
        edited.removeAt(3800);
        const auto diff = lineDiff(original, edited);
        QCOMPARE(diff.size(), 3);
        QCOMPARE(applyChanges(original.join('\n'), edited.join('\n'), diff), edited.join('\n'));
    }

    void invalidInputs_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::newRow("nul") << QByteArray("a\0b", 3);
        QTest::newRow("binary") << QByteArray::fromHex("01020304");
        QTest::newRow("invalid utf8") << QByteArray::fromHex("c328");
        QTest::newRow("truncated utf8") << QByteArray::fromHex("61e4b8");
        QTest::newRow("invalid after bom") << QByteArray::fromHex("efbbbfd6d0cec4");
        QTest::newRow("truncated gb18030") << QByteArray::fromHex("d6d0cec48130");
        QTest::newRow("overlong") << QByteArray::fromHex("c080");
        QTest::newRow("truncated utf16") << QByteArray::fromHex("fffe610062");
        QTest::newRow("lone surrogate utf16") << QByteArray::fromHex("feffd83d");
        QTest::newRow("nul utf16") << QByteArray::fromHex("fffe61000000");
        QTest::newRow("pdf") << QByteArray("%PDF-1.7\n");
    }

    void invalidInputs()
    {
        QFETCH(QByteArray, bytes);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile source(dir.filePath(QStringLiteral("invalid.md")));
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCOMPARE(source.write(bytes), bytes.size());
        source.close();

        TextFile file{QStringLiteral("keep"), LineEnding::CR, true, QByteArray("old")};
        QVERIFY(!isTextFile(source.fileName()));
        QString error;
        QVERIFY(!readFile(source.fileName(), file, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(file.text, QStringLiteral("keep"));
        QCOMPARE(file.ending, LineEnding::CR);
        QVERIFY(file.bom);
        QCOMPARE(file.digest, QByteArray("old"));
    }

    void externalChangeAndSaveFailure()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("sample.md"));
        TextFile file;
        QString error;
        QVERIFY(!readFile(path, file, error));
        QVERIFY(!error.isEmpty());
        file.text = QStringLiteral("one");
        QVERIFY2(writeFile(path, file, error), qPrintable(error));
        QVERIFY(error.isEmpty());
        const auto original = file.digest;
        file.text = QStringLiteral("two");
        QVERIFY2(writeFile(path, file, error), qPrintable(error));
        QVERIFY(changedOnDisk(path, original));
        QVERIFY(!changedOnDisk(path, file.digest));

        const auto saved = file.digest;
        file.text = QStringLiteral("new text");
        QVERIFY(!writeFile(dir.filePath(QStringLiteral("missing/sub.md")), file, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(file.digest, saved);
        file.text.append(QChar::Null);
        QVERIFY(!writeFile(path, file, error));
        QVERIFY(!changedOnDisk(path, saved));
        QVERIFY(QFile::remove(path));
        QVERIFY(changedOnDisk(path, saved));
    }
};

QTEST_GUILESS_MAIN(DocumentIoTest)
#include "documentio_test.moc"
