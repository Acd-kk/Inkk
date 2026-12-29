#include "export.h"
#include "documents/package.h"
#include "render/textstyle.h"
#include "render/pagemetrics.h"
#include <QUrl>
#include <QRegularExpression>

namespace inkk {
namespace {
const QString prolog = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>";
const QString word = "http://schemas.openxmlformats.org/wordprocessingml/2006/main";
const QString relations = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
const QString relStart = "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">";
const QString namespaces = QStringLiteral(R"xml(
 xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"
 xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"
 xmlns:m="http://schemas.openxmlformats.org/officeDocument/2006/math"
 xmlns:wp="http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing"
 xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main"
 xmlns:pic="http://schemas.openxmlformats.org/drawingml/2006/picture")xml");

QString xml(QString value)
{
    static const QRegularExpression invalid(R"([\x00-\x08\x0B\x0C\x0E-\x1F\x{FFFE}\x{FFFF}])");
    return value.remove(invalid).toHtmlEscaped();
}

QString num(int n) { return QString::number(n); }
QString hex(const QColor &c) { return c.name().mid(1).toUpper(); }
QString val(const QString &key,const QString &value) { return "<w:"+key+" w:val=\""+xml(value)+"\"/>"; }
QString size(int px) { return val("sz",num(qRound(px*1.5))); }
QString color(const QColor &c) { return val("color",hex(c)); }
QString fill(const QColor &c) { return "<w:shd w:val=\"clear\" w:fill=\""+hex(c)+"\"/>"; }
QString edge(QString side,QColor c,int width)
{
    return "<w:"+side+" w:val=\"single\" w:sz=\""+num(width)+"\" w:space=\"4\" w:color=\""+hex(c)+"\"/>";
}
QString font(const QString &family,bool mono=false)
{
    const auto ascii = family.isEmpty() ? (mono ? "Consolas" : "Calibri") : xml(family);
    const auto east = family.isEmpty() || mono ? "Microsoft YaHei" : xml(family);
    return "<w:rFonts w:ascii=\""+ascii+"\" w:hAnsi=\""+ascii+"\" w:eastAsia=\""+east+"\"/>";
}

QString run(const QString &text, const QString &style = {})
{
    auto s = xml(text).replace("\n","</w:t><w:br/><w:t xml:space=\"preserve\">")
                      .replace("\t","</w:t><w:tab/><w:t xml:space=\"preserve\">");
    return "<w:r><w:rPr>"+style+"</w:rPr><w:t xml:space=\"preserve\">"+s+"</w:t></w:r>";
}

QString paragraph(const QString &body,const QString &style = {})
{
    return "<w:p><w:pPr>"+style+"</w:pPr>"+body+"</w:p>";
}

QString relationship(QString id,QString type,QString target,bool external = false)
{
    return "<Relationship Id=\""+id+"\" Type=\""+relations+"/"+type+"\" Target=\""+xml(target)+"\""
         +(external ? " TargetMode=\"External\"" : "")+"/>";
}

QString styles(const WritingStyle &s)
{
    const auto &t = s.colors;
    QString result = "<w:styles xmlns:w=\""+word+"\">"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\">"
        "<w:name w:val=\"Normal\"/><w:qFormat/><w:pPr><w:spacing w:after=\"110\" w:line=\""
        +num(qRound(s.leading*2.4))+"\" w:lineRule=\"auto\"/></w:pPr>"
        "<w:rPr>"+font(s.bodyFamily)+color(t.ink)+size(s.size)+"</w:rPr></w:style>";
    for (int k=1;k<=6;++k) {
        result += "<w:style w:type=\"paragraph\" w:styleId=\"Heading"+num(k)+"\">"
            "<w:name w:val=\"heading "+num(k)+"\"/>"
            "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/>"
            "<w:pPr><w:keepNext/><w:keepLines/><w:spacing w:before=\"300\" w:after=\"120\" w:line=\"292\"/>"
            +val("outlineLvl",num(k-1))+"</w:pPr><w:rPr><w:b/>"+color(t.title)+size(s.headingSize(k))+"</w:rPr></w:style>";
    }
    result += "<w:style w:type=\"paragraph\" w:styleId=\"Code\"><w:name w:val=\"Code\"/>"
        "<w:basedOn w:val=\"Normal\"/><w:pPr>"+fill(t.card)+
        "<w:spacing w:before=\"0\" w:after=\"0\" w:line=\"300\"/><w:ind w:left=\"160\" w:right=\"160\"/></w:pPr>"
        "<w:rPr>"+font(s.codeFamily,true)+size(s.size-2)+"</w:rPr></w:style>";
    return result+"</w:styles>";
}

QString numbering()
{
    QString result = "<w:numbering xmlns:w=\""+word+"\">";
    for (int id : {0,1}) {
        result += "<w:abstractNum w:abstractNumId=\""+num(id)+"\"><w:multiLevelType w:val=\"multilevel\"/>";
        for (int lvl=0;lvl<9;++lvl) {
            result += "<w:lvl w:ilvl=\""+num(lvl)+"\">"+val("start","1")+val("numFmt",id ? "decimal" : "bullet")
                +val("lvlText",id ? "%"+num(lvl+1)+"." : "•")+val("lvlJc","left")+
                "<w:pPr><w:ind w:left=\""+num(420*(lvl+1))+"\" w:hanging=\"380\"/></w:pPr></w:lvl>";
        }
        result += "</w:abstractNum>";
    }
    return result;
}

class Writer
{
    const Publication &book;
    const WritingStyle &s;
    const Theme &t;
    Package zip;
    QString rels = relStart;
    int rel = 0;
    int drawing = 0;
    int nextList = 0;
    int currentList = 0;
    int listDepth = -1;
    QString lists = numbering();
    QHash<QString,int> bookmarks;
    QHash<int,QString> images;
    QHash<int,QString> vectors;

    QString link(QString type,QString path,bool external=false)
    {
        QString name = "rId"+num(++rel);
        rels += relationship(name,type,path,external);
        return name;
    }

    QString image(const Run &run,int maxWidth)
    {
        const int id=run.figure;
        const auto &asset = book.assets[id];
        const auto &fig = asset.figure;
        if (asset.type == FigureType::Math || asset.type == FigureType::InlineMath) {
            auto math = officeMath(fig.mathml,asset.type == FigureType::Math);
            if (!math.isEmpty()) return math;
        }
        if (!images.contains(id)) {
            const auto file = "media/image"+num(id+1)+".png";
            images.insert(id,link("image",file));
            zip.add("word/"+file,pngBytes(fig.pixels));
            if (asset.type!=FigureType::Image && !fig.svg.isEmpty()) {
                const auto vector="media/image"+num(id+1)+".svg";
                vectors.insert(id,link("image",vector));
                zip.add("word/"+vector,fig.svg);
            }
        }
        // Retain the PNG relationship for readers without the Office SVG extension.
        QString svg;
        if (vectors.contains(id)) svg=QStringLiteral(R"xml(<a:extLst>
<a:ext uri="{96DAC541-7B7A-43D3-8B79-37D633B846F1}">
<asvg:svgBlip xmlns:asvg="http://schemas.microsoft.com/office/drawing/2016/SVG/main" r:embed="%1"/>
</a:ext></a:extLst>)xml").arg(vectors.value(id));
        auto sz = fig.size;
        if (asset.type == FigureType::InlineMath) sz=inlineMathSize(sz,s.size,maxWidth);
        if (sz.width()>maxWidth || sz.height()>820) sz.scale(qMax(maxWidth,10),820,Qt::KeepAspectRatio);
        const auto w = num(qMax(1,qRound(9525*sz.width()))),h = num(qMax(1,qRound(9525*sz.height())));
        return QStringLiteral(R"xml(<w:r><w:drawing><wp:inline distT="0" distB="0" distL="0" distR="0">
<wp:extent cx="%1" cy="%2"/><wp:docPr id="%3" name="Image %3" descr="%4"/>
<wp:cNvGraphicFramePr><a:graphicFrameLocks noChangeAspect="1"/></wp:cNvGraphicFramePr>
<a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/picture"><pic:pic>
<pic:nvPicPr><pic:cNvPr id="%3" name="Image %3"/><pic:cNvPicPr/></pic:nvPicPr>
<pic:blipFill><a:blip r:embed="%5">%6</a:blip><a:stretch><a:fillRect/></a:stretch></pic:blipFill>
<pic:spPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="%1" cy="%2"/></a:xfrm>
<a:prstGeom prst="rect"><a:avLst/></a:prstGeom></pic:spPr></pic:pic>
</a:graphicData></a:graphic></wp:inline></w:drawing></w:r>)xml")
            .arg(w,h,num(++drawing),xml(run.text.left(256)),images[id],svg);
    }

    QString inlines(const QList<Run> &runs,bool strong=false,bool done=false,int maxWidth=610)
    {
        QString out;
        for (const auto &r : runs) {
            if (r.figure>=0 && book.assets[r.figure].figure.valid()) {
                out += image(r,maxWidth);
                continue;
            }
            QString style;
            if (r.has(Mark::Code)) style += font(s.codeFamily,true);
            if (strong || r.has(Mark::Bold)) style += "<w:b/>";
            if (r.has(Mark::Italic)) style += "<w:i/>";
            if (done || r.has(Mark::Strike)) style += "<w:strike/>";
            if (!r.link.isEmpty() || r.has(Mark::Code)) style += color(t.link);
            else if (done) style += color(t.subtle);
            if (r.has(Mark::Code)) style += size(s.size-1);
            if (!r.link.isEmpty() || r.has(Mark::Underline)) style += val("u","single");
            if (r.has(Mark::Code)) style += fill(t.code);
            if (r.has(Mark::Highlight)) style += fill(t.dark ? QColor("#70592a") : QColor("#fff0ac"));
            if (r.has(Mark::Super) || r.has(Mark::Footnote)) style += val("vertAlign","superscript");
            if (r.has(Mark::Sub)) style += val("vertAlign","subscript");
            auto data = run(r.text,style);
            const auto url = QUrl(r.link);
            if (r.link.startsWith('#') && bookmarks.contains(url.fragment()))
                data = "<w:hyperlink w:anchor=\"Inkk"+num(bookmarks[url.fragment()])+"\">"+data+"</w:hyperlink>";
            else if (!r.link.isEmpty() && !r.link.startsWith('#'))
                data = "<w:hyperlink r:id=\""+link("hyperlink",r.link,true)+"\">"+data+"</w:hyperlink>";
            out += data;
        }
        return out;
    }

    QString table(const Section &part)
    {
        const int cols = part.alignments.size();
        if (cols<1) return {};
        QString data = "<w:tbl><w:tblPr><w:tblW w:w=\"5000\" w:type=\"pct\"/><w:tblBorders>";
        for (auto side : {"top","left","bottom","right","insideH","insideV"}) data += edge(side,t.border,6);
        data += "</w:tblBorders><w:tblCellMar><w:top w:w=\"64\" w:type=\"dxa\"/><w:left w:w=\"96\" w:type=\"dxa\"/>"
                "<w:bottom w:w=\"64\" w:type=\"dxa\"/><w:right w:w=\"96\" w:type=\"dxa\"/></w:tblCellMar></w:tblPr>"
                "<w:tblGrid>";
        // Match the reader's measured widths. Word lengths are in twips
        // (15 per logical pixel). Round edges so the grid fills the page.
        constexpr int available=11906-2*1320;
        constexpr int padding=96;
        const auto widths=tableWidths(book,part,available/15.);
        QList<int> grid;
        qreal edgePosition=0;
        for (auto width:widths) {
            const int start=qRound(edgePosition);
            edgePosition+=width*15;
            grid.append(qRound(edgePosition)-start);
            data += "<w:gridCol w:w=\""+num(grid.last())+"\"/>";
        }
        data += "</w:tblGrid>";
        for (int i=0;i<part.cells.size();++i) {
            data += "<w:tr>";
            if (!i) data += "<w:trPr><w:tblHeader/></w:trPr>";
            for (int j=0;j<cols;++j) {
                const auto side = part.alignments[j] == Qt::AlignHCenter ? "center" :
                                  part.alignments[j] == Qt::AlignRight ? "right" : "left";
                data += "<w:tc><w:tcPr><w:tcW w:w=\""+num(grid[j])+"\" w:type=\"dxa\"/>"+
                        fill(i?t.paper:t.card)+"</w:tcPr>"+
                        paragraph(inlines(part.cells[i][j],i==0,false,qMax(1,(grid[j]-padding*2)/15)),
                                  "<w:spacing w:before=\"0\" w:after=\"0\"/>"+val("jc",side))+"</w:tc>";
            }
            data += "</w:tr>";
        }
        return data+"</w:tbl>";
    }

    QString code(const Section &part)
    {
        QString out;
        if (!book.literal && !part.block.info.isEmpty())
            out += paragraph(run(part.block.info,color(t.subtle)+size(12)),val("pStyle","Code")+"<w:keepNext/>");
        const auto lines = part.text.split('\n');
        CodeState state=CodeState::None;
        for (const auto &line : lines) {
            const auto formats = codeFormats(line,part.block.info,s,&state);
            QString data;
            int pos = 0;
            for (const auto &span : formats) {
                if (span.start>pos) data += run(line.mid(pos,span.start-pos));
                data += run(line.mid(span.start,span.length),color(span.format.foreground().color()));
                pos = span.start+span.length;
            }
            if (pos<line.size()) data += run(line.mid(pos));
            out += paragraph(data,val("pStyle","Code"));
        }
        return out;
    }

    QString section(const Section &part)
    {
        const auto &b = part.block;
        if (!b.list() || b.kind==Kind::Task || part.spaced) currentList=0;
        if (b.kind == Kind::Code || b.kind == Kind::Metadata) return code(part);
        if (b.kind == Kind::Table) return table(part);
        QString style,contents;
        if (b.kind == Kind::Heading) style = val("pStyle","Heading"+num(b.depth));
        else if (page::indented(s,b,part.text))
            style = "<w:ind w:firstLine=\""+num(s.size*30)+"\" w:firstLineChars=\"200\"/>";
        else if (b.kind == Kind::Rule)
            style = "<w:pBdr>"+edge("bottom",t.border,8)+"</w:pBdr><w:spacing w:line=\"80\"/>";
        else if (b.kind == Kind::Callout || b.kind == Kind::Quote) {
            const auto accent = calloutColor(b.info,t);
            style = "<w:pBdr>"+edge("left",accent,22)+"</w:pBdr>"+fill(t.mix(t.paper,accent,.075))
                   +"<w:ind w:left=\"240\" w:right=\"120\"/>";
            if (b.kind == Kind::Callout)
                contents = run(calloutLabel(b.info)+"\n","<w:b/>"+color(accent));
        } else if (b.kind == Kind::Task) {
            contents = run(b.info == "[ ]" ? "☐  " : "☑  ",font("Segoe UI Symbol")+color(t.accent));
            style = "<w:ind w:left=\""+num(420*(qMin(9,b.depth)+1))+"\" w:hanging=\"380\"/>";
        } else if (b.kind == Kind::Number || b.kind == Kind::Bullet) {
            const int type = b.kind == Kind::Number ? 2 : 1;
            const int depth = qBound(0,b.depth,8);
            if (currentList!=type || listDepth!=b.depth) {
                currentList = type;
                listDepth=b.depth;
                lists += "<w:num w:numId=\""+num(++nextList)+"\">"+val("abstractNumId",num(type-1));
                if (type==2)
                    lists += "<w:lvlOverride w:ilvl=\""+num(depth)+"\">"+val("startOverride",b.info.chopped(1))+"</w:lvlOverride>";
                lists += "</w:num>";
            }
            style = "<w:numPr>"+val("ilvl",num(depth))+val("numId",num(nextList))+"</w:numPr>";
        } else if (b.kind == Kind::Footnote) {
            contents = run("["+b.info+"]  ",color(t.accent)+size(s.size-2));
        } else if (b.figure()) style = val("jc","center");
        contents += inlines(part.runs,false,b.kind==Kind::Task && b.info!="[ ]");
        if (!part.id.isEmpty()) {
            const auto id = num(bookmarks[part.id]);
            contents = "<w:bookmarkStart w:id=\""+id+"\" w:name=\"Inkk"+id+"\"/>"+contents+
                       "<w:bookmarkEnd w:id=\""+id+"\"/>";
        }
        return paragraph(contents,style);
    }

    void add(QString path, QString text)
    {
        zip.add(path,(prolog+text).toUtf8());
    }

public:
    explicit Writer(const Publication &p):book(p),s(p.style),t(s.colors) {}
    QByteArray create()
    {
        add("[Content_Types].xml",QStringLiteral(R"xml(<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
<Default Extension="xml" ContentType="application/xml"/>
<Default Extension="png" ContentType="image/png"/>
<Default Extension="svg" ContentType="image/svg+xml"/>
<Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/>
<Override PartName="/word/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml"/>
<Override PartName="/word/numbering.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.numbering+xml"/>
</Types>)xml"));
        add("_rels/.rels",relStart+relationship("rId1","officeDocument","word/document.xml")+"</Relationships>");
        link("styles","styles.xml");
        link("numbering","numbering.xml");
        QString doc = "<w:document"+namespaces+"><w:background w:color=\""+hex(t.paper)+"\"/><w:body>";
        int id = 0;
        for (const auto &part : book.sections)
            if (!part.id.isEmpty()) bookmarks.insert(part.id,++id);
        for (const auto &part : book.sections) doc+=section(part);
        doc += "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/><w:pgMar w:top=\"1320\" w:right=\"1320\" "
               "w:bottom=\"1320\" w:left=\"1320\" w:header=\"720\" w:footer=\"720\" w:gutter=\"0\"/>"
               "</w:sectPr></w:body></w:document>";
        add("word/document.xml",doc);
        add("word/_rels/document.xml.rels",rels+"</Relationships>");
        add("word/styles.xml",styles(s));
        add("word/numbering.xml",lists+"</w:numbering>");
        return zip.finish();
    }
};
} // namespace

QByteArray wordFile(const Publication &book)
{
    return Writer(book).create();
}

} // namespace inkk
