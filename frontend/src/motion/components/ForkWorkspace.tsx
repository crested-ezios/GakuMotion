import { ArtworkEditor } from './ArtworkEditor'
import { useEffect, useRef, useState, type PointerEvent } from 'react'
import { Button } from '@/components/ui/button'
import { Input } from '@/components/ui/input'
import { formatMmSs } from '../time'
import { Vector3Field } from './NumberField'
import { getMotionBridge } from '../bridge'
import { useMotionStore } from '../store'
import { useArtwork } from '../panelMedia'
import { cn } from '@/lib/utils'
import type { ForkFollower, ForkState, Vector3 } from '../protocol'

const zero = { x: 0, y: 0, z: 0 }
const mockState: ForkState = {
  session: 1, owner: 1, epoch: 1, revision: 1, observed: true, viewing: true,
  paused: true, active: true, available: true, aspect: true, loop: false, loopLead: 1, liveTime: 42, duration: 155,
  liveNotice: 'Live 已暂停，可以为场景角色选择动作。',
  position: zero, yaw: 0, primaryPhysics: '原生物理运行中', formationNotice: '',
  placementReset: true, initializeBones: true, auxMode: 0, wristStatus: 0, armNotice: '',
  arms: [
    { token: 101, share: 0, degrees: 45, locked: false, bound: true, primary: true },
    { token: 102, share: 0.2, degrees: 45, locked: false, bound: true, primary: false },
  ],
  props: [
    { key: 'sample-mic', actorToken: 101, actor: '咲季', name: '麦克风', hidden: false, editable: true, active: true, timeline: false },
    { key: 'sample-light', actorToken: 102, actor: '凛', name: '荧光棒', hidden: false, editable: true, active: true, timeline: false },
    { key: 'sample-handheld', actorToken: 0, actor: '手持荧光棒', name: 'Geo_Penlightleft', hidden: false, editable: true, active: true, timeline: true },
    { key: 'sample-baton', actorToken: 0, actor: '舞台灯柱', name: 'Geo_baton_01', hidden: false, editable: true, active: true, timeline: true },
  ],
  propsCanScan: true, propsScanning: false, propsNotice: '',
  actorLightingStyle: { key: { x: 1, y: 1, z: 1 }, fill: { x: 1, y: 1, z: 1 }, rim: { x: 1, y: 1, z: 1 }, weight: 1, keyAngle: { x: -15, y: 25, z: 0 }, rimAngle: { x: 35, y: 15, z: 0 } },
  actorLightingStrengths: { key: 0.40, fill: 0.035, rim: 0.25 },
  actorLightingLimits: { key: 10, fill: 10, rim: 10 },
  livePostEffects: { paraffinEnabled: true, paraffinAvailable: true, disableDepthOfField: false,
    manualDepthOfField: false, depthOfFieldUnavailable: false },
  propsEditable: true, fixedActorLighting: false, followYaw: false, liveClock: false, liveClockAvailable: true,
  liveDiagnostics: false, liveClockNotice: '',
  liveFps: 59.8, liveStalls: 0, swingReportLoaded: false,
  folders: [], folderNotice: '',
  followers: [
    { slot: 0, actorToken: 102, generation: 1, motionKey: 'starlight-step', position: { x: -1.2, y: 0, z: 0.4 }, yaw: 12, offsetSeconds: 0, physics: '原生物理' },
    { slot: 1, actorToken: 103, generation: 1, motionKey: 'aoi-haru', position: { x: 1.2, y: 0, z: 0.4 }, yaw: -12, offsetSeconds: 0.25, physics: '原生物理' },
  ],
  externalStageEnabled: true,
  externalStageStatus: 1,
  externalStageTime: 42.5,
  externalStageDuration: 160.2,
  externalStagePlaying: false,
  externalStageFollow: false,
  externalStageGrade: true,
  externalStageActorAmbient: true,
  externalStageContactShadows: true,
  externalStageShadowSize: 1.15,
  externalStageGroundOverlay: true,
  externalStageVisibilityFirst: true,
  externalStageVisibilitySecond: true,
  externalStageHeldProp: 0,
  externalStageLeftHand: false,
  externalStagePropStart: 12.0,
  externalStagePropEnd: 48.5,
  externalStageCues: [
    { prop: 1, place: 1, left: false, first: 900, last: 1450, position: zero, rotation: zero, anchor: 0, movement: 0 },
    { prop: 11, place: 1, left: false, first: 1484, last: 1690, position: { x: -0.42, y: -0.45, z: 0.86 }, rotation: zero, anchor: 1, movement: 0 },
  ],
  sourcePropTrial: {
    active: false,
    frame: 1200,
    cues: [
      { prop: 1, place: 1, left: false, first: 900, last: 1450, current: false, applied: false },
      { prop: 11, place: 2, left: true, first: 1484, last: 1690, current: false, applied: false },
    ],
  },
}

export type ForkCommand = (action: string, fields?: Record<string, unknown>, live?: boolean) => Promise<boolean | void>

export function useForkWorkspace(preview = false) {
  const supported = useMotionStore(state => state.capabilities.includes('fork.get'))
  const [state, setState] = useState<ForkState | null>(null)
  const [error, setError] = useState('')
  useEffect(() => {
    if (preview || !supported) return
    let disposed = false
    let pending = false
    const tick = async () => {
      const bridge = getMotionBridge()
      if (pending || !bridge) return
      pending = true
      try {
        const next = await bridge.request('fork.get')
        if (!disposed) setState(next)
      } catch {
        if (!disposed) setState(null)
      } finally { pending = false }
    }
    void tick()
    const timer = window.setInterval(() => void tick(), 450)
    return () => { disposed = true; window.clearInterval(timer) }
  }, [supported, preview])
  const current = supported || preview ? state ?? (preview ? mockState : null) : null
  const command: ForkCommand = async (action, fields = {}, live = false) => {
    if (!current) return
    setError('')
    if (preview) {
      if (action === 'live.takeover') {
        const active = Boolean(fields.value)
        setState({ ...current, active, propsEditable: active,
          props: active ? current.props : current.props.map(item => ({ ...item, hidden: false })) })
      }
      if (action === 'live.fixedActorLighting') setState({ ...current, fixedActorLighting: Boolean(fields.value) })
      if (action === 'live.actorLightingStrength' && current.actorLightingStrengths)
        setState({ ...current, actorLightingStrengths: { ...current.actorLightingStrengths, [String(fields.channel)]: Number(fields.value) } })
      if (action === 'live.actorLightingSample')
        setState({ ...current, fixedActorLighting: true, fixedActorLightingNotice: '预览模式使用示例打光' })
      if (action === 'live.actorLightingColor' && current.actorLightingStyle)
        setState({ ...current, actorLightingStyle: { ...current.actorLightingStyle, [String(fields.channel)]: fields.value } })
      if (action === 'live.actorLightingDirection' && current.actorLightingStyle) {
        const channel = fields.channel === 'key' ? 'keyAngle' : 'rimAngle'
        setState({ ...current, actorLightingStyle: { ...current.actorLightingStyle,
          [channel]: { ...current.actorLightingStyle[channel], [String(fields.axis)]: Number(fields.value) } } })
      }
      if (action === 'live.actorLightingWeight' && current.actorLightingStyle)
        setState({ ...current, actorLightingStyle: { ...current.actorLightingStyle, weight: Number(fields.value) } })
      if (action === 'live.actorLightingReset')
        setState({ ...current, actorLightingStrengths: mockState.actorLightingStrengths, actorLightingStyle: mockState.actorLightingStyle })
      if (current.livePostEffects && (action === 'live.paraffin' || action === 'live.depthOfField' || action === 'live.depthOfFieldAuto')) {
        const effects = current.livePostEffects
        setState({ ...current, livePostEffects: action === 'live.paraffin'
          ? { ...effects, paraffinEnabled: Boolean(fields.value) }
          : { ...effects, disableDepthOfField: action === 'live.depthOfField' && Boolean(fields.value),
            manualDepthOfField: action === 'live.depthOfField' } })
      }
      if (action === 'live.aspect') setState({ ...current, aspect: Boolean(fields.value) })
      if (action === 'live.loop') setState({ ...current, loop: Boolean(fields.value) })
      if (action === 'live.loopLead') setState({ ...current, loopLead: Number(fields.value) })
      if (action === 'live.pause') setState({ ...current, paused: Boolean(fields.value) })
      if (action === 'live.seek') setState({ ...current, liveTime: Number(fields.value) })
      if (action === 'motion.resetPhysics') setState({ ...current, placementReset: Boolean(fields.value) })
      if (action === 'motion.initializeBones') setState({ ...current, initializeBones: Boolean(fields.value) })
      if (action === 'motion.auxMode') setState({ ...current, auxMode: Number(fields.value) })
      if (action === 'motion.wristReport') setState({ ...current, wristStatus: 2 })
      if (action === 'camera.followYaw') setState({ ...current, followYaw: Boolean(fields.value) })
      if (action === 'live.clock') setState({ ...current, liveClock: Boolean(fields.value) })
      if (action === 'externalStage.enable') setState({ ...current, externalStageEnabled: Boolean(fields.value), externalStageStatus: Boolean(fields.value) ? 1 : 0 })
      if (action === 'externalStage.follow') setState({ ...current, externalStageFollow: Boolean(fields.value) })
      if (action === 'externalStage.play') setState({ ...current, externalStagePlaying: Boolean(fields.value) })
      if (action === 'externalStage.seek') setState({ ...current, externalStageTime: Number(fields.value) })
      if (action === 'externalStage.cueSeek') setState({ ...current, externalStageTime: Number(fields.frame) / 30 })
      if (action === 'externalStage.resetStrengths') setState({
        ...current,
        externalStageGradeStrength: fields.target === 'ambient' ? current.externalStageGradeStrength : 1,
        externalStageActorAmbientStrength: fields.target === 'grade' ? current.externalStageActorAmbientStrength : 1,
      })
      if (action === 'externalStage.gradeColor') setState({ ...current, externalStageGradeColor: Number(fields.value) })
      if (action === 'externalStage.gradeStrength') setState({ ...current, externalStageGradeStrength: Number(fields.value) })
      if (action === 'externalStage.grade') setState({ ...current, externalStageGrade: Boolean(fields.value) })
      if (action === 'externalStage.actorAmbientStrength') setState({ ...current, externalStageActorAmbientStrength: Number(fields.value) })
      if (action === 'externalStage.actorAmbient') setState({ ...current, externalStageActorAmbient: Boolean(fields.value) })
      if (action === 'externalStage.contactShadows') setState({ ...current, externalStageContactShadows: Boolean(fields.value) })
      if (action === 'externalStage.shadowSize') setState({ ...current, externalStageShadowSize: Number(fields.value) })
      if (action === 'externalStage.groundOverlay') setState({ ...current, externalStageGroundOverlay: Boolean(fields.value) })
      if (action === 'externalStage.visibilityFirst') setState({ ...current, externalStageVisibilityFirst: Boolean(fields.value) })
      if (action === 'externalStage.visibilitySecond') setState({ ...current, externalStageVisibilitySecond: Boolean(fields.value) })
      if (action === 'live.armDiagnostics') setState({ ...current, liveDiagnostics: Boolean(fields.value) })
      if (action === 'live.swingReport') setState({ ...current, swingReportLoaded: true })
      if (action === 'stage.propsScan') setState({ ...current, propsNotice: '重新扫描完成' })
      if (action === 'stage.prop' || action === 'stage.propGroup') {
        const keys = Array.isArray(fields.keys) ? fields.keys : [fields.key]
        setState({ ...current, props: current.props.map(item =>
          keys.includes(item.key) ? { ...item, hidden: Boolean(fields.value) } : item) })
      }
      if (action === 'formation.clear') setState({ ...current, followers: current.followers.filter(item => item.slot !== fields.slot) })
      if (action === 'motion.arm') setState({ ...current, arms: current.arms.map(item => {
        if (item.token !== fields.actorToken) return item
        switch (fields.operation) {
          case 0: return { ...item, share: Number(fields.value) }
          case 1: return { ...item, degrees: Number(fields.value) }
          case 2: return { ...item, share: 0, degrees: 45 }
          case 3: return { ...item, locked: Boolean(fields.value) }
          default: return item
        }
      }) })
      if (action === 'formation.place') {
        const patch = {
          ...(fields.position ? { position: fields.position as Vector3 } : {}),
          ...(typeof fields.yaw === 'number' ? { yaw: fields.yaw } : {}),
        }
        setState(fields.slot === -1 ? { ...current, ...patch } : {
          ...current, followers: current.followers.map(item => item.slot === fields.slot ? { ...item, ...patch } : item),
        })
      }
      if (action === 'formation.reorder') {
        const source = current.followers.find(item => item.slot === fields.fromSlot)
        const target = current.followers.find(item => item.slot === fields.toSlot)
        if (!source || source.generation !== fields.fromGeneration ||
            (target?.generation ?? 0) !== fields.toGeneration) return false
        const swapActor = (slot: ForkFollower, actor: ForkFollower) => ({
          ...actor, slot: slot.slot, motionKey: slot.motionKey, offsetSeconds: slot.offsetSeconds,
          generation: actor.generation + 1,
        })
        setState({ ...current, followers: target
          ? current.followers.map(item => item === source ? swapActor(item, target) : item === target ? swapActor(item, source) : item)
          : current.followers.map(item => item === source ? { ...item, slot: Number(fields.toSlot), generation: item.generation + 1 } : item),
        })
        return true
      }
      return
    }
    try {
      const bridge = getMotionBridge()
      if (!bridge) return false
      await bridge.request('fork.command', { ...fields, action, session: current.session, owner: current.owner, epoch: current.epoch, revision: current.revision })
      if (!live) setState(await bridge.request('fork.get'))
      return true
    } catch (cause) {
      setError(cause instanceof Error ? cause.message : String(cause))
      return false
    }
  }
  return { state: current, command, error }
}

export function LiveControls({ state, command }: { state: ForkState; command: ForkCommand }) {
  const [seek, setSeek] = useState<number | null>(null)
  const [pendingSeek, setPendingSeek] = useState<number | null>(null)
  const canSeek = state.viewing && !state.active && state.duration > 0
  useEffect(() => {
    setSeek(null)
    setPendingSeek(null)
  }, [canSeek, state.owner, state.session])
  useEffect(() => {
    if (pendingSeek === null) return
    const timer = window.setTimeout(() => setPendingSeek(null), 2000)
    return () => window.clearTimeout(timer)
  }, [pendingSeek])
  useEffect(() => {
    const tolerance = state.paused ? 0.15 : 0.75
    if (pendingSeek !== null && Math.abs(state.liveTime - pendingSeek) <= tolerance) setPendingSeek(null)
  }, [pendingSeek, state.liveTime, state.paused])
  const commitSeek = (value: number) => {
    setPendingSeek(value)
    setSeek(null)
    void command('live.seek', { value }, true)
  }
  const displayTime = seek ?? pendingSeek ?? state.liveTime
  return (
    <section className="space-y-3 rounded-lg border bg-card p-4">
      <div className="flex flex-wrap items-center justify-between gap-3">
        <div>
          <h2 className="text-sm font-semibold">Live 接管</h2>
          <p className="mt-1 text-xs text-muted-foreground">{state.liveNotice || (state.viewing ? '已识别普通 Live' : '等待 Live 场景就绪')}</p>
        </div>
        <Button size="sm" variant={state.active ? 'outline' : 'default'} disabled={!state.active && !state.available}
          onClick={() => void command('live.takeover', { value: !state.active })}>
          {state.active ? '退出接管并恢复 Live' : '启动 Live 接管'}
        </Button>
      </div>
      <div className="flex flex-wrap items-center gap-4">
        <Button size="sm" variant="secondary" disabled={!canSeek}
          onClick={() => void command('live.pause', { value: !state.paused })}>{state.paused ? '播放原 Live' : '暂停原 Live'}</Button>
        <label className="flex min-w-52 flex-1 items-center gap-2 text-xs text-muted-foreground">
          原 Live 进度
          <span className="shrink-0 tabular-nums" aria-label="当前 Live 时间">
            {state.viewing ? formatMmSs(displayTime) : '--:--'} / {state.duration > 0 ? formatMmSs(state.duration) : '--:--'}
          </span>
          <input type="range" className="min-w-0 flex-1 accent-primary" disabled={!canSeek}
            min={0} max={Math.max(0, state.duration - 0.1)} step={0.1} value={displayTime}
            onChange={event => setSeek(event.currentTarget.valueAsNumber)}
            onBlur={() => setSeek(null)}
            onPointerCancel={() => setSeek(null)}
            onPointerUp={event => commitSeek(event.currentTarget.valueAsNumber)}
            onKeyUp={event => { if (seek !== null && (event.key.startsWith('Arrow') || event.key === 'Home' || event.key === 'End')) commitSeek(seek) }} />
        </label>
        <label className="flex items-center gap-2 text-xs">
          <input type="checkbox" checked={state.aspect} onChange={event => void command('live.aspect', { value: event.currentTarget.checked })} />
          接管时使用 16:9
        </label>
        <label className="flex items-center gap-2 text-xs">
          <input type="checkbox" checked={state.loop} disabled={!canSeek}
            onChange={event => void command('live.loop', { value: event.currentTarget.checked })} />
          结束前循环
        </label>
        {state.loop && <label className="flex items-center gap-2 text-xs">
          提前（秒）
          <select className="h-8 rounded-md border bg-background px-2" value={state.loopLead} disabled={!canSeek}
            onChange={event => void command('live.loopLead', { value: Number(event.currentTarget.value) })}>
            {[...new Set([0.5, 1, 1.5, 2, 2.5, 3, state.loopLead])].sort((a, b) => a - b).map(value =>
              <option key={value} value={value}>{Number(value.toFixed(2))}</option>)}
          </select>
        </label>}
      </div>
      <details className="rounded-md border p-3">
        <summary className="cursor-pointer text-xs font-medium">诊断与测试</summary>
        <div className="mt-3 flex flex-wrap items-center gap-2">
          <Button size="sm" variant="outline" disabled={!state.viewing} onClick={() => void command('live.record')}>记录 Live 状态</Button>
          <Button size="sm" variant="outline" onClick={() => void command('live.swingReport')}>读取上次 Swing 报告</Button>
          <Button size="sm" variant="outline" disabled={!state.liveClock && (!state.liveClockAvailable || !state.paused || state.active)}
            onClick={() => void command('live.clock', { value: !state.liveClock })}>
            {state.liveClock ? '停止角色图实验并恢复' : '角色图运行 3 秒'}
          </Button>
          <label className="flex items-center gap-2 text-xs"><input type="checkbox" checked={state.liveDiagnostics}
            onChange={event => void command('live.armDiagnostics', { value: event.currentTarget.checked })} />连续记录手臂与服装骨</label>
        </div>
        {state.liveClockNotice && <p className="mt-2 text-xs text-muted-foreground">{state.liveClockNotice}</p>}
        <p className="mt-2 text-xs text-muted-foreground">
          {state.liveFps > 0 ? `Unity 更新 ${state.liveFps.toFixed(1)} FPS · 本次记录卡顿 ${state.liveStalls} 次` : '等待 Live 帧采样'}
          {state.swingReportLoaded && ' · 已读取 Swing 报告'}
        </p>
      </details>
    </section>
  )
}

export function ForkPlacementFields({ slot, token, generation, initial, yaw, command, labelPrefix }: {
  slot: number; token: number; generation: number; initial: Vector3; yaw: number; command: ForkCommand; labelPrefix?: string
}) {
  const apply = (patch: { position?: Vector3; yaw?: number }, live = false) =>
    void command('formation.place', { slot, actorToken: token, generation, ...patch }, live)
  return (
    <Vector3Field labelPrefix={labelPrefix ?? (slot < 0 ? '主角色站位' : `副角色 ${slot + 1} 站位`)}
      value={initial} min={-256} max={256} step={0.01} disabled={!token}
      onChange={position => apply({ position }, true)}
      onCommit={position => apply({ position })}
      heading={{ value: yaw, onChange: value => apply({ yaw: value }, true), onCommit: value => apply({ yaw: value }) }} />
  )
}

function Follower({ slot, follower, followers, command, remove }: {
  slot: number; follower?: ForkFollower; followers: ForkFollower[]; command: ForkCommand; remove: () => void
}) {
  const actors = useMotionStore(state => state.actors.actors)
  const entries = useMotionStore(state => state.library.entries)
  const playback = useMotionStore(state => state.player.state)
  const bindingLocked = playback === 'playing' || playback === 'paused'
  const [actor, setActor] = useState(follower?.actorToken ?? 0)
  const [key, setKey] = useState(follower?.motionKey ?? '')
  const [offset, setOffset] = useState(follower?.offsetSeconds ?? 0)
  const boundActor = actors.find(item => item.token === follower?.actorToken)
  const occupied = followers.find(item => actor !== 0 && item.actorToken === actor && item.slot !== slot)
  const hasDraft = actor !== (follower?.actorToken ?? 0) || key !== (follower?.motionKey ?? '') ||
    offset !== (follower?.offsetSeconds ?? 0)
  return (
    <section className="min-w-0 space-y-2 rounded-lg border bg-background/70 p-3">
      <div className="flex items-center justify-between gap-2">
        <h3 className="text-sm font-medium">副角色 {slot + 1}</h3>
        <span className="text-xs text-muted-foreground">
          {follower?.actorToken ? `已绑定 ${boundActor?.label ?? '角色已离场'}` : '尚未绑定'}
        </span>
        {follower?.physics && <span className="text-xs text-muted-foreground">物理：{follower.physics}</span>}
        {boundActor && <ActorPortrait actor={boundActor} />}
        <Button size="sm" variant="ghost" disabled={!!boundActor && bindingLocked}
          aria-label={`删除副角色 ${slot + 1}`} onClick={remove}>删除</Button>
      </div>
      <div className="mt-3 flex flex-wrap items-end gap-2">
        <label className="min-w-32 text-xs text-muted-foreground">角色
          <select className="mt-1 block h-8 w-full rounded-md border bg-background px-2 text-foreground" value={actor} onChange={event => setActor(Number(event.currentTarget.value))}>
            <option value={0}>选择角色</option>
            {actors.filter(item => !item.selected).map(item => <option key={item.token} value={item.token}>{item.label}</option>)}
          </select>
        </label>
        <label className="min-w-36 flex-1 text-xs text-muted-foreground">动作
          <select className="mt-1 block h-8 w-full rounded-md border bg-background px-2 text-foreground" value={key} onChange={event => setKey(event.currentTarget.value)}>
            <option value="">选择曲库动作</option>
            {entries.map(item => <option key={item.id} value={item.id}>{item.title}</option>)}
          </select>
        </label>
        <label className="w-20 text-xs text-muted-foreground">偏移 秒
          <Input className="mt-1 h-8 text-foreground" type="number" step={0.05} value={Number.isFinite(offset) ? offset : ''}
            onChange={event => setOffset(event.currentTarget.valueAsNumber)} />
        </label>
        <Button size="sm" disabled={bindingLocked || !actor || !key || !Number.isFinite(offset) || Boolean(occupied && !follower?.actorToken)}
          onClick={() => void command(occupied ? 'formation.swap' : 'formation.bind', { slot, actorToken: actor, motionKey: key, offsetSeconds: offset })}>
          {occupied && follower?.actorToken ? '交换角色' : '绑定'}
        </Button>
        {Boolean(follower?.actorToken) && <Button size="sm" variant="ghost" disabled={bindingLocked}
          onClick={() => void command('formation.clear', { slot })}>解除</Button>}
      </div>
      {occupied && <p className="text-xs text-muted-foreground">
        {follower?.actorToken ? `将与副角色 ${occupied.slot + 1} 交换人物。动作和时间偏移按各自槽位应用。`
          : `所选人物已绑定到副角色 ${occupied.slot + 1}，请先解除该绑定。`}
      </p>}
      {!occupied && hasDraft && follower?.actorToken && <p className="text-xs text-muted-foreground">选择尚未应用。</p>}
      {follower?.generation ? <ForkPlacementFields slot={slot} token={follower.actorToken} generation={follower.generation}
        initial={follower.position} yaw={follower.yaw} command={command} /> : null}
      {follower?.generation ? <Button size="sm" variant="outline" onClick={() => void command('formation.place', {
        slot, actorToken: follower.actorToken, generation: follower.generation, position: zero, yaw: 0,
      })}>重置站位与朝向</Button> : null}
      {boundActor && <ModelVisibility actor={boundActor} command={command} />}
    </section>
  )
}

function ModelVisibility({ actor, command }: { actor: { token: number; modelHidden?: boolean }; command: ForkCommand }) {
  if (actor.modelHidden === undefined) return null
  return <label className="flex items-center gap-2 text-xs text-muted-foreground">
    <input type="checkbox" checked={actor.modelHidden}
      onChange={event => void command('actor.hideModel', { actorToken: actor.token, value: event.currentTarget.checked })} />
    隐藏角色模型
  </label>
}

function ActorPortrait({ actor }: { actor: { label: string; portraitKey?: string } }) {
  const name = actor.label.replace(/ · \d+$/, '')
  const key = actor.portraitKey || name
  return <ArtworkEditor key={key} artworkKey={`portrait:${key}`} label={`编辑 ${name} 头像`}
    fallback={<span aria-hidden="true" className="text-xs">{Array.from(name)[0]}</span>} />
}

function SlotPortrait({ actor }: { actor?: { label: string; portraitKey?: string } }) {
  const name = actor?.label.replace(/ · \d+$/, '') ?? ''
  const url = useArtwork(actor?.portraitKey || name)
  return <span className="flex size-9 shrink-0 items-center justify-center overflow-hidden rounded-md bg-muted" aria-hidden="true">
    {url ? <img src={url} alt="" draggable={false} className="size-full object-cover" /> : Array.from(name)[0] ?? '+'}
  </span>
}

export function ForkEnsembleControls({ state, command }: { state: ForkState; command: ForkCommand }) {
  return <EnsembleSlots key={`${state.owner}:${state.epoch}`} state={state} command={command} />
}

function EnsembleSlots({ state, command }: { state: ForkState; command: ForkCommand }) {
  const actors = useMotionStore(model => model.actors.actors)
  const primary = actors.find(actor => actor.selected)
  const playback = useMotionStore(model => model.player.state)
  const bindingLocked = playback === 'playing' || playback === 'paused'
  const [draftSlots, setDraftSlots] = useState<number[]>([])
  const [selected, setSelected] = useState(-1)
  const [dragTarget, setDragTarget] = useState<number>()
  const strip = useRef<HTMLDivElement>(null)
  const drag = useRef<{ from: ForkFollower; x: number; y: number; pointerId: number; moved: boolean;
    bindings: ForkFollower[]; epoch: number; session: number } | null>(null)
  const suppressClick = useRef(false)
  const bound = state.followers.filter(follower => follower.actorToken)
  const slots = [...new Set([...draftSlots, ...bound.map(follower => follower.slot)])].sort((a, b) => a - b)
  const addSlot = Array.from({ length: 64 }, (_, slot) => slot).find(slot => !slots.includes(slot))
  const activeSlot = slots.includes(selected) ? selected : -1
  useEffect(() => {
    const row = strip.current
    const card = row?.querySelector('[aria-pressed="true"]')
    if (!row || !card) return
    const rowRect = row.getBoundingClientRect()
    const cardRect = card.getBoundingClientRect()
    if (cardRect.left < rowRect.left) row.scrollLeft -= rowRect.left - cardRect.left + 4
    if (cardRect.right > rowRect.right) row.scrollLeft += cardRect.right - rowRect.right + 4
  }, [activeSlot])

  const startDrag = (event: PointerEvent<HTMLButtonElement>, follower?: ForkFollower) => {
    suppressClick.current = false
    if (bindingLocked || !follower?.generation || event.button !== 0 || !event.isPrimary) return
    drag.current = { from: follower, x: event.clientX, y: event.clientY, pointerId: event.pointerId,
      moved: false, bindings: bound, epoch: state.epoch, session: state.session }
    event.currentTarget.setPointerCapture(event.pointerId)
  }

  const hitSlot = (event: PointerEvent<HTMLButtonElement>) => {
    const card = document.elementFromPoint(event.clientX, event.clientY)?.closest<HTMLButtonElement>('[data-follower-slot]')
    if (!card || card.parentElement !== event.currentTarget.parentElement) return undefined
    return Number(card.dataset.followerSlot)
  }

  const moveDrag = (event: PointerEvent<HTMLButtonElement>) => {
    const current = drag.current
    if (!current || current.pointerId !== event.pointerId) return
    if (!current.moved && Math.hypot(event.clientX - current.x, event.clientY - current.y) < 6) return
    current.moved = true
    setDragTarget(hitSlot(event))
  }

  const cancelDrag = () => {
    if (drag.current?.moved) suppressClick.current = true
    drag.current = null
    setDragTarget(undefined)
  }

  const finishDrag = async (event: PointerEvent<HTMLButtonElement>) => {
    const current = drag.current
    if (!current || current.pointerId !== event.pointerId) return
    const target = current.moved ? hitSlot(event) : undefined
    cancelDrag()
    if (bindingLocked || target === undefined || target === current.from.slot ||
        current.epoch !== state.epoch || current.session !== state.session) return
    const toGeneration = current.bindings.find(follower => follower.slot === target)?.generation ?? 0
    const sent = await command('formation.reorder', {
      fromSlot: current.from.slot, fromGeneration: current.from.generation, toSlot: target, toGeneration,
    })
    if (!sent) return
    if (!toGeneration) setDraftSlots(previous => [...new Set([...previous, current.from.slot])])
    setSelected(target)
  }

  return (
    <div className="space-y-3">
      <div className="flex flex-wrap items-center justify-between gap-3">
        <span className="text-xs text-muted-foreground">主角色提供播放时钟和镜头</span>
        <div className="flex flex-wrap gap-2">
          <Button size="sm" variant="outline" onClick={() => void command('formation.auto')}>按名称自动分配</Button>
          <Button size="sm" variant="outline" onClick={() => void command('formation.align')}>对齐原曲队形</Button>
          <Button size="sm" disabled={addSlot === undefined} onClick={() => {
            if (addSlot !== undefined) {
              setDraftSlots(current => [...current, addSlot])
              setSelected(addSlot)
            }
          }}>添加副角色</Button>
        </div>
      </div>
      {bindingLocked && <p className="text-xs text-muted-foreground">手动换绑需停止播放；按名称自动分配后会回到当前进度。</p>}
      {!bindingLocked && bound.length > 0 && <p className="text-xs text-muted-foreground">
        拖拽交换副角色时，动作和时间偏移留在号位，手调站位和朝向随角色。拖到空位时，动作随角色移动。
      </p>}
      <div ref={strip} role="group" aria-label="演出角色槽位" className="flex gap-2 overflow-x-auto rounded-md p-1 pb-2">
        <button type="button" aria-pressed={activeSlot === -1} onClick={() => setSelected(-1)}
          className={cn('flex min-w-28 shrink-0 items-center gap-2 rounded-md border p-2 text-left text-xs',
            activeSlot === -1 && 'border-primary bg-primary/10')}>
          <SlotPortrait actor={primary} />
          <span><strong className="block">主角色</strong>{primary?.label ?? '尚未选择'}</span>
        </button>
        {slots.map(slot => {
          const follower = bound.find(item => item.slot === slot)
          const actor = actors.find(item => item.token === follower?.actorToken)
          return <button key={slot} type="button" aria-pressed={activeSlot === slot} data-follower-slot={slot}
            onClick={event => {
              if (!suppressClick.current || event.detail === 0) setSelected(slot)
              suppressClick.current = false
            }}
            onPointerDown={event => startDrag(event, follower)}
            onPointerMove={moveDrag} onPointerUp={finishDrag}
            onPointerCancel={cancelDrag} onLostPointerCapture={cancelDrag}
            className={cn('flex min-w-28 shrink-0 items-center gap-2 rounded-md border p-2 text-left text-xs',
              !follower && 'border-dashed', activeSlot === slot && 'border-primary bg-primary/10',
              dragTarget === slot && 'ring-2 ring-primary',
              !bindingLocked && follower && 'cursor-grab touch-none select-none')}>
            <SlotPortrait actor={actor} />
            <span><strong className="block">副角色 {slot + 1}</strong>{actor?.label ?? (follower ? '已绑定' : '空位')}</span>
          </button>
        })}
      </div>
      <section aria-label="主角色" hidden={activeSlot !== -1} className="min-w-0 space-y-2 rounded-lg border border-primary/40 bg-background/70 p-3">
        <div className="flex flex-wrap items-center justify-between gap-2">
          {primary && <ActorPortrait actor={primary} />}
          <h3 className="text-sm font-medium">主角色{primary ? ` · ${primary.label}` : ''}</h3>
          <span className="text-xs text-muted-foreground">物理：{state.primaryPhysics || '暂无当前数据'}</span>
        </div>
        <dl className="grid grid-cols-2 gap-2 text-xs sm:grid-cols-4">
          {(['x', 'y', 'z'] as const).map(axis => (
            <div className="flex items-baseline gap-2" key={axis}>
              <dt className="text-muted-foreground">{axis.toUpperCase()}</dt>
              <dd className="tabular-nums">{state.position[axis].toFixed(2)}</dd>
            </div>
          ))}
          <div className="flex items-baseline gap-2">
            <dt className="text-muted-foreground">朝向</dt>
            <dd className="tabular-nums">{state.yaw.toFixed(1)}°</dd>
          </div>
        </dl>
        {primary && <ModelVisibility actor={primary} command={command} />}
      </section>
      {slots.map(slot => {
        const follower = bound.find(item => item.slot === slot)
        return <div key={slot} hidden={activeSlot !== slot}><Follower key={follower?.generation ?? 0}
          slot={slot} follower={follower} followers={bound} command={command}
          remove={() => {
            setDraftSlots(current => current.filter(item => item !== slot))
            if (follower) void command('formation.clear', { slot })
          }} /></div>
      })}
      {state.formationNotice && <p className="text-xs text-muted-foreground">{state.formationNotice}</p>}
    </div>
  )
}
