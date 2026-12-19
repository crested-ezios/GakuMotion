import * as React from 'react'
import {
  RiAlertFill,
  RiDiscFill,
  RiPlayList2Fill,
  RiRefreshFill,
  RiRestartFill,
  RiSave3Fill,
  RiUserUnfollowLine,
} from '@remixicon/react'
import { Tabs, TabsContent, TabsList, TabsTrigger } from '@/components/ui/tabs'
import { Checkbox } from '@/components/ui/checkbox'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Label } from '@/components/ui/label'
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'
import { cn } from '@/lib/utils'
import { t } from '../i18n'
import type { FacialWeights, StageSlotOffset } from '../protocol'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { formatMmSs } from '../time'
import { PerformanceControls } from '../components/PerformanceControls'
import { ActorSlotStrip } from '../components/ActorSlotStrip'
import { BoneSection } from '../components/BoneSection'
import { DragFloat } from '../components/DragFloat'
import { Vector3Field } from '../components/NumberField'
import { CollapsiblePropertySection, PropertyRow, PropertySection } from '../components/PropertyGroup'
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

function reloadInterface(panel: string) {
  try {
    window.sessionStorage.setItem(reloadKey, panel)
  } catch {
    // Some WebView hosts disable storage. Reload still works without tab restoration.
  }
  window.location.reload()
}

export function MotionPage() {
  const lang = useMotionLanguage()
  const formation = useMotionStore((state) => state.formation)
  const facial = useMotionStore((state) => state.facial)
  const playerTitle = useMotionStore((state) => state.player.title)
  const playerFps = useMotionStore((state) => state.player.fps)
  const loaded = useMotionStore((state) => state.loaded)
  const libraryEntries = useMotionStore((state) => state.library.entries)
  const boneCount = useMotionStore((state) => state.bone.overrides.length)
  const capabilities = useMotionStore((state) => state.capabilities)
  const supports = (method: string) => capabilities.includes(method)

  const loadedEntry = React.useMemo(
    () => libraryEntries.find((entry) => entry.id === loaded.motionKey) ?? null,
    [libraryEntries, loaded.motionKey],
  )

  const selectedSlot = formation.slots[formation.selectedSlotIndex] ?? formation.slots[0] ?? null
  const [facialDraft, setFacialDraft] = React.useState<FacialWeights | null>(null)
  const [offsetDraft, setOffsetDraft] = React.useState<StageSlotOffset | null>(null)

  React.useEffect(() => {
    setFacialDraft(null)
  }, [
    selectedSlot?.slotIndex,
    selectedSlot?.facialWeights.overall,
    selectedSlot?.facialWeights.brow,
    selectedSlot?.facialWeights.eye,
    selectedSlot?.facialWeights.mouth,
  ])

  React.useEffect(() => {
    setOffsetDraft(null)
  }, [
    selectedSlot?.slotIndex,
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
  const [panel, setPanel] = React.useState<string>(() => pendingMotionPanel() ?? 'edit')
  React.useEffect(() => {
    if (pendingMotionPanel()) window.sessionStorage.removeItem(reloadKey)
  }, [])
  const toolsOpen = hasTools && panel === 'tools'

  return (
    <Tabs className="mx-auto max-w-5xl" data-testid="motion-page"
      value={toolsOpen ? 'tools' : 'edit'} onValueChange={value => setPanel(String(value))}>
      <div className="flex flex-wrap items-center justify-between gap-2">
        <div className="flex items-center gap-2">
          <h1 className="text-title font-semibold tracking-tight text-foreground">{t(lang, 'motion.title')}</h1>
          <Button type="button" variant="ghost" size="icon" className="size-8 text-muted-foreground"
            title={t(lang, 'motion.refreshUi')} aria-label={t(lang, 'motion.refreshUi')}
            onClick={() => reloadInterface(toolsOpen ? 'tools' : 'edit')}>
            <RiRefreshFill className="size-4" aria-hidden="true" />
          </Button>
        </div>
        {hasTools && (
          <TabsList>
            <TabsTrigger value="edit">{t(lang, 'motion.editTab')}</TabsTrigger>
            <TabsTrigger value="tools">{t(lang, 'motion.toolsTab')}</TabsTrigger>
          </TabsList>
        )}
      </div>
      <TabsContent value="edit" keepMounted className="space-y-3">
        {/* Top: Interactive Actor & Stage Slot Strip */}
        <PropertySection
          title={t(lang, 'motion.formationTitle')}
          badge={!supports('formation.selectSlot') ? <PendingBadge /> : undefined}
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
        </PropertySection>

        {/* Per-slot Inspector */}
        {!selectedSlot || !selectedSlot.occupied ? (
          <PropertySection divided={false} bodyClassName="flex flex-col items-center justify-center gap-2 px-4 py-10 text-center">
            <div className="flex size-11 items-center justify-center rounded-full border border-border/70 bg-muted/40 text-muted-foreground">
              <RiUserUnfollowLine className="size-5" />
            </div>
            <p className="text-base font-semibold text-foreground">{t(lang, 'motion.emptySlotTitle')}</p>
          </PropertySection>
        ) : (
          <>
            <div className="grid items-start gap-4 lg:grid-cols-2">
              {/* Selected Slot Position Offset & Overflow Source Reuse */}
              <PropertySection
                title={t(lang, 'motion.offsetTitle')}
                badge={!supports('formation.setSlotOffset') ? <PendingBadge /> : undefined}
              >
                {formation.isGroupSong && selectedSlot.isOverflow && (
                  <PropertyRow label={t(lang, 'motion.sourceReuse')}>
                    <Select
                      items={Object.fromEntries(
                        Array.from({ length: Math.max(1, formation.trackPositionCount) }, (_, idx) => [
                          String(idx),
                          t(lang, 'import.slotName', { slot: idx + 1 }),
                        ]),
                      )}
                      value={String(selectedSlot.sourceSlotIndex)}
                      disabled={!supports('formation.setSlotSource')}
                      onValueChange={(value) => void motionStore.setFormationSlotSource(selectedSlot.slotIndex, Number(value))}
                    >
                      <SelectTrigger className="h-8 w-[140px] text-xs" aria-label={t(lang, 'motion.sourceReuseAria')}>
                        <SelectValue />
                      </SelectTrigger>
                      <SelectContent>
                        {Array.from({ length: Math.max(1, formation.trackPositionCount) }, (_, idx) => (
                          <SelectItem key={idx} value={String(idx)}>
                            {t(lang, 'import.slotName', { slot: idx + 1 })}
                          </SelectItem>
                        ))}
                      </SelectContent>
                    </Select>
                  </PropertyRow>
                )}

                <div className="space-y-2.5 px-3.5 py-3">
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

                  <div className="space-y-1 pt-0.5">
                    <Label className="text-xs text-muted-foreground">{t(lang, 'motion.yawLabel')}</Label>
                    <DragFloat
                      ariaLabel={t(lang, 'motion.yawAria')}
                      className="w-full"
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
              <PropertySection
                title={t(lang, 'motion.facialTitle')}
                badge={!supports('facial.setWeights') ? <PendingBadge /> : undefined}
                actions={
                  <>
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
                  </>
                }
                divided={false}
                bodyClassName="p-3"
              >
                <div className="grid grid-cols-2 gap-2.5">
                  {FACIAL_KNOBS.map((knob) => (
                    <RotaryKnobCard
                      key={`${selectedSlot.slotIndex}-${knob.key}`}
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
                {facial.notice && <p className="mt-2 text-xs text-primary">{facial.notice}</p>}
              </PropertySection>
            </div>

            {/* Advanced Bone Tuning */}
            <CollapsiblePropertySection
              title={t(lang, 'motion.advancedBoneTitle')}
              badge={!supports('bone.set') ? <PendingBadge /> : undefined}
              summary={boneCount > 0 ? t(lang, 'motion.boneCountActive', { count: boneCount }) : t(lang, 'motion.boneCountNone')}
            >
              <BoneSection />
            </CollapsiblePropertySection>
          </>
        )}

        {/* Compact Active Track Strip */}
        <PropertySection divided={false} bodyClassName="px-3.5 py-3">
          <div className="flex flex-wrap items-center justify-between gap-3">
            <div className="flex min-w-0 items-center gap-3">
              <div
                aria-hidden="true"
                className={cn(
                  'flex size-9 shrink-0 items-center justify-center rounded-md border',
                  loadedEntry || loaded.motionKey
                    ? 'border-primary/30 bg-primary/10 text-primary'
                    : 'border-border bg-muted/60 text-muted-foreground',
                )}
              >
                <RiDiscFill className="size-4" />
              </div>
              <div className="min-w-0 space-y-0.5">
                <div className="flex flex-wrap items-center gap-2">
                  <h2 className="truncate text-lg font-semibold text-foreground">
                    {loadedEntry?.title ?? (loaded.motionKey ? playerTitle : t(lang, 'motion.noLoadedTitle'))}
                  </h2>
                  {loadedEntry?.isGroup && (
                    <Badge variant="group" className="shrink-0 rounded px-1.5 py-0 text-micro leading-4">
                      {t(lang, 'library.tag.group')}
                    </Badge>
                  )}
                  {loadedEntry && (
                    <span className="rounded-[4px] border border-border bg-muted/60 px-2 py-0.5 text-xs tabular-nums text-muted-foreground">
                      {formatMmSs(loadedEntry.durationSeconds)} · {t(lang, 'library.frames', { count: loadedEntry.totalFrames })} · {Number(playerFps.toPrecision(4))} fps
                    </span>
                  )}
                </div>
                {loadedEntry && (
                  <div className="flex flex-wrap items-center gap-1.5 text-xs text-muted-foreground">
                    <span className="truncate">{t(lang, 'motion.dirPrefix')}{loadedEntry.directory}</span>
                    {loadedEntry.hasMotion && <span className="rounded-[4px] border border-border bg-muted/50 px-1.5 py-0 text-micro">{t(lang, 'library.tag.motion')}</span>}
                    {loadedEntry.hasFacial && <span className="rounded-[4px] border border-border bg-muted/50 px-1.5 py-0 text-micro">{t(lang, 'library.tag.facial')}</span>}
                    {loadedEntry.hasCamera && <span className="rounded-[4px] border border-border bg-muted/50 px-1.5 py-0 text-micro">{t(lang, 'library.tag.camera')}</span>}
                    {loadedEntry.hasAudio && <span className="rounded-[4px] border border-border bg-muted/50 px-1.5 py-0 text-micro">{t(lang, 'library.tag.audio')}</span>}
                  </div>
                )}
              </div>
            </div>

            <div className="flex shrink-0 flex-wrap items-center gap-1.5">
              {loaded.motionKey !== '' && (
                <Button
                  variant="outline"
                  size="sm"
                  className="h-8 text-xs"
                  disabled={loaded.sourceMissing || !supports('player.reload')}
                  onClick={() => void motionStore.reloadMotion()}
                >
                  <RiRefreshFill className="size-3.5" />
                  {t(lang, 'motion.reloadBtn')}
                </Button>
              )}
              <Button variant="outline" size="sm" className="h-8 text-xs" onClick={() => motionStore.setPage('library')}>
                <RiPlayList2Fill className="size-3.5" />
                {t(lang, 'motion.goLibrary')}
              </Button>
            </div>
          </div>

          {(loaded.sourceMissing || loaded.sourceChanged) && (
            <div className="mt-2.5 flex items-center gap-2 rounded-md border border-warning/40 bg-warning/10 px-2.5 py-1.5 text-xs text-warning">
              <RiAlertFill className="size-3.5 shrink-0" />
              <span>
                {loaded.sourceMissing
                  ? t(lang, 'motion.sourceMissingWarn')
                  : t(lang, 'motion.sourceChangedWarn')}
              </span>
            </div>
          )}
        </PropertySection>
      </TabsContent>
      {hasTools && (
        <TabsContent value="tools" keepMounted className="space-y-3">
          <React.Activity mode={toolsOpen ? 'visible' : 'hidden'}>
            <PerformanceControls />
          </React.Activity>
        </TabsContent>
      )}
    </Tabs>
  )
}
