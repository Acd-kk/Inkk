#include "app/language.h"
#include "app/mainwindow.h"
#include "integrations/desktop.h"
#include "integrations/traymenu.h"
#include "ui/appearance.h"
#include "ui/dialog.h"
#include "ui/sidebarsurface.h"
#include "testdesktop.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFontDatabase>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyleOptionComboBox>
#include <QSystemTrayIcon>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextEdit>
#include <QtTest/qtestspontaneevent.h>
#include <QToolButton>
#include <QWheelEvent>
#include <QWindow>
#include <functional>

using namespace inkk;

class SettingsTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir sandbox;
    std::unique_ptr<MainWindow> window;
    QString language;
    void open(int page,const std::function<void(Dialog *)> &inspect)
    {
        auto *action=window->findChild<QAction *>(page<0?"action.export.png":"action.preferences");
        QVERIFY(action);
        bool visited=false;
        QTimer::singleShot(30,window.get(),[&] {
            auto *box=qobject_cast<Dialog *>(QApplication::activeModalWidget());
            if (!box) {
                if (auto *dialog=window->findChild<Dialog *>()) dialog->reject();
                return;
            }
            if (page>=0) box->findChild<QListWidget *>("settingsPages")->setCurrentRow(page);
            QCoreApplication::processEvents();
            visited=true;
            inspect(box);
            if (auto *popup=QApplication::activePopupWidget()) popup->close();
            if (box->isVisible()) box->reject();
        });
        action->trigger();
        QVERIFY(visited);
    }

    static void wheel(QWidget *widget)
    {
        const QPoint p=widget->rect().center();
        QWheelEvent event(p,widget->mapToGlobal(p),QPoint(),QPoint(0,-120),Qt::NoButton,
                          Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(widget,&event);
    }

    void picture(QWidget *widget, const QString &name,QWidget *popup=nullptr)
    {
        if (!qEnvironmentVariableIsSet("INKK_DUMP_SAMPLES")) return;
        QDir().mkpath("gallery");
        QCoreApplication::processEvents();
        const auto suffix=language=="zh_CN" ? QString() : "-"+language;
        auto shot=widget->grab();
        if (popup) {
            QPainter painter(&shot);
            painter.drawPixmap(widget->mapFromGlobal(popup->mapToGlobal(QPoint())),popup->grab());
        }
        QVERIFY(shot.save("gallery/"+qEnvironmentVariable("INKK_SHOT_PREFIX")+name+suffix+".png"));
    }

private slots:
    void initTestCase()
    {
        QVERIFY(sandbox.isValid());
        qApp->setOrganizationName("InkkTests");
        qApp->setApplicationName("Preferences");
        qApp->setProperty("inkkDemo",true);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,sandbox.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,sandbox.path());
        installInterfaceStyle();
        language=qEnvironmentVariable("INKK_TEST_LANG","zh_CN");
        QVERIFY(installLanguage(*qApp,language));
    }

    void init()
    {
        qApp->setFont(interfaceFont());
        QSettings settings;
        settings.clear();
        settings.setValue("language",language);
        settings.setValue("font",17);
        settings.setValue("uiSize",14);
        settings.setValue("leading",172);
        settings.setValue("width",710);
        if (QFontDatabase::families().contains("Algerian")) settings.setValue("codeFont","Algerian");
        window=std::make_unique<MainWindow>();
        window->resize(1140,820);
        window->show();
        window->activateWindow();
        QTRY_VERIFY(window->isActiveWindow());
    }

    void cleanup() { window.reset(); }

    void editorPage()
    {
        open(2,[&](Dialog *box) {
            auto *font=box->findChild<QComboBox *>("font.bodyFont");
            QVERIFY(font && font->isVisible());
            picture(box,"editor-settings");
            auto *pages=box->findChild<QListWidget *>("settingsPages");
            for (auto [i,key] : {std::pair{0,"appearance-settings"}, {1,"general-settings"},{3,"keyboard-settings"}}) {
                pages->setCurrentRow(i);
                picture(box,key);
            }
            pages->setCurrentRow(0);
            box->findChild<QPushButton *>("appearanceMode1")->click();
            pages->setCurrentRow(2);
            picture(box,"editor-settings-dark");
            auto *sample=box->findChild<QWidget *>("typeSample");
            const auto colors=box->property("menuPalette").value<QPalette>();
            const auto image=sample->grab().toImage();
            const auto paper=image.pixelColor(12,image.height()/2);
            QCOMPARE(paper.rgb(),colors.button().color().rgb());
            QVERIFY(paper.lightness()<colors.text().color().lightness());
            font->showPopup();
            auto *fontList=QApplication::activePopupWidget();
            QVERIFY(fontList);
            picture(fontList,"font-menu-dark");
            font->hidePopup();
            pages->setCurrentRow(3);
            auto *record=box->findChild<QKeySequenceEdit *>("key.newWindow");
            QTest::mouseClick(record,Qt::LeftButton);
            picture(box,"shortcut-active-dark");
            QTest::keyClick(record,Qt::Key_Escape);
            QVERIFY(box->isVisible());
            auto *choice=box->findChild<QComboBox *>("option.language");
            pages->setCurrentRow(0);
            const int lang=choice->currentIndex();
            wheel(choice);
            QCOMPARE(choice->currentIndex(),lang);
            choice->showPopup();
            QTRY_VERIFY(choice->view()->isVisible());
            picture(choice->view()->window(),"language-menu-dark");
            const auto arrow=choice->mapTo(box,QPoint(choice->width()-12,choice->height()/2));
            QVERIFY(!choice->view()->window()->geometry().contains(box->mapToGlobal(arrow)));
            QTest::mouseClick(box->windowHandle(),Qt::LeftButton,Qt::NoModifier,arrow);
            QTRY_VERIFY_WITH_TIMEOUT(!QApplication::activePopupWidget(),350);
            QCOMPARE(choice->currentIndex(),lang);
        });
    }

    void previewBeforeSaving()
    {
        auto *actual=window->findChild<QWidget *>("sidebar");
        QVERIFY(actual && actual->isVisible());
        const auto edge=[&]{return actual->grab(QRect(0,0,3,actual->height())).toImage();};
        const auto original=edge();
        const auto choose=[&](Dialog *box){
            auto *background=box->findChild<QWidget *>("scenePreview");
            auto *plain=box->findChild<QPushButton *>("sidebarScene0");
            auto *mountains=box->findChild<QPushButton *>("sidebarScene1");
            auto *pages=box->findChild<QListWidget *>("settingsPages");
            QVERIFY(background && plain && mountains && pages);
            QVERIFY(mountains->isChecked());
            const auto rect=QRect(20,background->height()-48,60,30);
            const auto before=background->grab(rect).toImage();
            plain->click();
            QVERIFY(plain->isChecked());
            QVERIFY(background->grab(rect).toImage()!=before);
            pages->setCurrentRow(2);
            auto *indent=box->findChild<QCheckBox *>("option.indentParagraphs");
            auto *sample=box->findChild<QWidget *>("typeSample");
            QVERIFY(indent && sample && !indent->isChecked());
            QCoreApplication::processEvents();
            const auto body=sample->grab().toImage();
            indent->click();
            QVERIFY(sample->grab().toImage()!=body);
        };
        open(0,[&](Dialog *box){
            choose(box);
            box->findChild<QPushButton *>("dialogCancel")->click();
        });
        QVERIFY(!QSettings().contains("sidebarScene"));
        QVERIFY(!QSettings().value("indentParagraphs").toBool());
        QCOMPARE(edge(),original);
        open(0,[&](Dialog *box){
            choose(box);
            box->findChild<QPushButton *>("dialogPrimary")->click();
        });
        QCOMPARE(QSettings().value("sidebarScene").toInt(),int(SidebarSurface::Plain));
        QVERIFY(QSettings().value("indentParagraphs").toBool());
        QVERIFY(edge()!=original);
    }

    void adjustTypography()
    {
        open(2,[&](Dialog *box) {
            auto *font=box->findChild<QComboBox *>("font.bodyFont");
            auto *size=box->findChild<QSpinBox *>("number.font");
            auto *smaller=box->findChild<QToolButton *>("decrease.font");
            auto *larger=box->findChild<QToolButton *>("increase.font");
            auto *sample=box->findChild<QWidget *>("typeSample");
            auto *line=box->findChild<QSpinBox *>("number.leading");
            auto *slider=box->findChild<QSlider *>("slider.leading");
            auto *limit=box->findChild<QSpinBox *>("number.width");
            auto *width=box->findChild<QSlider *>("slider.width");
            QVERIFY(font && size && smaller && larger && sample && line && slider && limit && width);
            QCOMPARE(size->height(),font->height());
            QCOMPARE(size->width(),limit->width());
            QCOMPARE(line->value(),172);
            QCOMPARE(slider->value(),172);
            QCOMPARE(width->value(),710);
            const auto before=sample->grab().toImage();
            QTest::mouseClick(larger,Qt::LeftButton);
            QCOMPARE(size->value(),18);
            QVERIFY(sample->grab().toImage()!=before);
            QTest::mouseClick(smaller,Qt::LeftButton);
            QCOMPARE(size->value(),17);
            size->setValue(36);
            QVERIFY(!larger->isEnabled() && smaller->isEnabled());
            size->setValue(12);
            QVERIFY(!smaller->isEnabled() && larger->isEnabled());
            QTest::keyClick(size,Qt::Key_Up);
            QCOMPARE(size->value(),13);
            size->setFocus();
            size->selectAll();
            QTest::keyClicks(size,"20");
            QCOMPARE(size->value(),20);
            slider->setFocus();
            const int chosen=font->currentIndex();
            for (auto *target : QList<QWidget *>{size,slider,font}) {
                target->setFocus();
                wheel(target);
            }
            QCOMPARE(size->value(),20);
            QCOMPARE(slider->value(),172);
            QCOMPARE(font->currentIndex(),chosen);
            QTest::mouseClick(slider,Qt::LeftButton,Qt::NoModifier,QPoint(slider->width()*3/4,slider->height()/2));
            QVERIFY2(slider->value()>=200 && slider->value()<212,
                     qPrintable(QString("75% click gave %1 at width %2").arg(slider->value()).arg(slider->width())));
            QCOMPARE(line->value(),slider->value());
            line->setValue(189);
            QCOMPARE(slider->value(),189);
            limit->setValue(791);
            QCOMPARE(width->value(),791);
            QTest::keyClick(width,Qt::Key_Right);
            QCOMPARE(limit->value(),801);
            auto *pairs=box->findChild<QCheckBox *>("option.pairs");
            QVERIFY(pairs->isChecked());
            QTest::mouseClick(pairs,Qt::LeftButton,Qt::NoModifier,QPoint(pairs->width()-12,pairs->height()/2));
            QVERIFY(!pairs->isChecked());
            auto *reset=box->findChild<QPushButton *>("resetTypography");
            reset->click();
            QVERIFY(!reset->isEnabled());
            QVERIFY(!pairs->isChecked());
            QCOMPARE(size->value(),WritingStyle::DefaultSize);
            QCOMPARE(line->value(),WritingStyle::DefaultLeading);
            QCOMPARE(limit->value(),WritingStyle{}.width);
            QCOMPARE(box->findChild<QComboBox *>("font.codeFont")->currentIndex(),0);
            box->findChild<QPushButton *>("dialogCancel")->click();
        });
        QCOMPARE(QSettings().value("font").toInt(),17);
        QCOMPARE(QSettings().value("leading").toInt(),172);
        QCOMPARE(QSettings().value("width").toInt(),710);
        QVERIFY(!QSettings().contains("pairs"));
        open(2,[](Dialog *box) {
            box->findChild<QSpinBox *>("number.leading")->setValue(176);
            auto *size=box->findChild<QSpinBox *>("number.font");
            size->setFocus();
            size->selectAll();
            QTest::keyClicks(size,"19");
            QTest::mouseClick(box->findChild<QPushButton *>("dialogPrimary"),Qt::LeftButton);
        });
        QCOMPARE(QSettings().value("font").toInt(),19);
        QCOMPARE(QSettings().value("leading").toInt(),176);
    }

    void fontSearch()
    {
        open(2,[&](Dialog *box) {
            auto *font=box->findChild<QComboBox *>("font.bodyFont");
            QVERIFY(font);
            auto *code=box->findChild<QComboBox *>("font.codeFont");
            if (QFontDatabase::families().contains("Consolas"))
                QVERIFY(QFontDatabase::isFixedPitch(code->itemData(1).toString()));
            const QString name=font->findText("Consolas")>=0 ? "Consolas" : "Inkk Mock Font";
            if (font->findText(name)<0) font->addItem(name,name);
            QTest::mouseClick(font,Qt::LeftButton);
            QTRY_VERIFY(QApplication::activePopupWidget());
            auto *popup=QApplication::activePopupWidget();
            QCOMPARE(popup->objectName(),"fontMenu");
            auto *filter=popup->findChild<QLineEdit *>("fontSearch");
            auto *list=popup->findChild<QListView *>("fontOptions");
            QVERIFY(filter && list);
            picture(popup,"font-menu");
            const auto originalHeight=popup->height();
            filter->setText("no such face 000");
            QCOMPARE(list->model()->rowCount(),1);
            QVERIFY(popup->height()<originalHeight);
            QVERIFY(!list->model()->index(0,0).flags().testFlag(Qt::ItemIsEnabled));
            QTest::keyClick(filter,Qt::Key_Return);
            QVERIFY(popup->isVisible());
            QTest::keyClick(filter,Qt::Key_Escape);
            QTRY_VERIFY(!QApplication::activePopupWidget());
            QCOMPARE(font->currentIndex(),0);
            font->showPopup();
            popup=QApplication::activePopupWidget();
            QVERIFY(popup);
            QTest::mouseClick(popup,Qt::LeftButton,Qt::NoModifier,QPoint(-14,-14));
            QTRY_VERIFY_WITH_TIMEOUT(!QApplication::activePopupWidget(),500);
            QCOMPARE(font->currentIndex(),0);
            QTest::keyClick(font,Qt::Key_C);
            QTRY_VERIFY(QApplication::activePopupWidget());
            popup=QApplication::activePopupWidget();
            filter=popup->findChild<QLineEdit *>("fontSearch");
            QCOMPARE(filter->text().toLower(),"c");
            filter->setText(name.toLower());
            QTest::keyClick(filter,Qt::Key_Return);
            QTRY_VERIFY(!QApplication::activePopupWidget());
            QCOMPARE(font->currentData().toString(),name);
            font->showPopup();
            popup=QApplication::activePopupWidget();
            QVERIFY(popup);
            list=popup->findChild<QListView *>("fontOptions");
            QCOMPARE(list->currentIndex().data().toString(),name);
            filter=popup->findChild<QLineEdit *>("fontSearch");
            QTest::keyClick(filter,Qt::Key_Down);
            QCOMPARE(list->currentIndex().row(),(font->currentIndex()+1)%list->model()->rowCount());
            list->scrollToTop();
            QTest::mouseClick(list->viewport(),Qt::LeftButton,Qt::NoModifier,
                              list->visualRect(list->model()->index(0,0)).center());
            QTRY_VERIFY(!QApplication::activePopupWidget());
            QCOMPARE(font->currentIndex(),0);
            code->showPopup();
            popup=QApplication::activePopupWidget();
            QVERIFY(popup);
            popup->findChild<QListView *>("fontOptions")->scrollToTop();
            picture(popup,"code-font-menu");
            code->hidePopup();
            QTRY_VERIFY(!QApplication::activePopupWidget());
        });
    }

    void fontKeyboardNavigation()
    {
        open(2,[&](Dialog *box) {
            auto *font=box->findChild<QComboBox *>("font.bodyFont");
            for (int i=0;i<18;++i) {
                const auto name="Inkk Mock-"+QString::number(i);
                font->addItem(name,name);
            }
            font->addItem("Inkk Mock","Inkk Mock");
            QSignalSpy activated(font,&QComboBox::activated);
            font->showPopup();
            QTRY_VERIFY(QApplication::activePopupWidget());
            auto *popup=QApplication::activePopupWidget();
            auto *filter=popup->findChild<QLineEdit *>("fontSearch");
            auto *list=popup->findChild<QListView *>("fontOptions");
            QVERIFY(filter && list);
            filter->setText("inkk_mock");
            QCOMPARE(list->model()->rowCount(),19);
            QCOMPARE(list->currentIndex().data().toString(),"Inkk Mock");
            QTest::keyClick(filter,Qt::Key_PageUp);
            QVERIFY(list->currentIndex().row()<18);
            QTest::keyClick(filter,Qt::Key_PageDown);
            QCOMPARE(list->currentIndex().row(),18);
            filter->setText("INKKMOCK1");
            QCOMPARE(list->currentIndex().data().toString(),"Inkk Mock-1");
            QTest::keyClick(filter,Qt::Key_Return);
            QTRY_VERIFY(!QApplication::activePopupWidget());
            QCOMPARE(font->currentData().toString(),"Inkk Mock-1");
            QCOMPARE(activated.count(),1);
            font->showPopup();
            QTRY_VERIFY(QApplication::activePopupWidget());
            filter=QApplication::activePopupWidget()->findChild<QLineEdit *>("fontSearch");
            filter->setText("inkk mock-17");
            QTest::keyClick(filter,Qt::Key_Escape);
            QVERIFY(!QApplication::activePopupWidget());
            QCOMPARE(activated.count(),1);
            QCOMPARE(font->currentData().toString(),"Inkk Mock-1");
        });
    }

    void fontToggle()
    {
        open(2,[&](Dialog *box) {
            auto *font=box->findChild<QComboBox *>("font.uiFont");
            QVERIFY(font);
            const auto original=font->currentData();
            auto press=[&] {
                QTest::mouseClick(font,Qt::LeftButton,Qt::NoModifier,QPoint(font->width()-14,font->height()/2));
                QCoreApplication::processEvents();
            };
            press();
            auto *popup=QApplication::activePopupWidget();
            QVERIFY(popup);
            constexpr int s=Dialog::Shadow;
            const QRect panel=popup->geometry().adjusted(s,s,-s,-s);
            picture(box,"font-picker",popup);
            QVERIFY(panel.width()<=304);
            QVERIFY(panel.height()<=19+6*qMax(28,font->fontMetrics().height()+6));
            QVERIFY(font->screen()->availableGeometry().contains(panel));
            QVERIFY(!panel.intersects(QRect(font->mapToGlobal(QPoint()),font->size())));
            press();
            QTRY_VERIFY_WITH_TIMEOUT(!QApplication::activePopupWidget(),350);
            press();
            popup=QApplication::activePopupWidget();
            QVERIFY(popup);
            auto *close=popup->findChild<QToolButton *>("closeFontMenu");
            QVERIFY(close && close->isVisible());
            QTest::mouseClick(close,Qt::LeftButton);
            QTRY_VERIFY_WITH_TIMEOUT(!QApplication::activePopupWidget(),350);
            press();
            popup=QApplication::activePopupWidget();
            QVERIFY(popup);
            QTest::keyClick(popup->findChild<QLineEdit *>("fontSearch"),Qt::Key_F4);
            QTRY_VERIFY_WITH_TIMEOUT(!QApplication::activePopupWidget(),350);
            press();
            popup=QApplication::activePopupWidget();
            QVERIFY(popup);
            const QPoint at=popup->mapFromGlobal(font->mapToGlobal(font->rect().center()));
            QTest::mouseClick(popup->windowHandle(),Qt::LeftButton,Qt::NoModifier,at);
            QCoreApplication::processEvents();
            QTRY_VERIFY_WITH_TIMEOUT(!QApplication::activePopupWidget(),350);
            const auto arrow=font->mapTo(box,QPoint(font->width()-13,font->height()/2));
            QTest::mouseClick(box->windowHandle(),Qt::LeftButton,Qt::NoModifier,arrow);
            QTRY_VERIFY_WITH_TIMEOUT(QApplication::activePopupWidget(),350);
            QTest::mouseClick(box->windowHandle(),Qt::LeftButton,Qt::NoModifier,arrow);
            QTRY_VERIFY_WITH_TIMEOUT(!QApplication::activePopupWidget(),350);
            QTest::mouseDClick(box->windowHandle(),Qt::LeftButton,Qt::NoModifier,arrow,12);
            QTRY_VERIFY_WITH_TIMEOUT(!QApplication::activePopupWidget(),350);
            auto *body=box->findChild<QComboBox *>("font.bodyFont");
            body->showPopup();
            QTRY_VERIFY(QApplication::activePopupWidget());
            QCOMPARE(QApplication::activePopupWidget()->windowTitle(),body->accessibleName());
            QTest::mouseClick(box->windowHandle(),Qt::LeftButton,Qt::NoModifier,arrow);
            QTRY_VERIFY_WITH_TIMEOUT(QApplication::activePopupWidget(),350);
            QCOMPARE(QApplication::activePopupWidget()->windowTitle(),font->accessibleName());
            QTest::mouseClick(box->windowHandle(),Qt::LeftButton,Qt::NoModifier,arrow);
            QTRY_VERIFY_WITH_TIMEOUT(!QApplication::activePopupWidget(),350);
            QCOMPARE(font->currentData(),original);
            QVERIFY(box->isVisible());
        });
    }

    void fontPopupNearScreenEdge()
    {
        open(2,[&](Dialog *box) {
            auto *font=box->findChild<QComboBox *>("font.codeFont");
            // The offscreen platform can start without a single system font.
            while (font->count()<6) font->addItem("Test family "+QString::number(font->count()));
            const auto work=box->screen()->availableGeometry();
            box->resize(500,400);
            QCoreApplication::processEvents();
            auto *stack=box->findChild<QStackedWidget *>("preferencesStack");
            auto *scroll=qobject_cast<QScrollArea *>(stack->currentWidget());
            scroll->ensureWidgetVisible(font,0,0);
            const auto edge=font->mapTo(box,font->rect().bottomRight());
            box->move(work.bottomRight()-edge-QPoint(8,20));
            QCoreApplication::processEvents();
            font->showPopup();
            auto *popup=QApplication::activePopupWidget();
            QVERIFY(popup);
            constexpr int s=Dialog::Shadow;
            const auto surface=popup->geometry().adjusted(s,s,-s,-s);
            QVERIFY(work.contains(surface));
            QVERIFY(surface.bottom()<font->mapToGlobal(QPoint()).y());
            auto *search=popup->findChild<QLineEdit *>("fontSearch");
            const auto pos=search->mapToGlobal(QPoint());
            search->setText("unknown-font-z987");
            QCoreApplication::processEvents();
            QVERIFY(popup->height()<surface.height()+2*s);
            QVERIFY((pos-search->mapToGlobal(QPoint())).manhattanLength()<=2);
            QTest::keyClick(search,Qt::Key_Up,Qt::AltModifier);
            QTRY_VERIFY_WITH_TIMEOUT(!QApplication::activePopupWidget(),350);
        });
    }

    void shortcutCancel()
    {
        open(3,[&](Dialog *box) {
            auto *record=box->findChild<QKeySequenceEdit *>("key.newWindow");
            auto *cancel=box->findChild<QToolButton *>("cancelKey.newWindow");
            QVERIFY(record && cancel);
            const auto original=record->keySequence();
            QCOMPARE(original,QKeySequence("Ctrl+Shift+N"));
            QTest::mouseClick(record,Qt::LeftButton);
            QVERIFY(record->hasFocus());
            picture(box,"shortcut-active");
            picture(record,"shortcut-binding");
            QVERIFY(!record->findChild<QLineEdit *>()->isVisible());
            QVERIFY(cancel->isVisible());
            QTest::keyClick(record,Qt::Key_Control);
            QVERIFY(record->hasFocus());
            QCOMPARE(record->keySequence(),original);
            QTest::keyClick(record,Qt::Key_Escape);
            QCOMPARE(record->keySequence(),original);
            QVERIFY(!record->hasFocus());
            QVERIFY(!cancel->isVisible());
            QTest::mouseClick(record,Qt::LeftButton);
            QVERIFY(record->hasFocus());
            QTest::mouseClick(record,Qt::LeftButton);
            QVERIFY(!record->hasFocus());
            QTest::mouseClick(record,Qt::LeftButton);
            QTest::mouseClick(cancel,Qt::LeftButton);
            QVERIFY(!record->hasFocus());
            QTest::mouseClick(record,Qt::LeftButton);
            // The header starts the native system move loop. Exercise a
            // real empty area in the footer through the window instead.
            QTest::mouseClick(box->windowHandle(),Qt::LeftButton,Qt::NoModifier,QPoint(60,box->height()-45));
            QVERIFY(!record->hasFocus());
            const QPoint right=record->mapTo(box,QPoint(record->width()-58,record->height()/2));
            QTest::mouseClick(box->windowHandle(),Qt::LeftButton,Qt::NoModifier,right);
            QVERIFY(record->hasFocus());
            QTest::keyClick(box->windowHandle(),Qt::Key_Escape);
            QVERIFY(!record->hasFocus());
            QCOMPARE(record->keySequence(),original);
            auto *table=box->findChild<QTableWidget *>("shortcutTable");
            auto *filter=box->findChild<QLineEdit *>("keyFilter");
            filter->setText(original.toString());
            QCoreApplication::processEvents();
            QTest::mouseClick(record,Qt::LeftButton);
            QVERIFY(record->hasFocus());
            QTest::mouseClick(table->viewport(),Qt::LeftButton,Qt::NoModifier,
                              QPoint(10,table->viewport()->height()-10));
            QVERIFY(!record->hasFocus());
            QCOMPARE(record->keySequence(),original);
            QVERIFY(box->isVisible());
        });
    }

    void traySize()
    {
        auto *tray=window->findChild<QSystemTrayIcon *>();
        QVERIFY(tray && tray->contextMenu());
        auto *menu=tray->contextMenu();
        menu->ensurePolished();
        menu->popup(window->mapToGlobal(QPoint(390,270)));
        QTRY_VERIFY(menu->isVisible());
        picture(menu,"tray-menu");
        int label=0;
        for (auto *action:menu->actions())
            label=qMax(label,menu->fontMetrics().horizontalAdvance(action->text()));
        QVERIFY(menu->width()<=qMax(120,label+62));
        QVERIFY(menu->height()<=qMax(115,3*menu->fontMetrics().height()+56));
        QVERIFY(!menu->activeAction());
        QVERIFY(!menu->geometry().contains(QCursor::pos()));
        QTest::keyClick(menu,Qt::Key_Escape);
        QVERIFY(!menu->isVisible());
        menu->popup(window->mapToGlobal(QPoint(390,270)));
        QTest::mouseClick(menu,Qt::LeftButton,Qt::NoModifier,QPoint(3,12));
        QVERIFY(!menu->isVisible());
        auto *desktop=window->findChild<Desktop *>();
        QVERIFY(desktop);
        QSignalSpy spy(desktop,&Desktop::newRequested);
        menu->popup(window->mapToGlobal(QPoint(390,270)));
        QTest::mouseClick(menu,Qt::LeftButton,Qt::NoModifier,menu->actionGeometry(menu->actions().at(1)).center());
        QCOMPARE(spy.count(),1);
        QVERIFY(!menu->isVisible());
    }

    void trayPosition()
    {
        const QSize menu(116,112);
        const QRect screen(-1920,40,1920,1040);
        for (const auto &icon : {QRect(-60,1090,28,28),QRect(-70,10,28,28),
                                 QRect(-1950,940,28,28),QRect(2,940,28,28),
                                 QRect(-30,1050,28,28),QRect(-1910,55,28,28)}) {
            const QRect result(trayMenuPosition(screen,icon,{},menu),menu);
            QVERIFY(screen.contains(result));
            QVERIFY(!result.intersects(icon));
        }
        for (const auto &panel : {QRect(-220,860,210,200),QRect(-1910,50,210,200),
                                  QRect(-1850,870,1810,180),QRect(-1040,440,200,180)}) {
            const QRect icon(panel.bottomRight()-QPoint(55,45),QSize(28,28));
            const QRect result(trayMenuPosition(screen,icon,panel,menu),menu);
            QVERIFY(screen.contains(result));
            QVERIFY(!result.intersects(panel));
        }
    }

    void trayWithHiddenWindow()
    {
        auto *tray=window->findChild<QSystemTrayIcon *>();
        auto *menu=tray->contextMenu();
        auto *doc=window->findChild<QTextEdit *>("editor");
        QVERIFY(doc);
        doc->insertPlainText("Unsaved note");
        window->findChild<QAction *>("action.theme")->trigger();
        const auto where=window->mapToGlobal(QPoint(200,300));
        window->hide();
        menu->popup(where);
        QTRY_VERIFY(menu->isVisible());
        picture(menu,"tray-menu-dark");
        QTest::mouseClick(menu,Qt::LeftButton,Qt::NoModifier,menu->actionGeometry(menu->actions().first()).center());
        QTRY_VERIFY(window->isVisible());
        QVERIFY(!menu->isVisible());
        window->hide();
        menu->popup(where);
        bool prompted=false;
        QTimer::singleShot(40,window.get(),[&] {
            if (auto *box=qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                prompted=box->objectName()=="saveChanges" && box->isVisible();
                box->reject();
            }
        });
        QTest::mouseClick(menu,Qt::LeftButton,Qt::NoModifier,menu->actionGeometry(menu->actions().last()).center());
        QVERIFY(prompted);
        QVERIFY(!menu->isVisible());
        QVERIFY(doc->toPlainText().contains("Unsaved note"));
    }

    void trayShellPanel()
    {
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName()!="windows") return;
        // This process runs on TestDesktop. Exercise both Windows shell
        // window types without opening or moving the user's notification area.
        const auto *monitor=window->screen();
        const auto origin=monitor->geometry().topLeft();
        const auto scale=monitor->devicePixelRatio();
        const QRect expected(origin+QPoint(90,70),QSize(220,160));
        const QPoint pos=origin+(expected.topLeft()-origin)*scale;
        const auto size=expected.size()*scale;
        for (const auto *name : {L"TopLevelWindowForOverflowXamlIsland",L"NotifyIconOverflowWindow"}) {
            WNDCLASSW type{};
            type.hInstance=GetModuleHandleW(nullptr);
            type.lpfnWndProc=DefWindowProcW;
            type.lpszClassName=name;
            QVERIFY(RegisterClassW(&type));
            const auto unregister=qScopeGuard([&]{UnregisterClassW(name,type.hInstance);});
            HWND native=CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,name,L"",WS_POPUP,
                                        pos.x(),pos.y(),size.width(),size.height(),nullptr,nullptr,
                                        type.hInstance,nullptr);
            QVERIFY(native);
            const auto closePanel=qScopeGuard([&]{DestroyWindow(native);});
            QVERIFY(platform::trayOverflow(window->screen(),expected.center()).isEmpty());
            ShowWindow(native,SW_SHOWNOACTIVATE);
            const auto panel=platform::trayOverflow(window->screen(),expected.center());
            QVERIFY((panel.topLeft()-expected.topLeft()).manhattanLength()<=2);
            QVERIFY((panel.bottomRight()-expected.bottomRight()).manhattanLength()<=2);
            QVERIFY(platform::trayOverflow(window->screen(),origin+QPoint(10,10)).isEmpty());
            auto *tray=window->findChild<QSystemTrayIcon *>();
            const QSize menu=tray->contextMenu()->sizeHint();
            const QRect icon(expected.bottomRight()-QPoint(50,35),QSize(20,20));
            const QRect placed(trayMenuPosition(monitor->availableGeometry(),icon,panel,menu),menu);
            QVERIFY(!placed.intersects(panel));
            QVERIFY(monitor->availableGeometry().contains(placed));
        }
#endif
    }

    void scrollingOverFields()
    {
        open(2,[&](Dialog *box) {
            box->resize(606,480);
            QTest::qWait(25);
            auto *stack=box->findChild<QStackedWidget *>("preferencesStack");
            auto *area=qobject_cast<QScrollArea *>(stack->currentWidget());
            auto *scroll=area->verticalScrollBar();
            QTRY_VERIFY(scroll->maximum()>0);
            const auto font=box->findChild<QComboBox *>("font.uiFont")->currentIndex();
            for (const auto *name : {"font.uiFont","number.uiSize","slider.leading"}) {
                auto *target=box->findChild<QWidget *>(name);
                QVERIFY(target);
                area->ensureWidgetVisible(target,0,0);
                const auto before=scroll->value();
                const auto global=target->mapToGlobal(target->rect().center());
                auto *handle=box->windowHandle();
                auto *hit=box->childAt(box->mapFromGlobal(global));
                QVERIFY(hit==target || target->isAncestorOf(hit));
                QWheelEvent event(handle->mapFromGlobal(global),global,QPoint(),QPoint(0,-120),
                                  Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
                // A non-spontaneous sendEvent stops at the child widget.
                // Dispatch at the window so the actual spin box line edit is hit.
                QSpontaneKeyEvent::setSpontaneous(&event);
                qApp->notify(handle,&event);
                QVERIFY2(scroll->value()>before,name);
            }
            QCOMPARE(box->findChild<QComboBox *>("font.uiFont")->currentIndex(),font);
            QCOMPARE(box->findChild<QSpinBox *>("number.uiSize")->value(),14);
            QCOMPARE(box->findChild<QSpinBox *>("number.leading")->value(),172);
        });
    }

    void responsiveLayout()
    {
        open(2,[&](Dialog *box) {
            auto *pages=box->findChild<QListWidget *>("settingsPages");
            auto *stack=box->findChild<QStackedWidget *>("preferencesStack");
            auto *font=box->findChild<QComboBox *>("font.bodyFont");
            auto *size=box->findChild<QSpinBox *>("number.font");
            QVERIFY(pages && stack && font && size);
            for (auto sz : {QSize(464,380),QSize(584,450),QSize(740,520),QSize(856,714)}) {
                box->resize(sz);
                QCoreApplication::processEvents();
                QCoreApplication::processEvents();
                if (sz.width()==464) picture(box,"editor-settings-narrow");
                if (sz.width()==584) picture(box,"editor-settings-medium");
                auto *area=qobject_cast<QScrollArea *>(stack->currentWidget());
                QVERIFY(area);
                QCOMPARE(area->horizontalScrollBar()->maximum(),0);
                QCOMPARE(pages->flow(),sz.width()<=584 ? QListView::LeftToRight : QListView::TopToBottom);
                for (int i=0;i<pages->count();++i)
                    QVERIFY(pages->viewport()->rect().contains(pages->visualItemRect(pages->item(i)).center()));
                const auto right=size->mapTo(area->widget(),size->rect().topRight());
                QVERIFY(right.x()<area->viewport()->width());
                QVERIFY(font->width()>=72);
                QVERIFY(font->mapTo(area->widget(),font->rect().topRight()).x()<right.x()-size->width());
                QVERIFY(box->rect().contains(box->findChild<QPushButton *>("dialogPrimary")->mapTo(box,QPoint())));
            }
        });
    }

    void largeInterface()
    {
        QSettings().setValue("uiSize",18);
        QSettings().setValue("bodyFont","Missing Face 27");
        window->findChild<QAction *>("action.theme")->trigger();
        open(2,[&](Dialog *box) {
            auto *pages=box->findChild<QListWidget *>("settingsPages");
            auto *stack=box->findChild<QStackedWidget *>("preferencesStack");
            auto *font=box->findChild<QComboBox *>("font.bodyFont");
            auto *size=box->findChild<QSpinBox *>("number.uiSize");
            QCOMPARE(font->currentData().toString(),"Missing Face 27");
            QCOMPARE(size->value(),18);
            QVERIFY(!box->findChild<QToolButton *>("increase.uiSize")->isEnabled());
            QVERIFY(font->height()>=font->fontMetrics().height()+8);
            picture(box,"editor-settings-large");
            pages->setCurrentRow(0);
            picture(box,"appearance-settings-large");
            // Return to the narrow layout after the navigation rail has expanded.
            for (auto sz : {QSize(464,450),QSize(660,520),QSize(740,600),QSize(856,714),QSize(464,450)}) {
                box->resize(sz);
                for (int i : {0,1,2,3}) {
                    pages->setCurrentRow(i);
                    QCoreApplication::processEvents();
                    QCoreApplication::processEvents();
                    if (sz.width()==464) picture(box,"narrow-large-"+QString::number(i));
                    QCOMPARE(box->width(),sz.width());
                    if (auto *area=qobject_cast<QScrollArea *>(stack->currentWidget())) {
                        const auto max=area->horizontalScrollBar()->maximum();
                        QVERIFY2(!max,qPrintable(QString("page %1 at %2, clipped by %3").arg(i).arg(sz.width()).arg(max)));
                        if (auto *choice=area->findChild<QComboBox *>("option.language")) {
                            QStyleOptionComboBox option;
                            option.initFrom(choice);
                            const auto field=choice->style()->subControlRect(QStyle::CC_ComboBox,&option,
                                                                             QStyle::SC_ComboBoxEditField,choice);
                            for (int n=0;n<choice->count();++n) {
                                const auto label=choice->itemText(n);
                                QVERIFY2(choice->fontMetrics().horizontalAdvance(label)<=field.width()-4,
                                         qPrintable(QString("%1 at %2 px, field width %3").arg(label).arg(sz.width()).arg(field.width())));
                            }
                        }
                        for (auto *check : area->findChildren<QCheckBox *>()) {
                            const int required=check->heightForWidth(check->width());
                            QVERIFY2(check->height()>=required,
                                     qPrintable(QString("%1 at %2 px, %3 x %4 needs height %5")
                                         .arg(check->text()).arg(sz.width()).arg(check->width()).arg(check->height()).arg(required)));
                        }
                    }
                    for (int j=0;j<pages->count();++j)
                        QVERIFY(pages->viewport()->rect().contains(pages->visualItemRect(pages->item(j)).center()));
                }
            }
            box->findChild<QPushButton *>("dialogPrimary")->click();
        });
        QCOMPARE(QSettings().value("bodyFont").toString(),"Missing Face 27");
    }

    void shortcutActions()
    {
        auto *action=window->findChild<QAction *>("action.new");
        const auto initial=action->shortcut();
        open(3,[&](Dialog *box) {
            auto *table=box->findChild<QTableWidget *>("shortcutTable");
            auto *recorder=box->findChild<QKeySequenceEdit *>("key.new");
            auto *remove=box->findChild<QToolButton *>("clearKey.new");
            auto *input=box->findChild<QLineEdit *>("keyFilter");
            auto *reset=box->findChild<QPushButton *>("resetShortcuts");
            QVERIFY(table && recorder && remove && input && reset);
            const auto row=table->rowHeight(0);
            QVERIFY(row>0);
            if (table->viewport()->height()>=8*row)
                QVERIFY(table->viewport()->height()%row<table->fontMetrics().height());
            input->setText("No matching action 99");
            QVERIFY(!table->isVisible());
            input->setText(initial.toString());
            QVERIFY(table->isVisible() && !table->isRowHidden(0));
            input->clear();
            QCoreApplication::processEvents();
            QTest::mouseClick(recorder,Qt::LeftButton);
            QTRY_VERIFY(recorder->hasFocus());
            QVERIFY(remove->isVisible());
            picture(box,"keyboard-settings-editing");
            QTest::mouseClick(remove,Qt::LeftButton);
            QVERIFY(recorder->keySequence().isEmpty());
            QVERIFY(!remove->isVisible());
            reset->click();
            QCOMPARE(recorder->keySequence(),initial);
            QTest::mouseClick(table->viewport(),Qt::LeftButton,Qt::NoModifier,
                              table->visualItemRect(table->item(0,0)).center());
            QTRY_VERIFY(recorder->hasFocus());
            const auto name=table->visualItemRect(table->item(0,0)).center();
            QTest::mouseClick(table->viewport(),Qt::LeftButton,Qt::NoModifier,name);
            QVERIFY(!recorder->hasFocus());
            QTest::mouseClick(table->viewport(),Qt::LeftButton,Qt::NoModifier,name);
            QVERIFY(recorder->hasFocus());
            QTest::keyClick(recorder,Qt::Key_Backspace);
            QVERIFY(recorder->keySequence().isEmpty());
            QVERIFY(!recorder->hasFocus());
            QTest::mouseClick(recorder,Qt::LeftButton);
            QTest::keyClick(recorder,Qt::Key_F6,Qt::ControlModifier|Qt::AltModifier);
            QCOMPARE(recorder->keySequence(),QKeySequence("Ctrl+Alt+F6"));
            QVERIFY(!recorder->hasFocus());
            QCOMPARE(action->shortcut(),initial);
            box->findChild<QPushButton *>("dialogPrimary")->click();
        });
        QCOMPARE(action->shortcut(),QKeySequence("Ctrl+Alt+F6"));
        QCOMPARE(QSettings().value("keys/new").toString(),"Ctrl+Alt+F6");
        open(3,[&](Dialog *box) {
            box->findChild<QPushButton *>("resetShortcuts")->click();
            auto *recorder=box->findChild<QKeySequenceEdit *>("key.new");
            QCOMPARE(recorder->keySequence(),initial);
            box->findChild<QPushButton *>("dialogCancel")->click();
        });
        QCOMPARE(action->shortcut(),QKeySequence("Ctrl+Alt+F6"));
    }

    void shortcutFilterAndRestore()
    {
        const auto original=window->findChild<QAction *>("action.new")->shortcut();
        open(3,[&](Dialog *box) {
            auto *table=box->findChild<QTableWidget *>("shortcutTable");
            auto *filter=box->findChild<QLineEdit *>("keyFilter");
            auto *first=box->findChild<QKeySequenceEdit *>("key.new");
            auto *second=box->findChild<QKeySequenceEdit *>("key.newWindow");
            auto *restore=box->findChild<QToolButton *>("resetKey.new");
            auto *all=box->findChild<QPushButton *>("resetShortcuts");
            auto *message=box->findChild<QLabel *>("dialogError");
            QVERIFY(table && filter && first && second && restore && all && message);
            QVERIFY(!all->isEnabled() && !restore->isVisible());
            filter->setFocus();
            filter->setText("No command matches this input 123");
            QTest::keyClick(filter,Qt::Key_Return);
            QVERIFY(box->isVisible() && filter->hasFocus());
            QTest::keyClick(filter,Qt::Key_Escape);
            QVERIFY(box->isVisible() && filter->text().isEmpty());
            filter->setText("Ctrl + Shift + N");
            QTest::keyClick(filter,Qt::Key_Down);
            QCOMPARE(table->currentRow(),1);
            QTest::keyClick(filter,Qt::Key_Return);
            QVERIFY(second->hasFocus());
            QTest::keyClick(second,Qt::Key_Escape);
            QVERIFY(!second->hasFocus() && filter->hasFocus());
            filter->clear();

            second->setKeySequence(QKeySequence("Ctrl+Alt+F6"));
            first->setKeySequence(second->keySequence());
            QVERIFY(message->isVisible() && !message->text().isEmpty());
            QVERIFY(all->isEnabled() && restore->isVisible());
            box->findChild<QPushButton *>("dialogPrimary")->click();
            QVERIFY(box->isVisible());
            QVERIFY(!table->isRowHidden(0) && !table->isRowHidden(1));
            QCOMPARE(filter->text(),first->keySequence().toString(QKeySequence::NativeText));
            QTest::mouseClick(restore,Qt::LeftButton);
            QCOMPARE(first->keySequence(),original);
            QVERIFY(!restore->isVisible() && !message->isVisible());
            QCOMPARE(second->keySequence(),QKeySequence("Ctrl+Alt+F6"));
            QTRY_VERIFY(table->isRowHidden(0));
            QVERIFY(!table->isRowHidden(1));
            QCOMPARE(table->currentRow(),1);
            all->click();
            QCOMPARE(second->keySequence(),QKeySequence("Ctrl+Shift+N"));
            QVERIFY(!all->isEnabled());
            QVERIFY(!box->findChild<QToolButton *>("resetKey.newWindow")->isVisible());
        });
        QCOMPARE(window->findChild<QAction *>("action.new")->shortcut(),original);
    }

    void shortcutFilterTracksRecordAndClear()
    {
        open(3,[&](Dialog *box) {
            auto *table=box->findChild<QTableWidget *>("shortcutTable");
            auto *filter=box->findChild<QLineEdit *>("keyFilter");
            auto *record=box->findChild<QKeySequenceEdit *>("key.newWindow");
            QVERIFY(table && filter && record);
            filter->setFocus();
            filter->setText(record->keySequence().toString());
            QTest::keyClick(filter,Qt::Key_Return);
            QVERIFY(record->hasFocus());
            QTest::keyClick(record,Qt::Key_F6,Qt::ControlModifier|Qt::AltModifier);
            QCOMPARE(record->keySequence(),QKeySequence("Ctrl+Alt+F6"));
            QTRY_VERIFY(table->isRowHidden(1));
            QVERIFY(filter->hasFocus());
            QTest::keyClick(filter,Qt::Key_Return);
            QVERIFY(filter->hasFocus() && !record->hasFocus());

            filter->setText(record->keySequence().toString());
            QVERIFY(!table->isRowHidden(1));
            QTest::keyClick(filter,Qt::Key_Return);
            QVERIFY(record->hasFocus());
            QTest::keyClick(record,Qt::Key_Backspace);
            QTRY_VERIFY(table->isRowHidden(1));
            QVERIFY(record->keySequence().isEmpty());
            QVERIFY(filter->hasFocus());
        });
    }

    void darkExportControls()
    {
        window->findChild<QAction *>("action.theme")->trigger();
        open(-1,[&](Dialog *box) {
            const auto ink=box->property("iconColor").value<QColor>();
            const auto paper=box->property("menuPalette").value<QPalette>().base().color();
            QVERIFY(ink.lightness()>paper.lightness()+80);
            for (auto *name : {"increase.exportWidth","decrease.exportWidth"}) {
                auto *button=box->findChild<QToolButton *>(name);
                QVERIFY(button && button->isVisible());
                const auto image=button->icon().pixmap(32,32).toImage();
                QColor stroke(Qt::transparent);
                for (int y=0;y<image.height();++y)
                    for (int x=0;x<image.width();++x)
                        if (image.pixelColor(x,y).alpha()>stroke.alpha()) stroke=image.pixelColor(x,y);
                QVERIFY(stroke.alpha()>150);
                QVERIFY2(qAbs(stroke.lightness()-ink.lightness())<10,name);
            }
            picture(box,"export-png-dark");
        });
    }

    void imageWidth()
    {
        open(-1,[&](Dialog *box) {
            auto *width=box->findChild<QSpinBox *>();
            QVERIFY(width && width->isVisible());
            QCOMPARE(width->value(),1080);
            picture(box,"export-png");
            auto *slider=box->findChild<QSlider *>("slider.exportWidth");
            auto *type=box->findChild<QComboBox *>("exportFormat");
            QVERIFY(slider && type);
            type->showPopup();
            QTRY_VERIFY(type->view()->isVisible());
            picture(type->view()->window(),"export-format-menu");
            const auto at=type->mapTo(box,type->rect().center());
            QVERIFY(!type->view()->window()->geometry().contains(box->mapToGlobal(at)));
            QTest::mouseClick(box->windowHandle(),Qt::LeftButton,Qt::NoModifier,at);
            QTRY_VERIFY_WITH_TIMEOUT(!QApplication::activePopupWidget(),350);
            QCOMPARE(type->currentData().toString(),"png");
            slider->setValue(1280);
            QCOMPARE(width->value(),1280);
            QTest::mouseClick(box->findChild<QToolButton *>("decrease.exportWidth"),Qt::LeftButton);
            QCOMPARE(slider->value(),1240);
            type->setCurrentIndex(type->findData("pdf"));
            QVERIFY(!width->isVisible() && !slider->isVisible());
            picture(box,"export-pdf");
            type->setCurrentIndex(type->findData("png"));
            QVERIFY(width->isVisible() && slider->isVisible());
            QCOMPARE(width->value(),1240);
        });
    }
};

int main(int argc,char **argv)
{
#ifdef Q_OS_WIN
    TestDesktop desktop;
    if (!desktop.isolated) qputenv("QT_QPA_PLATFORM","offscreen");
#endif
    QApplication app(argc,argv);
    SettingsTest suite;
    return QTest::qExec(&suite,argc,argv);
}
#include "settings_test.moc"
