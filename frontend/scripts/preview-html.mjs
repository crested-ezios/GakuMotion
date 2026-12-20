import { readFileSync, writeFileSync } from 'node:fs'
import { createHash } from 'node:crypto'
const base = new URL('../dist-preview/', import.meta.url)
const read = path => readFileSync(new URL(path, base), 'utf8').replace(/\r\n/g, '\n')
let html = read('index.html')
const js = read(html.match(/<script [^>]*src="([^"]+)"/)[1]).replace(/<\/script/gi, '<\\/script')
const css = read(html.match(/<link [^>]*href="([^"]+\.css)"/)[1])
const hash = createHash('sha256').update(js).digest('base64')
html = html.replace(/<script [^>]*src="[^"]+"[^>]*><\/script>/,'')
  .replace(/<link [^>]*href="[^"]+\.css"[^>]*>/, () => '<style>'+css+'</style>')
  .replace("script-src 'self'", "script-src 'sha256-"+hash+"'")
  .replace('</body>', () => '<script type="module">'+js+'</script></body>')
  .replace('<title>GakuMotion</title>', '<title>GakuMotion · 本地预览</title>')
writeFileSync(new URL('GakuMotion.html',base),html)
