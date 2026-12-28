#pragma once

#include <QColor>
#include <QFont>
#include <QStringList>

namespace inkk {

struct Theme {
    bool dark;
    QColor paper, sidebar, ink, title, accent, subtle, border;
    QColor card, hover, muted, tint, selection, code, link;
    QColor mix(QColor from, QColor to, double fraction) const;
    bool operator==(const Theme &) const = default;
};

struct WritingStyle {
    static constexpr int DefaultSize = 16;
    static constexpr int DefaultLeading = 165;
    Theme colors;
    int size = DefaultSize;
    int width = 710;
    int leading = DefaultLeading;
    QString bodyFamily;
    QString codeFamily;
    bool lineNumbers = true;
    bool wrapSource = true;
    bool indentParagraphs = false;
    bool operator==(const WritingStyle &) const = default;
    QFont body(int pixels = 0) const;
    QFont mono(int pixels = 0) const;
    int headingSize(int level) const;
};

QStringList families();
inline constexpr int DefaultFamily = 8;
Theme themeFor(bool dark, int family = DefaultFamily, const QString &customFile = {});
bool systemUsesDarkTheme();
QFont interfaceFont(const QString &family = {}, int pixels = 14);

} // namespace inkk
