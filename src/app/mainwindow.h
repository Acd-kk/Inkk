#pragma once

#include "documents/session.h"
#include "ui/theme.h"
#include "ui/sidebarsurface.h"
#include "workspace/workspaceindex.h"

#include <QFileInfo>
#include "workspace/workspacewatcher.h"
#include <QMainWindow>
#include <QPointer>
#include <QSettings>
#include <QTimer>

class QButtonGroup;
class QFrame;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QMenu;
class QProgressBar;
class QSplitter;
class QStackedWidget;
class QTabBar;
class QToolButton;
class QTreeWidgetItem;

namespace inkk {
class MarkdownEditor;
class MarkdownPreview;
class SearchBar;
class GraphPanel;
class AssistantPanel;
class LinkPopup;
class Desktop;
class WorkspaceTree;
class WorkspaceBrowser;
class FolderTrail;
class TabStrip;
struct Figure;
enum class Command;

class MainWindow final : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    bool openPath(const QString &path, bool reading = false, bool temporary = false);
    void openExternalFile(const QString &path);
    void resumeSession();

protected:
    bool eventFilter(QObject *obj,QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
#ifdef Q_OS_WIN
    void updateWindowFrame();
    bool nativeEvent(const QByteArray &type, void *message, qintptr *result) override;
#endif

private:
    enum View { Edit, Split, Preview, Source };
    using NotePtr = std::shared_ptr<Note>;
    void buildUi();
    SidebarSurface *buildSidebar();
    QWidget *buildTitleBar();
    void fitTitleActions();
    QWidget *buildTools();
    QWidget *buildStatus();
    TabStrip *buildTabs(int height);
    void showTabList();
    QHash<QString,QString> tabFolders() const;
    QWidget *buildNotice();
    void registerActions();
    void quitApplication();
    void createMenus();
    void format(Command cmd);
    void preferences(int page = 0);
    void publish(const QString &format = {});
    void updateAppearance();
    void configureEditor();
    void setSize(int pixels);
    void switchView(View view);
    void toggleFocus();
    void togglePanel();
    void showSidebar(int section, bool reveal = true);
    void focusSidebar();
    void focusPage();
    void focusWriting();
    void navigate(int direction);
    void updateHistory();
    void prepareBrowser();
    void browseFolder(const QString &path);
    void leaveBrowser();
    bool browsing() const;
    void updateTrail();
    void pinEntry(const QString &path);
    void addPinAction(QMenu &menu, const QString &path);
    void jumpHeading(int row);
    void quickOutline();
    void fitSectionButton();
    struct NoteSnapshot;
    NoteSnapshot captureNotes() const;
    Library navigationLibrary() const;
    Library graphLibrary() const;
    void refreshLinks();
    void followReference(QListWidgetItem *item);
    void setSideWidth(int next);
    void prepareDrawer();
    void fitDrawer();
    void showDrawer(QWidget *panel, bool toggle = true);
    void refreshGraph();
    void expandGraph();
    void showAssistant(bool rewrite);
    void updateAssistant();
    void fitLayout();
    void updateFileControls();
    void fitFileAction();
    void findText(bool replace = false);
    void paletteDialog(bool commands, bool fullText = false, int line = 0);
    void showStatistics();
    void notify(const QString &text);

    bool pristineLanding() const;
    void newDocument(const QString &home = {});
    void openDialog();
    void openDroppedPath(const QString &path);
    void resetFileView(Note &note);
    void openGuide(int index);
    void openFolder(const QString &folder = {});
    void openLink(const QString &target);
    bool save(bool saveAs = false, bool automatic = false);
    bool confirmReplacement(const QString &path);
    bool confirmChanges(const QList<NotePtr> &targets);
    bool closeNotes(QList<NotePtr> targets);
    bool closeTab(int index);
    void closeSaved();
    void reopenTab();
    void keepTab(int index);
    void tabMenu(QPoint at);
    void rememberFile();
    void addNote(Note note, bool recovered = false, bool temporary = false);
    void storePosition();
    void switchTab(int index);
    void checkpoint();
    void checkDisk();
    void reloadFromDisk();
    void recoverDrafts();
    void updateNotice();

    void insertImage(const QString &name = {});
    void uploadImage();
    bool configureHost();
    void pasteAsset(const QImage &image);
    void insertAssetPath(QString relative, QString alt);
    void editLink();
    void showInsertMenu();
    void showFigure(const Figure &fig, const QString &source, int line);
    void updateBubble();

    void populateDocuments();
    QIcon fileIcon(const QString &path,bool folder=false);
    QTreeWidgetItem *makeWorkspaceItem(const QString &path,bool folder,bool deferred=false);
    void expandFolder(QTreeWidgetItem *folder);
    void appendFolderEntries(const QString &path,int revision,const QFileInfoList &entries,qsizetype first);
    void selectDocument(bool reveal = true);
    void activateItem(QTreeWidgetItem *item, bool read = false, bool browse = false);
    void treeContextMenu(QPoint point);
    void addFileActions(QMenu &menu,const QString &path);
    void createFolder(const QString &directory);
    void renameEntry(const QString &source);
    void trashEntry(const QString &source);
    void remapPaths(const QString &from,const QString &to);
    void updateTitle();
    void updateCursor();
    void updatePosition(int space);
    void trackHeading(int position);
    void refreshDocument();
    void refreshOutline();
    void syncScroll(bool reverse = false);
    int mappedScroll(int y, bool reverse) const;
    void updateProgress();

    QSettings settings;
    QList<NotePtr> notes;
    NotePtr active;
    std::weak_ptr<Note> browsingTab;
    struct ClosedTab {
        QString path;
        int guide, index, mode, editMode;
        int cursor, scroll, horizontalScroll, previewScroll;
    };
    QList<ClosedTab> closedTabs;
    WorkspaceIndex workspace{this};
    int treeRevision = 0;
    QSet<QString> expandedPaths;
    QSet<QString> pins;
    Journal journal;
    QList<Recovery> recoveries;
    WorkspaceWatcher watcher;
    bool dark = false;
    bool panelVisible = true;
    bool focused = false;
    bool loading = false;
    bool scrolling = false;
    bool started = false;
    bool noticeHidden = false;
    bool overlay = false;
    bool floating = false;
    bool expandedGraph = false;
    bool floatingDrawer = false;
    bool navigating = false;
    QList<QString> history;
    int historyIndex = -1;
    int sideWidth = 248;
    int sideDrag = -1;
    WritingStyle style;
    View view = Edit;
    QTimer refreshTimer, draftTimer, saveTimer, watchTimer, notification;
    QList<QAction *> commands;
    QHash<QString, QAction *> action;

    MarkdownEditor *editor = nullptr;
    MarkdownPreview *preview = nullptr;
    SearchBar *search = nullptr;
    SidebarSurface *sidebar = nullptr;
    QWidget *deck = nullptr;
    QWidget *overlayShade = nullptr;
    QWidget *sideGrip = nullptr;
    SidebarSurface *navBar = nullptr;
    QWidget *writing = nullptr;
    WorkspaceBrowser *browser = nullptr;
    FolderTrail *trail = nullptr;
    QToolButton *browserButton = nullptr;
    QLabel *sideTitle = nullptr;
    QWidget *filesTop = nullptr;
    QWidget *openFiles = nullptr;
    QStackedWidget *sidePages = nullptr;
    QToolButton *fileSection = nullptr;
    QToolButton *outlineSection = nullptr;
    QToolButton *linkSection = nullptr;
    QToolButton *sectionButton = nullptr;
    QListWidget *linkList = nullptr;
    LinkPopup *linkPopup = nullptr;
    int linkRevision = 0;
    bool linksBusy = false;
    QSet<int> foldedLinks;
    QToolButton *workspaceButton = nullptr;
    QWidget *fileTools = nullptr;
    QToolButton *openExternal = nullptr, *pageBack = nullptr, *pageNext = nullptr, *fileZoom = nullptr;
    QLabel *pageCount = nullptr;
    QWidget *toolbar = nullptr;
    TabStrip *tabStrip = nullptr;
    QWidget *topBar = nullptr;
    QWidget *status = nullptr;
    QWidget *notice = nullptr;
    QFrame *bubble = nullptr;
    QSplitter *pages = nullptr;
    QSplitter *body = nullptr;
    QStackedWidget *drawer = nullptr;
    GraphPanel *graph = nullptr;
    AssistantPanel *assistant = nullptr;
    Desktop *desktop = nullptr;
    bool quitting = false;
    int wheelRemainder = 0;
    bool scalingInterface = false;
    QTabBar *tabs = nullptr;
    QProgressBar *progress = nullptr;
    QLabel *noticeLabel = nullptr;
    QLabel *stateLabel = nullptr;
    QToolButton *statsLabel = nullptr;
    QToolButton *posLabel = nullptr;
    QPointer<QTextDocument> positionDocument;
    int positionRevision = -1, positionStart = -1, positionEnd = -1;
    QLabel *encodingLabel = nullptr;
    WorkspaceTree *documents = nullptr;
    QHash<QString,QTreeWidgetItem *> treePaths;
    QHash<int,QIcon> fileIcons;
    QListWidget *outline = nullptr;
    QList<int> headingOffsets; // Markdown positions in the same order as the outline.
    QButtonGroup *modes = nullptr;
    QToolButton *panelButton = nullptr;
    QToolButton *saveButton = nullptr;
    QToolButton *findButton = nullptr;
    QToolButton *focusButton = nullptr;
    QToolButton *exitFocus = nullptr;
    QToolButton *themeButton = nullptr;
    QToolButton *maximizeButton = nullptr;
    QMenu *fileMenu = nullptr;
    QMenu *moreMenu = nullptr;
    QMenu *folderMenu = nullptr;
};
} // namespace inkk
