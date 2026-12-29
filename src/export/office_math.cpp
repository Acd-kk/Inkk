#include "export.h"

#include <QDomDocument>
#include <QRegularExpression>
#include <QSet>

namespace inkk {
namespace {
QString tag(QString name,const QString &body)
{
    return "<m:"+name+">"+body+"</m:"+name+">";
}
QString value(QString name,const QString &s)
{
    return "<m:"+name+" m:val=\""+s.toHtmlEscaped()+"\"/>";
}
QString token(QString text,bool normal=false)
{
    text.remove(QChar(0x2061)).remove(QChar(0x2062)).remove(QChar(0x2063));
    if (text.isEmpty()) return {};
    return tag("r",(normal ? QString("<m:rPr><m:nor/></m:rPr>") : QString())+
                     "<m:t xml:space=\"preserve\">"+text.toHtmlEscaped()+"</m:t>");
}
QString delimiter(const QString &left,const QString &right,const QString &content)
{
    return tag("d",tag("dPr",value("begChr",left)+value("endChr",right))+tag("e",content));
}

struct MathWriter {
    bool supported = true;
    QString convert(const QDomElement &el,int depth=0)
    {
        if (depth>96) { supported=false; return {}; }
        const auto name = el.tagName().section(':',-1);
        if (name == "mi" || name == "mn" || name == "mo" || name == "mtext" || name == "ms")
            return token(el.text(),name == "mtext" || el.attribute("mathvariant") == "normal");
        if (name == "mspace") return token(" ",true);
        if (name == "annotation" || name == "annotation-xml" || name == "none") return {};
        QList<QDomElement> elements;
        QStringList children;
        for (auto e=el.firstChildElement(); !e.isNull(); e=e.nextSiblingElement()) {
            elements.append(e);
            children.append(convert(e,depth+1));
        }
        const auto group = children.join("");
        auto arg = [&](QString key,int n) {
            if (n>=children.size()) supported = false;
            return tag(key,children.value(n));
        };
        if (name == "math" || name == "mrow" || name == "mstyle" || name == "mpadded"
            || name == "semantics" || name == "TeXAtom") {
            if (elements.size()>=3 && elements.first().tagName()=="mo" && elements.last().tagName()=="mo") {
                const auto first = elements.first().text(), last = elements.last().text();
                if ((first=="(" && last==")") || (first=="[" && last=="]") || (first=="{" && last=="}")
                    || (first=="|" && last=="|") || (first=="⟨" && last=="⟩"))
                    return delimiter(first,last,children.mid(1,children.size()-2).join(""));
            }
            return group;
        }
        if (name == "mfenced") return delimiter(el.attribute("open","("),el.attribute("close",")"),group);
        if (name == "mfrac") {
            static const QRegularExpression zero(R"(^[+-]?(?:0+(?:\.0*)?|\.0+)(?:[a-zA-Z]+|%)?$)");
            const auto type=zero.match(el.attribute("linethickness").trimmed()).hasMatch() ? "noBar" : "bar";
            return tag("f",tag("fPr",value("type",type))+arg("num",0)+arg("den",1));
        }
        if (name == "msqrt") return tag("rad",tag("radPr",value("degHide","1"))+"<m:deg/>"+tag("e",group));
        if (name == "mroot") return tag("rad",arg("deg",1)+arg("e",0));
        if (name == "msup") return tag("sSup",arg("e",0)+arg("sup",1));
        if (name == "msub") return tag("sSub",arg("e",0)+arg("sub",1));
        if (name == "msubsup") return tag("sSubSup",arg("e",0)+arg("sub",1)+arg("sup",2));
        if (name == "munder") return tag("limLow",arg("e",0)+arg("lim",1));
        if (name == "mover") {
            if (el.attribute("accent") == "true" && elements.size()==2 && elements[1].text().size()==1) {
                const auto chr = elements[1].text();
                return tag("acc",tag("accPr",value("chr",chr))+arg("e",0));
            }
            return tag("limUpp",arg("e",0)+arg("lim",1));
        }
        if (name == "munderover") return tag("limUpp",tag("e",tag("limLow",arg("e",0)+arg("lim",1)))+arg("lim",2));
        if (name == "mtable") return tag("m",group);
        if (name == "mtr") return tag("mr",group);
        if (name == "mtd") return tag("e",group);
        supported = false;
        return {};
    }
};
} // namespace

QString officeMath(const QString &mathml,bool block)
{
    if (mathml.isEmpty() || mathml.contains("<!DOCTYPE",Qt::CaseInsensitive)) return {};
    QDomDocument doc;
    if (!doc.setContent(mathml)) return {};
    MathWriter writer;
    const auto content = writer.convert(doc.documentElement());
    if (!writer.supported || content.isEmpty()) return {};
    const auto math = tag("oMath",content);
    return block ? tag("oMathPara",math) : math;
}
} // namespace inkk
