#include "appearance.h"

#include <QBoxLayout>
#include <QFrame>
#include <QPainter>
#include <QSvgRenderer>
#include <QToolButton>

namespace inkk {
namespace {

const char *path(Glyph glyph)
{
    using enum Glyph;
    switch (glyph) {
    case Menu: return "M3 5h18M3 12h18M3 19h18";
    case Back: return "m10 5-7 7 7 7M3 12h18";
    case Forward: return "m14 5 7 7-7 7M21 12H3";
    case NotePlus: return "M12 3H6a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-7M16 3h6m-3-3v6M8 11h7M8 15h5";
    case Chat: return "M5 4h14a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2h-9l-5 3v-3a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2ZM8 9h8M8 13h4";
    case Panel: return "M5 3.5h14a2.5 2.5 0 0 1 2.5 2.5v12a2.5 2.5 0 0 1-2.5 2.5H5A2.5 2.5 0 0 1 2.5 18V6A2.5 2.5 0 0 1 5 3.5ZM9 4v16";
    case Plus: return "M12 4v16M4 12h16";
    case Open: return "M3 18V6a2 2 0 0 1 2-2h5l2.5 3H19a2 2 0 0 1 2 2v1.5M3 19l2.4-7.3a1.7 1.7 0 0 1 1.6-1.2h14a1.3 1.3 0 0 1 1.2 1.7l-2.1 6.4A2 2 0 0 1 18.2 20H4a1 1 0 0 1-1-1Z";
    case Document: return "M5 4a2 2 0 0 1 2-2h7l5 5v13a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2ZM14 2v5h5M8.5 12h7m-7 4h5.5";
    case File: return "M5 4a2 2 0 0 1 2-2h7l5 5v13a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2ZM14 2v5h5";
    case Word: return "M5 4a2 2 0 0 1 2-2h7l5 5v13a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2ZM14 2v5h5M8 11l2 7 2-5 2 5 2-7";
    case Pdf: return "M5 4a2 2 0 0 1 2-2h7l5 5v13a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2ZM14 2v5h5M8 17q5-6 4-8c-1-2-3 1 3 6q3 2 1 0c-1-1-5-1-8 2-1 2 0 2 1 0";
    case Archive: return "M3 4h18v5H3ZM5 9v11h14V9M10 13h4";
    case Slide: return "M3 4h18v13H3ZM8 21l4-4 4 4M8 13v-2m4 2V7m4 6V9";
    case Search: return "M17.5 10.5a7 7 0 1 1-14 0 7 7 0 0 1 14 0ZM15.5 15.5 21 21";
    case Settings: return "M9.5 4.2 10.3 2h3.4l.8 2.2 2.4 1.4 2.4-.4L21 8.1l-1.5 1.8v4.2l1.5 1.8-1.7 2.9-2.4-.4-2.4 1.4-.8 2.2h-3.4l-.8-2.2-2.4-1.4-2.4.4L3 15.9l1.5-1.8V9.9L3 8.1l1.7-2.9 2.4.4ZM15.3 12a3.3 3.3 0 1 1-6.6 0 3.3 3.3 0 0 1 6.6 0Z";
    case Sun: return "M16.5 12a4.5 4.5 0 1 1-9 0 4.5 4.5 0 0 1 9 0ZM12 2v2M12 20v2M2 12h2M20 12h2M5 5l1.5 1.5m11 11L19 19M5 19l1.5-1.5m11-11L19 5";
    case Moon: return "M20.9 14A9.3 9.3 0 0 1 10 3.1 9.2 9.2 0 1 0 20.9 14Z";
    case Down: return "m6 9 6 6 6-6";
    case Up: return "m6 15 6-6 6 6";
    case Left: return "m15 5-7 7 7 7";
    case Right: return "m9 5 7 7-7 7";
    case Close: return "M5 5l14 14M19 5 5 19";
    case Backspace: return "M9 5h11a1 1 0 0 1 1 1v12a1 1 0 0 1-1 1H9l-7-7 7-7Zm2 4 6 6m0-6-6 6";
    case Minimize: return "M4 12h16";
    case Maximize: return "M5 5h14v14H5Z";
    case Restore: return "M4 8h12v12H4ZM8 7V4h12v12h-3";
    case More: return "M5 12h.01M12 12h.01M19 12h.01";
    case Save: return "M5 3h11l5 5v11a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2ZM7 3v6h9V3M7 21v-8h10v8";
    case Edit: return "m4 15.8-.8 5 5-.8L20 8.2a2.2 2.2 0 0 0 0-3.1L18.9 4a2.2 2.2 0 0 0-3.1 0ZM14 6l4 4";
    case Split: return "M4.5 4h15a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2h-15a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2ZM12 4v16";
    case Eye: return "M1.5 12s3.8-7 10.5-7 10.5 7 10.5 7-3.8 7-10.5 7S1.5 12 1.5 12ZM15.2 12a3.2 3.2 0 1 1-6.4 0 3.2 3.2 0 0 1 6.4 0Z";
    case Undo: return "M3 10h11a6 6 0 0 1 0 12h-3M8 5l-5 5 5 5";
    case Redo: return "M21 10H10a6 6 0 0 0 0 12h3M16 5l5 5-5 5";
    case Heading: return "M4 4v16M17 4v16M4 12h13";
    case Bold: return "M6.5 4h7a4 4 0 0 1 0 8h-7ZM6.5 12H15a4 4 0 0 1 0 8H6.5Z";
    case Italic: return "M10 4h9M5 20h9M14.5 4l-5 16";
    case Strike: return "M18 7c-.5-2.1-2.5-3.7-6-3.7s-6 1.6-6 4c0 2.7 2.6 3.9 6 4.7s6 2 6 4.7c0 2.4-2.5 4-6 4s-5.7-1.4-6.4-3.8M3 12h18";
    case Code: return "m7 7-5 5 5 5m10-10 5 5-5 5M14 4l-4 16";
    case Link: return "M9.4 14.6a5 5 0 0 0 7 0l3.2-3.2a5 5 0 0 0-7-7L10.8 6M14.6 9.4a5 5 0 0 0-7 0l-3.2 3.2a5 5 0 0 0 7 7l1.8-1.6";
    case Image: return "M5 3.5h14a2 2 0 0 1 2 2v13a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-13a2 2 0 0 1 2-2ZM3 17l5-5 4 4 4-5 5 5M10 8.5a1.5 1.5 0 1 1-3 0 1.5 1.5 0 0 1 3 0Z";
    case List: return "M9 6h12M9 12h12M9 18h12M3 6h1M3 12h1M3 18h1";
    case Numbered: return "M10 6h11M10 12h11M10 18h11M3 5l1.8-1v6M3 15c0-2.8 5-2 3 .8L3 20h4";
    case Task: return "M21 11v7.5a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-13a2 2 0 0 1 2-2h11M8 11l4 4L21 5";
    case Quote: return "M4 17c3 0 5-2 5-6V6H3v6h6M15 17c3 0 5-2 5-6V6h-6v6h6";
    case Block: return "M8 3H4v18h4M16 3h4v18h-4M12 11v2";
    case Focus: return "M3 9V4a1 1 0 0 1 1-1h5M15 3h5a1 1 0 0 1 1 1v5M21 15v5a1 1 0 0 1-1 1h-5M9 21H4a1 1 0 0 1-1-1v-5";
    case ExitFocus: return "M3 9h6V3M15 3v6h6M21 15h-6v6M9 21v-6H3";
    case Check: return "m4 12 5 5L20 6";
    case Replace: return "M4 7h16m-5-5 5 5-5 5M20 17H4m5-5-5 5 5 5";
    case Outline: return "M3 5h18M7 12h14M7 19h14";
    case Graph: return "M15 5a3 3 0 1 1-6 0 3 3 0 1 1 6 0ZM8 18a3 3 0 1 1-6 0 3 3 0 1 1 6 0Zm14 0a3 3 0 1 1-6 0 3 3 0 1 1 6 0ZM6.5 15l4-7m3 0 4 7M8 18h8";
    case Spark: return "m10 4 2.2 6.8L19 13l-6.8 2.2L10 22l-2.2-6.8L1 13l6.8-2.2ZM19 1v6m-3-3h6";
    case Folder: return "M2 6a2 2 0 0 1 2-2h5l3 3h8a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2Z";
    case Command: return "M9 9V6a3 3 0 1 0-3 3h12a3 3 0 1 0-3-3v12a3 3 0 1 0 3-3H6a3 3 0 1 0 3 3Z";
    case Table: return "M3 4h18v16H3ZM3 9h18M3 15h18M9 9v11M15 9v11";
    case Underline: return "M6 3v8a6 6 0 1 0 12 0V3M4 21h16";
    case Marker: return "m6 12 6 6 10-10-6-6ZM8 14l-5 5v2h3l5-5M12 21h10";
    case Copy: return "M9 8h10a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H9a2 2 0 0 1-2-2v-9a2 2 0 0 1 2-2ZM3 16V5a2 2 0 0 1 2-2h10";
    case Formula: return "M19 6V4H5l8 8-8 8h14v-2";
    case Diagram: return "M8 2h8v6H8ZM2 16h7v6H2Zm13 0h7v6h-7ZM12 8v4m-7 4v-4h14v4";
    case Download: return "M12 2v13m-5-5 5 5 5-5M3 15v5h18v-5";
    case External: return "M10 4H5a2 2 0 0 0-2 2v13a2 2 0 0 0 2 2h13a2 2 0 0 0 2-2v-5M14 3h7v7M21 3 10 14";
    case Refresh: return "M21 10a9 9 0 1 0-2 8M21 3v7h-7";
    case Grid: return "M4.5 3h4A1.5 1.5 0 0 1 10 4.5v4A1.5 1.5 0 0 1 8.5 10h-4A1.5 1.5 0 0 1 3 8.5v-4A1.5 1.5 0 0 1 4.5 3Zm11 0h4A1.5 1.5 0 0 1 21 4.5v4a1.5 1.5 0 0 1-1.5 1.5h-4A1.5 1.5 0 0 1 14 8.5v-4A1.5 1.5 0 0 1 15.5 3Zm0 11h4a1.5 1.5 0 0 1 1.5 1.5v4a1.5 1.5 0 0 1-1.5 1.5h-4A1.5 1.5 0 0 1 14 19.5v-4a1.5 1.5 0 0 1 1.5-1.5Zm-11 0h4a1.5 1.5 0 0 1 1.5 1.5v4A1.5 1.5 0 0 1 8.5 21h-4A1.5 1.5 0 0 1 3 19.5v-4A1.5 1.5 0 0 1 4.5 14Z";
    case Sort: return "M3 5h12M3 11h9M3 17h6M18 6v14m-4-4 4 4 4-4";
    case Pin: return "m14 2 8 8-2 2-2-1-4 5-1 4L4 11l4-1 5-4-1-2 2-2ZM8.5 15.5 3 21";
    case Rows: return "M4 5h.2M4 12h.2M4 19h.2M9 5h11M9 12h11M9 19h11";
    case Microphone: return "M8.5 5.5a3.5 3.5 0 1 1 7 0v6a3.5 3.5 0 1 1-7 0ZM5 11a7 7 0 0 0 14 0M12 18v4M8 22h8";
    case Logo: break;
    }
    return "";
}

QPixmap draw(Glyph glyph, const QColor &color, int size, int scale)
{
    const auto stroke = glyph == Glyph::More ? "3.5" : glyph == Glyph::Bold ? "2.9" : "1.8";
    QSvgRenderer renderer;
    if (glyph == Glyph::Logo) renderer.load(QStringLiteral(":/inkk.svg"));
    else renderer.load(QStringLiteral(R"(<svg viewBox="0 0 24 24" xmlns="http://www.w3.org/2000/svg">
            <path fill="none" stroke="%1" stroke-width="%2" stroke-linecap="round"
            stroke-linejoin="round" d="%3"/></svg>)").arg(color.name(),stroke,path(glyph)).toUtf8());
    QPixmap image(size * scale, size * scale);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter);
    painter.end();
    image.setDevicePixelRatio(scale);
    return image;
}
} // namespace

QIcon icon(Glyph glyph, const QColor &color, int size, const QColor &selected)
{
    QIcon result;
    for (int scale : {1, 2, 3}) {
        result.addPixmap(draw(glyph, color, size, scale));
        if (selected.isValid())
            result.addPixmap(draw(glyph,selected,size,scale),QIcon::Selected);
    }
    return result;
}

QColor folderTone(QStringView name)
{
    // File tree, compact list and overview share a stable six-colour palette.
    static const QColor tones[]{"#ab7990","#ca9151","#8782b8","#569d8e","#bd7761","#668eb9"};
    quint32 hash=2166136261u;
    for (const auto ch:name) hash=(hash^ch.unicode())*16777619u;
    return tones[hash%std::size(tones)];
}

QIcon folderIcon(const Theme &colors, const QColor &tone, int size)
{
    // Qt selects the icon's On state for expanded tree items, including
    // keyboard navigation and branches restored after a workspace refresh.
    const auto edge=colors.mix(tone,colors.ink,colors.dark ? .45 : .32);
    const auto leaf=colors.mix(tone,colors.paper,colors.dark ? .5 : .72);
    QIcon result;
    for (const auto state : {QIcon::Off,QIcon::On}) {
        const auto body=state==QIcon::Off
            ? QStringLiteral(R"(<path d="M2.3 9h19.4v9A2.2 2.2 0 0 1 19.5 20H4.5a2.2 2.2 0 0 1-2.2-2Z"/>)")
            : QStringLiteral(R"(<path d="M2.5 18.5 5 11.8A2.7 2.7 0 0 1 7.6 10H21a1.5 1.5 0 0 1 1.4 2l-2.2 6.5A2.3 2.3 0 0 1 18 20H4.2a1.7 1.7 0 0 1-1.7-1.5Z"/>)");
        const auto svg=QStringLiteral(R"(<svg viewBox="0 0 24 24" xmlns="http://www.w3.org/2000/svg"
            fill="%1" stroke="%2" stroke-width="1.6" stroke-linejoin="round">
            <path fill="%3" d="M2.3 17.8V6a2.2 2.2 0 0 1 2.2-2.2H9c1.5 0 2 2.9 4 2.9h6.5A2.2 2.2 0 0 1 21.7 9l-3 10.6H4.4Z"/>
            %4</svg>)").arg(leaf.name(),edge.name(),tone.name(),body);
        QSvgRenderer renderer(svg.toUtf8());
        for (int scale : {1,2,3}) {
            QPixmap pixmap(size*scale,size*scale);
            pixmap.fill(Qt::transparent);
            QPainter painter(&pixmap);
            renderer.render(&painter);
            painter.end();
            pixmap.setDevicePixelRatio(scale);
            result.addPixmap(pixmap,QIcon::Normal,state);
            result.addPixmap(pixmap,QIcon::Selected,state);
        }
    }
    return result;
}

QToolButton *toolButton(Glyph glyph, const QString &hint, int size)
{
    auto *button = new QToolButton;
    button->setToolTip(hint);
    button->setAccessibleName(hint.section('\t', 0, 0));
    button->setIconSize({size, size});
    button->setFixedSize(32, 32);
    button->setFocusPolicy(Qt::TabFocus);
    button->setCursor(Qt::PointingHandCursor);
    setGlyph(button, glyph);
    return button;
}

void setGlyph(QToolButton *button, Glyph glyph)
{
    button->setProperty("glyph", static_cast<int>(glyph));
    auto color = button->window()->property(button->property("accent").toBool() ? "accentColor" : "iconColor").value<QColor>();
    if (!color.isValid()) color = button->palette().color(QPalette::ButtonText);
    if (button->objectName() == "primary") color = button->window()->palette().color(QPalette::Base);
    const int pixels=button->iconSize().width();
    QIcon glyphIcon;
    auto muted=color;
    muted.setAlpha(90);
    for (int scale : {1,2}) {
        auto pixmap=draw(glyph,color,pixels,scale);
        glyphIcon.addPixmap(pixmap);
        QPainter mask(&pixmap);
        mask.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        mask.fillRect(QRect(0,0,pixels,pixels),muted);
        mask.end();
        glyphIcon.addPixmap(pixmap,QIcon::Disabled);
    }
    button->setIcon(glyphIcon);
}

void addDivider(QBoxLayout *row)
{
    auto *line = new QFrame;
    line->setObjectName("divider");
    line->setFixedSize(1, 18);
    row->addSpacing(6);
    row->addWidget(line);
    row->addSpacing(6);
}

void applyTheme(QWidget *window, const Theme &t)
{
    window->setProperty("dark", t.dark);
    window->setProperty("accentColor", t.accent);
    window->setProperty("iconColor", t.mix(t.ink,t.sidebar,.21));
    auto css = QStringLiteral(R"css(
        QWidget { color:@text; }
        QMainWindow, QWidget#page, QTextEdit, QTextBrowser { background:@bg; }
        QTextEdit, QTextBrowser, QListWidget { border:none; outline:0; selection-background-color:@selection; selection-color:@text; }
        QWidget#overlayShade { background:rgba(17,25,22,@shade); }
        QLabel#caption { color:@sub; font-size:@captionSize; font-weight:600; }
        QLabel#status { color:@sub; font-size:@statusSize; }
        QWidget#statusbar QToolButton[information="true"] {
            color:@sub; font-size:@statusSize; margin-left:5px; padding:1px 6px; border-radius:5px;
        }
        QWidget#statusbar QToolButton[information="true"]:enabled:hover { background:@hover; color:@title; }
        QWidget#topbar { background:@bg; }
        QWidget#toolbar, QWidget#searchbar { border-bottom:1px solid @border; }
        QWidget#sidebar QToolButton:checked { color:@accent; background:@tab; border-radius:7px; }
        QWidget#sidebar QToolButton:hover { background:@sideHover; }
        QToolButton[start="true"] { text-align:left; padding-left:8px; }
        QToolButton#workspace, QLabel#sideTitle { color:@title; font-weight:600; font-size:@workspaceSize; padding:0 5px; }
        QToolButton#workspace { text-align:left; }
        QToolButton#openPreferences { color:@sub; }
        QToolButton#tabClose { border-radius:4px; }
        QToolButton#tabClose:hover { background:@scroll; }
        QToolButton#allTabs { color:@sub; font-size:12px; padding:0; }
        QToolButton[caption="true"] { border-radius:0; }
        QToolButton#sectionJump { color:@sub; font-size:@statusSize; padding:0 5px; }
        QToolButton#sectionJump:hover { color:@text; }
        QToolButton#pathPart { color:@sub; padding:0; }
        QWidget#folderTrail QToolButton#pathPart { color:@title; }
        QListView#folderItems { background:@bg; border:none; outline:0; }
        QLabel#folderEmpty { color:@sub; }
        QTabBar#folderScopes { background:transparent; border:none; }
        QTabBar#folderScopes::tab { color:@sub; padding:7px 6px; margin:0 6px;
            background:transparent; border:none; border-bottom:2px solid transparent; }
        QTabBar#folderScopes::tab:selected { color:@accent; border-bottom:2px solid @accent; }
        QTabBar#folderScopes::tab:!selected:hover { color:@title; border-bottom-color:@border; }
        QToolButton#folderCreate { background:@activeTab; color:@accent; border-radius:7px; padding:0 8px; }
        QToolButton#folderCreate:hover, QToolButton#folderCreate:pressed { background:@tint; }
        QLineEdit#folderFilter { border:none; background:@well; border-radius:7px; padding:5px 10px; }
        QFrame#divider, QSplitter::handle { background:@border; border:0; }
        QFrame#notePopup { background:@bg; border:1px solid @buttonLine; border-radius:8px; }
        QLabel#peekTitle { color:@title; font-weight:600; }
        QLabel#peekText { color:@label; }
        QToolButton { background:transparent; border:1px solid transparent; border-radius:5px; color:@label; padding:0; }
        QToolButton:hover, QToolButton:pressed { background:@hover; }
        QToolButton:checked { background:@tint; color:@accent; }
        QToolButton:focus { border:1px solid @accent; }
        QWidget#searchbar QToolButton:disabled { color:@sub; background:transparent; }
        QToolButton#replaceOne, QToolButton#replaceAll { background:@well; border-radius:6px; }
        QToolButton#replaceOne:enabled:hover, QToolButton#replaceAll:enabled:hover { background:@hover; color:@title; }
        QToolButton#close:hover { background:#c42b1c; }
        QToolButton#close:pressed { background:#a4251a; }
        QToolButton::menu-indicator { image:none; }
        QDialog, QWidget#popup, QWidget#drawer { background:@bg; }
        QDialog[inkkDialog="true"] { background:transparent; }
        QWidget#dialogShade { background:rgba(16,22,21,@dialogShade); }
        QDialog[inkkDialog="true"] > QWidget#dialogShade { border-radius:10px; }
        QLabel#dialogTitle { color:@title; }
        QTextEdit#dialogText { color:@sub; background:transparent; padding:0; border:none; }
        QLabel#dialogError { color:@danger; }
        QToolButton#dialogClose { border-radius:5px; }
        QWidget#dialogBody QProgressBar { background:@well; border-radius:2px; }
        QWidget#dialogBody QProgressBar::chunk { background:@accent; border-radius:2px; }
        QListWidget#changedNotes { background:@side; border:1px solid @border; border-radius:6px; padding:3px; }
        QWidget#drawer { border-left:1px solid @border; }
        QFrame#bubble { border:1px solid @border; border-radius:5px; background:@bg; }
        QWidget#notice { background:@tint; }
        QTabBar#notebooks { background:transparent; border:none; }
        QTabBar#notebooks::tab { padding:0 6px 0 12px; margin:5px 2px; color:@sub; background:transparent;
            border:none; border-radius:7px; }
        QTabBar#notebooks::tab:selected { background:@activeTab; color:@accent; }
        QTabBar#notebooks::tab:only-one:selected { background:transparent; color:@title; }
        QTabBar#notebooks::tab:!selected:hover { background:@well; }
        QWidget#statusbar QToolButton[mode] { background:@well; border-radius:0; }
        QWidget#statusbar QToolButton[mode="edit"] { border-top-left-radius:7px; border-bottom-left-radius:7px; }
        QWidget#statusbar QToolButton[mode="preview"] { border-top-right-radius:7px; border-bottom-right-radius:7px; }
        QWidget#statusbar QToolButton[mode]:hover { background:@hover; }
        QWidget#statusbar QToolButton[mode]:checked { color:@accent; background:@tint; border-radius:7px; }
        QProgressBar { background:transparent; border:none; }
        QProgressBar::chunk { background:@accent; }
        QTreeWidget, QListWidget, QListView#commandResults, QListView#fontOptions { background:transparent; border:0; outline:0; }
        QTreeWidget#documents { selection-background-color:transparent; }
        QTreeWidget#documents::item { padding:2px 5px 2px 2px; color:@text; height:28px; background:transparent; }
        QTreeWidget#documents::item:selected { color:@accent; }
        QTableWidget, QTableView { border:1px solid @border; gridline-color:@border; background:@bg; alternate-background-color:@side; outline:none; }
        QHeaderView::section { border:none; background:@side; color:@sub; padding:6px; }
        QComboBox, QPushButton { background:@bg; color:@text; padding:6px 12px; border:1px solid @border; border-radius:6px; }
        QPushButton:hover, QComboBox:hover { background:@hover; }
        QComboBox::drop-down { border:none; width:25px; }
        QComboBox::down-arrow { image:url(:/ui/down.svg); width:14px; height:14px; }
        QComboBox::down-arrow:on { image:url(:/ui/up.svg); }
        QComboBox:on { border-color:@accent; }
        QLineEdit#fontSearch, QLineEdit#tabSearch { padding:0 2px; border:none; background:transparent; }
        QLineEdit#commandSearch { padding:0; border:none; background:transparent; font-size:@workspaceSize; }
        QToolButton#closePalette { background:@well; color:@sub; font-size:@captionSize;
            border:1px solid @border; border-radius:5px; padding:0; }
        QToolButton#closePalette:hover { background:@hover; color:@title; }
        QTabBar#paletteScopes { background:transparent; border:none; }
        QTabBar#paletteScopes::tab { color:@sub; padding:5px 10px; margin:0 2px; border:none; border-radius:6px;
            background:transparent; font-size:@captionSize; }
        QTabBar#paletteScopes::tab:!selected:hover { color:@title; background:@hover; }
        QTabBar#paletteScopes::tab:selected { color:@accent; background:@activeTab; font-weight:600; }
        QFrame#paletteRule { background:@border; border:0; }
        QLabel#paletteCount, QLabel#paletteEmpty { color:@sub; font-size:@captionSize; }
        QFrame#fontMenuLine, QFrame#tabMenuLine { background:@border; border:0; }
        QLabel#tabCount { color:@sub; font-size:@captionSize; }
        QToolButton#closeSelectedTabs { color:@accent; background:@tint; border-radius:4px; padding:0 7px; }
        QToolButton#closeSelectedTabs:hover { background:@selection; }
        QListWidget#openTabs { padding:0; border:none; background:transparent; }
        QComboBox:editable { padding:1px 6px; }
        QComboBox QLineEdit { border:0; }
        QComboBox QAbstractItemView { background:@bg; color:@text; selection-background-color:@tint; selection-color:@accent; }
        QListView#choiceOptions { border:1px solid @border; padding:4px; outline:none; }
        QListView#choiceOptions::item { padding:6px 9px; border-radius:4px; }
        QListView#choiceOptions::item:hover { background:@hover; }
        QListView#choiceOptions::item:selected { background:@tint; color:@accent; }
        QListWidget#settingsPages { background:transparent; border-radius:10px; padding:6px; }
        QListWidget#settingsPages::item { padding:0px 6px; }
        QListWidget#settingsPages::item:selected { background:@tint; color:@accent; font-weight:600; }
        QLabel#settingsTitle { color:@title; font-weight:600; font-size:@sectionSize; }
        QLabel#codeSample { color:@sub; }
        QPushButton#resetTypography, QPushButton#resetShortcuts { background:transparent; color:@sub; padding:4px 7px; border-color:transparent; }
        QPushButton#resetTypography:disabled { color:@muted; }
        QPushButton#resetTypography:hover:enabled, QPushButton#resetShortcuts:hover { background:@hover; color:@text; }
        QPushButton#resetTypography:focus, QPushButton#resetShortcuts:focus { border-color:@accent; }
        QTableWidget#shortcutTable { border:none; }
        QTableWidget#shortcutTable::item { padding:0 5px; border-bottom:1px solid @border; }
        QTableWidget#shortcutTable::item:hover { color:@accent; }
        QCheckBox { spacing:8px; }
        QPushButton:default, QPushButton#primary, QPushButton:checked { background:@accent; color:@bg; border:1px solid @accent; }
        QPushButton[settingChoice="true"] { padding:6px 9px; }
        QPushButton[settingChoice="true"]:checked { background:@activeTab; color:@accent; border-color:@choice; }
        QPushButton[settingChoice="true"]:focus { border-color:@accent; }
        QPushButton#dialogPrimary, QPushButton#dialogDanger, QPushButton#dialogCancel, QPushButton#dialogExtra {
            padding:4px 15px; font-weight:500; border-radius:6px;
        }
        QPushButton#dialogCancel, QPushButton#dialogExtra { color:@text; background:@bg; border:1px solid @buttonLine; }
        QPushButton#dialogCancel:hover, QPushButton#dialogExtra:hover { background:@hover; }
        QPushButton#dialogPrimary { background:@accent; color:@bg; border:1px solid @accent; }
        QPushButton#dialogPrimary:hover, QPushButton#dialogPrimary:pressed { background:@press; border-color:@press; }
        QPushButton#dialogDanger { background:@dangerFill; color:white; border:1px solid @dangerFill; }
        QPushButton#dialogDanger:hover, QPushButton#dialogDanger:pressed { background:#a03831; border-color:#a03831; }
        QPushButton#dialogDiscard { background:transparent; color:@danger; border:1px solid transparent; padding:4px 9px; }
        QPushButton#dialogDiscard:hover { background:@dangerTint; }
        QPushButton#dialogCancel:focus, QPushButton#dialogExtra:focus { border-color:@accent; }
        QPushButton#dialogDiscard:focus, QPushButton#dialogDanger:focus { border-color:@danger; }
        QPushButton#dialogPrimary:disabled, QPushButton#dialogDiscard:disabled {
            background:@side; color:@muted; border-color:@border;
        }
        QPushButton:disabled { background:@side; color:@muted; border-color:@border; }
        QPlainTextEdit { border:1px solid @border; border-radius:7px; background:@bg; padding:6px; }
        QGroupBox { border:1px solid @border; border-radius:6px; padding:12px; margin-top:12px; }
        QGroupBox::title { subcontrol-origin:margin; left:10px; padding:0 4px; color:@sub; }
        QToolTip { background:@bg; color:@text; border:1px solid @border; padding:4px; }
        QScrollArea { border:none; background:@bg; }
        QScrollArea > QWidget > QWidget { background:@bg; }
        QListWidget::item { border-radius:4px; padding:0px 9px; color:@label; }
        QListWidget::item:hover { background:@hover; }
        QListWidget::item:selected { background:@tint; color:@accent; }
        QLineEdit, QSpinBox { background:@bg; color:@text; border:1px solid @border; border-radius:6px; padding:5px 8px; selection-background-color:@selection; selection-color:@text; }
        QSpinBox[stepper="true"] { padding:0 31px; }
        QSpinBox[stepper="true"] QLineEdit { padding:0; border:none; background:transparent; }
        QSpinBox[stepper="true"]:hover, QComboBox:hover { border-color:@buttonLine; }
        QSpinBox QToolButton:disabled { background:transparent; }
        QSlider[valueSlider="true"]::groove:horizontal { height:4px; border-radius:2px; background:@scroll; }
        QSlider[valueSlider="true"]::sub-page:horizontal { background:@accent; border-radius:2px; }
        QSlider[valueSlider="true"]::handle:horizontal {
            width:12px; margin:-5px 0; border:1px solid @accent; background:@accent; border-radius:7px;
        }
        QSlider[valueSlider="true"]::handle:horizontal:hover { background:@press; border-color:@press; }
        QSlider[valueSlider="true"]::handle:horizontal:focus { background:@bg; border:3px solid @accent; width:8px; }
        QLineEdit:focus, QSpinBox:focus, QComboBox:focus, QPushButton:focus { border-color:@accent; }
        QScrollBar:vertical { width:9px; background:transparent; margin:1px; }
        QScrollBar::handle:vertical { min-height:30px; background:@scroll; border-radius:3px; }
        QScrollBar::handle:vertical:hover { background:@muted; }
        QScrollBar::handle:vertical:disabled { background:transparent; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:none; }
        QScrollBar:horizontal { height:9px; background:transparent; margin:1px; }
        QScrollBar::handle:horizontal { min-width:30px; background:@scroll; border-radius:3px; }
        QScrollBar::handle:horizontal:hover { background:@muted; }
        QScrollBar::handle:horizontal:disabled { background:transparent; }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width:0; }
        QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background:none; }
    )css");
    const int size=window->font().pixelSize();
    const QColor danger(t.dark ? "#ffada4" : "#af3d35");
    css.replace("@shade",t.dark?"100":"35")
       .replace("@dialogShade",t.dark?"86":"30")
       .replace("@title",t.title.name())
       .replace("@buttonLine",t.mix(t.paper,t.ink,.19).name())
       .replace("@dangerTint",t.mix(t.paper,danger,.092).name())
       .replace("@dangerFill",t.dark?"#ba4740":"#b73e36")
       .replace("@danger",danger.name())
       .replace("@captionSize",QString::number(qMax(12,size-1))+"px")
       .replace("@workspaceSize",QString::number(size+1)+"px")
       .replace("@sectionSize",QString::number(qMax(15,size+2))+"px")
       .replace("@statusSize",QString::number(qMax(12,size-1))+"px")
       .replace("@tab",t.dark ? t.mix(t.sidebar,t.ink,.135).name() : t.paper.name())
       .replace("@activeTab",t.mix(t.paper,t.accent,t.dark ? .16 : .09).name())
       .replace("@choice",t.mix(t.paper,t.accent,.57).name())
       .replace("@sideHover",t.dark ? "rgba(255,255,255,22)" : "rgba(28,53,66,16)")
       .replace("@bg",t.paper.name()).replace("@side",t.sidebar.name())
       .replace("@border",t.border.name()).replace("@text",t.ink.name())
       .replace("@label",t.mix(t.ink,t.sidebar,.18).name()).replace("@sub",t.subtle.name())
       .replace("@muted",t.muted.name()).replace("@accent",t.accent.name())
       .replace("@tint",t.tint.name()).replace("@well",t.card.name())
       .replace("@hover",t.hover.name()).replace("@selection",t.selection.name())
       .replace("@scroll",t.mix(t.paper,t.ink,.18).name()).replace("@press",t.mix(t.accent,t.title,.17).name());
    QPalette palette = window->palette();
    palette.setColor(QPalette::Window, t.paper);
    palette.setColor(QPalette::Base, t.paper);
    palette.setColor(QPalette::AlternateBase, t.sidebar);
    palette.setColor(QPalette::Text, t.ink);
    palette.setColor(QPalette::WindowText, t.ink);
    palette.setColor(QPalette::Button, t.card);
    palette.setColor(QPalette::ButtonText, t.ink);
    // Shared by the window and popovers, including Qt 6.4 where the
    // stylesheet property for placeholder text is not supported.
    palette.setColor(QPalette::PlaceholderText, t.subtle);
    palette.setColor(QPalette::Highlight, t.selection);
    palette.setColor(QPalette::HighlightedText, t.title);
    window->setPalette(palette);
    // A popup has its own native window, independent of the widget palette.
    QPalette menuPalette = palette;
    menuPalette.setColor(QPalette::Highlight, t.tint);
    menuPalette.setColor(QPalette::Button, t.mix(t.paper,t.ink,t.dark ? .11 : .057));
    menuPalette.setColor(QPalette::Mid, t.mix(t.ink,t.paper,t.dark ? .26 : .30));
    menuPalette.setColor(QPalette::Midlight, t.mix(t.paper,t.ink,t.dark ? .16 : .13));
    menuPalette.setColor(QPalette::Link, t.accent);
    window->setProperty("menuPalette",menuPalette);
    window->setStyleSheet(css);
    for (auto *button : window->findChildren<QToolButton *>()) {
        if (button->property("glyph").isValid())
            setGlyph(button, static_cast<Glyph>(button->property("glyph").toInt()));
    }
}
} // namespace inkk
