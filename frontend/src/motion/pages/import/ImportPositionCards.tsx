import { RiArrowDownSLine, RiArrowUpSLine, RiCloseLine, RiLockFill, RiMapPin2Fill } from '@remixicon/react'
import { Button } from '@/components/ui/button'
import {
  Dialog,
  DialogContent,
  DialogFooter,
  DialogHeader,
  DialogTitle,
} from '@/components/ui/dialog'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { t } from '../../i18n'
import { motionStore, useMotionLanguage, type ImportFormState } from '../../store'
import { ImportTrackRow } from './ImportTrackRow'

export function ImportPositionCards({
  form,
  busy,
  dialogSupported,
  onOpenPlacementModal,
}: {
  form: ImportFormState
  busy: boolean
  dialogSupported: boolean
  onOpenPlacementModal: (posIndex: number) => void
}) {
  const lang = useMotionLanguage()
  return (
    <div className="space-y-2.5">
      {form.positions.map((pos, posIndex) => {
        const slotNum = posIndex + 1
        const slotLabel = t(lang, 'import.slotName', { slot: slotNum })
        const hasPlacement = pos.x !== 0 || pos.y !== 0 || pos.z !== 0 || pos.yawDegrees !== 0
        return (
          <div
            key={`pos-${posIndex}`}
            data-testid={`import-position-slot-${slotNum}`}
            className="overflow-hidden rounded-lg border bg-card"
          >
            <div className="flex items-center justify-between gap-2 border-b border-border/60 bg-muted/25 px-3 py-2">
              <div className="flex items-center gap-2">
                <span className="text-sm font-semibold text-foreground">{slotLabel}</span>
                {posIndex === 0 ? (
                  <span
                    aria-label={t(lang, 'import.anchorLockedAria')}
                    title={t(lang, 'import.anchorLockedTitle')}
                    className="inline-flex items-center text-muted-foreground"
                  >
                    <RiLockFill className="size-3.5" />
                  </span>
                ) : hasPlacement ? (
                  <span className="rounded-[4px] border border-border bg-background/80 px-1.5 py-0.5 text-micro tabular-nums text-muted-foreground">
                    X:{pos.x} Y:{pos.y} Z:{pos.z} · {pos.yawDegrees}°
                  </span>
                ) : null}
              </div>

              {(form.positions.length > 1 || posIndex >= 1) && (
                <div className="flex items-center gap-1.5">
                  {form.positions.length > 1 && (
                    <div className="flex items-center gap-0.5">
                      <Button
                        type="button"
                        variant="ghost"
                        size="sm"
                        className="h-7 w-7 p-0 text-muted-foreground hover:text-foreground disabled:opacity-35"
                        disabled={busy || posIndex === 0}
                        aria-label={t(lang, 'import.moveUpAria', { slot: slotNum })}
                        title={t(lang, 'import.moveUpTitle')}
                        onClick={() => motionStore.moveImportPosition(posIndex, -1)}
                      >
                        <RiArrowUpSLine className="size-4" />
                      </Button>
                      <Button
                        type="button"
                        variant="ghost"
                        size="sm"
                        className="h-7 w-7 p-0 text-muted-foreground hover:text-foreground disabled:opacity-35"
                        disabled={busy || posIndex === form.positions.length - 1}
                        aria-label={t(lang, 'import.moveDownAria', { slot: slotNum })}
                        title={t(lang, 'import.moveDownTitle')}
                        onClick={() => motionStore.moveImportPosition(posIndex, 1)}
                      >
                        <RiArrowDownSLine className="size-4" />
                      </Button>
                    </div>
                  )}
                  {posIndex >= 1 && (
                    <>
                      <Button
                        type="button"
                        variant="outline"
                        size="sm"
                        className="h-7 px-2.5 text-xs"
                        onClick={() => onOpenPlacementModal(posIndex)}
                      >
                        <RiMapPin2Fill className="size-3.5" />
                        {t(lang, 'import.editPlacement')}
                      </Button>
                      <Button
                        type="button"
                        variant="ghost"
                        size="sm"
                        className="h-7 w-7 p-0 text-muted-foreground hover:bg-destructive/10 hover:text-destructive"
                        aria-label={t(lang, 'import.deleteSlotAria', { slot: slotNum })}
                        onClick={() => motionStore.removeImportPosition(posIndex)}
                      >
                        <RiCloseLine className="size-4" />
                      </Button>
                    </>
                  )}
                </div>
              )}
            </div>

            <div className="divide-y divide-border/60">
              <ImportTrackRow
                slotKey="motion"
                slotState={pos.motion}
                slotAriaLabel={posIndex === 0 ? t(lang, 'import.motionSlotAria') : t(lang, 'import.posMotionSlotAria', { slot: slotNum })}
                timing={pos.timing.motion}
                timingAriaPrefix={posIndex === 0 ? undefined : `${slotLabel}${t(lang, 'import.track.motion')}`}
                showTiming
                busy={busy}
                dialogSupported={dialogSupported}
                onSelectChange={(sel) => motionStore.setImportPositionSelection(posIndex, 'motion', sel)}
                onBrowse={() => void motionStore.browseFiles(`position-motion:${posIndex}`)}
                onTimingChange={(patch) => motionStore.setImportPositionTiming(posIndex, 'motion', patch)}
              />
              <ImportTrackRow
                slotKey="facial"
                slotState={pos.facial}
                slotAriaLabel={posIndex === 0 ? t(lang, 'import.facialSlotAria') : t(lang, 'import.posFacialSlotAria', { slot: slotNum })}
                timing={pos.timing.facial}
                timingAriaPrefix={posIndex === 0 ? undefined : `${slotLabel}${t(lang, 'import.track.facial')}`}
                showTiming
                busy={busy}
                dialogSupported={dialogSupported}
                onSelectChange={(sel) => motionStore.setImportPositionSelection(posIndex, 'facial', sel)}
                onBrowse={() => void motionStore.browseFiles(`position-facial:${posIndex}`)}
                onTimingChange={(patch) => motionStore.setImportPositionTiming(posIndex, 'facial', patch)}
              />
            </div>
          </div>
        )
      })}
    </div>
  )
}

export interface PlacementDraft {
  x: string
  y: string
  z: string
  yawDegrees: string
}

export function ImportPlacementModal({
  posIndex,
  draft,
  onChange,
  onCancel,
  onCommit,
}: {
  posIndex: number | null
  draft: PlacementDraft
  onChange: (updater: (prev: PlacementDraft) => PlacementDraft) => void
  onCancel: () => void
  onCommit: () => void
}) {
  const lang = useMotionLanguage()
  return (
    <Dialog
      open={posIndex !== null}
      onOpenChange={(next) => {
        if (!next) onCancel()
      }}
    >
      <DialogContent className="sm:max-w-md" data-testid="placement-modal">
        <DialogHeader>
          <DialogTitle>
            {t(lang, 'import.placementTitle', { slot: posIndex !== null ? posIndex + 1 : '' })}
          </DialogTitle>
        </DialogHeader>
        <div className="grid grid-cols-2 gap-3 py-2">
          <div className="space-y-1">
            <Label htmlFor="pos-modal-x" className="text-xs">{t(lang, 'import.posX')}</Label>
            <Input
              id="pos-modal-x"
              type="number"
              step="0.01"
              value={draft.x}
              onChange={(e) => onChange((prev) => ({ ...prev, x: e.target.value }))}
            />
          </div>
          <div className="space-y-1">
            <Label htmlFor="pos-modal-y" className="text-xs">{t(lang, 'import.posY')}</Label>
            <Input
              id="pos-modal-y"
              type="number"
              step="0.01"
              value={draft.y}
              onChange={(e) => onChange((prev) => ({ ...prev, y: e.target.value }))}
            />
          </div>
          <div className="space-y-1">
            <Label htmlFor="pos-modal-z" className="text-xs">{t(lang, 'import.posZ')}</Label>
            <Input
              id="pos-modal-z"
              type="number"
              step="0.01"
              value={draft.z}
              onChange={(e) => onChange((prev) => ({ ...prev, z: e.target.value }))}
            />
          </div>
          <div className="space-y-1">
            <Label htmlFor="pos-modal-yaw" className="text-xs">{t(lang, 'import.posYaw')}</Label>
            <Input
              id="pos-modal-yaw"
              type="number"
              step="1"
              value={draft.yawDegrees}
              onChange={(e) => onChange((prev) => ({ ...prev, yawDegrees: e.target.value }))}
            />
          </div>
        </div>
        <DialogFooter>
          <Button type="button" variant="outline" onClick={onCancel}>
            {t(lang, 'app.cancel')}
          </Button>
          <Button type="button" onClick={onCommit}>
            {t(lang, 'app.confirm')}
          </Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  )
}
