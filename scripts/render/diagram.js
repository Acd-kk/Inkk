import {renderMermaidSVG} from 'beautiful-mermaid'

// QtSvg uses presentation attributes. Resolve the theme here, with no style
// sheets, font downloads, embedded image references or event attributes.
export function render(source, colors) {
  const {paper, text, accent, dim, line, card, border} = colors
  const theme = {
    text, 'text-sec': dim, 'text-muted': dim, 'text-faint': line,
    line, arrow: accent, 'node-fill': card, 'node-stroke': border,
    'group-fill': paper, 'group-hdr': card, 'inner-stroke': border, 'key-badge': card
  }
  const svg = renderMermaidSVG(source, {bg:paper, fg:text, accent, font:'Segoe UI',
                                      transparent:true, padding:18, nodeSpacing:30, layerSpacing:44})
    .replace(/<style[^>]*>[\s\S]*?<\/style>/g, '')
    .replace(/ style="--bg:[^"]*"/g, '')
    .replace(/var\(--bg\)/g, paper)
    .replace(/var\(--fg\)/g, text)
    .replace(/var\(--_([\w-]+)\)/g, (_, key) => theme[key] || text)
    .replace(/<rect ([^<>]*?)rx="0" ry="0"/g, '<rect $1rx="5" ry="5"')
    .replace(/<text ([^<>]*?)\by="([-\d.]+)"([^<>]*?) dy="([-\d.]+)"/g,
             (_,a,y,b,dy) => '<text ' + a + 'y="' + (Number(y)+Number(dy)) + '"' + b)
    .replace(/<text /g, '<text font-family="Microsoft YaHei UI" ')
  return {svg}
}
