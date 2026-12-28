#include "markdownpreview.h"
#include "render/pagemetrics.h"

#include <QAbstractTextDocumentLayout>
#include <QScopedValueRollback>
#include <QApplication>
#include <QFutureWatcher>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QtConcurrentRun>
#include <QClipboard>
#include <QPainter>
#include <QScrollBar>
#include <QTextBlock>
#include <QThreadPool>
#include <QToolTip>
#include <algorithm>
#include <iterator>

namespace inkk {

MarkdownPreview::MarkdownPreview(QWidget *parent, Column layout) : QTextBrowser(parent)
{
    setFrameShape(QFrame::NoFrame);
    setOpenLinks(false);
    setOpenExternalLinks(false);
    setAcceptDrops(false);
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setColumn(layout);
    document()->setDocumentMargin(0);
    repaintTimer.setSingleShot(true);
    repaintTimer.setInterval(95);
    resizeTimer.setSingleShot(true);
    resizeTimer.setInterval(80);
    // Keep the same character across successive resize passes. Picking the
    // first character of each newly wrapped line causes cumulative drift.
    connect(verticalScrollBar(),&QScrollBar::valueChanged,this,[this]{
        if (!layingOut) readingAnchor.reset();
    });
    connect(verticalScrollBar(),&QScrollBar::actionTriggered,this,[this]{ readingAnchor.reset(); });
    connect(&Typesetter::instance(),&Typesetter::ready,this,[this]{
        if (book.pending && !repaintTimer.isActive()) repaintTimer.start();
    });
    connect(&repaintTimer,&QTimer::timeout,this,&MarkdownPreview::refresh);
    connect(&resizeTimer,&QTimer::timeout,this,[this] {
        if (isVisible() && laidOutExtent!=layoutExtent()) layoutPage();
    });
    connect(this,&QTextBrowser::anchorClicked,this,[this](const QUrl &url) {
        if (url.scheme() == "inkk-copy") {
            const int index = url.path().toInt();
            if (index>=0 && index<book.sections.size()) {
                QApplication::clipboard()->setText(book.sections[index].text);
                QToolTip::showText(QCursor::pos(),tr("代码已复制"),this);
            }
        } else if (url.scheme() == "inkk-figure") {
            const int id = url.path().toInt();
            if (id<0 || id>=book.assets.size()) return;
            int line = 0;
            for (const auto &s : std::as_const(book.sections)) {
                auto matches=[id](const auto &r){return r.figure==id;};
                bool found=std::any_of(s.runs.cbegin(),s.runs.cend(),matches);
                for (const auto &row:s.cells) {
                    for (const auto &cell:row)
                        if (std::any_of(cell.cbegin(),cell.cend(),matches)) { found=true; break; }
                    if (found) break;
                }
                if (found) {
                    line = s.block.first;
                    break;
                }
            }
            auto asset = book.assets[id];
            emit figureRequested(asset.figure,asset.source,line);
        } else if (url.toString().startsWith('#')) {
            const auto fragment=url.fragment(QUrl::FullyDecoded);
            QList<Heading> sections;
            for (const auto &section : std::as_const(book.sections))
                if (section.block.kind==Kind::Heading)
                    sections.append({section.block.depth,0,withoutMarkup(section.text),section.id});
            const int index=headingIndex(sections,fragment);
            if (index>=0) scrollToHeading(index);
            else scrollToAnchor(fragment);
        } else emit linkRequested(url.toString(QUrl::FullyEncoded));
    });
}

void MarkdownPreview::render(const QString &text,const QString &folder,bool dark,int px)
{
    WritingStyle appearance;
    appearance.colors = themeFor(dark);
    appearance.size = px;
    display(text,folder,appearance,Resolve::LocalImages);
}

void MarkdownPreview::display(const QString &text,const QString &folder,const WritingStyle &appearance,Resolve how,
                              const QString &fileLanguage)
{
    clearFile();
    if (readingAnchor && (source!=text || directory!=folder || language!=fileLanguage))
        readingAnchor.reset();
    source = text;
    directory = folder;
    language = fileLanguage;
    style = appearance;
    mode = how;
    refresh();
}

void MarkdownPreview::clearFile()
{
    if (currentFile.isEmpty()) return;
    readingAnchor.reset();
    ++requestId;
    fileLoading=false;
    currentFile.clear();
    file={};
    zoom=1.;
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setLineWrapMode(QTextEdit::WidgetWidth);
    document()->clear();
    document()->setDocumentMargin(0);
    headings.clear();
    anchors.clear();
}

void MarkdownPreview::displayFile(const QString &path,const WritingStyle &appearance,int page,int scroll,
                                  int anchor,int cursor,bool reload)
{
    if (!reload && path==currentFile && style==appearance && page==file.pageNumber) return;
    const bool same=path==currentFile;
    const auto id=++requestId;
    repaintTimer.stop();
    resizeTimer.stop();
    readingAnchor.reset();
    style=appearance;
    book={};
    source.clear();
    language.clear();
    directory.clear();
    currentFile=path;
    anchors.clear();
    headings.clear();
    if (!same) zoom=1.;
    const int pages=same && file.paged() ? file.pages : 1;
    file={};
    if (pages>1) {
        file.kind=PreviewKind::Pdf;
        file.pages=pages;
    }
    file.pageNumber=page;
    fileLoading=true;
    updateMargins();
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setLineWrapMode(QTextEdit::WidgetWidth);
    document()->clear();
    document()->setDefaultFont(style.body());
    emit fileChanged();
    QTimer::singleShot(180,this,[this,id]{
        if (fileLoading && requestId==id) setPlainText(tr("正在载入预览…"));
    });
    auto *task=new QFutureWatcher<FilePreview>(this);
    connect(task,&QFutureWatcher<FilePreview>::finished,this,[this,task,id,scroll,anchor,cursor]{
        task->deleteLater();
        if (id!=requestId) return;
        file=task->result();
        fileLoading=false;
        layoutPage();
        const auto last=document()->characterCount()-1;
        QTextCursor chosen(document());
        chosen.setPosition(qBound(0,anchor,last));
        chosen.setPosition(qBound(0,cursor,last),QTextCursor::KeepAnchor);
        setTextCursor(chosen);
        verticalScrollBar()->setValue(scroll);
        horizontalScrollBar()->setValue(0);
        emit fileChanged();
    });
    // Restoring a session can select dozens of tabs in a single event loop
    // iteration. Decode only the final selection. Limit simultaneous image
    // decodes and keep the document search pool free for workspace scans.
    QTimer::singleShot(20,task,[this,task,id,page]{
        if (id!=requestId) { task->deleteLater(); return; }
        static auto *pool=[]{
            auto *workers=new QThreadPool(qApp);
            workers->setMaxThreadCount(2);
            workers->setStackSize(8*1024*1024);
            return workers;
        }();
        task->setFuture(QtConcurrent::run(pool,loadFilePreview,currentFile,style,page));
    });
}

void MarkdownPreview::filePage(int delta)
{
    if (fileLoading || !file.paged()) return;
    const int next=qBound(0,file.pageNumber+delta,file.pages-1);
    if (next!=file.pageNumber) displayFile(currentFile,style,next);
}

void MarkdownPreview::zoomFile(int delta)
{
    if (fileLoading || currentFile.isEmpty()) return;
    const auto max=file.page.isNull() ? 2.5 : 5.;
    const auto next=delta==0 ? 1. : qBound(.5,zoom*(delta>0?1.2:1./1.2),max);
    if (qFuzzyCompare(zoom,next)) return;
    zoom=next;
    layoutPage();
    emit fileChanged();
}

bool MarkdownPreview::event(QEvent *event)
{
    // QAbstractScrollArea normally only scrolls over the viewport itself.
    if (event->type()==QEvent::Wheel) {
        wheelEvent(static_cast<QWheelEvent *>(event));
        return event->isAccepted();
    }
    return QTextBrowser::event(event);
}

void MarkdownPreview::wheelEvent(QWheelEvent *event)
{
    if (!currentFile.isEmpty() && event->modifiers().testFlag(Qt::ControlModifier)) {
        if (event->angleDelta().y()) zoomFile(event->angleDelta().y());
        event->accept();
        return;
    }
    QTextBrowser::wheelEvent(event);
}

void MarkdownPreview::keyPressEvent(QKeyEvent *event)
{
    readingAnchor.reset();
    if (file.paged() && (event->key()==Qt::Key_PageDown || event->key()==Qt::Key_PageUp)) {
        filePage(event->key()==Qt::Key_PageDown ? 1 : -1);
        return;
    }
    QTextBrowser::keyPressEvent(event);
}

void MarkdownPreview::refresh()
{
    if (!currentFile.isEmpty()) return;
    repaintTimer.stop();
    book = language.isEmpty() ? compose(source,directory,style,mode) : composeText(source,language,style);
    layoutPage();
}

void MarkdownPreview::setColumn(Column next)
{
    if (column==next) return;
    column=next;
    setVerticalScrollBarPolicy(column==Column::Fill ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOn);
    updateMargins();
    if (isVisible() && style.colors.paper.isValid() && laidOutExtent!=layoutExtent())
        resizeTimer.start();
}

void MarkdownPreview::updateMargins()
{
    if (column==Column::Fill) {
        if (!viewportMargins().isNull()) setViewportMargins(0,0,0,0);
        return;
    }
    // The scroll area spans the whole pane. Only the text viewport is inset,
    // so the thumb and its hit target stay on the outside edge at any width.
    const bool picture=!file.page.isNull() || file.paged();
    const int inset=picture ? 16 : page::sideMargin(width(),style.width);
    const int top=picture ? 14 : 0;
    const int right=qMax(0,inset-verticalScrollBar()->sizeHint().width());
    const QMargins next(inset,top,right,top);
    if (viewportMargins()!=next) setViewportMargins(next);
}

int MarkdownPreview::pagePadding() const
{
    if (column==Column::Split) return page::sourcePadding;
    return column==Column::Centered ? page::verticalMargin(height()) : 0;
}

QSize MarkdownPreview::layoutExtent() const
{
    // Images fit the available height. Text only needs a new typesetting
    // pass if the actual line width or the document's top margin changed.
    return {viewport()->width(),file.page.isNull() ? pagePadding() : viewport()->height()};
}

MarkdownPreview::ReadingPosition MarkdownPreview::readingPosition() const
{
    const auto *bar=verticalScrollBar();
    const int y=bar->value();
    ReadingPosition pos;
    pos.fraction=double(y)/qMax(1,bar->maximum());
    if (!y || y==bar->maximum() || anchors.isEmpty()) return pos;
    // Prefer the upcoming heading if only its small leading gap is visible.
    const auto it=std::upper_bound(anchors.cbegin(),anchors.cend(),y+16,
                                   [](int y,const Anchor &a){return y<a.top;});
    if (it!=anchors.cbegin()) {
        const auto &anchor=*std::prev(it);
        pos.line=anchor.line;
        pos.offset=y-anchor.top;
        // A paragraph can be several screens tall. Follow a character on
        // the top visible line when wrapping changes within the same block.
        if (pos.offset>page::lineHeight(style)) {
            const auto cursor=cursorForPosition({8,style.size});
            const auto block=cursor.block();
            if (!block.isValid() || !block.layout()) return pos;
            const auto format=block.blockFormat();
            if (block.layout()->lineCount()>1 && format.hasProperty(page::sourceLine) &&
                format.intProperty(page::sourceLine)==pos.line) {
                pos.block=block.blockNumber();
                pos.character=cursor.positionInBlock();
                pos.screenY=cursorRect(cursor).top();
            }
        }
    }
    return pos;
}

void MarkdownPreview::restorePosition(const ReadingPosition &pos)
{
    auto *bar=verticalScrollBar();
    int y=qRound(pos.fraction*bar->maximum());
    if (pos.block>=0) {
        const auto block=document()->findBlockByNumber(pos.block);
        if (block.isValid() && block.length()>pos.character &&
            block.blockFormat().hasProperty(page::sourceLine) &&
            block.blockFormat().intProperty(page::sourceLine)==pos.line) {
            QTextCursor cursor(block);
            cursor.setPosition(block.position()+pos.character);
            bar->setValue(bar->value()+cursorRect(cursor).top()-pos.screenY);
            return;
        }
    }
    if (pos.line>=0) {
        const auto it=std::lower_bound(anchors.cbegin(),anchors.cend(),pos.line,
                                       [](const Anchor &a,int line){return a.line<line;});
        if (it!=anchors.cend() && it->line==pos.line) {
            y=it->top+pos.offset;
            const auto next=std::next(it);
            if (next!=anchors.cend()) y=qMin(y,next->top-1);
        }
    }
    bar->setValue(y);
}

void MarkdownPreview::layoutPage()
{
    if (fileLoading || !style.colors.paper.isValid()) return;
    QScopedValueRollback lock(layingOut,true);
    const auto position=readingAnchor ? *readingAnchor : readingPosition();
    readingAnchor.reset();
    resizeTimer.stop();
    const auto prior = textCursor();
    const int start = prior.anchor(),end = prior.position();
    updateMargins();
    laidOutExtent=layoutExtent();
    if (!currentFile.isEmpty())
        showFilePreview(document(),file,currentFile,style,viewport()->size(),zoom,pagePadding());
    else typesetDocument(document(),book,qMax(80,laidOutExtent.width()),true,pagePadding());
    if (start < document()->characterCount() && end < document()->characterCount()) {
        QTextCursor c(document());
        c.setPosition(start);
        c.setPosition(end,QTextCursor::KeepAnchor);
        setTextCursor(c);
    }
    anchors.clear();
    headings.clear();
    for (auto block=document()->begin(); block.isValid(); block=block.next()) {
        const auto fmt=block.blockFormat();
        if (fmt.headingLevel() && !block.text().trimmed().isEmpty()) headings.append(block.position());
        if (!fmt.hasProperty(page::sourceLine)) continue;
        const int line=fmt.intProperty(page::sourceLine);
        if (!anchors.isEmpty() && line<=anchors.last().line) continue;
        const int top=qRound(document()->documentLayout()->blockBoundingRect(block).top());
        anchors.append({line,top});
    }
    restorePosition(position);
    if (position.block>=0) readingAnchor=position;
    layingOut=false;
    emit laidOut();
}

void MarkdownPreview::resizeEvent(QResizeEvent *event)
{
    // QTextBrowser reflows synchronously and may change the scrollbar before
    // the debounced pass can measure figures. Retain the original source row.
    if (!layingOut && !readingAnchor && !anchors.isEmpty()) readingAnchor=readingPosition();
    {
        QScopedValueRollback lock(layingOut,true);
        QTextBrowser::resizeEvent(event);
        updateMargins();
    }
    if (layingOut || !style.colors.paper.isValid()) return;
    if (laidOutExtent!=layoutExtent()) resizeTimer.start();
    else if (readingAnchor) {
        QScopedValueRollback lock(layingOut,true);
        restorePosition(*readingAnchor);
        if (readingAnchor->block<0) readingAnchor.reset();
    }
}

void MarkdownPreview::scrollToHeading(int index)
{
    if (index<0 || index>=headings.size()) return;
    readingAnchor.reset();
    const auto block=document()->findBlock(headings[index]);
    const auto r=document()->documentLayout()->blockBoundingRect(block);
    verticalScrollBar()->setValue(qRound(r.top())-12);
}

void MarkdownPreview::paintEvent(QPaintEvent *event)
{
    QPainter p(viewport());
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    for (auto b=cursorForPosition({0,0}).block(); b.isValid(); b=b.next()) {
        auto r = document()->documentLayout()->blockBoundingRect(b);
        r.translate(0,-verticalScrollBar()->value());
        if (r.top()>viewport()->height()) break;
        const auto f = b.blockFormat();
        if (f.hasProperty(page::taskChecked) && b.layout()->lineCount()) {
            const auto line=b.layout()->lineAt(0);
            const qreal middle=r.top()+line.y()+line.height()/2;
            const auto box=page::taskBounds(r.left()+f.leftMargin(),middle,style.size);
            page::drawTask(p,box,f.boolProperty(page::taskChecked),style.colors);
        } else if (f.boolProperty(page::horizontalRule)) {
            page::drawRule(p,QRectF(0,r.top(),viewport()->width(),r.height()),style.colors.border);
        } else if (f.hasProperty(QTextFormat::BlockCodeLanguage)) {
            p.setBrush(style.colors.card);
            p.drawRoundedRect(QRectF(0,r.top()-8,viewport()->width(),r.height()+16),7,7);
        }
        if (f.intProperty(QTextFormat::BlockQuoteLevel)) {
            const auto tint = f.property(QTextFormat::UserProperty+1).value<QColor>();
            const bool callout=f.background().style()!=Qt::NoBrush;
            if (callout) {
                p.setBrush(f.background());
                p.drawRoundedRect(QRectF(0,r.top()-7,viewport()->width(),r.height()+14),4,4);
            }
            const auto &t=style.colors;
            p.fillRect(QRectF(0,r.top()-7,3,r.height()+14),callout?tint:t.mix(t.paper,t.accent,.54));
        }
    }
    p.end();
    QTextBrowser::paintEvent(event);
}
} // namespace inkk
