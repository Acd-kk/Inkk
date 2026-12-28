#pragma once
#include <QWidget>

class QToolButton;

namespace inkk {
struct Theme;

// A compact folder path in the single-document caption, or a larger heading
// in the folder browser. Ancestors that do not fit stay reachable in a menu.
class FolderTrail final : public QWidget
{
    Q_OBJECT
public:
    explicit FolderTrail(const Theme &colors,bool heading=false);
    void setPath(const QString &root,const QString &directory,int available);
signals:
    void activated(const QString &directory);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    const Theme &colors;
    bool heading;
    QStringList paths;
    QList<QToolButton *> buttons;
    QList<int> arrows;
    int hidden = 0;
    int lastWidth = -1;
    QFont lastFont;
    QString base,folder;
};

} // namespace inkk
