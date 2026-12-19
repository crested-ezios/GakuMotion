import * as React from 'react'
import { Button } from '@/components/ui/button'
import { Checkbox } from '@/components/ui/checkbox'
import { Label } from '@/components/ui/label'
import { Slider } from '@/components/ui/slider'
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'
import { getMotionBridge } from '../bridge'
import { t } from '../i18n'
import type { PerformanceAction, PerformanceState } from '../protocol/rpc'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { DragFloat } from './DragFloat'
import { formatMmSs } from '../time'
import { CollapsiblePropertySection, PropertySection } from './PropertyGroup'

const row = 'flex flex-wrap items-center gap-2'
const hint = 'text-xs text-muted-foreground'
const body = 'space-y-3 px-3.5 py-3'

type Send = (action: PerformanceAction, value?: number, key?: string, motion?: string) => Promise<void>

// Match only sibling clips with the same stem and a numeric or alphabetic suffix.
export function siblingTrack(name: string, index: number) {
  const match = name.match(/^(.*?)([ _.-]+)(\d+|[A-Za-z])$/)
  if (!match) return null
  const suffix = match[3]
  if (/^\d+$/.test(suffix)) return match[1] + match[2] + String(Number(suffix) + index).padStart(suffix.length, '0')
  const code = suffix.charCodeAt(0) + index
  if (code > (suffix === suffix.toLowerCase() ? 122 : 90)) return null
  return match[1] + match[2] + String.fromCharCode(code)
}

function TrackAssignments({ state, send, locked }: { state: PerformanceState; send: Send; locked: boolean }) {
  const lang = useMotionLanguage()
  const formation = useMotionStore(s => s.formation)
  const library = useMotionStore(s => s.library.entries)
  const key = useMotionStore(s => s.loaded.motionKey)
  const [draft, setDraft] = React.useState<Record<string, string>>({})
  const [offset, setOffset] = React.useState<Record<string, number>>({})
  const slots = formation.slots.filter(s => s.occupied)
  const song = library.find(m => m.id === key)
  const tracks = Array.from({ length: Math.max(1, formation.trackPositionCount) }, (_, i) => t(lang, 'import.slotName', { slot: i + 1 }))
  const items = Object.fromEntries(tracks.map((name, i) => [String(i), name]))
  const options = React.useMemo(() => Object.fromEntries([
    ['', t(lang, 'performance.follow')],
    ...library.filter(m => m.hasMotion && m.id !== key).map(m => [m.id, m.title || m.id]),
  ]), [library, key, lang])
  if (slots.length < 2) return null
  const matches: Record<string, string> = {}
  if (song) {
    const parent = (path: string) => path.replaceAll('\\', '/').split('/').slice(0, -1).join('/')
    slots.forEach((slot, i) => {
      if (!i) return
      const name = siblingTrack(song.title, i)
      if (!name) return
      const results = library.filter(m => m.hasMotion && m.title === name && parent(m.directory) === parent(song.directory))
      if (results.length === 1) matches[String(slot.actorToken)] = results[0].id
    })
  }
  const align = () => {
    if (!song) return
    const anchor = slots[0].offset
    const origin = song.positions.find(p => p.slot === slots[0].sourceSlotIndex + 1)
    if (!origin) return
    const angle = (anchor.yawDegrees - origin.yawDegrees) * Math.PI / 180
    for (const slot of slots.slice(1)) {
      const pos = song.positions.find(p => p.slot === slot.sourceSlotIndex + 1)
      if (!pos) continue
      const x = pos.x - origin.x, z = pos.z - origin.z
      void motionStore.setFormationSlotOffset(slot.slotIndex, {
        x: anchor.x + x * Math.cos(angle) + z * Math.sin(angle),
        y: anchor.y + pos.y - origin.y,
        z: anchor.z + z * Math.cos(angle) - x * Math.sin(angle),
        yawDegrees: anchor.yawDegrees + pos.yawDegrees - origin.yawDegrees,
      })
    }
  }
  const disabled = locked || !key || !formation.active
  return (
    <CollapsiblePropertySection title={t(lang, 'performance.track')} summary={String(slots.length)} bodyClassName={body}>
      <div className={row}>
        <Button size="sm" variant="outline" disabled={disabled || tracks.length < 2} onClick={() => {
          for (const slot of slots) void motionStore.setFormationSlotSource(slot.slotIndex, slot.slotIndex < tracks.length ? slot.slotIndex : 0)
        }}>{t(lang, 'performance.reset')}</Button>
        <Button size="sm" variant="outline" disabled={disabled || !Object.keys(matches).length}
          onClick={() => setDraft(matches)}>{t(lang, 'performance.auto')}</Button>
        <Button size="sm" variant="outline" disabled={disabled || !song || song.positions.length < 2 ||
          !slots.every(s => song.positions.some(p => p.slot === s.sourceSlotIndex + 1))} onClick={align}>
          {t(lang, 'performance.align')}
        </Button>
      </div>
      {Object.keys(draft).length > 0 && <p className={hint}>{t(lang, 'performance.preview')}</p>}
      {slots.map(slot => {
        const token = String(slot.actorToken)
        const binding = state.tracks.find(track => track.token === token)
        const motion = draft[token] ?? binding?.motion ?? ''
        const delay = offset[token] ?? binding?.delay ?? 0
        const name = slot.displayName || slot.character || token
        return <div key={token} className="space-y-2 border-t border-border pt-2">
          <div className={row}>
            <Button size="sm" variant={slot.slotIndex === formation.selectedSlotIndex ? 'secondary' : 'ghost'}
              onClick={() => void motionStore.selectFormationSlot(slot.slotIndex)}>
              {slot.slotIndex + 1} · {name}
            </Button>
            {binding?.detached && <span className={hint}>{t(lang, 'performance.none')}</span>}
            <Select items={items} value={String(slot.sourceSlotIndex)} disabled={disabled || !!motion || !!binding?.detached}
              onValueChange={v => { if (v !== null) void motionStore.setFormationSlotSource(slot.slotIndex, Number(v)) }}>
              <SelectTrigger aria-label={name + ' ' + t(lang, 'performance.track')} className="ml-auto h-8 w-36 text-xs"><SelectValue /></SelectTrigger>
              <SelectContent>{tracks.map((label, i) => <SelectItem value={String(i)} key={i}>{label}</SelectItem>)}</SelectContent>
            </Select>
          </div>
          <div className={row}>
            <Select items={options} value={motion} disabled={disabled}
              onValueChange={v => { if (v !== null) setDraft(prev => ({ ...prev, [token]: String(v) })) }}>
              <SelectTrigger aria-label={name + ' ' + t(lang, 'performance.bind')} className="h-8 min-w-32 flex-1 text-xs"><SelectValue /></SelectTrigger>
              <SelectContent>{Object.entries(options).map(([id, label]) => <SelectItem key={id} value={id}>{String(label)}</SelectItem>)}</SelectContent>
            </Select>
            <DragFloat ariaLabel={name + ' ' + t(lang, 'performance.delay')} label={t(lang, 'performance.delay')} unit="s"
              value={delay} min={-60} max={60} disabled={disabled} step={0.01} decimals={2}
              onCommit={v => setOffset(prev => ({ ...prev, [token]: v }))} />
            <Button size="sm" variant="outline" disabled={disabled} onClick={() => void send('bind', delay, token, motion)}>
              {t(lang, 'performance.bind')}
            </Button>
            <Button size="sm" variant="ghost" disabled={disabled || !!binding?.detached || slot.slotIndex === 0}
              onClick={() => void send('detach', 0, token)}>{t(lang, 'performance.detach')}</Button>
          </div>
        </div>
      })}
    </CollapsiblePropertySection>
  )
}

export function PerformanceControls({ transportOnly = false, fallback = null }: { transportOnly?: boolean; fallback?: React.ReactNode }) {
  const lang = useMotionLanguage()
  const songKey = useMotionStore(s => s.loaded.motionKey)
  const epoch = useMotionStore(s => s.formation.actorEpoch)
  const [state, setState] = React.useState<PerformanceState>()
  const [error, setError] = React.useState('')
  const [pending, setPending] = React.useState(false)
  const [drag, setDrag] = React.useState<number>()
  const [lead, setLead] = React.useState<number>()
  const sequence = React.useRef(0)
  const writing = React.useRef(false)
  const poll = React.useCallback(async () => {
    const bridge = getMotionBridge()
    if (!bridge || writing.current) return
    const id = ++sequence.current
    try {
      const next = await bridge.request('performance.get', {})
      if (id === sequence.current) setState(next)
    } catch (err) {
      if (id === sequence.current) { setState(undefined); setError(String(err)) }
    }
  }, [])
  React.useEffect(() => {
    let cancelled = false
    let timer: ReturnType<typeof setTimeout>
    const tick = async () => {
      if (!document.hidden) await poll()
      if (!cancelled) timer = setTimeout(tick, 350)
    }
    void tick()
    return () => { cancelled = true; clearTimeout(timer); sequence.current++ }
  }, [poll])
  React.useEffect(() => { setDrag(undefined); setLead(undefined) }, [state?.revision, state?.active])
  const send = async (action: PerformanceAction, value = 0, key = '', motion = '') => {
    const bridge = getMotionBridge()
    if (!bridge || !state || writing.current || state.busy) return
    writing.current = true
    sequence.current++
    setPending(true)
    setError('')
    try {
      await bridge.request('performance.control', { revision: state.revision, action, value, key, motion })
    } catch (err) {
      setError(String(err))
    } finally {
      writing.current = false
      setPending(false)
      await poll()
    }
  }
  if (!state) return transportOnly ? fallback : error ? <p role="alert" className={hint}>{error}</p> : null
  const busy = pending || state.busy
  const locked = busy || !state.writable
  const native = state.viewing && !state.active
  if (transportOnly && (!state.live || (!native && !state.active))) return fallback
  const groups = new Map<string, PerformanceState['props']>()
  for (const prop of state.props) {
    if (!groups.has(prop.group)) groups.set(prop.group, [])
    groups.get(prop.group)!.push(prop)
  }
  return (
    <>
      {state.live && <PropertySection title={t(lang, 'performance.live')} bodyClassName={body} divided={false}
        actions={<Button size="sm" variant={state.active ? 'outline' : 'default'}
          disabled={busy || (!native && !state.active)}
          onClick={() => void send('takeover', Number(!state.active))}>
          {t(lang, state.active ? 'performance.return' : 'performance.take')}
        </Button>}>
        {!state.active && !native && <p className={hint}>{t(lang, 'performance.waiting')}</p>}
        {native && (
          <>
            <div className={row}>
              <Button size="sm" variant="outline" disabled={busy} onClick={() => void send('pause', Number(!state.paused))}>
                {t(lang, state.paused ? 'performance.play' : 'performance.pause')}
              </Button>
              <Button size="sm" variant="ghost" disabled={busy} onClick={() => void send('seek')}>{t(lang, 'performance.start')}</Button>
              <span className="ml-auto text-xs tabular-nums">{formatMmSs(drag ?? state.time)} / {formatMmSs(state.duration)}</span>
            </div>
            <Slider aria-label={t(lang, 'performance.seek')} min={0} max={Math.max(state.duration, 0.1)} step={0.1}
              disabled={busy || !state.duration} value={[drag ?? state.time]} onValueChange={([v]) => setDrag(v)}
              onValueCommit={([v]) => { setDrag(undefined); void send('seek', v) }} />
            <div className={row}>
              <Label className="flex items-center gap-2"><Checkbox disabled={busy} checked={state.repeat} onCheckedChange={v => void send('repeat', Number(v))} />
                {t(lang, 'performance.loop')}</Label>
              <Slider aria-label={t(lang, 'performance.loop')} className="w-24" min={0.5} max={3} step={0.1}
                disabled={busy} value={[lead ?? state.lead]} onValueChange={([v]) => setLead(v)}
                onValueCommit={([v]) => { setLead(undefined); void send('lead', v) }} />
              <span className={hint}>{(lead ?? state.lead).toFixed(1)} s</span>
              <Label className="ml-auto flex items-center gap-2"><Checkbox disabled={busy} checked={state.wide}
                onCheckedChange={v => void send('wide', Number(v))} />{t(lang, 'performance.wide')}</Label>
            </div>
          </>
        )}
        {(state.active || native) && <p className={hint}>{t(lang, 'performance.session')}</p>}
      </PropertySection>}
      {(error || state.notice) && <p role="status" className={hint}>{error || state.notice}</p>}
      {!transportOnly && <>
      <TrackAssignments key={songKey + ':' + epoch} state={state} send={send} locked={locked} />
      <CollapsiblePropertySection title={t(lang, 'performance.actors')} summary={String(state.actors.length)} bodyClassName={body}>
        {!state.writable && <p className={hint}>{t(lang, 'performance.actorHint')}</p>}
        {state.actors.map((actor, i) => (
          <div className={row} key={actor.key}>
            <span className="mr-auto text-sm">{i + 1} · {actor.label || actor.key}</span>
            {!actor.hidden && <Button size="sm" variant="ghost" disabled={locked || !actor.writable}
              onClick={() => void send('attached', 1, actor.key)}>{t(lang, 'performance.attached')}</Button>}
            <Button size="sm" variant="outline" disabled={locked || !actor.writable}
              onClick={() => void send(actor.group === 'attached' ? 'attached' : 'actor', Number(!actor.hidden), actor.key)}>
              {t(lang, actor.hidden ? 'performance.restore' : 'performance.hide')}
            </Button>
          </div>
        ))}
        <Button size="sm" variant="outline" disabled={locked || !state.actors.some(a => a.hidden)}
          onClick={() => void send('restoreActors')}>{t(lang, 'performance.all')}</Button>
      </CollapsiblePropertySection>
      <CollapsiblePropertySection title={t(lang, 'performance.props')} summary={String(state.props.length)} bodyClassName={body}>
        {!state.active && <p className={hint}>{t(lang, 'performance.hint')}</p>}
        <div className={row}>
          <Button size="sm" variant="outline" disabled={locked || !state.active} onClick={() => void send('scan')}>{t(lang, 'performance.scan')}</Button>
          <Button size="sm" variant="outline" disabled={locked || !state.props.some(x => x.writable)}
            onClick={() => void send('allProps', 1)}>{t(lang, 'performance.hideAll')}</Button>
          <Button size="sm" variant="ghost" disabled={locked || !state.active} onClick={() => void send('allProps')}>{t(lang, 'performance.all')}</Button>
        </div>
        {[...groups].map(([group, props]) => {
          const hidden = props.every(x => x.hidden || !x.writable)
          return <div key={group} className="space-y-1 border-t border-border pt-2">
            <div className={row}>
              <span className="mr-auto text-sm font-medium">{group}</span>
              {props.some(x => x.writable) && <Button size="sm" variant="ghost" disabled={locked}
                onClick={() => void send('group', Number(!hidden), group)}>
                {t(lang, hidden ? 'performance.groupShow' : 'performance.groupHide')}
              </Button>}
            </div>
            {props.map(prop => <div key={prop.key} className={row}>
              <span className="mr-auto break-all text-xs text-muted-foreground">{prop.label}</span>
              {prop.writable ? <Button size="sm" variant="outline" disabled={locked}
                onClick={() => void send('prop', Number(!prop.hidden), prop.key)}>
                {t(lang, prop.hidden ? 'performance.restore' : 'performance.hide')}
              </Button> : <span className={hint}>{t(lang, 'performance.locked')}</span>}
            </div>)}
          </div>
        })}
      </CollapsiblePropertySection>
      </>}
    </>
  )
}
