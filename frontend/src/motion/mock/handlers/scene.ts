import {
  BridgeError,
  type ActorPortraitResult,
  type CameraSettings,
  type CaptureState,
  type MotionStateSnapshot,
} from '../../protocol'
import { ACTOR_OFFSET_LIMIT_METERS, clamp } from '../../utils'
import { exportFrames } from '../../captureSettings'
import type { MockHandlerContext, MockHandlerMap } from '../context'
import { MOCK_COVER_PNG, MOCK_KNOWN_IDOL_CODES, buildMockFormation } from '../seed'

export function createSceneHandlers(ctx: MockHandlerContext): MockHandlerMap {
  const { state } = ctx
  const folders = new Set<string>()
  const arms = new Map<number, { share: number; axis: number }>()
  let clockEnd = 0
  const capture: CaptureState = {
    available: true, busy: false, owned: false, whole: false, phase: 'idle', message: '',
    offline: false, clean: false, canClean: true, canOffline: true, hasAudio: false,
    path: '', photoPath: '', elapsed: 0, duration: 0, canPlay: false, encoded: 0, repeats: 0,
  }
  let recording: { start: number; fps: number; format: string } | undefined
  const preview = import.meta.env.MODE === 'preview'
  let saved: { time: number; paused: boolean } | undefined
  state.permission.liveTakeover = preview
  const panel: import('../../protocol/rpc').PerformanceState = {
    revision: 1, live: true, viewing: true, active: preview, enabled: preview, paused: preview,
    repeat: false, wide: false, time: 12, duration: 143, lead: 1, busy: false, writable: preview, notice: '',
    actors: state.formation.slots.filter(s => s.occupied).map(s => ({
      key: String(s.actorToken), label: s.displayName, group: 'actor', hidden: false, writable: true,
    })),
    tracks: [], props: [],
    effects: {
      initialize: false, resetSkin: true, clockTrial: false, lockAxis: false,
      armSlot: 0, slotCount: state.formation.slots.length, share: 0, axis: 0, aux: 0, history: '', wrist: '',
      dof: false, dofReady: true, paraffin: true, paraffinReady: true, wind: true,
      forceSupported: true, windHeld: false, graph: true, alignment: false, autoProps: true,
      bgm: true, voice: true, se: false, lighting: false, sampled: false, arms: false,
      key: 0.4, fill: 0.035, rim: 0.25, keyX: -15, keyY: 25, rimX: 35, rimY: 15,
      weight: 1, keyColor: 16777215, fillColor: 16777215, rimColor: 16777215,
      swing: 0, matches: 0, failures: 0, graphs: 0, faults: 0, sources: preview ? 2 : 0,
      audioTime: preview ? 12 : 0, audioDuration: preview ? 143 : 0, backend: 2, audioStatus: '', report: '', lightingNotice: '',
    },
  }
  return {
    'capture.session': ({ op, whole, fps, format, clean, offline, audio, range, inPoint, outPoint, generation }) => {
      ctx.requireCapability('capture.session')
      capture.canPlay = state.player.duration > 0
      capture.hasAudio = !!state.entries.find(entry => entry.id === state.loaded.motionKey)?.hasAudio
      capture.canOffline = capture.canPlay && !state.clock.leaseId
      if (!recording) {
        capture.duration = state.player.duration
        capture.range = false
        capture.preRollFrames = capture.preparedFrames = 0
      }
      if (op === 'start' || op === 'photo') {
        ctx.requireAllowed()
        if (recording) throw new BridgeError('not_ready', '拍摄任务尚未结束。')
        if (op === 'photo') capture.photoPath = 'GakuStage/Photos/' + (clean ? 'clean' : 'preview') + '.png'
        else {
          if (whole) ctx.requireClip()
          if (offline && (!whole || !clean || (fps !== 60 && fps !== 120) || !capture.canOffline || (audio && !capture.hasAudio))) {
            throw new BridgeError('not_ready', '离线导出条件未满足。')
          }
          if (range) {
            const frames = exportFrames(Number(inPoint), Number(outPoint), state.player.duration, Number(fps), state.player.speed)
            if (!offline || !frames || generation !== state.loaded.generation) throw new BridgeError('invalid_params', '导出区间无效')
            capture.range = true
            capture.preRollFrames = exportFrames(0, Number(inPoint), state.player.duration, Number(fps), state.player.speed)
            capture.duration = frames / Number(fps)
          }
          recording = { start: performance.now(), fps: Number(fps), format: String(format) }
          capture.whole = Boolean(whole)
          capture.offline = Boolean(offline)
          capture.clean = Boolean(clean)
          capture.path = ''
        }
      }
      if (recording) {
        const progress = (performance.now() - recording.start) / 1000
        capture.preparedFrames = Math.min(capture.preRollFrames || 0, Math.floor(progress * recording.fps))
        capture.elapsed = Math.max(0, progress - (capture.preRollFrames || 0) / recording.fps)
        capture.encoded = Math.floor(capture.elapsed * recording.fps)
        if (op === 'stop' || (capture.whole && capture.elapsed >= capture.duration)) {
          capture.path = 'GakuStage/Movies/preview.' + recording.format
          recording = undefined
        }
      }
      capture.busy = capture.owned = !!recording
      capture.phase = !recording ? 'idle' : (capture.preparedFrames || 0) < (capture.preRollFrames || 0) ? 'preroll' : 'recording'
      return { ...capture }
    },
    'settings.folders': ({ op, path }) => {
      if (typeof path === 'string' && op === 'add') folders.add(path)
      if (typeof path === 'string' && op === 'remove') folders.delete(path)
      return { folders: [...folders] }
    },
    'performance.get': () => {
      const live = !preview || state.stage.sceneName === 'Live'
      if (panel.live !== live) {
        panel.revision++
        panel.live = live
        panel.active = false
        saved = undefined
        state.permission.liveTakeover = false
        ctx.emit('permission.changed', { ...state.permission })
        panel.viewing = live
        panel.paused = true
        panel.writable = !live
        panel.time = 0
        if (panel.effects) panel.effects.sources = 0
      }
      if (panel.effects) {
        panel.effects.slotCount = state.formation.slots.length
        panel.effects.clockTrial = performance.now() < clockEnd
        if (clockEnd && !panel.effects.clockTrial) { panel.notice = '模拟时钟试验已结束'; clockEnd = 0 }
      }
      return structuredClone(panel)
    },
    'performance.control': ({ action, value, key, revision, motion }) => {
      if (revision !== panel.revision) throw new BridgeError('stale_token', 'Scene changed')
      panel.notice = ''
      if (action === 'clockTrial') {
        clockEnd = value ? performance.now() + 3000 : 0
        panel.notice = value ? '模拟时钟试验 · 3 s' : '模拟时钟试验已停止'
      }
      if (action === 'effect' && panel.effects && typeof key === 'string') {
        const e = panel.effects
        if (key === 'armSlot' || key === 'moveSlot') {
          const to = Number(value)
          if (key === 'moveSlot' && to !== e.armSlot && state.formation.slots[to]) {
            const slots = [...state.formation.slots]
            slots.splice(to, 0, ...slots.splice(e.armSlot, 1))
            const tokens = new Map(state.formation.slots.map((s,i) => [String(s.actorToken), String(slots[i].actorToken)]))
            panel.tracks = panel.tracks.map(t => ({ ...t, token: tokens.get(t.token) ?? t.token }))
            state.formation.slots = state.formation.slots.map((s,i) => ({
              ...s, actorToken: slots[i].actorToken, actorInstanceId: slots[i].actorInstanceId,
              displayName: slots[i].displayName, shortName: slots[i].shortName, character: slots[i].character,
            }))
            state.formation.revision++
            ctx.emitFormation()
          }
          e.armSlot = to
          Object.assign(e, arms.get(to) ?? { share: 0, axis: 0 }, { wrist: '' })
        }
        else if (key === 'wrist') e.wrist = '模拟数据 · 位置 ' + (e.armSlot + 1) + '\nWrist L  Δ 3.2°    Wrist R  Δ 2.7°'
        else if (key === 'history') e.history = '模拟数据 · Swing\ndynamic  12 / 16    static  8 / 8\nchain     4 / 4      failures  0'
        else if (key === 'alignVmd') panel.notice = '模拟预览 · 实际站位对齐需要游戏内 VMD 源文件'
        else if (key === 'audioSeek') e.audioTime = Number(value)
        else if (key === 'resetLight') Object.assign(e, { key: 0.4, fill: 0.035, rim: 0.25, weight: 1, keyX: -15, keyY: 25, rimX: 35, rimY: 15, keyColor: 16777215, fillColor: 16777215, rimColor: 16777215, sampled: false })
        else if (key === 'armReset') { e.axis = 45; e.share = 0 }
        else if (key === 'autoDof') e.dof = true
        else if (key === 'sample') { e.sampled = true; e.lighting = true }
        else if (key === 'diagnose') e.report = 'Preview · Swing ' + e.swing
        else if (Object.hasOwn(e, key)) Object.assign(e, { [key]: typeof e[key as keyof typeof e] === 'boolean' ? !!value : value })
        arms.set(e.armSlot, { share: e.share, axis: e.axis })
      }
      if (action === 'takeover') {
        if (value && !panel.active) saved = { time: panel.time, paused: panel.paused }
        if (!value && saved) { Object.assign(panel, saved); saved = undefined }
        panel.active = panel.writable = Boolean(value)
        state.permission.liveTakeover = panel.active
        ctx.emit('permission.changed', { ...state.permission })
        panel.viewing = !panel.active
        if (panel.active) panel.paused = true
        if (panel.effects) {
          panel.effects.sources = panel.active ? 2 : 0
          panel.effects.audioDuration = panel.duration
          panel.effects.audioTime = panel.time
        }
        if (!panel.active) {
          panel.props = []
          panel.actors.forEach(row => { row.hidden = false })
        }
      }
      if (action === 'bind' || action === 'detach') {
        const slot = state.formation.slots.find(s => String(s.actorToken) === key)
        if (slot) {
          if (slot.slotIndex === 0 && action === 'bind' && motion) {
            const entry = state.entries.find(item => item.id === motion)
            if (entry) ctx.loadEntry(entry, state.player.state === 'playing')
          }
          slot.hasTrackMotion = action === 'bind'
          state.formation.revision++
          ctx.emitFormation()
        }
        panel.tracks = panel.tracks.filter(track => track.token !== key)
        panel.tracks.push({ token: String(key), delay: Number(value), motion: String(motion ?? ''), detached: action === 'detach' })
      }
      if (action === 'seek') panel.time = Number(value)
      if (action === 'step') {
        panel.paused = true
        panel.time = Math.min(panel.duration, Math.max(0, panel.time + 1 / Number(value)))
      }
      if (action === 'pause') panel.paused = Boolean(value)
      if (action === 'repeat') panel.repeat = Boolean(value)
      if (action === 'wide') panel.wide = Boolean(value)
      if (action === 'lead') panel.lead = Number(value)
      if (action === 'scan' && panel.active && !panel.props.length)
        panel.props = ['A', 'B'].map(id => ({ key: id, label: 'Penlight ' + id, group: 'Penlight', hidden: false, writable: true }))
      for (const row of panel.actors) {
        if (action === 'restoreActors') row.hidden = false
        if ((action === 'actor' || action === 'attached') && row.key === key) {
          row.group = action
          row.hidden = Boolean(value)
        }
      }
      for (const row of panel.props) {
        if (action === 'allProps' || (action === 'group' && row.group === key) || (action === 'prop' && row.key === key))
          row.hidden = Boolean(value)
      }
      return {}
    },
    'actors.selectTarget': (p) => {
      ctx.requireAllowed()
      if (Number(p.epoch) !== state.actors.epoch) throw new BridgeError('stale_token', '角色名单已变化')
      const actor = state.actors.actors.find((candidate) => candidate.token === Number(p.token))
      if (!actor) throw new BridgeError('stale_token', '角色不存在')
      state.actors = {
        ...state.actors,
        actors: state.actors.actors.map((candidate) => ({ ...candidate, selected: candidate.token === actor.token })),
        targetLabel: actor.label,
      }
      ctx.emit('actors.changed', { ...state.actors, actors: state.actors.actors.map((a) => ({ ...a })) })
      return {}
    },
    'actors.getPortrait': (p) => {
      ctx.requireCapability('actors.getPortrait')
      let normCode = ''
      if ('character' in p) {
        if (typeof p.character !== 'string' || !/^[a-zA-Z0-9_-]{1,32}$/.test(p.character)) {
          throw new BridgeError('invalid_params', 'character code is invalid')
        }
        normCode = p.character.toLowerCase()
      } else if ('token' in p) {
        const tok = p.token
        if (typeof tok !== 'number' || !Number.isInteger(tok) || tok <= 0) {
          throw new BridgeError('invalid_params', 'token must be a positive integer')
        }
        const actor = state.actors.actors.find((a) => a.token === tok)
        normCode = actor && /^[a-zA-Z0-9_-]{1,32}$/.test(actor.character) ? actor.character.toLowerCase() : ''
        if (!normCode) {
          return { ok: true, character: '', cached: false, dataUri: null } satisfies ActorPortraitResult
        }
      } else {
        throw new BridgeError('invalid_params', 'character or token is required')
      }
      const hit = MOCK_KNOWN_IDOL_CODES.has(normCode)
      return {
        ok: true,
        character: normCode,
        cached: hit,
        dataUri: hit ? MOCK_COVER_PNG : null,
      } satisfies ActorPortraitResult
    },
    'formation.hideUnbound': ({ value }) => {
      ctx.requireCapability('formation.hideUnbound')
      if (typeof value !== 'boolean') throw new BridgeError('invalid_params', 'expected boolean value')
      ctx.requireAllowed()
      state.formation = { ...state.formation, hideUnboundPhotographyActors: value }
      ctx.emitFormation()
      return {}
    },
    'formation.selectSlot': (p) => {
      ctx.requireCapability('formation.selectSlot')
      const idx = p.slotIndex
      if (typeof idx !== 'number' || !Number.isInteger(idx) || idx < 0 || idx >= state.formation.slots.length) {
        throw new BridgeError('invalid_params', 'slotIndex is out of range')
      }
      ctx.requireAllowed()
      state.formation = {
        ...state.formation,
        selectedSlotIndex: idx,
        revision: state.formation.revision + 1,
      }
      const selSlot = state.formation.slots[idx]
      if (selSlot) {
        state.facial = { ...state.facial, weights: { ...selSlot.facialWeights } }
        state.position = {
          ...state.position,
          offset: { x: selSlot.offset.x, y: selSlot.offset.y, z: selSlot.offset.z },
        }
        ctx.emit('facial.changed', { weights: { ...state.facial.weights }, notice: state.facial.notice })
        ctx.emit('position.changed', { offset: { ...state.position.offset }, notice: state.position.notice })
      }
      ctx.emitFormation()
      return {}
    },
    'formation.swapSlots': (p) => {
      ctx.requireCapability('formation.swapSlots')
      const from = p.fromSlotIndex
      const to = p.toSlotIndex
      if (
        typeof from !== 'number' ||
        typeof to !== 'number' ||
        !Number.isInteger(from) ||
        !Number.isInteger(to) ||
        from < 0 ||
        to < 0 ||
        from === to ||
        from >= state.formation.slots.length ||
        to >= state.formation.slots.length
      ) {
        throw new BridgeError('invalid_params', 'fromSlotIndex and toSlotIndex must be distinct valid indices')
      }
      ctx.requireAllowed()
      const slots = state.formation.slots.map((s) => ({
        ...s,
        offset: { ...s.offset },
        facialWeights: { ...s.facialWeights },
      }))
      const a = slots[from]
      const b = slots[to]
      slots[from] = {
        ...a,
        occupied: b.occupied,
        actorToken: b.actorToken,
        actorInstanceId: b.actorInstanceId,
        character: b.character,
        shortName: b.shortName,
        displayName: b.displayName,
        facialWeights: { ...b.facialWeights },
        hasActorBoneOverrides: b.hasActorBoneOverrides,
        physicsBackend: b.physicsBackend,
      }
      slots[to] = {
        ...b,
        occupied: a.occupied,
        actorToken: a.actorToken,
        actorInstanceId: a.actorInstanceId,
        character: a.character,
        shortName: a.shortName,
        displayName: a.displayName,
        facialWeights: { ...a.facialWeights },
        hasActorBoneOverrides: a.hasActorBoneOverrides,
        physicsBackend: a.physicsBackend,
      }
      for (const track of panel.tracks) {
        if (track.token === String(a.actorToken)) track.token = String(b.actorToken)
        else if (track.token === String(b.actorToken)) track.token = String(a.actorToken)
      }
      state.formation = {
        ...state.formation,
        slots,
        revision: state.formation.revision + 1,
      }
      ctx.emitFormation()
      return {}
    },
    'formation.setSlotOffset': (p) => {
      ctx.requireCapability('formation.setSlotOffset')
      const idx = p.slotIndex
      const x = p.x
      const y = p.y
      const z = p.z
      const yaw = 'yawDegrees' in p ? p.yawDegrees : 0
      if (
        typeof idx !== 'number' ||
        !Number.isInteger(idx) ||
        idx < 0 ||
        idx >= state.formation.slots.length ||
        typeof x !== 'number' ||
        !Number.isFinite(x) ||
        Math.abs(x) > ACTOR_OFFSET_LIMIT_METERS ||
        typeof y !== 'number' ||
        !Number.isFinite(y) ||
        Math.abs(y) > ACTOR_OFFSET_LIMIT_METERS ||
        typeof z !== 'number' ||
        !Number.isFinite(z) ||
        Math.abs(z) > ACTOR_OFFSET_LIMIT_METERS ||
        typeof yaw !== 'number' ||
        !Number.isFinite(yaw) ||
        yaw < -360 ||
        yaw > 360
      ) {
        throw new BridgeError('invalid_params', 'Invalid formation slot offset parameters')
      }
      ctx.requireAllowed()
      const slots = state.formation.slots.map((s, i) =>
        i === idx
          ? {
              ...s,
              offset: { x, y, z, yawDegrees: yaw },
              placementDirty: true,
            }
          : s,
      )
      state.formation = { ...state.formation, slots, revision: state.formation.revision + 1 }
      if (idx === state.formation.selectedSlotIndex) {
        state.position = { ...state.position, offset: { x, y, z } }
        ctx.emit('position.changed', { ...state.position, offset: { ...state.position.offset } })
      }
      ctx.emitFormation()
      return {}
    },
    'formation.resetSlotOffset': (p) => {
      ctx.requireCapability('formation.resetSlotOffset')
      const idx = p.slotIndex
      if (typeof idx !== 'number' || !Number.isInteger(idx) || idx < 0 || idx >= state.formation.slots.length) {
        throw new BridgeError('invalid_params', 'slotIndex is out of range')
      }
      ctx.requireAllowed()
      const loadedEntry = state.entries.find((e) => e.id === state.loaded.motionKey)
      const defaults = buildMockFormation(state.actors.actors, state.actors.epoch, loadedEntry, true)
      const defOff = defaults.slots[idx]?.offset ?? { x: 0, y: 0, z: 0, yawDegrees: 0 }
      const slots = state.formation.slots.map((s, i) =>
        i === idx ? { ...s, offset: { ...defOff }, placementDirty: false } : s,
      )
      state.formation = { ...state.formation, slots, revision: state.formation.revision + 1 }
      ctx.emitFormation()
      return {}
    },
    'formation.saveSlotOffset': (p) => {
      ctx.requireCapability('formation.saveSlotOffset')
      const idx = p.slotIndex
      if (typeof idx !== 'number' || !Number.isInteger(idx) || idx < 0 || idx >= state.formation.slots.length) {
        throw new BridgeError('invalid_params', 'slotIndex is out of range')
      }
      ctx.requireAllowed()
      const slot = state.formation.slots[idx]
      if (idx >= 1 && state.formation.isGroupSong && idx < state.formation.trackPositionCount) {
        const loadedEntry = state.entries.find((e) => e.id === state.loaded.motionKey)
        if (loadedEntry) {
          const pos = loadedEntry.positions.find((entryPos) => entryPos.slot === idx + 1)
          if (pos && slot) {
            pos.x = slot.offset.x
            pos.y = slot.offset.y
            pos.z = slot.offset.z
            pos.yawDegrees = slot.offset.yawDegrees
          }
        }
      }
      const slots = state.formation.slots.map((s, i) => (i === idx ? { ...s, placementDirty: false } : s))
      state.formation = {
        ...state.formation,
        slots,
        revision: state.formation.revision + 1,
        notice: '已保存槽位初始位置',
      }
      ctx.emitFormation()
      return {}
    },
    'formation.setSlotSource': (p) => {
      ctx.requireCapability('formation.setSlotSource')
      const idx = p.slotIndex
      const src = p.sourceSlotIndex
      const maxSource = Math.max(1, state.formation.trackPositionCount)
      if (
        typeof idx !== 'number' ||
        !Number.isInteger(idx) ||
        idx < 0 ||
        idx >= state.formation.slots.length ||
        typeof src !== 'number' ||
        !Number.isInteger(src) ||
        src < 0 ||
        src >= maxSource
      ) {
        throw new BridgeError('invalid_params', 'slotIndex or sourceSlotIndex is out of range')
      }
      ctx.requireAllowed()
      const slots = state.formation.slots.map((s, i) => (i === idx ? { ...s, sourceSlotIndex: src } : s))
      state.formation = { ...state.formation, slots, revision: state.formation.revision + 1 }
      ctx.emitFormation()
      return {}
    },
    'facial.setWeights': (p) => {
      ctx.requireAllowed()
      const nextWeights = {
        overall: clamp(Number(p.overall), 0, 2),
        brow: clamp(Number(p.brow), 0, 2),
        eye: clamp(Number(p.eye), 0, 2),
        mouth: clamp(Number(p.mouth), 0, 2),
      }
      state.facial = {
        weights: nextWeights,
        notice: '',
      }
      const selIdx = state.formation.selectedSlotIndex
      if (selIdx >= 0 && selIdx < state.formation.slots.length) {
        const slots = state.formation.slots.map((s, i) =>
          i === selIdx ? { ...s, facialWeights: { ...nextWeights } } : s,
        )
        state.formation = { ...state.formation, slots, revision: state.formation.revision + 1 }
        ctx.emitFormation()
      }
      ctx.emit('facial.changed', { weights: { ...state.facial.weights }, notice: '' })
      return {}
    },
    'facial.save': () => {
      state.facial = { ...state.facial, notice: '已保存表情幅度（mock）' }
      ctx.emit('facial.changed', { weights: { ...state.facial.weights }, notice: state.facial.notice })
      return {}
    },
    'position.set': (p) => {
      ctx.requireAllowed()
      const { x, y, z } = p
      if ([x, y, z].some(v => typeof v !== 'number' || !Number.isFinite(v) || Math.abs(v) > ACTOR_OFFSET_LIMIT_METERS)) {
        throw new BridgeError('invalid_params', 'Invalid position offset')
      }
      state.position = {
        offset: { x: Number(x), y: Number(y), z: Number(z) },
        notice: '',
      }
      ctx.emit('position.changed', { offset: { ...state.position.offset }, notice: '' })
      return {}
    },
    'position.save': () => {
      state.position = { ...state.position, notice: '已保存初始位置为默认（mock）' }
      ctx.emit('position.changed', { offset: { ...state.position.offset }, notice: state.position.notice })
      return {}
    },
    'camera.set': (p) => {
      ctx.requireAllowed()
      const nextCam = p.settings as CameraSettings
      if (
        nextCam &&
        'followSlotIndex' in nextCam &&
        (typeof nextCam.followSlotIndex !== 'number' ||
          !Number.isInteger(nextCam.followSlotIndex) ||
          nextCam.followSlotIndex < -1)
      ) {
        throw new BridgeError('invalid_params', 'followSlotIndex must be an integer >= -1')
      }
      state.camera = {
        ...state.camera,
        settings: { ...nextCam },
        owned: nextCam.enabled,
      }
      ctx.emit('camera.changed', { ...state.camera, settings: { ...state.camera.settings } })
      return {}
    },
    'camera.save': () => {
      state.camera = { ...state.camera, notice: '已保存镜头设置（mock）' }
      ctx.emit('camera.changed', { ...state.camera, settings: { ...state.camera.settings } })
      return {}
    },
    'stage.set': (p) => {
      ctx.requireAllowed()
      const settings = { ...(p.settings as MotionStateSnapshot['stage']['settings']) }
      state.stage = { ...state.stage, settings }
      ctx.emit('stage.changed', { ...state.stage, settings: { ...settings } })
      const shadowMode = settings.lightingEffectsEnabled ? 1 : 2
      if (state.camera.settings.actorShadowExperimentMode !== shadowMode) {
        state.camera = {
          ...state.camera,
          settings: { ...state.camera.settings, actorShadowExperimentMode: shadowMode },
        }
        ctx.emit('camera.changed', { ...state.camera, settings: { ...state.camera.settings } })
      }
      return {}
    },
    'settings.setPhysics': (p) => {
      const backend = Number(p.backend)
      if (backend < 0 || backend > 2) throw new BridgeError('invalid_params', '无效的物理后端')
      state.physicsBackend = backend
      ctx.emit('settings.changed', { physicsBackend: backend })
      return {}
    },
    'shell.setTextInputActive': () => ({}),
    'appearance.get': () => ({ ...state.appearanceState }),
  }
}
