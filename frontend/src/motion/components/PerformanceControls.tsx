import { AlbumCover } from './AlbumCover'
import { createPortal } from 'react-dom'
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
import { PerformanceSettings } from './PerformanceSettings'
import { LiveClock } from './LiveClock'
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
  const options = React.useMemo(() => Object.fromEntries([
    ['', t(lang, 'performance.follow')],
    ...library.filter(m => m.hasMotion && m.id !== key).map(m => [m.id, m.title || m.id]),
  ]), [library, key, lang])
  const covers = useMotionStore(s => s.coverCache)
  const current = slots.find(s => s.slotIndex === formation.selectedSlotIndex)
  if (!current) return null
  const matches: Record<string, string> = {}
  if (song) {
    const parent = (path: string) => path.replaceAll('\\', '/').split('/').slice(0, -1).join('/')
    slots.forEach(slot => {
      const i = slot.slotIndex
      if (!i) return
      const name = siblingTrack(song.title, i)
      if (!name) return
      const results = library.filter(m => m.hasMotion && m.title === name && parent(m.directory) === parent(song.directory))
      if (results.length === 1) matches[String(slot.slotIndex)] = results[0].id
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
  const solo = !formation.active && current.slotIndex === 0
  const disabled = locked || !key || (!formation.active && !solo)
  return (
    <div className="mt-3 border-t pt-2">
      <div className="flex flex-wrap items-center justify-between gap-2">
      <span className="text-xs font-semibold">动作分轨 · {current.slotIndex+1} 号位 · {current.displayName || current.character}</span>
      <div className={row}>
        <Button size="sm" variant="outline" disabled={disabled || !Object.keys(matches).length}
          onClick={() => setDraft(matches)}>{t(lang, 'performance.auto')}</Button>
        <Button size="sm" variant="outline" disabled={disabled || !song || song.positions.length < 2 ||
          !slots.every(s => song.positions.some(p => p.slot === s.sourceSlotIndex + 1))} onClick={align}>
          {t(lang, 'performance.align')}
        </Button>
      </div></div>
      {[current].map(slot => {
        const token = String(slot.actorToken)
        const binding = state.tracks.find(track => track.token === token)
        const unbound = !slot.hasTrackMotion
        const motion = draft[slot.slotIndex] ?? binding?.motion ?? ''
        const delay = offset[slot.slotIndex] ?? binding?.delay ?? 0
        const name = slot.displayName || slot.character || token
        const active = binding?.motion ? library.find(m => m.id === binding.motion) : song
        const path = slot.boundMotionFile
          ? [active?.title, slot.boundMotionFile].filter(Boolean).join(' · ')
          : (active?.title || binding?.motion || '当前动作')
        return <div key={token} className="space-y-2 pt-1">
          <div className="flex min-w-0 items-center gap-2 text-xs">
            <span className={unbound ? hint : 'shrink-0 text-primary'}>{unbound ? '未接管' : '已接管'}</span>
            {!unbound && <span className="break-all text-muted-foreground">{path}</span>}
          </div>
          {(motion !== (binding?.motion ?? '') || delay !== (binding?.delay ?? 0)) && <p className={hint}>{t(lang, 'performance.preview')}</p>}
          <div className="gm-track-bind">
            <Select items={options} value={motion} disabled={disabled}
              onValueChange={v => { if (v !== null) setDraft(prev => ({ ...prev, [slot.slotIndex]: String(v) })) }}>
              <SelectTrigger aria-label={name + ' ' + t(lang, 'performance.bind')} className="h-8 min-w-0 flex-1 text-xs"><SelectValue>{options[motion] || motion}</SelectValue></SelectTrigger>
              <SelectContent>{Object.entries(options).map(([id, label]) => <SelectItem key={id} value={id}>
                <span className="flex min-w-0 items-center gap-2 py-1">
                  <span className="size-8 shrink-0 overflow-hidden rounded border"><AlbumCover src={covers[id || key]} /></span>
                  <span className="flex min-w-0 flex-col"><span className="truncate text-sm font-medium">{String(label)}</span>
                  <span className="truncate text-xs text-muted-foreground">{id ? library.find(m=>m.id===id)?.subtitle || id : song?.title}</span></span>
                </span></SelectItem>)}</SelectContent>
            </Select>
            {!solo && <DragFloat ariaLabel={name + ' ' + t(lang, 'performance.delay')} label={t(lang, 'performance.delay')} unit="s"
              value={delay} min={-60} max={60} disabled={disabled} step={0.01} decimals={2}
              onCommit={v => setOffset(prev => ({ ...prev, [slot.slotIndex]: v }))} />}
            <Button size="sm" variant="outline" disabled={disabled || (solo && !motion) || (!motion && slot.slotIndex >= formation.trackPositionCount)}
              onClick={() => solo ? void motionStore.selectMotion(motion, motionStore.getState().player.state === 'playing')
                : void send('bind', delay, token, motion)}>
              {t(lang, 'performance.bind')}
            </Button>
            <Button size="sm" variant="ghost" disabled={disabled || unbound || slot.slotIndex === 0}
              onClick={() => void send('detach', 0, token)}>{t(lang, 'performance.detach')}</Button>
          </div>
        </div>
      })}
    </div>
  )
}

export function PerformanceControls({ stageOnly = false, onLiveChange, tracks, advanced, rail, transportOnly = false, fallback = null }: { stageOnly?: boolean; onLiveChange?: (live: boolean) => void; tracks?: HTMLElement | null; advanced?: HTMLElement | null; rail?: HTMLElement | null; transportOnly?: boolean; fallback?: React.ReactNode }) {
  const lang = useMotionLanguage()
  const songKey = useMotionStore(s => s.loaded.motionKey)
  const epoch = useMotionStore(s => s.formation.actorEpoch)
  const [state, setState] = React.useState<PerformanceState>()
  const [error, setError] = React.useState('')
  const [pending, setPending] = React.useState(false)
  const fast = React.useRef(false)
  const [lead, setLead] = React.useState<number>()
  const sequence = React.useRef(0)
  const writing = React.useRef(false)
  const poll = React.useCallback(async () => {
    const bridge = getMotionBridge()
    if (!bridge || writing.current) return
    const id = ++sequence.current
    try {
      const next = await bridge.request('performance.get', {})
      if (id === sequence.current) {
        fast.current = next.viewing && !next.paused
        setState(next)
      }
    } catch (err) {
      if (id === sequence.current) { setState(undefined); setError(String(err)) }
    }
  }, [])
  React.useEffect(() => {
    let cancelled = false
    let timer: ReturnType<typeof setTimeout>
    const tick = async () => {
      if (!document.hidden) await poll()
      if (!cancelled) timer = setTimeout(tick, fast.current ? 80 : 250)
    }
    void tick()
    return () => { cancelled = true; clearTimeout(timer); sequence.current++ }
  }, [poll])
  React.useEffect(() => { setLead(undefined) }, [state?.revision, state?.active])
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
  React.useLayoutEffect(() => {
    onLiveChange?.(state?.live === true)
  }, [state?.live, onLiveChange])
  if (!state) return transportOnly ? fallback : error ? <p role="alert" className={hint}>{error}</p> : null
  const busy = pending || state.busy
  const locked = busy || !state.writable
  if (stageOnly) return <>
    {error && <p role="alert" className={hint}>{error}</p>}
    {state.effects && <PerformanceSettings stageOnly state={state} effects={state.effects} locked={locked}
      send={(key, value) => send('effect', value, key)} />}
  </>
  const native = state.viewing && !state.active
  if (transportOnly && (!state.live || (!native && !state.active))) return fallback
  const groups = new Map<string, PerformanceState['props']>()
  for (const prop of state.props) {
    if (!groups.has(prop.group)) groups.set(prop.group, [])
    groups.get(prop.group)!.push(prop)
  }
  const liveBlock = <>
      {state.live && <PropertySection moduleId={transportOnly ? undefined : "live"} title={t(lang, 'performance.live')} bodyClassName={body} divided={false}
        actions={<Button size="sm" variant={state.active ? 'outline' : 'default'}
          disabled={busy || (!native && !state.active)}
          onClick={() => void send('takeover', Number(!state.active))}>
          {t(lang, state.active ? 'performance.return' : 'performance.take')}
        </Button>}>
        {!state.active && !native && <p className={hint}>{t(lang, 'performance.waiting')}</p>}
        {(native || state.active) && <LiveClock panel={state} busy={busy} send={send} />}
        {native && (
          <>
            <div className={row}>
              <Label className="flex items-center gap-2"><Checkbox disabled={busy} checked={state.repeat} onCheckedChange={v => void send('repeat', Number(v))} />
                {t(lang, 'performance.loop')}</Label>
              <Slider aria-label={t(lang, 'performance.loop')} className="w-24" min={0.5} max={3} step={0.1}
                disabled={busy} value={[lead ?? state.lead]} onValueChange={([v]) => setLead(v)}
                onValueCommit={([v]) => { setLead(undefined); void send('lead', v) }} />
              <span className={hint}>{(lead ?? state.lead).toFixed(1)} s</span>
              <Button variant="outline" size="sm" disabled={busy || !state.paused}
                onClick={() => void send('clockTrial', Number(!state.effects?.clockTrial))}>
                {state.effects?.clockTrial ? '■' : '▷'} {lang === 'en' ? 'Actor clock' : lang === 'ja' ? 'クロック試験' : '角色时钟试验'} · 3s
              </Button>
              <Label className="ml-auto flex items-center gap-2"><Checkbox disabled={busy} checked={state.wide}
                onCheckedChange={v => void send('wide', Number(v))} />{t(lang, 'performance.wide')}</Label>
            </div>
          </>
        )}
        {(state.active || native) && <p className={hint}>{t(lang, 'performance.session')}</p>}
      </PropertySection>}
      {(error || state.notice) && <p role="status" className={hint}>{error || state.notice}</p>}
    </>
  return (
    <>
      {rail ? createPortal(liveBlock,rail) : liveBlock}
      {!transportOnly && <>
      {onLiveChange && (error || state.notice) && <p role="status" className={hint}>{error || state.notice}</p>}
      {tracks && createPortal(<TrackAssignments key={songKey + ':' + epoch} state={state} send={send} locked={locked} />,tracks)}
      {state.effects && <PerformanceSettings advanced={advanced} state={state} effects={state.effects} locked={locked}
        send={(key, value) => send('effect', value, key)} />}
      {advanced && createPortal(<div className="order-2"><CollapsiblePropertySection title="角色与道具显隐" summary={String(state.actors.length)} bodyClassName={body}>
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
        <h4 className="border-t pt-3 text-sm font-semibold">{t(lang, 'performance.props')}</h4>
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
      </CollapsiblePropertySection></div>,advanced)}
      </>}
    </>
  )
}
