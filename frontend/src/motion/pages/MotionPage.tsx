import * as React from 'react'
import {
  RiRestartFill,
  RiSave3Fill,
  RiUserUnfollowLine,
} from '@remixicon/react'

import { Checkbox } from '@/components/ui/checkbox'
import { Button } from '@/components/ui/button'
import { Label } from '@/components/ui/label'
import { cn } from '@/lib/utils'
import { t } from '../i18n'
import type { FacialWeights, StageSlotOffset } from '../protocol'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { PerformanceControls } from '../components/PerformanceControls'
import { ActorSlotStrip } from '../components/ActorSlotStrip'
import { BoneSection } from '../components/BoneSection'
import { DragFloat } from '../components/DragFloat'
import { Vector3Field } from '../components/NumberField'
import { CollapsiblePropertySection, PropertySection } from '../components/PropertyGroup'
import { RotaryKnobCard } from '../components/RotaryKnobCard'
import { PendingBadge } from '../components/Unsupported'

const FACIAL_KNOBS: Array<{
  key: keyof FacialWeights
  labelKey: 'motion.knob.overall' | 'motion.knob.brow' | 'motion.knob.eye' | 'motion.knob.mouth'
}> = [
  { key: 'overall', labelKey: 'motion.knob.overall' },
  { key: 'brow', labelKey: 'motion.knob.brow' },
  { key: 'eye', labelKey: 'motion.knob.eye' },
  { key: 'mouth', labelKey: 'motion.knob.mouth' },
]

const reloadKey = 'gakumotion.reload.motionPanel'

export function pendingMotionPanel() {
  try {
    const panel = window.sessionStorage.getItem(reloadKey)
    return panel === 'tools' || panel === 'edit' ? panel : null
  } catch {
    return null
  }
}

export function MotionPage() {
  const lang = useMotionLanguage()
  const formation = useMotionStore((state) => state.formation)
  const facial = useMotionStore((state) => state.facial)
  const boneCount = useMotionStore((state) => state.bone.overrides.length)
  const capabilities = useMotionStore((state) => state.capabilities)
  const supports = (method: string) => capabilities.includes(method)

  const selectedSlot = formation.slots[formation.selectedSlotIndex] ?? formation.slots[0] ?? null
  const [facialDraft, setFacialDraft] = React.useState<FacialWeights | null>(null)
  const [offsetDraft, setOffsetDraft] = React.useState<StageSlotOffset | null>(null)

  React.useLayoutEffect(() => {
    setFacialDraft(null)
  }, [
    selectedSlot?.slotIndex,
    selectedSlot?.actorToken,
    selectedSlot?.facialWeights.overall,
    selectedSlot?.facialWeights.brow,
    selectedSlot?.facialWeights.eye,
    selectedSlot?.facialWeights.mouth,
  ])

  React.useLayoutEffect(() => {
    setOffsetDraft(null)
  }, [
    selectedSlot?.slotIndex,
    selectedSlot?.actorToken,
    selectedSlot?.offset.x,
    selectedSlot?.offset.y,
    selectedSlot?.offset.z,
    selectedSlot?.offset.yawDegrees,
  ])

  const activeFacialWeights = facialDraft ?? (selectedSlot?.occupied ? selectedSlot.facialWeights : facial.weights)
  const activeOffset: StageSlotOffset = offsetDraft ?? (selectedSlot?.offset ?? { x: 0, y: 0, z: 0, yawDegrees: 0 })

  const updateOffset = (next: StageSlotOffset) => {
    if (!selectedSlot) return
    setOffsetDraft(next)
    void motionStore.setFormationSlotOffset(selectedSlot.slotIndex, next)
  }

  const hasTools = supports('performance.get') && supports('performance.control')
  const [advanced,setAdvanced] = React.useState<HTMLDivElement | null>(null)
  const [tracks,setTracks] = React.useState<HTMLDivElement | null>(null)
  const [rail,setRail] = React.useState<HTMLDivElement | null>(null)
  const [inLive,setInLive] = React.useState(false)
  const [showLive,setShowLive] = React.useState(false)
  const liveAvailable = hasTools && inLive
  const showProgress = liveAvailable && showLive
  React.useEffect(() => { if (!liveAvailable) setShowLive(false) }, [liveAvailable])
  const actorLabel = selectedSlot?.occupied ? (selectedSlot.slotIndex+1)+' 号位 · '+(selectedSlot.displayName || selectedSlot.shortName) : ''
  return (
    <div className="action-workspace" data-testid="motion-page" data-motion-panel={showProgress ? 'live' : 'edit'}>
      <div className="flex flex-wrap items-center justify-between gap-2">
        <h1 className="text-title font-semibold">{showProgress ? 'Live 进度' : '动作编辑'}</h1>
        {liveAvailable && <div role="group" aria-label="动作页面模式" className="flex gap-1 rounded-lg border bg-card p-1">
          {['动作编辑','Live 接管'].map((label,i) => <button key={label} type="button"
            aria-pressed={showProgress === Boolean(i)} onClick={() => setShowLive(Boolean(i))}
            className="rounded-md px-3 py-1.5 text-xs font-medium text-muted-foreground transition-colors hover:text-foreground aria-pressed:bg-primary/15 aria-pressed:text-primary">
            {label}
          </button>)}
        </div>}
      </div>
      <div className="action-main" data-gm-group="edit" hidden={showProgress}>
        {/* Top: Interactive Actor & Stage Slot Strip */}
        <PropertySection moduleId="roster"
          title={t(lang, 'motion.formationTitle')}
          badge={<><span className="group relative inline-flex"><button type="button" aria-label="拖动人物卡片到另一位角色上，松开即可互换站位" className="size-4 rounded-full border border-muted-foreground text-xs leading-none text-muted-foreground">!</button>
            <span role="tooltip" className="absolute top-5 left-0 z-50 hidden w-44 rounded-md border bg-popover p-2 text-xs text-popover-foreground shadow-md group-hover:block group-focus-within:block">拖动人物卡片到另一位角色上，松开即可互换站位。</span></span>{!supports('formation.selectSlot') && <PendingBadge />}</>}
          actions={
            <span className="rounded-[4px] border border-border bg-muted/60 px-2 py-0.5 text-xs tabular-nums text-muted-foreground">
              {t(lang, 'motion.slotCount', { count: formation.slotCount })}
            </span>
          }
          divided={false}
          bodyClassName="px-3.5 pb-3 pt-1"
        >
          <ActorSlotStrip />
          {!!formation.visualHandoff && (
            <p role="status" className="mt-2 text-xs text-muted-foreground">
              {t(lang, formation.visualHandoff === 2 ? 'motion.actorsOwn' : 'motion.actorsWait')}
            </p>
          )}
          {supports('formation.hideUnbound') && (
            <Label className="mt-2 flex items-center gap-2">
              <Checkbox
                disabled={!!formation.visualHandoff}
                checked={formation.hideUnboundPhotographyActors ?? true}
                onCheckedChange={(value) => void motionStore.setHideUnbound(value === true)}
              />
              {t(lang, 'motion.hideUnbound')}
            </Label>
          )}
          <div ref={setTracks} />
        </PropertySection>

        {/* Per-slot Inspector */}
        {!selectedSlot || !selectedSlot.occupied ? (
          <PropertySection moduleId="empty" divided={false} bodyClassName="flex flex-col items-center justify-center gap-2 px-4 py-10 text-center">
            <div className="flex size-11 items-center justify-center rounded-full border border-border/70 bg-muted/40 text-muted-foreground">
              <RiUserUnfollowLine className="size-5" />
            </div>
            <p className="text-base font-semibold text-foreground">{t(lang, 'motion.emptySlotTitle')}</p>
          </PropertySection>
        ) : (
          <>
            <div className="gm-module-pair contents">
              {/* Selected Slot Position Offset */}
              <PropertySection moduleId="placement"
                title={t(lang, 'motion.offsetTitle')}
                actions={<span className="actor-label">{actorLabel}</span>}
                badge={!supports('formation.setSlotOffset') ? <PendingBadge /> : undefined}
              >
                <div className="space-y-2.5 px-3.5 py-3">
                  <div className="gm-placement">
                    <div className="space-y-2">
                      <div className="text-xs text-muted-foreground">{t(lang, 'motion.worldOffset')}</div>
                      <Vector3Field
                        labelPrefix={t(lang, 'motion.initialPosPrefix')}
                        value={{ x: activeOffset.x, y: activeOffset.y, z: activeOffset.z }}
                        min={-10}
                        max={10}
                        step={0.01}
                        disabled={!supports('formation.setSlotOffset')}
                        onChange={(pos) => updateOffset({ ...activeOffset, ...pos })}
                        onCommit={(pos) => updateOffset({ ...activeOffset, ...pos })}
                      />
                    </div>
                    <div className="space-y-2">
                      <div className="text-xs text-muted-foreground">{t(lang, 'motion.yawLabel')}</div>
                      <DragFloat
                        ariaLabel={t(lang, 'motion.yawAria')}
                        className="w-24"
                        inputClassName="h-8 w-full text-xs"
                        value={activeOffset.yawDegrees}
                        min={-360}
                        max={360}
                        step={1}
                        decimals={1}
                        unit="°"
                        disabled={!supports('formation.setSlotOffset')}
                        onChange={(yawDegrees) => updateOffset({ ...activeOffset, yawDegrees })}
                        onCommit={(yawDegrees) => updateOffset({ ...activeOffset, yawDegrees })}
                      />
                    </div>
                  </div>

                  <div className="flex flex-wrap items-center gap-1.5 pt-0.5">
                    <Button
                      variant="outline"
                      size="sm"
                      className="h-7 px-2.5 text-xs"
                      disabled={!supports('formation.resetSlotOffset')}
                      onClick={() => void motionStore.resetFormationSlotOffset(selectedSlot.slotIndex)}
                    >
                      <RiRestartFill className="size-3.5" />
                      {t(lang, 'motion.resetOffset')}
                    </Button>
                    <Button
                      variant="secondary"
                      size="sm"
                      className="h-7 px-2.5 text-xs"
                      disabled={!supports('formation.saveSlotOffset')}
                      onClick={() => void motionStore.saveFormationSlotOffset(selectedSlot.slotIndex)}
                    >
                      <RiSave3Fill className="size-3.5" />
                      {t(lang, 'motion.saveOffset')}
                    </Button>
                  </div>

                  {formation.notice && (
                    <p className={cn('text-xs', /失败|无效|failed|invalid/i.test(formation.notice) ? 'text-destructive' : 'text-primary')}>
                      {formation.notice}
                    </p>
                  )}
                </div>
              </PropertySection>

              {/* Facial Weight 2x2 Rotary Knobs */}
              <PropertySection moduleId="face"
                title={t(lang, 'motion.facialTitle')}
                badge={!supports('facial.setWeights') ? <PendingBadge /> : undefined}
                actions={<span className="actor-label">{actorLabel}</span>}
                divided={false}
                bodyClassName="p-3"
              >
                <div className="expression-row">
                  {FACIAL_KNOBS.map((knob) => (
                    <RotaryKnobCard
                      key={`${selectedSlot.actorToken}-${knob.key}`}
                      label={t(lang, knob.labelKey)}
                      value={activeFacialWeights[knob.key]}
                      disabled={!supports('facial.setWeights')}
                      onChange={(next) => {
                        const merged = { ...activeFacialWeights, [knob.key]: next }
                        setFacialDraft(merged)
                        motionStore.setFacialWeights(merged)
                      }}
                      onCommit={(next) => {
                        const merged = { ...activeFacialWeights, [knob.key]: next }
                        setFacialDraft(merged)
                        motionStore.commitFacialWeights(merged)
                      }}
                    />
                  ))}
                </div>
                <div className="mt-2.5 flex flex-wrap gap-1.5">
                    <Button
                      variant="outline"
                      size="sm"
                      className="h-7 px-2 text-xs"
                      disabled={!supports('facial.setWeights')}
                      onClick={() => {
                        const defaults = { overall: 1, brow: 1, eye: 1, mouth: 1 }
                        setFacialDraft(defaults)
                        motionStore.resetFacialWeights()
                      }}
                    >
                      {t(lang, 'motion.resetFacial')}
                    </Button>
                    <Button
                      variant="secondary"
                      size="sm"
                      className="h-7 px-2 text-xs"
                      disabled={!supports('facial.save')}
                      onClick={() => void motionStore.saveFacialWeights()}
                    >
                      {t(lang, 'motion.saveFacial')}
                    </Button>
                </div>
                {facial.notice && <p className="mt-2 text-xs text-primary">{facial.notice}</p>}
              </PropertySection>
            </div>

          </>
        )}

        {hasTools && <PerformanceControls onLiveChange={setInLive} tracks={tracks} advanced={advanced} rail={rail} />}
        <CollapsiblePropertySection moduleId="advanced" title="高级动作设置" summary="手臂校准 · 模型调整 · 显隐 · 诊断" bodyClassName="p-3">
          <div ref={setAdvanced} className="flex flex-col gap-3">
          {selectedSlot?.occupied && (
            <CollapsiblePropertySection title="角色模型调整"
              badge={!supports('bone.set') ? <PendingBadge /> : undefined}
              summary={boneCount > 0 ? t(lang, 'motion.boneCountActive', { count: boneCount }) : t(lang, 'motion.boneCountNone')}
            >
              <BoneSection />
            </CollapsiblePropertySection>
        )}
          </div>
        </CollapsiblePropertySection>
      </div>
      <div ref={setRail} className="live-stack" hidden={!showProgress} />

    </div>
  )
}
