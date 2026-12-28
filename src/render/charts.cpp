#include "charts.h"
#include <QBuffer>
#include <QDateTime>
#include <QTimeZone>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QSvgGenerator>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace inkk {
namespace {
using namespace Qt::StringLiterals;
struct Line {
    QString s;
    int number = 0;
    int indent = 0;
};

QString label(QString s)
{
    s=s.trimmed();
    if (s.size()>=2 && s.startsWith('"') && s.endsWith('"')) s=s.mid(1,s.size()-2);
    static const QRegularExpression br("<br\\s*/?>",QRegularExpression::CaseInsensitiveOption);
    return s.replace(br," ").replace("&amp;","&").replace("&quot;","\"").simplified();
}

struct Chart {
    Theme t;
    QString type,title,header;
    QList<Line> lines;

    Figure invalid(int line=0) const {
        Figure fig;
        fig.error=line ? QObject::tr("%1 图表第 %2 行无法解析").arg(type).arg(line)
                       : QObject::tr("%1 图表缺少有效数据或超出绘制范围").arg(type);
        return fig;
    }
    QColor color(int i) const {
        static const QStringList hues{"#4874cd","#168b82","#db8541","#b2518c","#8768cc","#5a9147","#bd5353","#458399"};
        if (!i) return t.accent;
        return t.mix(QColor(hues.at(i%hues.size())),t.ink,t.dark ? .32 : .075);
    }

    template<class Draw> Figure paint(int w,int h,Draw draw) const;
    Figure pie() const;
    Figure mindmap() const;
    Figure timeline(bool journey) const;
    Figure quadrant() const;
    Figure sankey() const;
    Figure git() const;
    Figure gantt() const;
};

class Canvas
{
    QPainter &p;
    const Chart &chart;
public:
    const Theme &t;
    Canvas(QPainter &p,const Chart &c):p(p),chart(c),t(c.t){}
    QColor color(int i) const {return chart.color(i);}
    void rect(QRectF r,QColor bg,qreal radius=6,QColor border={}) {
        if (r.width()<=0 || r.height()<=0) return;
        if (border.isValid()) p.setPen(QPen(border,1.2)); else p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(r,radius,radius);
    }
    void line(QPointF from,QPointF to,QColor ink,qreal stroke=1) {
        p.setPen(QPen(ink,stroke,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(from,to);
    }
    void dot(QPointF pt,qreal r,QColor fill,QColor stroke={},qreal thickness=1.6) {
        if (stroke.isValid()) p.setPen(QPen(stroke,thickness)); else p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawEllipse(pt,r,r);
    }
    void curve(QPointF a,QPointF b,QColor ink,qreal width=2,bool horizontal=true) {
        const auto c=(a+b)/2;
        QPainterPath path(a);
        if (horizontal) path.cubicTo({c.x(),a.y()},{c.x(),b.y()},b);
        else path.cubicTo({a.x(),c.y()},{b.x(),c.y()},b);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink,width,Qt::SolidLine,Qt::FlatCap));
        p.drawPath(path);
    }
    void wedge(QRectF circle,qreal start,qreal angle,QColor fill) {
        p.setPen(QPen(t.paper,2));
        p.setBrush(fill);
        p.drawPie(circle,qRound(16*start),qRound(16*angle));
    }
    void text(QRectF box,QString str,int px=15,bool bold=false,QColor ink={},Qt::Alignment align=Qt::AlignLeft) {
        if (str.isEmpty() || box.width()<4) return;
        auto font=interfaceFont({},px);
        if (bold) font.setWeight(QFont::DemiBold);
        const QFontMetricsF fm(font);
        str=fm.elidedText(str,Qt::ElideRight,box.width());
        qreal x=box.left();
        if (align.testFlag(Qt::AlignHCenter)) x=box.center().x()-fm.horizontalAdvance(str)/2;
        if (align.testFlag(Qt::AlignRight)) x=box.right()-fm.horizontalAdvance(str);
        const auto y=box.center().y()+(fm.ascent()-fm.descent())*.5;
        // Outlines keep CJK glyphs and dimensions stable on readers without the font.
        QPainterPath letters;
        letters.addText({x,y},font,str);
        const auto color=ink.isValid() ? ink : t.ink;
        if (!letters.isEmpty()) p.fillPath(letters,color);
        else {
            p.setPen(color);
            p.setFont(font);
            p.drawText(QPointF(x,y),str);
        }
    }
};

template<class Draw>
Figure Chart::paint(int w,int h,Draw draw) const
{
    const int top=title.isEmpty() ? 0 : 48;
    h+=top;
    if (w<32 || h<32 || w>6000 || h>8800 || qint64(w)*h>6000000) return invalid();
    Figure fig;
    QBuffer stream(&fig.svg);
    stream.open(QIODevice::WriteOnly);
    QSvgGenerator svg;
    svg.setResolution(90);
    svg.setSize(QSize(w,h));
    svg.setViewBox(QRect(0,0,w,h));
    svg.setOutputDevice(&stream);
    QPainter p(&svg);
    p.setRenderHint(QPainter::Antialiasing);
    Canvas page(p,*this);
    if (top) page.text(QRectF(16,8,w-32,36),title,20,true,t.title,Qt::AlignCenter);
    p.translate(0,top);
    draw(page);
    p.end();
    return fig;
}

Figure Chart::pie() const
{
    struct Slice {QString name;double value;};
    QList<Slice> slices;
    double sum=0;
    for (const auto &l:lines) {
        int colon=l.s.lastIndexOf(':');
        bool ok=false;
        const auto value=l.s.mid(colon+1).trimmed().toDouble(&ok);
        if (!ok || colon<1 || !std::isfinite(value) || value<0) return invalid(l.number);
        slices.append({label(l.s.left(colon)),value});
        sum+=value;
    }
    if (sum<=0 || !std::isfinite(sum) || slices.size()>36) return invalid();
    const int h=qMax(296,40+int(slices.size())*32);
    const bool values=header.contains("showData",Qt::CaseInsensitive);
    return paint(664,h,[&](Canvas &p){
        const QPointF center(154,h*.5);
        const QRectF disc(center.x()-128,center.y()-128,256,256);
        double angle=90;
        double y=h*.5-slices.size()*16;
        for (int i=0;i<slices.size();++i) {
            const auto &s=slices[i];
            const auto part=s.value/sum;
            const auto fill=color(i);
            p.wedge(disc,angle,-360*part,fill);
            angle-=360*part;
            p.rect({315,y+10,12,12},fill,3);
            p.text({338,y,values?150.:220.,32},s.name);
            if (values) p.text({495,y,72,32},QString::number(s.value,'g',5),14,false,t.subtle,Qt::AlignRight);
            p.text({571,y,72,32},QString::number(part*100,'f',part<.1?1:0)+"%",15,true,t.title,Qt::AlignRight);
            y+=32;
        }
    });
}

Figure Chart::mindmap() const
{
    struct Node { QString name; int indent, parent, level, branch; double y=0; QList<int> children; };
    QList<Node> nodes;
    QList<int> path;
    QList<qreal> widths;
    const QFontMetricsF fm(interfaceFont({},16));
    int branches=0;
    for (const auto &l:lines) {
        if (l.s.startsWith("::")) continue;
        while (!path.isEmpty() && nodes[path.last()].indent>=l.indent) path.removeLast();
        if ((!nodes.isEmpty() && path.isEmpty()) || path.size()>12) return invalid(l.number);
        auto name=l.s.section(":::",0,0).trimmed();
        static const QRegularExpression shape(R"(^(?:[a-zA-Z0-9_-]+)?[\[(\{]+(.+?)[\])\}]+$)");
        const auto match=shape.match(name);
        if (match.hasMatch()) name=match.captured(1);
        name=label(name);
        const int parent=path.isEmpty() ? -1 : path.last(),level=path.size();
        const int branch=parent<0 ? 0 : parent==0 ? ++branches : nodes[parent].branch;
        if (parent>=0) nodes[parent].children.append(nodes.size());
        path.append(nodes.size());
        nodes.append({name,l.indent,parent,level,branch});
        if (widths.size()<=level) widths.append(0);
        widths[level]=qMax(widths[level],qBound(92.,fm.horizontalAdvance(name)+38,280.));
    }
    if (nodes.isEmpty()) return invalid();
    QList<qreal> x{16.};
    for (const auto width:widths) x.append(x.last()+width+54);
    double end=32;
    for (auto &n:nodes) if (n.children.isEmpty()) {n.y=end; end+=57;}
    for (auto i=nodes.size();i-->0;) {
        auto &n=nodes[i];
        if (!n.children.isEmpty()) n.y=(nodes[n.children.first()].y+nodes[n.children.last()].y)/2;
    }
    return paint(qMax(240,qCeil(x.last()-36)),int(end-24),[&](Canvas &p){
        for (const auto &n:nodes) {
            const auto ink=color(n.branch);
            const auto level=n.level;
            if (n.parent>=0) p.curve({x[level]-54,nodes[n.parent].y},{x[level],n.y},ink,2);
            const QRectF box(x[level],n.y-19,widths[level],38);
            p.rect(box,t.mix(t.paper,ink,level==0?.21:.10),level>1?9:15,t.mix(t.paper,ink,.6));
            p.text(box.adjusted(8,0,-8,0),n.name,level==0?17:15,level<=1,t.title,Qt::AlignCenter);
        }
    });
}

Figure Chart::timeline(bool journey) const
{
    struct Row {QString name,detail; int section; int score; bool header;};
    QList<Row> rows;
    int group=0;
    for (const auto &l:lines) {
        if (l.s.startsWith("section ",Qt::CaseInsensitive)) {
            rows.append({label(l.s.mid(8)),{},++group,0,true});
            continue;
        }
        const auto parts=l.s.split(':');
        const auto name=label(parts[0]);
        if (journey) {
            bool ok=false;
            const int score=parts.value(1).trimmed().toInt(&ok);
            if (!ok || name.isEmpty() || score<1 || score>5) return invalid(l.number);
            rows.append({name,label(parts.mid(2).join(':')),group,score,false});
        } else {
            if (name.isEmpty() && rows.isEmpty()) return invalid(l.number);
            rows.append({name,label(parts.value(1)),group,0,false});
            for (const auto &part:parts.mid(2)) rows.append({{},label(part),group,0,false});
        }
    }
    if (rows.isEmpty()) return invalid();
    return paint(700,int(rows.size())*46+24,[&](Canvas &p){
        if (!journey) p.line({180,30},{180,rows.size()*46.-10},t.border,2);
        qreal y=12;
        QPointF previous;
        for (const auto &r:rows) {
            const auto ink=color(r.section);
            if (r.header) {
                p.rect({12,y+3,676,40},t.mix(t.paper,ink,.11),8);
                p.text({26,y,645,46},r.name,16,true,t.title);
                previous={};
            } else if (!journey) {
                p.text({8,y,148,46},r.name,15,true,t.title,Qt::AlignRight);
                p.dot({180,y+23},r.name.isEmpty()?3:6,ink,t.paper,2);
                p.text({202,y,476,46},r.detail);
            } else {
                p.text({26,y,200,46},r.name,15,true);
                p.text({228,y,160,46},r.detail,13,false,t.subtle);
                for (int i=1;i<=5;++i) p.dot({375.+i*52,y+23},3,t.border);
                QPointF dot(375.+r.score*52,y+23);
                if (!previous.isNull()) p.line(previous,dot,t.mix(ink,t.paper,.38),2);
                p.dot(dot,7,ink,t.paper,2);
                previous=dot;
                p.text({648,y,40,46},QString::number(r.score),14,true,ink);
            }
            y+=46;
        }
    });
}

Figure Chart::quadrant() const
{
    struct Entry {QString name;QPointF point;};
    QList<Entry> entries;
    QStringList headers(4,QString()),axes(4,QString());
    static const QRegularExpression axis(R"(^([xy])-axis\s+(.+)$)");
    static const QRegularExpression titlePattern(R"(^quadrant-([1-4])\s+(.+)$)");
    static const QRegularExpression entry(R"(^(.+?)\s*:\s*\[\s*([.\d]+)\s*,\s*([.\d]+)\s*\])");
    for (const auto &l:lines) {
        if (const auto m=axis.match(l.s);m.hasMatch()) {
            const int i=m.captured(1)=="y" ? 2 : 0;
            const auto parts=m.captured(2).split("-->");
            axes[i]=label(parts[0]);
            axes[i+1]=label(parts.value(1));
        } else if (const auto m=titlePattern.match(l.s);m.hasMatch()) {
            headers[m.captured(1).toInt()-1]=label(m.captured(2));
        } else if (const auto m=entry.match(l.s);m.hasMatch()) {
            bool a=false,b=false;
            const auto x=m.captured(2).toDouble(&a),y=m.captured(3).toDouble(&b);
            if (!a || !b || x>1 || y>1) return invalid(l.number);
            entries.append({label(m.captured(1)),{x,y}});
        } else return invalid(l.number);
    }
    if (entries.isEmpty() || entries.size()>100) return invalid();
    return paint(736,470,[&](Canvas &p){
        for (int i=0;i<4;++i) {
            const auto x=(i==0 || i==3) ? 400. : 82.;
            const auto y=i>=2 ? 223. : 16.;
            p.rect({x,y,316,205},t.mix(t.paper,color(i),.10),5);
            p.text({x+10,y+5,294,26},headers[i],14,true,t.subtle,Qt::AlignCenter);
        }
        p.text({82,431,300,31},axes[0],14,true);
        p.text({416,431,300,31},axes[1],14,true,t.ink,Qt::AlignRight);
        p.text({0,397,76,31},axes[2],14,true,t.ink,Qt::AlignRight);
        p.text({0,12,76,31},axes[3],14,true,t.ink,Qt::AlignRight);
        const QFontMetricsF font(interfaceFont({},14));
        QList<QRectF> occupied;
        for (const auto &entry:entries) {
            const auto x=82+634*entry.point.x(), y=428-412*entry.point.y();
            const auto width=qBound(30.,font.horizontalAdvance(entry.name)+5,166.);
            QRectF box(x>708-width ? x-11-width : x+10,y-11,width,22);
            for (int k=0;k<7 && std::any_of(occupied.begin(),occupied.end(),[&](auto r){return r.intersects(box);});++k)
                box.moveTop(y-11+(y<300 ? 1 : -1)*23*(k+1));
            occupied.append(box);
            if (qAbs(box.center().y()-y)>14) p.line({x,y},box.center(),t.muted);
            p.dot({x,y},6,t.accent,t.paper,2);
            p.text(box,entry.name,14,true,t.ink);
        }
    });
}

Figure Chart::sankey() const
{
    struct Node {
        QString name;
        qreal in=0,out=0,x=0,y=0,startIn=0,startOut=0;
        int degree=0,depth=0;
        QList<int> destinations;
        qreal total() const {return qMax(in,out);}
    };
    struct Link {int from,to;qreal value;};
    QList<Node> nodes;
    QList<Link> edges;
    QHash<QString,int> id;
    auto index=[&](const QString &name){
        if (!id.contains(name)) {id.insert(name,nodes.size());nodes.append(Node{name});}
        return id.value(name);
    };
    for (const auto &l:lines) {
        QStringList parts;
        QString cell;
        bool quoted=false;
        for (int i=0;i<l.s.size();++i) {
            const auto ch=l.s[i];
            if (ch=='"') {
                if (quoted && i+1<l.s.size() && l.s[i+1]=='"') {cell+='"';++i;}
                else quoted=!quoted;
            } else if (ch==',' && !quoted) {parts<<cell.trimmed();cell.clear();}
            else cell+=ch;
        }
        parts<<cell.trimmed();
        bool ok=false;
        const auto amount=parts.value(2).toDouble(&ok);
        if (quoted || parts.size()!=3 || !ok || parts[0].isEmpty() || parts[1].isEmpty()
            || !std::isfinite(amount) || amount<=0 || amount>1e15) return invalid(l.number);
        const int a=index(parts[0]), b=index(parts[1]);
        nodes[a].out+=amount;
        nodes[b].in+=amount;
        ++nodes[b].degree;
        nodes[a].destinations<<b;
        edges.append({a,b,amount});
    }
    if (edges.isEmpty() || nodes.size()>96) return invalid();
    QList<int> queue;
    for (int i=0;i<nodes.size();++i) if (!nodes[i].degree) queue<<i;
    int maxDepth=0;
    for (int i=0;i<queue.size();++i) {
        auto &a=nodes[queue[i]];
        for (const int j:a.destinations) {
            auto &b=nodes[j];
            b.depth=qMax(b.depth,a.depth+1);
            maxDepth=qMax(maxDepth,b.depth);
            if (--b.degree==0) queue<<j;
        }
    }
    if (queue.size()!=nodes.size() || !maxDepth) return invalid();
    QList<QList<int>> columns(maxDepth+1);
    for (int i=0;i<nodes.size();++i) {
        auto &n=nodes[i];
        if (!n.out) n.depth=maxDepth;
        columns[n.depth]<<i;
    }
    int h=310;
    const int w=qMax(720,292+maxDepth*182);
    for (const auto &col:columns) h=qMax(h,64*int(col.size())+20);
    qreal scale=1e24;
    for (const auto &col:columns) {
        qreal sum=0;
        for (int i:col) sum+=nodes[i].total();
        if (!sum) return invalid();
        scale=qMin(scale,(h-44.-(col.size()-1)*41)/sum);
    }
    for (const auto &col:columns) {
        qreal size=(col.size()-1)*41;
        for (int i:col) size+=nodes[i].total()*scale;
        auto y=(h-size)*.5;
        for (int i:col) {
            auto &n=nodes[i];
            n.x=138.+n.depth*(w-292.)/maxDepth;
            n.startIn=n.startOut=n.y=y;
            y+=n.total()*scale+41;
        }
    }
    return paint(w,h,[&](Canvas &p){
        for (const auto &e:edges) {
            auto &a=nodes[e.from], &b=nodes[e.to];
            const auto width=e.value*scale;
            auto ink=color(e.from);
            ink.setAlpha(92);
            p.curve({a.x+14,a.startOut+width/2},{b.x,b.startIn+width/2},ink,qMax(.5,width));
            a.startOut+=width;
            b.startIn+=width;
        }
        for (int i=0;i<nodes.size();++i) {
            const auto &n=nodes[i];
            const auto height=n.total()*scale;
            p.rect({n.x,n.y,14,qMax(2.,height)},color(i),3);
            const qreal mid=n.y+height/2;
            const bool left=n.depth==0;
            const QRectF box(left?n.x-134:n.x+20,mid-19,126,21);
            const auto align=left?Qt::AlignRight:Qt::AlignLeft;
            if (!left && n.depth<maxDepth) p.rect(box.adjusted(-3,-1,3,17),t.paper,4);
            p.text(box,n.name,15,true,t.ink,align);
            p.text(box.translated(0,18),QString::number(n.total(),'g',6),12,false,t.subtle,align);
        }
    });
}

Figure Chart::git() const
{
    struct Commit {int branch,first,other;QString id,tag;};
    QStringList branches{"main"};
    QList<int> heads{-1};
    QList<Commit> commits;
    int current=0;
    static const QRegularExpression property(R"rx((id|tag|type):\s*(?:"([^"]*)"|(\S+)))rx");
    static const QRegularExpression namePattern(R"rx(^\w+\s+(?:"([^"]+)"|(\S+)))rx");
    for (const auto &l:lines) {
        const auto op=l.s.section(' ',0,0);
        const auto nameMatch=namePattern.match(l.s);
        const auto name=nameMatch.captured(1)+nameMatch.captured(2);
        if (op=="branch") {
            if (name.isEmpty() || branches.contains(name)) return invalid(l.number);
            branches<<name;
            heads.append(heads[current]);
            current=heads.size()-1;
        } else if (op=="checkout" || op=="switch") {
            current=branches.indexOf(name);
            if (current<0) return invalid(l.number);
        } else if (op=="commit" || op=="merge" || op=="cherry-pick") {
            int other=-1;
            QString id,tag;
            auto props=property.globalMatch(l.s);
            while (props.hasNext()) {
                const auto m=props.next();
                auto value=m.captured(2)+m.captured(3);
                if (m.captured(1)=="id") id=value;
                if (m.captured(1)=="tag") tag=value;
            }
            if (op=="merge") {
                const int index=branches.indexOf(name);
                if (index<0 || index==current || heads[index]<0) return invalid(l.number);
                other=heads[index];
            }
            if (op=="cherry-pick") {
                for (int i=0;i<commits.size();++i) if (commits[i].id==id) other=i;
                if (other<0) return invalid(l.number);
                id="*"+id;
            }
            if (id.isEmpty()) id=QString::number(commits.size()+1);
            commits.append({current,heads[current],other,id,tag});
            heads[current]=commits.size()-1;
        } else return invalid(l.number);
    }
    if (commits.isEmpty() || branches.size()>16 || commits.size()>150) return invalid();
    const int w=qMax(488,260+int(branches.size())*120);
    const int h=78+int(commits.size())*50;
    const auto pos=[&](int index){
        const int branch=commits[index].branch;
        return QPointF(72+branch*120,76+index*50);
    };
    return paint(w,h,[&](Canvas &p){
        for (int i=0;i<branches.size();++i) {
            const qreal x=72.+120.*i;
            p.line({x,46},{x,h-24.},t.border);
            p.rect({x-54,8,108,32},t.mix(t.paper,color(i),.12));
            p.text({x-50,8,100,32},branches[i],14,true,t.ink,Qt::AlignCenter);
        }
        for (int i=0;i<commits.size();++i) {
            const auto &c=commits[i];
            for (int from:{c.first,c.other})
                if (from>=0) p.curve(pos(from),pos(i),color(from==c.first ? c.branch : commits[from].branch),3,false);
        }
        const qreal textX=branches.size()*120+14;
        for (int i=0;i<commits.size();++i) {
            const auto &c=commits[i];
            const auto pt=pos(i);
            const auto ink=color(c.branch);
            p.dot(pt,8,ink,t.paper,2);
            if (c.other>=0) p.dot(pt,3,t.paper);
            p.text({textX,pt.y()-14,141,28},c.id,14,true);
            if (!c.tag.isEmpty()) {
                p.rect({textX+145,pt.y()-13,90,26},t.mix(t.paper,ink,.14));
                p.text({textX+149,pt.y()-13,82,26},c.tag,13,true,t.title,Qt::AlignCenter);
            }
        }
    });
}

Figure Chart::gantt() const
{
    struct Task {
        QString name,section,id,start,end;
        int line=0;
        bool done=false,critical=false,milestone=false,active=false;
        QDateTime a,b;
    };
    QList<Task> tasks;
    QString section,format="yyyy-MM-dd";
    QHash<QString,int> ids;
    bool weekdays=false;
    static const QRegularExpression duration(R"(^(\d+(?:\.\d+)?)\s*(ms|s|m|h|d|w)$)");
    for (const auto &l:lines) {
        const auto key=l.s.section(' ',0,0);
        const auto rest=l.s.mid(key.size()).trimmed();
        if (key=="dateFormat") {
            format=rest;
            format.replace("YYYY","yyyy").replace("YY","yy").replace("DD","dd");
        } else if (key=="section") section=label(rest);
        else if (key=="excludes") {
            if (rest!="weekends") return invalid(l.number);
            weekdays=true;
        } else if (key=="axisFormat" || key=="tickInterval" || key=="todayMarker" || key=="weekday" ||
                   key=="inclusiveEndDates" || key=="weekend" || key=="vert" || key=="click") continue;
        else {
            const auto colon=l.s.indexOf(':');
            if (colon<1) return invalid(l.number);
            Task task;
            task.name=label(l.s.left(colon));
            task.line=l.number;
            task.section=section;
            auto parts=l.s.mid(colon+1).split(',',Qt::SkipEmptyParts);
            for (auto &s:parts) s=s.trimmed();
            task.done=parts.removeAll("done")>0;
            task.active=parts.removeAll("active")>0;
            task.critical=parts.removeAll("crit")>0;
            task.milestone=parts.removeAll("milestone")>0;
            if (parts.isEmpty() || parts.size()>3) return invalid(l.number);
            task.end=parts.takeLast();
            if (!parts.isEmpty()) task.start=parts.takeLast();
            if (!parts.isEmpty()) {
                task.id=parts.takeLast();
                if (ids.contains(task.id)) return invalid(l.number);
                ids.insert(task.id,tasks.size());
            }
            tasks<<task;
        }
    }
    if (tasks.isEmpty()) return invalid();
    auto date=[&](const QString &s) {
        auto dt=QDateTime::fromString(s,format);
        dt.setTimeZone(QTimeZone::utc());
        return dt;
    };
    for (int pass=0;pass<=tasks.size();++pass) {
        bool changed=false;
        for (int i=0;i<tasks.size();++i) {
            auto &task=tasks[i];
            if (!task.a.isValid()) {
                if (task.start.startsWith("after ")) {
                    QDateTime start;
                    bool ready=true;
                    for (const auto &id:task.start.mid(6).split(' ',Qt::SkipEmptyParts)) {
                        const auto j=ids.value(id,-1);
                        if (j<0) return invalid(task.line);
                        if (!tasks[j].b.isValid()) {ready=false;break;}
                        start=qMax(start,tasks[j].b);
                    }
                    if (!ready) continue;
                    task.a=start;
                } else if (task.start.isEmpty()) {
                    if (!i) task.a=QDateTime(QDate::currentDate(),QTime(0,0),QTimeZone::utc());
                    else {
                        if (!tasks[i-1].b.isValid()) continue;
                        task.a=tasks[i-1].b;
                    }
                } else task.a=date(task.start);
                if (!task.a.isValid()) return invalid(task.line);
                if (weekdays && task.a.date().dayOfWeek()>5)
                    task.a=task.a.addDays(8-task.a.date().dayOfWeek());
                changed=true;
            }
            if (task.b.isValid()) continue;
            const auto m=duration.match(task.end);
            if (m.hasMatch()) {
                const double amount=m.captured(1).toDouble();
                const auto unit=m.captured(2);
                if (!std::isfinite(amount) || amount>10000000.) return invalid(task.line);
                if (weekdays && unit=="d" && amount==std::floor(amount)) {
                    const int whole=int(amount);
                    const int extra=2*((task.a.date().dayOfWeek()-1+whole)/5);
                    task.b=task.a.addDays(whole+extra);
                } else {
                    const qreal ms=unit=="w"?604800000.:unit=="d"?86400000.:unit=="h"?3600000.:
                                   unit=="m"?60000.:unit=="s"?1000.:1.;
                    task.b=task.a.addMSecs(qRound64(ms*amount));
                }
            } else if (task.end.startsWith("until ")) {
                const auto j=ids.value(task.end.mid(6).trimmed(),-1);
                if (j<0) return invalid(task.line);
                if (!tasks[j].a.isValid()) continue;
                task.b=tasks[j].a;
            } else task.b=date(task.end);
            if (!task.b.isValid() || task.b<task.a) return invalid(task.line);
            changed=true;
        }
        if (!changed) break;
    }
    auto min=tasks[0].a,max=tasks[0].b;
    int height=58;
    section.clear();
    for (const auto &task:tasks) {
        if (!task.a.isValid() || !task.b.isValid()) return invalid(task.line);
        if (task.section!=section) {section=task.section;height+=32;}
        min=qMin(min,task.a);
        max=qMax(max,task.b);
        height+=38;
    }
    const auto span=qMax(qint64(1),min.msecsTo(max));
    const int ticks=qBound(1,int(qMin<qint64>(6,min.daysTo(max))),6);
    const QString pattern=span<86400000 ? "HH:mm" : span>300*86400000LL ? "yyyy-MM" : "MM/dd";
    return paint(768,height,[&](Canvas &p){
        for (int i=0;i<=ticks;++i) {
            const auto x=194.+532.*i/ticks;
            p.line({x,40},{x,height-12.},t.border);
            p.text({x-39,3,78,32},min.addMSecs(span*i/ticks).toString(pattern),13,true,t.subtle,Qt::AlignCenter);
        }
        int group=0;
        double y=44;
        section.clear();
        for (const auto &task:tasks) {
            if (section!=task.section) {
                section=task.section;
                p.rect({8,y,750,31},t.card);
                p.text({16,y,680,31},section,14,true,t.title);
                ++group;
                y+=32;
            }
            p.text({18,y,161,38},task.name,14,task.active);
            const auto x=194.+532.*min.msecsTo(task.a)/span;
            const auto width=532.*task.a.msecsTo(task.b)/span;
            const auto color=task.critical ? p.color(6) : p.color(group);
            if (task.milestone) p.dot({x+width/2,y+19},7,color,t.paper);
            else {
                const auto ink=task.done ? t.mix(color,t.paper,.6) : color;
                p.rect({x,y+9,qMax(3.,width),20},ink,5,task.active ? t.title : QColor());
                if (task.done && width>26) p.text({x+6,y+8,20,21},QStringLiteral("✓"),13,true,t.title);
            }
            y+=38;
        }
    });
}

} // namespace

std::optional<Figure> nativeChart(const QString &source,const Theme &palette)
{
    Chart c;
    c.t=palette;
    int n=0;
    bool front=false;
    for (auto raw:source.split('\n')) {
        ++n;
        raw.replace('\t',"    ");
        auto s=raw.trimmed();
        if (s.isEmpty() || s.startsWith("%%")) continue;
        if (s=="---" && c.type.isEmpty()) {front=!front;continue;}
        if (s.startsWith("title:",Qt::CaseInsensitive) || s.startsWith("title ",Qt::CaseInsensitive)) {
            c.title=label(s.mid(6));
            continue;
        }
        if (front || s.startsWith("accTitle:") || s.startsWith("accDescr:")) continue;
        if (c.type.isEmpty()) {
            c.header=s;
            c.type=s.section(' ',0,0).toLower().remove(':');
            if (c.type=="pie" && s.contains("title ",Qt::CaseInsensitive))
                c.title=label(s.mid(s.indexOf("title ",0,Qt::CaseInsensitive)+6));
            continue;
        }
        c.lines.append({s,n,int(raw.indexOf(s))});
    }
    if (c.type=="pie") return c.pie();
    if (c.type=="timeline" || c.type=="journey") return c.timeline(c.type=="journey");
    if (c.type=="mindmap") return c.mindmap();
    if (c.type=="quadrantchart") return c.quadrant();
    if (c.type=="sankey-beta" || c.type=="sankey") return c.sankey();
    if (c.type=="gitgraph") return c.git();
    if (c.type=="gantt") return c.gantt();
    return std::nullopt;
}
} // namespace inkk
