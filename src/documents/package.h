#pragma once
#include <QByteArray>
#include <QList>
#include <QString>

namespace inkk {

// A small ZIP writer for OOXML. Parts are either stored or raw DEFLATE.
// Word parts are size-bounded and never require ZIP64.
class Package {
public:
    void add(const QString &name, const QByteArray &data);
    QByteArray finish() const;
private:
    QByteArray files;
    QByteArray catalog;
    int count = 0;
    bool valid = true;
};
} // namespace inkk
