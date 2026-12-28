#pragma once

#include <QIcon>
#include "theme.h"
#include <QString>

class QBoxLayout;
class QToolButton;

namespace inkk {

enum class Glyph {
    Logo, Panel, Plus, Open, Document, Search, Settings, Sun, Moon,
    Down, Up, Right, Left, Close, Backspace, Minimize, Maximize, Restore, More, Save,
    Edit, Split, Eye, Undo, Redo, Heading, Bold, Italic, Strike, Code, Link, Image,
    List, Numbered, Task, Quote, Block, Focus, ExitFocus, Check, Replace, Outline,
    Graph, Spark, Folder, Command, Table, Underline, Marker, Copy, Formula, Diagram, Download, Refresh, Microphone,
    Menu, Back, Forward, NotePlus, Chat, Word, Pdf, Archive, Slide, File, External,
    Grid, Sort, Pin, Rows
};

void installInterfaceStyle();
QIcon icon(Glyph glyph, const QColor &color, int size = 18, const QColor &selected = {});
QColor folderTone(QStringView name);
QIcon folderIcon(const Theme &colors, const QColor &tone, int size);
QToolButton *toolButton(Glyph glyph, const QString &hint, int size = 18);
void setGlyph(QToolButton *button, Glyph glyph);
void addDivider(QBoxLayout *row);
void applyTheme(QWidget *window, const Theme &theme);

} // namespace inkk
