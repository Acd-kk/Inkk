#include "mainwindow.h"
#include "editor/markdowneditor.h"
#include "editor/linkpopup.h"
#include "integrations/desktop.h"
#include "ui/appearance.h"
#include "ui/documenttabs.h"
#include "ui/foldertrail.h"
#include "ui/searchbar.h"
#include "ui/workspacebrowser.h"

#include <QDir>
#include <QHBoxLayout>
#include <QMenu>
#include <QStackedWidget>
#include <QToolButton>

namespace inkk {

void MainWindow::prepareBrowser()
{
    browser=new WorkspaceBrowser(workspace,settings,pins,style.colors,
        [this](const QString &path,bool folder){return fileIcon(path,folder);});
    browser->hide();
    browser->caption()->hide();
    auto *line=static_cast<QHBoxLayout *>(topBar->layout());
    line->insertWidget(line->indexOf(tabStrip),browser->caption(),1);
    static_cast<QHBoxLayout *>(deck->layout())->addWidget(browser,1);
    connect(browser,&WorkspaceBrowser::dismissRequested,this,&MainWindow::focusWriting);
    connect(browser,&WorkspaceBrowser::openRequested,this,[this](const QString &path){openPath(path);});
    connect(browser,&WorkspaceBrowser::pinRequested,this,&MainWindow::pinEntry);
    connect(browser,&WorkspaceBrowser::newRequested,this,&MainWindow::newDocument);
    connect(browser,&WorkspaceBrowser::newFolderRequested,this,&MainWindow::createFolder);
    connect(browser,&WorkspaceBrowser::visibleSourcesChanged,&watcher,&WorkspaceWatcher::setPreviews);
    connect(browser,&WorkspaceBrowser::pathChanged,this,[this]{
        selectDocument();
        updateHistory();
    });
    connect(browser,&WorkspaceBrowser::menuRequested,this,[this](const QString &path,const QPoint &global){
        QMenu menu(this);
        if (path!=browser->directory()) {
            if (QFileInfo(path).isFile())
                menu.addAction(tr("快速预览"),this,[this,path]{desktop->showPreview(path,style);});
            addPinAction(menu,path);
            menu.addSeparator();
        }
        addFileActions(menu,path);
        menu.addAction(action["refresh"]);
        menu.exec(global);
    });
    connect(&workspace,&WorkspaceIndex::changed,this,[this]{
        if (workspace.path().isEmpty()) {
            browser->reset();
            if (browsing()) focusWriting();
        } else if (browsing()) browser->refresh();
    });
}

bool MainWindow::browsing() const
{
    return browser && !browser->isHidden();
}

void MainWindow::focusPage()
{
    if (!browsing()) {
        focusWriting();
        return;
    }
    if (floating) {
        floating=false;
        fitLayout();
    }
    browser->focusItems();
}

void MainWindow::browseFolder(const QString &path)
{
    if (workspace.path().isEmpty() || !browser) return;
    if (focused) toggleFocus();
    if (!drawer->isHidden()) showDrawer(nullptr);
    if (!search->isHidden()) search->dismiss();
    editor->finishCell();
    linkPopup->reset();
    floating=false;
    showSidebar(0,false);
    writing->hide();
    tabStrip->hide();
    trail->hide();
    browser->caption()->show();
    browser->show();
    findButton->setToolTip(tr("筛选当前文件夹"));
    findButton->setAccessibleName(findButton->toolTip());
    updateFileControls();
    browserButton->setChecked(true);
    action["browse"]->setChecked(true);
    fitLayout();
    browser->visit(path);
    updateBubble();
}

void MainWindow::leaveBrowser()
{
    if (!browsing()) return;
    browser->hide();
    browser->caption()->hide();
    tabStrip->show();
    writing->show();
    findButton->setToolTip(action["find"]->text());
    findButton->setAccessibleName(findButton->toolTip());
    updateFileControls();
    browserButton->setChecked(false);
    action["browse"]->setChecked(false);
    showSidebar(qBound(0,settings.value("sidebarSection").toInt(),2),false);
    selectDocument(false);
    fitLayout();
    updateHistory();
    updateBubble();
}

void MainWindow::updateTrail()
{
    if (!trail || !active) return;
    const int available=qMin(420,width()-navBar->width()-560);
    const bool single=notes.size()==1 && !active->path.isEmpty() && !workspace.path().isEmpty();
    if (single && !browsing() && available>=80) {
        trail->setPath(workspace.path(),QFileInfo(active->path).absolutePath(),available);
        trail->setVisible(trail->width()>0);
    } else trail->hide();
}

void MainWindow::pinEntry(const QString &path)
{
    const auto root=workspace.path();
    if (root.isEmpty() || path.isEmpty() || path==root) return;
    const auto relative=QDir(root).relativeFilePath(path);
    if (relative==".." || relative.startsWith("../") || QDir::isAbsolutePath(relative)) return;
    const auto saved=settings.value("workspacePins").toStringList();
    QSet<QString> updated(saved.begin(),saved.end());
    if (!updated.remove(path) && QFileInfo::exists(path)) updated.insert(path);
    settings.setValue("workspacePins",QStringList(updated.values()));
    populateDocuments();
    browser->refresh();
}

void MainWindow::addPinAction(QMenu &menu,const QString &path)
{
    if (workspace.path().isEmpty() || path.isEmpty() || path==workspace.path()) return;
    auto *pin=menu.addAction(icon(Glyph::Pin,style.colors.subtle,16),pins.contains(path) ? tr("取消置顶") : tr("置顶"),
                            this,[this,path]{pinEntry(path);});
    pin->setObjectName("pinEntry");
}
} // namespace inkk
