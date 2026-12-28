#include "appearance.h"

#include <QApplication>
#include <QFontInfo>
#include <QMenu>
#include <QPainter>
#include <QProxyStyle>
#include <QScreen>
#include <QStyleOptionMenuItem>

namespace inkk {
namespace {

using Item = QStyleOptionMenuItem;

int fontSize(const QFont &font)
{
    return font.pixelSize() > 0 ? font.pixelSize() : QFontInfo(font).pixelSize();
}

QFont labelFont(QFont font)
{
    font.setPixelSize(qMax(12,fontSize(font)-1));
    return font;
}

QFont secondaryFont(const QFont &font)
{
    QFont result(font);
    result.setPixelSize(qMax(11, fontSize(font) - 2));
    result.setWeight(QFont::Normal);
    return result;
}

constexpr int inset = 11;
constexpr int checkColumn = 18;
constexpr int shortcutGap = 24;
constexpr int frame = 10;

QString menuLabel(const Item &item)
{
    auto label=item.text.section('\t',0,0);
    // Qt appends e.g. "(&C)" to translated system actions. Hide the
    // redundant suffix alongside the shortcut without changing the action.
    if (label.size()>=4 && label.endsWith(')') && label.at(label.size()-4)=='('
        && label.at(label.size()-3)=='&' && label.at(label.size()-2).isLetter())
        label=label.chopped(4).trimmed();
    return label;
}

QPalette popupPalette(const QWidget *widget, const QPalette &fallback)
{
    // Walk through submenus to the themed window, including dynamically
    // created editor context menus that did not exist at the theme change.
    for (auto *owner = widget; owner; owner = owner->parentWidget()) {
        const auto palette = owner->property("menuPalette");
        if (palette.isValid()) return palette.value<QPalette>();
    }
    return fallback;
}

// QMenu continues to own action geometry, input, accessibility and submenus.
// Only the metrics and drawing differ from the Fusion style.
class MenuStyle final : public QProxyStyle
{
public:
    MenuStyle() : QProxyStyle("Fusion") {}

    void polish(QWidget *widget) override
    {
        if (auto *menu=qobject_cast<QMenu *>(widget)) {
            // On Windows a translucent top-level menu needs a frameless
            // platform window. Otherwise the unpainted corners turn black.
            menu->setWindowFlags(menu->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
            menu->setAttribute(Qt::WA_TranslucentBackground);
        }
        QProxyStyle::polish(widget);
    }

    int pixelMetric(PixelMetric metric, const QStyleOption *option,
                    const QWidget *widget) const override
    {
        if ((metric==PM_IndicatorWidth || metric==PM_IndicatorHeight)
            && widget && widget->window()->property("menuPalette").isValid()) return 16;
        switch (metric) {
        case PM_MenuHMargin: return 4;
        case PM_MenuVMargin: return 5;
        case PM_MenuPanelWidth: return frame;
        case PM_SubMenuOverlap: return 2*frame+1;
        default: return QProxyStyle::pixelMetric(metric,option,widget);
        }
    }

    int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget,
                  QStyleHintReturn *data) const override
    {
        // Leave the combobox itself visible so it can also dismiss its list.
        if (hint==SH_ComboBox_Popup) return 0;
        if (hint == SH_Menu_SupportsSections || hint == SH_Menu_Scrollable) return 1;
        // Older QSlider versions query this hint without passing the widget.
        if (hint==SH_Slider_AbsoluteSetButtons && (!widget || widget->property("valueSlider").toBool()))
            return Qt::LeftButton | Qt::MiddleButton;
        return QProxyStyle::styleHint(hint,option,widget,data);
    }

    QSize sizeFromContents(ContentsType type, const QStyleOption *option, const QSize &contents,
                           const QWidget *widget) const override
    {
        const auto *item = qstyleoption_cast<const Item *>(option);
        if (type != CT_MenuItem || !item) return QProxyStyle::sizeFromContents(type,option,contents,widget);
        // A high-DPI laptop can have fewer than 440 logical pixels of usable
        // height. Trim whitespace first and keep the user's font size intact.
        auto *screen = widget ? widget->screen() : nullptr;
        const bool tray = widget && widget->objectName()=="trayMenu";
        const bool compact = tray || (screen && screen->availableGeometry().height() < 440);
        if (item->menuItemType == Item::Separator && item->text.isEmpty()) return {1,compact ? 7 : 9};
        const QFontMetrics metrics(labelFont(item->font));
        const int height = compact ? qMax(25,metrics.height()+5) : qMax(28,metrics.height()+9);
        // Qt adds the widest shortcut to the whole column after measuring labels.
        const int label = metrics.size(Qt::TextHideMnemonic,menuLabel(*item)).width();
        if (tray) return {qMax(84,label+2*inset+6),height};
        const int width = inset * 2 + (item->menuHasCheckableItems ? checkColumn : 0) + label + shortcutGap;
        return {qBound(132,width,412),height};
    }

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *p,
                       const QWidget *widget) const override
    {
        if ((element==PE_IndicatorCheckBox || element==PE_IndicatorItemViewItemCheck)
            && widget && widget->window()->property("menuPalette").isValid()) {
            const auto palette=popupPalette(widget,option->palette);
            const auto center=QRectF(option->rect).center();
            const QRectF square(center.x()-7,center.y()-7,14,14);
            const bool on=option->state.testFlag(State_On);
            const bool mixed=option->state.testFlag(State_NoChange);
            const bool hot=option->state.testFlag(State_MouseOver) || option->state.testFlag(State_HasFocus);
            const auto accent=palette.color(QPalette::Link);
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            if (!option->state.testFlag(State_Enabled)) p->setOpacity(.45);
            p->setBrush(on || mixed ? accent : palette.window().color());
            auto border=palette.color(QPalette::Mid);
            border.setAlpha(138);
            p->setPen(QPen(on || mixed || hot ? accent : border,1));
            p->drawRoundedRect(square,3.5,3.5);
            p->translate(center);
            p->setPen(QPen(palette.window().color(),1.65,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            if (mixed) p->drawLine(QPointF(-3.5,0),QPointF(3.5,0));
            else if (on) p->drawPolyline(QPolygonF{{-3.6,0},{-1.1,2.5},{3.8,-2.7}});
            p->restore();
            return;
        }
        if (element == PE_FrameMenu) return;
        if (element != PE_PanelMenu) {
            QProxyStyle::drawPrimitive(element,option,p,widget);
            return;
        }
        const auto palette = popupPalette(widget,option->palette);
        p->save();
        p->setCompositionMode(QPainter::CompositionMode_Source);
        p->fillRect(option->rect,Qt::transparent);
        p->setCompositionMode(QPainter::CompositionMode_SourceOver);
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        const QRectF surface=QRectF(option->rect).adjusted(frame,frame,-frame,-frame);
        constexpr qreal radius=7;
        const bool dark=palette.window().color().lightness()<128;
        for (int i=8;i>0;--i) {
            p->setBrush(QColor(0,0,0,qRound((9-i)*(dark ? 1.75 : .78))));
            p->drawRoundedRect(surface.adjusted(-i,2-i,i,2+i),radius+i,radius+i);
        }
        p->setPen(QPen(palette.color(QPalette::Midlight),0));
        p->setBrush(palette.window());
        p->drawRoundedRect(surface,radius,radius);
        p->restore();
    }

    void drawControl(ControlElement element, const QStyleOption *option, QPainter *p,
                     const QWidget *widget) const override
    {
        if (element == CE_MenuEmptyArea) return;
        const auto *item = qstyleoption_cast<const Item *>(option);
        if (element != CE_MenuItem || !item || (item->menuItemType != Item::Normal &&
            item->menuItemType != Item::DefaultItem && item->menuItemType != Item::SubMenu &&
            item->menuItemType != Item::Separator)) {
            QProxyStyle::drawControl(element,option,p,widget);
            return;
        }
        p->save();
        paintItem(*item,*p,popupPalette(widget,item->palette));
        p->restore();
    }

private:
    static void paintItem(const Item &item, QPainter &p, const QPalette &palette)
    {
        const auto rect = item.rect;
        const auto inner = rect.adjusted(inset,0,-inset,0);
        if (item.menuItemType == Item::Separator) {
            if (item.text.isEmpty()) {
                p.setPen(QPen(palette.color(QPalette::Midlight),0));
                p.drawLine(inner.left(),inner.center().y(),inner.right(),inner.center().y());
            } else {
                p.setFont(secondaryFont(item.font));
                p.setPen(palette.color(QPalette::Mid));
                p.drawText(inner,Qt::AlignVCenter | Qt::AlignLeft,item.text);
            }
            return;
        }

        const bool enabled = item.state.testFlag(State_Enabled);
        const bool selected = enabled && item.state.testFlag(State_Selected);
        if (selected) {
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            p.setBrush(palette.button());
            p.drawRoundedRect(rect,4,4);
        }
        if (!enabled) p.setOpacity(.44);
        const auto hint = palette.color(QPalette::Mid);
        const auto text = palette.color(QPalette::WindowText);
        const int cy = rect.y()+rect.height()/2;
        const int cx = inner.left()+4;
        if (item.checked) {
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(palette.link(),1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygon{{cx-5,cy},{cx-2,cy+3},{cx+5,cy-4}});
        }
        auto labelRect = inner;
        if (item.menuHasCheckableItems) labelRect.adjust(checkColumn,0,0,0);
        const QString shortcut = item.text.section('\t',1);
        if (item.menuItemType == Item::SubMenu) {
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(hint,1.45,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            const int end = inner.right()-4;
            p.drawPolyline(QPolygon{{end-2,cy-4},{end+2,cy},{end-2,cy+4}});
            labelRect.adjust(0,0,-22,0);
        } else if (!shortcut.isEmpty()) {
            p.setFont(secondaryFont(item.font));
            p.setPen(selected ? text : hint);
            p.drawText(inner,Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine,shortcut);
            labelRect.adjust(0,0,-p.fontMetrics().horizontalAdvance(shortcut)-shortcutGap,0);
        }
        p.setFont(labelFont(item.font));
        p.setPen(text);
        const QString label = p.fontMetrics().elidedText(menuLabel(item),
            Qt::ElideMiddle,labelRect.width(),Qt::TextHideMnemonic);
        p.drawText(labelRect,Qt::AlignVCenter | Qt::AlignLeft | Qt::TextHideMnemonic | Qt::TextSingleLine,label);
    }
};
} // namespace

void installInterfaceStyle()
{
    QApplication::setStyle(new MenuStyle);
    // Qt's roll animation defers creation of the popup. A quick second
    // click would otherwise start a second animation instead of closing it.
    QApplication::setEffectEnabled(Qt::UI_AnimateCombo,false);
}

} // namespace inkk
