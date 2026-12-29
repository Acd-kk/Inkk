#include "render/publication.h"
#include "render/textstyle.h"
#include "render/pagemetrics.h"
#include <QCryptographicHash>

namespace inkk {
namespace {

QString escaped(const QString &s) { return s.toHtmlEscaped().replace('\'',"&#39;"); }

QString font(QString family)
{
    if (family.isEmpty()) return {};
    family.remove('\'').remove('<').remove('>').remove('\\').remove('\r').remove('\n');
    return "'"+family+"',";
}

QString inlines(const Publication &pub, const QList<Run> &runs)
{
    QString html;
    for (const auto &run : runs) {
        auto content = escaped(run.text).replace("\n","<br>");
        if (run.figure >= 0) {
            const auto &asset = pub.assets[run.figure];
            const auto &fig = asset.figure;
            if (fig.valid()) {
                const bool svg = !fig.svg.isEmpty();
                const auto bytes = svg ? fig.svg : pngBytes(fig.pixels);
                const auto data = QString::fromLatin1(bytes.toBase64());
                const bool math=asset.type==FigureType::InlineMath;
                const auto scale=math ? QString(" style=\"width:%1em\"").arg(
                    inlineMathSize(fig.size,16,fig.size.width()).width()/16.,0,'f',3) : QString();
                content = QString("<img class=\"%1\" alt=\"%2\"%3 src=\"data:image/%4;base64,%5\">")
                    .arg(math ? "inline" : "illustration",escaped(run.text),scale,svg ? "svg+xml" : "png",data);
            } else {
                content = "<span class=\"missing\" title=\""+escaped(fig.error)+"\">"+content+"</span>";
            }
        }
        auto wrap = [&](Mark flag, QString tag) {
            if (run.has(flag)) content = "<"+tag+">"+content+"</"+tag+">";
        };
        wrap(Mark::Bold,"strong");
        wrap(Mark::Italic,"em");
        wrap(Mark::Strike,"del");
        wrap(Mark::Highlight,"mark");
        wrap(Mark::Underline,"u");
        wrap(Mark::Super,"sup");
        wrap(Mark::Sub,"sub");
        wrap(Mark::Footnote,"sup");
        wrap(Mark::Code,"code");
        if (!run.link.isEmpty()) content = "<a href=\""+escaped(run.link)+"\">"+content+"</a>";
        html += content;
    }
    return html;
}

QString tableHtml(const Publication &pub,const Section &part)
{
    QString out = "<div class=\"table\"><table>";
    for (int r=0;r<part.cells.size();++r) {
        if (r == 0) out += "<thead>";
        if (r == 1) out += "<tbody>";
        out += "<tr>";
        const QString cell = r == 0 ? "th" : "td";
        for (int c=0;c<part.cells[r].size();++c) {
            auto side = part.alignments[c] == Qt::AlignHCenter ? "center" :
                        part.alignments[c] == Qt::AlignRight ? "right" : "left";
            out += "<"+cell+" style=\"text-align:"+side+"\">"+inlines(pub,part.cells[r][c])+"</"+cell+">";
        }
        out += "</tr>";
        if (r == 0) out += "</thead>";
    }
    if (part.cells.size()>1) out += "</tbody>";
    return out+"</table></div>";
}

// A single fixed script, independent of all manuscript contents. Navigation still
// works if the browser disables JavaScript or the hash cannot be verified.
QString chapterTracking()
{
    return QStringLiteral(R"js((() => {
  const nav = document.querySelector("nav");
  const toc = nav.querySelector("details");
  const links = Array.from(nav.querySelectorAll("a"));
  const sections = document.querySelectorAll("article > :is(h1,h2,h3,h4,h5,h6)[id]");
  if (!sections.length || sections.length !== links.length) return;
  const wide = matchMedia("(min-width: 62rem)");
  let active, pending = false;
  function update() {
    pending = false;
    let low = 0, high = sections.length;
    const line = Math.min(110, innerHeight * 0.18);
    while (low + 1 < high) {
      const mid = Math.floor((low + high) / 2);
      if (sections[mid].getBoundingClientRect().top <= line) low = mid;
      else high = mid;
    }
    if (scrollY > 0 && scrollY + innerHeight >= document.documentElement.scrollHeight - 2)
      low = sections.length - 1;
    const next = links[low];
    if (active === next) return;
    if (active) active.removeAttribute("aria-current");
    active = next;
    next.setAttribute("aria-current", "location");
    if (wide.matches && toc.open) {
      const bounds = nav.getBoundingClientRect(), item = next.getBoundingClientRect();
      if (item.top < bounds.top + 26 || item.bottom > bounds.bottom - 20)
        nav.scrollTop += item.top - bounds.top - bounds.height / 3;
    }
  }
  function schedule() {
    if (!pending) { pending = true; requestAnimationFrame(update); }
  }
  function resize() {
    toc.open = wide.matches;
    if (active) active.removeAttribute("aria-current");
    active = null;
    schedule();
  }
  wide.addEventListener("change", resize);
  addEventListener("load", schedule);
  addEventListener("resize", schedule);
  addEventListener("scroll", schedule, {passive: true});
  if (document.fonts) document.fonts.ready.then(schedule);
  if (typeof ResizeObserver !== "undefined")
    new ResizeObserver(schedule).observe(document.querySelector("article"));
  resize();
})();)js");
}

QString css(const WritingStyle &s)
{
    const auto &t = s.colors;
    auto styles = QStringLiteral(R"css(
:root{--paper:%1;--ink:%2;--title:%3;--sub:%4;--link:%5;--card:%6;--line:%7;--accent:%8;--code:%9;}
*{box-sizing:border-box}html{scroll-padding-top:2rem}
body{margin:0;color:var(--ink);background:var(--paper);font:%10px/%11 %12system-ui,"Segoe UI","PingFang SC","Microsoft YaHei UI","Noto Sans CJK SC",sans-serif}
article{max-width:min(%13px,100%);margin:4rem auto 8rem;padding:0 1.6rem;overflow-wrap:anywhere}
h1,h2,h3,h4,h5,h6{font-weight:600;line-height:1.35;color:var(--title);margin:1em 0 .35em}
article>:first-child{margin-top:0}h1{font-size:1.625em}h2{font-size:1.375em}h3{font-size:1.2em}
h4{font-size:1.12em}h5{font-size:1.06em}h6{font-size:1em}
p{margin:0}p.gap{margin-top:.6em}
a{color:var(--link);text-underline-offset:3px}a:hover{text-decoration-thickness:2px}
strong{color:var(--title)}del,.missing,.footnote{color:var(--sub)}.footnote{font-size:.85em;margin:.5em 0}
code,pre{font-family:%14ui-monospace,"Cascadia Mono",Consolas,Menlo,"Noto Sans Mono CJK SC",monospace;font-size:.94em}
code{padding:.1em .32em;border-radius:4px;background:var(--code);color:var(--link)}
pre{padding:.7em 1em 1em;border-radius:10px;background:var(--card);white-space:pre-wrap;overflow-wrap:anywhere}
pre code{padding:0;color:inherit;background:none}pre small{display:block;color:var(--sub);border-bottom:1px solid var(--line);padding:0 0 .4em;margin-bottom:.6em}
blockquote,aside{border-inline-start:4px solid var(--stripe,var(--accent));padding:.7em 1em;background:var(--card);border-radius:6px;margin:1.2em 0}
aside b{display:block;color:var(--stripe)}hr{height:1px;border:0;background:var(--line);margin:2em 0}
figure{margin:1em 0;text-align:center}img{max-width:100%;height:auto}.inline{vertical-align:middle}
.table{overflow:auto;margin:1.4em 0}table{width:100%;border-collapse:collapse}th,td{border:1px solid var(--line);padding:.5em .85em}th{background:var(--card)}
ul,ol{margin:.35em 0;padding-inline-start:1.65em}li::marker{color:var(--accent)}li.task{list-style:none;margin-inline-start:-1.4em}input{accent-color:var(--accent)}
nav{max-width:min(%13px,100%);margin:1rem auto;padding:.9rem 1.6rem;color:var(--sub);font-size:.88em;overflow-wrap:anywhere}
nav a{display:block;text-decoration:none;color:var(--sub);line-height:1.55;min-height:2rem;padding-block:.32em;padding-right:.5em;border-left:2px solid var(--line);padding-left:calc(.85em + var(--indent)*.75em)}
nav a:hover,nav a:focus-visible{background:var(--card);color:var(--title)}
nav a[aria-current]{color:var(--accent);border-color:currentColor;font-weight:600}
summary{cursor:pointer}nav summary{font-weight:600;color:var(--title);margin-bottom:.8em}
@media(min-width:62rem){body.indexed{--rail:clamp(14rem,18vw,20rem);padding-inline-start:var(--rail)}
nav{position:fixed;left:0;top:0;bottom:0;width:var(--rail);overflow:auto;overscroll-behavior:contain;scrollbar-width:thin;margin:0;padding:3.75rem 1rem 3rem 1.6rem;border-right:1px solid var(--line);background:var(--paper)}}
@media(max-width:61.999rem){body.indexed article{margin-top:1.2rem}nav{background:var(--card);max-height:50vh;overflow:auto}nav details:not([open]) summary{margin:0}}
@media print{article{margin:0;max-width:none}nav{display:none}h1,h2,h3{break-after:avoid}pre,figure,tr{break-inside:avoid}}
)css");
    return styles.arg(t.paper.name(),t.ink.name(),t.title.name(),t.subtle.name(),t.link.name(),
        t.card.name(),t.border.name(),t.accent.name(),t.code.name())
        .arg(s.size).arg(double(s.leading)/100.,0,'f',2).arg(font(s.bodyFamily))
        .arg(s.width+50).arg(font(s.codeFamily));
}

} // namespace

QString webPage(const Publication &pub,bool toc)
{
    const auto &s = pub.style;
    QString body,links,list;
    int depth = 0;
    auto closeList = [&] {
        if (!list.isEmpty()) body += "</"+list+">\n";
        list.clear();
    };
    for (const auto &part : pub.sections) {
        const auto &b = part.block;
        if (!b.list()) closeList();
        const auto text = inlines(pub,part.runs);
        const auto id = escaped(part.id);
        switch (b.kind) {
        case Kind::Heading: {
            const auto tag = "h"+QString::number(b.depth);
            if (id.isEmpty()) {
                body += "<"+tag+">"+text+"</"+tag+">";
                break;
            }
            body += "<"+tag+" id=\""+id+"\">"+text+"</"+tag+">";
            links += "<a style=\"--indent:"+QString::number(b.depth-1)+"\" href=\"#"+id+"\">"
                     +escaped(withoutMarkup(part.text))+"</a>";
            break;
        }
        case Kind::Blank: break;
        case Kind::Rule: body += "<hr>"; break;
        case Kind::Table: body += tableHtml(pub,part); break;
        case Kind::Bullet: case Kind::Task: case Kind::Number: {
            const auto tag = b.kind == Kind::Number ? "ol" : "ul";
            if (list != tag || depth != b.depth || part.spaced) {
                closeList();
                depth = b.depth;
                list = tag;
                body += "<"+list+" style=\"margin-left:"+QString::number(qMin(depth,12)*1.4)+"em\"";
                if (b.kind == Kind::Number) body += " start=\""+QString::number(b.info.chopped(1).toInt())+"\"";
                body += ">";
            }
            if (b.kind == Kind::Task) {
                body += "<li class=\"task\"><input type=\"checkbox\" disabled";
                body += b.info == "[ ]" ? "> "+text+"</li>" : " checked> <del>"+text+"</del></li>";
            } else body += "<li>"+text+"</li>";
            break;
        }
        case Kind::Quote: body += "<blockquote>"+text+"</blockquote>"; break;
        case Kind::Callout:
            body += "<aside style=\"--stripe:"+calloutColor(b.info,s.colors).name()+"\"><b>"
                  +escaped(calloutLabel(b.info))+"</b>"+text+"</aside>";
            break;
        case Kind::Code: case Kind::Metadata: {
            const bool meta = b.kind == Kind::Metadata;
            if (meta) body += "<details><summary>"+escaped(b.info)+"</summary>";
            body += "<pre>";
            if (!pub.literal) body += "<small>"+escaped(b.info.isEmpty() ? "text" : b.info)+"</small>";
            body += "<code>";
            auto lines = part.text.split('\n');
            CodeState state=CodeState::None;
            for (auto &line : lines) line = codeHtml(line,b.info,s,&state);
            body += lines.join('\n')+"</code></pre>";
            if (meta) body += "</details>";
            break;
        }
        case Kind::Image: case Kind::Diagram: case Kind::Math: body += "<figure>"+text+"</figure>"; break;
        case Kind::Footnote:
            body += "<p class=\"footnote\" id=\""+id+"\">["+escaped(b.info)+"] "+text+"</p>";
            break;
        case Kind::Text:
            body+=part.spaced ? "<p class=\"gap\"" : "<p";
            if (page::indented(pub.style,b,part.text)) body+=" style=\"text-indent:2em\"";
            body+=">"+text+"</p>";
            break;
        }
        body += '\n';
    }
    closeList();
    const auto nav = toc && !links.isEmpty() ?
        "<nav><details open><summary>"+QObject::tr("目录")+"</summary>"+links+"</details></nav>\n" : QString();
    QString script,policy;
    if (!nav.isEmpty()) {
        const auto source=chapterTracking();
        const auto hash=QCryptographicHash::hash(source.toUtf8(),QCryptographicHash::Sha256).toBase64();
        policy="; script-src 'sha256-"+QString::fromLatin1(hash)+"'";
        script="<script>"+source+"</script>";
    }
    return "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
           "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; img-src data:; style-src 'unsafe-inline'"+policy+"\">"
           "<title>"+escaped(pub.title)+"</title><style>"+css(s)+"</style></head>\n"
           "<body class=\""+(nav.isEmpty() ? QString() : "indexed")+"\">"+nav+"<article>\n"+body+"</article>"+script+"</body></html>\n";
}

} // namespace inkk
