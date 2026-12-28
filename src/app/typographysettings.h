#pragma once

#include <QWidget>

class QBoxLayout;
class QCheckBox;
class QLabel;
class QSettings;

namespace inkk {
class FontPicker;
class NumberField;
struct WritingStyle;

// Values stay local to the dialog until the user saves all preferences.
class TypographySettings final : public QWidget
{
    Q_OBJECT
public:
    TypographySettings(const QSettings &settings,const WritingStyle &style,QCheckBox *indentParagraphs);
    void save(QSettings &settings) const;
protected:
    void resizeEvent(QResizeEvent *event) override;
private:
    FontPicker *uiFont,*bodyFont,*codeFont;
    NumberField *uiSize,*bodySize,*leading,*columnWidth;
    QList<QBoxLayout *> rows;
    QList<QLabel *> labels;
    int labelWidth=0;
};
} // namespace inkk
