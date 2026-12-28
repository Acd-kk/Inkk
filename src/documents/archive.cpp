#include "archive.h"

#include <QtEndian>
#include <zlib.h>

namespace inkk {
namespace {
quint16 word(const char *p) { return qFromLittleEndian<quint16>(p); }
quint32 number(const char *p) { return qFromLittleEndian<quint32>(p); }
}

Archive::Archive(const QString &path):file(path)
{
    if (!file.open(QIODevice::ReadOnly) || file.size()<22) return;
    const qint64 offset=qMax<qint64>(0,file.size()-65557);
    if (!file.seek(offset)) return;
    const auto tail=file.read(65557);
    int end=tail.size()-22;
    for (;end>=0;--end) {
        const auto *p=tail.constData()+end;
        if (number(p)==0x06054b50 && end+22+word(p+20)==tail.size()) break;
    }
    if (end<0) return;
    const auto *e=tail.constData()+end;
    const int count=word(e+10);
    const auto length=number(e+12);
    dataEnd=number(e+16);
    if (word(e+4) || word(e+6) || word(e+8)!=count || count==65535 ||
        length>24*1024*1024 || dataEnd+length>offset+end || !file.seek(dataEnd)) return;
    const auto catalog=file.read(length);
    if (catalog.size()!=length) return;
    int at=0;
    for (int i=0;i<count;++i) {
        if (at+46>catalog.size()) return;
        const auto *p=catalog.constData()+at;
        if (number(p)!=0x02014b50) return;
        const int len=word(p+28);
        at+=46+len+word(p+30)+word(p+32);
        if (at>catalog.size() || !len || word(p+34)) return;
        const QByteArrayView raw(p+46,len);
        Entry entry;
        entry.flags=word(p+8);
        entry.method=word(p+10);
        entry.crc=number(p+16);
        entry.packed=number(p+20);
        entry.size=number(p+24);
        entry.offset=number(p+42);
        if (entry.offset>=dataEnd || raw.contains('\0')) return;
        entry.name=((entry.flags&0x800) || raw.isValidUtf8()) ? QString::fromUtf8(raw)
                                                             : QString::fromLocal8Bit(raw);
        entry.name.replace('\\','/');
        if (!byName.contains(entry.name)) byName.insert(entry.name,int(directory.size()));
        directory.append(std::move(entry));
    }
    opened=true;
}

QByteArray Archive::part(const QString &name,int limit)
{
    const auto it=byName.constFind(name);
    if (!opened || it==byName.cend()) return {};
    const auto &e=directory[*it];
    if (!e.size || (e.flags&1) || (e.method!=0 && e.method!=8) || e.size>qint64(limit) ||
        e.size>remaining || e.packed>24*1024*1024 || !file.seek(e.offset)) return {};
    const auto header=file.read(30);
    const char *p=header.constData();
    if (header.size()!=30 || number(p)!=0x04034b50 || word(p+8)!=e.method || (word(p+6)&1)) return {};
    const qint64 start=qint64(e.offset)+30+word(p+26)+word(p+28);
    if (start+e.packed>dataEnd || !file.seek(start)) return {};
    remaining-=e.size;
    auto raw=file.read(e.packed);
    if (raw.size()!=e.packed) return {};
    QByteArray result;
    if (e.method==0) {
        if (raw.size()!=e.size) return {};
        result=std::move(raw);
    } else {
        z_stream stream{};
        if (inflateInit2(&stream,-MAX_WBITS)!=Z_OK) return {};
        result.resize(e.size);
        stream.next_in=reinterpret_cast<Bytef *>(raw.data());
        stream.avail_in=e.packed;
        stream.next_out=reinterpret_cast<Bytef *>(result.data());
        stream.avail_out=e.size;
        const auto code=inflate(&stream,Z_FINISH);
        inflateEnd(&stream);
        if (code!=Z_STREAM_END || stream.total_out!=e.size || stream.total_in!=e.packed) return {};
    }
    if (::crc32(0,reinterpret_cast<const Bytef *>(result.constData()),e.size)!=e.crc) return {};
    return result;
}
} // namespace inkk
