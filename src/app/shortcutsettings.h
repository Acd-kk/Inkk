#pragma once

#include <QWidget>

class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QSettings;
class QTableWidget;

namespace inkk {
class ShortcutSettings final : public QWidget
{
    Q_OBJECT
public:
    explicit ShortcutSettings(const QList<QAction *> &commands);
    bool validate();
    void save(QSettings &settings) const;
signals:
    void changed();
    void conflict(const QString &message);
private:
    void filterRows();
    QList<QAction *> commands;
    QList<QKeySequenceEdit *> edits;
    QLineEdit *filter;
    QTableWidget *table;
    QLabel *empty;
};
} // namespace inkk
