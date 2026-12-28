#include "assistant/chat.h"
#include "integrations/imagehost.h"
#include "assistant/assistantpanel.h"
#include "editor/markdowneditor.h"
#include <QCheckBox>
#include <QComboBox>
#include <QPlainTextEdit>
#include <QRandomGenerator>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

using namespace inkk;

class ChatTest : public QObject
{
    Q_OBJECT
    QTemporaryDir dir;
private slots:
    void initTestCase()
    {
        qputenv("INKK_PROFILE",dir.path().toUtf8());
        QCoreApplication::setOrganizationName("InkkTests");
        QCoreApplication::setApplicationName("ChatTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,dir.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,dir.path());
        QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    }
    void storageRequests()
    {
        const auto cached=uploadCachePath("https://photos.example.org/cover.png");
        QVERIFY(cached.startsWith(dir.path()+"/cache/uploads/"));
        QVERIFY(cached.endsWith(".png"));
        const auto now=QDateTime::fromString("2025-06-03T12:20:45Z",Qt::ISODate);
        ImageHost c{StorageVendor::R2,"https://test.r2.cloudflarestorage.com","demo","auto",
                    "test-id","inkk-fake-key","inkk","https://photos.example.org"};
        const auto s3 = prepareUpload(c,"fixture","image/png","image.png",now);
        QVERIFY2(s3.error.isEmpty(),qPrintable(s3.error));
        QCOMPARE(s3.request.url().path(),"/demo/inkk/image.png");
        QCOMPARE(s3.address,"https://photos.example.org/inkk/image.png");
        QVERIFY(s3.request.rawHeader("Authorization").endsWith("cfadde2ecdc51872b7ad40e81fc681f5d7d74c640041b927efa77cc44971f3b0"));
        c.vendor=StorageVendor::Oss;
        c.region="cn-hangzhou";
        c.endpoint="https://oss-cn-hangzhou.aliyuncs.com";
        const auto oss = prepareUpload(c,"fixture","image/png","image.png",now);
        QCOMPARE(oss.request.url().host(),"demo.oss-cn-hangzhou.aliyuncs.com");
        QCOMPARE(oss.request.url().path(),"/inkk/image.png");
        QVERIFY(oss.request.rawHeader("Authorization").endsWith("ef64a0072264b34bf506926075e00d121c48176f36879cd10c9b6d141998064b"));
        c.publicRoot="http://unsafe.example";
        QVERIFY(!c.validate().isEmpty());
    }
    void endpoints()
    {
        ChatConfig c{Provider::Compatible,"https://example.org/v1/","writer","secret"};
        QVERIFY(c.validate().isEmpty());
        QCOMPARE(c.url().path(),"/v1/chat/completions");
        const auto body = c.request({});
        QVERIFY(!body.contains("secret"));
        c.provider = Provider::Ollama;
        c.endpoint = "http://127.0.0.1:11434";
        QCOMPARE(c.url().path(),"/api/chat");
        QVERIFY(c.validate().isEmpty());
        for (const auto &url : {"http://example.org","file:///foo","https://name:password@domain.example",
                                 "https://domain.example/a?a=b","http://localhost.example"}) {
            c.endpoint=url;
            QVERIFY(!c.validate().isEmpty());
        }
    }

    void nativeProviders()
    {
        QJsonArray turns{
            QJsonObject{{"role","system"},{"content","write"}},
            QJsonObject{{"role","user"},{"content","first"}},
            QJsonObject{{"role","assistant"},{"content","answer"}},
            QJsonObject{{"role","user"},{"content","second"}}};
        ChatConfig claude{Provider::Anthropic,"https://example.org","writer","fake-key"};
        QVERIFY(claude.validate().isEmpty());
        QCOMPARE(claude.url().path(),"/v1/messages");
        const auto a=claude.networkRequest();
        QCOMPARE(a.rawHeader("x-api-key"),"fake-key");
        QVERIFY(!a.rawHeader("anthropic-version").isEmpty());
        QVERIFY(a.rawHeader("Authorization").isEmpty());
        const auto anthropic=QJsonDocument::fromJson(claude.request(turns)).object();
        QCOMPARE(anthropic.value("system").toString(),"write");
        QCOMPARE(anthropic.value("messages").toArray().size(),3);
        QVERIFY(!claude.request(turns).contains("fake-key"));
        ChatConfig gemini{Provider::Gemini,"https://example.org/v1beta/","models/test-1.5","another-key"};
        QCOMPARE(gemini.validate(),QString());
        QCOMPARE(gemini.url().path(),"/v1beta/models/test-1.5:streamGenerateContent");
        QCOMPARE(gemini.url().query(),"alt=sse");
        const auto g=gemini.networkRequest();
        QVERIFY(!g.url().toString().contains("another-key"));
        QCOMPARE(g.rawHeader("x-goog-api-key"),"another-key");
        QVERIFY(g.rawHeader("Authorization").isEmpty());
        const auto google=QJsonDocument::fromJson(gemini.request(turns)).object();
        QVERIFY(google.value("systemInstruction").isObject());
        const auto userTurns=google.value("contents").toArray();
        QCOMPARE(userTurns.size(),3);
        QCOMPARE(userTurns.at(1).toObject().value("role").toString(),"model");
        gemini.endpoint+="?key=bad";
        QVERIFY(!gemini.validate().isEmpty());
        gemini.endpoint="https://example.org/";
        gemini.model="../wrong";
        QVERIFY(!gemini.validate().isEmpty());
    }

    void streamNativeProviders()
    {
        const QByteArray claude=R"data(event: message_start
data: {"type":"message_start","message":{"role":"assistant"}}

data: {"type":"content_block_start","content_block":{"type":"text","text":"日"}}
data: {"type":"content_block_delta","delta":{"type":"thinking_delta","thinking":"not in the answer"}}
data: {"type":"content_block_delta","delta":{"type":"text_delta","text":"出"}}
data: {"type":"message_delta","delta":{"stop_reason":"end_turn"}}
data: {"type":"message_stop"}
)data";
        const QByteArray gemini=R"data(data: {"candidates":[{"content":{"parts":[{"text":"not in the answer","thought":true},{"text":"日"}]}}]}

data: {"candidates":[{"content":{"parts":[{"text":"出"}]},"finishReason":"STOP"}]}
)data";
        for (auto frame : {claude,gemini}) {
            StreamDecoder stream;
            for (const auto ch : frame) stream.feed(QByteArray(1,ch));
            stream.feed({},true);
            QVERIFY2(stream.error.isEmpty(),qPrintable(stream.error));
            QVERIFY(stream.complete);
            QCOMPARE(stream.text,"日出");
            StreamDecoder truncated;
            truncated.feed(frame.replace("end_turn","max_tokens").replace("STOP","MAX_TOKENS"),true);
            QVERIFY(!truncated.error.isEmpty());
        }
    }

    void streaming()
    {
        auto data = QString("data: {\"choices\":[{\"delta\":{\"content\":\"春天\"}}]}\r\n\r\n"
                            "data: {\"choices\":[{\"delta\":{\"content\":\"🌸\"}}]}\n\ndata: [DONE]\n").toUtf8();
        StreamDecoder parser;
        for (const auto c : data) parser.feed(QByteArray(1,c));
        parser.feed({},true);
        QCOMPARE(parser.text,"春天🌸");
        QVERIFY(parser.complete);
        QVERIFY(parser.error.isEmpty());
        StreamDecoder local;
        local.feed("{\"message\":{\"content\":\"local\"},\"done\":false}\n{\"done\":true}",true);
        QCOMPARE(local.text,"local");
        QVERIFY(local.error.isEmpty());
        StreamDecoder interrupted;
        interrupted.feed("data: {\"choices\":[{\"delta\":{\"content\":\"part\"}}]}\n",true);
        QVERIFY(!interrupted.error.isEmpty());
        QVERIFY(!interrupted.complete);
        StreamDecoder truncated;
        truncated.feed("data: {\"choices\":[{\"finish_reason\":\"length\"}]}\n",true);
        QVERIFY(!truncated.error.isEmpty());
    }

    void loopbackOnly()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        ChatConfig c{Provider::Compatible,QString("http://127.0.0.1:%1/v1").arg(server.serverPort()),"local-test","test-token"};
        ChatClient client;
        QSignalSpy done(&client,&ChatClient::finished);
        QByteArray received;
        connect(&server,&QTcpServer::newConnection,this,[&] {
            auto *sock=server.nextPendingConnection();
            connect(sock,&QTcpSocket::readyRead,sock,[&,sock] {
                received += sock->readAll();
                if (!received.contains("local-test")) return;
                const QByteArray data = "data: {\"choices\":[{\"delta\":{\"content\":\"from local test\"}}]}\n\ndata: [DONE]\n";
                sock->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\nContent-Length: "
                          +QByteArray::number(data.size())+"\r\n\r\n"+data);
                sock->disconnectFromHost();
            });
        });
        client.send(c,QJsonArray{QJsonObject{{"role","user"},{"content","hello"}}});
        QTRY_COMPARE_WITH_TIMEOUT(done.size(),1,5000);
        QCOMPARE(done[0][0].toString(),"from local test");
        QCOMPARE(done[0][1].toString(),QString());
        QVERIFY(received.startsWith("POST /v1/chat/completions"));
        QVERIFY(received.contains("Bearer test-token"));
        client.send(c,{});
        client.cancel();
        QCOMPARE(done.size(),2);
        QVERIFY(!done[1][1].toString().isEmpty());
        QVERIFY(!client.busy());
    }

    void reviewIsScopedAndUndoable()
    {
        MarkdownEditor ed;
        const auto original=QString("标题\n老句一\n不变\n老句二\n尾声");
        ed.load(original);
        auto c=ed.textCursor();
        c.setPosition(3);
        c.setPosition(int(original.indexOf("\n尾声")),QTextCursor::KeepAnchor);
        ed.setTextCursor(c);
        AssistantPanel panel(&ed);
        panel.setTarget("文章.md",{},themeFor(false));
        panel.activate(true);
        panel.compare("新句一\n不变\n新句二");
        QVERIFY(panel.reviewing());
        auto *hunk=panel.findChild<QCheckBox *>("hunk1");
        QVERIFY(hunk);
        hunk->setChecked(false);
        auto *apply=panel.findChild<QPushButton *>("applyChanges");
        QVERIFY(apply && apply->isEnabled());
        QCOMPARE(ed.source(),original);
        apply->click();
        QCOMPARE(ed.source(),"标题\n新句一\n不变\n老句二\n尾声");
        ed.undo();
        QCOMPARE(ed.source(),original);
    }

    void automaticScope()
    {
        MarkdownEditor ed;
        ed.load("旧句\n文稿");
        AssistantPanel panel(&ed);
        panel.setTarget("文章.md",{},themeFor(false));
        panel.activate(false);
        auto *scope=panel.findChild<QComboBox *>("assistantScope");
        auto *prompt=panel.findChild<QPlainTextEdit *>("assistantPrompt");
        QVERIFY(scope && prompt);
        QCOMPARE(scope->currentIndex(),3);
        for (const auto &request : {"润色这段","潤色這段","Rewrite this","書き直して","다듬어 주세요"}) {
            prompt->setPlainText(request);
            QCOMPARE(scope->currentIndex(),1);
            prompt->setPlainText("如何润色这段？");
            QCOMPARE(scope->currentIndex(),3);
        }
        scope->activated(3);
        prompt->setPlainText("翻译成中文");
        QCOMPARE(scope->currentIndex(),3);
        panel.compare("新句\n文稿");
        QCOMPARE(scope->currentIndex(),3);
        QVERIFY(panel.reviewing());
    }

    void editProtocol()
    {
        MarkdownEditor ed;
        const QString source="首行\n原句\n原句\n三行\n尾行\n";
        ed.load(source);
        Revision r{ed.document(),source,0,int(source.size())};
        QCOMPARE(r.numbered(),"1|首行\n2|原句\n3|原句\n4|三行\n5|尾行\n6|");
        const QString ok=R"({"edits":[{"line":4,"before":"三行\n尾行","after":"四行\n新句\n末句"},{"line":3,"before":"原句","after":null},{"line":2,"before":"原句","after":"替换"}]})";
        QVERIFY(r.compareEdits(QString(3,'\x60')+"json\n"+ok+"\n"+QString(3,'\x60')));
        QCOMPARE(r.changes.size(),3);
        QCOMPARE(r.proposal,"首行\n替换\n四行\n新句\n末句\n");
        QVERIFY(r.apply(&ed,{r.changes.at(1)}));
        QCOMPARE(ed.source(),"首行\n原句\n三行\n尾行\n");
        QVERIFY(!r.apply(&ed,r.changes));
        ed.undo();
        QCOMPARE(ed.source(),source);
        QVERIFY(r.apply(&ed,r.changes));
        QCOMPARE(ed.source(),r.proposal);
        ed.undo();
        QCOMPARE(ed.source(),source);
        for (const auto &invalid : {
            "A completely different article","{}","{\"edits\":null}",
            R"({"edits":[{"line":2,"before":"原句"}]})",
            R"({"edits":[{"line":1,"before":"错行","after":"不可写入"}]})",
            R"({"edits":[{"line":2.5,"before":"原句","after":null}]})",
            R"({"edits":[{"line":9999999,"before":"","after":"end"}]})",
            R"({"edits":[{"line":2,"before":"原句\n原句","after":null},{"line":3,"before":"原句","after":"冲突"}]})",
            R"({"edits":[{"line":1,"before":"首行","after":"\u0000"}]})"}) {
            QVERIFY(!r.compareEdits(invalid));
            QVERIFY(r.changes.isEmpty());
            QCOMPARE(ed.source(),source);
        }
        QVERIFY(r.compareEdits("{\"edits\":[]}"));
        QVERIFY(r.changes.isEmpty());
        QCOMPARE(r.proposal,source);
    }

    void applyMixedChanges()
    {
        QRandomGenerator seed(7201);
        QStringList words{"a","初稿","","","🌙"," **中**","修订"};
        auto random=[&]{
            QStringList lines;
            for (int i=seed.bounded(12)+1;i>0;--i) lines<<words.at(seed.bounded(int(words.size())));
            return lines.join('\n');
        };
        MarkdownEditor ed;
        for (int i=0; i<300; ++i) {
            const auto a=random(),b=random();
            ed.load("左边"+a+"右边");
            Revision r{ed.document(),ed.source(),2,2+int(a.size())};
            r.compare(b);
            QList<Change> selected;
            for (auto h : r.changes) if (i%2==0 || seed.bounded(3)) selected.append(h);
            const auto target=applyChanges(a,b,selected);
            QCOMPARE(r.apply(&ed,selected),target!=a);
            QCOMPARE(ed.source(),"左边"+target+"右边");
            if (target!=a) ed.undo();
            QCOMPARE(ed.source(),r.snapshot);
        }
    }

    void longDraftThroughPanel()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QSettings cfg;
        cfg.setValue("chat/server",QString("http://127.0.0.1:%1/v1").arg(server.serverPort()));
        cfg.setValue("chat/model","local-test");
        QByteArray received;
        const QString request="润色首尾";
        const QString draft=R"({"edits":[{"line":1,"before":"开头","after":"序言"},{"line":3,"before":"结尾","after":"尾声"}]})";
        connect(&server,&QTcpServer::newConnection,this,[&] {
            auto *sock=server.nextPendingConnection();
            connect(sock,&QTcpSocket::readyRead,sock,[&,sock] {
                received += sock->readAll();
                const auto start=received.indexOf("\r\n\r\n");
                if (start<0 || QJsonDocument::fromJson(received.mid(start+4)).isNull()) return;
                const auto data=QJsonDocument(QJsonObject{{"message",QJsonObject{{"content",draft}}},{"done",true}})
                    .toJson(QJsonDocument::Compact);
                sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                          +QByteArray::number(data.size())+"\r\n\r\n"+data);
                sock->disconnectFromHost();
            });
        });
        const QString middle=QString("长文原样保留。").repeated(610);
        QVERIFY(QDir(dir.path()).mkpath(".markverse"));
        QFile style(dir.filePath(".markverse/style.md"));
        QVERIFY(style.open(QIODevice::WriteOnly));
        style.write("Keep the terms consistent.");
        style.close();
        MarkdownEditor ed;
        ed.load("开头\n"+middle+"\n结尾\n");
        AssistantPanel panel(&ed);
        panel.setTarget("文章.md",dir.path(),themeFor(false));
        panel.activate(false);
        int lookups=0;
        panel.available=[&] {
            ++lookups;
            return QList<Attachment>{{"范例.md","首尾衔接的案例\n不要丢掉这一句",true},
                {"资料/.private/other.md","首尾 confidential"},
                {"config.yaml","首尾 confidential configuration"},
                {"server/main.go","首尾 confidential source",true}};
        };
        auto *scope=panel.findChild<QComboBox *>("assistantScope");
        scope->setCurrentIndex(2);
        scope->activated(2);
        panel.findChild<QPlainTextEdit *>("assistantPrompt")->setPlainText(request);
        auto *attach=panel.findChild<QCheckBox *>("useProjectStyle");
        QVERIFY(attach && attach->isEnabled() && !attach->isChecked());
        attach->click();
        QVERIFY(attach->isChecked());
        panel.setTarget("文章.md",dir.path(),themeFor(false));
        QVERIFY(attach->isChecked());
        panel.findChild<QCheckBox *>("retrieve")->click();
        panel.findChild<QPushButton *>("primary")->click();
        QTRY_VERIFY_WITH_TIMEOUT(panel.reviewing(),5000);
        QVERIFY(received.contains("1|开头"));
        QVERIFY(received.contains("3|结尾"));
        QVERIFY(received.contains("Keep the terms consistent."));
        QVERIFY(received.contains("范例.md · L1–2"));
        QVERIFY(!received.contains("confidential"));
        QCOMPARE(lookups,1);
        QCOMPARE(ed.source(),"开头\n"+middle+"\n结尾\n");
        auto *toggle=panel.findChild<QCheckBox *>("allChanges");
        auto *apply=panel.findChild<QPushButton *>("applyChanges");
        toggle->click();
        QVERIFY(!apply->isEnabled());
        panel.findChild<QCheckBox *>("hunk1")->click();
        apply->click();
        QCOMPARE(ed.source(),"开头\n"+middle+"\n尾声\n");
        ed.undo();
        QCOMPARE(ed.source(),"开头\n"+middle+"\n结尾\n");
        QVERIFY(style.open(QIODevice::WriteOnly));
        style.write("New terms");
        style.close();
        panel.setTarget("文章.md",dir.path(),themeFor(false));
        QVERIFY(!attach->isChecked());
        cfg.remove("chat");
    }

    void outdatedReview()
    {
        MarkdownEditor ed;
        ed.load("old");
        AssistantPanel panel(&ed);
        panel.setTarget("文章.md",{},themeFor(false));
        panel.activate(true);
        panel.compare("new");
        ed.moveCursor(QTextCursor::End);
        ed.insertPlainText(" changed");
        QVERIFY(!panel.findChild<QPushButton *>("applyChanges")->isEnabled());
        QCOMPARE(ed.source(),"old changed");
    }
};

QTEST_MAIN(ChatTest)
#include "chat_test.moc"
