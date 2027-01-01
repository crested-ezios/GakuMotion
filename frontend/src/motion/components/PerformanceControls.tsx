import { alignableSlots, matchingTrack } from '../trackAssignment'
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
import { BridgeError } from '../protocol'
import type { MotionMethods, PerformanceAction, PerformanceState } from '../protocol/rpc'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { DragFloat } from './DragFloat'
import { PerformanceSettings } from './PerformanceSettings'
import { LiveClock } from './LiveClock'
import { CollapsiblePropertySection, PropertySection } from './PropertyGroup'

const row = 'flex flex-wrap items-center gap-2'
const hint = 'text-xs text-muted-foreground'
const body = 'space-y-3 px-3.5 py-3'

type Send = (action: PerformanceAction, value?: number, key?: string, motion?: string) => Promise<void>
type Command = MotionMethods['performance.control']['params']
const previewEffects = new Set([
  'key', 'fill', 'rim', 'keyX', 'keyY', 'rimX', 'rimY', 'weight',
  'keyColor', 'fillColor', 'rimColor', 'share', 'axis', 'audioSeek',
])

function continuous({ action, key }: Command) {
  return action === 'lead' || (action === 'effect' && previewEffects.has(key))
}

export { siblingTrack } from '../trackAssignment'

function TrackAssignments({ state, send, locked }: { state: PerformanceState; send: Send; locked: boolean }) {
  const lang = useMotionLanguage()
  const formation = useMotionStore(s => s.formation)
  const library = useMotionStore(s => s.library.entries)
  const stopped = useMotionStore(s => s.player.state === 'stopped')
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
  const [feedback, setFeedback] = React.useState('')
  React.useEffect(() => { setFeedback('') }, [formation.revision, stopped])
  React.useEffect(() => { if (stopped) { setDraft({}); setOffset({}) } }, [stopped])
  if (!current) return null
  const alignable = song ? alignableSlots(song, slots) : []
  const apply = async (targets: typeof slots, operation: 'assign' | 'align') => {
    setFeedback('')
    for (const slot of targets) {
      if (!await motionStore.applyTrack(slot.slotIndex, operation, slot.actorToken, key, formation.actorEpoch)) break
      if (operation === 'assign') {
        setDraft(prev => { const next = { ...prev }; delete next[slot.slotIndex]; return next })
        setOffset(prev => { const next = { ...prev }; delete next[slot.slotIndex]; return next })
      }
    }
  }
  const autoAssign = () => {
    if (!song || stopped) {
      setFeedback('请先在 1 号位绑定主动作，再分配副角色。')
      return
    }
    const targets = slots.filter(slot => matchingTrack(song, library, slot) !== null)
    if (targets.length) void apply(targets, 'assign')
    else setFeedback(slots.some(s => s.slotIndex > 0 && !s.hasTrackMotion)
      ? '没有唯一匹配的分轨，请在下方手动选择动作。' : '没有待分配的副角色。')
  }
  const solo = !formation.active && current.slotIndex === 0
  const disabled = locked || (!formation.active && !solo)
  const hasMaster = Boolean(key) && !stopped
  const primary = current.slotIndex === 0
  const canFollow = primary ? Boolean(key) : Boolean(song?.positions.some(p =>
    p.hasMotion && p.slot === current.sourceSlotIndex + 1))
  return (
    <div className="mt-3 border-t pt-2">
      <div className="flex flex-wrap items-center justify-between gap-2">
      <span className="text-xs font-semibold">动作分轨 · {current.slotIndex+1} 号位 · {current.displayName || current.character}</span>
      <div className={row}>
        <Button size="sm" variant="outline" disabled={disabled} onClick={autoAssign}>{t(lang, 'performance.auto')}</Button>
        <Button size="sm" variant="outline" disabled={disabled || !hasMaster || (!alignable.length && !slots.some(s => s.slotIndex > 0 && s.hasTrackMotion))}
          title={!alignable.length ? '按已绑定的原始 VMD 对齐' : undefined}
          onClick={() => alignable.length ? void apply(alignable, 'align') : void send('effect', 1, 'alignVmd')}>
          {t(lang, 'performance.align')}
        </Button>
      </div></div>
      {feedback && <p role="status" className={hint}>{feedback}</p>}
      {[current].map(slot => {
        const token = String(slot.actorToken)
        const binding = stopped ? undefined : state.tracks.find(track => track.token === token)
        const unbound = stopped || !slot.hasTrackMotion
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
          {!primary && !key ? <p className={hint}>请先绑定 1 号位的主动作。</p> :
            (motion !== (binding?.motion ?? '') || delay !== (binding?.delay ?? 0)) && <p className={hint}>已选择，点击“绑定动作”后生效。</p>}
          <div className="gm-track-bind">
            <Select items={options} value={motion} disabled={locked}
              onValueChange={v => { if (v !== null) setDraft(prev => ({ ...prev, [slot.slotIndex]: String(v) })) }}>
              <SelectTrigger aria-label={name + ' ' + t(lang, 'performance.bind')} className="h-8 min-w-0 flex-1 text-xs"><SelectValue>{motion ? options[motion] || motion : primary ? song?.title || '选择主动作' : canFollow ? options[''] : '选择副角色动作'}</SelectValue></SelectTrigger>
              <SelectContent>{Object.entries(options).map(([id, label]) => <SelectItem key={id} value={id} disabled={!id && !canFollow}>
                <span className="flex min-w-0 items-center gap-2 py-1">
                  <span className="size-8 shrink-0 overflow-hidden rounded border"><AlbumCover src={covers[id || key]} /></span>
                  <span className="flex min-w-0 flex-col"><span className="truncate text-sm font-medium">{!id && primary ? song?.title || String(label) : String(label)}</span>
                  <span className="truncate text-xs text-muted-foreground">{id ? library.find(m=>m.id===id)?.subtitle || id : song?.title}</span></span>
                </span></SelectItem>)}</SelectContent>
            </Select>
            {!solo && <DragFloat ariaLabel={name + ' ' + t(lang, 'performance.delay')} label={t(lang, 'performance.delay')} unit="s"
              value={delay} min={-60} max={60} disabled={disabled} step={0.01} decimals={2}
              onCommit={v => setOffset(prev => ({ ...prev, [slot.slotIndex]: v }))} />}
            <Button size="sm" variant="outline" disabled={disabled || (!motion && !canFollow) || (!primary && !key)}
              onClick={() => (solo || (primary && !hasMaster)) ? void motionStore.selectMotion(motion || key, motionStore.getState().player.state === 'playing')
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

export function PerformanceControls({ cameraOnly = false, stageOnly = false, tracks, advanced, transportOnly = false, fallback = null }: { cameraOnly?: boolean; stageOnly?: boolean; tracks?: HTMLElement | null; advanced?: HTMLElement | null; transportOnly?: boolean; fallback?: React.ReactNode }) {
  const lang = useMotionLanguage()
  const songKey = useMotionStore(s => s.loaded.motionKey)
  const epoch = useMotionStore(s => s.formation.actorEpoch)
  const [state, setState] = React.useState<PerformanceState>()
  const [error, setError] = React.useState('')
  const [pending, setPending] = React.useState(false)
  const fast = React.useRef(false)
  const sequence = React.useRef(0)
  const queue = React.useRef<Command[]>([])
  const writing = React.useRef(false)
  const accept = React.useCallback((next: PerformanceState) => {
    fast.current = !cameraOnly && next.viewing && !next.paused
    setState(next)
  }, [cameraOnly])
  const poll = React.useCallback(async () => {
    const bridge = getMotionBridge()
    if (!bridge || writing.current) return
    const id = ++sequence.current
    try {
      const next = await bridge.request('performance.get', {})
      if (id === sequence.current) accept(next)
    } catch (err) {
      if (id === sequence.current) { setState(undefined); setError(String(err)) }
    }
  }, [accept])
  React.useEffect(() => {
    let cancelled = false
    let timer: ReturnType<typeof setTimeout>
    const tick = async () => {
      if (!document.hidden) await poll()
      if (!cancelled) timer = setTimeout(tick, fast.current ? 80 : 250)
    }
    void tick()
    return () => {
      cancelled = true
      clearTimeout(timer)
      sequence.current++
      queue.current = []
      writing.current = false
    }
  }, [poll])
  const send = async (action: PerformanceAction, value = 0, key = '', motion = '') => {
    const bridge = getMotionBridge()
    if (!bridge || !state || state.busy) return
    const command = { revision: state.revision, action, value, key, motion }
    const commands = queue.current
    const last = commands.at(-1)
    if (continuous(command)) {
      // Keep the editable value under the pointer while Unity consumes the previous one.
      if (last?.action === action && last.key === key) {
        if (last.value === value) return
        commands.pop()
      }
      setState(prev => {
        if (!prev || prev.revision !== command.revision) return prev
        if (action === 'lead') return { ...prev, lead: value }
        if (!prev.effects) return prev
        return { ...prev, effects: { ...prev.effects, [key === 'audioSeek' ? 'audioTime' : key]: value } }
      })
    } else {
      if (pending || (last && !continuous(last))) return
      setPending(true)
    }
    commands.push(command)
    if (writing.current) return
    writing.current = true
    const id = ++sequence.current
    setError('')
    try {
      // The RPC acknowledges queueing, not application. Only the same continuous
      // key can replace a busy command. Other writes wait for an idle snapshot.
      let blockedSince = 0
      while (commands.length && id === sequence.current) {
        const current = commands[0]
        let blocked = false
        try {
          await bridge.request('performance.control', current)
          if (current === commands[0]) commands.shift()
          blockedSince = 0
        } catch (err) {
          if (!(err instanceof BridgeError) || err.code !== 'busy' || !continuous(current)) throw err
          blockedSince ||= Date.now()
          if (Date.now() - blockedSince > 1100) throw err
          blocked = true
        }
        if (id !== sequence.current) return
        const deadline = Date.now() + 1100 // Native commands expire after one second.
        if (continuous(current)) await new Promise(resolve => setTimeout(resolve, 32))
        while (id === sequence.current) {
          const next = await bridge.request('performance.get', {})
          if (id !== sequence.current) return
          if (next.revision !== current.revision || next.active !== state.active ||
              next.writable !== state.writable || next.effects?.armSlot !== state.effects?.armSlot) {
            commands.length = 0
            accept(next)
            return
          }
          if (!next.busy || !continuous(current)) {
            if (!commands.length) accept(next)
            break
          }
          if (Date.now() >= deadline) throw new BridgeError('busy', next.notice || 'Busy')
          if (!blocked && commands[0]?.action === current.action && commands[0].key === current.key) break
          await new Promise(resolve => setTimeout(resolve, 32))
        }
      }
    } catch (err) {
      if (id !== sequence.current) return
      commands.length = 0
      setError(String(err))
      writing.current = false
      void poll()
    } finally {
      if (commands === queue.current) {
        writing.current = false
        setPending(false)
      }
    }
  }
  if (!state) return transportOnly ? fallback : error ? <p role="alert" className={hint}>{error}</p> : null
  const busy = pending || state.busy
  const locked = busy || !state.writable
  if (cameraOnly) return <>
    {error && <p role="alert" className={hint}>{error}</p>}
    {state.effects && <div className="flex items-center justify-between gap-3 border-t border-border/60 px-3.5 py-2.5">
      <Label htmlFor="camera-disable-dof" className="cursor-pointer text-sm font-medium">
        {t(lang, 'camera.disableDof')}
      </Label>
      <Checkbox id="camera-disable-dof" checked={!state.effects.dof}
        disabled={locked || !state.effects.dofReady}
        onCheckedChange={v => void send('effect', Number(v !== true), 'dof')} />
    </div>}
    {state.effects && <div className="flex items-center justify-between gap-3 border-t border-border/60 px-3.5 py-2.5">
      <div>
        <Label htmlFor="camera-disable-paraffin" className="cursor-pointer text-sm font-medium">
          {t(lang, 'camera.disableParaffin')}
        </Label>
        <p id="camera-paraffin-hint" className={hint}>
          {t(lang, state.live && !state.active ? 'camera.paraffinTakeover' : !state.effects.paraffinReady
            ? 'camera.paraffinUnavailable' : 'camera.paraffinHint')}
        </p>
      </div>
      <Checkbox id="camera-disable-paraffin" aria-describedby="camera-paraffin-hint"
        checked={(!state.live || state.active) && state.effects.paraffinReady && !state.effects.paraffin}
        disabled={locked || (state.live && !state.active) || !state.effects.paraffinReady}
        onCheckedChange={v => void send('effect', Number(v !== true), 'paraffin')} />
    </div>}
  </>
  if (stageOnly) return <>
    {error && <p role="alert" className={hint}>{error}</p>}
    {state.effects && <PerformanceSettings stageOnly state={state} effects={state.effects} locked={locked}
      send={(key, value) => send('effect', value, key)} />}
  </>
  const native = state.live && state.viewing && !state.active
  if (transportOnly && (!state.live || (!native && !state.active))) return fallback
  const groups = new Map<string, PerformanceState['props']>()
  for (const prop of state.props) {
    if (!groups.has(prop.group)) groups.set(prop.group, [])
    groups.get(prop.group)!.push(prop)
  }
  const liveBlock = <>
      <PropertySection moduleId={transportOnly ? undefined : "live"} title={t(lang, 'performance.live')} bodyClassName={body} divided={false}
        actions={<Button size="sm" variant={state.active ? 'outline' : 'default'}
          disabled={busy || !state.live || (!native && !state.active)}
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
                key={state.revision} disabled={busy} value={[state.lead]} onValueChange={([v]) => void send('lead', v)}
                onValueCommit={([v]) => void send('lead', v)} />
              <span className={hint}>{state.lead.toFixed(1)} s</span>
              <Button variant="outline" size="sm" disabled={busy || !state.paused}
                onClick={() => void send('clockTrial', Number(!state.effects?.clockTrial))}>
                {state.effects?.clockTrial ? '■' : '▷'} {lang === 'en' ? 'Actor clock' : lang === 'ja' ? 'クロック試験' : '角色时钟试验'} · 3s
              </Button>
              <Label className="ml-auto flex items-center gap-2"><Checkbox disabled={busy} checked={state.wide}
                onCheckedChange={v => void send('wide', Number(v))} />{t(lang, 'performance.wide')}</Label>
            </div>
          </>
        )}
        {(state.active || native) && <p className={hint}>{t(lang, state.active ? 'performance.frozen' : 'performance.session')}</p>}
      </PropertySection>
      {(error || state.notice) && <p role="status" className={hint}>{error || state.notice}</p>}
    </>
  return (
    <>
      {transportOnly && liveBlock}
      {!transportOnly && <>
      {(error || state.notice) && <p role="status" className={hint}>{error || state.notice}</p>}
      {tracks && state.actors.map(actor => {
        const target = document.getElementById(`gm-visibility-${actor.key}`)
        if (!target) return null
        const label = t(lang, 'performance.hideActor')
        return createPortal(
          <Label className="mt-1 flex min-h-6 items-center justify-center gap-2 text-xs"
            onPointerDown={event => event.stopPropagation()} onKeyDown={event => event.stopPropagation()}
            onClick={event => event.stopPropagation()}>
            <Checkbox checked={actor.hidden && actor.group !== 'attached'} disabled={locked || !actor.writable}
              aria-label={`${label} · ${actor.label || actor.key}`}
              onCheckedChange={checked => void send('actor', Number(checked), actor.key)} />
            {label}
          </Label>, target, actor.key)
      })}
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
