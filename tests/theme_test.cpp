#include "render/textstyle.h"
#include <QTemporaryDir>
#include <QTest>
#include <cmath>

using namespace inkk;

namespace {
double luminance(QColor c)
{
    auto linear=[](double x){return x<=.04045 ? x/12.92 : std::pow((x+.055)/1.055,2.4);};
    return .2126*linear(c.redF())+.7152*linear(c.greenF())+.0722*linear(c.blueF());
}
}

class ThemeTest : public QObject
{
    Q_OBJECT
private slots:
    void contrast_data()
    {
        QTest::addColumn<int>("family");
        QTest::addColumn<bool>("dark");
        QCOMPARE(families().size(),9);
        for (int i=0; i<families().size(); ++i)
            for (bool dark : {false,true})
                QTest::addRow("family-%d-%s",i,dark?"dark":"light")<<i<<dark;
    }

    void contrast()
    {
        QFETCH(int,family);
        QFETCH(bool,dark);
        WritingStyle style;
        style.colors=themeFor(dark,family);
        const auto &t=style.colors;
        auto verify=[](const QColor &text,const QColor &background) {
            auto a=luminance(text),b=luminance(background);
            const auto ratio=(qMax(a,b)+.05)/(qMin(a,b)+.05);
            const auto report=QString("%1 on %2 = %3:1").arg(text.name(),background.name()).arg(ratio);
            QVERIFY2(ratio>=4.5,qPrintable(report));
        };
        for (const auto &bg : {t.paper,t.sidebar,t.card,t.hover}) {
            for (const auto &fg : {t.ink,t.title,t.subtle,t.accent}) verify(fg,bg);
        }
        verify(t.accent,t.tint);
        verify(t.title,t.selection);
        verify(t.link,t.code);
        verify(t.link,t.paper);
        for (const auto &kind : {"NOTE","TIP","IMPORTANT","WARNING","CAUTION"}) {
            const auto tone=calloutColor(kind,t);
            verify(tone,t.mix(t.paper,tone,dark?.105:.058));
        }
        const auto sample=codeFormats("const auto value = read(62, \"inkk\"); // note","cpp",style);
        QVERIFY(sample.size()>=5);
        for (const auto &span : sample) verify(span.format.foreground().color(),t.card);
    }

    void customTheme()
    {
        QTemporaryDir dir;
        QFile file(dir.filePath("theme.toml"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[light]\naccent = \"#4400aa\"\nink = 'invalid'\n[dark]\npaper = '#332222'\n");
        file.close();
        const auto light=themeFor(false,DefaultFamily,file.fileName()),dark=themeFor(true,DefaultFamily,file.fileName());
        QCOMPARE(light.ink,themeFor(false).ink);
        QCOMPARE(light.accent,QColor("#4400aa"));
        QCOMPARE(dark.accent,themeFor(true).accent);
        QCOMPARE(dark.paper,QColor("#332222"));
    }
};

QTEST_GUILESS_MAIN(ThemeTest)
#include "theme_test.moc"
