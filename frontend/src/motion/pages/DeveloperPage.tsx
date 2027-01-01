import * as React from 'react'
import { Button } from '@/components/ui/button'
import { Checkbox } from '@/components/ui/checkbox'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'
import { Separator } from '@/components/ui/separator'
import { Slider } from '@/components/ui/slider'
import { Switch } from '@/components/ui/switch'
import { Tabs, TabsContent, TabsList, TabsTrigger } from '@/components/ui/tabs'
import { gazeModeLabel, stageReplacementLabel, t, type I18nKey } from '../i18n'
import { GAZE_MODES, STAGE_REPLACEMENT_OPTIONS, type RgbColor } from '../protocol'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { DragFloat } from '../components/DragFloat'
import { Vector3Field } from '../components/NumberField'
import { PropertyRow, PropertySection } from '../components/PropertyGroup'
import { PendingBadge } from '../components/Unsupported'

function ColorField({ label, value, disabled, onChange }: {
  label: string
  value: RgbColor
  disabled?: boolean
  onChange: (next: RgbColor) => void
}) {
  const toHex = (rgb: RgbColor) =>
    `#${rgb.map((channel) => Math.round(channel * 255).toString(16).padStart(2, '0')).join('')}`
  const fromHex = (hex: string): RgbColor | null => {
    const match = /^#?([0-9a-f]{6})$/i.exec(hex)
    if (!match) return null
    const raw = match[1]
    return [0, 2, 4].map((offset) => Number.parseInt(raw.slice(offset, offset + 2), 16) / 255) as RgbColor
  }
  return (
    <label className="flex items-center gap-2 text-sm">
      <span className="w-16 shrink-0 text-xs text-muted-foreground">{label}</span>
      <input
        type="color"
        className="size-7 cursor-pointer rounded border"
        disabled={disabled}
        value={toHex(value)}
        onChange={(event) => {
          const next = fromHex(event.target.value)
          if (next) onChange(next)
        }}
      />
    </label>
  )
}

function SoleIkOptions() {
  const lang = useMotionLanguage()
  const { settings, soleIkAvailable, soleIkReady } = useMotionStore((state) => state.experiments)
  const canSet = useMotionStore((state) => state.capabilities.includes('experiments.set'))
  if (!soleIkAvailable) return null
  const { soleIkEnabled, soleIkHorizontal, soleIkVertical } = settings
  return (
    <PropertySection title={t(lang, 'dev.soleIk')}>
      <PropertyRow
        label={t(lang, 'dev.soleIkEnable')}
        description={!soleIkReady ? t(lang, 'dev.soleIkNeedsCalibration') : undefined}
      >
        <Switch
          aria-label={t(lang, 'dev.soleIkEnable')}
          checked={soleIkEnabled}
          disabled={!canSet || (!soleIkEnabled && (!soleIkReady || (!soleIkHorizontal && !soleIkVertical)))}
          onCheckedChange={(checked) => void motionStore.setExperiment({ soleIkEnabled: checked })}
        />
      </PropertyRow>
      <PropertyRow label={t(lang, 'dev.soleIkHorizontal')}>
        <Switch
          aria-label={t(lang, 'dev.soleIkHorizontal')}
          checked={soleIkHorizontal}
          disabled={!canSet}
          onCheckedChange={(checked) => void motionStore.setExperiment({
            soleIkHorizontal: checked,
            soleIkEnabled: soleIkEnabled && (checked || soleIkVertical),
          })}
        />
      </PropertyRow>
      <PropertyRow label={t(lang, 'dev.soleIkVertical')}>
        <Switch
          aria-label={t(lang, 'dev.soleIkVertical')}
          checked={soleIkVertical}
          disabled={!canSet}
          onCheckedChange={(checked) => void motionStore.setExperiment({
            soleIkVertical: checked,
            soleIkEnabled: soleIkEnabled && (checked || soleIkHorizontal),
          })}
        />
      </PropertyRow>
    </PropertySection>
  )
}

function ExperimentsTab() {
  const lang = useMotionLanguage()
  const experiments = useMotionStore((state) => state.experiments)
  const gaze = useMotionStore((state) => state.gaze)
  const capabilities = useMotionStore((state) => state.capabilities)
  const supports = (method: string) => capabilities.includes(method)
  const settings = experiments.settings
  return (
    <PropertySection title={t(lang, 'dev.expTitle')} divided={false} bodyClassName="p-3.5">
      <div className="space-y-4">
        <div className="space-y-2">
          <p className="text-sm font-medium">{t(lang, 'dev.mikuFit')}</p>
          {([
            ['mikuMouthFit', 'dev.mikuMouth'],
            ['mikuEyeFit', 'dev.mikuEye'],
            ['mikuFitAllowUnverified', 'dev.mikuAllowUnverified'],
          ] as ReadonlyArray<[keyof Pick<typeof settings, 'mikuMouthFit' | 'mikuEyeFit' | 'mikuFitAllowUnverified'>, I18nKey]>).map(
            ([key, labelKey]) => (
              <label key={key} className="flex items-center gap-2 text-sm">
                <Checkbox
                  checked={settings[key]}
                  disabled={!supports('experiments.set')}
                  onCheckedChange={(checked) => void motionStore.setExperiment({ [key]: checked === true })}
                />
                {t(lang, labelKey)}
              </label>
            ),
          )}
          <p className="text-xs text-muted-foreground">
            {t(lang, 'dev.mikuStatus', { mouth: experiments.mouthFitStatus, eye: experiments.eyeFitStatus })}
          </p>
          {experiments.fittedFaceLabel && (
            <p className="text-xs text-muted-foreground">
              {t(lang, 'dev.mikuFace', { face: experiments.fittedFaceLabel })}
            </p>
          )}
        </div>
        <Separator />
        <div className="space-y-2">
          <label className="flex items-center gap-2 pt-1 text-sm">
            <Checkbox
              checked={settings.muteNativeSoundEffects}
              disabled={!supports('experiments.set')}
              onCheckedChange={(checked) =>
                void motionStore.setExperiment({ muteNativeSoundEffects: checked === true })
              }
            />
            {t(lang, 'dev.muteSe')}
          </label>
        </div>
        <Separator />
        <div className="space-y-3">
          <div className="flex items-center gap-2">
            <p className="text-sm font-medium">{t(lang, 'dev.gaze')}</p>
            {!supports('gaze.set') && <PendingBadge />}
          </div>
          <div className="flex flex-wrap items-center gap-2">
            <Select
              items={Object.fromEntries(GAZE_MODES.map((_, index) => [String(index), gazeModeLabel(lang, index)]))}
              value={String(gaze.settings.mode)}
              onValueChange={(value) => void motionStore.setGazeSettings({ mode: Number(value) })}
            >
              <SelectTrigger className="h-8 w-80"><SelectValue /></SelectTrigger>
              <SelectContent>
                {GAZE_MODES.map((mode, index) => (
                  <SelectItem key={mode} value={String(index)}>{gazeModeLabel(lang, index)}</SelectItem>
                ))}
              </SelectContent>
            </Select>
            <Button variant="outline" size="sm" onClick={() => motionStore.cycleGazeMode()}>
              {t(lang, 'dev.cycleGaze')}
            </Button>
          </div>
          <label className="flex items-center gap-2 text-sm">
            <Checkbox
              checked={gaze.settings.desktopLookAtEnabled}
              onCheckedChange={(checked) => void motionStore.setGazeSettings({ desktopLookAtEnabled: checked === true })}
            />
            {t(lang, 'dev.desktopLookAt')}
          </label>
          {([
            ['eyeWeight', 'dev.eyeWeight'],
            ['headWeight', 'dev.headWeight'],
            ['bodyWeight', 'dev.bodyWeight'],
          ] as ReadonlyArray<[keyof Pick<typeof gaze.settings, 'eyeWeight' | 'headWeight' | 'bodyWeight'>, I18nKey]>).map(
            ([key, labelKey]) => (
              <div key={key} className="flex items-center gap-3">
                <span className="w-16 text-xs text-muted-foreground">{t(lang, labelKey)}</span>
                <Slider
                  className="max-w-xs flex-1"
                  min={0}
                  max={1}
                  step={0.01}
                  value={[gaze.settings[key]]}
                  onValueChange={([next]) => void motionStore.setGazeSettings({ [key]: next })}
                />
                <span className="w-10 text-xs tabular-nums">{gaze.settings[key].toFixed(2)}</span>
              </div>
            ),
          )}
          <p className="text-xs text-muted-foreground">
            {gaze.runtimeAvailable ? t(lang, 'dev.runtimeConnected') : t(lang, 'dev.runtimeDisconnected')}
            {gaze.notice ? `；${gaze.notice}` : ''}
          </p>
        </div>
      </div>
    </PropertySection>
  )
}

function TelemetryTab() {
  const lang = useMotionLanguage()
  const telemetry = useMotionStore((state) => state.telemetry)
  const begin = useMotionStore((state) => state.probeScrubBegin)
  const update = useMotionStore((state) => state.probeScrubUpdate)
  const end = useMotionStore((state) => state.probeScrubEnd)
  React.useEffect(() => {
    void motionStore.refreshTelemetry()
    const timer = setInterval(() => void motionStore.refreshTelemetry(), 1000)
    return () => clearInterval(timer)
  }, [])
  return (
    <PropertySection title={t(lang, 'dev.telemetryTitle')} divided={false} bodyClassName="p-3.5">
      {!telemetry ? (
        <p className="text-sm text-muted-foreground">{t(lang, 'dev.telemetryUnavailable')}</p>
      ) : (
        <div className="space-y-2 text-sm" data-testid="telemetry-tab">
          <p className="text-muted-foreground">{telemetry.statusLine}</p>
          <p>
            {t(lang, 'dev.telemetryPlayer', {
              state: telemetry.player.stateName,
              time: telemetry.player.time.toFixed(3),
              dur: telemetry.player.duration.toFixed(3),
              frames: telemetry.player.totalFrames,
              fps: telemetry.player.fps,
            })}
          </p>
          <p>
            {t(lang, 'dev.telemetryBone', {
              count: telemetry.player.boneCount,
              file: telemetry.player.loadedMotionFile || t(lang, 'camera.trackNo'),
            })}
          </p>
          <p>
            {t(lang, 'dev.telemetryActor', {
              label: telemetry.actor.actorLabel,
              bound: telemetry.actor.boundBoneCount,
              total: telemetry.actor.totalBoneCount,
            })}
          </p>
          <p className="font-mono text-xs text-muted-foreground">Scrub: begin={begin} update={update} end={end}</p>
        </div>
      )}
    </PropertySection>
  )
}

function SoleTab() {
  const lang = useMotionLanguage()
  const sole = useMotionStore((state) => state.sole)
  const draft = useMotionStore((state) => state.soleDraft)
  const span = useMotionStore((state) => state.solePlotSpanM)
  const capabilities = useMotionStore((state) => state.capabilities)
  const supports = (method: string) => capabilities.includes(method)
  React.useEffect(() => {
    motionStore.startSolePolling()
    return () => motionStore.stopSolePolling()
  }, [])
  return (
    <PropertySection title={t(lang, 'dev.soleTitle')} divided={false} bodyClassName="p-3.5">
      <div className="space-y-3" data-testid="sole-tab">
        <div className="flex flex-wrap gap-3">
          {([
            ['enabled', 'dev.soleEnabled'],
            ['useBootProxy', 'dev.soleBootProxy'],
            ['planeCalibrated', 'dev.solePlaneCal'],
            ['shoeCalibrated', 'dev.soleShoeCal'],
          ] as ReadonlyArray<[keyof Pick<typeof draft, 'enabled' | 'useBootProxy' | 'planeCalibrated' | 'shoeCalibrated'>, I18nKey]>).map(
            ([key, labelKey]) => (
              <label key={key} className="flex items-center gap-2 text-sm">
                <Checkbox
                  checked={draft[key]}
                  onCheckedChange={(checked) => motionStore.patchSoleDraft({ [key]: checked === true })}
                />
                {t(lang, labelKey)}
              </label>
            ),
          )}
          <Button variant="outline" size="sm" onClick={() => motionStore.useSoleManualFallback()}>
            {t(lang, 'dev.soleManual')}
          </Button>
        </div>
        <Vector3Field
          labelPrefix={t(lang, 'dev.soleNormalPrefix')}
          value={draft.planeNormal}
          min={-1}
          max={1}
          step={0.01}
          onChange={(next) => motionStore.patchSoleDraft({ planeNormal: next })}
          onCommit={(next) => motionStore.patchSoleDraft({ planeNormal: next })}
        />
        <div className="grid gap-2 sm:grid-cols-2">
          <div className="space-y-1">
            <Label className="text-xs">{t(lang, 'dev.soleDistLabel')}</Label>
            <DragFloat
              ariaLabel={t(lang, 'dev.soleDistAria')}
              className="w-full"
              inputClassName="h-8 w-full text-xs"
              value={draft.planeOffsetM}
              min={-10000}
              max={10000}
              step={0.001}
              decimals={4}
              unit="m"
              onChange={(planeOffsetM) => motionStore.patchSoleDraft({ planeOffsetM })}
              onCommit={(planeOffsetM) => motionStore.patchSoleDraft({ planeOffsetM })}
            />
          </div>
          <div className="space-y-1">
            <Label className="text-xs">{t(lang, 'dev.soleBandLabel')}</Label>
            <DragFloat
              ariaLabel={t(lang, 'dev.soleBandAria')}
              className="w-full"
              inputClassName="h-8 w-full text-xs"
              value={draft.displayBandM}
              min={0}
              max={0.05}
              step={0.0001}
              decimals={4}
              unit="m"
              onChange={(displayBandM) => motionStore.patchSoleDraft({ displayBandM })}
              onCommit={(displayBandM) => motionStore.patchSoleDraft({ displayBandM })}
            />
          </div>
        </div>
        <div className="flex gap-2">
          <Button variant="outline" size="sm" onClick={() => motionStore.normalizeSolePlaneNormal()}>
            {t(lang, 'dev.soleNormalize')}
          </Button>
          <Button variant="outline" size="sm" onClick={() => motionStore.setSoleHorizontalPlane()}>
            {t(lang, 'dev.soleHorizontal')}
          </Button>
        </div>
        {[0, 1].map((side) => (
          <div key={side} className="space-y-1">
            <p className="text-xs font-medium">{side === 0 ? t(lang, 'dev.soleLeftPoints') : t(lang, 'dev.soleRightPoints')}</p>
            {draft.points[side].map((point, index) => (
              <Vector3Field
                key={index}
                labelPrefix={t(lang, 'dev.solePointPrefix', { idx: index + 1 })}
                value={point}
                min={-10}
                max={10}
                step={0.001}
                onChange={(next) => motionStore.patchSoleDraftPoint(side, index, next)}
                onCommit={(next) => motionStore.patchSoleDraftPoint(side, index, next)}
              />
            ))}
          </div>
        ))}
        <div className="flex flex-wrap gap-2">
          <Button size="sm" disabled={!supports('sole.set')} onClick={() => void motionStore.applySoleSettings()}>
            {t(lang, 'app.apply')}
          </Button>
          <Button variant="outline" size="sm" onClick={() => motionStore.reloadSoleDraft()}>
            {t(lang, 'dev.soleReadApplied')}
          </Button>
          <Button variant="outline" size="sm" disabled={!supports('sole.save')} onClick={() => void motionStore.saveSoleSettings()}>
            {t(lang, 'app.save')}
          </Button>
          <Button variant="outline" size="sm" disabled={!supports('sole.load')} onClick={() => void motionStore.loadSoleSettings()}>
            {t(lang, 'app.load')}
          </Button>
        </div>
        <div className="space-y-1">
          <Label className="text-xs">{t(lang, 'dev.soleSpan')}</Label>
          <Slider min={0.2} max={3} step={0.1} value={[span]} onValueChange={([next]) => motionStore.setSolePlotSpan(next)} />
        </div>
        <p className="text-xs text-muted-foreground">{sole.notice}</p>
      </div>
    </PropertySection>
  )
}

function SolePitchTab() {
  const lang = useMotionLanguage()
  const state = useMotionStore((state) => state.solePitch)
  React.useEffect(() => {
    motionStore.startSolePitchPolling()
    return () => motionStore.stopSolePitchPolling()
  }, [])
  return (
    <PropertySection title={t(lang, 'dev.pitchTitle')} divided={false} bodyClassName="p-3.5">
      <div className="space-y-3" data-testid="sole-pitch-tab">
        <div className="flex flex-wrap gap-4">
          <label className="flex items-center gap-2 text-sm">
            <Switch checked={state.settings.enabled} onCheckedChange={(checked) => void motionStore.setSolePitchSettings({ enabled: checked })} />
            {t(lang, 'dev.pitchEnable')}
          </label>
          <label className="flex items-center gap-2 text-sm">
            <Checkbox checked={state.settings.useMeshEnvelope} onCheckedChange={(checked) => void motionStore.setSolePitchSettings({ useMeshEnvelope: checked === true })} />
            {t(lang, 'dev.pitchEnvelope')}
          </label>
        </div>
        <div className="flex items-center gap-3">
          <span className="w-20 text-xs text-muted-foreground">{t(lang, 'dev.pitchMax')}</span>
          <Slider className="max-w-xs flex-1" min={0} max={35} step={0.5}
            value={[state.settings.maxPitchDegrees]}
            onValueChange={([next]) => void motionStore.setSolePitchSettings({ maxPitchDegrees: next })} />
          <span className="w-12 text-xs tabular-nums">{state.settings.maxPitchDegrees}°</span>
        </div>
        {state.feet.map((foot, index) => (
          <p key={index} className="text-xs text-muted-foreground">
            {t(lang, 'dev.pitchRow', {
              side: index === 0 ? t(lang, 'dev.sideLeft') : t(lang, 'dev.sideRight'),
              status: foot.status,
              pitch: foot.solution.pitchDegrees.toFixed(1),
              pen: foot.solution.beforePenetrationM.toFixed(4),
            })}
          </p>
        ))}
        <p className="text-xs text-muted-foreground">{state.notice}</p>
      </div>
    </PropertySection>
  )
}

export function StageReplacementTab() {
  const lang = useMotionLanguage()
  const stage = useMotionStore((state) => state.stage)
  const notice = useMotionStore((state) => state.stageLoadNotice)
  return (
    <div className="space-y-2" data-testid="stage-replacement-tab">
      <Select
        items={Object.fromEntries(STAGE_REPLACEMENT_OPTIONS.map((option) => [option.key || 'native', stageReplacementLabel(lang, option.key)]))}
        value={stage.settings.loadReplacementKey || 'native'}
        onValueChange={(value) => void motionStore.setStageLoadReplacement(value === 'native' ? '' : value)}
      >
        <SelectTrigger className="h-8 w-80"><SelectValue /></SelectTrigger>
        <SelectContent>
          {STAGE_REPLACEMENT_OPTIONS.map((option) => (
            <SelectItem key={option.key || 'native'} value={option.key || 'native'}>
              {stageReplacementLabel(lang, option.key)}
            </SelectItem>
          ))}
        </SelectContent>
      </Select>
      {notice && <p className="text-sm text-muted-foreground">{notice}</p>}
    </div>
  )
}

export function StudioTab() {
  const lang = useMotionLanguage()
  const studio = useMotionStore((state) => state.studio)
  const draft = useMotionStore((state) => state.studioDraft)
  const videoPath = useMotionStore((state) => state.studioVideoPath)
  const busy = useMotionStore((state) => state.dialogBusy)
  const capabilities = useMotionStore((state) => state.capabilities)
  const supports = (method: string) => capabilities.includes(method)
  const lighting = draft.lighting
  const video = draft.video
  return (
    <div className="space-y-4" data-testid="studio-tab">
      <div className="space-y-3">
        <div className="flex items-center gap-4">
          <label className="flex items-center gap-2 text-sm">
            <Switch checked={lighting.enabled} onCheckedChange={(checked) => motionStore.patchStudioLighting({ enabled: checked })} />
            {t(lang, 'dev.studioLightingEnable')}
          </label>
          <label className="flex items-center gap-2 text-sm">
            <Switch checked={lighting.actorStyle} onCheckedChange={(checked) => motionStore.patchStudioLighting({ actorStyle: checked })} />
            {t(lang, 'dev.studioActorStyle')}
          </label>
        </div>
        <div className="flex flex-wrap gap-3">
          <ColorField label={t(lang, 'dev.studioKeyColor')} value={lighting.keyColor} onChange={(next) => motionStore.patchStudioLighting({ keyColor: next })} />
          <ColorField label={t(lang, 'dev.studioFillColor')} value={lighting.fillColor} onChange={(next) => motionStore.patchStudioLighting({ fillColor: next })} />
          <ColorField label={t(lang, 'dev.studioRimColor')} value={lighting.rimColor} onChange={(next) => motionStore.patchStudioLighting({ rimColor: next })} />
          <ColorField label={t(lang, 'dev.studioDecalTint')} value={lighting.decalTint} onChange={(next) => motionStore.patchStudioLighting({ decalTint: next })} />
        </div>
        <div className="grid gap-3 sm:grid-cols-3">
          {([
            ['keyIntensity', 'dev.studioKeyInt', 0, 8],
            ['fillIntensity', 'dev.studioFillInt', 0, 8],
            ['rimIntensity', 'dev.studioRimInt', 0, 8],
            ['actorIntensity', 'dev.studioActorInt', 0, 4],
            ['rimPower', 'dev.studioRimPower', 0, 8],
            ['decalIntensityScale', 'dev.studioDecalScale', 0, 10],
          ] as const).map(([key, labelKey, min, max]) => (
            <div key={key} className="space-y-1">
              <Label className="text-xs">{t(lang, labelKey)}</Label>
              <Slider min={min} max={max} step={0.05} value={[lighting[key]]}
                onValueChange={([next]) => motionStore.patchStudioLighting({ [key]: next })} />
            </div>
          ))}
        </div>
        <div className="flex flex-wrap gap-2">
          <Button size="sm" disabled={!supports('studio.set')} onClick={() => void motionStore.applyStudioLighting()}>
            {t(lang, 'dev.studioApplyLight')}
          </Button>
          <Button variant="outline" size="sm" disabled={!supports('studio.set')} onClick={() => void motionStore.disableStudioLighting()}>
            {t(lang, 'dev.studioDisableLight')}
          </Button>
        </div>
        {studio.lightingNotice && <p className="text-sm text-muted-foreground">{studio.lightingNotice}</p>}
      </div>
      <Separator />
      <div className="space-y-3">
        <div className="flex flex-wrap items-center gap-4">
          <label className="flex items-center gap-2 text-sm">
            <Switch checked={video.enabled} onCheckedChange={(checked) => motionStore.patchStudioVideo({ enabled: checked })} />
            {t(lang, 'dev.studioVideoEnable')}
          </label>
          <label className="flex items-center gap-2 text-sm">
            <Switch checked={video.paused} onCheckedChange={(checked) => motionStore.patchStudioVideo({ paused: checked })} />
            {t(lang, 'dev.studioVideoPause')}
          </label>
          <label className="flex items-center gap-2 text-sm">
            <Switch checked={video.loop} onCheckedChange={(checked) => motionStore.patchStudioVideo({ loop: checked })} />
            {t(lang, 'dev.studioVideoLoop')}
          </label>
        </div>
        <div className="flex gap-2">
          <Input className="h-8 flex-1" placeholder={t(lang, 'dev.studioVideoPath')} value={videoPath}
            onChange={(event) => motionStore.setStudioVideoPath(event.target.value)} />
          <Button variant="outline" size="sm" disabled={busy || !supports('dialog.pickFile')} onClick={() => void motionStore.browseFiles('video')}>
            {t(lang, 'app.browse')}
          </Button>
        </div>
        <div className="grid gap-3 sm:grid-cols-2">
          {([
            ['distance', 'dev.studioDist', 0.25, 100],
            ['width', 'dev.studioWidth', 0.1, 100],
            ['offsetX', 'dev.studioOffX', -50, 50],
            ['offsetY', 'dev.studioOffY', -50, 50],
          ] as const).map(([key, labelKey, min, max]) => (
            <div key={key} className="space-y-1">
              <Label className="text-xs">{t(lang, labelKey)}</Label>
              <Slider min={min} max={max} step={0.01} value={[video[key]]}
                onValueChange={([next]) => motionStore.patchStudioVideo({ [key]: next })} />
            </div>
          ))}
        </div>
        {motionStore.studioVideoError() && <p className="text-sm text-destructive">{motionStore.studioVideoError()}</p>}
        <div className="flex flex-wrap gap-2">
          <Button size="sm" disabled={!supports('studio.set') || !!motionStore.studioVideoError()} onClick={() => void motionStore.applyStudioVideo()}>
            {t(lang, 'dev.studioApplyVideo')}
          </Button>
          <Button variant="outline" size="sm" disabled={!supports('studio.set')} onClick={() => void motionStore.disableStudioVideo()}>
            {t(lang, 'dev.studioDisableVideo')}
          </Button>
          <Button variant="outline" size="sm" disabled={!supports('studio.reset')} onClick={() => void motionStore.resetStudioSettings()}>
            {t(lang, 'app.resetDefault')}
          </Button>
        </div>
        {studio.videoNotice && <p className="text-sm text-muted-foreground">{studio.videoNotice}</p>}
      </div>
    </div>
  )
}

export function DeveloperPage() {
  const lang = useMotionLanguage()
  const sleeveCorrection = useMotionStore((state) => state.experiments.settings.sleeveCorrection)
  const sleeveCorrectionAvailable = useMotionStore((state) => state.experiments.sleeveCorrectionAvailable)
  const canSetExperiments = useMotionStore((state) => state.capabilities.includes('experiments.set'))
  return (
    <div className="mx-auto max-w-5xl space-y-4" data-testid="developer-page">
      <h1 className="text-title font-semibold tracking-tight text-foreground">{t(lang, 'dev.title')}</h1>
      <PropertySection>
        <PropertyRow
          label={t(lang, 'dev.sleeveCorrection')}
          htmlFor="sleeve-correction"
          description={sleeveCorrectionAvailable === false ? t(lang, 'dev.sleeveCorrectionUnavailable') : undefined}
        >
          <Switch
            id="sleeve-correction"
            checked={sleeveCorrection}
            disabled={!canSetExperiments || sleeveCorrectionAvailable === undefined}
            onCheckedChange={(checked) => void motionStore.setExperiment({ sleeveCorrection: checked })}
          />
        </PropertyRow>
      </PropertySection>
      <Tabs defaultValue="motion" className="space-y-3">
        <TabsList className="h-auto flex-wrap">
          <TabsTrigger value="motion">{t(lang, 'dev.tab.motion')}</TabsTrigger>
          <TabsTrigger value="telemetry">{t(lang, 'dev.tab.telemetry')}</TabsTrigger>
          <TabsTrigger value="sole">{t(lang, 'dev.tab.sole')}</TabsTrigger>
          <TabsTrigger value="pitch">{t(lang, 'dev.tab.pitch')}</TabsTrigger>
          <TabsTrigger value="replacement">{t(lang, 'dev.tab.replacement')}</TabsTrigger>
          <TabsTrigger value="studio">{t(lang, 'dev.tab.studio')}</TabsTrigger>
        </TabsList>
        <TabsContent value="motion" className="mt-3"><ExperimentsTab /></TabsContent>
        <TabsContent value="telemetry" className="mt-3"><TelemetryTab /></TabsContent>
        <TabsContent value="sole" className="mt-3 space-y-3">
          <SoleIkOptions />
          <SoleTab />
        </TabsContent>
        <TabsContent value="pitch" className="mt-3"><SolePitchTab /></TabsContent>
        <TabsContent value="replacement" className="mt-3">
          <PropertySection title={t(lang, 'dev.tab.replacement')} divided={false} bodyClassName="p-3.5">
            <StageReplacementTab />
          </PropertySection>
        </TabsContent>
        <TabsContent value="studio" className="mt-3">
          <PropertySection title={t(lang, 'dev.studioFullTitle')} divided={false} bodyClassName="p-3.5">
            <StudioTab />
          </PropertySection>
        </TabsContent>
      </Tabs>
    </div>
  )
}
