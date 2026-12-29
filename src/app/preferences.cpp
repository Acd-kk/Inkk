#include "mainwindow.h"
#include "shortcutsettings.h"
#include "typographysettings.h"
#include "ui/formcontrols.h"
#include "integrations/desktop.h"
#include "ui/appearance.h"
#include "ui/dialog.h"

#include <QButtonGroup>
#include <QPainterPath>
#include <QGridLayout>
#include <QApplication>
#include <QCheckBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QSystemTrayIcon>
#include <utility>

namespace inkk {
namespace {

// The same four destinations form a sidebar or a row of centered tabs.
class PageLabel final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override
    {
        const auto *list=qobject_cast<const QListWidget *>(option.widget);
        if (!list || list->flow()==QListView::TopToBottom)
            return QStyledItemDelegate::paint(p,option,index);
        auto item=option;
        initStyleOption(&item,index);
        const auto icon=item.icon;
        const auto label=item.text;
        item.icon={};
        item.text.clear();
        p->save();
        list->style()->drawControl(QStyle::CE_ItemViewItem,&item,p,list);
        const auto colors=list->window()->property("menuPalette").value<QPalette>();
        const bool selected=option.state.testFlag(QStyle::State_Selected);
        p->setPen(selected ? colors.link().color() : colors.text().color());
        p->setFont(item.font);
        const int w=p->fontMetrics().horizontalAdvance(label);
        const int space=icon.isNull() ? 0 : label.isEmpty() ? 17 : 23;
        const int x=item.rect.x()+(item.rect.width()-w-space)/2;
        if (!icon.isNull()) icon.paint(p,x,item.rect.y()+(item.rect.height()-17)/2,17,17);
        p->drawText(QRect(x+space,item.rect.y(),w+2,item.rect.height()),Qt::AlignLeft|Qt::AlignVCenter,label);
        p->restore();
    }
};

class SettingsBody final : public QWidget
{
    Theme previewColors{};
public:
    QListWidget *navigation=new QListWidget;
    QStackedWidget *pages=new QStackedWidget;
    SidebarSurface *background=new SidebarSurface("scenePreview",previewColors,SidebarSurface::Preview);

    SettingsBody()
    {
        layout=new QHBoxLayout(this);
        layout->setContentsMargins(0,0,0,0);
        navigation->setObjectName("settingsPages");
        navigation->setItemDelegate(new PageLabel(navigation));
        navigation->setSpacing(2);
        navigation->viewport()->setCursor(Qt::PointingHandCursor);
        navigation->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        navigation->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        navigation->setWrapping(false);
        navigation->setIconSize({17,17});
        pages->setObjectName("preferencesStack");
        auto *rail=new QVBoxLayout(background);
        background->track(navigation);
        rail->setContentsMargins(0,0,0,0);
        rail->addWidget(navigation);
        layout->addWidget(background);
        layout->addWidget(pages,1);
        connect(navigation,&QListWidget::currentRowChanged,pages,&QStackedWidget::setCurrentIndex);
    }

    // Let the sidebar collapse before the top tabs take over.
    QSize minimumSizeHint() const override { return {320,140}; }
    const Theme &currentTheme() const { return previewColors; }

    void updateNavigation(const Theme &theme)
    {
        previewColors=theme;
        background->update();
        color=theme.ink;
        arrange();
    }
protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        arrange();
    }
private:
    QBoxLayout *layout;
    QColor color;
    void arrange()
    {
        if (!navigation->count() || !color.isValid()) return;
        const bool compact=width()<648 || height()<216;
        const int cell=(width()-14)/navigation->count()-5;
        const QList<Glyph> glyphs{Glyph::Sun,Glyph::Settings,Glyph::Edit,Glyph::Command};
        int labelWidth=0;
        for (int i=0;i<navigation->count();++i) {
            auto *item=navigation->item(i);
            if (!item->data(Qt::AccessibleTextRole).isValid()) item->setData(Qt::AccessibleTextRole,item->text());
            labelWidth=qMax(labelWidth,fontMetrics().horizontalAdvance(item->data(Qt::AccessibleTextRole).toString()));
        }
        const bool iconsOnly=compact && cell<labelWidth+12;
        const bool textOnly=compact && !iconsOnly && cell<labelWidth+36;
        const int rail=qBound(140,labelWidth+62,188);
        layout->setDirection(compact ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        layout->setSpacing(compact ? 10 : 24);
        navigation->setFlow(compact ? QListView::LeftToRight : QListView::TopToBottom);
        background->setMinimumSize(compact ? QSize(0,52) : QSize(rail,0));
        background->setMaximumSize(compact ? QSize(QWIDGETSIZE_MAX,52) : QSize(rail,QWIDGETSIZE_MAX));
        for (int i=0;i<navigation->count();++i) {
            auto *item=navigation->item(i);
            const auto text=item->data(Qt::AccessibleTextRole).toString();
            item->setText(iconsOnly?QString():text);
            item->setToolTip(iconsOnly?text:QString());
            item->setIcon(textOnly ? QIcon() : icon(glyphs.at(i),color,17));
            item->setSizeHint(compact ? QSize(cell,36) : QSize(0,38));
        }
    }
};

// Let QFormLayout wrap the label first. Only stack the buttons when the
// complete row still cannot fit across the scroll area's viewport.
class SettingsPage final : public QScrollArea
{
public:
    SettingsPage()
    {
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto *content=new QWidget;
        form=new QFormLayout(content);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setHorizontalSpacing(20);
        form->setVerticalSpacing(9);
        form->setLabelAlignment(Qt::AlignLeft|Qt::AlignVCenter);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setContentsMargins(2,3,12,6);
        setWidget(content);
    }

    QBoxLayout *addButtons(const QString &label,int spacing)
    {
        auto *buttons=new QHBoxLayout;
        buttons->setSpacing(spacing);
        // WrapLongRows keeps the column spacing even below the label.
        buttonRows.append({buttons,label.isEmpty() ? 0 : form->horizontalSpacing()});
        if (label.isEmpty()) form->addRow(buttons);
        else form->addRow(label,buttons);
        return buttons;
    }
    QFormLayout *form;

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        const auto margins=form->contentsMargins();
        const int space=viewport()->width()-margins.left()-margins.right();
        // A wrapped label may otherwise give its field less than its minimum width.
        bool wrap=false;
        for (int row=0;row<form->rowCount();++row) {
            const auto *label=form->itemAt(row,QFormLayout::LabelRole);
            const auto *field=form->itemAt(row,QFormLayout::FieldRole);
            if (label && field && field->widget() &&
                label->sizeHint().width()+form->horizontalSpacing()+field->minimumSize().width()>space) {
                wrap=true;
                break;
            }
        }
        const auto policy=wrap ? QFormLayout::WrapAllRows : QFormLayout::WrapLongRows;
        if (form->rowWrapPolicy()!=policy) form->setRowWrapPolicy(policy);
        for (const auto &[buttons,labelGap] : std::as_const(buttonRows)) {
            int required=labelGap+(buttons->count()-1)*buttons->spacing();
            for (int i=0;i<buttons->count();++i)
                required+=buttons->itemAt(i)->minimumSize().width();
            const auto direction=required>space ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
            if (buttons->direction()!=direction) {
                buttons->setDirection(direction);
                form->activate();
            }
        }
        QScrollArea::resizeEvent(event);
    }
private:
    QList<std::pair<QBoxLayout *,int>> buttonRows;
};

class WritingOptions final : public QWidget
{
public:
    WritingOptions() : grid(new QGridLayout(this))
    {
        grid->setSizeConstraint(QLayout::SetMinimumSize);
        grid->setContentsMargins(0,0,0,0);
        grid->setHorizontalSpacing(30);
        grid->setVerticalSpacing(4);
    }
    void addRow(PreferenceSwitch *option)
    {
        options.append(option);
        grid->addWidget(option,options.size()-1,0);
    }
protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        int required=0;
        for (auto *option : std::as_const(options))
            required=qMax(required,option->sizeHint().width());
        const int next=width()>=2*required+grid->horizontalSpacing() ? 2 : 1;
        if (next!=columns) {
            columns=next;
            for (int i=0;i<options.size();++i) {
                grid->removeWidget(options.at(i));
                grid->addWidget(options.at(i),i/columns,i%columns);
            }
            grid->setColumnStretch(0,1);
            grid->setColumnStretch(1,columns==2 ? 1 : 0);
        }
        // QFormLayout can compress nested height-for-width rows on Qt 6.4.
        const int cellWidth=(width()-(columns-1)*grid->horizontalSpacing())/columns;
        for (auto *option : std::as_const(options))
            option->setMinimumHeight(option->heightForWidth(cellWidth));
    }
private:
    QList<PreferenceSwitch *> options;
    QGridLayout *grid;
    int columns=1;
};

class ThemeButton final : public QAbstractButton
{
public:
    ThemeButton(int id,const QString &title): light(themeFor(false,id)),dark(themeFor(true,id))
    {
        setText(title);
        setAccessibleName(title);
        setToolTip(title);
        setObjectName("theme."+QString::number(id));
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setMinimumWidth(90);
    }
    QSize sizeHint() const override { return {134,qMax(74,fontMetrics().height()+52)}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto &t=window()->property("dark").toBool() ? dark : light;
        const bool selected=isChecked();
        const auto edge=selected || hasFocus() ? t.accent
            : t.mix(t.paper,t.ink,underMouse() ? .34 : .15);
        const QRectF outer=QRectF(rect()).adjusted(1.5,1.5,-1.5,-1.5);
        p.setPen(QPen(edge,selected ? 1.7 : 1));
        p.setBrush(t.mix(t.paper,t.accent,selected ? .075 : underMouse() ? .04 : .01));
        p.drawRoundedRect(outer,9,9);

        // A small cloth-bound notebook uses the actual accent, paper and ink
        // of the current appearance. Omit it before shortening a theme name.
        const bool book=width()>=qMax(138,fontMetrics().horizontalAdvance(text())+104);
        const int left=book ? 66 : 13;
        const int cy=height()/2;
        if (book) {
            const QRectF cover(14,cy-23,37,46);
            const auto cloth=t.mix(t.accent,t.paper,t.dark ? .18 : .09);
            p.setPen(Qt::NoPen);
            p.setBrush(t.mix(cloth,t.ink,.22));
            p.drawRoundedRect(cover.translated(0,2),4,4);
            p.setBrush(t.paper);
            p.drawRoundedRect(cover.adjusted(1,2,-1,1),3,3);
            QLinearGradient weave(cover.topLeft(),cover.topRight());
            weave.setColorAt(0,t.mix(cloth,Qt::black,.21));
            weave.setColorAt(.09,t.mix(cloth,Qt::white,.21));
            weave.setColorAt(.14,t.mix(cloth,Qt::black,.18));
            weave.setColorAt(.2,t.mix(cloth,Qt::white,.05));
            weave.setColorAt(1,cloth);
            p.setBrush(weave);
            p.drawRoundedRect(cover.adjusted(0,0,0,-1.8),4,4);
            p.setBrush(t.mix(cloth,t.paper,.76));
            p.drawRoundedRect(cover.adjusted(11,10,-6,-26),1,1);
            p.setBrush(t.mix(cloth,t.paper,.45));
            p.drawRoundedRect(cover.adjusted(11,22,-13,-22),1,1);
        }

        const int room=width()-left-(selected ? 33 : 11);
        p.setPen(t.title);
        p.setFont(font());
        p.drawText(QRect(left,cy-24,room,27),Qt::AlignVCenter|Qt::AlignLeft,
                   fontMetrics().elidedText(text(),Qt::ElideRight,room));
        int x=left+7;
        for (const auto &color:{t.accent,t.ink,t.tint,t.paper}) {
            p.setPen(QPen(t.mix(color,t.ink,.15),1));
            p.setBrush(color);
            p.drawEllipse(QPointF(x,cy+15),6.,6.);
            x+=18;
        }
        if (selected) {
            p.setPen(QPen(t.accent,1.9,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.translate(width()-20,cy-10);
            p.drawPolyline(QPolygonF{{-5,0},{-1.5,3.5},{5,-4}});
        }
    }
private:
    Theme light,dark;
};

} // namespace

void MainWindow::preferences(int page)
{
    Dialog box(this,tr("设置"));
    box.setObjectName("preferences");
    auto *layout = box.column();
    layout->setSpacing(14);
    auto *body=new SettingsBody;
    layout->addWidget(body,1);
    auto *list=body->navigation;
    list->setAccessibleName(tr("设置"));
    auto *pages=body->pages;
    auto add = [&](QString name) {
        auto *item = new QListWidgetItem(name,list);
        item->setSizeHint({0,40});
        auto *area = new SettingsPage;
        pages->addWidget(area);
        return area;
    };
    auto section = [&](QFormLayout *layout, QString text) {
        auto *title = new QLabel(text);
        title->setObjectName("settingsTitle");
        title->setWordWrap(true);
        if (layout->rowCount()) title->setContentsMargins(0,8,0,2);
        layout->addRow(title);
    };
    QHash<QString,QCheckBox *> checks;
    auto check = [&](auto *form, QString key, QString title,bool enabled=false){
        auto *box = new PreferenceSwitch(title);
        box->setObjectName("option."+key);
        box->setChecked(settings.value(key,enabled).toBool());
        form->addRow(box);
        checks.insert(key,box);
    };
    auto *appearancePage=add(tr("外观"));
    auto *appearance=appearancePage->form;
    section(appearance,tr("外观"));
    auto *language=new ChoiceField;
    language->setObjectName("option.language");
    language->addItem("简体中文","zh_CN");
    language->addItem("繁體中文","zh_TW");
    language->addItem("English","en");
    language->addItem("日本語","ja");
    language->addItem("한국어","ko");
    language->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    language->setCurrentIndex(qMax(0,language->findData(settings.value("language","zh_CN"))));
    auto *languageLabel=new QLabel(tr("界面语言"));
    languageLabel->setWordWrap(true);
    languageLabel->setBuddy(language);
    appearance->addRow(languageLabel,language);
    const int originalLanguage=language->currentIndex();
    auto *restart=new QLabel(tr("重启 Inkk 后应用新语言。"));
    restart->setObjectName("status");
    restart->setWordWrap(true);
    appearance->addRow(restart);
    appearance->setRowVisible(restart,false);
    connect(language,&QComboBox::currentIndexChanged,&box,[=](int index){
        appearance->setRowVisible(restart,index!=originalLanguage);
    });
    auto *mode=new QButtonGroup(&box);
    auto *modeRow=appearancePage->addButtons(tr("明暗模式"),6);
    const QStringList labels{tr("浅色"),tr("深色"),tr("跟随系统")};
    const int selected=settings.value("followSystem").toBool()?2:int(dark);
    for (int i=0;i<labels.size();++i) {
        auto *b=new QPushButton(labels[i]);
        b->setObjectName("appearanceMode"+QString::number(i));
        b->setProperty("settingChoice",true);
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setAutoDefault(false);
        b->setChecked(i==selected);
        mode->addButton(b,i);
        modeRow->addWidget(b,1);
    }
    auto *sceneRow=appearancePage->addButtons(tr("侧栏背景"),6);
    section(appearance,tr("配色"));
    auto *family=new QButtonGroup(&box);
    family->setObjectName("themeFamily");
    const auto names=families();
    auto *grid=new QGridLayout;
    constexpr int columns=3;
    grid->setSpacing(8);
    for (int i=0;i<names.size();++i) {
        auto *b=new ThemeButton(i,names[i]);
        b->setChecked(i==qBound(0,settings.value("family",DefaultFamily).toInt(),int(names.size())-1));
        family->addButton(b,i);
        const int order=i==DefaultFamily ? 0 : i+1;
        grid->addWidget(b,order/columns,order%columns);
    }
    appearance->addRow(grid);
    auto *custom = new QLineEdit(settings.value("themeFile").toString());
    custom->setClearButtonEnabled(true);
    custom->setPlaceholderText(tr("留空时使用上方的配色"));
    auto *browse = new QPushButton(tr("选择…"));
    connect(browse,&QPushButton::clicked,&box,[&]{
        const auto file = QFileDialog::getOpenFileName(&box,tr("自定义主题"),{},tr("主题文件 (*.toml)"));
        if (!file.isEmpty()) custom->setText(file);
    });
    auto *customRow = new QHBoxLayout;
    customRow->addWidget(custom,1);
    customRow->addWidget(browse);
    customRow->setSpacing(8);
    appearance->addRow(tr("自定义主题"),customRow);
    auto *scene=new QButtonGroup(&box);
    const int defaultScene=custom->text().isEmpty() ? SidebarSurface::Mountains : SidebarSurface::Plain;
    int selectedScene=qBound(0,settings.value("sidebarScene",defaultScene).toInt(),2);
    auto sample=settings.value("sidebarSample").value<QImage>();
    const QStringList scenes{tr("纯色"),tr("远山"),tr("图片…")};
    for (int i=0;i<scenes.size();++i) {
        auto *button=new QPushButton(scenes[i]);
        button->setObjectName("sidebarScene"+QString::number(i));
        button->setProperty("settingChoice",true);
        button->setIconSize({24,18});
        button->setAutoDefault(false);
        button->setCheckable(true);
        button->setChecked(selectedScene==i);
        button->setCursor(Qt::PointingHandCursor);
        scene->addButton(button,i);
        sceneRow->addWidget(button,1);
    }
    auto *photo=scene->button(SidebarSurface::Photo);
    photo->setToolTip(tr("仅在本机保留模糊色样，不保存原图"));
    const auto updateSwatches=[&] {
        const auto &colors=body->currentTheme();
        scene->button(SidebarSurface::Plain)->setIcon(SidebarSurface::swatch(SidebarSurface::Plain,colors));
        scene->button(SidebarSurface::Mountains)->setIcon(SidebarSurface::swatch(SidebarSurface::Mountains,colors));
        photo->setIcon(sample.isNull() ? inkk::icon(Glyph::Image,colors.ink,18)
                                       : SidebarSurface::swatch(SidebarSurface::Photo,colors,sample));
    };
    body->background->setScene(SidebarSurface::Mode(selectedScene),sample);
    connect(scene,&QButtonGroup::idClicked,&box,[&](int id){
        if (id==SidebarSurface::Photo) {
            const auto path=QFileDialog::getOpenFileName(&box,tr("侧栏背景"),{},
                "PNG, JPEG, WebP, BMP (*.png *.jpg *.jpeg *.webp *.bmp)");
            const auto next=SidebarSurface::sample(path);
            if (next.isNull()) {
                scene->button(selectedScene)->setChecked(true);
                if (!path.isEmpty()) box.setError(tr("无法读取背景图片，请选择其他图片。"));
                return;
            }
            sample=next;
            updateSwatches();
        }
        box.setError({});
        selectedScene=id;
        body->background->setScene(SidebarSurface::Mode(id),sample);
    });
    auto *generalPage=add(tr("常规"));
    auto *general=generalPage->form;
    section(general,tr("文件与启动"));
    check(general,"readExternal",tr("从文件管理器打开时先进入阅读视图"));
    check(general,"reuseTab",tr("单击文件树时复用临时标签页"),true);
    check(general,"overviewOnOpen",tr("空白启动后打开文件夹时显示概览"),true);
    check(general,"restoreSession",tr("启动时重新打开上次的工作区和已保存标签"));
    check(general,"emptyStart",tr("启动时使用空白文档"),true);
    check(general,"autosave",tr("停笔后自动保存已命名的文档"));
    check(general,"hidden",tr("在文件树中显示隐藏文件"));
    auto *info = new QLabel(tr("本地草稿会在编辑时自动保留，正常保存或明确放弃后清除。"));
    info->setObjectName("status");
    info->setWordWrap(true);
    general->addRow(info);
    section(general,tr("可选服务"));
    auto *services=generalPage->addButtons({},8);
    for (auto id : {"assistantConfig","imageHost"}) {
        auto *button = new QPushButton(action[id]->text());
        services->addWidget(button);
        connect(button,&QPushButton::clicked,action[id],&QAction::trigger);
    }
    section(general,tr("桌面集成"));
    check(general,"tray",tr("关闭窗口时收进系统托盘"));
    checks["tray"]->setEnabled(QSystemTrayIcon::isSystemTrayAvailable());
#ifdef Q_OS_WIN
    check(general,"peek",tr("在资源管理器或桌面选中文件，按空格预览"));
    auto *rightClick = new PreferenceSwitch(tr("添加到当前用户的文件夹右键菜单"));
    const bool sandbox=qApp->property("inkkDemo").toBool();
    const bool hadMenu = !sandbox && desktop->shellMenu();
    rightClick->setEnabled(!sandbox);
    rightClick->setChecked(hadMenu);
    general->addRow(rightClick);
    auto *integration = new QLabel(tr("空格预览仅在 Inkk 运行时生效。可选中托盘图标的「退出 Inkk」完整退出。"));
    integration->setObjectName("status");
    integration->setWordWrap(true);
    general->addRow(integration);
#endif

    auto *writing = add(tr("编辑器"))->form;
    auto *options=new WritingOptions;
    check(options,"indentParagraphs",tr("正文首行缩进两字"));
    auto *typography=new TypographySettings(settings,style,checks["indentParagraphs"]);
    writing->addRow(typography);
    section(writing,tr("写作偏好"));
    writing->addRow(options);
    check(options,"pairs",tr("自动补全成对符号"),true);
    check(options,"bubble",tr("选中文字后显示格式浮条"),true);
    check(options,"toolbar",tr("常驻格式工具栏"));
    check(options,"lineNumbers",tr("源码视图显示行号"),true);
    check(options,"progress",tr("显示滚动进度"),false);
    check(options,"sync",tr("分栏时双向同步滚动"),true);
    check(options,"paragraph",tr("仅突出当前段落"));
    check(options,"typewriter",tr("让当前行保持在屏幕中间"));

    auto *item = new QListWidgetItem(tr("快捷键"),list);
    item->setSizeHint({0,40});
    auto *shortcuts=new ShortcutSettings(commands);
    pages->addWidget(shortcuts);
    connect(shortcuts,&ShortcutSettings::changed,&box,[&box] {box.setError({});});
    connect(shortcuts,&ShortcutSettings::conflict,&box,[&](const QString &message) {
        list->setCurrentRow(3);
        box.setError(message);
    });
    auto preview=[&]{
        const bool night=mode->checkedId()==2 ? systemUsesDarkTheme() : mode->checkedId()==1;
        const auto t=themeFor(night,family->checkedId(),custom->text().trimmed());
        applyTheme(&box,t);
        body->updateNavigation(t);
        updateSwatches();
        for (int i=0;i<3;++i) mode->button(i)->setIcon(inkk::icon(i==0 ? Glyph::Sun : i==1 ? Glyph::Moon : Glyph::Panel,
                                                   i==mode->checkedId() ? t.accent : t.ink,16));
    };
    connect(mode,&QButtonGroup::idClicked,&box,preview);
    connect(family,&QButtonGroup::idClicked,&box,[&] {custom->clear();preview();});
    connect(custom,&QLineEdit::editingFinished,&box,preview);
    connect(custom,&QLineEdit::textChanged,&box,[&](const QString &file) {
        if (file.isEmpty() || file.endsWith(".toml",Qt::CaseInsensitive)) preview();
    });
    box.addButton(Dialog::Cancel);
    auto *apply=box.addButton(Dialog::Primary,tr("保存"));
    connect(apply,&QPushButton::clicked,&box,[&] {
        if (shortcuts->validate()) box.accept();
    });
    const int extra=qMax(0,box.font().pixelSize()-14);
    box.resize(qBound(464,width()-16,856+extra*16),qBound(380,height()-16,714+extra*10));
    list->setCurrentRow(page);
    preview();
    if (page == 3) shortcuts->setFocus();
    if (box.exec() != QDialog::Accepted) return;
    settings.setValue("language",language->currentData());
    settings.setValue("family",family->checkedId());
    settings.setValue("themeFile",custom->text().trimmed());
    settings.setValue("sidebarScene",selectedScene);
    if (selectedScene==SidebarSurface::Photo) settings.setValue("sidebarSample",sample);
    else settings.remove("sidebarSample");
    settings.setValue("followSystem",mode->checkedId() == 2);
    settings.setValue("dark",mode->checkedId() == 1);
    for (auto i = checks.cbegin(); i!=checks.cend(); ++i) {
        const auto value = i.value()->isChecked();
        settings.setValue(i.key(),value);
        if (auto *a = action.value(i.key())) a->setChecked(value);
    }
    typography->save(settings);
    shortcuts->save(settings);
    updateAppearance();
    desktop->configure(settings.value("tray").toBool(),settings.value("peek").toBool());
#ifdef Q_OS_WIN
    if (rightClick->isChecked()!=hadMenu && !desktop->setShellMenu(rightClick->isChecked()))
        Dialog::message(this,tr("无法设置右键菜单"),tr("请检查当前用户的注册表权限。"));
#endif
    updateBubble();
    if (settings.value("autosave").toBool()) saveTimer.start();
    else saveTimer.stop();
}
} // namespace inkk
