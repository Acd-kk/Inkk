#pragma once

#include "theme.h"
#include <QStyledItemDelegate>

namespace inkk {

// One-line commands and two-line note results share the same spacing.
class ResultDelegate final : public QStyledItemDelegate
{
public:
    enum { Detail=Qt::UserRole+2, CommandRow, Section, Context, Compact,
           Pattern=Qt::UserRole+12, Location, Highlight, Origin, GroupStart, LineNumber };
    ResultDelegate(const Theme &theme,QObject *parent) : QStyledItemDelegate(parent),colors(theme) {}
    void paint(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override;

private:
    const Theme &colors;
};

int fuzzyMatch(const QString &title,const QString &pattern);
} // namespace inkk
