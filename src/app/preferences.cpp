#include "mainwindow.h"
#include "integrations/desktop.h"
#include "ui/appearance.h"
#include "ui/dialog.h"

#include <QButtonGroup>
#include <QPainterPath>
#include <QCompleter>
#include <QGridLayout>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QSystemTrayIcon>
#include <QTableWidget>

namespace inkk {
namespace {

class ThemeButton final : public QAbstractButton
{
public:
    ThemeButton(int id,const QString &title): light(themeFor(false,id)),dark(themeFor(true,id))
    {
        setText(title);
        setAccessibleName(title);
        setObjectName("theme."+QString::number(id));
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setMinimumWidth(90);
    }
    QSize sizeHint() const override {return {134,126};}

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto paper=palette().color(QPalette::Base);
        const auto ink=palette().color(QPalette::Text);
        const bool selected=isChecked();
        const auto accent=paper.lightnessF()<.48 ? dark.accent : light.accent;
        const QRectF outer=QRectF(rect()).adjusted(1.5,1.5,-1.5,-1.5);
        auto edge=light.mix(paper,ink,underMouse()?.34:.15);
        if (selected || hasFocus()) edge=accent;
        p.setPen(QPen(edge,selected?2:1));
        p.setBrush(selected ? light.mix(paper,accent,.07) : paper);
        p.drawRoundedRect(outer,10,10);
        const auto sample=outer.adjusted(8,8,-8,-36);
        p.save();
        QPainterPath clip;
        clip.addRoundedRect(sample,5,5);
        p.setClipPath(clip);
        for (int i : {0,1}) {
            const auto &t=i?dark:light;
            const qreal w=sample.width()*.5,x=sample.left()+i*w,y=sample.top();
            p.fillRect(QRectF(x,y,w,sample.height()),t.paper);
            const auto left=x+9;
            p.setFont(interfaceFont({},18));
            p.setPen(t.title);
            p.drawText(QRectF(left,y+7,w-15,23),Qt::AlignLeft|Qt::AlignVCenter,"Aa");
            p.setPen(Qt::NoPen);
            p.setBrush(t.accent);
            p.drawRoundedRect(QRectF(left,y+34,(w-14)*.60,4),2,2);
            p.setBrush(t.mix(t.paper,t.ink,.31));
            p.drawRoundedRect(QRectF(left,y+46,w-18,3),1.5,1.5);
            p.drawRoundedRect(QRectF(left,y+54,w-22,3),1.5,1.5);
            p.drawRoundedRect(QRectF(left,y+62,(w-18)*.65,3),1.5,1.5);
        }
        p.restore();
        p.setPen(QPen(light.mix(paper,ink,.11),1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(sample,5,5);
        const auto caption=QRect(13,height()-34,width()-40,27);
        p.setFont(font());
        p.setPen(ink);
        p.drawText(caption,Qt::AlignVCenter|Qt::AlignLeft,fontMetrics().elidedText(text(),Qt::ElideRight,caption.width()));
        p.setPen(Qt::NoPen);
        p.setBrush(selected ? accent : light.mix(paper,ink,.14));
        p.drawEllipse(QPointF(width()-20,height()-20),7,7);
        if (selected) inkk::icon(Glyph::Check,paper,11).paint(&p,width()-26,height()-26,12,12);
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
    auto *row = new QHBoxLayout;
    layout->addLayout(row,1);
    row->setSpacing(18);
    auto *list = new QListWidget;
    list->setObjectName("settingsPages");
    list->setAccessibleName(tr("设置"));
    list->setFixedWidth(width()<870?127:164);
    list->viewport()->setCursor(Qt::PointingHandCursor);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setSpacing(2);
    row->addWidget(list);
    auto *pages = new QStackedWidget;
    row->addWidget(pages,1);
    connect(list,&QListWidget::currentRowChanged,pages,&QStackedWidget::setCurrentIndex);
    auto add = [&](QString name) {
        auto *item = new QListWidgetItem(name,list);
        item->setSizeHint({0,40});
        auto *area = new QScrollArea;
        area->setWidgetResizable(true);
        area->setFrameShape(QFrame::NoFrame);
        auto *content = new QWidget;
        auto *form = new QFormLayout(content);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setHorizontalSpacing(20);
        form->setVerticalSpacing(12);
        form->setContentsMargins(2,5,10,8);
        area->setWidget(content);
        pages->addWidget(area);
        return form;
    };
    auto section = [&](QFormLayout *layout, QString text) {
        auto *title = new QLabel(text);
        auto f = font();
        f.setWeight(QFont::DemiBold);
        f.setPixelSize(16);
        title->setFont(f);
        layout->addRow(title);
    };
    QHash<QString,QCheckBox *> checks;
    auto check = [&](QFormLayout *form, QString key, QString title,bool enabled=false){
        auto *box = new QCheckBox(title);
        box->setObjectName("option."+key);
        box->setChecked(settings.value(key,enabled).toBool());
        form->addRow(box);
        checks.insert(key,box);
    };
    auto *appearance=add(tr("外观"));
    section(appearance,tr("外观"));
    auto *language=new QComboBox;
    language->setObjectName("option.language");
    language->addItem("简体中文","zh_CN");
    language->addItem("繁體中文","zh_TW");
    language->addItem("English","en");
    language->addItem("日本語","ja");
    language->addItem("한국어","ko");
    language->setCurrentIndex(qMax(0,language->findData(settings.value("language","zh_CN"))));
    appearance->addRow(tr("界面语言（重启生效）"),language);
    auto *mode=new QButtonGroup(&box);
    auto *modeRow=new QHBoxLayout;
    modeRow->setSpacing(6);
    const QStringList labels{tr("浅色"),tr("深色"),tr("跟随系统")};
    const int selected=settings.value("followSystem").toBool()?2:int(dark);
    for (int i=0;i<labels.size();++i) {
        auto *b=new QPushButton(labels[i]);
        b->setObjectName("appearanceMode"+QString::number(i));
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setAutoDefault(false);
        b->setChecked(i==selected);
        mode->addButton(b,i);
        modeRow->addWidget(b,1);
    }
    appearance->addRow(tr("明暗模式"),modeRow);
    section(appearance,tr("配色"));
    auto *family=new QButtonGroup(&box);
    family->setObjectName("themeFamily");
    const auto names=families();
    auto *grid=new QGridLayout;
    constexpr int columns=3;
    grid->setSpacing(10);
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
    auto *general=add(tr("常规"));
    section(general,tr("文件与启动"));
    check(general,"readExternal",tr("从文件管理器打开时先进入阅读视图"));
    check(general,"restoreSession",tr("启动时重新打开上次的工作区和已保存标签"));
    check(general,"emptyStart",tr("启动时使用空白文档"),true);
    check(general,"autosave",tr("停笔后自动保存已命名的文档"));
    check(general,"hidden",tr("在文件树中显示隐藏文件"));
    auto *info = new QLabel(tr("本地草稿会在编辑时自动保留，正常保存或明确放弃后清除。"));
    info->setObjectName("status");
    info->setWordWrap(true);
    general->addRow(info);
    section(general,tr("可选服务"));
    auto *services = new QHBoxLayout;
    services->setSpacing(8);
    for (auto id : {"assistantConfig","imageHost"}) {
        auto *button = new QPushButton(action[id]->text());
        services->addWidget(button);
        connect(button,&QPushButton::clicked,action[id],&QAction::trigger);
    }
    general->addRow(services);
    section(general,tr("桌面集成"));
    check(general,"tray",tr("关闭窗口时收进系统托盘"));
    checks["tray"]->setEnabled(QSystemTrayIcon::isSystemTrayAvailable());
#ifdef Q_OS_WIN
    check(general,"peek",tr("在资源管理器或桌面选中文件，按空格预览"));
    auto *rightClick = new QCheckBox(tr("添加到当前用户的文件夹右键菜单"));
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

    auto *writing = add(tr("编辑器"));
    section(writing,tr("字体与排版"));
    QHash<QString,QComboBox *> fonts;
    const auto installed = QFontDatabase::families();
    auto chooseFont = [&](const QString &key,const QString &label) {
        auto *c = new QComboBox;
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->addItem(tr("使用默认字体"),QString());
        for (const auto &s : installed)
            if (!s.startsWith('@')) c->addItem(s,s);
        c->setCurrentIndex(qMax(0,c->findData(settings.value(key).toString())));
        c->setEditable(true);
        c->setObjectName("font."+key);
        c->setInsertPolicy(QComboBox::NoInsert);
        c->completer()->setCompletionMode(QCompleter::PopupCompletion);
        c->completer()->setCaseSensitivity(Qt::CaseInsensitive);
        c->completer()->setFilterMode(Qt::MatchContains);
        writing->addRow(label,c);
        fonts.insert(key,c);
    };
    chooseFont("uiFont",tr("界面字体"));
    chooseFont("bodyFont",tr("正文字体"));
    chooseFont("codeFont",tr("代码字体"));
    QHash<QString,QSpinBox *> numbers;
    auto number = [&](QString key,QString label,int value,int min,int max,QString suffix=" px") {
        auto *spin = new QSpinBox;
        spin->setRange(min,max);
        spin->setSuffix(suffix);
        spin->setValue(value);
        numbers.insert(key,spin);
        writing->addRow(label,spin);
    };
    number("uiSize",tr("界面字号"),settings.value("uiSize",14).toInt(),12,18);
    number("font",tr("正文字号"),style.size,12,36);
    number("leading",tr("行距"),style.leading,120,230," %");
    number("width",tr("栏宽上限"),style.width,480,1400);
    section(writing,tr("写作偏好"));
    check(writing,"pairs",tr("自动补全成对符号"),true);
    check(writing,"bubble",tr("选中文字后显示格式浮条"),true);
    check(writing,"toolbar",tr("常驻格式工具栏"));
    check(writing,"lineNumbers",tr("源码视图显示行号"),true);
    check(writing,"progress",tr("显示滚动进度"),false);
    check(writing,"sync",tr("分栏时双向同步滚动"),true);
    check(writing,"paragraph",tr("仅突出当前段落"));
    check(writing,"typewriter",tr("让当前行保持在屏幕中间"));

    auto *item = new QListWidgetItem(tr("快捷键"),list);
    item->setSizeHint({0,40});
    auto *keyPage = new QWidget;
    auto *column = new QVBoxLayout(keyPage);
    column->setContentsMargins(0,0,0,0);
    auto *filter = new QLineEdit;
    filter->setObjectName("keyFilter");
    filter->setPlaceholderText(tr("搜索操作或快捷键"));
    filter->setClearButtonEnabled(true);
    column->addWidget(filter);
    auto *keys = new QTableWidget(commands.size(),2);
    keys->setHorizontalHeaderLabels({tr("操作"),tr("快捷键")});
    keys->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    keys->verticalHeader()->setVisible(false);
    keys->verticalHeader()->setDefaultSectionSize(40);
    keys->setShowGrid(false);
    keys->setEditTriggers(QAbstractItemView::NoEditTriggers);
    keys->setSelectionMode(QAbstractItemView::NoSelection);
    column->addWidget(keys,1);
    auto *reset = new QPushButton(tr("恢复默认快捷键"));
    column->addWidget(reset,0,Qt::AlignLeft);
    pages->addWidget(keyPage);
    QList<QKeySequenceEdit *> edits;
    for (int i=0;i<commands.size();++i) {
        auto *a = commands[i];
        keys->setItem(i,0,new QTableWidgetItem(a->text()));
        auto *recorder = new QKeySequenceEdit(a->shortcut());
        recorder->setObjectName("key."+a->property("key").toString());
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        recorder->setMaximumSequenceLength(1);
#else
        connect(recorder,&QKeySequenceEdit::keySequenceChanged,recorder,[recorder](const QKeySequence &seq) {
            if (seq.count()>1) recorder->setKeySequence(QKeySequence(seq[0]));
        });
#endif
        recorder->setClearButtonEnabled(true);
        connect(recorder,&QKeySequenceEdit::keySequenceChanged,&box,[&box] { box.setError({}); });
        keys->setCellWidget(i,1,recorder);
        edits.append(recorder);
    }
    connect(filter,&QLineEdit::textChanged,&box,[&](QString query){
        for (int i=0;i<commands.size();++i) {
            const auto seq=edits[i]->keySequence();
            const auto name=commands[i]->text()+" "+seq.toString(QKeySequence::NativeText)+" "+seq.toString();
            keys->setRowHidden(i,!name.contains(query,Qt::CaseInsensitive));
        }
    });
    connect(reset,&QPushButton::clicked,&box,[&] {
        for (int i=0;i<commands.size();++i)
            edits[i]->setKeySequence(QKeySequence(commands[i]->property("default").toString()));
    });
    auto preview=[&]{
        const bool night=mode->checkedId()==2 ? systemUsesDarkTheme() : mode->checkedId()==1;
        const auto t=themeFor(night,family->checkedId(),custom->text().trimmed());
        applyTheme(&box,t);
        const QList<Glyph> indicators{Glyph::Sun,Glyph::Settings,Glyph::Edit,Glyph::Command};
        for (int i=0;i<indicators.size();++i) list->item(i)->setIcon(inkk::icon(indicators[i],t.ink,17));
        for (int i=0;i<3;++i) mode->button(i)->setIcon(inkk::icon(i==0 ? Glyph::Sun : i==1 ? Glyph::Moon : Glyph::Panel,
                                                   i==mode->checkedId() ? t.paper : t.ink,16));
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
        QHash<QString,QString> taken;
        for (int i=0;i<commands.size();++i) {
            const auto key = edits[i]->keySequence().toString();
            if (key.isEmpty()) continue;
            if (taken.contains(key)) {
                list->setCurrentRow(3);
                filter->clear();
                keys->scrollToItem(keys->item(i,0));
                box.setError(tr("%1 同时分配给「%2」和「%3」。").arg(key,taken[key],commands[i]->text()));
                edits[i]->setFocus();
                return;
            }
            taken.insert(key,commands[i]->text());
        }
        box.accept();
    });
    box.resize(qMin(996,width()-16),qMin(772,height()-16));
    list->setCurrentRow(page);
    preview();
    if (page == 3) filter->setFocus();
    if (box.exec() != QDialog::Accepted) return;
    settings.setValue("language",language->currentData());
    settings.setValue("family",family->checkedId());
    settings.setValue("themeFile",custom->text().trimmed());
    settings.setValue("followSystem",mode->checkedId() == 2);
    settings.setValue("dark",mode->checkedId() == 1);
    for (auto i = checks.cbegin(); i!=checks.cend(); ++i) {
        const auto value = i.value()->isChecked();
        settings.setValue(i.key(),value);
        if (auto *a = action.value(i.key())) a->setChecked(value);
    }
    for (auto i = fonts.cbegin(); i!=fonts.cend(); ++i)
        settings.setValue(i.key(),i.value()->currentData());
    for (auto i = numbers.cbegin(); i!=numbers.cend(); ++i)
        settings.setValue(i.key(),i.value()->value());
    for (int i=0;i<commands.size();++i) {
        auto *a = commands[i];
        const auto seq = edits[i]->keySequence();
        if (a->shortcut() == seq) continue;
        a->setShortcut(seq);
        settings.setValue("keys/"+a->property("key").toString(),seq.toString());
    }
    updateAppearance();
    desktop->configure(settings.value("tray").toBool(),settings.value("peek").toBool());
#ifdef Q_OS_WIN
    if (rightClick->isChecked()!=hadMenu && !desktop->setShellMenu(rightClick->isChecked()))
        Dialog::message(this,tr("无法设置右键菜单"),tr("请检查当前用户的注册表权限。"));
#endif
    updateBubble();
    if (settings.value("autosave").toBool()) saveTimer.start();
}
} // namespace inkk
