#include "pdfoutline.h"
#include <QRegularExpression>
#include <QStringEncoder>

namespace inkk {
namespace {
QByteArray n(qint64 v) { return QByteArray::number(v); }
QByteArray ref(int v) { return n(v)+" 0 R"; }

int id(const QByteArray &dict,QString key)
{
    const QRegularExpression re("/"+key+"\\s+(\\d+)");
    return re.match(QString::fromLatin1(dict)).captured(1).toInt();
}

struct Node {
    int parent = 0, prev = 0, next = 0, first = 0, last = 0, count = 0;
};
} // namespace

bool attachOutline(QByteArray &pdf, const QList<Bookmark> &items)
{
    if (items.isEmpty()) return true;
    // Read the writer's traditional, single-section xref. Never search inside
    // image or font streams for apparent PDF objects or modify an external PDF.
    const auto marker = pdf.lastIndexOf("startxref");
    if (marker < 0) return false;
    const int xref = pdf.mid(marker+9).simplified().split(' ').value(0).toInt();
    if (xref <= 0 || pdf.mid(xref,4) != "xref") return false;
    const auto trailer = pdf.indexOf("trailer",xref);
    if (trailer <= xref) return false;
    const auto tail = pdf.mid(trailer,marker-trailer);
    const int root = id(tail,"Root"), size = id(tail,"Size");
    if (root <= 0 || root >= size || size > 2000000) return false;
    const auto lines = pdf.mid(xref,trailer-xref).split('\n');
    if (lines.size() < size+2 || lines[1].simplified() != "0 "+n(size)) return false;
    auto object = [&](int i) {
        if (i<=0 || i>=size) return QByteArray();
        const auto begin = lines[i+2].left(10).toInt();
        if (begin<=0 || begin>=xref) return QByteArray();
        const auto end = pdf.indexOf("endobj",begin);
        if (end<=begin || end-begin>8*1024*1024) return QByteArray();
        return pdf.mid(begin,end-begin);
    };
    auto catalog = object(root);
    const auto pages = object(id(catalog,"Pages"));
    const auto pos = catalog.lastIndexOf(">>");
    if (pos<0 || !catalog.contains("/Catalog") || catalog.contains("/Outlines")) return false;
    const auto kids = pages.indexOf("/Kids");
    const auto last = pages.indexOf(']',kids);
    if (kids<0 || last<0) return false;
    const QRegularExpression findPage(R"((\d+)\s+0\s+R)");
    const auto array = QString::fromLatin1(pages.mid(kids,last-kids));
    auto matches = findPage.globalMatch(array);
    QList<int> pageIds;
    while (matches.hasNext()) pageIds << matches.next().captured(1).toInt();
    QList<Node> nodes(items.size()+1);
    QList<int> stack{0};
    for (int i=1;i<nodes.size();++i) {
        const auto &item = items[i-1];
        if (item.page<0 || item.page>=pageIds.size()) return false;
        while (stack.size()>1 && items[stack.last()-1].level>=item.level) stack.removeLast();
        for (const int p : stack) nodes[p].count++;
        auto &parent = nodes[stack.last()];
        nodes[i].parent = stack.last();
        if (parent.last) {
            nodes[i].prev = parent.last;
            nodes[parent.last].next = i;
        } else parent.first = i;
        parent.last = i;
        stack.append(i);
    }
    catalog.insert(pos,"/Outlines "+ref(size)+"\n/PageMode /UseOutlines\n");
    // Retain a single, zero-indexed table for readers that only understand
    // classic xrefs. Keep all original object offsets except the new catalog.
    pdf.truncate(xref);
    QByteArray add = "\n";
    auto offset = [&] { return n(pdf.size()+add.size()).rightJustified(10,'0')+" 00000 n \n"; };
    const auto rootOffset = offset();
    add += catalog+"endobj\n";
    QByteArray refs;
    for (int i=0;i<nodes.size();++i) {
        refs += offset();
        const auto &node = nodes[i];
        add += n(size+i)+" 0 obj\n<<\n";
        if (i==0) add += "/Type /Outlines\n";
        else {
            const auto &item = items[i-1];
            QStringEncoder toBE(QStringConverter::Utf16BE);
            const QByteArray encoded = toBE(item.text);
            add += "/Title <FEFF"+encoded.toHex()+">\n/Parent "+ref(size+node.parent)+"\n";
            add += "/Dest ["+ref(pageIds[item.page])+" /XYZ null "+QByteArray::number(item.top,'f',2)+" null]\n";
        }
        if (node.first) add += "/First "+ref(size+node.first)+"\n/Last "+ref(size+node.last)+"\n/Count "+n(node.count)+"\n";
        if (node.prev) add += "/Prev "+ref(size+node.prev)+"\n";
        if (node.next) add += "/Next "+ref(size+node.next)+"\n";
        add += ">>\nendobj\n";
    }
    const auto start = n(pdf.size()+add.size());
    add += "xref\n0 "+n(size+nodes.size())+"\n";
    for (int i=0;i<size;++i) add += (i==root ? rootOffset : lines[i+2]+"\n");
    add += refs+"trailer\n<< /Size "+n(size+nodes.size())+" /Root "+ref(root);
    const int info = id(tail,"Info");
    if (info) add += " /Info "+ref(info);
    add += " >>\nstartxref\n"+start+"\n%%EOF\n";
    pdf.append(add);
    return true;
}
} // namespace inkk
