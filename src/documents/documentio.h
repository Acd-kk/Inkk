#pragma once

#include <QByteArray>
#include <QString>
#include <QList>

namespace inkk {

enum class LineEnding { LF, CRLF, CR, Paragraph };
enum class TextEncoding { Utf8, Utf16LE, Utf16BE, Gb18030 };

struct TextFile {
    QString text; // Always LF in memory.
    LineEnding ending = LineEnding::LF;
    bool bom = false;
    QByteArray digest; // Last successfully read or saved bytes, including BOM and line endings.
    QString baseline;  // Retained only for documents with mixed line endings.
    QList<LineEnding> breaks;
    TextEncoding encoding = TextEncoding::Utf8;
};

// Probe a bounded prefix for drop targets, directory listings and Quick Look.
// readFile still validates the entire document before it can be edited.
bool isTextFile(const QString &path);
QString encodingName(const TextFile &file);
bool readFile(const QString &path, TextFile &out, QString &error);
bool writeFile(const QString &path, TextFile &file, QString &error);
bool changedOnDisk(const QString &path, const QByteArray &digest);
QString lineEndingName(LineEnding ending);

} // namespace inkk
