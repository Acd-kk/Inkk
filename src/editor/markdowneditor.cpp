#include "markdowneditor.h"
#include "sourcegutter.h"
#include "markdown/markdowncommands.h"
#include "paperlayout.h"
#include "render/pagemetrics.h"
#include "documents/session.h"
#include "ui/shortcuts.h"

#include <QApplication>
#include <QAction>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFileInfo>
#include <QImageReader>
#include <QKeyEvent>
#include <QInputMethodEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QTimer>
#include <QToolTip>
#include <algorithm>

namespace inkk {
namespace {

bool hidesSource(const Block &block, const QTextCursor &cursor)
{
    // Between paired emphasis markers a temporary rule is already editable.
    if (block.kind==Kind::Rule) return cursor.atBlockStart() || cursor.atBlockEnd();
    const int line=cursor.blockNumber();
    return (block.figure() && block.closed) || block.kind==Kind::Table ||
           (block.kind==Kind::Code && block.closed && (line==block.first || line==block.last));
}

} // namespace

MarkdownEditor::MarkdownEditor(QWidget *parent) : QTextEdit(parent)
{
    setAcceptRichText(false);
    setObjectName("editor");
    setAccessibleName(tr("Markdown 编辑区"));
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // Keep wrapping stable when the last line crosses the viewport boundary.
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setFrameStyle(QFrame::NoFrame);
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
    style.colors = themeFor(false);
    numbers=new SourceGutter(this);
    attach(new QTextDocument(this));
    updatePage();
    connect(this, &QTextEdit::textChanged, this, [this] {
        pairedFence = false;
        gridDrag = GridDrag::None;
        gridSelected = false;
        hovered = dragFrom = dragTo = -1;
        gripPointer = {-1,-1};
    });
    connect(this, &QTextEdit::cursorPositionChanged, this, [this] {
        pairedFence = false;
        if (changing) return;
        paper->setCaret(textCursor().position());
        if (typewriter && hasFocus())
            ensureWritingPosition();
    });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        hovered = -1;
        gripPointer = {-1,-1};
        viewport()->update(0,0,page::gutter,viewport()->height());
    });
}

void MarkdownEditor::attach(QTextDocument *doc, const QString &fileLanguage, const QString &base, bool live)
{
    QScopedValueRollback guard(changing, true);
    language = fileLanguage;
    directory = base;
    visual = live && language.isEmpty();
    pairedFence = false;
    hovered = dragFrom = dragTo = -1;
    gripPointer = {-1,-1};
    gridLine = -1;
    gridDrag = GridDrag::None;
    gridSelected = false;
    paper = qobject_cast<PaperLayout *>(doc->documentLayout());
    if (!paper) {
        const bool undoEnabled = doc->isUndoRedoEnabled();
        const bool modified = doc->isModified();
        doc->setUndoRedoEnabled(false);
        doc->setDocumentMargin(0);
        paper = new PaperLayout(doc,language);
        doc->setDocumentLayout(paper);
        doc->setUndoRedoEnabled(undoEnabled);
        doc->setModified(modified);
    }
    disconnect(lineCountConnection);
    const auto geometryGuard=paper->managingGeometry();
    setDocument(doc);
    lineCountConnection=connect(doc,&QTextDocument::blockCountChanged,this,[this]{
        if (!visual && style.lineNumbers && numbers->width()!=numbers->preferredWidth())
            updatePage();
    });
    // The window restores the cursor and splitter before configure() sets
    // the viewport. The previous tab can still have a different column size.
}

void MarkdownEditor::load(const QString &text)
{
    QScopedValueRollback guard(changing, true);
    setPlainText(text);
    auto cursor = textCursor();
    cursor.movePosition(QTextCursor::Start);
    setTextCursor(cursor);
    verticalScrollBar()->setValue(0);
    paper->setRawBlock(-1);
    paper->setCaret(0);
    document()->setModified(false);
}

QString MarkdownEditor::source() const
{
    return document()->toRawText().replace(QChar::ParagraphSeparator, '\n');
}

const Manuscript &MarkdownEditor::manuscript() const
{
    return paper->model();
}

QList<Heading> MarkdownEditor::headings() const
{
    return manuscript().headings();
}

void MarkdownEditor::setAppearance(bool dark, int pixels)
{
    auto next = style;
    next.size = pixels;
    next.colors = themeFor(dark);
    configure(next, directory, visual, focusParagraph, typewriter, autoPair, language);
}

void MarkdownEditor::configure(const WritingStyle &next, const QString &base, bool live,
                               bool focusOn, bool centered, bool pairs, const QString &fileLanguage)
{
    const bool wrappingChanged=!live && !visual && style.wrapSource!=next.wrapSource;
    const bool keepCaret=wrappingChanged && viewport()->rect().intersects(cursorRect());
    style = next;
    hovered = dragFrom = dragTo = -1;
    gripPointer = {-1,-1};
    directory = base;
    language = fileLanguage;
    visual = live;
    if (!live) {
        gridDrag = GridDrag::None;
        gridSelected = false;
    }
    focusParagraph = focusOn;
    typewriter = centered;
    autoPair = pairs;
    const bool modified = document()->isModified();
    updatePage();
    document()->setModified(modified);
    if (keepCaret) ensureCursorVisible();
    if (typewriter)
        ensureWritingPosition();
}

void MarkdownEditor::updatePage()
{
    if (!paper) return;
    const auto geometryGuard=paper->managingGeometry();
    auto *scroll=verticalScrollBar();
    const int y=scroll->value();
    const bool preserve=!changing && !typewriter && isVisible() && y>0;
    const bool atEnd=y==scroll->maximum();
    const int row=preserve ? paper->lineAt(y) : 0;
    const auto before=paper->rectFor(row);
    const qreal within=(y-before.top())/qMax(1.,before.height());
    const auto font = visual ? style.body() : style.mono(style.size);
    // Changing the widget font can reflow QTextEdit immediately. Capture
    // the old scroll anchor before either font or viewport margins change.
    if (this->font()!=font) setFont(font);
    if (document()->defaultFont() != font)
        document()->setDefaultFont(font);
    const bool wrap=visual || style.wrapSource;
    setHorizontalScrollBarPolicy(wrap ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    if (wrap) horizontalScrollBar()->setValue(0);
    // A fixed number column stays outside the text viewport, even on a
    // horizontally scrolled line. The block grip lives inside the live page.
    const bool showNumbers=!visual && style.lineNumbers;
    const int gutter=showNumbers ? numbers->preferredWidth() : 0;
    const int column=visual ? page::sideMargin(width(),style.width) : qBound(12,width()/40,26);
    const int left=visual ? column-page::gutter : showNumbers ? gutter+12 : column;
    setViewportMargins(left,0,qMax(0,column-scroll->sizeHint().width()),0);
    numbers->setVisible(showNumbers);
    if (showNumbers) {
        numbers->setGeometry(0,viewport()->y(),gutter,viewport()->height());
        numbers->update();
    }
    const int pad = typewriter ? qMax(20, viewport()->height()/2-style.size)
                              : visual ? page::verticalMargin(height()) : page::sourcePadding;
    paper->configure(style, directory, visual, focusParagraph, pad,viewport()->width(),language);
    // setDocument temporarily puts the caret at zero. Wait for the restored
    // cursor before deciding whether to collapse a table or formula's source.
    if (!changing) paper->setCaret(textCursor().position());
    if (preserve) {
        const auto after=paper->rectFor(row);
        scroll->setValue(atEnd ? scroll->maximum() : qRound(after.top()+within*after.height()));
    }
    viewport()->update();
}

void MarkdownEditor::resizeEvent(QResizeEvent *event)
{
    if (!paper) return QTextEdit::resizeEvent(event);
    const auto geometryGuard=paper->managingGeometry();
    QTextEdit::resizeEvent(event);
    if (!changing) updatePage();
}

void MarkdownEditor::ensureWritingPosition()
{
    if (!paper || changing || !isVisible())
        return;
    auto *scroll = verticalScrollBar();
    if (typewriter)
        scroll->setValue(scroll->value() + cursorRect().center().y() - viewport()->height() / 2);
    else
        ensureCursorVisible();
}

void MarkdownEditor::jumpTo(int position)
{
    auto cursor = textCursor();
    cursor.setPosition(qBound(0, position, document()->characterCount() - 1));
    setTextCursor(cursor);
    auto *scroll = verticalScrollBar();
    scroll->setValue(scroll->value() + cursorRect().top() - (typewriter ? viewport()->height() / 2 : 26));
    setFocus();
}

void MarkdownEditor::replaceRange(int start, int end, const QString &text, int caret)
{
    if (start > end || start < 0 || end >= document()->characterCount())
        return;
    auto cursor = textCursor();
    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    cursor.beginEditBlock();
    cursor.insertText(text);
    cursor.endEditBlock();
    if (caret >= 0)
        cursor.setPosition(qBound(0, caret, document()->characterCount() - 1));
    setTextCursor(cursor);
}

void MarkdownEditor::revealSource(int first)
{
    if (first < 0 || first >= manuscript().lines.size())
        return;
    const auto b = manuscript().at(first);
    paper->setRawBlock(b.first);
    auto c = textCursor();
    c.setPosition(manuscript().offsets[qMin(b.last, b.first + 1)]);
    setTextCursor(c);
    setFocus();
}

void MarkdownEditor::moveBlock(int from, int to)
{
    const auto &m = manuscript();
    if (isReadOnly() || from == to || from < 0 || to < 0 || from >= m.blocks.size() || to >= m.blocks.size())
        return;
    // Reorder content, leaving paragraph breaks (including repeated and
    // space-only lines) in their slots. Mouse and keyboard share this path.
    const int first=qMin(from,to), last=qMax(from,to);
    QList<int> order;
    for (int i=first; i<=last; ++i)
        if (i==from || m.blocks[i].kind!=Kind::Blank) order.append(i);
    if (order.size()<2) return;
    order.move(from<to ? 0 : order.size()-1, from<to ? order.size()-1 : 0);
    QString replacement;
    const int start=m.start(m.blocks[first]);
    int next=0, caret=start;
    for (int i=first; i<=last; ++i) {
        if (i!=first) replacement+='\n';
        const int index=i!=from && m.blocks[i].kind==Kind::Blank ? i : order[next++];
        if (index==from) caret=start+int(replacement.size());
        replacement+=m.raw(m.blocks[index]);
    }
    replaceRange(start,m.end(m.blocks[last]),replacement,caret);
}

void MarkdownEditor::moveCurrent(int direction)
{
    const auto &m = manuscript();
    const int from = m.owner.value(textCursor().blockNumber(), -1);
    if (from<0 || !direction) return;
    int to = from + direction;
    while (to >= 0 && to < m.blocks.size() && m.blocks[to].kind == Kind::Blank)
        to += direction;
    moveBlock(from,to);
}

bool MarkdownEditor::paired(const QString &text, bool backspace)
{
    if (!autoPair || (!backspace && text.size()!=1))
        return false;
    const QString starts = QStringLiteral("([{\"'\x60*_~（【“‘《");
    const QString ends = QStringLiteral(")]}\"'\x60*_~）】”’》");
    if (!backspace && text.front()!='=' && !starts.contains(text.front()) && !ends.contains(text.front()))
        return false;
    auto cursor = textCursor();
    const int pos = cursor.selectionStart();
    const auto line = cursor.block().text();
    const int local = cursor.positionInBlock();
    const auto left = local > 0 ? line.at(local - 1) : QChar(' ');
    const auto right = local < line.size() ? line.at(local) : QChar(' ');
    const auto inCode=cursor.block().userState()>0;
    const auto markup=[](QChar c) { return c=='*' || c=='_' || c=='~' || c==QChar(96); };
    if (backspace && !inCode && !cursor.hasSelection() && local>=2 && line.mid(local-2,4)=="====") {
        replaceRange(pos-2,pos+2,{});
        return true;
    }
    if (backspace && !cursor.hasSelection() && (pairedFence || !inCode || !markup(left)) && starts.contains(left)
        && ends.at(starts.indexOf(left)) == right) {
        replaceRange(pos - 1, pos + 1, {});
        return true;
    }
    if (backspace)
        return false;
    const auto key = text.front();
    // After the second keystroke the parser already sees four fence
    // characters. Only consume a suffix inserted by the editor itself.
    const bool fenceKey=key==QChar(96) || key=='~';
    if (pairedFence && fenceKey && !cursor.hasSelection() && line.size()==local+2 && left==key && right==key) {
        replaceRange(pos,pos+2,QString(key));
        return true;
    }
    if (inCode && markup(key) && !cursor.hasSelection()) return false;
    if (key=='=' && !inCode && !cursor.hasSelection()) {
        if (right=='=' && line.left(local).contains("==")) {
            cursor.movePosition(QTextCursor::NextCharacter);
            setTextCursor(cursor);
            return true;
        }
        if (left=='=' && !right.isLetterOrNumber() && (local<2 || line[local-2]!='=')
            && (local<2 || !line[local-2].isLetterOrNumber() || line[local-2].script()==QChar::Script_Han)) {
            replaceRange(pos,pos,"===",pos+1);
            return true;
        }
    }
    if (!cursor.hasSelection() && ends.contains(key) && key == right && (!markup(key) || left!=right)) {
        cursor.movePosition(QTextCursor::NextCharacter);
        setTextCursor(cursor);
        return true;
    }
    const int pair = int(starts.indexOf(key));
    if (pair < 0 || left == '\\')
        return false;
    if (!cursor.hasSelection() && (right.isLetterOrNumber() || (key == '\'' && left.isLetterOrNumber())))
        return false;
    const QString inside = cursor.selectedText();
    replaceRange(pos, cursor.selectionEnd(), QString(key) + inside + ends.at(pair), pos + 1);
    pairedFence=inside.isEmpty() && fenceKey && local>=1 && local<=4 && left==key && right==key &&
        line.size()==local+1 && line.left(local-1)==QString(local-1,' ');
    if (!inside.isEmpty()) {
        cursor = textCursor();
        cursor.setPosition(pos + 1 + int(inside.size()), QTextCursor::KeepAnchor);
        setTextCursor(cursor);
    }
    return true;
}

void MarkdownEditor::leaveBlock(int line)
{
    const auto &m=manuscript();
    if (line<0 || line>=m.lines.size()) return;
    const auto b=m.at(line);
    const auto after=m.end(b);
    if (b.last+1<m.lines.size() && m.lines[b.last+1].isEmpty()) {
        auto cursor=textCursor();
        cursor.setPosition(after+1);
        setTextCursor(cursor);
    } else replaceRange(after,after,"\n",after+1);
    setFocus();
    ensureWritingPosition();
}

bool MarkdownEditor::handleBlockKey(QKeyEvent *event)
{
    const auto &m = manuscript();
    auto cursor = textCursor();
    const int i = cursor.blockNumber();
    if (i < 0 || i >= m.lines.size())
        return false;
    const auto b = m.at(i);
    const auto &line = m.lines[i];
    const auto mods = event->modifiers() & ~Qt::KeypadModifier;
    const int key = event->key();
    const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
    if (key == Qt::Key_Escape && paper->rawBlock() >= 0) {
        paper->setRawBlock(-1);
        return true;
    }
    if (mods == Qt::AltModifier && (key == Qt::Key_Up || key == Qt::Key_Down)) {
        moveCurrent(key == Qt::Key_Up ? -1 : 1);
        return true;
    }
    if (cursor.hasSelection())
        return false;
    if (enter && mods==Qt::ControlModifier && b.closed &&
        (b.figure() || b.kind==Kind::Code || b.kind==Kind::Table || b.kind==Kind::Callout ||
         b.kind==Kind::Quote || b.kind==Kind::Metadata || b.list())) {
        leaveBlock(i);
        return true;
    }
    if (visual && enter && mods==Qt::NoModifier && paper->rawBlock()!=b.first &&
        b.kind==Kind::Heading && paper->visibleStart(i)>0 && line.size()==b.prefix) {
        replaceRange(cursor.block().position(),cursor.block().position()+b.prefix,{});
        return true;
    }
    if (enter && mods==Qt::NoModifier && visual && paper->rawBlock()!=b.first &&
        !cursor.atBlockEnd() && b.kind!=Kind::Code && !b.figure() && b.kind!=Kind::Table) {
        const int local=cursor.positionInBlock();
        for (const auto &span : inlineSpans(line)) {
            if (local==span.innerEnd && local<span.end && span.end==line.size()) {
                // Leave completed inline markup intact when continuing a list or paragraph.
                cursor.movePosition(QTextCursor::EndOfBlock);
                setTextCursor(cursor);
                break;
            }
        }
    }
    if (key == Qt::Key_Tab && b.kind == Kind::Table && visual && paper->rawBlock() < 0) {
        editTable(i);
        return true;
    }
    if (enter && mods == Qt::NoModifier) {
        const bool fenced=b.kind==Kind::Code || b.kind==Kind::Diagram || b.kind==Kind::Math;
        if (cursor.atBlockEnd() && fenced && b.first==i && !b.closed) {
            const auto fence = line.trimmed();
            int count = 0;
            while (count < fence.size() && fence[count] == fence[0]) ++count;
            const QString next="\n"+line.left(line.indexOf(fence.front()));
            replaceRange(cursor.position(),cursor.position(),next+next+fence.left(count),
                         cursor.position()+int(next.size()));
            if (b.kind != Kind::Code)
                revealSource(i);
            return true;
        }
        if (cursor.atBlockEnd() && b.kind==Kind::Text && line=="$$") {
            replaceRange(cursor.position(), cursor.position(), "\n\n$$", cursor.position() + 1);
            revealSource(i);
            return true;
        }
        if (fenced && i>b.first && !(b.last==i && b.closed)) {
            int pad=0;
            while (pad<cursor.positionInBlock() && (line[pad]==' ' || line[pad]=='\t')) ++pad;
            cursor.insertText("\n"+line.left(pad));
            setTextCursor(cursor);
            return true;
        }
    }
    if (!visual || paper->rawBlock() == b.first)
        return false;
    const int skip = paper->visibleStart(i);
    if (mods==Qt::NoModifier && key==Qt::Key_Right && cursor.atBlockEnd() && i+1<m.lines.size()) {
        const auto &next=m.at(i+1);
        const int start=paper->visibleStart(i+1);
        if (start>0 && (next.list() || next.kind==Kind::Heading || next.kind==Kind::Quote)) {
            cursor.setPosition(m.offsets[i+1]+start);
            setTextCursor(cursor);
            return true;
        }
    }
    if (mods==Qt::NoModifier && (key==Qt::Key_Left || key==Qt::Key_Right || key==Qt::Key_Space)
        && b.kind!=Kind::Code && !b.figure() && b.kind!=Kind::Table) {
        const int pos=cursor.positionInBlock();
        for (const auto &span : inlineSpans(line)) {
            int dest=-1;
            if (key==Qt::Key_Right && pos==span.innerEnd && pos<span.end) dest=span.end;
            if (key==Qt::Key_Left && pos==span.innerStart && pos>span.start) dest=span.start;
            if (key==Qt::Key_Space && span.mark==Mark::Code && pos==span.innerEnd) dest=span.end;
            if (dest>=0) {
                cursor.setPosition(cursor.block().position()+dest);
                if (key==Qt::Key_Space) cursor.insertText(" ");
                setTextCursor(cursor);
                return true;
            }
        }
        if (key==Qt::Key_Left && skip>0 && pos<=skip) {
            cursor.setPosition(cursor.block().position()+(i>0 ? -1 : skip));
            setTextCursor(cursor);
            return true;
        }
    }
    if (key == Qt::Key_Backspace && mods == Qt::NoModifier && skip > 0 &&
        cursor.positionInBlock() <= skip && (b.list() || b.kind == Kind::Heading || b.kind == Kind::Quote)) {
        const int start=cursor.block().position();
        if (b.list() && (line.startsWith(' ') || line.startsWith('\t'))) {
            int count=0;
            while (count<4 && count<line.size() && line[count]==' ') ++count;
            if (!count) count=1;
            replaceRange(start,start+count,{},start+skip-count);
        } else replaceRange(start,start+skip,{});
        return true;
    }
    if (key==Qt::Key_Delete && mods==Qt::NoModifier && skip>0 && cursor.positionInBlock()<skip &&
        (b.list() || b.kind==Kind::Heading || b.kind==Kind::Quote)) {
        cursor.setPosition(cursor.block().position()+skip);
        cursor.deleteChar();
        setTextCursor(cursor);
        return true;
    }
    if (key == Qt::Key_Home && mods == Qt::NoModifier && skip &&
        cursor.block().layout()->lineForTextPosition(cursor.positionInBlock()).lineNumber()<=0) {
        cursor.setPosition(cursor.block().position() + skip);
        setTextCursor(cursor);
        return true;
    }
    if (hidesSource(b,cursor)) {
        const bool edits = !event->text().isEmpty() || key == Qt::Key_Delete || key == Qt::Key_Backspace;
        if (edits && !mods.testAnyFlags(Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
            paper->setRawBlock(b.first);
    }
    return false;
}

bool MarkdownEditor::event(QEvent *event)
{
    // The area outside the centered viewport is part of the page too.
    if (event->type()==QEvent::Wheel) {
        wheelEvent(static_cast<QWheelEvent *>(event));
        return event->isAccepted();
    }
    if (event->type()==QEvent::ShortcutOverride && static_cast<QKeyEvent *>(event)->key()==Qt::Key_Escape
        && (dragFrom>=0 || gridSelected || (paper && paper->rawBlock()>=0))) {
        event->accept();
        return true;
    }
    // Ask for suggestions only after real typing has finished moving the
    // cursor. Tab changes, undo and unfinished IME composition stay quiet.
    if (event->type()==QEvent::KeyPress || event->type()==QEvent::InputMethod) {
        const auto *key=event->type()==QEvent::KeyPress ? static_cast<QKeyEvent *>(event) : nullptr;
        const bool input=key ? !key->modifiers().testAnyFlags(Qt::ControlModifier|Qt::AltModifier|Qt::MetaModifier)
            && (!key->text().isEmpty() || key->key()==Qt::Key_Delete || key->key()==Qt::Key_Backspace)
            : static_cast<QInputMethodEvent *>(event)->preeditString().isEmpty();
        auto *doc=document();
        const int revision=doc->revision();
        const bool handled=QTextEdit::event(event);
        if (input && doc==document() && doc->revision()!=revision && !isReadOnly() && language.isEmpty())
            emit inputEdited();
        return handled;
    }
    return QTextEdit::event(event);
}

void MarkdownEditor::avoidHiddenPrefix()
{
    auto c=textCursor();
    if (!visual || c.hasSelection() || c.blockNumber()>=manuscript().lines.size()) return;
    const auto &b=manuscript().at(c.blockNumber());
    const int start=paper->visibleStart(c.blockNumber());
    if (c.positionInBlock()<start && (b.list() || b.kind==Kind::Heading ||
        b.kind==Kind::Quote || (b.kind==Kind::Callout && b.first!=c.blockNumber()))) {
        c.setPosition(c.block().position()+start);
        setTextCursor(c);
    }
}

void MarkdownEditor::inputMethodEvent(QInputMethodEvent *event)
{
    const auto commit=event->commitString();
    if (!isReadOnly() && language.isEmpty() && (!event->preeditString().isEmpty() || !commit.isEmpty())) {
        avoidHiddenPrefix();
        const auto cursor=textCursor();
        const int i=cursor.blockNumber();
        if (visual && !cursor.hasSelection() && i>=0 && i<manuscript().lines.size()) {
            const auto &block=manuscript().at(i);
            // Render preedit text on the same editable line as keyboard input.
            if (hidesSource(block,cursor)) paper->setRawBlock(block.first);
        }
        // Some IMEs deliver punctuation as a direct commit instead of a key.
        // Qt owns ongoing compositions, replacements and multi-character commits.
        if (commit.size()==1 && QStringLiteral("（【“‘《）】”’》").contains(commit.front()) &&
            event->preeditString().isEmpty() && event->attributes().isEmpty() &&
            !event->replacementStart() && !event->replacementLength() &&
            cursor.block().layout()->preeditAreaText().isEmpty() && paired(commit)) {
            event->accept();
            return;
        }
    }
    QTextEdit::inputMethodEvent(event);
}

void MarkdownEditor::keyPressEvent(QKeyEvent *event)
{
    if (!typewriter && (event->matches(QKeySequence::MoveToStartOfDocument) ||
                        event->matches(QKeySequence::SelectStartOfDocument))) {
        QTextEdit::keyPressEvent(event);
        if (textCursor().atStart()) verticalScrollBar()->setValue(0);
        return;
    }
    if (!language.isEmpty()) {
        // Reuse selection indentation without enabling Markdown list or
        // quote continuation for plain text and programming languages.
        if (!isReadOnly() && (event->key()==Qt::Key_Tab || event->key()==Qt::Key_Backtab)
            && (textCursor().hasSelection() || event->key()==Qt::Key_Backtab ||
                event->modifiers().testFlag(Qt::ShiftModifier))
            && handleMarkdownKey(this,event))
            return;
        if (!isReadOnly() && (event->key()==Qt::Key_Return || event->key()==Qt::Key_Enter) &&
            (event->modifiers() & ~Qt::KeypadModifier)==Qt::ShiftModifier)
            insertPlainText("\n");
        else
            QTextEdit::keyPressEvent(event);
        return;
    }
    if (dragFrom>=0 && event->key()==Qt::Key_Escape) {
        hovered=dragFrom=dragTo=-1;
        gripPointer={-1,-1};
        viewport()->setCursor(Qt::IBeamCursor);
        viewport()->update();
        return;
    }
    if (gripPointer.x()>=0) {
        gripPointer={-1,-1};
        viewport()->update(0,0,page::gutter,viewport()->height());
    }
    if (!isReadOnly() && gridKey(event)) return;
    if (isReadOnly()) {
        QTextEdit::keyPressEvent(event);
        return;
    }
    if (visual && paper->rawBlock()<0 && event->text() == "/" && !textCursor().hasSelection() &&
        textCursor().block().text().trimmed().isEmpty() && textCursor().block().userState() <= 0) {
        emit slashRequested();
        return;
    }
    // The closing bracket of a freshly typed task can already be hidden
    // by the live renderer before auto-pair has a chance to consume it.
    const bool plain=!event->modifiers().testAnyFlags(Qt::ControlModifier|Qt::MetaModifier|Qt::AltModifier);
    if (plain && event->text()=="]" && !textCursor().hasSelection() &&
        document()->characterAt(textCursor().position())==']' && paired(event->text())) return;
    if (plain && !event->text().isEmpty() && event->text()[0].isPrint())
        avoidHiddenPrefix();
    if (handleBlockKey(event) || handleMarkdownKey(this,event) ||
        (plain && paired(event->text(),event->key()==Qt::Key_Backspace)))
        return;
    if (event->key() == Qt::Key_Space && textCursor().block().text() == "**" &&
        textCursor().positionInBlock() == 1) {
        const auto pos = textCursor().position();
        replaceRange(pos, pos + 1, " ");
        return;
    }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
        (event->modifiers() & ~Qt::KeypadModifier)==Qt::ShiftModifier) {
        insertPlainText(textCursor().block().userState()>0 ? "\n" : "  \n");
        return;
    }
    QTextEdit::keyPressEvent(event);
}

void MarkdownEditor::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        if (event->angleDelta().y())
            emit zoomRequested(event->angleDelta().y() > 0 ? 1 : -1);
        event->accept();
        return;
    }
    QTextEdit::wheelEvent(event);
}

QPointF MarkdownEditor::toDocument(const QPointF &point) const
{
    return point + QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value());
}

QString MarkdownEditor::linkAtPosition(QPointF viewportPoint) const
{
    return linkAt(toDocument(viewportPoint));
}

QString MarkdownEditor::linkAt(QPointF pos) const
{
    if (!language.isEmpty()) return {};
    const int at = paper->hitTest(pos, Qt::ExactHit);
    if (at < 0) return {};
    const auto block = document()->findBlock(at);
    if (!block.isValid() || block.blockNumber()>=manuscript().lines.size()) return {};
    const auto &section=manuscript().at(block.blockNumber());
    if (section.kind==Kind::Code || section.kind==Kind::Metadata ||
        section.kind==Kind::Diagram || section.kind==Kind::Math) return {};
    for (const auto &span : inlineSpans(block.text()))
        if (at >= block.position() + span.start && at < block.position() + span.end) {
            if (span.mark == Mark::Wiki)
                return span.target;
            if (span.mark == Mark::Link)
                return span.target;
            if (span.mark == Mark::Footnote)
                return "#^" + span.target;
        }
    return {};
}

QRect MarkdownEditor::handleRect(int line) const
{
    if (!visual || typewriter || focusParagraph || isReadOnly() || textCursor().hasSelection()
        || line < 0 || line >= manuscript().lines.size())
        return {};
    const auto &b = manuscript().at(line);
    if (b.kind==Kind::Blank) return {};
    const auto row = paper->rectFor(b.first);
    const auto *layout = document()->findBlockByNumber(b.first).layout();
    if (!layout || !layout->lineCount() || row.isEmpty()) return {};
    // The first line includes any space above the text. A block can wrap
    // or contain a tall heading, so centering on the block is misleading.
    const auto first = layout->lineAt(0);
    qreal center = first.y()+first.height()/2;
    int width=22;
    if (paper->rawBlock()!=b.first) {
        if (b.kind==Kind::Table || (b.figure() && b.closed)) {
            center=qMin(24.,row.height()/2);
            if (b.kind==Kind::Table) width=14; // leave room for the table row handle
        } else if (b.kind==Kind::Code || b.kind==Kind::Metadata || b.kind==Kind::Callout) {
            center=row.height()/2;
        }
    }
    const int y=qRound(row.top()+center)-verticalScrollBar()->value();
    const int height=qMin(24,qRound(row.height()));
    return {0,y-height/2,width,height};
}

void MarkdownEditor::paintEvent(QPaintEvent *event)
{
    QTextEdit::paintEvent(event);
    QPainter p(viewport());
    const auto &t = style.colors;
    if (visual && document()->isEmpty() && textCursor().block().layout()->preeditAreaText().isEmpty()) {
        p.setPen(t.muted);
        p.setFont(style.body());
        auto rect = cursorRect();
        rect.setLeft(rect.left() + 4);
        rect.setWidth(viewport()->width() - rect.left() - 5);
        p.drawText(rect, Qt::AlignLeft | Qt::AlignVCenter, tr("开始写作，或输入 / 插入内容…"));
    }
    if (visual) paintTableTools(p);
    const auto grip = gripPointer.x()>=0 ? handleRect(hovered) : QRect();
    if (!grip.isEmpty() && dragTo<0) {
        p.setRenderHint(QPainter::Antialiasing);
        const auto over = grip.contains(gripPointer);
        p.setPen(Qt::NoPen);
        if (over) {
            p.setBrush(t.mix(t.paper,t.ink,t.dark ? .095 : .055));
            p.drawRoundedRect(grip.adjusted(1,1,-1,-1), 4, 4);
        }
        p.setBrush(over ? t.subtle : t.muted);
        for (int x : {-2, 2})
            for (int y : {-4, 0, 4})
                p.drawEllipse(QRectF(grip).center() + QPointF(x, y), .95, .95);
    }
    if (dragFrom >= 0 && dragTo >= 0 && dragFrom != dragTo && dragTo < manuscript().blocks.size()) {
        const auto &b = manuscript().blocks[dragTo];
        const auto marker = paper->rectFor(dragFrom < dragTo ? b.last : b.first);
        const auto y = (dragFrom < dragTo ? marker.bottom() : marker.top()) - verticalScrollBar()->value();
        p.fillRect(QRectF(24, y, viewport()->width() - 36, 2), t.accent);
    }
}

void MarkdownEditor::mousePressEvent(QMouseEvent *event)
{
    if (startTableDrag(event)) return;
    const auto pos = toDocument(event->position());
    if (event->button() == Qt::LeftButton && !manuscript().lines.isEmpty()) {
        const int i = paper->lineAt(pos.y());
        const auto &m = manuscript();
        const auto b = m.at(i);
        if (handleRect(i).contains(event->pos())) {
            dragFrom = m.owner[i];
            dragTo = -1;
            hovered = i;
            pressed = gripPointer = event->pos();
            viewport()->setCursor(Qt::ClosedHandCursor);
            viewport()->update();
            return;
        }
        if (visual && paper->rawBlock() != b.first) {
            if (b.kind == Kind::Task && paper->checkRect(i).adjusted(-3, -4, 3, 4).contains(pos)) {
                const int box = m.offsets[i] + m.lines[i].indexOf('[') + 1;
                replaceRange(box, box + 1, b.info == "[ ]" ? "x" : " ", m.offsets[i] + b.prefix);
                return;
            }
            if (b.kind == Kind::Code && paper->copyRect(b).contains(pos)) {
                QApplication::clipboard()->setText(m.content(b));
                QToolTip::showText(event->globalPosition().toPoint(), tr("代码已复制"), this);
                return;
            }
            if (b.kind == Kind::Table && paper->cardRect(b).contains(pos)) {
                editTable(i, paper->cellAt(b, pos));
                return;
            }
            if (b.figure() && b.closed && paper->cardRect(b).contains(pos)) {
                const auto fig = paper->figure(i);
                if (b.kind==Kind::Diagram && paper->repairRect(b).contains(pos) && b.count()>2) {
                    auto c=textCursor();
                    c.setPosition(m.offsets[b.first+1]);
                    c.setPosition(m.offsets[b.last]-1,QTextCursor::KeepAnchor);
                    revealSource(i);
                    setTextCursor(c);
                    if (c.hasSelection()) emit diagramRepairRequested();
                    return;
                }
                if (fig.valid())
                    emit figureRequested(fig, b.kind == Kind::Image ? b.info : m.content(b), b.first);
                else if (!fig.pending)
                    revealSource(i);
                return;
            }
        }
        if (event->modifiers().testFlag(Qt::ControlModifier)) {
            const auto url = linkAt(pos);
            if (!url.isEmpty()) {
                emit localLinkRequested(url);
                return;
            }
        }
    }
    QTextEdit::mousePressEvent(event);
}

void MarkdownEditor::mouseMoveEvent(QMouseEvent *event)
{
    if (moveTableDrag(event)) {
        gripPointer={-1,-1};
        return;
    }
    const auto pos = toDocument(event->position());
    const int i = paper->lineAt(pos.y());
    const auto &m = manuscript();
    if (i < m.lines.size()) {
        if (dragFrom >= 0) {
            if (dragTo<0 && (pressed-event->pos()).manhattanLength()<QApplication::startDragDistance())
                return;
            dragTo = m.owner[i];
            while (dragFrom!=dragTo && m.blocks[dragTo].kind==Kind::Blank)
                dragTo+=dragFrom<dragTo ? -1 : 1;
            if (event->pos().y() < 16) verticalScrollBar()->setValue(verticalScrollBar()->value() - 12);
            if (event->pos().y() > viewport()->height() - 16) verticalScrollBar()->setValue(verticalScrollBar()->value() + 12);
            viewport()->update();
            return;
        }
        const auto &b = m.at(i);
        const auto handle = visual && !event->buttons() && event->pos().x()<page::gutter ? handleRect(i) : QRect();
        const bool grip = handle.contains(event->pos());
        const bool nearGrip = !handle.isEmpty() && handle.adjusted(-2,-2,4,2).contains(event->pos());
        const int next = nearGrip ? i : -1;
        if (hovered!=next || (nearGrip && (gripPointer.x()<0 || grip!=handle.contains(gripPointer)))) {
            hovered=next;
            gripPointer=nearGrip ? event->pos() : QPoint(-1,-1);
            viewport()->update();
        }
        const bool clickable = (visual && ((b.kind == Kind::Task && paper->checkRect(i).contains(pos))
            || (b.kind == Kind::Code && paper->copyRect(b).contains(pos))
            || ((b.kind == Kind::Table || b.figure()) && paper->cardRect(b).contains(pos))))
            || (event->modifiers().testFlag(Qt::ControlModifier) && !linkAt(pos).isEmpty());
        if (!event->buttons()) {
            viewport()->setCursor(grip ? Qt::OpenHandCursor : clickable ? Qt::PointingHandCursor : Qt::IBeamCursor);
            if (grip || clickable)
                return;
        }
    }
    QTextEdit::mouseMoveEvent(event);
}

void MarkdownEditor::mouseReleaseEvent(QMouseEvent *event)
{
    if (finishTableDrag(event)) return;
    if (dragFrom >= 0 && event->button() == Qt::LeftButton) {
        const int from = dragFrom, to = dragTo;
        hovered = dragFrom = dragTo = -1;
        gripPointer={-1,-1};
        viewport()->setCursor(Qt::IBeamCursor);
        if (to>=0 && from != to)
            moveBlock(from, to);
        else if (to<0 && (pressed - event->pos()).manhattanLength() < QApplication::startDragDistance()
                 && from < manuscript().blocks.size())
            showBlockTools(event->globalPosition().toPoint(), manuscript().blocks[from].first);
        viewport()->update();
        return;
    }
    QTextEdit::mouseReleaseEvent(event);
}

void MarkdownEditor::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (visual) {
        const auto pos = toDocument(event->position());
        const auto &b = manuscript().at(paper->lineAt(pos.y()));
        if ((b.kind == Kind::Code || b.kind == Kind::Callout) && b.first == paper->lineAt(pos.y())) {
            revealSource(b.first);
            return;
        }
    }
    QTextEdit::mouseDoubleClickEvent(event);
}

bool MarkdownEditor::viewportEvent(QEvent *event)
{
    if (event->type()==QEvent::Leave && hovered>=0) {
        hovered=-1;
        gripPointer={-1,-1};
        viewport()->update();
    }
    return QTextEdit::viewportEvent(event);
}

void MarkdownEditor::showBlockTools(const QPoint &point, int line)
{
    if (line < 0 || line >= manuscript().lines.size()) return;
    const auto block = manuscript().at(line);
    const int start = manuscript().start(block), end = manuscript().end(block);
    const auto source = manuscript().raw(block);
    QMenu menu(this);
    if (block.kind == Kind::Table)
        menu.addAction(tr("调整表格行列…"), this, [this, line] { showTableEditor(line, {}); });
    auto *insert = menu.addAction(tr("在下方插入…"));
    auto *raw = menu.addAction(tr("编辑 Markdown 标记"));
    auto *copy = menu.addAction(tr("复制块"));
    auto *duplicate = menu.addAction(tr("创建副本"));
    menu.addSeparator();
    auto *up = menu.addAction(tr("向上移动\t%1").arg(shortcuts::native(Qt::ALT | Qt::Key_Up)));
    auto *down = menu.addAction(tr("向下移动\t%1").arg(shortcuts::native(Qt::ALT | Qt::Key_Down)));
    menu.addSeparator();
    auto *remove = menu.addAction(tr("删除块"));
    auto *choice = menu.exec(point);
    if (!choice) return;
    if (choice == insert) {
        replaceRange(end, end, "\n");
        emit slashRequested();
    } else if (choice == raw) {
        revealSource(line);
    } else if (choice == copy) {
        QApplication::clipboard()->setText(source);
    } else if (choice == duplicate) {
        replaceRange(end, end, "\n" + source);
    } else if (choice == remove) {
        replaceRange(start, qMin(document()->characterCount() - 1, end + 1), {});
    } else if (choice == up || choice == down) {
        auto c = textCursor();
        c.setPosition(start);
        setTextCursor(c);
        moveCurrent(choice == up ? -1 : 1);
    }
}

void MarkdownEditor::contextMenuEvent(QContextMenuEvent *event)
{
    auto *menu = createStandardContextMenu();
    const int line = paper->lineAt(toDocument(event->pos()).y());
    const QString target = linkAt(toDocument(event->pos()));
    menu->addSeparator();
    for (auto *a : actions())
        if (a->objectName()=="action.pastePlain") menu->addAction(a);
    if (!target.isEmpty()) {
        menu->addAction(tr("打开链接"), this, [this, target] { emit localLinkRequested(target); });
        menu->addAction(tr("复制链接地址"), this, [target] { QApplication::clipboard()->setText(target); });
    }
    if (manuscript().at(line).kind == Kind::Table) {
        if (gridSelected && gridLine==manuscript().at(line).first) {
            menu->addAction(tr("复制选中单元格"),this,[this]{copyGrid();});
            menu->addAction(tr("复制为 Markdown"),this,[this]{copyGrid(true);});
        }
        menu->addAction(tr("重置行高与列宽"),this,[this,line]{paper->resetTableSize(manuscript().at(line));});
        menu->addAction(tr("编辑表格布局…"), this, [this, line] { showTableEditor(line, {}); });
    }
    if (language.isEmpty()) {
        menu->addAction(tr("编辑此块的源码"), this, [this, line] { revealSource(line); });
        menu->addAction(tr("块操作…"), this, [this, line, at = event->globalPos()] { showBlockTools(at, line); });
    }
    menu->exec(event->globalPos());
    delete menu;
}

bool MarkdownEditor::canInsertFromMimeData(const QMimeData *data) const
{
    return data->hasText() || (data->hasImage() && language.isEmpty()) || data->hasUrls();
}

void MarkdownEditor::pastePlainText()
{
    const auto text=QApplication::clipboard()->text();
    if (isReadOnly() || text.isEmpty()) return;
    if (gridSelected) {
        pasteGrid(text);
        return;
    }
    avoidHiddenPrefix();
    insertPlainText(text);
}

void MarkdownEditor::insertFromMimeData(const QMimeData *data)
{
    avoidHiddenPrefix();
    if (data->hasImage() && language.isEmpty()) {
        const auto image = qvariant_cast<QImage>(data->imageData());
        if (!image.isNull()) {
            emit assetPasted(image);
            return;
        }
    }
    if (data->hasUrls() && !data->urls().isEmpty() && data->urls().first().isLocalFile()) {
        for (const auto &url : data->urls())
            if (url.isLocalFile())
                emit openDocumentRequested(url.toLocalFile());
        return;
    }
    if (!data->hasText())
        return;
    const auto text = data->text();
    auto cursor = textCursor();
    // Don't parse an entire pasted document as a URL or allocate a second
    // copy of a multi-line selection just to check whether it spans blocks.
    const auto block=cursor.block();
    const bool canLink=visual && paper->rawBlock()<0 && block.userState()<=0 &&
        cursor.selectionStart()>=block.position() && cursor.selectionEnd()<block.position()+block.length() &&
        (text.startsWith("https://",Qt::CaseInsensitive) || text.startsWith("http://",Qt::CaseInsensitive)) &&
        !text.contains('\n') && !text.contains('\r');
    const auto url=canLink ? QUrl(text,QUrl::StrictMode) : QUrl();
    if (url.isValid() && !url.host().isEmpty()) {
        const int pos=cursor.positionInBlock();
        const auto line=block.text();
        for (const auto &span : inlineSpans(line)) {
            if (pos>span.start && pos<span.end && (span.mark==Mark::Code || span.mark==Mark::Math ||
                span.mark==Mark::Link || span.mark==Mark::Image)) {
                insertPlainText(text);
                return;
            }
        }
        if (cursor.hasSelection()) {
            const auto title=escapeLinkLabel(cursor.selectedText());
            auto destination=url.toString(QUrl::FullyEncoded);
            destination.replace("(","%28").replace(")","%29");
            cursor.insertText("[" + title + "](" + destination + ")");
        } else if (!QStringView(line).left(pos).endsWith(u"](")) {
            cursor.insertText("<" + url.toString(QUrl::FullyEncoded) + ">");
        } else {
            cursor.insertText(text);
        }
        setTextCursor(cursor);
        return;
    }
    insertPlainText(text);
}

void MarkdownEditor::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls() || event->mimeData()->hasImage()) {
        if (!event->possibleActions().testFlag(Qt::CopyAction)) {event->ignore();return;}
        event->setDropAction(Qt::CopyAction);
        event->accept();
    } else
        QTextEdit::dragEnterEvent(event);
}

void MarkdownEditor::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData()->hasUrls() || event->mimeData()->hasImage()) {
        if (!event->possibleActions().testFlag(Qt::CopyAction)) {event->ignore();return;}
        event->setDropAction(Qt::CopyAction);
        event->accept();
    } else
        QTextEdit::dragMoveEvent(event);
}

void MarkdownEditor::dropEvent(QDropEvent *event)
{
    if (event->mimeData()->hasUrls() || event->mimeData()->hasImage()) {
        if (!event->possibleActions().testFlag(Qt::CopyAction)) {event->ignore();return;}
        const auto urls=event->mimeData()->urls();
        if (!urls.isEmpty() && std::all_of(urls.cbegin(),urls.cend(),[](const QUrl &url) {
                const auto path=url.toLocalFile();
                const QFileInfo info(path);
                return !path.isEmpty() && (info.isDir() || (info.isFile() && QImageReader::imageFormat(path).isEmpty()));
            })) {
            for (const auto &url : urls) emit openDocumentRequested(url.toLocalFile());
        } else {
            setTextCursor(cursorForPosition(event->position().toPoint()));
            insertFromMimeData(event->mimeData());
        }
        event->setDropAction(Qt::CopyAction);
        event->accept();
    } else {
        QTextEdit::dropEvent(event);
    }
}

} // namespace inkk
