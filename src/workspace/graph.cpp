#include "graph.h"
#include "notelinks.h"
#include "ui/appearance.h"
#include "documents/session.h"
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QToolButton>
#include <QToolTip>
#include <QWheelEvent>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <functional>
#include <QTimer>

namespace inkk {
GraphModel linksFor(const Library &library,const QString &active,const QString &query,bool local,bool tags)
{
    GraphModel all,filtered;
    // Resolve using the same index as the editor, including non-Markdown
    // targets, then omit those targets from the rendered graph.
    const auto &files=library.files;
    const NoteLinks lookup(files);
    QList<int> vertices(files.size(),-1);
    QList<int> sources;
    QSet<int> selected;
    int focus = -1;
    for (int i=0;i<files.size();++i) {
        const auto &e = files[i];
        if (!isMarkdown(e.path)) continue;
        const bool current = e.path.compare(active,pathCase)==0;
        vertices[i]=all.vertices.size();
        sources.append(i);
        if (current) focus=vertices[i];
        all.vertices.append({lookup.displayName(i),e.path,{},0,false,current});
    }
    QHash<QString,int> tagIds;
    QSet<QPair<int,int>> pairs;
    auto edge = [&](int a,int b) {
        if (b==-1 || a==b) return;
        if (pairs.size()>=50000) {filtered.limited=true;return;}
        QPair<int,int> pair(qMin(a,b),qMax(a,b));
        if (pairs.contains(pair)) return;
        pairs.insert(pair);
        all.edges.append({a,b});
    };
    for (int i=0;i<sources.size();++i) {
        const auto &e = files[sources[i]];
        for (const auto &link : e.links) edge(i,vertices.value(lookup.resolve(e.path,link),-1));
        if (tags) for (const auto &tag : e.tags) {
            const auto id = tag.toCaseFolded();
            if (!tagIds.contains(id)) {
                if (tagIds.size()>=10000) {filtered.limited=true;continue;}
                tagIds.insert(id,all.vertices.size());
                all.vertices.append({"#"+tag,{}, {},0,true});
            }
            edge(i,tagIds[id]);
        }
    }
    if (local && focus>=0) {
        selected.insert(focus);
        QSet<int> nearTags;
        for (auto [a,b] : all.edges) {
            if (a!=focus && b!=focus) continue;
            const auto other = a==focus ? b : a;
            selected.insert(other);
            if (all.vertices[other].tag) nearTags.insert(other);
        }
        for (auto [a,b] : all.edges)
            if (nearTags.contains(b)) selected.insert(a);
    }
    const QString text = query.trimmed();
    QSet<int> hits;
    if (!text.isEmpty()) {
        for (int i=0;i<all.vertices.size();++i) {
            if (local && focus>=0 && !selected.contains(i)) continue;
            auto &v=all.vertices[i];
            if (v.label.contains(text,Qt::CaseInsensitive) ||
                (i<sources.size() && (files[sources[i]].relative.contains(text,Qt::CaseInsensitive) ||
                                       files[sources[i]].title.contains(text,Qt::CaseInsensitive)))) {
                v.matched=true;
                hits.insert(i);
            }
        }
    }
    auto visible = hits;
    if (!text.isEmpty()) {
        for (auto [a,b] : all.edges)
            if (hits.contains(a) || hits.contains(b)) { visible.insert(a); visible.insert(b); }
    }
    QHash<int,int> remap;
    auto add = [&](int i) {
        if (i<0 || remap.contains(i) || (!text.isEmpty() && !visible.contains(i))) return;
        if (local && focus>=0 && !selected.contains(i)) return;
        if (remap.size()>=440) {filtered.limited=true;return;}
        remap.insert(i,filtered.vertices.size());
        filtered.vertices.append(all.vertices[i]);
    };
    add(focus);
    for (int i=0;i<all.vertices.size();++i) if (hits.contains(i)) add(i);
    for (const auto &[a,b] : all.edges) { add(a);add(b); }
    for (int i=0;i<all.vertices.size();++i) add(i);
    for (auto [a,b] : all.edges) {
        if (!remap.contains(a) || !remap.contains(b)) continue;
        const int u = remap[a],v = remap[b];
        filtered.edges.append({u,v});
        ++filtered.vertices[u].degree;
        ++filtered.vertices[v].degree;
    }
    filtered.limited |= library.limited;
    return filtered;
}

void arrange(GraphModel &model)
{
    const int n = model.vertices.size();
    if (!n) return;
    auto *v = model.vertices.data();
    for (int i=0;i<n;++i) {
        const double angle = i*std::numbers::pi*(3-std::sqrt(5.));
        const auto radius = 48*std::sqrt(double(i));
        v[i].pos = {radius*std::cos(angle),radius*std::sin(angle)};
    }
    // Bounded repulsion and spring relaxation run on a background thread.
    QList<QPointF> forces(n);
    const int steps = n<100 ? 145 : 56;
    for (int k=0;k<steps;++k) {
        const auto temp = 17.*(steps-k)/steps;
        for (int i=0;i<n;++i) forces[i] = -v[i].pos*.038;
        for (int i=0;i<n;++i) for (int j=0;j<i;++j) {
            const auto d = v[i].pos-v[j].pos;
            const auto d2 = qMax(1.,QPointF::dotProduct(d,d));
            if (d2>360000.) continue;
            const auto force = d*(37000./(d2*std::sqrt(d2)));
            forces[i] += force;
            forces[j] -= force;
        }
        for (const auto &[a,b] : std::as_const(model.edges)) {
            const auto d = v[a].pos-v[b].pos;
            const double length = std::sqrt(qMax(1.,QPointF::dotProduct(d,d)));
            const auto force = d*((length-94)*.095/length);
            forces[a] -= force;
            forces[b] += force;
        }
        for (int i=0;i<n;++i) {
            if (v[i].selected) continue;
            const auto d = forces[i];
            v[i].pos += d*qMin(.93,temp/std::sqrt(qMax(1.,QPointF::dotProduct(d,d))));
        }
    }
}

class GraphCanvas final : public QWidget
{
public:
    GraphModel model;
    Theme theme;
    QString empty;
    std::function<void(Vertex)> activate;

    GraphCanvas() {
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumHeight(66);
        setObjectName("graphCanvas");
    }
    void load(GraphModel data) {
        // Keep the current zoom, pan and manually arranged nodes when an
        // ordinary text edit or theme change didn't alter the graph.
        const bool same=data.edges==model.edges && data.vertices.size()==model.vertices.size() &&
            std::equal(data.vertices.cbegin(),data.vertices.cend(),model.vertices.cbegin(),[](const Vertex &a,const Vertex &b) {
                return a.path==b.path && a.tag==b.tag && a.selected==b.selected && a.matched==b.matched &&
                    (!a.tag || a.label==b.label);
            });
        if (same) {
            for (int i=0;i<data.vertices.size();++i) data.vertices[i].pos=model.vertices[i].pos;
        }
        model = std::move(data);
        hover = drag = -1;
        labels.clear();
        if (same) update();
        else fit();
    }
    void openMatch() {
        int first=-1;
        for (int i=0;i<model.vertices.size();++i) {
            if (!model.vertices[i].matched || model.vertices[i].tag) continue;
            if (first>=0) {
                setFocus(Qt::ShortcutFocusReason);
                highlight(first);
                return;
            }
            first=i;
        }
        if (first>=0) activate(model.vertices[first]);
    }
    void fit() {
        QRectF bounds;
        for (const auto &v : std::as_const(model.vertices))
            bounds |= QRectF(v.pos-QPointF(4,4),QSizeF(8,8));
        zoom = qBound(.05,qMin((width()-104.)/qMax(1.,bounds.width()),(height()-104.)/qMax(1.,bounds.height())),2.7);
        origin = rect().center()-bounds.center()*zoom;
        following = true;
        update();
    }
    void magnify(double factor,QPointF center) {
        auto was = zoom;
        zoom = qBound(.035,zoom*factor,12.);
        origin = center-(center-origin)*(zoom/was);
        following = false;
        update();
    }
protected:
    void resizeEvent(QResizeEvent *e) override {
        QWidget::resizeEvent(e);
        if (following) fit();
    }
    QPointF point(int index) const { return origin+model.vertices[index].pos*zoom; }
    qreal radius(int i) const {
        const auto &v = model.vertices[i];
        return (v.tag?5.:7.) + qMin(9.,std::sqrt(double(v.degree))*1.9) + (v.selected ? 2 : 0);
    }
    int hit(QPointF pos) const {
        int best=-1;
        qreal nearest=0;
        for (int i=0;i<model.vertices.size();++i) {
            const auto distance=QLineF(point(i),pos).length();
            if (distance<radius(i)+6 && (best<0 || distance<nearest)) {
                best=i;
                nearest=distance;
            }
        }
        if (best>=0) return best;
        for (auto it=labels.cbegin();it!=labels.cend();++it)
            if (it.value().contains(pos)) return it.key();
        return -1;
    }
    void highlight(int index) {
        hover=index;
        const auto &v=model.vertices[index];
        setAccessibleDescription(v.label+" "+v.path);
        const auto center=point(index);
        if (!rect().adjusted(23,23,-23,-23).contains(center.toPoint())) {
            origin+=rect().center()-center;
            following=false;
        }
        update();
    }
    void keyPressEvent(QKeyEvent *event) override {
        const int n=model.vertices.size();
        const int key=event->key();
        if (key==Qt::Key_0 || key==Qt::Key_Home) fit();
        else if (key==Qt::Key_Plus || key==Qt::Key_Equal || key==Qt::Key_Minus)
            magnify(key==Qt::Key_Minus ? .8 : 1.25,rect().center());
        else if (n && (key==Qt::Key_Left || key==Qt::Key_Up || key==Qt::Key_Right || key==Qt::Key_Down)) {
            const int step=key==Qt::Key_Left || key==Qt::Key_Up ? -1 : 1;
            int index=hover<0 && step<0 ? 0 : hover;
            const bool filtered=std::any_of(model.vertices.cbegin(),model.vertices.cend(),
                                            [](const Vertex &v){return v.matched;});
            do index=(index+step+n)%n; while (filtered && !model.vertices[index].matched);
            highlight(index);
        } else if (hover>=0 && (key==Qt::Key_Return || key==Qt::Key_Enter || key==Qt::Key_Space))
            activate(model.vertices[hover]);
        else QWidget::keyPressEvent(event);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        const auto &t = theme;
        p.fillRect(rect(),t.paper);
        if (model.vertices.isEmpty()) {
            p.setPen(t.subtle);
            p.drawText(rect().adjusted(18,18,-18,-18),Qt::AlignCenter|Qt::TextWordWrap,empty);
            return;
        }
        const auto subtle = t.mix(t.border,t.ink,.12);
        QSet<int> near;
        for (const auto &[a,b] : std::as_const(model.edges)) {
            const bool strong = hover==a || hover==b;
            if (strong) {near.insert(a);near.insert(b);}
            p.setPen(QPen(strong ? t.accent : subtle,strong ? 1.8 : 1.,model.vertices[b].tag ? Qt::DashLine : Qt::SolidLine));
            p.drawLine(point(a),point(b));
        }
        p.setPen(Qt::NoPen);
        const auto tag = QColor(t.dark?"#72c9b1":"#29977b");
        labels.clear();
        QList<QRectF> occupied;
        const int n = model.vertices.size();
        for (int i=0;i<n;++i) {
            const auto &v=model.vertices[i];
            const auto pt=point(i);
            const auto r=radius(i);
            if (v.selected || v.matched || hover==i) {
                p.setBrush(t.tint);
                p.drawEllipse(pt,r+7,r+7);
            }
            auto c = v.tag ? tag : v.selected || v.matched || hover==i ? t.accent : t.mix(t.paper,t.accent,.62);
            if (hover>=0 && !near.contains(i) && hover!=i) c=t.mix(t.paper,c,.35);
            p.setBrush(c);
            p.drawEllipse(pt,r,r);
            occupied.append(QRectF(pt-QPointF(r,r),QSizeF(2*r,2*r)));
        }
        for (int pass=0;pass<2;++pass) for (int i=0;i<n;++i) {
            const auto &v=model.vertices[i];
            const bool key = v.selected || i==hover || (v.matched && n<=32);
            if (key!=(pass==0)) continue;
            if (!key && n>100 && zoom<.35 && !near.contains(i)) continue;
            const auto pt=point(i);
            if (!rect().adjusted(-60,-60,60,60).contains(pt.toPoint())) continue;
            auto f=font(); f.setPixelSize(key?14:13);f.setBold(key);p.setFont(f);
            const auto fm=p.fontMetrics();
            const auto text=fm.elidedText(v.label,Qt::ElideRight,key?190:132);
            const int w=fm.horizontalAdvance(text)+10;
            QRectF box(qBound(0.,pt.x()-w/2.,qMax(0.,width()-double(w))),pt.y()+radius(i)+5,w,fm.height()+4);
            const auto collision = [&](QRectF r) {
                return std::any_of(occupied.cbegin(),occupied.cend(),[&](QRectF x){return x.intersects(r);});
            };
            if (box.bottom()>height() || collision(box)) box.moveBottom(pt.y()-radius(i)-5);
            if (!key && collision(box)) continue;
            occupied.append(box);
            labels.insert(i,box);
            p.setBrush(t.paper);
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(box,5,5);
            p.setPen(key?t.accent:v.tag?tag:t.ink);
            p.drawText(box,Qt::AlignCenter,text);
        }
    }
    void wheelEvent(QWheelEvent *e) override {
        const auto delta=e->pixelDelta().y() ? e->pixelDelta().y() : e->angleDelta().y();
        if (!delta) {e->ignore();return;}
        magnify(std::pow(1.16,delta/120.),e->position());
        e->accept();
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button()!=Qt::LeftButton) return;
        start = last = e->position();
        drag = hit(last);
        setCursor(Qt::ClosedHandCursor);
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (e->buttons()&Qt::LeftButton) {
            if (drag>=0) model.vertices[drag].pos += (e->position()-last)/zoom;
            else origin += e->position()-last;
            following = false;
            last=e->position();
        } else {
            hover = hit(e->position());
            setCursor(hover>=0?Qt::PointingHandCursor:Qt::OpenHandCursor);
            setToolTip(hover>=0 ? model.vertices[hover].label+"\n"+model.vertices[hover].path : QString());
        }
        update();
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (e->button()!=Qt::LeftButton) return;
        const int i=drag;
        drag=-1;
        setCursor(Qt::OpenHandCursor);
        if (i>=0 && QLineF(e->position(),start).length()<4) activate(model.vertices[i]);
    }
    void leaveEvent(QEvent *) override {hover=-1;update();}
private:
    double zoom = 1;
    int hover=-1,drag=-1;
    bool following=true;
    QPointF origin, start,last;
    QHash<int,QRectF> labels;
};

GraphPanel::GraphPanel(QWidget *parent) : QWidget(parent)
{
    setObjectName("graph");
    setMinimumWidth(305);
    auto *column = new QVBoxLayout(this);
    column->setContentsMargins(14,6,14,6);
    column->setSpacing(6);
    auto *header = new QHBoxLayout;
    auto *title = new QLabel(tr("知识图谱"));
    title->setObjectName("filename");
    header->addWidget(title);
    header->addStretch();
    header->addWidget(expand=toolButton(Glyph::Focus,tr("展开图谱"),16));
    auto *close = toolButton(Glyph::Close,tr("收起图谱"),16);
    header->addWidget(close);
    column->addLayout(header);
    search = new QLineEdit;
    search->setObjectName("graphFilter");
    search->setPlaceholderText(tr("搜索笔记或 #标签"));
    search->setAccessibleName(search->placeholderText());
    search->setClearButtonEnabled(true);
    column->addWidget(search);
    auto *tools = new QHBoxLayout;
    auto toggle = [&](QString text) {
        auto *button = new QToolButton;
        button->setText(text);
        button->setCheckable(true);
        button->setFixedSize(81,31);
        button->setCursor(Qt::PointingHandCursor);
        tools->addWidget(button);
        return button;
    };
    local = toggle(tr("仅看关联"));
    tags = toggle(tr("# 标签"));
    tags->setChecked(true);
    tools->addStretch();
    column->addLayout(tools);
    canvas = new GraphCanvas;
    canvas->setAccessibleName(title->text());
    canvas->activate = [this](Vertex v) {
        if (v.tag) search->setText(search->text()==v.label ? QString() : v.label);
        else emit openRequested(v.path);
    };
    column->addWidget(canvas,1);
    open = new QPushButton(tr("打开文件夹…"));
    column->addWidget(open);
    auto *bar = new QHBoxLayout;
    count = new QLabel;
    count->setObjectName("status");
    count->setMinimumWidth(65);
    bar->addWidget(count,1);
    auto *out = toolButton(Glyph::Minimize,tr("缩小"),16);
    auto *fit = toolButton(Glyph::Focus,tr("适应窗口"),16);
    auto *in = toolButton(Glyph::Plus,tr("放大"),16);
    for (auto *b : {out,fit,in}) bar->addWidget(b);
    column->addLayout(bar);
    delay=new QTimer(this);
    delay->setSingleShot(true);
    delay->setInterval(135);
    connect(delay,&QTimer::timeout,this,&GraphPanel::refresh);
    connect(open,&QPushButton::clicked,this,&GraphPanel::folderRequested);
    connect(out,&QToolButton::clicked,this,[this]{canvas->magnify(.8,canvas->rect().center());});
    connect(in,&QToolButton::clicked,this,[this]{canvas->magnify(1.25,canvas->rect().center());});
    connect(fit,&QToolButton::clicked,canvas,&GraphCanvas::fit);
    connect(close,&QToolButton::clicked,this,&GraphPanel::closeRequested);
    connect(expand,&QToolButton::clicked,this,&GraphPanel::expandRequested);
    connect(search,&QLineEdit::textChanged,this,[this]{
        ++generation;
        activateMatch=false;
        delay->start();
    });
    connect(search,&QLineEdit::returnPressed,this,[this] {
        if (search->text().trimmed().isEmpty()) return;
        if (!rendering && !delay->isActive()) {canvas->openMatch();return;}
        activateMatch=true;
        if (delay->isActive()) refresh();
    });
    connect(local,&QToolButton::clicked,this,&GraphPanel::refresh);
    connect(tags,&QToolButton::clicked,this,&GraphPanel::refresh);
}

void GraphPanel::display(const Library &input,const QString &name,const Theme &colors)
{
    if (library.root!=input.root || active!=name) activateMatch=false;
    library = input;
    active = name;
    theme = colors;
    canvas->theme = theme;
    canvas->update();
    local->setEnabled(std::any_of(library.files.cbegin(),library.files.cend(),[&](const Entry &e) {
        return isMarkdown(e.path) && e.path.compare(name,pathCase)==0;
    }));
    open->setVisible(library.root.isEmpty());
    refresh();
}

void GraphPanel::setExpanded(bool expanded)
{
    setGlyph(expand,expanded ? Glyph::ExitFocus : Glyph::Focus);
    expand->setToolTip(expanded ? tr("返回写作") : tr("展开图谱"));
    QTimer::singleShot(0,canvas,&GraphCanvas::fit);
}

void GraphPanel::refresh()
{
    delay->stop();
    const int id=++generation;
    if (rendering) return;
    rendering=true;
    count->setText(tr("整理关联…"));
    auto *worker = new QFutureWatcher<GraphModel>(this);
    connect(worker,&QFutureWatcher<GraphModel>::finished,this,[this,worker,id] {
        worker->deleteLater();
        rendering=false;
        if (id!=generation) {
            if (!delay->isActive()) refresh();
            return;
        }
        auto data = worker->result();
        canvas->empty = library.root.isEmpty() ? tr("打开文件夹，查看笔记之间的链接与共同标签。")
                                               : tr("没有匹配的笔记");
        count->setText(tr("%1 个节点 · %2 条关联").arg(data.vertices.size()).arg(data.edges.size())
                       +(data.limited ? "  …" : ""));
        count->setToolTip(data.limited ? tr("仅显示部分节点，请缩小搜索范围。") : tr("拖动平移，滚轮缩放，点击节点打开笔记。"));
        canvas->load(std::move(data));
        if (activateMatch) {
            activateMatch=false;
            if (isVisible() && search->hasFocus()) canvas->openMatch();
        }
    });
    worker->setFuture(QtConcurrent::run([lib=library,file=active,q=search->text(),
                                         single=local->isEnabled()&&local->isChecked(),show=tags->isChecked()] {
        auto data=linksFor(lib,file,q,single,show);
        arrange(data);
        return data;
    }));
}
} // namespace inkk
