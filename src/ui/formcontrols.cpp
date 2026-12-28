#include "formcontrols.h"
#include "appearance.h"

#include <QApplication>
#include <QLineEdit>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QStylePainter>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>
#include <QWindow>

namespace inkk {
namespace {
int fieldHeight(const QWidget *w)
{
    return qMax(34,w->fontMetrics().height()+12);
}
constexpr int switchWidth=32;
constexpr int switchGap=switchWidth+20;
constexpr int choiceTextPadding=4;
} // namespace

ChoiceField::ChoiceField(QWidget *parent) : QComboBox(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::PointingHandCursor);
    setMaxVisibleItems(6);
    setFixedHeight(fieldHeight(this));
    auto *list=new QListView;
    list->setObjectName("choiceOptions");
    list->setUniformItemSizes(true);
    list->setFrameShape(QFrame::NoFrame);
    list->viewport()->setCursor(Qt::PointingHandCursor);
    setView(list);
}

QSize ChoiceField::minimumSizeHint() const
{
    auto size=QComboBox::minimumSizeHint();
    if (sizeAdjustPolicy()!=AdjustToContents) return size;

    // Leave the widest option enough room beside the styled arrow.
    QStyleOptionComboBox option;
    initStyleOption(&option);
    option.rect.setSize(size);
    const auto field=style()->subControlRect(QStyle::CC_ComboBox,&option,QStyle::SC_ComboBoxEditField,this);
    int widest=0;
    for (int i=0;i<count();++i)
        widest=qMax(widest,fontMetrics().horizontalAdvance(itemText(i)));
    size.rwidth()+=qMax(0,widest+choiceTextPadding-field.width());
    return size;
}

void ChoiceField::showPopup()
{
    if (view()->isVisible()) return hidePopup();
    QComboBox::showPopup();
    if (view()->isVisible()) watchPopup(view()->window());
}

void ChoiceField::watchPopup(QWidget *panel,int shadow)
{
    popupShadow=shadow;
    panel->installEventFilter(this);
    if (auto *handle=panel->windowHandle()) handle->installEventFilter(this);
}

bool ChoiceField::eventFilter(QObject *object,QEvent *event)
{
    if (event->type()!=QEvent::MouseButtonPress && event->type()!=QEvent::MouseButtonDblClick)
        return QComboBox::eventFilter(object,event);
    auto *panel=QApplication::activePopupWidget();
    if (!panel || (object!=panel && object!=panel->windowHandle()))
        return QComboBox::eventFilter(object,event);

    const auto *press=static_cast<QMouseEvent *>(event);
    const int s=popupShadow;
    if (panel->rect().adjusted(s,s,-s,-s).contains(press->pos()))
        return QComboBox::eventFilter(object,event);

    // Handle the press before QWidgetWindow can replay it to a picker that
    // has just closed. A click on a neighbouring picker transfers focus once.
    const auto pos=window()->mapFromGlobal(press->globalPosition().toPoint());
    auto *next=qobject_cast<ChoiceField *>(window()->childAt(pos));
    if (next && next->isEnabled() && press->button()==Qt::LeftButton) {
        panel->setAttribute(Qt::WA_NoMouseReplay);
        hidePopup();
        if (next!=this) QTimer::singleShot(0,next,[next] {
            if (!next->isVisible() || !next->isEnabled() || QApplication::activePopupWidget()) return;
            next->setFocus(Qt::MouseFocusReason);
            next->showPopup();
        });
    } else if (s && object==panel) {
        // Transparent margins on a custom popup count as an outside click.
        hidePopup();
    } else return QComboBox::eventFilter(object,event);
    event->accept();
    return true;
}

void ChoiceField::changeEvent(QEvent *event)
{
    QComboBox::changeEvent(event);
    if (event->type()==QEvent::FontChange) setFixedHeight(fieldHeight(this));
}

void ChoiceField::paintEvent(QPaintEvent *)
{
    QStyleOptionComboBox option;
    initStyleOption(&option);
    QStylePainter p(this);
    p.drawComplexControl(QStyle::CC_ComboBox,option);
    const auto field=style()->subControlRect(QStyle::CC_ComboBox,&option,QStyle::SC_ComboBoxEditField,this);
    option.currentText=fontMetrics().elidedText(option.currentText,Qt::ElideRight,qMax(0,field.width()-choiceTextPadding));
    p.drawControl(QStyle::CE_ComboBoxLabel,option);
}

void ChoiceField::wheelEvent(QWheelEvent *event)
{
    event->ignore();
}

NumberField::NumberField(const QString &key,const QString &label,int minimum,int maximum,int value,
                         const QString &unit,int increment)
{
    setObjectName("number."+key);
    setProperty("stepper",true);
    setAccessibleName(label);
    setToolTip(label);
    setRange(minimum,maximum);
    setSingleStep(increment);
    setSuffix(unit);
    setValue(value);
    setButtonSymbols(QAbstractSpinBox::NoButtons);
    setAlignment(Qt::AlignCenter);
    setFocusPolicy(Qt::StrongFocus);
    const auto metrics=fontMetrics();
    const int digits=qMax(metrics.horizontalAdvance("1400 px"),metrics.horizontalAdvance(QString::number(maximum)+unit));
    setFixedSize(qMax(128,digits+76),fieldHeight(this));
    auto button=[&](Glyph glyph,const QString &name,const QString &hint) {
        auto *b=toolButton(glyph,hint,16);
        b->setObjectName(name+"."+key);
        b->setParent(this);
        b->setFixedSize(28,28);
        b->setFocusPolicy(Qt::NoFocus);
        b->setAutoRepeat(true);
        b->setAutoRepeatDelay(390);
        b->setAutoRepeatInterval(74);
        return b;
    };
    less=button(Glyph::Minimize,"decrease",tr("减小%1").arg(label));
    more=button(Glyph::Plus,"increase",tr("增大%1").arg(label));
    connect(less,&QToolButton::clicked,this,&QSpinBox::stepDown);
    connect(more,&QToolButton::clicked,this,&QSpinBox::stepUp);
    auto updateBounds=[this](int v) {
        less->setEnabled(v>this->minimum());
        more->setEnabled(v<this->maximum());
    };
    connect(this,&QSpinBox::valueChanged,this,updateBounds);
    updateBounds(this->value());
}

void NumberField::showEvent(QShowEvent *event)
{
    QSpinBox::showEvent(event);
    // A field is often constructed before the form gives it a themed window.
    setGlyph(less,Glyph::Minimize);
    setGlyph(more,Glyph::Plus);
}

void NumberField::resizeEvent(QResizeEvent *event)
{
    QSpinBox::resizeEvent(event);
    less->move(3,(height()-less->height())/2);
    more->move(width()-more->width()-3,less->y());
}

void NumberField::wheelEvent(QWheelEvent *event)
{
    event->ignore();
}

ValueSlider::ValueSlider(NumberField *field) : QSlider(Qt::Horizontal)
{
    setObjectName("slider."+field->objectName().section('.',1));
    setProperty("valueSlider",true);
    setAccessibleName(field->accessibleName());
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    setFixedHeight(field->height());
    setRange(field->minimum(),field->maximum());
    setSingleStep(field->singleStep());
    setPageStep(10*singleStep());
    setValue(field->value());
    connect(field,&QSpinBox::valueChanged,this,&QSlider::setValue);
    connect(this,&QSlider::valueChanged,field,&QSpinBox::setValue);
}

void ValueSlider::wheelEvent(QWheelEvent *event)
{
    event->ignore();
}

PreferenceSwitch::PreferenceSwitch(const QString &title) : QCheckBox(title)
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
    QSizePolicy policy(QSizePolicy::Expanding,QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
}

QSize PreferenceSwitch::sizeHint() const
{
    // Measure the label itself, including glyphs from CJK fallback fonts.
    const auto label=fontMetrics().size(Qt::TextSingleLine,text());
    return {label.width()+switchGap,qMax(30,label.height()+8)};
}

QSize PreferenceSwitch::minimumSizeHint() const
{
    return {100,sizeHint().height()};
}

int PreferenceSwitch::heightForWidth(int width) const
{
    const int textWidth=qMax(48,width-switchGap);
    const auto r=fontMetrics().boundingRect(QRect(0,0,textWidth,1000),Qt::TextWordWrap,text());
    return qMax(30,r.height()+8);
}

void PreferenceSwitch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto colors=window()->property("menuPalette").value<QPalette>();
    const auto accent=colors.color(QPalette::Link);
    const auto ink=colors.color(QPalette::Text);
    const auto paper=colors.color(QPalette::Base);
    const bool hot=underMouse() && isEnabled();
    if (!isEnabled()) p.setOpacity(.52);
    p.setPen(ink);
    p.drawText(rect().adjusted(0,0,-switchGap,0),Qt::AlignLeft|Qt::AlignVCenter|Qt::TextWordWrap,text());
    const QRectF track(width()-switchWidth-3,(height()-18)*.5,switchWidth,18);
    if (hasFocus()) {
        p.setPen(QPen(accent,1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(track.adjusted(-2.5,-2.5,2.5,2.5),12,12);
    }
    QColor fill=ink;
    fill.setAlpha(hot ? 103 : 69);
    p.setBrush(isChecked() ? accent : fill);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(track,9,9);
    const qreal radius=isDown() ? 6 : 7;
    p.setBrush(isChecked() ? paper : Qt::white);
    p.drawEllipse(QPointF(isChecked()?track.right()-9:track.left()+9,track.center().y()),radius,radius);
}
} // namespace inkk
