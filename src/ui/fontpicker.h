#pragma once

#include "formcontrols.h"
#include <QPointer>

namespace inkk {
class Dialog;

class FontPicker final : public ChoiceField
{
    Q_OBJECT
public:
    FontPicker(const QString &key,const QString &hint,const QString &current,bool code=false);
    void showPopup() override;
    void hidePopup() override;
protected:
    void initStyleOption(QStyleOptionComboBox *option) const override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
private:
    void browse(const QString &initial);
    QPointer<Dialog> popup;
    bool monospace;
};
} // namespace inkk
