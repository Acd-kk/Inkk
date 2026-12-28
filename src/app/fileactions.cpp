#include "mainwindow.h"
#include "documents/guides.h"
#include "ui/appearance.h"
#include "ui/shortcuts.h"
#include "integrations/desktop.h"
#include "editor/markdowneditor.h"
#include "editor/linkpopup.h"
#include "preview/markdownpreview.h"
#include "ui/searchbar.h"
#include "ui/dialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QImageReader>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QMimeData>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTabBar>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

namespace inkk {
namespace {
class TabCloseButton final : public QToolButton
{
public:
    explicit TabCloseButton(QString title)
    {
        setObjectName("tabClose");
        setAccessibleName(title);
        setToolTip(title);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setIconSize({13,13});
        setFixedSize(21,21);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        if (!property("dirty").toBool() || underMouse() || hasFocus()) {
            QToolButton::paintEvent(event);
            return;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(window()->property("accentColor").value<QColor>());
        painter.drawEllipse(QRectF(7,7,7,7));
    }
};

QStringList localUrls(const QMimeData *data, bool allowImages)
{
    QStringList paths;
    for (const auto &url : data->urls()) {
        if (!url.isLocalFile()) continue;
        const auto path = url.toLocalFile();
        if (QFileInfo(path).isDir() || (QFileInfo(path).isFile() &&
            (allowImages || QImageReader::imageFormat(path).isEmpty())))
            paths.append(path);
    }
    return paths;
}
} // namespace

void MainWindow::resumeSession()
{
    const auto paths = settings.value("session/paths").toStringList();
    if (settings.value("restoreSession", false).toBool()) {
        const auto folder = settings.value("session/folder").toString();
        if (!folder.isEmpty() && QFileInfo(folder).isDir()) openFolder(folder);
        for (const auto &path : paths)
            if (QFileInfo(path).isFile()) openPath(path);
        const auto front = settings.value("session/front").toString();
        for (int i = 0; i < notes.size(); ++i)
            if (notes[i]->path == front) { switchTab(i); break; }
    }
}

void MainWindow::newDocument(const QString &home)
{
    Note note;
    note.home = home.isEmpty() ? workspace.path() : home;
    if (active && active->guide < 0) started = true;
    QStringList titles;
    for (const auto &n : notes) titles << n->title();
    int i = 1;
    while (titles.contains(note.title()) ||
           (!note.home.isEmpty() && QFileInfo::exists(QDir(note.home).filePath(note.title()))))
        note.display = tr("未命名 %1.md").arg(++i);
    addNote(std::move(note));
}

void MainWindow::openDialog()
{
    const auto directory = active && !active->directory().isEmpty() ? active->directory() : workspace.path();
    const auto names = QFileDialog::getOpenFileNames(this, tr("打开文档"), directory,
        tr("所有文件 (*);;Markdown 文档 (*.md *.markdown *.mdx *.mkd *.mdown *.mkdn *.mdwn *.qmd *.rmd);;文本文件 (*.txt *.log *.csv *.json *.xml *.yaml *.yml *.toml *.ini)"));
    for (const auto &name : names) openPath(name);
}

void MainWindow::openGuide(int index)
{
    if (index < 0 || index >= guides().size()) return;
    for (int i = 0; i < notes.size(); ++i) {
        if (notes[i]->guide == index) {
            switchTab(i);
            return;
        }
    }
    Note note;
    note.file.text = guides()[index].body;
    note.guide = index;
    addNote(std::move(note));
}

void MainWindow::openExternalFile(const QString &path)
{
    desktop->showWindow();
    openPath(path,settings.value("readExternal",false).toBool());
}

bool MainWindow::openPath(const QString &path, bool reading)
{
    if (path.isEmpty()) return false;
    const QFileInfo info(path);
    if (info.isDir()) {
        openFolder(info.absoluteFilePath());
        return true;
    }
    const auto key = fileIdentity(path);
    for (int i = 0; i < notes.size(); ++i) {
        if (fileIdentity(notes[i]->path) == key) {
            switchTab(i);
            if (reading && view != Preview) switchView(Preview);
            return true;
        }
    }
    QString error;
    Note note;
    if (!readFile(path, note.file, error)) {
        if (!info.isFile() || !info.isReadable()) {
            Dialog::message(this, tr("打开失败"), error);
            return false;
        }
        // Binary data never enters QTextDocument or the save/recovery pipeline.
        note.previewOnly=true;
        note.fileBytes=info.size();
        note.fileModified=info.lastModified().toMSecsSinceEpoch();
    }
    note.path = info.absoluteFilePath();
    note.editMode = note.previewOnly ? Preview : note.markdown() ? Edit : Source;
    note.mode = reading ? Preview : note.editMode;
    const auto recent = settings.value("positions").toMap().value(key).toList();
    note.cursor = note.anchor = recent.value(0).toInt();
    note.scroll = recent.value(1).toInt();
    note.previewScroll = recent.value(2).toInt();
    if (note.previewOnly) note.filePage=qMax(0,recent.value(3).toInt());
    addNote(std::move(note));
    rememberFile();
    return true;
}

void MainWindow::addNote(Note note, bool recovered)
{
    // A pristine landing page can be replaced. Never recycle a modified document.
    editor->finishCell();
    const auto landing = !started && notes.size() == 1 && !active->dirty() && active->path.isEmpty()
        && !active->doc->isUndoAvailable() && !active->doc->isRedoAvailable()
        && (active->guide == 0 || active->doc->isEmpty()) ? active : nullptr;
    if (!notes.isEmpty()) started = true;
    note.draftId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    note.doc = new QTextDocument(this);
    note.doc->setDocumentMargin(0);
    note.doc->setPlainText(note.file.text);
    note.doc->setModified(recovered);
    auto added = std::make_shared<Note>(std::move(note));
    notes.append(added);
    {
        QSignalBlocker block(tabs);
        const int index = tabs->addTab(QString(added->title()).replace("&","&&"));
        auto *close = new TabCloseButton(tr("关闭标签页"));
        tabs->setTabButton(index,QTabBar::RightSide,close);
        setGlyph(close,Glyph::Close);
        connect(close,&QToolButton::clicked,this,[this,close] {
            for (int i=0;i<tabs->count();++i) {
                if (tabs->tabButton(i,QTabBar::RightSide) == close) {
                    closeTab(i);
                    break;
                }
            }
        });
    }
    connect(added->doc, &QTextDocument::modificationChanged, this, [this] {
        if (loading) return;
        updateTitle();
        if (active && !active->dirty()) {
            journal.forget(active->draftId);
            active->lastDraftRevision = -1;
        }
    });
    if (!added->path.isEmpty()) watcher.addPath(added->path);
    switchTab(notes.size() - 1);
    if (landing) {
        QSignalBlocker block(tabs);
        tabs->removeTab(0);
        notes.removeFirst();
        landing->doc->deleteLater();
        updateHistory();
        updateTitle();
    }
}

void MainWindow::storePosition()
{
    if (!active) return;
    const auto c = editor->textCursor();
    active->cursor = c.position();
    active->anchor = c.anchor();
    active->scroll = editor->verticalScrollBar()->value();
    if (view==Preview || view==Split) {
        if (active->previewOnly && preview->filePath()==active->path)
            active->filePage=preview->fileContent().pageNumber;
        if (!preview->loadingFile()) {
            active->previewScroll = preview->verticalScrollBar()->value();
            active->previewAnchor = preview->textCursor().anchor();
            active->previewCursor = preview->textCursor().position();
        }
    }
    active->mode = view;
    if (!active->path.isEmpty()) {
        auto positions = settings.value("positions").toMap();
        QVariantList saved{active->cursor, active->scroll, active->previewScroll};
        if (active->previewOnly) saved<<active->filePage;
        positions.insert(fileIdentity(active->path),saved);
        while (positions.size() > 100) positions.erase(positions.begin());
        settings.setValue("positions", positions);
    }
}

void MainWindow::switchTab(int index)
{
    if (index < 0 || index >= notes.size() || loading) return;
    if (active == notes[index]) {
        focusWriting();
        selectDocument();
        return;
    }
    linkPopup->reset();
    editor->finishCell();
    if (active && saveTimer.isActive() && !saveTimer.signalsBlocked() && settings.value("autosave").toBool())
        save(false,true);
    if (search->isVisible()) search->dismiss();
    storePosition();
    QScopedValueRollback guard(loading, true);
    refreshTimer.stop();
    notification.stop();
    saveTimer.stop();
    noticeHidden = false;
    active = notes[index];
    {
        QSignalBlocker block(tabs);
        tabs->setCurrentIndex(index);
    }
    editor->setReadOnly(active->previewOnly);
    editor->attach(active->doc,active->markdown() || active->editMode==Edit ? QString() : textLanguage(active->title()));
    QTextCursor c(active->doc);
    c.setPosition(qBound(0, active->anchor, active->doc->characterCount() - 1));
    c.setPosition(qBound(0, active->cursor, active->doc->characterCount() - 1), QTextCursor::KeepAnchor);
    editor->setTextCursor(c);
    editor->setExtraSelections({});
    switchView(View(active->mode));
    editor->verticalScrollBar()->setValue(active->scroll);
    // The preview widget is shared. Neither a selection nor a copy command
    // from one note should leak onto the same character range of another.
    QTextCursor rendered(preview->document());
    if (view==Preview || view==Split) {
        const int last=preview->document()->characterCount()-1;
        rendered.setPosition(qBound(0,active->previewAnchor,last));
        rendered.setPosition(qBound(0,active->previewCursor,last),QTextCursor::KeepAnchor);
    }
    preview->setTextCursor(rendered);
    preview->verticalScrollBar()->setValue(active->previewScroll);
    updateHistory();
    selectDocument();
    action["newFolder"]->setEnabled(!workspace.path().isEmpty() || !active->directory().isEmpty());
    updateTitle();
    updateNotice();
    updateProgress();
    updateBubble();
    refreshGraph();
    updateAssistant();
    if (active->dirty() && !active->conflict && settings.value("autosave").toBool())
        saveTimer.start();
    if (!active->path.isEmpty()) watchTimer.start();
}

bool MainWindow::confirmChanges(const QList<NotePtr> &targets)
{
    QList<NotePtr> dirty;
    for (const auto &note : targets)
        if (note->dirty()) dirty.append(note);
    if (dirty.isEmpty()) return true;

    const auto front = active;
    const bool resume = saveTimer.isActive();
    const QSignalBlocker pause(&saveTimer);
    saveTimer.stop();
    const bool multiple = dirty.size()>1;
    Dialog box(this,multiple ? tr("保存 %1 篇文稿的更改？").arg(dirty.size())
                             : tr("要保存更改吗？"),Dialog::Prompt);
    box.setObjectName("saveChanges");
    auto displayName = [this](const NotePtr &note) {
        for (const auto &other : std::as_const(notes))
            if (other!=note && !note->path.isEmpty() && other->title()==note->title())
                return QDir::toNativeSeparators(note->path);
        return note->title();
    };
    QListWidget *list = nullptr;
    if (multiple) {
        box.addText(tr("勾选要保存的文稿。关闭后，未勾选的更改将丢失。"));
        list = box.addChecklist(tr("要保存的文稿"));
        const int rowHeight = qMax(33,list->fontMetrics().height()+12);
        for (const auto &note : std::as_const(dirty)) {
            const auto name = displayName(note);
            auto *row = new QListWidgetItem(name,list);
            row->setToolTip(note->path.isEmpty() ? name : QDir::toNativeSeparators(note->path));
            row->setSizeHint({0,rowHeight});
            row->setCheckState(Qt::Checked);
        }
        list->setMinimumHeight(rowHeight+10);
        list->setMaximumHeight(qMin(5,list->count())*rowHeight+10);
    } else {
        box.addText(tr("如果不保存，「%1」中的更改将丢失。").arg(displayName(dirty.front())));
    }
    auto *discard = box.addButton(Dialog::Discard,multiple ? tr("全部不保存") : tr("不保存"));
    connect(discard,&QPushButton::clicked,&box,[&box]{ box.done(Dialog::Alternate); });
    box.addButton(Dialog::Cancel);
    auto *write = box.acceptButton(multiple ? tr("保存所选") : tr("保存"));
    const auto shortcut=action["save"]->shortcut();
    if (list) {
        // The button must not move when a checkmark changes.
        write->ensurePolished();
        const int selectedWidth=write->sizeHint().width();
        write->setText(tr("保存全部"));
        write->setMinimumWidth(qMax(selectedWidth,write->sizeHint().width()));
        connect(list,&QListWidget::itemChanged,&box,[list,write,shortcut] {
            int count = 0;
            for (int i=0;i<list->count();++i) count+=list->item(i)->checkState()==Qt::Checked;
            write->setEnabled(count>0);
            write->setText(count==list->count() ? tr("保存全部") : tr("保存所选"));
            write->setShortcut(shortcut);
        });
    }
    write->setShortcut(shortcut);

    const int answer = box.exec();
    bool ready = answer==Dialog::Alternate;
    if (answer==QDialog::Accepted) {
        // Save first. Never remove a tab or discard a recovery copy until
        // every requested save (including any file pickers) has succeeded.
        QScopedValueRollback guard(navigating,true);
        ready = false;
        for (int i=0;i<dirty.size();++i) {
            if (list && list->item(i)->checkState()!=Qt::Checked) continue;
            const int index = notes.indexOf(dirty[i]);
            if (index<0) { ready=false; break; }
            if (active!=dirty[i]) switchTab(index);
            saveTimer.stop();
            if (active!=dirty[i] || !save()) { ready=false; break; }
            ready = true;
        }
        if (front!=active) switchTab(notes.indexOf(front));
    }
    saveTimer.stop();
    if (resume && (!ready || !targets.contains(front)) && front && front->dirty()
        && settings.value("autosave").toBool()) saveTimer.start();
    return ready;
}

bool MainWindow::closeTab(int index)
{
    return index>=0 && index<notes.size() && closeNotes({notes[index]});
}

bool MainWindow::closeNotes(const QList<NotePtr> &targets)
{
    if (targets.isEmpty()) return true;
    editor->finishCell();
    if (!confirmChanges(targets)) return false;
    const bool switching=targets.contains(active);
    if (switching) storePosition();
    {
        const QSignalBlocker block(tabs);
        for (int i=int(notes.size())-1;i>=0;--i) {
            const auto note=notes[i];
            if (!targets.contains(note)) continue;
            journal.forget(note->draftId);
            if (!note->path.isEmpty()) watcher.removePath(note->path);
            tabs->removeTab(i);
            notes.removeAt(i);
        }
    }
    if (switching) {
        active.reset();
        if (notes.isEmpty()) {
            newDocument();
            started = false;
        } else switchTab(qMax(0,tabs->currentIndex()));
    } else {
        updateHistory();
        updateTitle();
    }
    for (const auto &note : targets) note->doc->deleteLater();
    return true;
}

void MainWindow::tabMenu(QPoint at)
{
    const int index = tabs->tabAt(at);
    if (index < 0) return;
    const auto keep = notes[index];
    QMenu menu(this);
    if (!keep->path.isEmpty()) addFileActions(menu,keep->path);
    menu.addAction(tr("关闭标签页"), this, [=, this] { closeTab(notes.indexOf(keep)); });
    menu.addAction(tr("关闭其他标签页"), this, [=, this] {
        auto others=notes;
        others.removeAll(keep);
        closeNotes(others);
    })->setEnabled(notes.size()>1);
    menu.addAction(tr("关闭右侧标签页"), this, [=, this] {
        closeNotes(notes.mid(notes.indexOf(keep)+1));
    })->setEnabled(index + 1 < notes.size());
    menu.exec(tabs->mapToGlobal(at));
}

void MainWindow::rememberFile()
{
    if (active->path.isEmpty()) return;
    auto recent = settings.value("recent").toStringList();
    recent.removeAll(active->path);
    recent.prepend(active->path);
    settings.setValue("recent", recent.mid(0, 25));
    if (workspace.path().isEmpty()) populateDocuments();
    selectDocument();
}

bool MainWindow::confirmReplacement(const QString &path)
{
    // Confirm the final filename after resolving the extension and checking
    // open tabs. This also handles adding .md to an extension-less name.
    return !QFileInfo::exists(path) ||
        Dialog::confirm(this,tr("替换现有文件？"),
            tr("「%1」已存在，替换后将无法恢复原内容。").arg(QDir::toNativeSeparators(path)),tr("替换"));
}

void MainWindow::resetFileView(Note &note)
{
    if (note.previewOnly) return;
    note.editMode = note.markdown() ? Edit : Source;
    if (note.mode != Preview) {
        note.mode = note.editMode;
        if (active.get() == &note) switchView(View(note.mode));
    }
}

bool MainWindow::save(bool saveAs, bool automatic)
{
    if (!active || loading || active->previewOnly) return false;
    editor->finishCell();
    const auto n = active;
    auto target = n->path;
    if (automatic && (target.isEmpty() || !n->dirty() || n->conflict || n->automaticSaveFailed))
        return false;
    for (;;) {
        const bool picking=saveAs || target.isEmpty();
        if (picking) {
            QString suggested = target;
            if (suggested.isEmpty()) {
                auto name = n->title();
                const auto headings = editor->headings();
                if (!headings.isEmpty() && n->guide < 0) {
                    auto title = headings.first().text.left(80).trimmed();
#ifdef Q_OS_WIN
                    title.remove(QRegularExpression(R"re([\\/:*?"<>|\x00-\x1f])re"));
#else
                    title.remove(QRegularExpression(R"([/\x00-\x1f])"));
#endif
                    if (!title.isEmpty()) name = title + ".md";
                }
                const auto folder = n->home.isEmpty()
                    ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) : n->home;
                suggested = QDir(folder).filePath(name);
            } else if (n->conflict) {
                // The alternate action promises to keep both versions.
                // Suggest an unused sibling, never the conflicting file.
                const QFileInfo info(n->path);
                const auto ext=info.suffix().isEmpty() ? QString() : "." + info.suffix();
                int copy=2;
                do {
                    suggested=info.dir().filePath(info.completeBaseName()+" ("+QString::number(copy++)+")"+ext);
                } while (QFileInfo::exists(suggested));
            }
            const auto markdown = tr("Markdown 文档 (*.md)");
            const auto plain = tr("纯文本 (*.txt)");
            const auto all = tr("所有文件 (*)");
            auto selected = n->markdown() ? markdown : all;
            const QStringList filters = n->markdown() ? QStringList{markdown,plain,all} : QStringList{all,plain,markdown};
            target = QFileDialog::getSaveFileName(this, tr("保存文档"), suggested,
                filters.join(";;"),&selected,QFileDialog::DontConfirmOverwrite);
            if (target.isEmpty()) return false;
            if (QFileInfo(target).suffix().isEmpty()) {
                if (selected == markdown) target += ".md";
                else if (selected == plain) target += ".txt";
            }
            for (const auto &other : notes) {
                if (other != n && fileIdentity(target) == fileIdentity(other->path)) {
                    Dialog::message(this, tr("无法保存"), tr("这个文件已在另一个标签页中打开。"));
                    return false;
                }
            }
        }
        if (fileIdentity(target)!=fileIdentity(n->path) || !changedOnDisk(target,n->file.digest)) {
            if (picking && !confirmReplacement(target)) return false;
            break;
        }
        n->conflict = true;
        noticeHidden = false;
        updateNotice();
        if (automatic) return false;
        Dialog conflict(this,tr("覆盖磁盘上的文件？"),Dialog::Prompt);
        conflict.setObjectName("confirmDialog");
        conflict.addText(tr("「%1」已被修改或移走。选择「另存为」可保留两个版本。").arg(n->title()));
        auto *copy=conflict.addButton(Dialog::Extra,tr("另存为…"));
        conflict.addButton(Dialog::Cancel);
        auto *overwrite=conflict.addButton(Dialog::Danger,tr("覆盖"));
        connect(copy,&QPushButton::clicked,&conflict,[&conflict]{ conflict.done(Dialog::Alternate); });
        connect(overwrite,&QPushButton::clicked,&conflict,&QDialog::accept);
        const int choice=conflict.exec();
        if (choice==QDialog::Accepted) break;
        if (choice!=Dialog::Alternate) return false;
        saveAs=true;
    }
    auto next = n->file;
    next.text = n->text();
    QString error;
    if (!writeFile(target, next, error)) {
        n->automaticSaveFailed = true;
        if (automatic) notify(tr("自动保存失败，请手动保存"));
        else Dialog::message(this, tr("保存失败"), error);
        return false;
    }
    if (!n->path.isEmpty()) watcher.removePath(n->path);
    const bool wasMarkdown = n->markdown();
    n->path = QFileInfo(target).absoluteFilePath();
    n->guide = -1;
    n->conflict = n->automaticSaveFailed = false;
    watcher.addPath(n->path);
    n->file = std::move(next);
    n->doc->setModified(false);
    journal.forget(n->draftId);
    n->lastDraftRevision = -1;
    if (wasMarkdown != n->markdown()) resetFileView(*n);
    if (active == n) {
        rememberFile();
        configureEditor();
        updateAssistant();
        updateTitle();
        updateNotice();
        if (view == Preview || view == Split) refreshDocument();
        else refreshLinks();
    }
    workspace.fileChanged(n->path);
    return true;
}

void MainWindow::checkpoint()
{
    for (const auto &n : notes) {
        if (!n->dirty() || n->lastDraftRevision == n->doc->revision()) continue;
        if (n == active) {
            n->cursor = editor->textCursor().position();
            n->anchor = editor->textCursor().anchor();
            n->mode = view;
            n->scroll = editor->verticalScrollBar()->value();
        }
        if (journal.checkpoint(*n)) n->lastDraftRevision = n->doc->revision();
        else notify(tr("无法保留恢复副本 · %1").arg(journal.error()));
    }
}

void MainWindow::checkDisk()
{
    if (!active || loading || active->path.isEmpty()) return;
    if (active->previewOnly) {
        const QFileInfo info(active->path);
        const auto modified=info.lastModified().toMSecsSinceEpoch();
        if (modified!=active->fileModified || info.size()!=active->fileBytes) {
            active->fileModified=modified;
            active->fileBytes=info.size();
            preview->displayFile(active->path,style,active->filePage,preview->verticalScrollBar()->value(),0,0,true);
            refreshDocument();
        }
        if (info.isFile() && !watcher.files().contains(active->path)) watcher.addPath(active->path);
        return;
    }
    const bool changed = changedOnDisk(active->path, active->file.digest);
    if (changed != active->conflict) {
        active->conflict = changed;
        noticeHidden = false;
        updateNotice();
        updateTitle();
    }
    if (QFileInfo::exists(active->path) && !watcher.files().contains(active->path))
        watcher.addPath(active->path);
}

void MainWindow::reloadFromDisk()
{
    if (!active || active->previewOnly || active->path.isEmpty()) return;
    editor->finishCell();
    TextFile next;
    QString error;
    if (!readFile(active->path, next, error)) {
        Dialog::message(this, tr("重新载入失败"), error);
        return;
    }
    const auto pos = editor->textCursor().position();
    if (next.text != active->text())
        editor->replaceRange(0, active->doc->characterCount() - 1, next.text, qMin(pos, int(next.text.size())));
    active->file = std::move(next);
    active->conflict = active->automaticSaveFailed = false;
    active->doc->setModified(false);
    journal.forget(active->draftId);
    checkDisk();
    updateNotice();
    updateTitle();
    workspace.fileChanged(active->path);
    notify(tr("已重新载入，按 %1 可撤销").arg(shortcuts::native(QKeySequence::Undo)));
}

void MainWindow::updateNotice()
{
    if (!active || noticeHidden || (!active->conflict && recoveries.isEmpty())) {
        notice->hide();
        return;
    }
    const bool conflict = active->conflict;
    noticeLabel->setText(conflict ? tr("磁盘文件有变化，已暂停自动保存。")
                                 : tr("发现 %1 份未保存的草稿").arg(recoveries.size()));
    notice->findChild<QPushButton *>("review")->setText(conflict ? tr("重新载入") : tr("查看草稿"));
    notice->findChild<QPushButton *>("saveCopy")->setVisible(conflict);
    notice->show();
}

void MainWindow::recoverDrafts()
{
    recoveries = journal.available();
    updateNotice();
    if (recoveries.isEmpty()) {
        notify(tr("没有待恢复的草稿"));
        return;
    }
    Dialog box(this,tr("恢复草稿"));
    auto *col = box.column();
    auto *hint = new QLabel(tr("选择要恢复的文稿。恢复后会在新标签页打开，不会写入原文件。"));
    hint->setWordWrap(true);
    hint->setObjectName("status");
    col->addWidget(hint);
    auto *list = box.addChecklist(tr("恢复草稿"));
    for (const auto &item : std::as_const(recoveries)) {
        auto *entry = new QListWidgetItem(item.note.title() + "    " +
            item.modified.toString("yyyy-MM-dd  hh:mm") + "\n" +
            item.note.file.text.simplified().left(50), list);
        entry->setCheckState(Qt::Checked);
        entry->setToolTip(item.note.path);
        entry->setSizeHint({0,qMax(56,list->fontMetrics().height()*2+12)});
    }
    auto *discard = box.addButton(Dialog::Discard,tr("删除所选草稿"));
    box.addButton(Dialog::Cancel);
    auto *restore = box.acceptButton(tr("恢复所选"));
    connect(list,&QListWidget::itemChanged,&box,[=]{
        bool any=false;
        for (int i=0;i<list->count();++i) any|=list->item(i)->checkState()==Qt::Checked;
        discard->setEnabled(any);
        restore->setEnabled(any);
    });
    connect(discard,&QPushButton::clicked,&box,[&box]{
        if (Dialog::confirm(&box,tr("永久删除草稿？"),
            tr("所选的恢复副本将被永久删除，原文件不受影响。"),tr("删除"))) box.done(Dialog::Alternate);
    });
    box.resize(550,420);
    const int result = box.exec();
    if (!result) return;
    for (int i = 0; i < recoveries.size(); ++i) {
        if (list->item(i)->checkState() != Qt::Checked) continue;
        const auto &item = recoveries[i];
        if (result == QDialog::Accepted) {
            auto n = item.note;
            n.home = n.directory();
            n.path.clear(); // A restored draft must never overwrite a file via autosave.
            n.mode = n.editMode = n.markdown() ? Edit : Source;
            addNote(n, true);
            if (!journal.checkpoint(*active)) continue;
        }
        journal.discard(item);
    }
    recoveries = journal.available();
    updateNotice();
}

void MainWindow::quitApplication()
{
    if (quitting) return;
    quitting=true;
    if (!close()) quitting=false;
    else qApp->quit();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    editor->finishCell();
    if (!quitting && desktop->canHide()) {
        checkpoint();
        storePosition();
        settings.setValue("geometry",saveGeometry());
        event->ignore();
        hide();
        return;
    }
    const auto front = active;
    storePosition();
    checkpoint();
    if (!confirmChanges(notes)) {
        event->ignore();
        return;
    }
    QStringList paths;
    for (const auto &n : std::as_const(notes)) {
        journal.forget(n->draftId);
        if (!n->path.isEmpty()) paths << n->path;
    }
    journal.finish();
    saveTimer.stop();
    draftTimer.stop();
    settings.setValue("geometry", saveGeometry());
    settings.setValue("session/folder", workspace.path());
    settings.setValue("session/paths", paths);
    settings.setValue("session/front", front ? front->path : QString());
    event->accept();
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->possibleActions().testFlag(Qt::CopyAction) &&
        !localUrls(event->mimeData(),view!=Preview && editor->fileLanguage().isEmpty()).isEmpty()) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}

void MainWindow::openDroppedPath(const QString &path)
{
    if (QFileInfo(path).isDir() || isTextFile(path)) openPath(path);
    else if (view!=Preview && editor->fileLanguage().isEmpty() && !QImageReader::imageFormat(path).isEmpty())
        insertImage(path);
    else if (QFileInfo(path).isFile()) openPath(path);
}

void MainWindow::dropEvent(QDropEvent *event)
{
    if (!event->possibleActions().testFlag(Qt::CopyAction)) return;
    const auto paths = localUrls(event->mimeData(),view!=Preview && editor->fileLanguage().isEmpty());
    for (const auto &name : paths) openDroppedPath(name);
    if (!paths.isEmpty()) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}

} // namespace inkk
