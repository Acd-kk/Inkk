#include "filepreview.h"
#include "documents/archive.h"
#include "render/typeset.h"

#include <QBuffer>
#include <QDir>
#include <QDomDocument>
#include <QImageReader>
#include <QRegularExpression>
#include <QUrl>
#include <QXmlStreamReader>
#include <algorithm>

namespace inkk {

QImage scaledImage(QImageReader &reader,int maximum);

namespace {
QDomElement rootOf(const QByteArray &xml)
{
    if (xml.isEmpty()) return {};
    QXmlStreamReader reader(xml);
    int depth=0, nodes=0;
#if QT_VERSION < QT_VERSION_CHECK(6, 5, 0)
    // Qt 6.4's DOM discards whitespace-only nodes, including a space
    // between separately formatted Word, PowerPoint or spreadsheet runs.
    QList<QPair<int,QString>> spaces;
    int textIndex=-1;
    bool inText=false;
#endif
    while (!reader.atEnd()) {
        const auto token=reader.readNext();
        if (token==QXmlStreamReader::DTD || token==QXmlStreamReader::EntityReference) return {};
        if (reader.isStartElement() && (++depth>72 || ++nodes>200000)) return {};
        if (reader.isEndElement()) --depth;
#if QT_VERSION < QT_VERSION_CHECK(6, 5, 0)
        if (reader.isStartElement()) {
            inText=reader.name()==u"t";
            if (inText) ++textIndex;
        } else if (reader.isEndElement()) inText=false;
        else if (inText && reader.isCharacters() && reader.isWhitespace())
            spaces.append({textIndex,reader.text().toString()});
#endif
    }
    if (reader.hasError()) return {};
    QDomDocument doc;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    if (!doc.setContent(xml,QDomDocument::ParseOptions(QDomDocument::ParseOption::UseNamespaceProcessing) |
                       QDomDocument::ParseOption::PreserveSpacingOnlyNodes)) return {};
#else
    if (!doc.setContent(xml,true)) return {};
    // Collect nodes before mutating the document. Each modification
    // invalidates the live QDomNodeList.
    const auto runs=doc.elementsByTagName("t");
    QList<QDomNode> emptyRuns;
    for (const auto &space : spaces) emptyRuns.append(runs.item(space.first));
    for (int i=0;i<emptyRuns.size();++i)
        if (!emptyRuns[i].isNull() && !emptyRuns[i].hasChildNodes())
            emptyRuns[i].appendChild(doc.createTextNode(spaces[i].second));
#endif
    return doc.documentElement();
}

QString attr(const QDomElement &el,const QString &key)
{
    const auto attrs=el.attributes();
    for (int i=0;i<attrs.size();++i) {
        const auto a=attrs.item(i);
        if (a.localName()==key || a.nodeName()==key) return a.nodeValue();
    }
    return {};
}

QString valueOf(const QDomElement &el,const QString &key)
{
    return attr(el.firstChildElement(key),"val");
}

bool enabled(const QDomElement &el,const QString &key)
{
    const auto property=el.firstChildElement(key);
    if (property.isNull()) return false;
    const auto value=attr(property,"val");
    return value!="0" && value!="false" && value!="none" && value!="off";
}

QString escaped(QString text)
{
    text=text.toHtmlEscaped().replace("\n","<br>");
    text.replace("  ","&nbsp; ");
    if (text.startsWith(' ')) text.replace(0,1,"&nbsp;");
    if (text.endsWith(' ')) text.replace(text.size()-1,1,"&nbsp;");
    return text;
}

QString drawingText(const QDomElement &el)
{
    QString out;
    const auto kind=el.tagName();
    if (kind=="t") return el.text();
    if (kind=="tab") return "\t";
    if (kind=="br") return "\n";
    if (kind=="del" || kind=="rPh" || kind=="instrText") return {};
    for (auto c=el.firstChildElement();!c.isNull();c=c.nextSiblingElement()) out+=drawingText(c);
    return out;
}

QString equation(const QDomElement &node)
{
    const auto name=node.tagName();
    if (name=="t") {
        auto text=node.text();
        text.replace(QChar(0x2212),'-').replace(QChar(0x2192),"\\rightarrow ");
        text.replace("\\\\","").replace('%',"\\%").replace('#',"\\#").replace('&',"\\&");
        return text;
    }
    if (name.endsWith("Pr")) return {};
    const auto group=[&](const QString &key) {return "{"+equation(node.firstChildElement(key))+"}";};
    if (name=="f") {
        const auto type=valueOf(node.firstChildElement("fPr"),"type");
        if (type=="noBar") return "{"+group("num")+"\\atop "+group("den")+"}";
        return "\\dfrac"+group("num")+group("den");
    }
    if (name=="sSup") return group("e")+"^"+group("sup");
    if (name=="sSub") return group("e")+"_"+group("sub");
    if (name=="sSubSup") return group("e")+"_"+group("sub")+"^"+group("sup");
    if (name=="limLow" || name=="limUpp")
        return group("e")+(name=="limLow" ? "_" : "^")+group("lim");
    if (name=="m") {
        QStringList rows;
        for (auto row=node.firstChildElement("mr");!row.isNull();row=row.nextSiblingElement("mr")) {
            QStringList cells;
            for (auto cell=row.firstChildElement("e");!cell.isNull();cell=cell.nextSiblingElement("e"))
                cells.append(equation(cell));
            rows.append(cells.join(" & "));
        }
        return "\\begin{matrix}"+rows.join(" \\\\ ")+"\\end{matrix}";
    }
    if (name=="rad") {
        const auto degree=equation(node.firstChildElement("deg"));
        return "\\sqrt"+(degree.isEmpty()?QString():"["+degree+"]")+group("e");
    }
    if (name=="d") {
        const auto props=node.firstChildElement("dPr");
        const auto begin=valueOf(props,"begChr"),end=valueOf(props,"endChr");
        return (begin.isEmpty()?"(":begin)+group("e")+(end.isEmpty()?")":end);
    }
    if (name=="bar") return "\\overline"+group("e");
    if (name=="nary") {
        const auto op=valueOf(node.firstChildElement("naryPr"),"chr");
        return (op=="∑"?"\\sum":op=="∏"?"\\prod":"\\int")+QString("_")+group("sub")+"^"+group("sup")+group("e");
    }
    QString out;
    for (auto el=node.firstChildElement();!el.isNull();el=el.nextSiblingElement()) out+=equation(el);
    return out;
}

class OfficeReader {
    Archive &zip;
    const WritingStyle &style;
    FilePreview result;
    QHash<QString,int> headings;
    QHash<QString,QString> pictures;
    QHash<QString,QString> resources;
    struct Counter { qint64 start=1,next=1; };
    using Levels=QHash<int,Counter>;
    QHash<QString,Levels> numbering;
    qint64 imageBudget=48*1024*1024;
    int count=0, equations=0;
    bool clipped=false;

    QString image(const QImage &pixels,QSizeF size)
    {
        if (pixels.isNull() || pixels.sizeInBytes()>imageBudget || size.isEmpty()) return {};
        imageBudget-=pixels.sizeInBytes();
        int number=result.images.size();
        result.images.append(pixels);
        return QString("<img src=\"inkk-file:/media/%1\" width=\"%2\" height=\"%3\" style=\"vertical-align:middle\">")
            .arg(number).arg(qMax(1,qRound(size.width()))).arg(qMax(1,qRound(size.height())));
    }

    QString picture(const QString &name)
    {
        if (name.isEmpty() || imageBudget<=0 || result.images.size()>=220) return {};
        if (resources.contains(name)) return resources.value(name);
        auto bytes=zip.part(name,8*1024*1024);
        if (bytes.isEmpty()) return {};
        QBuffer buf(&bytes);
        buf.open(QIODevice::ReadOnly);
        QImageReader reader(&buf);
        reader.setDecideFormatFromContent(true);
        const auto decoded=scaledImage(reader,1600);
        if (decoded.isNull()) return {};
        auto size=QSizeF(decoded.size());
        size*=std::min({1.,style.width/size.width(),650./size.height()});
        return *resources.insert(name,image(decoded,size));
    }

    void readRelationships(const QString &folder,const QString &file)
    {
        pictures.clear();
        auto rels=rootOf(zip.part(folder+"/_rels/"+file+".rels",2*1024*1024));
        for (auto rel=rels.firstChildElement();!rel.isNull();rel=rel.nextSiblingElement()) {
            if (attr(rel,"TargetMode").compare("External",Qt::CaseInsensitive)==0) continue;
            const auto target=QUrl::fromPercentEncoding(attr(rel,"Target").toUtf8());
            const auto path=QDir::cleanPath(target.startsWith('/')?target.mid(1):folder+"/"+target);
            if (path.startsWith("word/media/") || path.startsWith("ppt/media/"))
                pictures.insert(attr(rel,"Id"),path);
        }
    }

    QString inlineContent(const QDomElement &el)
    {
        const auto tag=el.tagName();
        if (tag=="t") return escaped(el.text());
        if (tag=="tab") return "&nbsp;&nbsp;&nbsp;&nbsp;";
        if (tag=="br" || tag=="cr") return "<br>";
        if (tag=="noBreakHyphen") return "‑";
        if (tag=="blip") return picture(pictures.value(attr(el,"embed")));
        if (tag=="del" || tag=="moveFrom" || tag=="instrText" || tag=="pPr" || tag=="rPr" ||
            tag=="Fallback" || tag=="object") return {};
        if (tag=="oMath") {
            const auto tex=equation(el);
            if (++equations<=120 && tex.size()<2048 && imageBudget>0) {
                const auto fig=renderFigure(FigureType::InlineMath,tex,{},style.colors);
                if (fig.valid()) {
                    const auto img=image(fig.pixels,inlineMathSize(fig.size,style.size,style.width));
                    if (!img.isEmpty()) return img;
                }
            }
            return escaped(tex);
        }
        QString out;
        for (auto c=el.firstChildElement();!c.isNull();c=c.nextSiblingElement()) out+=inlineContent(c);
        if (tag=="r" && !out.isEmpty()) {
            const auto prop=el.firstChildElement("rPr");
            if (enabled(prop,"vanish")) return {};
            if (enabled(prop,"b")) out="<b>"+out+"</b>";
            if (enabled(prop,"i")) out="<i>"+out+"</i>";
            if (enabled(prop,"u")) out="<u>"+out+"</u>";
            if (enabled(prop,"strike")) out="<s>"+out+"</s>";
            const auto vert=valueOf(prop,"vertAlign");
            if (vert=="superscript") out="<sup>"+out+"</sup>";
            if (vert=="subscript") out="<sub>"+out+"</sub>";
        }
        return out;
    }

    static int heading(QString title)
    {
        title=title.toLower().remove(' ');
        if (title=="title" || title=="标题") return 1;
        static const QRegularExpression re(R"(^(?:heading|标题)([1-9])$)");
        return qMin(6,re.match(title).captured(1).toInt());
    }

    void readNumbering()
    {
        const auto root=rootOf(zip.part("word/numbering.xml",2*1024*1024));
        QHash<QString,Levels> definitions;
        for (auto def=root.firstChildElement("abstractNum");!def.isNull();def=def.nextSiblingElement("abstractNum")) {
            auto &levels=definitions[attr(def,"abstractNumId")];
            for (auto lvl=def.firstChildElement("lvl");!lvl.isNull();lvl=lvl.nextSiblingElement("lvl")) {
                const auto level=attr(lvl,"ilvl").toInt();
                if (level<0 || level>8 || valueOf(lvl,"numFmt")!="decimal") continue;
                bool ok=false;
                const int start=valueOf(lvl,"start").toInt(&ok);
                levels.insert(level,ok ? Counter{start,start} : Counter{});
            }
        }
        for (auto num=root.firstChildElement("num");!num.isNull();num=num.nextSiblingElement("num")) {
            auto levels=definitions.value(valueOf(num,"abstractNumId"));
            if (levels.isEmpty()) continue;
            for (auto over=num.firstChildElement("lvlOverride");!over.isNull();over=over.nextSiblingElement("lvlOverride")) {
                const int level=attr(over,"ilvl").toInt();
                bool ok=false;
                const int start=valueOf(over,"startOverride").toInt(&ok);
                if (ok && levels.contains(level)) levels[level]={start,start};
            }
            numbering.insert(attr(num,"numId"),levels);
        }
    }

    QString listMarker(const QDomElement &prop)
    {
        const auto id=valueOf(prop,"numId");
        if (id=="0") return {};
        auto list=numbering.find(id);
        const int level=valueOf(prop,"ilvl").toInt();
        if (list==numbering.end()) return "•&nbsp; ";
        // A bullet parent also restarts its numbered children.
        for (auto it=list->begin();it!=list->end();++it)
            if (it.key()>level) it->next=it->start;
        if (!list->contains(level)) return "•&nbsp; ";
        return QString::number((*list)[level].next++)+".&nbsp; ";
    }

    QString paragraph(const QDomElement &p)
    {
        const auto prop=p.firstChildElement("pPr");
        const auto styleName=valueOf(prop,"pStyle");
        const auto outline=valueOf(prop,"outlineLvl");
        int level=headings.value(styleName,heading(styleName));
        if (!outline.isEmpty() && outline.toInt()<6) level=outline.toInt()+1;
        const auto tag=level ? "h"+QString::number(level) : QString("p");
        const auto side=valueOf(prop,"jc");
        const auto alignment=side=="center" || side=="right" ? " align=\""+side+"\"" : QString();
        auto body=inlineContent(p);
        // Word counts empty items and runs containing only unsupported media.
        const auto list=prop.firstChildElement("numPr");
        if (!list.isNull()) body=listMarker(list)+body;
        if (body.isEmpty()) return "<p>&nbsp;</p>";
        return "<"+tag+alignment+">"+body+"</"+tag+">";
    }

    void emitHtml(const QString &part)
    {
        if (count++>20000 || result.html.size()>5000000) clipped=true;
        else result.html+=part;
    }

    void wordBlocks(const QDomElement &container)
    {
        for (auto el=container.firstChildElement();!el.isNull() && !clipped;el=el.nextSiblingElement()) {
            const auto tag=el.tagName();
            if (tag=="p") emitHtml(paragraph(el));
            else if (tag=="tbl") {
                emitHtml("<table cellspacing=\"0\" cellpadding=\"6\" width=\"100%\">");
                int i=0;
                for (auto row=el.firstChildElement("tr");!row.isNull() && !clipped;row=row.nextSiblingElement("tr")) {
                    const QString cell=i++ ? "td" : "th";
                    emitHtml("<tr>");
                    for (auto td=row.firstChildElement("tc");!td.isNull() && !clipped;td=td.nextSiblingElement("tc")) {
                        const auto wide=qBound(1,valueOf(td.firstChildElement("tcPr"),"gridSpan").toInt(),64);
                        emitHtml("<"+cell+" align=\"left\" colspan=\""+QString::number(wide)+"\">");
                        wordBlocks(td);
                        emitHtml("</"+cell+">");
                    }
                    emitHtml("</tr>");
                }
                emitHtml("</table>");
            } else if (tag=="oMathPara" || tag=="oMath") emitHtml("<p>"+inlineContent(el)+"</p>");
            else if (tag=="sdt" || tag=="sdtContent" || tag=="customXml" || tag=="ins") wordBlocks(el);
        }
    }

    void word()
    {
        result.kind=PreviewKind::Word;
        const auto doc=rootOf(zip.part("word/document.xml"));
        const auto body=doc.firstChildElement("body");
        if (body.isNull()) return;
        const auto styles=rootOf(zip.part("word/styles.xml",2*1024*1024));
        for (auto el=styles.firstChildElement("style");!el.isNull();el=el.nextSiblingElement("style")) {
            const auto outline=valueOf(el.firstChildElement("pPr"),"outlineLvl");
            int level=heading(valueOf(el,"name"));
            if (!outline.isEmpty() && outline.toInt()<6) level=outline.toInt()+1;
            if (level) headings.insert(attr(el,"styleId"),level);
        }
        readNumbering();
        readRelationships("word","document.xml");
        wordBlocks(body);
    }

    QStringList parts(const QString &pattern)
    {
        const QRegularExpression re(pattern);
        QMap<int,QString> ordered;
        for (const auto &entry:zip.entries()) {
            auto m=re.match(entry.name);
            if (m.hasMatch()) ordered.insert(m.captured(1).toInt(),entry.name);
        }
        return ordered.values();
    }

    void slides()
    {
        result.kind=PreviewKind::Slides;
        int slide=0;
        for (const auto &name:parts(R"(^ppt/slides/slide(\d+)\.xml$)")) {
            if (++slide>200 || clipped) { clipped=true; break; }
            const auto page=rootOf(zip.part(name));
            if (page.isNull()) continue;
            readRelationships("ppt/slides",name.section('/',-1));
            emitHtml("<h2>"+QObject::tr("第 %1 张幻灯片").arg(slide)+"</h2>");
            const auto paragraphs=page.elementsByTagName("p");
            for (int i=0;i<paragraphs.size() && !clipped;++i) {
                const auto text=drawingText(paragraphs.at(i).toElement());
                if (!text.isEmpty()) emitHtml("<p>"+escaped(text)+"</p>");
            }
            const auto images=page.elementsByTagName("blip");
            for (int i=0;i<images.size() && !clipped;++i) emitHtml(inlineContent(images.at(i).toElement()));
        }
    }

    void workbook()
    {
        result.kind=PreviewKind::Spreadsheet;
        QStringList strings,names;
        const auto sst=rootOf(zip.part("xl/sharedStrings.xml"));
        for (auto si=sst.firstChildElement("si");!si.isNull();si=si.nextSiblingElement("si"))
            strings.append(drawingText(si));
        const auto book=rootOf(zip.part("xl/workbook.xml")).firstChildElement("sheets");
        for (auto sheet=book.firstChildElement("sheet");!sheet.isNull();sheet=sheet.nextSiblingElement("sheet"))
            names.append(attr(sheet,"name"));
        int n=0;
        for (const auto &path:parts(R"(^xl/worksheets/sheet(\d+)\.xml$)")) {
            if (++n>40 || clipped) { clipped=true; break; }
            const auto data=rootOf(zip.part(path)).firstChildElement("sheetData");
            if (data.isNull()) continue;
            emitHtml("<h2>"+escaped(names.value(n-1,QObject::tr("工作表 %1").arg(n)))+"</h2>");
            emitHtml("<table cellspacing=\"0\" cellpadding=\"5\" width=\"100%\">");
            int index=0;
            for (auto row=data.firstChildElement("row");!row.isNull() && !clipped;row=row.nextSiblingElement("row")) {
                if (++index>1200) {clipped=true; break;}
                emitHtml("<tr>");
                int column=0;
                for (auto c=row.firstChildElement("c");!c.isNull() && !clipped;c=c.nextSiblingElement("c")) {
                    const auto ref=attr(c,"r");
                    int target=0;
                    for (const auto ch:ref) {
                        if (ch<'A'||ch>'Z'||target>64) break;
                        target=26*target+ch.unicode()-'A'+1;
                    }
                    if (target>64 || column>=64) {clipped=true; break;}
                    while (column+1<target) {emitHtml("<td></td>"); ++column;}
                    ++column;
                    const auto type=attr(c,"t");
                    auto value=c.firstChildElement("v").text();
                    if (type=="s") value=strings.value(value.toInt());
                    else if (type=="inlineStr") value=drawingText(c.firstChildElement("is"));
                    else if (type=="b") value=value=="1"?"TRUE":"FALSE";
                    else if (value.isEmpty() && !c.firstChildElement("f").isNull()) value="="+c.firstChildElement("f").text();
                    auto cell=index==1 ? QString("th") : QString("td");
                    emitHtml("<"+cell+" align=\"left\">"+escaped(value)+"</"+cell+">");
                }
                emitHtml("</tr>");
            }
            emitHtml("</table>");
        }
    }

    void openDocument(const QDomElement &parent)
    {
        for (auto c=parent.firstChildElement();!c.isNull() && !clipped;c=c.nextSiblingElement()) {
            const auto tag=c.tagName();
            if (tag=="p" || tag=="h") {
                const auto face=tag=="p" ? QString("p") : QString("h2");
                emitHtml("<"+face+">"+escaped(c.text())+"</"+face+">");
            } else if (tag=="table" || tag=="table-row" || tag=="table-cell") {
                const QString element=tag=="table"?"table":tag=="table-row"?"tr":"td";
                emitHtml("<"+element+(element=="table"?" cellspacing=\"0\" cellpadding=\"5\" width=\"100%\"":"")+">");
                openDocument(c);
                emitHtml("</"+element+">");
            } else if (tag=="image") {
                const auto ref=attr(c,"href");
                if (ref.startsWith("Pictures/")) emitHtml(picture(ref));
            } else openDocument(c);
        }
    }

public:
    OfficeReader(Archive &file,const WritingStyle &s):zip(file),style(s) {}
    FilePreview read()
    {
        if (zip.contains("word/document.xml")) word();
        else if (zip.contains("ppt/presentation.xml")) slides();
        else if (zip.contains("xl/workbook.xml")) workbook();
        else if (zip.contains("content.xml") && zip.contains("mimetype") &&
                 zip.part("mimetype",512).startsWith("application/vnd.oasis.opendocument.")) {
            const auto body=rootOf(zip.part("content.xml")).firstChildElement("body");
            result.kind=!body.firstChildElement("spreadsheet").isNull() ? PreviewKind::Spreadsheet :
                       !body.firstChildElement("presentation").isNull() ? PreviewKind::Slides : PreviewKind::Word;
            openDocument(body);
        }
        if (result.kind!=PreviewKind::Details && result.html.isEmpty())
            result.message=QObject::tr("文档为空，或无法读取其中的内容。");
        if (clipped) result.html+="<p class=\"hint\">"+QObject::tr("内容较多，仅显示部分预览。")+"</p>";
        return std::move(result);
    }
};
} // namespace

FilePreview officePreview(Archive &archive,const WritingStyle &style)
{
    return OfficeReader(archive,style).read();
}

} // namespace inkk
