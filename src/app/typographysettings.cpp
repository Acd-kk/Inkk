#include "typographysettings.h"
#include "render/pagemetrics.h"
#include "ui/fontpicker.h"
#include "ui/formcontrols.h"

#include <QBoxLayout>
#include <QCheckBox>
#include <QFormLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>

namespace inkk {
namespace {
constexpr int labelGap=26;

class TextSample final : public QWidget
{
public:
    TextSample(const QString &label,const QString &example,int indent)
        : label(label),example(example),indent(indent)
    {
        setObjectName("typeSample");
        setAccessibleName(label);
        setAccessibleDescription(example);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    }
    void refresh(const QFont &font,const WritingStyle &appearance)
    {
        ui=font;
        body=appearance;
        pitch=qMax(page::lineHeight(body),QFontMetricsF(body.body()).height()+1);
        setFixedHeight(qMax(76,qCeil(pitch*2)+22));
        update();
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto colors=window()->property("menuPalette").value<QPalette>();
        p.setPen(Qt::NoPen);
        p.setBrush(colors.button());
        p.drawRoundedRect(rect(),7,7);
        p.setFont(ui);
        p.setPen(colors.mid().color());
        const int left=qMin(width()/3,qMax(indent,p.fontMetrics().horizontalAdvance(label)+34));
        p.drawText(QRect(14,0,left-26,height()),Qt::AlignVCenter|Qt::AlignLeft,
                   p.fontMetrics().elidedText(label,Qt::ElideRight,left-26));
        const int extent=qMax(1,qMin(body.width,width()-left-14));
        p.setPen(colors.text().color());
        p.setFont(body.body());
        for (int i=0;i<2;++i) {
            const auto line=example.section('\n',i,i);
            const auto first=i==0 && body.indentParagraphs ? page::firstLineIndent(body,extent) : 0.;
            const QRectF area(left+first,height()*.5+pitch*(i-1),extent-first,pitch);
            p.drawText(area,Qt::AlignLeft|Qt::AlignVCenter,
                       p.fontMetrics().elidedText(line,Qt::ElideRight,qFloor(area.width())));
        }
    }
private:
    QString label,example;
    int indent;
    QFont ui;
    WritingStyle body{};
    qreal pitch=0;
};
} // namespace

TypographySettings::TypographySettings(const QSettings &settings,const WritingStyle &style,QCheckBox *indentParagraphs)
{
    setObjectName("typography");
    // The controls wrap on resize. Their initial single-line minimum would
    // otherwise force a narrow scroll area wider for its first layout pass.
    setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    auto *column=new QVBoxLayout(this);
    column->setContentsMargins(0,0,0,0);
    column->setSpacing(8);
    auto *header=new QFormLayout;
    header->setRowWrapPolicy(QFormLayout::WrapLongRows);
    header->setLabelAlignment(Qt::AlignLeft|Qt::AlignVCenter);
    auto *title=new QLabel(tr("字体与排版"));
    title->setObjectName("settingsTitle");
    auto *reset=new QPushButton(tr("恢复默认"));
    reset->setObjectName("resetTypography");
    reset->setToolTip(tr("仅恢复字体、字号、行距和栏宽"));
    reset->setAutoDefault(false);
    reset->setCursor(Qt::PointingHandCursor);
    auto *actions=new QHBoxLayout;
    actions->addStretch();
    actions->addWidget(reset);
    header->addRow(title,actions);
    column->addLayout(header);

    uiFont=new FontPicker("uiFont",tr("界面字体"),settings.value("uiFont").toString());
    bodyFont=new FontPicker("bodyFont",tr("正文字体"),style.bodyFamily);
    codeFont=new FontPicker("codeFont",tr("代码字体"),style.codeFamily,true);
    uiSize=new NumberField("uiSize",tr("界面字号"),12,18,settings.value("uiSize",14).toInt());
    bodySize=new NumberField("font",tr("正文字号"),12,36,style.size);
    leading=new NumberField("leading",tr("行距"),120,230,style.leading," %");
    columnWidth=new NumberField("width",tr("栏宽上限"),480,1400,style.width," px",10);

    auto row=[&](QWidget *control,QWidget *end) {
        auto *line=new QHBoxLayout;
        auto *label=new QLabel(control->accessibleName());
        label->setBuddy(control);
        labelWidth=qMax(labelWidth,label->sizeHint().width());
        labels.append(label);
        rows.append(line);
        line->addWidget(label);
        auto *fields=new QHBoxLayout;
        fields->setSpacing(14);
        fields->addWidget(control,1);
        fields->addWidget(end);
        line->addLayout(fields,1);
        column->addLayout(line);
    };
    auto *codeSample=new QLabel("0O 1l { }");
    codeSample->setObjectName("codeSample");
    codeSample->setAlignment(Qt::AlignCenter);
    codeSample->setFixedSize(bodySize->size());
    row(uiFont,uiSize);
    row(bodyFont,bodySize);
    row(codeFont,codeSample);
    row(new ValueSlider(leading),leading);
    row(new ValueSlider(columnWidth),columnWidth);
    auto *sample=new TextSample(tr("预览"),
        tr("清晨 6:30，第一班渡船从北岸出发。\n河面上还有薄雾，岸边的灯一盏盏熄灭。"),labelWidth+labelGap);
    column->addWidget(sample);

    auto refresh=[=,this] {
        WritingStyle next{};
        next.size=bodySize->value();
        next.bodyFamily=bodyFont->currentData().toString();
        next.codeFamily=codeFont->currentData().toString();
        next.leading=leading->value();
        next.width=columnWidth->value();
        next.indentParagraphs=indentParagraphs->isChecked();
        codeSample->setFont(next.mono(qBound(13,next.size-1,20)));
        sample->refresh(interfaceFont(uiFont->currentData().toString(),uiSize->value()),next);
        reset->setEnabled(uiFont->currentIndex()!=0 || bodyFont->currentIndex()!=0 || codeFont->currentIndex()!=0 ||
            uiSize->value()!=14 || next.size!=WritingStyle::DefaultSize ||
            next.leading!=WritingStyle::DefaultLeading || next.width!=WritingStyle{}.width);
    };
    connect(indentParagraphs,&QCheckBox::toggled,this,refresh);
    for (auto *c : {uiFont,bodyFont,codeFont})
        connect(c,&QComboBox::currentIndexChanged,this,refresh);
    for (auto *value : {uiSize,bodySize,leading,columnWidth})
        connect(value,&QSpinBox::valueChanged,this,refresh);
    connect(reset,&QPushButton::clicked,this,[this] {
        for (auto *c : {uiFont,bodyFont,codeFont}) c->setCurrentIndex(0);
        uiSize->setValue(14);
        bodySize->setValue(WritingStyle::DefaultSize);
        leading->setValue(WritingStyle::DefaultLeading);
        columnWidth->setValue(WritingStyle{}.width);
    });
    refresh();
}

void TypographySettings::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const bool wrap=width()<labelWidth+bodySize->width()+182;
    for (int i=0;i<rows.size();++i) {
        labels.at(i)->setFixedWidth(labelWidth);
        rows.at(i)->setDirection(wrap ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        rows.at(i)->setSpacing(wrap ? 5 : labelGap);
    }
}

void TypographySettings::save(QSettings &settings) const
{
    settings.setValue("uiFont",uiFont->currentData());
    settings.setValue("bodyFont",bodyFont->currentData());
    settings.setValue("codeFont",codeFont->currentData());
    settings.setValue("uiSize",uiSize->value());
    settings.setValue("font",bodySize->value());
    settings.setValue("leading",leading->value());
    settings.setValue("width",columnWidth->value());
}
} // namespace inkk
