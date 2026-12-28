#include "package.h"
#include <QtEndian>
#include <array>

namespace inkk {
namespace {
QByteArray u16(quint16 n)
{
    n = qToLittleEndian(n);
    return QByteArray(reinterpret_cast<const char *>(&n),2);
}
QByteArray u32(quint32 n)
{
    n = qToLittleEndian(n);
    return QByteArray(reinterpret_cast<const char *>(&n),4);
}
quint32 crc32(const QByteArray &data)
{
    static constexpr auto table = [] {
        std::array<quint32,256> result{};
        for (quint32 n = 0; n<256; ++n) {
            auto v = n;
            for (int i=0; i<8; ++i) v = (v>>1) ^ (v&1 ? 0xedb88320u : 0u);
            result[n] = v;
        }
        return result;
    }();
    quint32 crc = 0xffffffffu;
    for (const auto ch : data) crc = table[(crc^quint8(ch))&255] ^ (crc>>8);
    return ~crc;
}
} // namespace

void Package::add(const QString &path,const QByteArray &data)
{
    const auto name = path.toUtf8();
    if (!valid || name.size()>65535 || count>=65535 || files.size()+data.size()>1000000000) {
        valid=false;
        return;
    }
    const auto offset = files.size();
    auto packed = data;
    int method = 0;
    if (data.size()>120 && !path.endsWith(".png")) {
        const auto zip = qCompress(data,6);
        // qCompress adds a four-byte size, a zlib header and Adler checksum.
        if (zip.size()>10 && zip.size()<data.size()) {
            packed = zip.mid(6,zip.size()-10);
            method = 8;
        }
    }
    const auto header = u16(20)+u16(0x0800)+u16(method)+u16(0)+u16(33)+u32(crc32(data))+
        u32(packed.size())+u32(data.size())+u16(name.size())+u16(0);
    files += u32(0x04034b50)+header+name;
    files += packed;
    catalog += u32(0x02014b50)+u16(20)+header+u16(0)+u16(0)+u16(0)+u32(0)+u32(offset)+name;
    ++count;
}

QByteArray Package::finish() const
{
    if (!valid) return {};
    return files+catalog+u32(0x06054b50)+u16(0)+u16(0)+u16(count)+u16(count)
        +u32(catalog.size())+u32(files.size())+u16(0);
}
} // namespace inkk
