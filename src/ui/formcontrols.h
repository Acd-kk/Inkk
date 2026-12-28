#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QSlider>
#include <QSpinBox>

class QToolButton;

namespace inkk {

// Closed fields leave the wheel to the enclosing scroll area.
class ChoiceField : public QComboBox
{
    Q_OBJECT
public:
    explicit ChoiceField(QWidget *parent=nullptr);
    QSize minimumSizeHint() const override;
    void showPopup() override;
protected:
    void watchPopup(QWidget *panel,int shadow=0);
    bool eventFilter(QObject *object,QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
private:
    int popupShadow=0;
};

class NumberField final : public QSpinBox
{
    Q_OBJECT
public:
    NumberField(const QString &key,const QString &label,int minimum,int maximum,int value,
                const QString &unit=" px",int increment=1);
protected:
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
private:
    QToolButton *less, *more;
};

// The slider and numeric entry share the same range and value. Exact values
// typed into the field are preserved even between slider steps.
class ValueSlider final : public QSlider
{
public:
    explicit ValueSlider(NumberField *field);
protected:
    void wheelEvent(QWheelEvent *event) override;
};

class PreferenceSwitch final : public QCheckBox
{
public:
    explicit PreferenceSwitch(const QString &title);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    int heightForWidth(int width) const override;
protected:
    void paintEvent(QPaintEvent *) override;
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }
};

} // namespace inkk
