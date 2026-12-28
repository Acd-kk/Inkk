#pragma once
#include "render/publication.h"

namespace inkk {

struct ExportSettings {
    bool contents = true;
    int imageWidth = 1080;
    int scale = 2;
    QString fileLanguage;
};

struct ExportResult {
    QString error;
    QStringList warnings;
    bool ok() const { return error.isEmpty(); }
};

ExportResult exportFile(const QString &destination, const QString &source, const QString &directory,
                        const WritingStyle &style, const ExportSettings &options = {});
QByteArray wordFile(const Publication &book);
QString officeMath(const QString &mathml, bool block);

} // namespace inkk
