#pragma once
#include "ui/theme.h"
#include <QImage>
#include <QList>

class QTextDocument;

namespace inkk {

enum class PreviewKind { Details, Picture, Word, Slides, Spreadsheet, Archive, Pdf };

struct FilePreview {
    PreviewKind kind = PreviewKind::Details;
    QString html;  // Constructed locally from escaped text, never external HTML.
    QString message;
    QList<QImage> images;
    QImage page;
    int pageNumber = 0;
    int pages = 1;
    bool paged() const { return kind==PreviewKind::Pdf && pages>1; }
};

bool previewFormat(const QString &path);
bool openWithDefaultApplication(const QString &path);
FilePreview loadFilePreview(const QString &path, const WritingStyle &style, int page = 0);
FilePreview loadPdfPage(const QString &path,int page);
void showFilePreview(QTextDocument *document,const FilePreview &file,const QString &path,
                     const WritingStyle &style,QSize viewport,qreal zoom,int verticalMargin = 0);
} // namespace inkk
