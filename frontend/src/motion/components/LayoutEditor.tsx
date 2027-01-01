import { useState, useRef } from 'react'
import { RiLayoutGridLine, RiArrowUpLine, RiArrowDownLine, RiEyeLine, RiEyeOffLine, RiDraggable } from '@remixicon/react'
import { Button } from '@/components/ui/button'

const groups = {
  library: { catalog: '曲库与导入', search: '搜索与筛选', songs: '曲目列表' },
  edit: { roster: '角色站位与动作分轨', empty: '空位提示', placement: '角色位置偏移', face: '表情幅度', arms: '角色物理', advanced: '高级动作设置' },
  camera: { mode: '镜头模式', transform: '镜头变换', follow: '跟随速率', saveCamera: '保存镜头' },
  stage: { scene: '当前舞台环境', audio: '游戏音频', lighting: '人物光照', visual: '舞台视觉控制', nodes: '高级场景编辑' },
  settings: { engine: '物理与运行', shortcuts: '快捷键', folders: '外部曲库', workspace: '工作区与开发选项' },
}
type Group = keyof typeof groups
type Order = { order: string[]; hidden: string[] }
type Layout = Partial<Record<Group, Order>>
const key = 'gakumotion.layout.v1'
const pages = Object.keys(groups) as Group[]
function parse(raw: string): Layout {
  const doc = JSON.parse(raw)
  if (doc?.version !== 1 || !doc.groups || typeof doc.groups !== 'object' || Array.isArray(doc.groups)) throw Error()
  const result: Layout = {}
  for (const id of pages) {
    const record = doc.groups[id]
    if (!record) continue
    const ids = Object.keys(groups[id])
    if (id === 'edit' || id === 'camera') for (const k of ['order','hidden']) {
      if (Array.isArray(record[k])) record[k] = record[k].filter((x:string) => !(id === 'edit' ? ['actors','diagnostics','tracks','audio','picture'] : ['lens']).includes(x))
    }
    const valid = (a: unknown): a is string[] => Array.isArray(a) && a.every(x => ids.includes(x)) && new Set(a).size === a.length
    if (!valid(record.order) || !valid(record.hidden) || !ids.some(x => x !== 'empty' && !record.hidden.includes(x))) throw Error()
    if (id === 'stage' && record.order.includes('nodes')) {
      const added = ['audio','lighting'].filter(x => !record.order.includes(x))
      record.order.splice(record.order.indexOf('nodes'), 0, ...added)
      if (record.order.join(',') === 'scene,visual,audio,lighting,nodes') record.order = [...ids]
    }
    result[id] = { order: [...new Set<string>([...record.order, ...ids])], hidden: record.hidden }
  }
  return result
}
function read(): Layout {
  try { return parse(localStorage.getItem(key) || '') } catch { return {} }
}
const serialize = (layout: Layout) => JSON.stringify({ version: 1, groups: layout }, null, 2)
function rules(layout: Layout) {
  return pages.map(id => {
    const record = layout[id]
    if (!record) return ''
    const root = '.gm-content [data-gm-group="' + id + '"]'
    const base = id === 'library' ? '' : root + ':not([hidden]){display:flex;flex-direction:column;gap:14px}' +
      root + '>.gm-module-pair{display:contents}' + root + ' [data-gm-module]{margin-block:0}'
    return base + record.order.map((name, i) => root + ' [data-gm-module="' + name + '"]{order:' + (i+1) +
      (record.hidden.includes(name) ? ';display:none!important' : '') + '}').join('')
  }).join('')
}
export function LayoutEditor({page}: {page: string}) {
  const [saved, setSaved] = useState(read)
  const [draft, setDraft] = useState<Layout | null>(null)
  const [message, setMessage] = useState('')
  const [hover, setHover] = useState('')
  const file = useRef<HTMLInputElement>(null)
  const drag = useRef('')
  const current = page === 'motion' ? 'edit' : page
  const group = pages.find(x => x === current)
  const labels: Record<string,string> = group ? groups[group] : {}
  const layout = draft ?? saved
  const {order,hidden} = (group && layout[group]) || { order: Object.keys(labels), hidden: [] as string[] }
  const update = (value?: Order) => {
    if (!group) return
    const next = {...layout}
    if (value) next[group] = value
    else delete next[group]
    setDraft(next); setMessage('')
  }
  function move(name: string, to: number) {
    if (!order.includes(name) || to<0 || to>=order.length) return
    const next = order.filter(x => x!==name)
    next.splice(to,0,name)
    update({order:next,hidden})
    requestAnimationFrame(() => document.querySelector('.gm-content [data-gm-module="'+name+'"]')?.scrollIntoView({block:'nearest'}))
  }
  function save() {
    try {
      localStorage.setItem(key,serialize(layout))
      setSaved(layout); setDraft(null); setMessage(''); setHover('')
    } catch { setMessage('浏览器无法保存，请先导出布局。') }
  }
  function download() {
    const a = document.createElement('a')
    a.href = URL.createObjectURL(new Blob([serialize(layout)],{type:'application/json'}))
    a.download = 'GakuMotion-layout.json'; a.click()
    setTimeout(() => URL.revokeObjectURL(a.href),1000)
  }
  const visible = order.filter(x => !hidden.includes(x) && x!=='empty')
  return <>
    <style>{rules(layout)}{draft && order.includes(hover) ? '.gm-content [data-gm-module="'+hover+'"]{outline:2px solid hsl(var(--primary));outline-offset:2px}' : ''}</style>
    <div className="gm-layout-toggle">
      <Button size="sm" variant={draft ? 'default' : 'outline'} className="h-7 gap-1.5 text-xs"
        aria-expanded={!!draft} onClick={() => {if (draft) save(); else setDraft(saved)}}>
        <RiLayoutGridLine className="size-4" />{draft ? '保存布局' : '编辑布局'}
      </Button>
    </div>
    {draft && <aside className="gm-editor" aria-label="模块布局">
      <div className="flex items-center justify-between">
        <strong className="text-sm">模块布局</strong>
        <Button size="sm" variant="ghost" className="h-7 text-xs" onClick={() => {setDraft(null);setHover('');setMessage('')}}>取消</Button>
      </div>
      <p className="text-xs leading-relaxed text-muted-foreground">{group ? '拖动排列，点眼睛隐藏。切换页面可继续编辑。部分模块按场景显示。' : '请切换到主工作区页面。'}</p>
      <div className="min-h-0 flex-1 space-y-1 overflow-y-auto py-1">
        {order.map((id,i) => {
          const off = hidden.includes(id)
          const label = labels[id]
          return <div key={id} draggable className="gm-layout-row" data-layout-item={id}
            onMouseEnter={() => setHover(id)} onMouseLeave={() => setHover('')}
            onDragStart={e => {drag.current=id;e.dataTransfer.setData('text/plain',id);e.dataTransfer.effectAllowed='move'}}
            onDragOver={e => {if (order.includes(drag.current)) {e.preventDefault();setHover(id)}}}
            onDragEnd={() => {drag.current='';setHover('')}}
            onDrop={e => {e.preventDefault();move(drag.current,i);drag.current='';setHover('')}}>
            <RiDraggable className="size-4 shrink-0 text-muted-foreground" />
            <span className={'min-w-0 flex-1 truncate '+(off?'text-muted-foreground line-through':'')} title={label}>{label}</span>
            <button aria-label={'上移'+label} disabled={!i} onClick={() => move(id,i-1)}><RiArrowUpLine /></button>
            <button aria-label={'下移'+label} disabled={i===order.length-1} onClick={() => move(id,i+1)}><RiArrowDownLine /></button>
            <button aria-label={(off?'显示':'隐藏')+label} disabled={!off && id!=='empty' && visible.length<=1}
              onClick={() => update({order,hidden:off ? hidden.filter(x=>x!==id) : [...hidden,id]})}>
              {off ? <RiEyeOffLine /> : <RiEyeLine />}
            </button>
          </div>
        })}
      </div>
      {message && <p role="status" className="text-xs text-primary">{message}</p>}
      <div className="grid grid-cols-2 gap-2 border-t pt-3">
        <Button variant="outline" size="sm" onClick={() => update()}>重置本页</Button>
        <Button size="sm" onClick={save}>保存布局</Button>
        <Button variant="ghost" size="sm" onClick={() => file.current?.click()}>导入布局</Button>
        <Button variant="ghost" size="sm" onClick={download}>导出布局</Button>
      </div>
      <input type="file" hidden accept=".json" ref={file} onChange={async e => {
        const input=e.currentTarget, f=input.files?.[0]; input.value=''
        if (!f) return
        try {
          if (f.size>65536) throw Error()
          setDraft(parse(await f.text())); setMessage('已导入预览，保存后生效。')
        } catch {setMessage('布局文件无效，已保留原布局。')}
      }} />
    </aside>}
  </>
}
