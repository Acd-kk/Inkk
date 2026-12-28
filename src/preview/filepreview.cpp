#include "filepreview.h"
#include "documents/archive.h"

#include <QBuffer>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QLocale>
#include <QSet>
#include <QTextBlockFormat>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextImageFormat>
#include <QTextFrame>
#include <QUrl>

namespace inkk {

FilePreview officePreview(Archive &archive,const WritingStyle &style);
QImage scaledImage(QImageReader &reader,int maximum)
{
    reader.setAutoTransform(true);
    const auto original=reader.size();
    if (!original.isValid() || original.isEmpty() || original.width()>80000 || original.height()>80000)
        return {};
    if (qMax(original.width(),original.height())>maximum)
        reader.setScaledSize(original.scaled(maximum,maximum,Qt::KeepAspectRatio));
    return reader.read();
}

namespace {
QString bytes(qint64 size)
{
    return QLocale().formattedDataSize(size,1,QLocale::DataSizeTraditionalFormat);
}

FilePreview archivePreview(Archive &archive,const WritingStyle &style)
{
    FilePreview result;
    result.kind=PreviewKind::Archive;
    QString &html=result.html;
    const auto &entries=archive.entries();
    html="<h2>"+QObject::tr("压缩包 · %1 项").arg(entries.size()).toHtmlEscaped()+"</h2>";
    html+="<table width=\"100%\" cellspacing=\"0\" cellpadding=\"6\">";
    int count=0;
    for (const auto &e:entries) {
        if (++count>1500) {
            html+="<tr><td colspan=\"2\">"+QObject::tr("仅预览前 %1 项").arg(1500)+"</td></tr>";
            break;
        }
        const auto face=count%2 ? style.colors.card : style.colors.paper;
        const auto size=e.name.endsWith('/') ? QString() : bytes(e.size);
        html+="<tr bgcolor=\""+face.name()+"\"><td>"+e.name.left(512).toHtmlEscaped()+
              "</td><td align=\"right\" nowrap>"+size.toHtmlEscaped()+"</td></tr>";
    }
    html+="</table>";
    return result;
}
} // namespace

bool previewFormat(const QString &path)
{
    static const QSet<QString> supported{
        "doc","docx","odt","xls","xlsx","ods","ppt","pptx","odp","pdf","zip",
        "png","jpeg","jpg","gif","bmp","webp","ico","tif","tiff","avif","heic"
    };
    return supported.contains(QFileInfo(path).suffix().toLower());
}

bool openWithDefaultApplication(const QString &path)
{
    // Never launch an executable, script, shortcut or arbitrary protocol from the file browser.
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.isJunction() || !previewFormat(path)) return false;
    return QDesktopServices::openUrl(QUrl::fromLocalFile(info.absoluteFilePath()));
}

FilePreview loadFilePreview(const QString &path,const WritingStyle &style,int page)
{
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly)) {
        FilePreview result;
        result.message=source.errorString();
        return result;
    }
    const auto magic=source.peek(16);
    if (magic.startsWith("%PDF-")) {
        source.close();
        return loadPdfPage(path,page);
    }
    if (magic.startsWith("PK\x03\x04") || magic.startsWith("PK\x05\x06")) {
        source.close();
        Archive archive(path);
        if (archive.valid()) {
            auto book=officePreview(archive,style);
            if (book.kind!=PreviewKind::Details || !book.message.isEmpty()) return book;
            return archivePreview(archive,style);
        }
    } else {
        QImageReader reader(&source);
        reader.setDecideFormatFromContent(true);
        if (reader.canRead()) {
            FilePreview result;
            result.page=scaledImage(reader,4096);
            if (!result.page.isNull()) {
                result.kind=PreviewKind::Picture;
                return result;
            }
        }
    }
    return {};
}

void showFilePreview(QTextDocument *doc,const FilePreview &file,const QString &path,
                     const WritingStyle &s,QSize viewport,qreal zoom,int verticalMargin)
{
    const int width=qMax(80,viewport.width()-2);
    const auto &colors=s.colors;
    doc->setUndoRedoEnabled(false);
    doc->setLayoutEnabled(false);
    doc->clear();
    doc->setDocumentMargin(file.page.isNull() ? 5 : 0);
    doc->setDefaultFont(s.body());
    doc->setTextWidth(width);
    if (!file.page.isNull()) {
        const auto &image=file.page;
        const bool pdf=file.kind==PreviewKind::Pdf;
        auto size=QSizeF(image.size());
        qreal scale=width/size.width();
        if (!pdf) scale=std::min({1.,scale,qMax(80,viewport.height()-6)/size.height()});
        size*=qBound(.01,scale*zoom,10.);
        const QUrl url("inkk-file:/page");
        doc->addResource(QTextDocument::ImageResource,url,image);
        QTextCursor cursor(doc);
        QTextBlockFormat block;
        block.setAlignment(Qt::AlignHCenter);
        auto root=doc->rootFrame()->frameFormat();
        root.setTopMargin(pdf ? 0 : qMax(0.,(viewport.height()-size.height()-6)/2.));
        doc->rootFrame()->setFrameFormat(root);
        cursor.setBlockFormat(block);
        QTextImageFormat picture;
        picture.setName(url.toString());
        picture.setWidth(size.width());
        picture.setHeight(size.height());
        cursor.insertImage(picture);
    } else {
        const auto font=qRound(s.size*zoom);
        QString sheet=QString("body {color:%1; font-size:%2px;} h1,h2,h3,h4,h5,h6 {color:%3;"
                              " margin: 18px 0 8px; font-weight:600;} h1 {font-size:%4px;}"
                              "h2 {font-size:%5px;} h3 {font-size:%6px;} p {margin: 0 0 9px;line-height:143%;}"
                              "table {border-collapse:collapse; margin:8px 0 14px;} th {background:%7;}"
                              "th,td {border:1px solid %8; vertical-align:middle;} td p,th p {margin:0;}"
                              ".hint {color:%9;}").arg(colors.ink.name()).arg(font).arg(colors.title.name())
                              .arg(qRound(font*1.75)).arg(qRound(font*1.36)).arg(qRound(font*1.14))
                              .arg(colors.card.name(),colors.border.name(),colors.subtle.name());
        QString html=file.html;
        if (html.isEmpty()) {
            const QFileInfo info(path);
            const auto hint=file.message.isEmpty() ? QObject::tr("此文件暂不支持内容预览。") : file.message;
            html="<h2>"+info.fileName().toHtmlEscaped()+"</h2><p>"+hint.toHtmlEscaped()+
                 "</p><p class=\"hint\">"+bytes(info.size()).toHtmlEscaped()+"<br>"+
                 QDir::toNativeSeparators(info.absolutePath()).toHtmlEscaped()+"</p>";
        }
        for (int i=0;i<file.images.size();++i)
            doc->addResource(QTextDocument::ImageResource,QUrl("inkk-file:/media/"+QString::number(i)),file.images[i]);
        doc->setHtml("<html><head><style>"+sheet+"</style></head><body>"+html+"</body></html>");
        if (verticalMargin) {
            auto frame=doc->rootFrame()->frameFormat();
            frame.setTopMargin(verticalMargin);
            frame.setBottomMargin(verticalMargin);
            doc->rootFrame()->setFrameFormat(frame);
        }
        if (!file.images.isEmpty()) {
            // Qt scales text with the stylesheet but leaves embedded diagrams
            // and inline equations at their original pixel size.
            struct Replacement { int pos,length; QTextImageFormat format; };
            QList<Replacement> scaled;
            for (auto block=doc->begin();block.isValid();block=block.next()) {
                for (auto it=block.begin();!it.atEnd();++it) {
                    const auto part=it.fragment();
                    if (!part.charFormat().isImageFormat()) continue;
                    auto image=part.charFormat().toImageFormat();
                    if (image.width()<=0 || image.height()<=0) continue;
                    const auto factor=qMin(zoom,(width-12)/image.width());
                    if (qFuzzyCompare(factor,1.)) continue;
                    image.setWidth(image.width()*factor);
                    image.setHeight(image.height()*factor);
                    scaled.append({part.position(),part.length(),image});
                }
            }
            QTextCursor cursor(doc);
            for (const auto &[pos,length,image]:std::as_const(scaled)) {
                cursor.setPosition(pos);
                cursor.setPosition(pos+length,QTextCursor::KeepAnchor);
                cursor.setCharFormat(image);
            }
        }
    }
    doc->setLayoutEnabled(true);
    doc->setModified(false);
}
} // namespace inkk
