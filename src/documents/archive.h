#pragma once
#include <QFile>
#include <QHash>

namespace inkk {

// Read only the central directory and explicitly requested, size-bounded
// parts. File names are labels in memory, never filesystem destinations.
class Archive {
public:
    struct Entry {
        QString name;
        quint32 size = 0, packed = 0, offset = 0, crc = 0;
        quint16 flags = 0, method = 0;
    };
    explicit Archive(const QString &path);
    bool valid() const { return opened; }
    const QList<Entry> &entries() const { return directory; }
    bool contains(const QString &name) const { return byName.contains(name); }
    QByteArray part(const QString &name, int limit = 12*1024*1024);
private:
    QFile file;
    QList<Entry> directory;
    QHash<QString,int> byName;
    bool opened = false;
    qint64 dataEnd = 0;
    qint64 remaining = 64*1024*1024;
};
} // namespace inkk
