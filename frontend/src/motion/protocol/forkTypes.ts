import type { Vector3 } from './coreTypes'

export interface ForkFollower {
  slot: number
  actorToken: number
  generation: number
  motionKey: string
  offsetSeconds: number
  position: Vector3
  yaw: number
  physics: string
}

export interface NativeLightingSettings {
  mode: number
  palette: number
  strength: number
  bpm: number
  speed: number
  song_key: string
  native_offset: number
  environment: boolean
  monitor: boolean
  audience: boolean
  custom_count: number
  custom_colors: [number, number, number][]
}

export interface NativeLightingState {
  settings: NativeLightingSettings
  palettes: string[]
  songs: { key: string; title: string; stage: string }[]
  notice: string
  catalogNotice: string
  tempo: { analyzing: boolean; bpm: number; source: string; notice: string }
}

export interface ForkState {
  nativeLighting?: NativeLightingState
  externalStageEnabled?: boolean
  externalStageStatus?: number
  externalStageTime?: number
  externalStageDuration?: number
  externalStagePlaying?: boolean
  externalStageFollow?: boolean
  externalStageActorHeight?: number
  externalStageLocateResult?: number
  externalStageActorAmbient?: boolean
  externalStageActorAmbientStrength?: number
  externalStageGroundOverlay?: boolean
  externalStageContactShadows?: boolean
  externalStageVisibilityFirst?: boolean
  externalStageVisibilitySecond?: boolean
  externalStageShadowSize?: number
  externalStageGrade?: boolean
  externalStageGradeColor?: number
  externalStageGradeStrength?: number
  externalStageSelection?: string
  externalStagePackages?: string[]
  externalStageCues?: StagePropCue[]
  sourcePropTrial?: {
    active: boolean
    frame: number
    cues: { prop: number; place: number; left: boolean; first: number; last: number; current: boolean; applied: boolean }[]
  }
  externalStagePropSamples?: ({ frame: number; position: Vector3; rotation?: Vector3 } | null)[]
  externalStagePropStart?: number
  externalStagePropEnd?: number
  externalStageHeldProp?: number
  externalStageLeftHand?: boolean
  session: number
  owner: number
  epoch: number
  revision: number
  observed: boolean
  viewing: boolean
  paused: boolean
  active: boolean
  available: boolean
  aspect: boolean
  loop: boolean
  loopLead: number
  liveTime: number
  duration: number
  liveNotice: string
  followers: ForkFollower[]
  position: Vector3
  yaw: number
  primaryPhysics: string
  formationNotice: string
  placementReset: boolean
  initializeBones: boolean
  auxMode: number
  wristStatus: number
  armNotice: string
  arms: { token: number; share: number; degrees: number; locked: boolean; bound: boolean; primary: boolean }[]
  props: { key: string; actorToken: number; actor: string; name: string; hidden: boolean; editable: boolean; active: boolean; timeline: boolean; modelId?: number; modelName?: string; moving?: boolean }[]
  propsEditable: boolean
  propsCanScan: boolean
  propsScanning: boolean
  propsNotice: string
  livePostEffects?: {
    paraffinEnabled: boolean
    paraffinAvailable: boolean
    disableDepthOfField: boolean
    manualDepthOfField: boolean
    depthOfFieldUnavailable: boolean
  }
  fixedActorLighting?: boolean
  photographyLighting?: boolean
  photographyLightingAvailable?: boolean
  photographyLightingFollowsStage?: boolean
  photographyFixedActorLighting?: boolean
  actorLightingStyle?: { key: Vector3; fill: Vector3; rim: Vector3; weight: number; keyAngle?: Vector3; rimAngle?: Vector3 }
  actorLightingStrengths?: { key: number; fill: number; rim: number }
  actorLightingLimits?: { key: number; fill: number; rim: number }
  fixedActorLightingNotice?: string
  followYaw: boolean
  liveClock: boolean
  liveClockAvailable: boolean
  liveDiagnostics: boolean
  liveFps: number
  liveStalls: number
  swingReportLoaded: boolean
  liveClockNotice: string
  folders: string[]
  folderNotice: string
}

export type StagePropCue = {
  prop: number
  place: number
  left: boolean
  first: number
  last: number
  position: { x: number; y: number; z: number }
  rotation: Vector3
  anchor?: number
  movement?: number
  bone?: number
  blendFrames?: number
  endPosition?: Vector3
  endRotation?: Vector3
  arcHeight?: number
  hideAfter?: boolean
}
