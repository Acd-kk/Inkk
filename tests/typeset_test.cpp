#include "render/typeset.h"
#include <QTest>
#include <QImage>
#include <QImageWriter>
#include <QTemporaryDir>
#include <QUrl>
#include <QFileInfo>
#include <QSignalSpy>

using namespace inkk;

class TypesetTest : public QObject
{
    Q_OBJECT
private slots:
    void visuals_data()
    {
        QTest::addColumn<bool>("tex");
        QTest::addColumn<QString>("source");
        QTest::newRow("formula") << true << QString(R"(\int_0^1 \frac{x^2}{\sqrt{1+x}} \, dx)");
        QTest::newRow("matrix") << true << QString(R"(\begin{pmatrix}a & b\\c & d\end{pmatrix})");
        QTest::newRow("flow") << false << QString("flowchart LR\nA[文稿] --> B{审阅}\nB -->|通过| C[发布]\nB -->|修改| A");
        QTest::newRow("sequence") << false << QString("sequenceDiagram\nAlice->>Bob: Hello!\nBob-->>Alice: Hi!");
        QTest::newRow("state") << false << QString("stateDiagram-v2\n[*] --> Idle\nIdle --> Live\nLive --> [*]");
        QTest::newRow("class") << false << QString("classDiagram\nAnimal <|-- Duck\nAnimal : +String name");
        QTest::newRow("er") << false << QString("erDiagram\nCUSTOMER ||--o{ ORDER : places");
        QTest::newRow("chart") << false << QString("xychart-beta\nx-axis [Jan, Feb, Mar]\nbar [10, 20, 30]");
        QTest::newRow("pie") << false << QString("pie showData title 时间分配\n\"写作\" : 50\n\"审阅\" : 25\n\"排版\" : 15\n\"分享\" : 10");
        QTest::newRow("mind") << false << QString("mindmap\n  root((手稿))\n    故事\n      人物\n      场景\n    插图\n    编辑\n      校对\n      清样");
        QTest::newRow("timeline") << false << QString("timeline\n title 作品日程\n section 第一阶段\n 一月 : 访谈 : 资料汇总\n 二月 : 初稿\n section 第二阶段\n 三月 : 定稿");
        QTest::newRow("journey") << false << QString("journey\n title 合作旅程\n section 创作\n 起草: 5: 小舟\n 返修: 2: 小舟,六月\n 出版: 4: 六月");
        QTest::newRow("quadrant") << false << QString("quadrantChart\n title 计划\n x-axis 容易 --> 困难\n y-axis 次要 --> 关键\n quadrant-1 优先\n 插图: [0.8,0.74]\n 改稿: [0.3,0.4]");
        QTest::newRow("sankey") << false << QString("sankey-beta\n创作,初稿,380\n初稿,定稿,290\n初稿,删除,90\n定稿,发布,290");
        QTest::newRow("git") << false << QString("gitGraph\n commit id: \"开始\"\n branch article\n commit id: \"校对\"\n checkout main\n commit\n merge article tag: \"v1\"");
        QTest::newRow("gantt") << false << QString("gantt\n title 编辑计划\n dateFormat YYYY-MM-DD\n section 写作\n 初稿 :done, a1, 2026-11-01, 5d\n 反馈 :active, a2, after a1, 3d\n section 出版\n 排版 :crit, a3, after a2, 4d\n 交付 :milestone, after a3, 0d");
    }
    void visuals()
    {
        QFETCH(bool, tex);
        QFETCH(QString, source);
        const auto render = renderFigure(tex ? FigureType::Math : FigureType::Diagram, source, {}, themeFor(qEnvironmentVariableIsSet("INKK_DARK_SAMPLES")));
        QVERIFY2(render.valid(), qPrintable(render.error));
        QVERIFY(render.svg.contains("<svg"));
        QVERIFY(!render.svg.contains("fonts.googleapis.com"));
        if (tex)
            QVERIFY(render.mathml.contains("<math"));
        const auto &img = render.pixels;
        int ink = 0;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x)
                ink += qAlpha(img.pixel(x, y)) > 20;
        QVERIFY(ink > 100);
        if (qEnvironmentVariableIsSet("INKK_DUMP_SAMPLES"))
            img.save(QString("%1.png").arg(QTest::currentDataTag()));
    }
    void invalidCharts()
    {
        for (const auto &s:QStringList{"sankey-beta\nA,B,3\nB,A,2","gantt\nA :a, after b, 2d\nB :b, after a, 1d",
                    "pie\n\"a\" : -2","quadrantChart\nA:[1.5,0.2]","gitGraph\nmerge absent",
                    "mindmap\nroot\nroot2","journey\nfoo:9:Guy"}) {
            const auto out=renderFigure(FigureType::Diagram,s,{},themeFor(true));
            QVERIFY(!out.valid());
            QVERIFY(!out.error.isEmpty());
        }
    }

    void renderingOnShortLivedThreads()
    {
        // Each batch export owns a temporary thread pool. Reuse both engines
        // within a batch, then exercise their teardown and recreation.
        const auto theme=themeFor(false);
        for (int round=0;round<2;++round) {
            Figure math,diagram,inlineMath;
            QThreadPool pool;
            pool.setMaxThreadCount(1);
            pool.setStackSize(8*1024*1024);
            pool.start([&] {
                math=renderFigure(FigureType::Math,"a^2+b^2=c^2",{},theme);
                diagram=renderFigure(FigureType::Diagram,"flowchart LR\nA --> B",{},theme);
                inlineMath=renderFigure(FigureType::InlineMath,"x+y",{},theme);
            });
            QVERIFY(pool.waitForDone(15000));
            QVERIFY2(math.valid(),qPrintable(math.error));
            QVERIFY2(diagram.valid(),qPrintable(diagram.error));
            QVERIFY2(inlineMath.valid(),qPrintable(inlineMath.error));
        }
    }

    void images()
    {
        QTemporaryDir dir;
        QImage img(40,40,QImage::Format_RGB32);
        img.fill(Qt::blue);
        QVERIFY(img.save(dir.filePath("图 1.png")));
        QVERIFY(!localAssetPath(dir.path(), "图%201.png").isEmpty());
        const auto photo=QUrl::fromLocalFile(dir.filePath("图 1.png")).toString(QUrl::FullyEncoded);
        QCOMPARE(localAssetPath(dir.path(),photo),QFileInfo(dir.filePath("图 1.png")).canonicalFilePath());
        QTemporaryDir other;
        QVERIFY(localAssetPath(other.path(),photo).isEmpty());
        QVERIFY(localAssetPath(dir.path(),"file://example.com/photos/1.png").isEmpty());
        QVERIFY(localAssetPath(dir.path(), "//example.com/1.png").isEmpty());
        QVERIFY(localAssetPath(dir.path(), "file:///foo").isEmpty());
        QVERIFY(localAssetPath(dir.path(), "../private.png").isEmpty());
    }
    void optionalDecoders()
    {
        QTemporaryDir dir;
        QImage img(81,55,QImage::Format_RGB32);
        img.fill(Qt::darkCyan);
        const auto supported=QImageWriter::supportedImageFormats();
        for (const auto &type:QList<QByteArray>{"webp","tiff","tif","jpg","bmp"}) {
            if (!supported.contains(type)) continue;
            const auto name="图片."+QString::fromLatin1(type);
            QVERIFY(img.save(dir.filePath(name)));
            const auto out=renderFigure(FigureType::Image,name,dir.path(),themeFor(false));
            QVERIFY2(out.valid(),qPrintable(name+" "+out.error));
            QCOMPARE(out.size,QSizeF(81,55));
        }
    }
    void visibleImagesSurviveEviction()
    {
        QTemporaryDir dir;
        QImage img(2010,2010,QImage::Format_RGB32);
        img.fill(Qt::darkBlue);
        QVERIFY(img.save(dir.filePath("large.png")));
        auto &queue=Typesetter::instance();
        QSignalSpy done(&queue,&Typesetter::ready);
        const auto request=[&](int n){
            return queue.request(FigureType::Image,QString("large.png?v=%1").arg(n),dir.path(),themeFor(false));
        };
        QVERIFY(request(0).pending);
        QTRY_VERIFY_WITH_TIMEOUT(done.count()>=1,10000);
        const auto first=request(0);
        QVERIFY(first.valid());
        for (int i=1;i<8;++i) QVERIFY(request(i).pending);
        QTRY_COMPARE_WITH_TIMEOUT(done.count(),8,10000);
        QCOMPARE(request(0).pixels.cacheKey(),first.pixels.cacheKey());
        queue.clearImages();
        QVERIFY(request(0).pending);
        QTRY_COMPARE_WITH_TIMEOUT(done.count(),9,5000);
        QVERIFY(request(0).pixels.cacheKey()!=first.pixels.cacheKey());
        queue.clearImages();
    }
};
QTEST_MAIN(TypesetTest)
#include "typeset_test.moc"
