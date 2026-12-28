#include "fontpicker.h"
#include "appearance.h"
#include "dialog.h"

#include <QFontDatabase>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QStyleOptionComboBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

namespace inkk {
namespace {
class FontRow final : public QStyledItemDelegate
{
public:
    FontRow(bool code,QObject *parent) : QStyledItemDelegate(parent),code(code) {}
    void paint(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override
    {
        const auto colors=option.widget->window()->property("menuPalette").value<QPalette>();
        const QRect row=option.rect.adjusted(0,1,0,-1);
        const bool highlighted=option.state.testFlag(QStyle::State_Selected);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        if (highlighted || option.state.testFlag(QStyle::State_MouseOver)) {
            p->setBrush(highlighted ? colors.highlight() : colors.button());
            p->drawRoundedRect(row,5,5);
        }
        if (index.data(Qt::CheckStateRole).toInt()==Qt::Checked)
            icon(Glyph::Check,colors.link().color(),15).paint(p,8,row.center().y()-7,15,15);
        const int swatch=qBound(66,row.width()/3,93);
        const auto label=row.adjusted(25,0,-swatch-3,0);
        p->setFont(option.font);
        p->setPen(highlighted ? colors.link().color() : colors.text().color());
        p->drawText(label,Qt::AlignLeft|Qt::AlignVCenter,
                    option.fontMetrics.elidedText(index.data().toString(),Qt::ElideRight,label.width()));
        const auto family=index.data(Qt::UserRole+1).toString();
        // Some legacy bitmap faces cannot be rasterized by DirectWrite at
        // the preview size. Keep them searchable without a misleading sample.
        if (index.data(Qt::UserRole).isValid() && (family.isEmpty() || QFontDatabase::isSmoothlyScalable(family))) {
            WritingStyle sample{};
            sample.bodyFamily=sample.codeFamily=family;
            const int pixels=qBound(13,option.font.pixelSize(),16);
            p->setFont(code ? sample.mono(pixels) : sample.body(pixels+1));
            p->setPen(colors.mid().color());
            const auto swatchRect=row.adjusted(row.width()-swatch,0,-7,0);
            p->setClipRect(swatchRect);
            QString text=code ? "0O 1l {}" : "Aa 123";
            if (!code && !family.isEmpty()) {
                const auto systems=QFontDatabase::writingSystems(family);
                if (systems.contains(QFontDatabase::SimplifiedChinese) ||
                    systems.contains(QFontDatabase::TraditionalChinese) ||
                    systems.contains(QFontDatabase::Japanese)) text="字 Aa 01";
                else if (systems.contains(QFontDatabase::Korean)) text="한 Aa 01";
            }
            if (p->fontMetrics().horizontalAdvance(text)>swatchRect.width())
                text=code ? "0O 1l" : text.section(' ',0,0);
            p->drawText(swatchRect,Qt::AlignRight|Qt::AlignVCenter,text);
        }
        p->restore();
    }
private:
    bool code;
};
} // namespace

FontPicker::FontPicker(const QString &key,const QString &hint,const QString &current,bool code)
    : monospace(code)
{
    setObjectName("font."+key);
    setAccessibleName(hint);
    setSizeAdjustPolicy(AdjustToMinimumContentsLengthWithIcon);
    setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    setMinimumWidth(72);
    addItem(tr("使用默认字体"),QString());
    QStringList families=QFontDatabase::families();
    if (code) std::stable_partition(families.begin(),families.end(),[](const QString &name) {
        return QFontDatabase::isFixedPitch(name) && QFontDatabase::isSmoothlyScalable(name);
    });
    for (const auto &family : std::as_const(families))
        if (!family.startsWith('@')) addItem(family,family);
    // A missing font should survive a visit to an unrelated settings page.
    int chosen=findData(current);
    if (chosen<0 && !current.isEmpty()) {
        chosen=count();
        addItem(tr("%1（未安装）").arg(current),current);
    }
    setCurrentIndex(qMax(0,chosen));
    connect(this,&QComboBox::currentTextChanged,this,&QWidget::setToolTip);
    setToolTip(currentText());
}

void FontPicker::initStyleOption(QStyleOptionComboBox *option) const
{
    ChoiceField::initStyleOption(option);
    if (popup) option->state|=QStyle::State_On;
}

void FontPicker::mousePressEvent(QMouseEvent *event)
{
    if (event->button()!=Qt::LeftButton) return ChoiceField::mousePressEvent(event);
    event->accept();
    showPopup();
}

void FontPicker::mouseDoubleClickEvent(QMouseEvent *event)
{
    mousePressEvent(event);
}

void FontPicker::showPopup()
{
    if (popup) hidePopup();
    else browse({});
}

void FontPicker::hidePopup()
{
    if (popup) popup->reject();
    else QComboBox::hidePopup();
}

void FontPicker::keyPressEvent(QKeyEvent *event)
{
    if (event->key()==Qt::Key_Return || event->key()==Qt::Key_Enter ||
        event->key()==Qt::Key_Space || event->key()==Qt::Key_F4) {
        if (!event->isAutoRepeat()) showPopup();
    } else if (!event->text().isEmpty() && event->text().front().isPrint() &&
               !event->modifiers().testAnyFlags(Qt::ControlModifier|Qt::AltModifier|Qt::MetaModifier)) {
        browse(event->text());
    } else ChoiceField::keyPressEvent(event);
}

void FontPicker::browse(const QString &initial)
{
    if (popup) return;
    auto *box=new Dialog(this,accessibleName(),Dialog::Popover);
    popup=box;
    box->setObjectName("fontMenu");
    box->setAttribute(Qt::WA_DeleteOnClose);
    constexpr int shadow=Dialog::Shadow;
    constexpr int padding=6;
    constexpr int spacing=3;
    const int row=qMax(28,fontMetrics().height()+6);
    box->layout()->setContentsMargins(shadow+padding,shadow+padding,shadow+padding,shadow+padding);
    auto *column=box->column();
    column->setSpacing(spacing);
    const auto palette=box->property("menuPalette").value<QPalette>();
    auto *header=new QHBoxLayout;
    header->setContentsMargins(6,0,1,0);
    header->setSpacing(5);
    auto *magnifier=new QLabel;
    magnifier->setPixmap(icon(Glyph::Search,palette.mid().color(),15).pixmap({15,15},devicePixelRatioF()));
    header->addWidget(magnifier);
    auto *filter=new QLineEdit;
    filter->setObjectName("fontSearch");
    filter->setPlaceholderText(tr("搜索字体"));
    filter->setFixedHeight(row);
    header->addWidget(filter,1);
    auto *close=toolButton(Glyph::Close,Dialog::tr("关闭"),13);
    close->setObjectName("closeFontMenu");
    close->setFixedSize(23,23);
    close->setFocusPolicy(Qt::NoFocus);
    connect(close,&QToolButton::clicked,box,&QDialog::reject);
    header->addWidget(close);
    column->addLayout(header);
    setGlyph(close,Glyph::Close);
    auto *line=new QFrame;
    line->setObjectName("fontMenuLine");
    line->setFixedHeight(1);
    column->addWidget(line);
    auto *list=new QListWidget;
    list->setObjectName("fontOptions");
    list->setAccessibleName(accessibleName());
    list->setItemDelegate(new FontRow(monospace,list));
    list->setFocusPolicy(Qt::NoFocus);
    list->setUniformItemSizes(true);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setMinimumSize(0,0);
    list->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    list->setMouseTracking(true);
    list->viewport()->setCursor(Qt::PointingHandCursor);
    column->addWidget(list,1);
    const QRect anchor(mapToGlobal(QPoint()),size());
    auto *target=QGuiApplication::screenAt(anchor.center());
    const auto area=(target ? target : screen())->availableGeometry();
    constexpr int gap=3;
    const int fixed=2*padding+2*spacing+1+row;
    const int below=area.bottom()-anchor.bottom()-gap;
    const int above=anchor.top()-area.top()-gap;
    const bool down=below>=fixed+5*row || below>=above;
    // Keep the search field still when a list opening upwards gets shorter.
    if (!down) column->setDirection(QBoxLayout::BottomToTop);
    const int capacity=qBound(1,((down ? below : above)-fixed)/row,5);
    const int span=qMin(area.width(),qBound(220,width(),304));
    // Keep the edge next to the field fixed while filtering the list.
    auto search=[this,list,row,box,anchor,area,fixed,span,capacity,down](const QString &text) {
        const auto prefix=text.trimmed();
        list->clear();
        int selected=0;
        for (int i=0;i<count();++i) {
            const auto name=itemText(i);
            if (!name.contains(prefix,Qt::CaseInsensitive)) continue;
            if ((prefix.isEmpty() && i==currentIndex()) ||
                (!prefix.isEmpty() && !name.compare(prefix,Qt::CaseInsensitive))) selected=list->count();
            auto *option=new QListWidgetItem(name,list);
            option->setToolTip(name);
            option->setSizeHint({0,row});
            option->setData(Qt::UserRole,i);
            option->setData(Qt::UserRole+1,itemData(i));
            option->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable);
            if (i==currentIndex()) option->setData(Qt::CheckStateRole,Qt::Checked);
        }
        if (!list->count()) {
            auto *empty=new QListWidgetItem(tr("没有匹配的字体"),list);
            empty->setFlags(Qt::NoItemFlags);
            empty->setSizeHint({0,row});
        } else list->setCurrentRow(selected);
        const int height=fixed+row*qMin(capacity,list->count());
        const int x=qBound(area.left(),anchor.left(),area.right()-span+1);
        const int y=down ? anchor.bottom()+1+gap : anchor.top()-gap-height;
        box->setFixedSize(span+2*shadow,height+2*shadow);
        box->move(x-shadow,y-shadow);
        if (list->currentItem()) list->scrollToItem(list->currentItem(),QAbstractItemView::PositionAtCenter);
    };
    auto choose=[this,box,list] {
        auto *option=list->currentItem();
        if (!option || !option->data(Qt::UserRole).isValid()) return;
        setCurrentIndex(option->data(Qt::UserRole).toInt());
        box->accept();
    };
    connect(filter,&QLineEdit::textChanged,box,search);
    connect(filter,&QLineEdit::returnPressed,box,choose);
    connect(list,&QListWidget::itemClicked,box,choose);
    connect(box,&QDialog::finished,this,[this] {
        popup.clear();
        QComboBox::hidePopup();
        update();
        setFocus(Qt::PopupFocusReason);
    });
    new QShortcut(QKeySequence(Qt::Key_F4),box,box,&QDialog::reject);
    new QShortcut(QKeySequence(Qt::ALT|Qt::Key_Up),box,box,&QDialog::reject);
    for (const int key : {Qt::Key_Up,Qt::Key_Down}) {
        new QShortcut(QKeySequence(key),box,[key,list] {
            if (list->count() && list->item(0)->data(Qt::UserRole).isValid())
                list->setCurrentRow((list->currentRow()+(key==Qt::Key_Up?-1:1)+list->count())%list->count());
        });
    }
    filter->setText(initial);
    if (initial.isEmpty()) search({});
    box->show();
    watchPopup(box,shadow);
    update();
    filter->setFocus();
    if (list->currentItem()) list->scrollToItem(list->currentItem(),QAbstractItemView::PositionAtCenter);
}
} // namespace inkk
