#include "mainwindow.h"
#include "workspace/graph.h"
#include "assistant/assistantpanel.h"
#include <QFileInfo>
#include "editor/markdowneditor.h"
#include "ui/searchbar.h"
#include "ui/shortcuts.h"
#include <QDir>
#include <QLineEdit>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>

namespace inkk {

void MainWindow::prepareDrawer()
{
    body = new QSplitter;
    body->setObjectName("body");
    body->setHandleWidth(1);
    body->setChildrenCollapsible(false);
    body->addWidget(pages);
    drawer = new QStackedWidget;
    drawer->setObjectName("drawer");
    drawer->setMinimumWidth(325);
    body->addWidget(drawer);
    body->setStretchFactor(0,1);
    body->setStretchFactor(1,0);
    drawer->hide();
    new QShortcut(Qt::Key_Escape,drawer,[this] {
        if (expandedGraph) expandGraph();
        else showDrawer(nullptr);
    },Qt::WidgetWithChildrenShortcut);
    graph = new GraphPanel;
    drawer->addWidget(graph);
    assistant = new AssistantPanel(editor);
    connect(editor,&MarkdownEditor::diagramRepairRequested,this,[this] {
        if (assistant->reviewing()) {showDrawer(assistant,false);return;}
        updateAssistant();
        assistant->inlineRewrite(tr("修复 Mermaid 语法，保留所有节点、关系和文字，仅返回图表源码。"));
    });
    drawer->addWidget(assistant);
    assistant->available = [this] {
        QList<Attachment> choices;
        QSet<QString> seen;
        const auto root = workspace.path();
        for (const auto &n : std::as_const(notes)) {
            auto name=n->title();
            if (!root.isEmpty() && !n->path.isEmpty()) {
                const auto relative=QDir(root).relativeFilePath(n->path);
                if (QDir::isRelativePath(relative) && !relative.startsWith("../")) name=relative;
            }
            if (n!=active && !n->previewOnly) choices.append({name,n->text(),true});
            seen.insert(n->path);
        }
        if (!root.isEmpty()) for (const QString &name : QStringList{".inkk/style.md",".markverse/style.md"}) {
            const auto file = QDir(root).filePath(name);
            TextFile style;
            QString error;
            if (!seen.contains(file) && QFileInfo(file).isFile() && QFileInfo(file).size()<128*1024 &&
                !QFileInfo(file).isSymLink() && QFileInfo(file).canonicalFilePath().startsWith(QDir(root).canonicalPath()+"/") &&
                readFile(file,style,error)) {
                choices.prepend({name,style.text});
                seen.insert(file);
            }
        }
        for (const auto &f : workspace.library().files)
            if (!seen.contains(f.path) && !f.text.isEmpty()) choices.append({f.relative,f.text});
        return choices;
    };
    connect(assistant,&AssistantPanel::closeRequested,this,[this]{showDrawer(nullptr);});
    connect(assistant,&AssistantPanel::editingRequested,this,[this]{ if (view==Preview) switchView(View(active->editMode)); });
    connect(assistant,&AssistantPanel::applied,this,[this]{
        notify(tr("已应用改稿 · %1 撤销").arg(shortcuts::native(QKeySequence::Undo)));
    });
    connect(graph,&GraphPanel::closeRequested,this,[this]{showDrawer(nullptr);});
    connect(graph,&GraphPanel::expandRequested,this,&MainWindow::expandGraph);
    connect(graph,&GraphPanel::folderRequested,this,[this]{openFolder();});
    connect(graph,&GraphPanel::openRequested,this,[this](const QString &name) {
        if (expandedGraph) expandGraph();
        if (openPath(name) && width() < 940) showDrawer(nullptr);
    });
    connect(&workspace,&WorkspaceIndex::changed,this,&MainWindow::refreshGraph);
    connect(&workspace,&WorkspaceIndex::changed,this,&MainWindow::updateAssistant);
    connect(body,&QSplitter::splitterMoved,this,[this] {
        if (!expandedGraph && !floatingDrawer && drawer->isVisible()) settings.setValue("drawerWidth",drawer->width());
    });
}

void MainWindow::showAssistant(bool rewrite)
{
    if (!active || active->previewOnly) return;
    updateAssistant();
    if (rewrite && editor->textCursor().hasSelection() && view!=Preview && !assistant->reviewing()) {
        assistant->inlineRewrite();
        return;
    }
    showDrawer(assistant,!rewrite);
    if (!drawer->isHidden()) assistant->activate(rewrite);
}

void MainWindow::updateAssistant()
{
    if (!assistant || !active) return;
    assistant->setEnabled(!active->previewOnly);
    if (active->previewOnly && !drawer->isHidden() && drawer->currentWidget()==assistant)
        showDrawer(nullptr);
    assistant->setTarget(active->title(),workspace.path(),style.colors);
}

void MainWindow::showDrawer(QWidget *panel,bool toggle)
{
    const bool close = !panel || (toggle && !drawer->isHidden() && drawer->currentWidget()==panel);
    if (expandedGraph) expandGraph();
    if (focused) toggleFocus();
    floating = false;
    if (close) {
        drawer->hide();
        fitLayout();
        focusWriting();
        return;
    }
    drawer->setCurrentWidget(panel);
    if (search->isVisible() && width()<(view==Split ? 1076 : 866)) search->dismiss();
    drawer->show();
    fitLayout();
    if (panel==graph) {
        refreshGraph();
        graph->findChild<QLineEdit *>("graphFilter")->setFocus();
    }
}

void MainWindow::fitDrawer()
{
    const int minPage=view==Split ? 750 : 540;
    const bool visible=!drawer->isHidden();
    const bool pop=visible && !expandedGraph && (width()<minPage+326 || height()<430);
    if (pop!=floatingDrawer) {
        auto *focus=focusWidget();
        const bool restore=focus && drawer->isAncestorOf(focus);
        floatingDrawer=pop;
        if (pop) drawer->setParent(deck);
        else {
            body->addWidget(drawer);
            body->setStretchFactor(1,0);
        }
        drawer->setVisible(visible);
        if (restore) focus->setFocus();
    }
    if (!visible || expandedGraph) return;
    const int preferred=settings.value("drawerWidth",380).toInt();
    if (pop) {
        const int w=qBound(325,preferred,width()-100);
        drawer->setGeometry(width()-w,0,w,deck->height());
        drawer->raise();
    } else {
        const int available=width()-(sidebar->isHidden() || overlay ? 0 : sidebar->width());
        const int w=qBound(325,preferred,qMax(325,available-minPage-1));
        body->setSizes({available-w-1,w});
    }
}

void MainWindow::refreshGraph()
{
    if (!active || !drawer || drawer->isHidden() || drawer->currentWidget()!=graph) return;
    auto library = workspace.library();
    for (const auto &note : std::as_const(notes)) {
        if (!note->dirty() || note->path.isEmpty()) continue;
        for (auto &file : library.files) {
            if (file.path.compare(note->path,pathCase)) continue;
            file = indexText(file.path,file.relative,note->text());
            break;
        }
    }
    graph->display(library,active->path,style.colors);
}

void MainWindow::expandGraph()
{
    expandedGraph = !expandedGraph;
    pages->setVisible(!expandedGraph);
    graph->setExpanded(expandedGraph);
    fitLayout();
}
} // namespace inkk
