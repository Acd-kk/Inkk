#pragma once
#include <QString>
#include <QList>

namespace inkk {
struct Bookmark {
    QString text;
    int level;
    int page;
    qreal top;
};

// Add an outline to a PDF just produced by the local Qt writer.
bool attachOutline(QByteArray &pdf,const QList<Bookmark> &items);
} // namespace inkk
