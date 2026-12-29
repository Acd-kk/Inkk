#include "export.h"
#include "pdfoutline.h"
#include "render/pagemetrics.h"

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QFileInfo>
#include <QPainter>
#include <QPdfWriter>
#include <QSaveFile>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <cmath>

namespace inkk {
namespace {

void draw(QPainter &p,QTextDocument &doc,const WritingStyle &style,QRectF bounds)
{
    const auto &t=style.colors;
    p.save();
    p.setClipRect(bounds);
    QAbstractTextDocumentLayout::PaintContext context;
    context.clip = bounds;
    context.palette.setColor(QPalette::Text,t.ink);
    context.palette.setColor(QPalette::Base,t.paper);
    context.palette.setColor(QPalette::Link,t.link);
    // QTextDocument paints the paragraph backgrounds itself. Extend the
    // left gutter for callouts in noninteractive publications.
    const int first=bounds.top()<=0 ? 0 : doc.documentLayout()->hitTest(bounds.topLeft(),Qt::FuzzyHit);
    for (auto b=doc.findBlock(qMax(0,first)); b.isValid(); b=b.next()) {
        const auto r = doc.documentLayout()->blockBoundingRect(b);
        if (r.top()>bounds.bottom()) break;
        const auto f = b.blockFormat();
        if (f.hasProperty(page::taskChecked)) {
            page::drawTaskMarker(p,b,r,style);
        } else if (f.boolProperty(page::horizontalRule)) {
            page::drawRule(p,QRectF(0,r.top(),bounds.width(),r.height()),t.border);
        } else if (f.intProperty(QTextFormat::BlockQuoteLevel)) {
            p.fillRect(QRectF(0,r.top()-5,bounds.width(),r.height()+10),f.background());
            p.fillRect(QRectF(0,r.top()-5,3,r.height()+10),f.property(QTextFormat::UserProperty+1).value<QColor>());
        } else if (f.hasProperty(QTextFormat::BlockCodeLanguage)) {
            p.fillRect(QRectF(0,r.top()-2,bounds.width(),r.height()+4),t.card);
        }
    }
    doc.documentLayout()->draw(&p,context);
    p.restore();
}

QByteArray toPng(const Publication &book,const ExportSettings &opts,QString &error)
{
    const int width = qBound(480,opts.imageWidth,1920);
    const int scale = qBound(1,opts.scale,3);
    const int pad = qRound(width*.08);
    QTextDocument doc;
    typesetDocument(&doc,book,width-2*pad);
    const auto height = qCeil(doc.size().height())+2*pad;
    if (height<=0 || qint64(height)*scale>32760 || qint64(width)*height*scale*scale > 75000000) {
        error = QObject::tr("长图超出尺寸限制，请降低倍率或导出为 PDF。");
        return {};
    }
    QImage image(width*scale,height*scale,QImage::Format_RGB32);
    if (image.isNull()) {
        error = QObject::tr("无法分配图像内存");
        return {};
    }
    image.fill(book.style.colors.paper);
    QPainter p(&image);
    p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing|QPainter::SmoothPixmapTransform);
    p.scale(scale,scale);
    p.translate(pad,pad);
    draw(p,doc,book.style,QRectF(0,-12,width-2*pad,height-2*pad+24));
    p.end();
    return pngBytes(image);
}

QByteArray toPdf(const Publication &book, const ExportSettings &opts, ExportResult &result)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QList<Bookmark> entries;
    {
        QPdfWriter writer(&buffer);
        writer.setResolution(192);
        writer.setTitle(book.title);
        writer.setCreator("Inkk");
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageMargins(QMarginsF(0,0,0,0));
        constexpr int pad = 66;
        const QSizeF paper(writer.width()/2.,writer.height()/2.);
        const auto page = paper-QSizeF(pad*2,pad*2);
        QTextDocument doc;
        typesetDocument(&doc,book,page.width());
        doc.setPageSize(page);
        // Qt lays out long documents lazily. Changing a heading's format
        // before the initial pagination finishes can leave every following
        // text block at zero height, silently dropping the end of the PDF.
        doc.documentLayout()->documentSize();
        // Keep headings together with at least the first line of the section.
        for (auto b=doc.begin(); b.isValid() && b.next().isValid(); b=b.next()) {
            auto f = b.blockFormat();
            if (!f.headingLevel()) continue;
            const auto r = doc.documentLayout()->blockBoundingRect(b);
            const double y = std::fmod(r.top(),page.height());
            if (y > 10 && page.height()-y-r.height() < book.style.size*3.) {
                f.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
                QTextCursor(b).setBlockFormat(f);
            }
        }
        const int pages = qMax(1,doc.pageCount());
        if (opts.contents) {
            for (auto b=doc.begin(); b.isValid(); b=b.next()) {
                const int level = b.blockFormat().headingLevel();
                if (!level) continue;
                const auto r = doc.documentLayout()->blockBoundingRect(b);
                const int pageNo = qBound(0,int(r.top()/page.height()),pages-1);
                const qreal y = qMax(0.,r.top()-pageNo*page.height()+pad-14);
                entries.append({b.text(),level,pageNo,(paper.height()-y)*72./96.});
            }
        }
        QPainter p;
        if (!p.begin(&writer)) return {};
        p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing|QPainter::SmoothPixmapTransform);
        for (int i=0;i<pages;++i) {
            if (i && !writer.newPage()) return {};
            p.save();
            p.scale(2,2);
            p.fillRect(QRectF({},paper),book.style.colors.paper);
            const auto top = i*page.height();
            p.translate(pad,pad-top);
            draw(p,doc,book.style,QRectF(QPointF(0,top),page));
            p.restore();
            p.save();
            p.scale(2,2);
            p.setPen(book.style.colors.subtle);
            p.setFont(book.style.body(12));
            p.drawText(QRectF(pad,paper.height()-52,page.width(),24),Qt::AlignCenter,
                       QString("%1   /   %2").arg(i+1).arg(pages));
            p.restore();
        }
        if (!p.end()) return {};
    }
    buffer.close();
    if (!attachOutline(bytes,entries))
        result.warnings.append(QObject::tr("PDF 已生成，但此版本的 Qt 无法附加章节书签。"));
    return bytes;
}

} // namespace

ExportResult exportFile(const QString &destination,const QString &source,const QString &directory,
                        const WritingStyle &style,const ExportSettings &opts)
{
    const auto suffix = QFileInfo(destination).suffix().toLower();
    const auto book = opts.fileLanguage.isEmpty() ? compose(source,directory,style)
                                                     : composeText(source,opts.fileLanguage,style);
    ExportResult result{{},book.warnings};
    QByteArray bytes;
    if (suffix == "html" || suffix == "htm") bytes = webPage(book,opts.contents).toUtf8();
    else if (suffix == "png") bytes = toPng(book,opts,result.error);
    else if (suffix == "pdf") bytes = toPdf(book,opts,result);
    else if (suffix == "docx") bytes = wordFile(book);
    else result.error = QObject::tr("不支持此导出格式");
    if (bytes.isEmpty()) {
        if (result.error.isEmpty()) result.error = QObject::tr("无法生成文件");
        return result;
    }
    QSaveFile file(destination);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
        result.error = file.errorString();
    return result;
}
} // namespace inkk
