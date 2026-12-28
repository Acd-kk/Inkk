#include "documentio.h"
#include "linediff.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QSaveFile>
#include <QStringDecoder>
#include <QStringEncoder>

#include <algorithm>
#include <limits>
#ifdef Q_OS_WIN
#include <QThread>
#include <qt_windows.h>
#elif defined(Q_OS_MACOS)
#include <CoreFoundation/CFData.h>
#include <CoreFoundation/CFString.h>
#include <CoreFoundation/CFStringEncodingExt.h>
#else
#include <QScopeGuard>
#include <cerrno>
#include <iconv.h>
#endif

namespace inkk {
namespace {

constexpr auto utf8Bom = "\xef\xbb\xbf";
constexpr auto hashAlgorithm = QCryptographicHash::Sha256;
constexpr qint64 probeSize = 8192;

TextEncoding encodingOf(const QByteArray &bytes)
{
    if (bytes.startsWith("\xff\xfe")) return TextEncoding::Utf16LE;
    if (bytes.startsWith("\xfe\xff")) return TextEncoding::Utf16BE;
    return TextEncoding::Utf8;
}

QStringConverter::Encoding codec(TextEncoding encoding)
{
    switch (encoding) {
    case TextEncoding::Utf16LE: return QStringConverter::Utf16LE;
    case TextEncoding::Utf16BE: return QStringConverter::Utf16BE;
    default: return QStringConverter::Utf8;
    }
}

bool containsBinaryControls(const QByteArray &bytes)
{
    return std::any_of(bytes.cbegin(), bytes.cend(), [](unsigned char ch) {
        return ch < '\t' || (ch > '\r' && ch < ' ') || ch == 0x7f;
    });
}

#ifdef Q_OS_WIN
// Windows code page 54936 covers GBK and GB2312 as well as GB18030.
constexpr UINT chinese=54936;
QString fromChinese(QByteArrayView bytes)
{
    if (bytes.isEmpty() || bytes.size()>std::numeric_limits<int>::max()) return {};
    const int n=MultiByteToWideChar(chinese,MB_ERR_INVALID_CHARS,bytes.data(),int(bytes.size()),nullptr,0);
    if (!n) return {};
    QString text(n,Qt::Uninitialized);
    if (MultiByteToWideChar(chinese,MB_ERR_INVALID_CHARS,bytes.data(),int(bytes.size()),
                            reinterpret_cast<wchar_t *>(text.data()),n)!=n) return {};
    return text;
}

QByteArray toChinese(const QString &text)
{
    if (text.isEmpty() || text.size()>std::numeric_limits<int>::max()) return {};
    const auto *data=reinterpret_cast<const wchar_t *>(text.utf16());
    const int n=WideCharToMultiByte(chinese,0,data,int(text.size()),nullptr,0,nullptr,nullptr);
    if (!n) return {};
    QByteArray bytes(n,Qt::Uninitialized);
    if (WideCharToMultiByte(chinese,0,data,int(text.size()),bytes.data(),n,nullptr,nullptr)!=n) return {};
    return bytes;
}
#elif defined(Q_OS_MACOS)
// Apple's iconv can lose supplementary characters on a GB18030 round trip.
// Use Core Foundation without a substitution byte and verify both directions.
constexpr CFStringEncoding chinese=kCFStringEncodingGB_18030_2000;
QString fromChinese(QByteArrayView bytes)
{
    if (bytes.isEmpty()) return {};
    const auto string=CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8 *>(bytes.data()),bytes.size(),chinese,false);
    if (!string) return {};
    const auto text=QString::fromCFString(string);
    CFRelease(string);
    return text;
}

QByteArray toChinese(const QString &text)
{
    if (text.isEmpty()) return {};
    const auto string=text.toCFString();
    if (!string) return {};
    const auto data=CFStringCreateExternalRepresentation(kCFAllocatorDefault,string,chinese,0);
    CFRelease(string);
    if (!data) return {};
    const auto bytes=QByteArray::fromCFData(data);
    CFRelease(data);
    return bytes;
}
#else
// Use the system codec even when Qt was built without ICU. Both encodings
// are stateless. Reject invalid, incomplete and non-reversible conversions.
QByteArray convert(QByteArrayView input,const char *to,const char *from)
{
    if (input.isEmpty()) return {};
    const auto codec=iconv_open(to,from);
    if (codec==iconv_t(-1)) return {};
    const auto close=qScopeGuard([codec]{ iconv_close(codec); });
    char *source=const_cast<char *>(input.data());
    size_t remaining=size_t(input.size());
    QByteArray result;
    result.reserve(input.size());
    while (remaining) {
        char buffer[16384];
        char *out=buffer;
        size_t available=sizeof(buffer);
        const auto status=iconv(codec,&source,&remaining,&out,&available);
        if (status!=0 && (status!=size_t(-1) || errno!=E2BIG || out==buffer)) return {};
        result.append(buffer,out-buffer);
    }
    return result;
}

QString fromChinese(QByteArrayView bytes)
{
    return QString::fromUtf8(convert(bytes,"UTF-8","GB18030"));
}

QByteArray toChinese(const QString &text)
{
    return convert(text.toUtf8(),"GB18030","UTF-8");
}
#endif

bool decodeChinese(const QByteArray &bytes,bool complete,QString &text)
{
    if (bytes.startsWith(utf8Bom)) return false;
    // A valid UTF-8 prefix followed by a truncated code point is not evidence
    // of another encoding. Never reinterpret such a file as editable GB text.
    if (complete) {
        QStringDecoder probe(QStringConverter::Utf8);
        const QString ignored=probe(bytes);
        if (!probe.hasError()) return false;
    }
    for (int tail=0;tail<=(complete ? 0 : 3) && tail<bytes.size();++tail) {
        const auto sample=QByteArrayView(bytes).chopped(tail);
        auto decoded=fromChinese(sample);
        if (decoded.isEmpty()) continue;
        // Require positive evidence of Chinese text, not just arbitrary high
        // bytes that the system codec could map to Unicode.
        int han=0;
        for (const auto c:decoded) {
            if (c.script()==QChar::Script_Han) ++han;
            if (c==QChar::ReplacementCharacter || (c.unicode()>=0x80 && c.unicode()<0xa0)) return false;
        }
        const bool commonPair=bytes.size()==2 && quint8(bytes[0])>=0xb0 && quint8(bytes[0])<=0xf7
                            && quint8(bytes[1])>=0xa1 && quint8(bytes[1])<=0xfe;
        if (complete && han<(commonPair ? 1 : 2)) return false;
        if (sample!=toChinese(decoded)) return false;
        text=std::move(decoded);
        return true;
    }
    return false;
}

bool decodeText(const QByteArray &bytes, bool complete, QString &text,TextEncoding *detected=nullptr)
{
    const auto encoding = encodingOf(bytes);
    if (detected) *detected=encoding;
    if (encoding == TextEncoding::Utf8 && (containsBinaryControls(bytes) ||
        bytes.startsWith("%PDF-") || bytes.startsWith("GIF89a") || bytes.startsWith("GIF87a")))
        return false;
    // A prefix can end partway through a multi-byte character. At EOF incomplete
    // characters are an error, so never substitute U+FFFD on an editable read.
    QStringDecoder decoder(codec(encoding), complete ? QStringDecoder::Flag::Stateless
                                                      : QStringDecoder::Flag::Default);
    text = decoder(bytes);
    if (decoder.hasError()) {
        if (encoding==TextEncoding::Utf8 && decodeChinese(bytes,complete,text)) {
            if (detected) *detected=TextEncoding::Gb18030;
            return true;
        }
        return false;
    }
    if (encoding == TextEncoding::Utf8) return true;
    if (!complete && !text.isEmpty() && text.back().isHighSurrogate()) text.chop(1);
    return (!complete || bytes.size() % 2 == 0) && text.isValidUtf16() &&
           !containsBinaryControls(text.toUtf8());
}

QList<LineEnding> scanBreaks(QStringView text)
{
    QList<LineEnding> breaks;
    if (!text.contains(u'\r') && !text.contains(QChar::ParagraphSeparator))
        return breaks;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] == '\n') {
            breaks.append(LineEnding::LF);
        } else if (text[i] == QChar::ParagraphSeparator) {
            breaks.append(LineEnding::Paragraph);
        } else if (text[i] == '\r') {
            const bool pair = i + 1 < text.size() && text[i + 1] == '\n';
            breaks.append(pair ? LineEnding::CRLF : LineEnding::CR);
            i += pair;
        }
    }
    return breaks;
}

void keepMixedEndings(TextFile &file, const QList<LineEnding> &breaks)
{
    if (std::any_of(breaks.begin(), breaks.end(), [&](LineEnding e) { return e != file.ending; })) {
        file.baseline = file.text;
        file.breaks = breaks;
    } else {
        file.baseline.clear();
        file.breaks.clear();
    }
}

QString withLineEndings(const TextFile &file, QList<LineEnding> &breaks)
{
    if (file.breaks.isEmpty()) {
        auto result = file.text;
        if (file.ending == LineEnding::CRLF)
            result.replace("\n", "\r\n");
        if (file.ending == LineEnding::CR)
            result.replace('\n', '\r');
        if (file.ending == LineEnding::Paragraph)
            result.replace('\n',QChar::ParagraphSeparator);
        return result;
    }
    const auto lines = file.text.split('\n');
    const auto edits = lineDiff(file.baseline.split('\n'), lines);
    int old = 0;
    auto next = [&] { breaks.append(file.breaks.value(old++, file.ending)); };
    for (const auto &edit : edits) {
        while (old < edit.oldStart)
            next();
        for (int i = 0; i < edit.newCount; ++i) {
            if (i < edit.oldCount)
                next();
            else
                breaks.append(file.ending);
        }
        old = edit.oldStart + edit.oldCount;
    }
    while (breaks.size() + 1 < lines.size())
        next();
    breaks.resize(lines.size() - 1);
    QString result;
    for (int i = 0; i < lines.size(); ++i) {
        result.append(lines[i]);
        if (i < breaks.size())
            result.append(breaks[i] == LineEnding::CRLF ? "\r\n" : breaks[i] == LineEnding::CR ? "\r" :
                         breaks[i] == LineEnding::Paragraph ? "\u2029" : "\n");
    }
    return result;
}

} // namespace

bool isTextFile(const QString &path)
{
    if (!QFileInfo(path).isFile()) return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const auto prefix = file.read(probeSize);
    QString text;
    return file.error() == QFileDevice::NoError && decodeText(prefix, file.atEnd(), text);
}

QString encodingName(const TextFile &file)
{
    if (file.encoding == TextEncoding::Utf16LE) return QStringLiteral("UTF-16 LE");
    if (file.encoding == TextEncoding::Utf16BE) return QStringLiteral("UTF-16 BE");
    if (file.encoding == TextEncoding::Gb18030) return QStringLiteral("GB18030");
    return file.bom ? QStringLiteral("UTF-8 BOM") : QStringLiteral("UTF-8");
}

bool readFile(const QString &path, TextFile &out, QString &error)
{
    error.clear();
    // Opening a FIFO can block the GUI indefinitely. Desktop file managers
    // and command-line arguments are not limited to regular files.
    const QFileInfo info(path);
    if (info.exists() && !info.isFile()) {
        error=QObject::tr("请选择普通文件。");
        return false;
    }
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly)) {
        error = QObject::tr("无法打开文件「%1」\n%2").arg(path, source.errorString());
        return false;
    }
    if (source.size() > probeSize) {
        QString prefix;
        if (!decodeText(source.peek(probeSize), false, prefix)) {
            error = QObject::tr("无法识别「%1」的文本编码，或文件包含二进制数据。").arg(path);
            return false;
        }
    }
    const auto bytes = source.readAll();
    if (source.error() != QFileDevice::NoError) {
        error = QObject::tr("读取文件「%1」失败\n%2").arg(path, source.errorString());
        return false;
    }
    QString text;
    TextEncoding encoding;
    if (!decodeText(bytes, true, text,&encoding)) {
        error = QObject::tr("无法识别「%1」的文本编码，或文件包含二进制数据。").arg(path);
        return false;
    }

    const auto breaks = scanBreaks(text);
    // QTextDocument uses U+2029 internally for every paragraph boundary. Save
    // the original form before passing the text to any editing widget.
    text.replace("\r\n", "\n").replace('\r', '\n').replace(QChar::ParagraphSeparator,'\n');
    const bool bom=encoding==TextEncoding::Utf16LE || encoding==TextEncoding::Utf16BE || bytes.startsWith(utf8Bom);
    out = {text, breaks.value(0, LineEnding::LF), bom,
           QCryptographicHash::hash(bytes, hashAlgorithm)};
    out.encoding = encoding;
    keepMixedEndings(out, breaks);
    return true;
}

bool writeFile(const QString &path, TextFile &file, QString &error)
{
    error.clear();
    const QFileInfo info(path);
    if (info.exists() && !info.isFile()) {
        error=QObject::tr("请选择普通文件。");
        return false;
    }
    QList<LineEnding> breaks;
    const auto text = withLineEndings(file, breaks);
    if (!text.isValidUtf16() || containsBinaryControls(text.toUtf8())) {
        error = QObject::tr("文档包含无效字符，无法安全保存。");
        return false;
    }

    QByteArray bytes;
    if (file.encoding==TextEncoding::Gb18030) {
        bytes=toChinese(text);
        if (fromChinese(bytes)!=text) {
            error=QObject::tr("无法用原编码完整保存此文档。");
            return false;
        }
    } else {
        QStringEncoder encoder(codec(file.encoding));
        bytes = encoder(text);
        if (file.encoding != TextEncoding::Utf8)
            bytes.prepend(file.encoding == TextEncoding::Utf16LE ? "\xff\xfe" : "\xfe\xff");
        else if (file.bom)
            bytes.prepend(utf8Bom);
    }

    for (int attempt=0;;++attempt) {
        QSaveFile target(path);
        const bool staged=target.open(QIODevice::WriteOnly) && target.write(bytes)==bytes.size();
        if (staged && target.commit()) break;
#ifdef Q_OS_WIN
        // A reader can briefly deny replacement even on a writable file.
        // Keep using an atomic save and never retry over a changed version.
        if (staged && attempt<3 && info.isFile() && info.isWritable() && !file.digest.isEmpty() &&
            (target.error()==QFileDevice::RenameError || target.error()==QFileDevice::PermissionsError)) {
            QThread::msleep(8u<<attempt);
            if (!changedOnDisk(path,file.digest)) continue;
        }
#endif
        error = QObject::tr("保存文件「%1」失败\n%2").arg(path, target.errorString());
        return false;
    }
    file.digest = QCryptographicHash::hash(bytes, hashAlgorithm);
    keepMixedEndings(file, breaks);
    return true;
}

bool changedOnDisk(const QString &path, const QByteArray &digest)
{
    if (!QFileInfo(path).isFile()) return true;
    QFile source(path);
    QCryptographicHash hash(hashAlgorithm);
    return !source.open(QIODevice::ReadOnly) || !hash.addData(&source)
        || source.error() != QFileDevice::NoError || hash.result() != digest;
}

QString lineEndingName(LineEnding ending)
{
    switch (ending) {
    case LineEnding::CRLF: return QStringLiteral("CRLF");
    case LineEnding::CR: return QStringLiteral("CR");
    case LineEnding::Paragraph: return QStringLiteral("PS");
    case LineEnding::LF: return QStringLiteral("LF");
    }
    return {};
}

} // namespace inkk
