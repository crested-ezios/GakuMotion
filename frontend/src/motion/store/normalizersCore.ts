import { syncLegacyTransforms } from '../cameraMode'
import {
  DEFAULT_AUDIO_EFFECT_STATE,
  DEFAULT_CAMERA_SETTINGS,
  DEFAULT_CLOCK_STATE,
  DEFAULT_TRACK_TIMING,
  STUDIO_FOCUS_DISTANCE_MAX,
  STUDIO_FOCUS_DISTANCE_MIN,
  STUDIO_FOCUS_MODES,
  defaultPerformanceTiming,
  type ActorsState,
  type AudioEffectState,
  type CameraState,
  type ClockRunMode,
  type ClockSource,
  type ClockState,
  type EditEntryInfo,
  type LibraryEntry,
  type LibraryPositionEntry,
  type LibraryState,
  type PerformanceTiming,
  type SceneActor,
  type SlotPerformanceTiming,
  type StageFormation,
  type StageSlotState,
  type TrackTiming,
  type Vector3,
  type VmdProbe,
  type VmdTendency,
} from '../protocol'
import { cloneDefaultFormation } from './types'

export function asObj(value: unknown): Record<string, unknown> {
  return value !== null && typeof value === 'object' ? (value as Record<string, unknown>) : {}
}

export function asBool(value: unknown, fallback = false): boolean {
  return typeof value === 'boolean' ? value : fallback
}

export function asNum(value: unknown, fallback = 0): number {
  return typeof value === 'number' && Number.isFinite(value) ? value : fallback
}

export function asStr(value: unknown, fallback = ''): string {
  return typeof value === 'string' ? value : fallback
}

export function asVec3(value: unknown, fallback: Vector3 = { x: 0, y: 0, z: 0 }): Vector3 {
  const obj = asObj(value)
  return {
    x: asNum(obj.x, fallback.x),
    y: asNum(obj.y, fallback.y),
    z: asNum(obj.z, fallback.z),
  }
}

function normalizeTrackTiming(raw: unknown, fallback: TrackTiming = DEFAULT_TRACK_TIMING): TrackTiming {
  const t = asObj(raw)
  return {
    speed: asNum(t.speed, fallback.speed),
    offsetSeconds: asNum(t.offsetSeconds, fallback.offsetSeconds),
  }
}

export function normalizeTiming(raw: unknown): PerformanceTiming {
  const defaults = defaultPerformanceTiming()
  const obj = asObj(raw)
  return {
    motion: normalizeTrackTiming(obj.motion, defaults.motion),
    facial: normalizeTrackTiming(obj.facial, defaults.facial),
    camera: normalizeTrackTiming(obj.camera, defaults.camera),
    audio: normalizeTrackTiming(obj.audio, defaults.audio),
  }
}

const VALID_VMD_TENDENCIES = new Set<VmdTendency>([
  'invalid',
  'motionOnly',
  'motionAndFacial',
  'facialOnly',
  'cameraOnly',
  'empty',
])

export function normalizeVmdProbe(raw: unknown): VmdProbe {
  const obj = asObj(raw)
  const tendency = VALID_VMD_TENDENCIES.has(obj.tendency as VmdTendency)
    ? (obj.tendency as VmdTendency)
    : 'invalid'
  const rawOrigin = obj.rootOrigin
  const originObj = asObj(rawOrigin)
  const hasFiniteOrigin =
    rawOrigin !== null &&
    typeof rawOrigin === 'object' &&
    Number.isFinite(originObj.x) &&
    Number.isFinite(originObj.y) &&
    Number.isFinite(originObj.z)
  const hasRootOrigin = asBool(obj.hasRootOrigin, false) && hasFiniteOrigin
  return {
    path: asStr(obj.path),
    valid: asBool(obj.valid, false),
    isGkCamera: asBool(obj.isGkCamera, false),
    tendency,
    boneFrames: asNum(obj.boneFrames, 0),
    bodyBoneFrames: asNum(obj.bodyBoneFrames, 0),
    eyeBoneFrames: asNum(obj.eyeBoneFrames, 0),
    morphFrames: asNum(obj.morphFrames, 0),
    cameraFrames: asNum(obj.cameraFrames, 0),
    hasRootOrigin,
    ...(hasRootOrigin ? { rootOrigin: asVec3(rawOrigin) } : {}),
  }
}

export function normalizeLibraryPositions(raw: unknown): LibraryPositionEntry[] {
  if (!Array.isArray(raw)) return []
  return raw.map((item, idx) => {
    const obj = asObj(item)
    const rawTiming = obj.timing
    let timing: SlotPerformanceTiming | undefined
    if (rawTiming !== null && typeof rawTiming === 'object') {
      const tObj = asObj(rawTiming)
      timing = {
        motion: normalizeTrackTiming(tObj.motion),
        facial: normalizeTrackTiming(tObj.facial),
      }
    }
    return {
      slot: asNum(obj.slot, idx + 1),
      x: asNum(obj.x, 0),
      y: asNum(obj.y, 0),
      z: asNum(obj.z, 0),
      yawDegrees: asNum(obj.yawDegrees ?? obj.yaw_degrees, 0),
      hasMotion: asBool(obj.hasMotion, true),
      hasFacial: asBool(obj.hasFacial, false),
      ...(timing ? { timing } : {}),
    }
  })
}

export function normalizeLibraryEntry(raw: unknown): LibraryEntry {
  const obj = asObj(raw)
  const positions = normalizeLibraryPositions(obj.positions)
  const isGroup = asBool(obj.isGroup, positions.length >= 2)
  const positionCount = asNum(obj.positionCount, isGroup ? Math.max(2, positions.length) : Math.max(1, positions.length))
  return {
    id: asStr(obj.id),
    title: asStr(obj.title),
    subtitle: typeof obj.subtitle === 'string' && obj.subtitle !== '' ? obj.subtitle : undefined,
    directory: asStr(obj.directory),
    durationSeconds: asNum(obj.durationSeconds, 0),
    totalFrames: asNum(obj.totalFrames, 0),
    hasMotion: asBool(obj.hasMotion, true),
    hasFacial: asBool(obj.hasFacial, false),
    hasCamera: asBool(obj.hasCamera, false),
    hasAudio: asBool(obj.hasAudio, false),
    audioFile: typeof obj.audioFile === 'string' && obj.audioFile !== '' ? obj.audioFile : undefined,
    hasCover: obj.hasCover !== undefined ? asBool(obj.hasCover, false) : undefined,
    isGroup,
    positionCount,
    positions,
  }
}

export function normalizeLibraryState(raw: unknown): LibraryState {
  const obj = asObj(raw)
  const entries = Array.isArray(obj.entries) ? obj.entries.map(normalizeLibraryEntry) : []
  return {
    revision: asNum(obj.revision, 0),
    entries,
    refreshing: asBool(obj.refreshing, false),
    notice: asStr(obj.notice),
  }
}

export function normalizeActorsState(raw: unknown): ActorsState {
  const obj = asObj(raw)
  const rawActors = Array.isArray(obj.actors) ? obj.actors : []
  const actors: SceneActor[] = rawActors.map((item) => {
    const a = asObj(item)
    return {
      token: asNum(a.token, 0),
      label: asStr(a.label),
      character: asStr(a.character),
      displayName: asStr(a.displayName),
      shortName: asStr(a.shortName),
      selected: asBool(a.selected, false),
    }
  })
  return {
    epoch: asNum(obj.epoch, 0),
    actors,
    targetLabel: asStr(obj.targetLabel),
    boundLabel: asStr(obj.boundLabel),
  }
}

export function normalizeStageSlot(raw: unknown, idx: number): StageSlotState {
  const obj = asObj(raw)
  const offObj = asObj(obj.offset)
  const fwObj = asObj(obj.facialWeights)
  return {
    slotIndex: asNum(obj.slotIndex, idx),
    occupied: asBool(obj.occupied, false),
    actorToken: asNum(obj.actorToken, 0),
    actorInstanceId: asNum(obj.actorInstanceId, 0),
    character: asStr(obj.character),
    shortName: asStr(obj.shortName),
    displayName: asStr(obj.displayName),
    isOverflow: asBool(obj.isOverflow, false),
    hasTrackMotion: asBool(obj.hasTrackMotion, false),
    boundMotionFile: asStr(obj.boundMotionFile),
    sourceSlotIndex: asNum(obj.sourceSlotIndex, 0),
    placementDirty: asBool(obj.placementDirty, false),
    hasActorBoneOverrides: asBool(obj.hasActorBoneOverrides, false),
    physicsBackend: asStr(obj.physicsBackend),
    offset: {
      x: asNum(offObj.x, 0),
      y: asNum(offObj.y, 0),
      z: asNum(offObj.z, 0),
      yawDegrees: asNum(offObj.yawDegrees, 0),
    },
    facialWeights: {
      overall: asNum(fwObj.overall, 1),
      brow: asNum(fwObj.brow, 1),
      eye: asNum(fwObj.eye, 1),
      mouth: asNum(fwObj.mouth, 1),
    },
  }
}

export function normalizeFormation(raw: unknown): StageFormation {
  if (!raw || typeof raw !== 'object') return cloneDefaultFormation()
  const obj = asObj(raw)
  const rawSlots = Array.isArray(obj.slots) ? obj.slots : []
  const slots = rawSlots.length > 0 ? rawSlots.map(normalizeStageSlot) : cloneDefaultFormation().slots
  const slotCount = Math.max(1, asNum(obj.slotCount, slots.length))
  return {
    active: asBool(obj.active, false),
    available: asBool(obj.available, false),
    verified: asBool(obj.verified, false),
    isGroupSong: asBool(obj.isGroupSong, false),
    trackPositionCount: Math.max(1, asNum(obj.trackPositionCount, 1)),
    visualHandoff: obj.visualHandoff === 1 || obj.visualHandoff === 2 ? obj.visualHandoff : 0,
    hideUnboundPhotographyActors: asBool(obj.hideUnboundPhotographyActors, true),
    slotCount,
    selectedSlotIndex: Math.min(Math.max(0, asNum(obj.selectedSlotIndex, 0)), slotCount - 1),
    revision: asNum(obj.revision, 1),
    actorEpoch: asNum(obj.actorEpoch, 1),
    notice: asStr(obj.notice),
    slots,
  }
}

export function normalizeCameraState(raw: CameraState): CameraState {
  const sObj = asObj(raw.settings)
  const focusMode = asNum(sObj.studioFocusMode, DEFAULT_CAMERA_SETTINGS.studioFocusMode)
  const focusDistance = asNum(sObj.studioFocusDistance, DEFAULT_CAMERA_SETTINGS.studioFocusDistance)
  const settings = syncLegacyTransforms({
    ...DEFAULT_CAMERA_SETTINGS,
    ...raw.settings,
    followSlotIndex: asNum(sObj.followSlotIndex, DEFAULT_CAMERA_SETTINGS.followSlotIndex),
    followPlacementYaw: asBool(sObj.followPlacementYaw, DEFAULT_CAMERA_SETTINGS.followPlacementYaw),
    vmdScaleAroundActor: asBool(sObj.vmdScaleAroundActor, DEFAULT_CAMERA_SETTINGS.vmdScaleAroundActor),
    studioFocusMode: Number.isInteger(focusMode) && focusMode >= 0 && focusMode < STUDIO_FOCUS_MODES.length
      ? focusMode
      : DEFAULT_CAMERA_SETTINGS.studioFocusMode,
    studioFocusDistance: focusDistance >= STUDIO_FOCUS_DISTANCE_MIN && focusDistance <= STUDIO_FOCUS_DISTANCE_MAX
      ? focusDistance
      : DEFAULT_CAMERA_SETTINGS.studioFocusDistance,
  })
  return { ...raw, settings }
}

export function normalizeEditEntryInfo(raw: unknown, fallbackKey: string): EditEntryInfo {
  const obj = asObj(raw)
  const entry = obj.entry && typeof obj.entry === 'object' ? asObj(obj.entry) : obj
  const positions = normalizeLibraryPositions(obj.positions)
  const isGroup = asBool(obj.isGroup, positions.length >= 2)
  const positionCount = asNum(obj.positionCount, isGroup ? Math.max(2, positions.length) : Math.max(1, positions.length))
  return {
    key: asStr(obj.key ?? entry.editKey, fallbackKey),
    title: asStr(obj.title ?? entry.title, fallbackKey),
    subtitle: asStr(obj.subtitle ?? entry.subtitle, ''),
    hasFacial: asBool(obj.hasFacial, false),
    hasCamera: asBool(obj.hasCamera, false),
    hasAudio: asBool(obj.hasAudio, false),
    audioFile: asStr(obj.audioFile, ''),
    hasCover: asBool(obj.hasCover, false),
    isGroup,
    positionCount,
    positions,
    timing: normalizeTiming(obj.timing ?? entry.timing),
  }
}

export function normalizeClockState(raw: unknown): ClockState {
  if (!raw || typeof raw !== 'object') return { ...DEFAULT_CLOCK_STATE }
  const obj = asObj(raw)
  const runMode: ClockRunMode = obj.runMode === 'recording' ? 'recording' : 'realtime'
  const validSrc = (v: unknown, fb: ClockSource): ClockSource =>
    v === 'audio' || v === 'engine_delta' || v === 'fixed_step' || v === 'external' ? v : fb
  const configuredSource = validSrc(obj.configuredSource, DEFAULT_CLOCK_STATE.configuredSource)
  const autoMode = asBool(obj.autoMode, runMode === 'realtime' && configuredSource === 'audio')
  const effectiveSource = validSrc(obj.effectiveSource, runMode === 'recording' ? 'fixed_step' : configuredSource)
  return {
    autoMode,
    runMode,
    configuredSource,
    effectiveSource,
    fpsNumerator: Math.max(1, asNum(obj.fpsNumerator, 60)),
    fpsDenominator: Math.max(1, asNum(obj.fpsDenominator, 1)),
    waitingForRenderComplete: asBool(obj.waitingForRenderComplete, false),
    leaseId: asNum(obj.leaseId, 0),
    leaseOwner: asStr(obj.leaseOwner, ''),
    evaluatedFrameSerial: asNum(obj.evaluatedFrameSerial, 0),
  }
}

export function normalizeAudioEffectState(raw: unknown): AudioEffectState {
  if (!raw || typeof raw !== 'object') {
    return {
      ...DEFAULT_AUDIO_EFFECT_STATE,
      presets: DEFAULT_AUDIO_EFFECT_STATE.presets.map((p) => ({ ...p })),
    }
  }
  const obj = asObj(raw)
  const presetsRaw = Array.isArray(obj.presets) ? obj.presets : []
  const presets = presetsRaw
    .map((item) => {
      const p = asObj(item)
      return {
        id: asStr(p.id),
        name: asStr(p.name),
        category: asStr(p.category, 'eq'),
        description: asStr(p.description),
      }
    })
    .filter((p) => p.id !== '')
  return {
    available: asBool(obj.available, false),
    activeId: asStr(obj.activeId, 'flat') || 'flat',
    presets: presets.length > 0 ? presets : DEFAULT_AUDIO_EFFECT_STATE.presets.map((p) => ({ ...p })),
  }
}
