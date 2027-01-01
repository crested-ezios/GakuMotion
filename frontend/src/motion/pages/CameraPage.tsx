import {
  RiCompass3Fill,
  RiEyeFill,
  RiGamepadFill,
  RiRestartFill,
  RiSave3Fill,
  RiVideoFill,
  type RemixiconComponentType,
} from '@remixicon/react'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Checkbox } from '@/components/ui/checkbox'
import { Label } from '@/components/ui/label'
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'
import { Slider } from '@/components/ui/slider'
import { cn } from '@/lib/utils'
import { cameraModeLabel, followTargetLabel, t } from '../i18n'
import { CAMERA_FOLLOW_TARGETS, type CameraSettings, type CameraTransform } from '../protocol'
import { cameraControlModeIndex, setCameraControlMode, upgradePerModeTransforms } from '../cameraMode'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { Vector3Field } from '../components/NumberField'
import { PropertyRow, PropertySection } from '../components/PropertyGroup'
import { PerformanceControls } from '../components/PerformanceControls'
import { PendingBadge } from '../components/Unsupported'

const MODE_OPTIONS: Array<{
  index: number
  icon: RemixiconComponentType
}> = [
  { index: 0, icon: RiGamepadFill },
  { index: 1, icon: RiVideoFill },
  { index: 2, icon: RiCompass3Fill },
  { index: 3, icon: RiEyeFill },
]

function activeTransformKey(selection: number): keyof Pick<CameraSettings, 'transformTrack' | 'transformFollowMove' | 'transformLookAt'> {
  if (selection === 1) return 'transformTrack'
  if (selection === 2) return 'transformFollowMove'
  return 'transformLookAt'
}

export function CameraPage() {
  const lang = useMotionLanguage()
  const camera = useMotionStore((state) => state.camera)
  const draft = useMotionStore((state) => state.cameraDraft)
  const pending = useMotionStore((state) => state.cameraPending)
  const formationSlotCount = useMotionStore((state) => state.formation.slotCount)
  const actorCount = useMotionStore((state) => state.actors.actors.length)
  const supported = useMotionStore((state) => state.capabilities.includes('camera.set'))
  const hasEffects = useMotionStore(s => s.capabilities.includes('performance.get') && s.capabilities.includes('performance.control'))
  const saveSupported = useMotionStore((state) => state.capabilities.includes('camera.save'))
  const slotCount = Math.max(formationSlotCount, actorCount)

  const selection = cameraControlModeIndex(draft)
  const userMode = selection - 1
  const transformKey = activeTransformKey(selection)
  const activeTransform: CameraTransform = draft[transformKey]

  const patch = (next: Partial<CameraSettings>) => {
    if (!supported) return
    motionStore.patchCameraDraft(next)
  }

  const selectMode = (modeIdx: number) => {
    const next = setCameraControlMode(upgradePerModeTransforms(draft), modeIdx)
    patch(next)
  }

  const patchTransform = (next: CameraTransform) => {
    const upgraded = upgradePerModeTransforms(draft)
    const merged: CameraSettings = { ...upgraded, [transformKey]: next }
    if (selection === 1) merged.vmdOffset = { ...next.position }
    else merged.followOffset = { ...next.position }
    patch(merged)
  }

  const resetTransform = () => {
    const defaults: Record<number, CameraTransform> = {
      1: { position: { x: 0, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 } },
      2: { position: { x: 0, y: 0.6, z: 3 }, rotation: { x: 0, y: 0, z: 0 } },
      3: { position: { x: 0, y: 0.6, z: 3 }, rotation: { x: 0, y: 0, z: 0 } },
    }
    patchTransform(defaults[selection] ?? defaults[1])
  }

  const disabled = !supported

  return (
    <div className="mx-auto max-w-5xl space-y-4" data-gm-group="camera" data-testid="camera-page">
      <h1 className="text-title font-semibold tracking-tight text-foreground">{t(lang, 'camera.title')}</h1>

      {/* Camera Mode & Status */}
      <PropertySection moduleId="mode"
        title={t(lang, 'camera.modeTitle')}
        badge={
          !supported ? (
            <PendingBadge />
          ) : pending ? (
            <Badge variant="outline" className="rounded-[4px] border-primary/35 bg-primary/10 text-primary">
              {t(lang, 'camera.applying')}
            </Badge>
          ) : undefined
        }
      >
        <div className="grid grid-cols-2 divide-y divide-border/60 sm:grid-cols-4 sm:divide-x sm:divide-y-0">
          {MODE_OPTIONS.map((item) => {
            const Icon = item.icon
            const active = selection === item.index
            return (
              <button
                key={item.index}
                type="button"
                aria-pressed={active}
                disabled={disabled}
                onClick={() => selectMode(item.index)}
                className={cn(
                  'relative flex items-center justify-between gap-2 px-3.5 py-2.5 text-left transition-colors disabled:pointer-events-none disabled:opacity-50',
                  active ? 'bg-primary/[0.08]' : 'hover:bg-accent/45',
                )}
              >
                {active && <span aria-hidden="true" className="absolute inset-x-0 top-0 h-[2px] bg-primary" />}
                <span className={cn('text-base font-semibold', active ? 'text-primary' : 'text-foreground')}>
                  {cameraModeLabel(lang, item.index)}
                </span>
                <Icon className={cn('size-4 shrink-0', active ? 'text-primary' : 'text-muted-foreground')} />
              </button>
            )
          })}
        </div>

        <div className="flex flex-wrap items-center gap-3 bg-muted/35 px-3.5 py-2 text-xs text-muted-foreground">
          <span>
            {t(lang, 'camera.ownedPrefix')}{camera.owned ? t(lang, 'camera.ownedYes') : t(lang, 'camera.ownedNo')} | {t(lang, 'camera.trackPrefix')}{camera.hasTrack ? t(lang, 'camera.trackYes') : t(lang, 'camera.trackNo')}
          </span>
          {!camera.available && <span className="text-warning">{t(lang, 'camera.unavailable')}</span>}
          {camera.error && <span className="text-destructive">{t(lang, 'camera.trackError', { error: camera.error })}</span>}
          {camera.followTargetError && (
            <span className="text-destructive">{t(lang, 'camera.followTargetError', { error: camera.followTargetError })}</span>
          )}
          {userMode === 0 && !camera.hasTrack && (
            <span className="text-warning">{t(lang, 'camera.noTrackVmdHint')}</span>
          )}
        </div>

        {hasEffects && <PerformanceControls cameraOnly />}
        <div className="divide-y divide-border/60 border-t border-border/60">
        {userMode === 0 && (
          <div className="flex items-center justify-between gap-3 px-3.5 py-2.5">
            <Label htmlFor="camera-follow-actor" className="cursor-pointer text-sm font-medium">
              {t(lang, 'camera.followActor')}
            </Label>
            <Checkbox
              id="camera-follow-actor"
              checked={draft.followActor}
              disabled={disabled || !draft.enabled}
              onCheckedChange={(checked) => patch({ followActor: checked === true })}
            />
          </div>
        )}

        <div className="space-y-2.5 px-3.5 py-3">
          <div className="flex items-center justify-between gap-3">
            <Label htmlFor="camera-limit-scene" className="cursor-pointer text-sm font-medium">
              {t(lang, 'camera.limitToScene')}
            </Label>
            <Checkbox
              id="camera-limit-scene"
              checked={draft.limitToScene}
              disabled={disabled || !draft.enabled}
              onCheckedChange={(checked) => patch({ limitToScene: checked === true })}
            />
          </div>
          {draft.limitToScene && (
            <div className="space-y-2 pt-1">
              <Label className="block text-xs text-muted-foreground">{t(lang, 'camera.boundsMin')}</Label>
              <Vector3Field
                labelPrefix={t(lang, 'camera.boundsMin')}
                value={draft.boundsMin}
                min={-50}
                max={50}
                step={0.1}
                decimals={1}
                disabled={disabled || !draft.enabled}
                onChange={(boundsMin) => patch({ boundsMin })}
                onCommit={(boundsMin) => patch({ boundsMin })}
              />
              <Label className="block text-xs text-muted-foreground">{t(lang, 'camera.boundsMax')}</Label>
              <Vector3Field
                labelPrefix={t(lang, 'camera.boundsMax')}
                value={draft.boundsMax}
                min={-50}
                max={50}
                step={0.1}
                decimals={1}
                disabled={disabled || !draft.enabled}
                onChange={(boundsMax) => patch({ boundsMax })}
                onCommit={(boundsMax) => patch({ boundsMax })}
              />
            </div>
          )}
        </div>
        {(userMode === 1 || userMode === 2 || draft.followActor) && (
          <div className="space-y-2 px-3.5 py-3">
            <div className="flex flex-wrap items-center justify-between gap-2">
              <h4 className="text-sm font-medium">{t(lang, 'camera.followFactorTitle')}</h4>
              <Button
                variant="outline"
                size="sm"
                className="h-7 px-2 text-xs"
                disabled={disabled || !draft.enabled}
                onClick={() => patch({ followFactor: { x: 1, y: 1, z: 1 } })}
              >
                {t(lang, 'camera.resetFollowFactor')}
              </Button>
            </div>
            <Vector3Field
              labelPrefix={t(lang, 'camera.followFactorPrefix')}
              value={draft.followFactor}
              min={0}
              max={1}
              step={0.01}
              disabled={disabled || !draft.enabled}
              onChange={(followFactor) => patch({ followFactor })}
              onCommit={(followFactor) => patch({ followFactor })}
            />
          </div>
        )}

        {(userMode === 1 || userMode === 2) && (
          <div className="space-y-3 px-3.5 py-3">
            <h4 className="text-sm font-medium">{t(lang, 'camera.targetOffsetTitle')}</h4>
            <Vector3Field
              labelPrefix={t(lang, 'camera.targetOffsetPrefix')}
              value={draft.targetOffset}
              min={-5}
              max={5}
              step={0.01}
              disabled={disabled || !draft.enabled}
              onChange={(targetOffset) => patch({ targetOffset })}
              onCommit={(targetOffset) => patch({ targetOffset })}
            />
            <div className="flex items-center gap-3 pt-1">
              <span className="w-20 shrink-0 text-xs font-medium text-muted-foreground">{t(lang, 'camera.fovLabel')}</span>
              <Slider
                aria-label={t(lang, 'camera.fovLabel')}
                className="max-w-xs flex-1"
                min={15}
                max={90}
                step={0.5}
                disabled={disabled || !draft.enabled}
                value={[draft.followFov]}
                onValueChange={([value]) => patch({ followFov: value })}
              />
              <span className="text-xs font-semibold tabular-nums text-primary">
                {draft.followFov.toFixed(1)}°
              </span>
            </div>
          </div>
        )}

        </div>
      </PropertySection>

      {draft.enabled && (
        <div className="gm-module-pair grid items-start gap-4 lg:grid-cols-2">
          {/* Position & Rotation Offset */}
          <PropertySection moduleId="transform"
            title={t(lang, 'camera.transformTitle')}
            actions={
              <Button variant="outline" size="sm" className="h-7 px-2 text-xs" disabled={disabled} onClick={resetTransform}>
                <RiRestartFill className="size-3.5" />
                {t(lang, 'camera.resetTransform')}
              </Button>
            }
          >
            {userMode === 0 && (
              <div className="space-y-2.5 px-3.5 py-2.5">
                <div className="flex items-center justify-between gap-3">
                  <Label htmlFor="camera-vmd-scale-around-actor" className="cursor-pointer text-sm font-medium">
                    {t(lang, 'camera.vmdScaleAroundActor')}
                  </Label>
                  <Checkbox
                    id="camera-vmd-scale-around-actor"
                    checked={draft.vmdScaleAroundActor}
                    disabled={disabled}
                    onCheckedChange={(checked) => patch({ vmdScaleAroundActor: checked === true })}
                  />
                </div>
                <div className="flex items-center justify-between text-xs">
                  <span className="font-medium text-foreground">{t(lang, 'camera.vmdRange')}</span>
                  <span className="font-semibold tabular-nums text-primary">
                    {t(lang, 'camera.vmdRangeUnit', { val: draft.vmdRangeScale.toFixed(2) })}
                  </span>
                </div>
                <Slider
                  aria-label={t(lang, 'camera.vmdRange')}
                  min={0.3}
                  max={1}
                  step={0.01}
                  disabled={disabled}
                  value={[draft.vmdRangeScale]}
                  onValueChange={([value]) => patch({ vmdRangeScale: value })}
                />
              </div>
            )}

            <div className="space-y-1.5 px-3.5 py-2.5">
              <div className="flex flex-wrap items-center justify-between gap-2">
                <Label className="text-xs text-muted-foreground">{t(lang, 'camera.posLabel')}</Label>
                <Button
                  size="sm"
                  className="h-7 px-2 text-xs"
                  variant={draft.followPlacementYaw ? 'default' : 'outline'}
                  aria-pressed={draft.followPlacementYaw}
                  disabled={disabled}
                  onClick={() => patch({ followPlacementYaw: !draft.followPlacementYaw })}
                >
                  <RiCompass3Fill aria-hidden="true" className="size-3.5" />
                  {t(lang, 'camera.followPlacementYaw')}
                </Button>
              </div>
              <Vector3Field
                labelPrefix={t(lang, 'camera.posPrefix')}
                value={activeTransform.position}
                min={-50}
                max={50}
                step={0.01}
                disabled={disabled}
                onChange={(position) => patchTransform({ ...activeTransform, position })}
                onCommit={(position) => patchTransform({ ...activeTransform, position })}
              />
            </div>

            <div className="space-y-1.5 px-3.5 py-2.5">
              <Label className="text-xs text-muted-foreground">{t(lang, 'camera.rotLabel')}</Label>
              <Vector3Field
                labelPrefix={t(lang, 'camera.rotPrefix')}
                value={activeTransform.rotation}
                min={-180}
                max={180}
                step={0.5}
                decimals={1}
                disabled={disabled}
                onChange={(rotation) => patchTransform({ ...activeTransform, rotation })}
                onCommit={(rotation) => patchTransform({ ...activeTransform, rotation })}
              />
            </div>
          </PropertySection>

          {/* Follow target & rate */}
          {(userMode === 1 || userMode === 2 || draft.followActor) && (
            <PropertySection moduleId="follow"
              title={t(lang, 'camera.followRateTitle')}
              actions={
                <Button
                  variant="outline"
                  size="sm"
                  className="h-7 px-2 text-xs"
                  disabled={disabled}
                  onClick={() => patch({ followRate: { x: 0.1, y: 0.1, z: 0.1 } })}
                >
                  <RiRestartFill className="size-3.5" />
                  {t(lang, 'camera.resetFollowRate')}
                </Button>
              }
            >
              {draft.mode === 2 && (
                <>
                  <PropertyRow label={t(lang, 'camera.followSlot')}>
                    <Select
                      items={{
                        '-1': t(lang, 'camera.followSlotAll'),
                        ...Object.fromEntries(
                          Array.from(
                            { length: Math.max(slotCount, (draft.followSlotIndex ?? -1) + 1) },
                            (_, idx) => [String(idx), t(lang, 'import.slotName', { slot: idx + 1 })],
                          ),
                        ),
                      }}
                      value={String(draft.followSlotIndex ?? -1)}
                      disabled={disabled}
                      onValueChange={(value) => patch({ followSlotIndex: Number(value) })}
                    >
                      <SelectTrigger className="h-8 w-[140px] text-xs" aria-label={t(lang, 'camera.followSlot')}>
                        <SelectValue />
                      </SelectTrigger>
                      <SelectContent>
                        <SelectItem value="-1">{t(lang, 'camera.followSlotAll')}</SelectItem>
                        {Array.from({ length: slotCount }, (_, idx) => (
                          <SelectItem key={idx} value={String(idx)}>
                            {t(lang, 'import.slotName', { slot: idx + 1 })}
                          </SelectItem>
                        ))}
                        {(draft.followSlotIndex ?? -1) >= slotCount && (
                          <SelectItem value={String(draft.followSlotIndex)}>
                            {t(lang, 'import.slotName', { slot: (draft.followSlotIndex ?? 0) + 1 })}
                          </SelectItem>
                        )}
                      </SelectContent>
                    </Select>
                  </PropertyRow>
                  <PropertyRow label={t(lang, 'camera.followTarget')}>
                    <Select
                      items={Object.fromEntries(
                        CAMERA_FOLLOW_TARGETS.map((_, index) => [String(index), followTargetLabel(lang, index)]),
                      )}
                      value={String(draft.followTarget)}
                      disabled={disabled}
                      onValueChange={(value) => patch({ followTarget: Number(value) })}
                    >
                      <SelectTrigger className="h-8 w-[140px] text-xs" aria-label={t(lang, 'camera.followTarget')}>
                        <SelectValue />
                      </SelectTrigger>
                      <SelectContent>
                        {CAMERA_FOLLOW_TARGETS.map((key, index) => (
                          <SelectItem key={key} value={String(index)}>
                            {followTargetLabel(lang, index)}
                          </SelectItem>
                        ))}
                      </SelectContent>
                    </Select>
                  </PropertyRow>
                </>
              )}

              <div className="px-3.5 py-2.5">
                <Vector3Field
                  labelPrefix={t(lang, 'camera.followRatePrefix')}
                  value={draft.followRate}
                  min={0}
                  max={1}
                  step={0.01}
                  disabled={disabled}
                  onChange={(followRate) => patch({ followRate })}
                  onCommit={(followRate) => patch({ followRate })}
                />
              </div>
            </PropertySection>
          )}
        </div>
      )}



      {/* Save Camera Settings */}
      <PropertySection moduleId="saveCamera"
        divided={false}
        bodyClassName="flex flex-wrap items-center justify-between gap-3 px-3.5 py-2.5"
      >
        <div className="min-w-0 flex-1">
          {camera.notice && (
            <p className={cn('text-xs', /失败|无效|failed|invalid/i.test(camera.notice) ? 'text-destructive' : 'text-primary')}>
              {camera.notice}
            </p>
          )}
        </div>
        <Button variant="default" size="sm" className="h-8 text-xs" disabled={!saveSupported} onClick={() => void motionStore.saveCamera()}>
          <RiSave3Fill className="size-3.5" />
          {t(lang, 'camera.saveSettings')}
        </Button>
      </PropertySection>
    </div>
  )
}
