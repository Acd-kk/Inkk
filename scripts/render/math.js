// A fixed TeX package list. Never resolve \require or HTML actions.
import { mathjax } from 'mathjax-full/js/mathjax.js'
import { TeX } from 'mathjax-full/js/input/tex.js'
import { SVG } from 'mathjax-full/js/output/svg.js'
import { liteAdaptor } from 'mathjax-full/js/adaptors/liteAdaptor.js'
import { RegisterHTMLHandler } from 'mathjax-full/js/handlers/html.js'
import { SerializedMmlVisitor } from 'mathjax-full/js/core/MmlTree/SerializedMmlVisitor.js'
import 'mathjax-full/js/input/tex/ams/AmsConfiguration.js'
import 'mathjax-full/js/input/tex/boldsymbol/BoldsymbolConfiguration.js'
import 'mathjax-full/js/input/tex/newcommand/NewcommandConfiguration.js'
import 'mathjax-full/js/input/tex/mathtools/MathtoolsConfiguration.js'
import 'mathjax-full/js/input/tex/cancel/CancelConfiguration.js'

const adapter = liteAdaptor()
RegisterHTMLHandler(adapter)
const input = new TeX({
  packages: ['base', 'ams', 'boldsymbol', 'mathtools', 'cancel', 'newcommand'],
  maxBuffer: 16384,
  maxMacros: 600,
  formatError: (_, error) => { throw new Error(error.message) }
})
const doc = mathjax.document('', {InputJax: input, OutputJax: new SVG({ fontCache: 'none' })})
const visitor = new SerializedMmlVisitor()
export function render(source, block, color) {
  doc.reset()
  const result = doc.convert(source, {display: block, em: 16, ex: 8, containerWidth: 1152})
  const svg = adapter.outerHTML(adapter.firstChild(result))
    .replace(/currentColor/g, color)
    .replace(/ (width|height)="([\d.]+)ex"/g, (_, key, n) => ' ' + key + '="' + Number(n)*8 + '"')
  const tree = doc.convert(source, {display: block, end: 20})
  return {svg, mathml: visitor.visitTree(tree)}
}
