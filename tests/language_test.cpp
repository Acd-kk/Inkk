#include "app/language.h"
#include "ui/appearance.h"
#include "ui/dialog.h"
#include "app/mainwindow.h"
#include "editor/markdowneditor.h"
#include "preview/markdownpreview.h"
#include "preview_samples.h"
#include "documents/guides.h"

#include <QApplication>
#include <QAction>
#include <QTemporaryDir>
#include <QToolButton>
#include <QComboBox>
#include <QMenu>
#include <QListWidget>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QDebug>
#include <QElapsedTimer>
#include <QThread>
#include <QDir>

using namespace inkk;

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    installInterfaceStyle();
    app.setFont(interfaceFont());
    app.setOrganizationName("InkkTests");
    app.setApplicationName("LanguageTest");
    const QString language=app.arguments().value(1);
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) return 1;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
    QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,sandbox.path());
    QSettings().setValue("language",language);
    if (!installLanguage(app,language)) return 2;
    MainWindow w;
    w.setAttribute(Qt::WA_DontShowOnScreen);
    w.resize(1210,800);
    w.show();
    app.processEvents();
    auto *editor=w.findChild<MarkdownEditor *>();
    auto *save=w.findChild<QAction *>("action.save");
    const QHash<QString,QString> expected{{"zh_CN","保存"},{"zh_TW","儲存"},{"ja","保存"},{"ko","저장"},{"en","Save"}};
    if (!save || save->text()!=expected.value(language)) {
        qWarning()<<language<<(save?save->text():"?");
        return 3;
    }
    if (!editor || !editor->source().isEmpty()) return 4;
    w.findChild<QAction *>("action.guide0")->trigger();
    app.processEvents();
    if (!editor->source().startsWith("# "+guides().first().title.chopped(3))) return 4;
    if (language=="en" && !editor->source().contains("Welcome to Inkk")) return 5;
    const bool gallery=qEnvironmentVariableIsSet("INKK_DUMP_SAMPLES");
    auto checkMenus=[&](const QString &prefix) {
        auto *more=w.findChild<QMenu *>("moreMenu");
        auto *files=w.findChild<QMenu *>("fileMenu");
        if (!more || !files) return false;
        auto menus=more->findChildren<QMenu *>();
        menus<<more<<files;
        for (auto *menu : menus) {
            menu->setAttribute(Qt::WA_DontShowOnScreen);
            menu->ensurePolished();
            menu->popup(w.mapToGlobal(QPoint(20,30)));
            app.processEvents();
            if (gallery) menu->grab().save("gallery/"+prefix+"-"+menu->objectName()+"-"+language+".png");
            const auto fm=menu->fontMetrics();
            QFont keys=menu->font();
            keys.setPixelSize(qMax(11,keys.pixelSize()-2));
            const auto km=QFontMetrics(keys);
            for (auto *a : menu->actions()) {
                if (a->isSeparator()) continue;
                const auto row=menu->actionGeometry(a);
                const int label=fm.size(Qt::TextHideMnemonic,a->text().section('\t',0,0)).width();
                const int key=km.horizontalAdvance(a->shortcut().toString(QKeySequence::NativeText));
                if (row.height()<fm.height() || row.width()<label+key+34) {
                    qWarning()<<language<<menu->objectName()<<a->text()<<"menu item clipped"<<row<<label<<key;
                    menu->hide();
                    return false;
                }
            }
            menu->hide();
        }
        return true;
    };
    if (gallery) {
        QDir().mkpath("gallery");
        w.grab().save("gallery/write-"+language+".png");
    }
    if (!checkMenus("normal")) return 10;
    bool verified=false;
    QTimer::singleShot(10,&w,[&] {
        auto *dialog=w.findChild<QDialog *>("preferences");
        if (!dialog) {app.closeAllWindows();return;}
        const auto *combo=dialog->findChild<QComboBox *>("option.language");
        verified=combo && combo->count()==5 && combo->currentData().toString()==language;
        if (gallery) dialog->grab().save("gallery/preferences-"+language+".png");
        dialog->reject();
    });
    QTimer::singleShot(0,&w,[&] {
        auto *dialog=w.findChild<QDialog *>("preferences");
        if (dialog) dialog->setAttribute(Qt::WA_DontShowOnScreen);
    });
    w.findChild<QAction *>("action.preferences")->trigger();
    if (!verified) return 6;

    // A narrow window with the largest UI font must keep the whole toolbar,
    // the file switcher and both search fields within the available width.
    auto trigger=[&](const QString &key){w.findChild<QAction *>("action."+key)->trigger();};
    auto check=[&](const QString &name, QSize size = QSize(600,440)) {
        for (int i=0;i<3;++i) app.processEvents();
        if (gallery) w.grab().save("gallery/"+name+"-"+language+".png");
        if (w.size()!=size) {
            qWarning()<<language<<name<<"window grew"<<w.size();
            return false;
        }
        for (auto *b : w.findChildren<QToolButton *>()) {
            if (!b->isVisible() || b->window()!=&w) continue;
            const QRect area(b->mapTo(&w,QPoint()),b->size());
            if (!w.rect().contains(area)) {
                qWarning()<<language<<name<<b->objectName()<<b->toolTip()<<"off screen"<<area;
                return false;
            }
        }
        return true;
    };
    QSettings().setValue("uiSize",18);
    trigger("theme");
    w.resize(600,440);
    if (!checkMenus("large")) return 11;
    trigger("toolbar");
    trigger("replace");
    if (!check("small")) return 7;
    w.resize(w.minimumSize());
    if (!check("minimum",w.minimumSize())) return 17;
    for (const auto *key : {"query","replacement"}) {
        const auto *field=w.findChild<QWidget *>(key);
        if (!field || !field->isVisible() || field->width()<104) return 18;
    }
    w.findChild<QToolButton *>("closeSearch")->click();
    trigger("files");
    if (!check("minimum-files",w.minimumSize())) return 19;
    w.resize(600,440);
    if (!check("files")) return 8;
    trigger("assistant");
    if (!check("assistant")) return 9;
    w.resize(w.minimumSize());
    if (!check("minimum-assistant",w.minimumSize())) return 20;
    w.resize(600,440);
    if (w.font().pixelSize()!=18 || w.findChild<QToolButton *>("filesSection")->font().pixelSize()!=18) {
        qWarning()<<language<<"UI size mismatch"<<w.font().pixelSize()<<w.findChild<QToolButton *>("filesSection")->font().pixelSize();
        return 10;
    }
#ifdef INKK_PDF_PREVIEW
    const auto schedule=sandbox.filePath("test.pdf");
    if (!samples::pdf(schedule) || !w.openPath(schedule)) return 14;
    auto *preview=w.findChild<MarkdownPreview *>();
    QElapsedTimer timer;
    timer.start();
    while (preview->loadingFile() && timer.elapsed()<15000) {
        app.processEvents();
        QThread::msleep(5);
    }
    if (preview->fileContent().pages!=2 || !check("pdf")) return 15;
    w.resize(w.minimumSize());
    // PDF rendering remeasures the image after the resize debounce.
    timer.restart();
    while (preview->horizontalScrollBar()->maximum()>0 && timer.elapsed()<1500) {
        app.processEvents();
        QThread::msleep(5);
    }
    if (preview->horizontalScrollBar()->maximum()>0) return 22;
    if (!check("minimum-pdf",w.minimumSize())) return 21;
    w.resize(600,440);
    for (auto name:{"openExternal","fileZoom"}) {
        auto *button=w.findChild<QToolButton *>(name);
        const bool icon=button && !button->icon().isNull() && button->toolButtonStyle()==Qt::ToolButtonIconOnly;
        if (!button || !button->isVisible() || (icon ? button->width()<button->iconSize().width()+4 ||
            button->toolTip().isEmpty() || button->accessibleName().isEmpty()
            : button->width()<button->fontMetrics().horizontalAdvance(button->text()))) {
            qWarning()<<language<<name<<"preview control clipped";
            return 16;
        }
    }
    trigger("close");
#endif
    // The two save labels have different lengths in each language. Exercise
    // the real dialogs, including the label change when only some are checked.
    auto checkSave=[&](bool several) {
        bool ok=false;
        QTimer::singleShot(40,&w,[&]{
            auto *box=w.findChild<Dialog *>("saveChanges");
            if (!box) {
                if (auto *other=QApplication::activeModalWidget()) other->close();
                return;
            }
            auto *text=box->findChild<QTextEdit *>("dialogText");
            auto *select=box->findChild<QListWidget *>("changedNotes");
            const auto screen=box->screen()->availableGeometry();
            // Without fonts the headless platform can give every Latin glyph
            // a full em. Allow scrolling only on a sub-minimum test display.
            ok=text && (!text->verticalScrollBar()->maximum() || screen.height()<440)
                && box->height()<=screen.height()
                && box->width()<=screen.width() && bool(select)==several;
            auto buttonsFit=[&]{
                auto *primary=box->findChild<QPushButton *>("dialogPrimary");
                auto *cancel=box->findChild<QPushButton *>("dialogCancel");
                auto *discard=box->findChild<QPushButton *>("dialogDiscard");
                if (!primary || !cancel || !discard || !primary->isDefault()) return false;
                for (auto *b : {primary,cancel,discard}) {
                    if (!box->rect().adjusted(16,16,-16,-16).contains(b->geometry()) ||
                        b->width()<b->fontMetrics().horizontalAdvance(b->text())+8) {
                        qWarning()<<language<<b->text()<<b->geometry()<<b->sizeHint();
                        return false;
                    }
                }
                auto before=[](const QWidget *a,const QWidget *b) {
                    return a->geometry().right()<b->geometry().left() ||
                        a->geometry().bottom()<b->geometry().top();
                };
                return before(discard,cancel) && before(cancel,primary)
                    && !discard->geometry().intersects(primary->geometry());
            };
            ok=buttonsFit() && ok;
            if (select && ok) {
                const auto before=box->findChild<QPushButton *>("dialogPrimary")->geometry();
                select->item(0)->setCheckState(Qt::Unchecked);
                app.processEvents();
                ok=buttonsFit() && ok && before==box->findChild<QPushButton *>("dialogPrimary")->geometry();
            }
            if (!ok) qWarning()<<language<<several<<box->size()<<screen<<"save prompt layout"
                <<box->minimumSize()<<box->minimumSizeHint()<<box->sizeHint()
                <<(text ? text->verticalScrollBar()->maximum() : -1);
            if (gallery) box->grab().save("gallery/large-save"+QString(several?"-all-":"-")+language+".png");
            box->reject();
        });
        if (several) w.close();
        else trigger("close");
        return ok;
    };
    trigger("new");
    editor->insertPlainText("A");
    if (!checkSave(false)) return 12;
    for (int i=0;i<6;++i) {
        trigger("new");
        editor->insertPlainText("B");
    }
    if (!checkSave(true)) return 13;
    return 0;
}
