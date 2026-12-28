#include "theme.h"

#include <QFile>
#include <QCoreApplication>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHash>
#include <QPalette>
#include <QRegularExpression>
#include <QStyleHints>

namespace inkk {
namespace {

struct Tone { const char *base, *surface, *text, *accent; };
struct Pair { const char *name; Tone light, dark; };

constexpr Pair themes[] = {
    {QT_TRANSLATE_NOOP("Themes","鸢尾"), {"#ffffff", "#f7f7fb", "#282936", "#5e56c6"}, {"#202127", "#1b1b21", "#dedee7", "#b0a8ff"}},
    {QT_TRANSLATE_NOOP("Themes","松林"), {"#fcfdfb", "#f1f6f2", "#263833", "#22705a"}, {"#17231f", "#131e1b", "#d2e6dd", "#89d7ba"}},
    {QT_TRANSLATE_NOOP("Themes","书页"), {"#fffbf2", "#f7f2e6", "#41372c", "#9a4d2a"}, {"#27231f", "#211d1a", "#e9dfd0", "#f3ae80"}},
    {QT_TRANSLATE_NOOP("Themes","海盐"), {"#fcfdff", "#eff4fa", "#253647", "#2763a6"}, {"#182331", "#121c29", "#dbe7f6", "#89befa"}},
    {QT_TRANSLATE_NOOP("Themes","樱花"), {"#fffafb", "#faf1f4", "#392d36", "#a0426c"}, {"#2c2029", "#221a21", "#f1dce7", "#f4a1c4"}},
    {QT_TRANSLATE_NOOP("Themes","石墨"), {"#ffffff", "#f5f5f5", "#303030", "#454545"}, {"#1d1d1d", "#171717", "#dcdcdc", "#eeeeee"}},
    {QT_TRANSLATE_NOOP("Themes","山茶"), {"#fffefe", "#f8f5f4", "#352b2b", "#af3e35"}, {"#281f1f", "#221a1a", "#f0e0dd", "#ff9b92"}},
    {QT_TRANSLATE_NOOP("Themes","潮汐"), {"#fbfefd", "#edf6f7", "#24373d", "#006f82"}, {"#14252a", "#101e22", "#d4e8e8", "#7dd6e2"}},
    {QT_TRANSLATE_NOOP("Themes","松墨"), {"#ffffff", "#f4f5f3", "#313632", "#256253"}, {"#202322", "#1a1d1c", "#dedfdb", "#97d2b7"}}
};

void readCustom(Theme &theme, const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 65536)
        return;
    static const QRegularExpression line(R"rx(^(\w+)\s*=\s*["'](#[\da-fA-F]{6})["'])rx");
    const QHash<QString, QColor *> values{
        {"paper", &theme.paper}, {"sidebar", &theme.sidebar}, {"ink", &theme.ink}, {"accent", &theme.accent}
    };
    bool active = true;
    while (!file.atEnd()) {
        const auto value = QString::fromUtf8(file.readLine()).trimmed();
        if (value.startsWith('['))
            active = value == (theme.dark ? "[dark]" : "[light]");
        const auto m = line.match(value);
        if (active && m.hasMatch())
            if (auto *field = values.value(m.captured(1)))
                *field = QColor(m.captured(2));
    }
}

QFont makeFont(QStringList list, const QString &chosen, int size)
{
    if (!chosen.isEmpty())
        list.prepend(chosen);
    list.removeDuplicates();
    QFont f(list);
    f.setPixelSize(size);
    f.setHintingPreference(QFont::PreferNoHinting);
    f.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias));
    return f;
}
} // namespace

QStringList families()
{
    QStringList names;
    for (const auto &pair : themes)
        names << QCoreApplication::translate("Themes",pair.name);
    return names;
}

QColor Theme::mix(QColor from, QColor to, double fraction) const
{
    auto blend = [&](int a, int b) { return qRound(a + (b - a) * fraction); };
    return {blend(from.red(), to.red()), blend(from.green(), to.green()), blend(from.blue(), to.blue())};
}

Theme themeFor(bool dark, int family, const QString &customFile)
{
    const auto &pair = themes[qBound(0, family, int(std::size(themes)) - 1)];
    const auto &tone = dark ? pair.dark : pair.light;
    Theme t{};
    t.dark = dark;
    t.paper = QColor(tone.base);
    t.sidebar = QColor(tone.surface);
    t.ink = QColor(tone.text);
    t.accent = QColor(tone.accent);
    if (!customFile.isEmpty())
        readCustom(t, customFile);
    t.title = t.mix(t.ink, dark ? Qt::white : Qt::black, dark ? .66 : .24);
    t.subtle = t.mix(t.ink, t.sidebar, dark ? .27 : .25);
    t.border = t.mix(t.sidebar, t.ink, dark ? .12 : .095);
    t.card = t.mix(t.paper, t.ink, dark ? .063 : .039);
    t.hover = t.mix(t.sidebar, t.ink, dark ? .1 : .06);
    t.muted = t.mix(t.sidebar, t.ink, .55);
    t.tint = t.mix(t.sidebar, t.accent, dark ? .19 : .115);
    t.selection = t.mix(t.paper, t.accent, dark ? .36 : .24);
    t.code = t.mix(t.paper, t.accent, dark ? .13 : .078);
    t.link = t.mix(t.accent, t.ink, .12);
    return t;
}

bool systemUsesDarkTheme()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const auto scheme=QGuiApplication::styleHints()->colorScheme();
    if (scheme!=Qt::ColorScheme::Unknown) return scheme==Qt::ColorScheme::Dark;
#endif
    return QGuiApplication::palette().color(QPalette::Window).lightness()<128;
}

QFont interfaceFont(const QString &family, int pixels)
{
#ifdef Q_OS_WIN
    return makeFont({"Segoe UI", "Microsoft YaHei UI", "Noto Sans CJK SC", "sans-serif"}, family, pixels);
#else
    static const auto system=QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
    return makeFont({system,"PingFang SC","Noto Sans CJK SC","sans-serif"},family,pixels);
#endif
}

QFont WritingStyle::body(int pixels) const
{
    return interfaceFont(bodyFamily, pixels > 0 ? pixels : size);
}

QFont WritingStyle::mono(int pixels) const
{
#ifdef Q_OS_WIN
    return makeFont({"Cascadia Mono", "Consolas", "Menlo", "Microsoft YaHei UI", "Noto Sans Mono CJK SC", "monospace"},
                    codeFamily, pixels > 0 ? pixels : size - 1);
#else
    static const auto fixed=QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    return makeFont({fixed,"Menlo","Noto Sans Mono CJK SC","PingFang SC","monospace"},
                    codeFamily,pixels>0 ? pixels : size-1);
#endif
}

int WritingStyle::headingSize(int level) const
{
    constexpr double scale[] = {1.625, 1.375, 1.20, 1.12, 1.06, 1.0};
    return qRound(size * scale[qBound(1, level, 6) - 1]);
}

} // namespace inkk
