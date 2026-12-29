#pragma once

#include <QElapsedTimer>
#include <QWidget>

class QTabBar;
class QToolButton;

namespace inkk {

class TabStrip final : public QWidget
{
public:
    TabStrip(int height, const QString &newLabel, const QString &listLabel);
    void addDocument(const QString &id, const QString &title, const QString &closeLabel);
    void updateDocument(int index, QString title, const QString &folder, const QString &hint,
                        bool dirty, const QColor &previewColor);
    void removeDocument(int index);
    void arrange(bool revealCurrent = false);

    QTabBar *const bar;
    QToolButton *const add;
    QToolButton *const list;

protected:
    void resizeEvent(QResizeEvent *) override;
    bool eventFilter(QObject *, QEvent *) override;

private:
    void shift(int steps);
    QWidget *const clip;
    int first = 0;
    int capacity = 1;
    int remainder = 0;
    int previousUnit = 0;
    bool horizontal = false;
    QPoint dragOrigin;
    QElapsedTimer dragStep;
    QString visibleDocument;
};

} // namespace inkk
