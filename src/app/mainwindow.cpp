#include "mainwindow.h"
#include "ui/documenttabs.h"
#include "ui/appearance.h"
#include "documents/guides.h"
#include "documents/textmetrics.h"
#include "integrations/desktop.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "editor/paperlayout.h"
#include "ui/searchbar.h"
#include "ui/workspacetree.h"

#include <QApplication>
#include <algorithm>
#include <QHBoxLayout>
#include <QStackedWidget>
#include <QButtonGroup>
#include <QStyleHints>
#include <QProgressBar>
#include <QScopedValueRollback>
#include <QSplitter>
#include <QTextBlock>
#include <QTabBar>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QPainter>
#include <QScreen>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QToolButton>

namespace inkk {
namespace {

class OutlineItem final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto rect = option.rect;
        const bool active = option.state.testFlag(QStyle::State_Selected);
        const auto theme = static_cast<const MainWindow *>(option.widget->window())->findChild<MarkdownEditor *>()->writingStyle().colors;
        const auto accent = theme.accent;
        const int level = index.data(Qt::UserRole + 1).toInt();
        p->save();
        if (option.state.testFlag(QStyle::State_MouseOver)) {
            p->setPen(Qt::NoPen);
            p->setBrush(theme.hover);
            p->drawRoundedRect(rect, 6, 6);
        }
        if (level) {
            p->fillRect(rect.left() + 13, rect.top() - 1, 1, rect.height() + 2,
                        theme.border);
            if (active) {
                p->setRenderHint(QPainter::Antialiasing);
                p->setPen(Qt::NoPen);
                p->setBrush(accent);
                p->drawRoundedRect(QRect(rect.left() + 12, rect.top() + 4, 3, rect.height() - 8), 1.5, 1.5);
            }
        }
        const auto area = rect.adjusted(level ? 26 + (level - 1) * 15 : 8, 0, -8, 0);
        auto font = option.font;
        if (active)
            font.setWeight(QFont::DemiBold);
        p->setFont(font);
        p->setPen(active ? accent : theme.subtle);
        p->drawText(area, Qt::AlignLeft | Qt::AlignVCenter,
                    QFontMetrics(font).elidedText(index.data().toString(), Qt::ElideRight, area.width()));
        p->restore();
    }
};

} // namespace

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
#ifdef Q_OS_WIN
    // Keep Windows' sizing frame and system menu. The tab strip supplies the caption.
    setWindowFlags(Qt::Window | Qt::CustomizeWindowHint | Qt::WindowSystemMenuHint);
#endif
    setAcceptDrops(true);
    setMinimumSize(480, 340);
    panelVisible = settings.value("panel", true).toBool();
    dark = settings.value("dark", false).toBool();
    style.colors = themeFor(dark);
    buildUi();
    qApp->installEventFilter(this);
    desktop = new Desktop(this);
    desktop->configure(settings.value("tray").toBool(),settings.value("peek").toBool());
    connect(desktop,&Desktop::openRequested,this,[this](const QString &name){
        if (openPath(name) && !active->previewOnly) switchView(active->markdown() ? Edit : Source);
    });
    connect(desktop,&Desktop::previewRequested,this,[this](const QString &name){ desktop->showPreview(name,style); });
    connect(desktop,&Desktop::newRequested,this,[this]{ newDocument(); });
    connect(desktop,&Desktop::exitRequested,this,&MainWindow::quitApplication);
#ifdef Q_OS_MACOS
    connect(qApp,&QGuiApplication::applicationStateChanged,this,[this](Qt::ApplicationState state) {
        if (state==Qt::ApplicationActive && isHidden() && desktop->canHide()) desktop->showWindow();
    });
#endif
    outline->setItemDelegate(new OutlineItem(outline));
    if (!restoreGeometry(settings.value("geometry").toByteArray())) {
        const auto area = screen()->availableGeometry();
        resize(QSize(1230, 820).boundedTo(area.size() - QSize(58, 58)));
        move(area.center() - rect().center());
    }
    auto schedule = [](QTimer &timer, int interval) {
        timer.setSingleShot(true);
        timer.setInterval(interval);
    };
    schedule(refreshTimer,110);
    schedule(draftTimer,650);
    schedule(saveTimer,1600);
    schedule(watchTimer,250);
    schedule(notification,3500);
    connect(&refreshTimer,&QTimer::timeout,this,&MainWindow::refreshDocument);
    connect(&draftTimer,&QTimer::timeout,this,&MainWindow::checkpoint);
    connect(&saveTimer,&QTimer::timeout,this,[this]{
        if (!settings.value("autosave").toBool()) return;
        // File choosers, close confirmations and in-place cell edits all run
        // their own input loop. Wait for a completed user decision first.
        if (QApplication::activeModalWidget() || QApplication::activePopupWidget()
            || editor->findChild<QLineEdit *>("cellInput"))
            saveTimer.start();
        else save(false,true);
    });
    connect(&notification,&QTimer::timeout,this,&MainWindow::updateTitle);
    connect(&watchTimer,&QTimer::timeout,this,&MainWindow::checkDisk);
    connect(&watcher,&WorkspaceWatcher::fileChanged,this,[this](const QString &name){
        if (active && name == active->path) watchTimer.start();
        workspace.fileChanged(name);
    });
    connect(&watcher,&WorkspaceWatcher::directoryChanged,&workspace,&WorkspaceIndex::refresh);
    connect(&workspace,&WorkspaceIndex::changed,this,&MainWindow::populateDocuments);
    connect(&workspace,&WorkspaceIndex::changed,this,[this]{watcher.setLibrary(workspace.library());});
    connect(&workspace,&WorkspaceIndex::changed,this,&MainWindow::refreshLinks);
    connect(editor,&QTextEdit::textChanged,this,[this] {
        if (loading || !active) return;
        refreshTimer.start();
        if (!draftTimer.isActive()) draftTimer.start();
        if (settings.value("autosave").toBool()) saveTimer.start();
    });
    connect(editor,&QTextEdit::cursorPositionChanged,this,&MainWindow::updateCursor);
    connect(editor,&QTextEdit::selectionChanged,this,&MainWindow::updateCursor);
    connect(editor,&QTextEdit::selectionChanged,this,&MainWindow::updateBubble);
    connect(editor,&MarkdownEditor::slashRequested,this,&MainWindow::showInsertMenu);
    connect(editor,&MarkdownEditor::figureRequested,this,&MainWindow::showFigure);
    connect(preview,&MarkdownPreview::figureRequested,this,&MainWindow::showFigure);
    connect(preview,&MarkdownPreview::linkRequested,this,&MainWindow::openLink);
    connect(editor,&MarkdownEditor::assetPasted,this,&MainWindow::pasteAsset);
    connect(editor,&MarkdownEditor::editLinkRequested,this,&MainWindow::editLink);
    connect(editor,&MarkdownEditor::localLinkRequested,this,&MainWindow::openLink);
    connect(editor,&MarkdownEditor::zoomRequested,this,[this](int delta) {setSize(style.size+delta);});
    connect(editor,&MarkdownEditor::openDocumentRequested,this,&MainWindow::openDroppedPath);
    connect(editor->verticalScrollBar(),&QScrollBar::valueChanged,this,[this] {
        syncScroll();
        updateProgress();
        updateBubble();
    });
    connect(preview,&MarkdownPreview::fileChanged,this,&MainWindow::updateFileControls);
    connect(preview,&MarkdownPreview::laidOut,this,[this]{
        syncScroll();
        if (active && active->previewOnly) refreshOutline();
        search->previewChanged();
        if (view==Preview) updateProgress();
    });
    connect(preview->verticalScrollBar(),&QScrollBar::valueChanged,this,[this]{
        syncScroll(true);
        updateProgress();
    });
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(qApp->styleHints(),&QStyleHints::colorSchemeChanged,this,[this] {
        if (settings.value("followSystem").toBool()) updateAppearance();
    });
#endif
    recoveries = journal.available();
    updateAppearance();
    if (settings.value("emptyStart",!qApp->property("inkkDemo").toBool()).toBool()) newDocument();
    else openGuide(0);
}

void MainWindow::updateAppearance()
{
    dark = settings.value("followSystem").toBool()
        ? systemUsesDarkTheme()
        : settings.value("dark",false).toBool();
    style.colors = themeFor(dark,settings.value("family",DefaultFamily).toInt(),settings.value("themeFile").toString());
    fileIcons.clear();
#ifdef Q_OS_WIN
    updateWindowFrame();
#endif
    style.size = qBound(12,settings.value("font",WritingStyle::DefaultSize).toInt(),36);
    style.bodyFamily = settings.value("bodyFont").toString();
    style.codeFamily = settings.value("codeFont").toString();
    style.width = qBound(480,settings.value("width",710).toInt(),1400);
    style.leading = qBound(120,settings.value("leading",WritingStyle::DefaultLeading).toInt(),230);
    style.lineNumbers = settings.value("lineNumbers",true).toBool();
    style.indentParagraphs = settings.value("indentParagraphs",false).toBool();
    const auto uiFont=interfaceFont(settings.value("uiFont").toString(),
                                    qBound(12,settings.value("uiSize",14).toInt(),18));
    // Styled controls and popup windows resolve their fonts against the application.
    if (qApp->font()!=uiFont) qApp->setFont(uiFont);
    setFont(uiFont);
    applyTheme(this,style.colors);
    const int defaultScene=settings.value("themeFile").toString().isEmpty() ? SidebarSurface::Mountains : SidebarSurface::Plain;
    const auto scene=SidebarSurface::Mode(qBound(0,settings.value("sidebarScene",defaultScene).toInt(),2));
    const auto sample=settings.value("sidebarSample").value<QImage>();
    for (auto *area:{sidebar,navBar}) area->setScene(scene,sample);
    action["theme"]->setChecked(dark);
    setGlyph(themeButton, dark ? Glyph::Sun : Glyph::Moon);
    themeButton->setToolTip(dark ? tr("切换浅色模式") : tr("切换深色模式"));
    for (auto *button : modes->buttons()) {
        const auto *a = action.value(button->property("mode").toString());
        button->setToolTip(a->text() + "\t" + a->shortcut().toString(QKeySequence::NativeText));
    }
    workspace.setShowHidden(settings.value("hidden").toBool());
    configureEditor();
    fitLayout();
    updateTitle();
    populateDocuments();
    refreshDocument();
    refreshGraph();
    updateAssistant();
}

void MainWindow::configureEditor()
{
    const bool live=view==Edit || (view==Preview && active && active->editMode==Edit);
    style.wrapSource=action["wrapSource"]->isChecked();
    editor->configure(style,active ? active->directory() : QString(), live,
        settings.value("paragraph").toBool(),settings.value("typewriter").toBool(),
        settings.value("pairs",true).toBool(),
        active && !active->markdown() && !live ? textLanguage(active->title()) : QString());
}

void MainWindow::setSize(int pixels)
{
    if (active && active->previewOnly) {
        preview->zoomFile(pixels-style.size);
        return;
    }
    style.size = qBound(12,pixels,36);
    settings.setValue("font",style.size);
    configureEditor();
    refreshDocument();
    notify(tr("正文字号 %1 px").arg(style.size));
}

void MainWindow::notify(const QString &text)
{
    stateLabel->setText(stateLabel->fontMetrics().elidedText(text,Qt::ElideRight,qMax(190,width()/3)));
    stateLabel->setToolTip(text);
    notification.start();
}

void MainWindow::updateTitle()
{
    if (!active) return;
#ifdef Q_OS_MACOS
    setWindowFilePath(active->path);
    const auto name=active->title()+"[*]";
#else
    const auto name = active->title() + (active->dirty() ? "  •" : "");
#endif
    setWindowTitle(name+(qApp->property("inkkDemo").toBool() ? "  –  Inkk · Demo" : "  –  Inkk"));
#ifdef Q_OS_MACOS
    setWindowModified(active->dirty());
#endif
    if (!notification.isActive()) {
        stateLabel->setText(active->conflict ? tr("磁盘文件有变化") : active->dirty() ? tr("未保存")
            : active->guide >= 0 ? tr("示例文稿") : active->path.isEmpty() ? tr("新文稿")
            : view == Preview ? tr("只读预览") : tr("已保存"));
        stateLabel->setToolTip(active->path);
    }
    encodingLabel->setText(encodingName(active->file) + "     " + lineEndingName(active->file.ending));
    action["closeSaved"]->setEnabled(std::any_of(notes.cbegin(),notes.cend(),[](const NotePtr &note){
        return !note->path.isEmpty() && !note->dirty() && !note->conflict;
    }));
    action["allTabs"]->setEnabled(notes.size()>1);
    auto temporary=browsingTab.lock();
    if (temporary && (temporary->dirty() || temporary->conflict || temporary->doc->isUndoAvailable() ||
                      temporary->doc->isRedoAvailable() || !settings.value("reuseTab",true).toBool())) {
        browsingTab.reset();
        temporary.reset();
    }
    const auto folders=tabFolders();
    for (int i = 0; i < notes.size(); ++i) {
        const auto &n = notes[i];
        const auto title = n->title();
        auto hint=(n->path.isEmpty() ? title : n->path)+(n->dirty() ? "\n"+tr("未保存") : QString());
        if (temporary==n) hint+="\n"+tr("临时标签页，双击保留");
        tabStrip->updateDocument(i,title,folders.value(n->draftId),hint,n->dirty(),
                                 temporary==n ? style.colors.subtle : QColor{});
    }
    tabStrip->arrange();
    updateTrail();
}

void MainWindow::updateCursor()
{
    if (!active) return;
    updatePosition(width()-(sidebar->isHidden() || overlay ? 0 : sidebar->width()));
    trackHeading(view==Preview ? preview->cursorForPosition({1,18}).position() : editor->textCursor().position());
}

void MainWindow::updatePosition(int space)
{
    const auto c=editor->textCursor();
    const bool visible=active && !status->isHidden() && space>=550 &&
        (view==Source || view==Split || (view==Edit && c.hasSelection()));
    posLabel->setVisible(visible);
    if (!visible) return;
    // Selection and position signals often arrive together. Avoid copying a
    // large selection twice, or doing so again on every layout pass.
    if (positionDocument==c.document() && positionRevision==c.document()->revision() &&
        positionStart==c.selectionStart() && positionEnd==c.selectionEnd()) return;
    positionDocument=c.document();
    positionRevision=c.document()->revision();
    positionStart=c.selectionStart();
    positionEnd=c.selectionEnd();
    if (c.hasSelection()) {
        posLabel->setText(tr("选中 %1 字符").arg(characterCount(c.selectedText())));
        posLabel->setToolTip(tr("文稿统计"));
    } else {
        const auto block=c.block().text();
        const int col=characterCount(QStringView(block).left(c.positionInBlock()))+1;
        posLabel->setText(tr("行 %1，列 %2").arg(c.blockNumber()+1).arg(col));
        posLabel->setToolTip(tr("跳转到行和列"));
    }
}

void MainWindow::trackHeading(int position)
{
    if (outline->hasFocus() && !loading) return;
    const auto &offsets=view==Preview ? preview->headingPositions() : headingOffsets;
    const int index=int(std::upper_bound(offsets.cbegin(),offsets.cend(),position)-offsets.cbegin())-1;
    if (outline->currentRow() != index) outline->setCurrentRow(index);
    fitSectionButton();
}

void MainWindow::refreshDocument()
{
    refreshTimer.stop();
    if (!active) return;
    const bool reading=view==Split || view==Preview;
    QString source;
    statsLabel->setEnabled(!active->previewOnly);
    if (active->previewOnly) {
        const auto suffix=QFileInfo(active->path).suffix();
        const auto type=suffix.size()<=10 && !suffix.isEmpty() ? suffix.toUpper()+"    " : QString();
        statsLabel->setText(type+QLocale().formattedDataSize(active->fileBytes,1,QLocale::DataSizeTraditionalFormat));
        statsLabel->setToolTip(active->path);
    } else {
        // Statistics understand Qt paragraph separators. Only the renderer
        // needs a second pass converting them to Markdown line endings.
        source=reading ? editor->source() : editor->document()->toRawText();
        const auto metrics=measureText(source);
        statsLabel->setText(tr("%1 字符").arg(metrics.nonSpace));
        statsLabel->setToolTip(tr("约 %1 字词 · 阅读约 %2 分钟 · %3 行")
            .arg(metrics.words).arg(metrics.readingMinutes()).arg(metrics.lines));
    }
    if (reading) {
        QScopedValueRollback guard(scrolling,true);
        if (active->previewOnly)
            preview->displayFile(active->path,style,active->filePage,active->previewScroll,
                                 active->previewAnchor,active->previewCursor);
        else preview->display(source,active->directory(),style,Resolve::Background,editor->fileLanguage());
        if (view == Split && !loading && settings.value("sync",true).toBool())
            preview->verticalScrollBar()->setValue(mappedScroll(editor->verticalScrollBar()->value(),false));
    }
    refreshOutline();
    refreshLinks();
    updateProgress();
    if (!loading && view!=Preview && editor->viewport()->rect().intersects(editor->cursorRect()))
        updateCursor();
}

void MainWindow::refreshOutline()
{
    QList<Heading> headings;
    if (active && active->previewOnly) {
        for (const int pos:preview->headingPositions()) {
            const auto block=preview->document()->findBlock(pos);
            headings.append({block.blockFormat().headingLevel(),pos,block.text().trimmed()});
        }
    } else headings=editor->headings();
    const bool wasEmpty=headingOffsets.isEmpty();
    headingOffsets.clear();
    headingOffsets.reserve(headings.size());
    outline->setUpdatesEnabled(false);
    // Preserve the sidebar's selection and scroll position when typing in a
    // long document. Only headings which actually changed need new text.
    if (headings.isEmpty()) {
        if (!wasEmpty || !outline->count()) {
            outline->clear();
            auto *item=new QListWidgetItem(tr("暂无标题"),outline);
            item->setFlags(Qt::NoItemFlags);
            item->setSizeHint({0,32});
        }
    } else {
        if (wasEmpty) outline->clear();
        while (outline->count()>headings.size()) delete outline->takeItem(outline->count()-1);
        for (int row=0;row<headings.size();++row) {
            const auto &heading=headings[row];
            headingOffsets.append(heading.position);
            auto *item=outline->item(row);
            if (!item) {
                item=new QListWidgetItem(outline);
                item->setSizeHint({0,32});
            }
            if (item->text()!=heading.text) {
                item->setText(heading.text);
                item->setToolTip(heading.text);
            }
            if (item->data(Qt::UserRole+1).toInt()!=heading.level)
                item->setData(Qt::UserRole+1,heading.level);
        }
    }
    outline->setUpdatesEnabled(true);
    fitSectionButton();
}

void MainWindow::updateProgress()
{
    if (!active) return;
    auto *from = view == Preview ? preview->verticalScrollBar() : editor->verticalScrollBar();
    progress->setValue(qRound(1000. * from->value() / qMax(1,from->maximum())));
    if (view == Preview) updateCursor();
    else if (!loading && editor->isVisible() && from->maximum()>0) {
        const auto anchor=from->value()==from->maximum() ? editor->document()->characterCount()-1
                         : editor->cursorForPosition({12,54}).position();
        trackHeading(anchor);
    }
}

// Matching source blocks give tables, code fences and large figures a stable
// position on both surfaces. Interpolate only within the two nearest anchors.
int MainWindow::mappedScroll(int y, bool reverse) const
{
    const auto *from = reverse ? preview->verticalScrollBar() : editor->verticalScrollBar();
    const auto *to = reverse ? editor->verticalScrollBar() : preview->verticalScrollBar();
    if (y<=0 || to->maximum()==0) return 0;
    if (y>=from->maximum()) return to->maximum();
    const auto &anchors=preview->sourceAnchors();
    const auto *layout=static_cast<PaperLayout *>(editor->document()->documentLayout());
    const int lines=editor->document()->blockCount();
    auto pair = [&](int index) {
        const auto &p=anchors[index];
        const int source=qRound(layout->rectFor(qMin(lines-1,p.line)).top());
        return reverse ? std::pair{p.top,source} : std::pair{source,p.top};
    };
    int lo = 0, hi = anchors.size();
    while (lo<hi) {
        const int mid=(lo+hi)/2;
        if (pair(mid).first<=y) lo=mid+1;
        else hi=mid;
    }
    auto [x0,y0] = lo ? pair(lo-1) : std::pair{0,0};
    auto [x1,y1] = lo<anchors.size() ? pair(lo) : std::pair{from->maximum(),to->maximum()};
    // The bottom of either scrollbar is an additional anchor.
    if (x1>from->maximum()) {
        x1=from->maximum();
        y1=to->maximum();
    }
    return qBound(0,y0+qRound(double(y-x0)*(y1-y0)/qMax(1,x1-x0)),to->maximum());
}

void MainWindow::syncScroll(bool reverse)
{
    if (view != Split || loading || scrolling || preview->isLayingOut() || !settings.value("sync",true).toBool()) return;
    QScopedValueRollback guard(scrolling,true);
    auto *from = editor->verticalScrollBar();
    auto *to = preview->verticalScrollBar();
    if (reverse) std::swap(from,to);
    to->setValue(mappedScroll(from->value(),reverse));
}

void MainWindow::switchView(View next)
{
    if (!active || (active->previewOnly && next!=Preview)) return;
    leaveBrowser();
    if (!active->previewOnly) preview->clearFile();
    if (!loading && view==next) {
        focusWriting();
        return;
    }
    editor->finishCell();
    const auto previous=view;
    auto *old = previous == Preview ? preview->verticalScrollBar() : editor->verticalScrollBar();
    const int y = old->value();
    const auto *layout=static_cast<PaperLayout *>(editor->document()->documentLayout());
    const int line=layout->lineAt(y);
    const int inset=y-qRound(layout->rectFor(line).top());
    const bool atEnd=y>0 && y==old->maximum();
    const bool hadCursor=editor->viewport()->rect().intersects(editor->cursorRect());
    // Qt can scroll the first glyph all the way to the viewport edge after
    // Home. A view change must restore the document's actual top padding.
    const bool atStart=!y || (previous!=Preview && line==0 && hadCursor && editor->textCursor().atStart());
    QScopedValueRollback guard(scrolling,true);
    view = next;
    action["wrapSource"]->setEnabled(view==Source || view==Split);
    active->mode = next;
    if (view != Preview) active->editMode=next;
    if (search->isVisible()) search->dismiss();
    for (auto *a : std::as_const(commands))
        if (a->property("documentEdit").toBool() || a==action["replace"]) a->setEnabled(view!=Preview);
    for (auto key : {"save","saveAs","export","export.pdf","export.docx","export.png","export.html",
                     "edit","source","split","assistant","rewrite"})
        action[key]->setEnabled(!active->previewOnly);
    modes->button(view)->setChecked(true);
    action[modes->button(view)->property("mode").toString()]->setChecked(true);
    for (auto *button : modes->buttons()) {
        button->setVisible(!active->previewOnly);
        auto *tab = static_cast<QToolButton *>(button);
        tab->setProperty("accent",button->isChecked());
        setGlyph(tab,static_cast<Glyph>(tab->property("glyph").toInt()));
    }
    editor->setVisible(view != Preview);
    if (view==Split || view==Preview)
        preview->setColumn(view==Split ? MarkdownPreview::Column::Split : MarkdownPreview::Column::Centered);
    preview->setVisible(view == Split || view == Preview);
    updateFileControls();
    fitLayout();
    if (!loading) updateTitle();
    // A previously hidden splitter child can still have a zero-width viewport
    // here. Resolve its size before measuring a page or restoring its position.
    deck->layout()->activate();
    pages->refresh();
    if (view!=Preview || loading) configureEditor();
    if (loading && !active->doc->isLayoutEnabled()) active->doc->setLayoutEnabled(true);
    refreshDocument();
    focusWriting();
    if (!loading) {
        auto *bar=editor->verticalScrollBar();
        if (view == Preview) {
            auto *to=preview->verticalScrollBar();
            to->setValue(atStart ? 0 : atEnd ? to->maximum() : mappedScroll(y,false));
        } else if (previous == Preview) {
            bar->setValue(atEnd ? bar->maximum() : mappedScroll(y,true));
        } else {
            const int pos=qRound(layout->rectFor(line).top())+inset;
            bar->setValue(atStart || (line==0 && inset<=1) ? 0 : atEnd ? bar->maximum() : pos);
            if (hadCursor && !editor->viewport()->rect().intersects(editor->cursorRect()))
                editor->ensureWritingPosition();
        }
        if (view==Split) preview->verticalScrollBar()->setValue(mappedScroll(bar->value(),false));
    }
    updateBubble();
    updateProgress();
}

void MainWindow::focusWriting()
{
    leaveBrowser();
    if (expandedGraph) expandGraph();
    if (floating) {
        floating=false;
        fitLayout();
    }
    (view == Preview ? static_cast<QWidget *>(preview) : editor)->setFocus();
}

void MainWindow::toggleFocus()
{
    leaveBrowser();
    if (!focused && !drawer->isHidden()) showDrawer(nullptr);
    if (!focused && search->isVisible()) search->dismiss();
    floating = false;
    focused = !focused;
#ifdef Q_OS_WIN
    updateWindowFrame();
#endif
    exitFocus->hide();
    fitLayout();
    focusWriting();
    updateBubble();
}

void MainWindow::togglePanel()
{
    if (focused) {
        toggleFocus();
        if (!sidebar->isHidden()) {
            focusSidebar();
            return;
        }
    }
    if (floatingDrawer) showDrawer(nullptr);
    if (overlay) floating = !floating;
    else {
        panelVisible = !panelVisible;
        settings.setValue("panel",panelVisible);
    }
    fitLayout();
    if (sidebar->isHidden()) focusPage();
    else if (floating) focusSidebar();
}

void MainWindow::showSidebar(int section, bool reveal)
{
    if (section!=0 && reveal) leaveBrowser();
    fileSection->setChecked(section == 0);
    outlineSection->setChecked(section == 1);
    linkSection->setChecked(section == 2);
    sidePages->setCurrentIndex(section);
    filesTop->setVisible(section==0 && openFiles->isHidden());
    sideTitle->setVisible(filesTop->isHidden());
    sideTitle->setText(section==1 ? tr("文档大纲") : section==2 ? tr("文档链接") : tr("文件"));
    if (!reveal) return;
    settings.setValue("sidebarSection",section);
    if (expandedGraph) expandGraph();
    if (sidebar->isHidden()) togglePanel();
    else refreshLinks();
    focusSidebar();
}

void MainWindow::focusSidebar()
{
    if (sidePages->currentIndex() == 2) {
        linkList->setFocus();
    } else if (sidePages->currentIndex() == 1) {
        if (outline->currentItem()) outline->scrollToItem(outline->currentItem());
        outline->setFocus();
    } else if (documents->isVisible()) {
        selectDocument();
        documents->setFocus();
    } else sidebar->findChild<QToolButton *>("start.open")->setFocus();
}

void MainWindow::setSideWidth(int next)
{
    sideWidth = qBound(198,next,qMin(510,width()-360));
    settings.setValue("sideWidth",sideWidth);
    fitLayout();
}

void MainWindow::updateFileControls()
{
    if (!active || !fileTools) return;
    const bool visible=active->previewOnly;
    fileTools->setVisible(visible);
    const bool searchable=!visible || (active->path==preview->filePath()
        && !preview->loadingFile() && preview->fileContent().page.isNull());
    for (auto key:{"find","findNext","findPrevious"})
        action[key]->setEnabled(browsing() ? action[key]==action["find"] : searchable);
    if (visible) {
        const auto &file=preview->fileContent();
        const bool current=active->path==preview->filePath();
        if (current) active->filePage=file.pageNumber;
        const bool paged=current && file.paged();
        pageBack->setVisible(paged);
        pageNext->setVisible(paged);
        pageCount->setVisible(paged);
        pageBack->setEnabled(paged && file.pageNumber>0 && !preview->loadingFile());
        pageNext->setEnabled(paged && file.pageNumber+1<file.pages && !preview->loadingFile());
        pageCount->setText(QString("%1 / %2").arg(file.pageNumber+1).arg(file.pages));
        fileZoom->setText(QString::number(qRound(100*preview->fileZoom()))+"%");
        fileZoom->setFixedWidth(qMax(48,fileZoom->fontMetrics().horizontalAdvance("500%")+8));
        const bool external=previewFormat(active->path);
        const auto label=external ? tr("用系统应用打开") : tr("打开所在文件夹");
        openExternal->setText(label);
        openExternal->setToolTip(label);
        openExternal->setAccessibleName(label);
        setGlyph(openExternal,external ? Glyph::External : Glyph::Folder);
        fitFileAction();
    }
}

void MainWindow::fitFileAction()
{
    if (!openExternal || !active || !active->previewOnly) return;
    const auto labelWidth=openExternal->fontMetrics().horizontalAdvance(openExternal->text())+16;
    const bool compact=width()<540+labelWidth;
    openExternal->setToolButtonStyle(compact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextOnly);
    openExternal->setFixedWidth(compact ? 29 : labelWidth);
}

void MainWindow::fitLayout()
{
    if (!sidebar || !status || !drawer || !exitFocus) return;
    // Keep a usable writing column even when the outline or inspector is open.
    const int manuscript = browsing() ? 550 : view == Split ? 780 : 650;
    const int inspector = drawer->isHidden() ? 0 : 336;
    const int wanted = qMax(198,sideWidth);
    const bool narrow = width() < manuscript + inspector + 198 || expandedGraph;
    if (narrow != overlay) {
        auto *columns = static_cast<QHBoxLayout *>(deck->layout());
        overlay = narrow;
        floating = false;
        if (narrow) columns->removeWidget(sidebar);
        else columns->insertWidget(0,sidebar);
    }
    const int side = qMin(wanted,overlay ? width()-140 : qMax(198,width()-manuscript-inspector));
    const bool open = !focused && (overlay ? floating : panelVisible);
    action["panel"]->setChecked(open);
    action["focus"]->setChecked(focused);
    sidebar->setFixedWidth(side);
    auto *prefs=sidebar->findChild<QToolButton *>("openPreferences");
    const int prefWidth=prefs->fontMetrics().horizontalAdvance(prefs->text())+34;
    const bool labelFits=prefWidth+164<=side;
    prefs->setToolButtonStyle(labelFits ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
    prefs->setFixedWidth(labelFits ? prefWidth : 28);
    const bool revealing = open && sidebar->isHidden();
    sidebar->setVisible(open);
    if (revealing && sidePages->currentIndex() == 2) refreshLinks();
    fitDrawer();
    overlayShade->setVisible(floating || floatingDrawer);
    if (floating || floatingDrawer) {
        overlayShade->setGeometry(deck->rect());
        overlayShade->raise();
        if (floatingDrawer) drawer->raise();
    }
    sideGrip->setVisible(open && !overlay);
    const bool compact=width()<750;
    navBar->setFixedWidth(open && !overlay ? side : compact ? 86 : 158);
    navBar->setDocked(open && !overlay);
    navBar->findChild<QToolButton *>("back")->setVisible(!compact);
    navBar->findChild<QToolButton *>("forward")->setVisible(!compact);
    fitTitleActions();
    updateTrail();
    if (floating) {
        sidebar->setGeometry(0,0,side,deck->height());
        sidebar->raise();
    }
    if (open && !overlay) {
        sideGrip->setGeometry(side-3,0,6,deck->height());
        sideGrip->raise();
    }
    const auto root = workspace.path();
    auto folder = QFileInfo(root).fileName();
    if (folder.isEmpty()) folder = root;
    const auto title = root.isEmpty() ? tr("最近打开") : folder;
    browserButton->setVisible(!root.isEmpty());
    sidebar->findChild<QToolButton *>("openLocation")->setVisible(root.isEmpty());
    const auto display=workspaceButton->fontMetrics().elidedText(title,Qt::ElideMiddle,side-128);
    workspaceButton->setText(QString(display).replace("&","&&"));
    workspaceButton->setToolTip(root.isEmpty() ? tr("工作区选项") : root);
    panelButton->setToolTip(open ? tr("收起侧栏") : tr("显示侧栏"));
    toolbar->setVisible(!focused && view != Preview && !expandedGraph && settings.value("toolbar",false).toBool());
    topBar->setVisible(!focused);
    status->setVisible(!focused && !expandedGraph);
    progress->setVisible(!focused && !expandedGraph && settings.value("progress",false).toBool());
    const int space = width() - (open && !overlay ? side : 0);
    statsLabel->setVisible(!active || !active->previewOnly || space >= 620);
    const bool sourceInfo = view==Source || view==Split;
    encodingLabel->setVisible(space >= 790 && sourceInfo);
    updatePosition(space);
    fitSectionButton();
    fitFileAction();
}

void MainWindow::findText(bool replace)
{
    leaveBrowser();
    if (floatingDrawer) showDrawer(nullptr);
    if (expandedGraph) expandGraph();
    if (floating) focusWriting();
    const bool read=view==Preview || (view==Split && !replace &&
        (preview->hasFocus() || (search->searchesPreview() && search->isAncestorOf(QApplication::focusWidget()))));
    search->open(replace && !read,read ? preview : nullptr);
    updateBubble();
}
} // namespace inkk
