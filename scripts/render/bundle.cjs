const esbuild = require('esbuild')
const fs = require('node:fs')
const path = require('node:path')
const out = path.join(__dirname, '../../resources/typeset')
fs.mkdirSync(out, {recursive: true})
process.chdir(__dirname)
// Qt's ECMAScript engine lacks Unicode property escapes and lookbehind.
// Narrow the width estimator and state ID patterns at build time.
const compat = fs.readFileSync('node_modules/beautiful-mermaid/dist/index.js','utf8')
  .replace('/\\p{Emoji_Presentation}|\\p{Extended_Pictographic}/u','/[\\u2600-\\u27bf\\ud83c-\\ud83e]/')
  .replaceAll('\\p{L}', '\\u00c0-\\uffff')
  .replaceAll('$/u)', '$/)')
  .replace('(?<!\\*)', '')
fs.writeFileSync('node_modules/inkk-compatible.mjs', compat)
for (const kind of ['math', 'diagram']) {
  esbuild.buildSync({
    absWorkingDir: __dirname,
    alias: {'beautiful-mermaid': './node_modules/inkk-compatible.mjs'},
    entryPoints: [kind+'.js'], bundle: true, minify: true, format: 'iife', globalName: 'inkk',
    target: 'es2017', platform:'browser', charset: 'ascii', legalComments: 'inline',
    banner: {js: fs.readFileSync("environment.js", "utf8")},
    outfile: path.join(out,kind+'.js')
  })
}
const licenses = ['beautiful-mermaid', 'elkjs', 'entities', 'mathjax-full'].map(name => {
  const pkg = path.join(__dirname, 'node_modules', name)
  const meta = JSON.parse(fs.readFileSync(path.join(pkg, 'package.json')))
  const license = fs.readdirSync(pkg).find(file => /^license(\.md)?$/i.test(file))
  return name + ' ' + meta.version + ' · https://www.npmjs.com/package/' + name
    + '\n' + (meta.repository?.url || meta.repository || '') + '\n'
    + fs.readFileSync(path.join(pkg,license), 'utf8')
})
fs.writeFileSync(path.join(out,'THIRD_PARTY.txt'), licenses.join('\n\n'))
