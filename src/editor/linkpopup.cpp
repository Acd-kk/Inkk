#include "linkpopup.h"
#include "markdowneditor.h"
#include "documents/session.h"
#include "ui/appearance.h"
#include "ui/resultdelegate.h"

#include <QFileInfo>
#include <QGraphicsDropShadowEffect>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace inkk {
namespace {
bool linkable(const Block &block)
{
    return block.kind!=Kind::Metadata && block.kind!=Kind::Code &&
           block.kind!=Kind::Diagram && block.kind!=Kind::Math && block.kind!=Kind::Image;
}

QString headingTarget(QString heading)
{
    return heading.replace('%',"%25").replace(']',"%5D").replace('[',"%5B").replace('|',"%7C");
}
} // namespace

LinkPopup::LinkPopup(MarkdownEditor *edit,QTextBrowser *reader,QWidget *parent,Snapshot data)
    : QFrame(parent),editor(edit),preview(reader),snapshot(std::move(data))
{
    setObjectName("notePopup");
    hide();
    setFocusPolicy(Qt::NoFocus);
    auto *shadow=new QGraphicsDropShadowEffect(this);
    shadow->setBlurRadius(17);
    shadow->setOffset(0,3);
    shadow->setColor(QColor(0,0,0,34));
    setGraphicsEffect(shadow);
    auto *stack=new QVBoxLayout(this);
    stack->setSizeConstraint(QLayout::SetNoConstraint);
    auto label=[&](const char *name) {
        auto *field=new QLabel;
        field->setObjectName(name);
        field->setTextFormat(Qt::PlainText);
        field->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        stack->addWidget(field);
        return field;
    };
    title=label("peekTitle");
    body=label("peekText");
    body->setWordWrap(true);
    list=new QListWidget;
    list->setObjectName("noteSuggestions");
    list->setAccessibleName(tr("链接建议"));
    list->setItemDelegate(new ResultDelegate(edit->writingStyle().colors,list));
    list->setFocusPolicy(Qt::NoFocus);
    list->setFrameShape(QFrame::NoFrame);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
    list->setMouseTracking(true);
    list->viewport()->setCursor(Qt::PointingHandCursor);
    stack->addWidget(list,1);
    hint=label("status");
    connect(list,&QListWidget::itemClicked,this,[this]{choose();});
    connect(editor,&MarkdownEditor::inputEdited,this,&LinkPopup::complete);
    delay.setSingleShot(true);
    delay.setInterval(300);
    connect(&delay,&QTimer::timeout,this,&LinkPopup::showExcerpt);
    for (auto *view : QList<QTextEdit *>{editor,preview}) {
        view->installEventFilter(this);
        view->viewport()->installEventFilter(this);
        connect(view->verticalScrollBar(),&QScrollBar::valueChanged,this,[this,view] {
            if ((suggesting && view==editor) || view->viewport()==hoverView) reset();
        });
    }
    parent->installEventFilter(this);
}

void LinkPopup::reset()
{
    hide();
    delay.stop();
    hovered.clear();
    hoverView=nullptr;
    suggesting=false;
    movedInList=false;
    start=savedPosition=-1;
    links=NoteLinks();
}

QRect LinkPopup::caret() const
{
    auto position=editor->cursorRect();
    position.moveTopLeft(editor->viewport()->mapTo(parentWidget(),position.topLeft()));
    return position;
}

void LinkPopup::place(const QRect &anchor,QSize extent)
{
    const auto bounds=parentWidget()->rect().adjusted(8,8,-8,-8);
    extent=extent.boundedTo(bounds.size());
    const int top=anchor.top()-bounds.top()-6;
    const int below=bounds.bottom()-anchor.bottom()-6;
    const int y=below>=extent.height() || below>=top ? anchor.bottom()+7 : anchor.top()-extent.height()-6;
    const int x=qBound(bounds.left(),anchor.left()-14,bounds.right()+1-extent.width());
    setGeometry(QRect(QPoint(x,qBound(bounds.top(),y,bounds.bottom()+1-extent.height())),extent));
    show();
    raise();
}

void LinkPopup::complete()
{
    const auto cursor=editor->textCursor();
    const auto &model=editor->manuscript();
    const int row=cursor.blockNumber();
    if (!editor->hasFocus() || cursor.hasSelection() || !editor->fileLanguage().isEmpty() ||
        editor->isReadOnly() || row<0 || row>=model.lines.size() || !linkable(model.at(row)) ||
        !cursor.block().layout()->preeditAreaText().isEmpty()) {
        reset();
        return;
    }
    const auto query=wikiQuery(model.lines.at(row),cursor.positionInBlock());
    if (!query.valid()) {
        reset();
        return;
    }
    const int first=cursor.block().position()+query.first;
    if (first!=start) {
        reset();
        auto [path,library]=snapshot();
        source=path;
        links=NoteLinks(library.files);
        start=first;
    }
    const int hash=query.typed.indexOf('#');
    const auto filter=query.typed.mid(hash+1).trimmed();
    struct Match { int score; QString heading,detail; int file; QString fragment; };
    QList<Match> matches;
    const auto &files=links.entries();
    if (hash>=0) {
        const auto name=query.typed.left(hash);
        const int file=links.resolve(source,name);
        if (!name.isEmpty() && file<0) { reset(); return; }
        const auto sections=file<0 || !files[file].path.compare(source,pathCase) ? editor->headings() : files[file].headings;
        QSet<QString> seen;
        for (const auto &section : sections) {
            const int score=fuzzyMatch(section.text,filter);
            const auto name=section.text.toCaseFolded();
            const bool repeated=seen.contains(name);
            seen.insert(name);
            if (score<0) continue;
            auto detail=QString("H%1").arg(section.level);
            if (repeated) detail+="  ·  "+section.id;
            const bool exact=section.text.compare(filter,Qt::CaseInsensitive)==0;
            matches.append({exact ? -1 : score,section.text,detail,file,repeated ? section.id : section.text});
        }
    } else {
        for (int i=0;i<files.size();++i) {
            const auto &entry=files.at(i);
            if (!entry.path.compare(source,pathCase) || !isMarkdown(entry.path)) continue;
            const int titleScore=fuzzyMatch(entry.title,filter);
            const int pathScore=fuzzyMatch(entry.relative,filter);
            int score=titleScore<0 ? pathScore : pathScore<0 ? titleScore : qMin(titleScore,pathScore);
            if (score>=0) {
                const auto info=QFileInfo(entry.relative);
                if (!filter.isEmpty()) {
                    if (!entry.relative.compare(filter,pathCase) || !info.fileName().compare(filter,pathCase) ||
                        !info.completeBaseName().compare(filter,pathCase)) score=-2;
                    else if (!entry.title.compare(filter,Qt::CaseInsensitive)) score=-1;
                }
                const bool same=info.completeBaseName()==entry.title;
                const auto detail=same ? (info.path()=="." ? QString() : info.path()) : entry.relative;
                matches.append({score,entry.title,detail,i});
            }
        }
    }
    if (matches.isEmpty()) { reset(); return; }
    if (!filter.isEmpty())
        std::stable_sort(matches.begin(),matches.end(),[](const Match &a,const Match &b){return a.score<b.score;});
    suggesting=true;
    savedPosition=cursor.position();
    setAttribute(Qt::WA_TransparentForMouseEvents,false);
    title->hide();
    body->hide();
    list->show();
    layout()->setContentsMargins(6,6,6,6);
    layout()->setSpacing(3);
    const int rowHeight=qMax(34,list->fontMetrics().height()+13);
    const auto anchor=caret();
    const int room=qMax(anchor.top(),parentWidget()->height()-anchor.bottom())-27;
    if (room<rowHeight) { reset(); return; }
    const int footer=hint->fontMetrics().height()+7;
    const bool tips=room>=2*rowHeight+footer;
    hint->setVisible(tips);
    hint->setFixedHeight(footer-3);
    hint->setIndent(9);
    hint->setText(hash<0 ? tr("Enter 插入    # 选择章节") : tr("Enter 插入    Esc 取消"));
    list->clear();
    const auto symbol=icon(hash<0 ? Glyph::Document : Glyph::Heading,editor->writingStyle().colors.subtle,16);
    for (const auto &match : matches.mid(0,100)) {
        const auto target=hash<0 ? links.reference(source,match.file) :
                          query.typed.left(hash+1)+headingTarget(match.fragment);
        auto *item=new QListWidgetItem(symbol,match.heading,list);
        item->setData(Qt::UserRole,target);
        item->setData(ResultDelegate::Compact,true);
        item->setData(ResultDelegate::Detail,match.detail);
        item->setData(ResultDelegate::Pattern,filter);
        item->setData(ResultDelegate::Highlight,-1);
        item->setToolTip(match.heading+"  "+match.detail);
        item->setData(Qt::AccessibleTextRole,match.heading+"  "+match.detail);
        item->setSizeHint({0,rowHeight});
    }
    list->setCurrentRow(0);
    list->scrollToTop();
    const int rows=qMin(qMin(6,list->count()),(room-(tips ? footer : 0))/rowHeight);
    place(anchor,{344,14+rows*rowHeight+(tips ? footer : 0)});
}

void LinkPopup::choose(bool section)
{
    const auto cursor=editor->textCursor();
    const auto query=wikiQuery(cursor.block().text(),cursor.positionInBlock());
    if (!list->currentItem() || editor->isReadOnly() || cursor.hasSelection() || !query.valid()
        || cursor.position()!=savedPosition || cursor.block().position()+query.first!=start) {
        reset();
        return;
    }
    const auto target=list->currentItem()->data(Qt::UserRole).toString();
    const int begin=start, end=cursor.block().position()+query.last;
    reset();
    const auto replacement="[["+target+(section ? "#" : "")+query.alias+"]]";
    editor->replaceRange(begin,end,replacement,begin+(section ? 3+int(target.size()) : int(replacement.size())));
    editor->setFocus();
    if (section) complete();
}

void LinkPopup::hover(QWidget *viewport,QPoint pos)
{
    const auto target=viewport==editor->viewport() ? editor->linkAtPosition(pos) : preview->anchorAt(pos);
    if (target==hovered && viewport==hoverView) return;
    reset();
    if (!isNoteTarget(target) && !target.startsWith('#')) return;
    hovered=target;
    hoverView=viewport;
    pointer=viewport->mapTo(parentWidget(),pos);
    delay.start();
}

void LinkPopup::showExcerpt()
{
    if (hovered.isEmpty() || !hoverView || !hoverView->isVisible()) return;
    auto [from,library]=snapshot();
    const auto fragment=QUrl(hovered).fragment(QUrl::FullyDecoded);
    if (hovered.startsWith('#') && from.isEmpty()) {
        auto entry=indexText("draft.md",{},editor->source());
        entry.path.clear();
        library.files.append(entry);
    }
    const NoteLinks notes(library.files);
    int file=notes.resolve(from,hovered);
    if (hovered.startsWith('#')) {
        for (int i=0;i<library.files.size();++i)
            if (!library.files.at(i).path.compare(from,pathCase)) { file=i; break; }
    }
    if (file<0) return;
    const auto &entry=library.files.at(file);
    if (!entry.path.isEmpty() && !isMarkdown(entry.path)) return;
    const int section=headingIndex(entry.headings,fragment);
    if (!fragment.isEmpty() && section<0) return;
    const auto heading=section<0 ? notes.displayName(file) : entry.headings.at(section).text;
    const auto text=notes.excerpt(file,fragment);
    if (text.isEmpty() && entry.nameOnly) return;
    suggesting=false;
    setAttribute(Qt::WA_TransparentForMouseEvents);
    list->hide();
    title->show();
    body->setVisible(!text.isEmpty());
    hint->setVisible(!entry.relative.isEmpty());
    hint->setIndent(0);
    hint->setFixedHeight(hint->fontMetrics().height()+3);
    layout()->setContentsMargins(14,12,14,12);
    layout()->setSpacing(5);
    const int width=qMin(350,parentWidget()->width()-16);
    title->setText(title->fontMetrics().elidedText(heading,Qt::ElideRight,width-32));
    hint->setText(hint->fontMetrics().elidedText(entry.relative,Qt::ElideMiddle,width-32));
    const int available=qMax(1,width-32);
    auto font=body->fontMetrics();
    QTextLayout lines(text,body->font());
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    lines.setTextOption(option);
    lines.beginLayout();
    QStringList summary;
    for (int i=0;i<3;++i) {
        auto line=lines.createLine();
        if (!line.isValid()) break;
        line.setLineWidth(available);
        summary.append(i<2 ? text.mid(line.textStart(),line.textLength()).trimmed()
                           : font.elidedText(text.mid(line.textStart()),Qt::ElideRight,available));
    }
    lines.endLayout();
    body->setText(summary.join('\n'));
    const int h=layout()->totalHeightForWidth(width);
    place(QRect(pointer-QPoint(0,11),QSize(1,24)),{width,qMax(65,h)});
}

bool LinkPopup::eventFilter(QObject *obj,QEvent *event)
{
    const auto type=event->type();
    if (type==QEvent::KeyRelease && static_cast<QKeyEvent *>(event)->key()==Qt::Key_Control && !suggesting)
        reset();
    // The hidden half of a split can still get a deferred resize while the
    // popup paints. Only movement of the actual anchor invalidates it.
    const auto *area=suggesting ? editor->viewport() : hoverView;
    if (area && ((type==QEvent::Resize && (obj==area || obj==parentWidget())) ||
        (type==QEvent::Hide && (obj==area || obj==parentWidget())) ||
        type==QEvent::FocusOut || type==QEvent::MouseButtonPress ||
        type==QEvent::InputMethod || type==QEvent::WindowDeactivate)) reset();
    if (type==QEvent::Leave && obj==hoverView) reset();
    if ((type==QEvent::Leave || type==QEvent::Hide) && obj==lastView) lastView=nullptr;
    if (type==QEvent::KeyPress && !suggesting && lastView &&
        static_cast<QKeyEvent *>(event)->key()==Qt::Key_Control)
        hover(lastView,lastPoint);
    if (type==QEvent::MouseMove && (obj==editor->viewport() || obj==preview->viewport()) && !suggesting) {
        const auto *mouse=static_cast<QMouseEvent *>(event);
        lastView=static_cast<QWidget *>(obj);
        lastPoint=mouse->pos();
        if (mouse->modifiers().testFlag(Qt::ControlModifier) && !mouse->buttons())
            hover(static_cast<QWidget *>(obj),mouse->pos());
        else if (!hovered.isEmpty()) reset();
    }
    if (obj==editor && suggesting && (type==QEvent::ShortcutOverride || type==QEvent::KeyPress)) {
        auto *key=static_cast<QKeyEvent *>(event);
        const int code=key->key();
        const auto mods=key->modifiers() & ~Qt::KeypadModifier;
        const bool section=key->text()=="#" && !mods.testAnyFlags(Qt::AltModifier|Qt::MetaModifier|Qt::ControlModifier)
            && (movedInList || savedPosition>start+2) && list->currentItem()
            && !list->currentItem()->data(Qt::UserRole).toString().contains('#');
        const bool handle=section || (!mods && (code==Qt::Key_Down || code==Qt::Key_Up ||
            code==Qt::Key_PageDown || code==Qt::Key_PageUp ||
            code==Qt::Key_Escape || code==Qt::Key_Tab || code==Qt::Key_Enter || code==Qt::Key_Return));
        if (handle) {
            event->accept();
            if (type==QEvent::ShortcutOverride) return true;
            if (code==Qt::Key_Escape) reset();
            else if (code==Qt::Key_PageUp || code==Qt::Key_PageDown) {
                movedInList=true;
                const int rows=qMax(1,list->viewport()->height()/qMax(1,list->sizeHintForRow(0)));
                const int next=list->currentRow()+(code==Qt::Key_PageDown ? rows : -rows);
                list->setCurrentRow(qBound(0,next,list->count()-1));
            }
            else if (code==Qt::Key_Down || code==Qt::Key_Up) {
                movedInList=true;
                list->setCurrentRow((list->currentRow()+list->count()+(code==Qt::Key_Down ? 1 : -1))%list->count());
            } else choose(section);
            return true;
        }
        if (type==QEvent::KeyPress && code!=Qt::Key_Shift && (key->text().isEmpty() || mods.testFlag(Qt::ControlModifier)))
            reset();
    }
    return false;
}
} // namespace inkk
