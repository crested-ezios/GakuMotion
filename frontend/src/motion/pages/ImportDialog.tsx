import * as React from 'react'
import { RiAddFill, RiAlertFill, RiFolderAddFill, RiInformationFill } from '@remixicon/react'
import { Alert, AlertDescription } from '@/components/ui/alert'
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
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'
import { t } from '../i18n'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { CoverEditorModal } from '../components/CoverEditorModal'
import { PendingBadge } from '../components/Unsupported'
import { ImportCoverSlot } from './import/ImportCoverSlot'
import { ImportPlacementModal, ImportPositionCards, type PlacementDraft } from './import/ImportPositionCards'
import { ImportTrackRow } from './import/ImportTrackRow'

export function ImportDialog() {
  const lang = useMotionLanguage()
  const open = useMotionStore((state) => state.importForm.open)
  const form = useMotionStore((state) => state.importForm)
  const busy = useMotionStore((state) => state.dialogBusy)
  const unsupportedAudio = useMotionStore((state) => state.importForm.unsupportedAudio)
  const capabilities = useMotionStore((state) => state.capabilities)
  const supports = (method: string) => capabilities.includes(method)
  const importSupported = supports('library.import')
  const dialogSupported = supports('dialog.pickFile')
  const formError = motionStore.importFormError()
  const editing = form.mode === 'edit'

  const [placementModalIndex, setPlacementModalIndex] = React.useState<number | null>(null)
  const [placementDraft, setPlacementDraft] = React.useState<PlacementDraft>({ x: '0', y: '0', z: '0', yawDegrees: '0' })

  React.useEffect(() => {
    if (!open) setPlacementModalIndex(null)
  }, [open])

  const openPlacementModal = (posIndex: number) => {
    const pos = form.positions[posIndex]
    if (!pos) return
    setPlacementDraft({
      x: String(pos.x),
      y: String(pos.y),
      z: String(pos.z),
      yawDegrees: String(pos.yawDegrees),
    })
    setPlacementModalIndex(posIndex)
  }

  const commitPlacementModal = () => {
    if (placementModalIndex === null) return
    const parseNum = (raw: string) => {
      const val = Number.parseFloat(raw)
      return Number.isFinite(val) ? val : 0
    }
    motionStore.setImportPositionPlacement(placementModalIndex, {
      x: parseNum(placementDraft.x),
      y: parseNum(placementDraft.y),
      z: parseNum(placementDraft.z),
      yawDegrees: parseNum(placementDraft.yawDegrees),
    })
    setPlacementModalIndex(null)
  }

  return (
    <>
      <Dialog
        open={open}
        onOpenChange={(next, eventDetails) => {
          if (!next && placementModalIndex !== null) {
            eventDetails?.cancel?.()
            return
          }
          if (!next) motionStore.closeImportForm()
        }}
      >
        <DialogContent
          className="flex max-h-[85vh] w-[calc(100vw-2rem)] max-w-3xl flex-col gap-0 overflow-hidden p-0"
          data-testid="import-dialog"
        >
          <DialogHeader className="shrink-0 border-b border-border/60 px-5 pt-5 pb-3 pr-10">
            <DialogTitle>{editing ? t(lang, 'import.editTitle') : t(lang, 'import.newTitle')}</DialogTitle>
          </DialogHeader>

          <div className="min-h-0 flex-1 space-y-4 overflow-y-auto px-5 py-4">
            {!importSupported && (
              <Alert variant="warning">
                <RiInformationFill className="size-4" />
                <AlertDescription>{t(lang, 'import.noPipeline')}</AlertDescription>
              </Alert>
            )}
            {motionStore.isEditingActiveTrack() && (
              <Alert variant="warning">
                <RiAlertFill className="size-4" />
                <AlertDescription>{t(lang, 'import.activeTrackWarn')}</AlertDescription>
              </Alert>
            )}

            <div className="grid gap-3 sm:grid-cols-2">
              <div className="min-w-0 space-y-1.5">
                <Label htmlFor="import-title">{t(lang, 'import.titleLabel')}</Label>
                <Input
                  id="import-title"
                  placeholder={t(lang, 'import.titlePlaceholder')}
                  value={form.title}
                  onChange={(event) => motionStore.setImportTitle(event.target.value)}
                />
              </div>
              <div className="min-w-0 space-y-1.5">
                <Label htmlFor="import-subtitle">{t(lang, 'import.subtitleLabel')}</Label>
                <Input
                  id="import-subtitle"
                  placeholder={t(lang, 'import.subtitlePlaceholder')}
                  value={form.subtitle}
                  onChange={(event) => motionStore.setImportSubtitle(event.target.value)}
                />
              </div>
            </div>

            <ImportCoverSlot form={form} />

            <div className="space-y-3">
              <div className="flex items-center justify-between gap-2">
                <p className="text-base font-medium">{t(lang, 'import.tracksHeader')}</p>
                <div className="flex items-center gap-2">
                  <Button
                    variant="outline"
                    size="sm"
                    disabled={busy || !dialogSupported}
                    onClick={() => void motionStore.browseFiles('append')}
                  >
                    <RiFolderAddFill className="size-3.5" />
                    {t(lang, 'import.appendFiles')}
                  </Button>
                  <Button
                    type="button"
                    variant="outline"
                    size="sm"
                    disabled={busy}
                    onClick={() => motionStore.addImportPosition()}
                  >
                    <RiAddFill className="size-3.5" />
                    {t(lang, 'import.addPosition')}
                  </Button>
                  {!dialogSupported && <PendingBadge />}
                </div>
              </div>

              <ImportPositionCards
                form={form}
                busy={busy}
                dialogSupported={dialogSupported}
                onOpenPlacementModal={openPlacementModal}
              />

              {/* Shared Camera & Audio card */}
              <div className="overflow-hidden rounded-lg border bg-card" data-testid="import-shared-camera-audio">
                <div className="border-b border-border/60 bg-muted/25 px-3 py-2 text-sm font-semibold text-foreground">
                  {t(lang, 'import.sharedHeader')}
                </div>
                <div className="divide-y divide-border/60">
                  <ImportTrackRow
                    slotKey="camera"
                    slotState={form.slots.camera}
                    slotAriaLabel={t(lang, 'import.cameraSlotAria')}
                    timing={form.timing.camera}
                    showTiming
                    busy={busy}
                    dialogSupported={dialogSupported}
                    onSelectChange={(sel) => motionStore.setImportSelection('camera', sel)}
                    onBrowse={() => void motionStore.browseFiles('camera')}
                  />
                  <ImportTrackRow
                    slotKey="audio"
                    slotState={form.slots.audio}
                    slotAriaLabel={t(lang, 'import.audioSlotAria')}
                    timing={form.timing.audio}
                    showTiming
                    busy={busy}
                    dialogSupported={dialogSupported}
                    onSelectChange={(sel) => motionStore.setImportSelection('audio', sel)}
                    onBrowse={() => void motionStore.browseFiles('audio')}
                  />
                </div>
              </div>

              {form.audioProbe?.valid && (
                <div
                  data-testid="import-audio-preview"
                  className="flex min-w-0 items-center gap-3 rounded-lg border border-border/70 bg-muted/30 p-2.5"
                >
                  {form.audioProbe.hasCover && form.audioProbe.coverDataUri && (
                    <img
                      src={form.audioProbe.coverDataUri}
                      alt=""
                      data-testid="import-cover-preview"
                      className="size-12 shrink-0 rounded-md border border-border/60 object-cover"
                    />
                  )}
                  <div className="min-w-0 flex-1 space-y-0.5 text-sm">
                    <div className="truncate font-medium text-foreground">
                      {form.audioProbe.title || t(lang, 'import.audioMetaFallback')}
                      {form.audioProbe.artist && (
                        <span className="ml-2 text-muted-foreground">· {form.audioProbe.artist}</span>
                      )}
                    </div>
                    <div className="text-xs text-muted-foreground tabular-nums">
                      {form.audioProbe.codec.toUpperCase()} · {Math.round(form.audioProbe.sampleRate / 100) / 10} kHz ·{' '}
                      {form.audioProbe.durationSeconds.toFixed(1)}s
                    </div>
                  </div>
                </div>
              )}

              {unsupportedAudio > 0 && (
                <p className="text-xs text-muted-foreground">
                  {t(lang, 'import.unsupportedAudio', { count: unsupportedAudio })}
                </p>
              )}

              <div className="grid gap-3 rounded-lg border bg-card/60 p-3 sm:grid-cols-2">
                <div className="space-y-1.5">
                  <Label htmlFor="import-source-fps" className="text-xs">{t(lang, 'import.sourceFps')}</Label>
                  <Select
                    items={{
                      '0': t(lang, 'import.fpsAutoDetect'),
                      '25': '25 fps',
                      '30': '30 fps',
                      '60': '60 fps',
                    }}
                    value={String(form.sourceFps)}
                    onValueChange={(value) => motionStore.setImportSourceFps(Number(value))}
                  >
                    <SelectTrigger id="import-source-fps" className="h-8 text-xs" aria-label={t(lang, 'import.sourceFps')}>
                      <SelectValue />
                    </SelectTrigger>
                    <SelectContent>
                      <SelectItem value="0">{t(lang, 'import.fpsAutoDetect')}</SelectItem>
                      <SelectItem value="25">25 fps</SelectItem>
                      <SelectItem value="30">30 fps</SelectItem>
                      <SelectItem value="60">60 fps</SelectItem>
                    </SelectContent>
                  </Select>
                </div>
                <div className="space-y-1.5">
                  <Label htmlFor="import-output-fps" className="text-xs">{t(lang, 'import.outputFps')}</Label>
                  <Select
                    items={{
                      '0': t(lang, 'import.fpsKeepOriginal'),
                      '30': '30 fps',
                      '60': '60 fps',
                    }}
                    value={String(form.fps)}
                    onValueChange={(value) => motionStore.setImportOutputFps(Number(value))}
                  >
                    <SelectTrigger id="import-output-fps" className="h-8 text-xs" aria-label={t(lang, 'import.outputFps')}>
                      <SelectValue />
                    </SelectTrigger>
                    <SelectContent>
                      <SelectItem value="0">{t(lang, 'import.fpsKeepOriginal')}</SelectItem>
                      <SelectItem value="30">30 fps</SelectItem>
                      <SelectItem value="60">60 fps</SelectItem>
                    </SelectContent>
                  </Select>
                </div>
                <p className="sm:col-span-2 text-xs text-muted-foreground">
                  {t(lang, 'import.rebakeHint')}
                </p>
              </div>
            </div>

            {form.activeTrackWarning && (
              <p className="break-all [overflow-wrap:anywhere] text-sm text-destructive">{form.activeTrackWarning}</p>
            )}
            {formError && importSupported && (
              <p className="break-all [overflow-wrap:anywhere] text-xs text-muted-foreground">
                {t(lang, 'import.noticePrefix')}{formError}
              </p>
            )}
          </div>

          <DialogFooter className="shrink-0 border-t border-border/60 bg-card px-5 py-3.5">
            <Button variant="outline" onClick={() => motionStore.closeImportForm()}>
              {t(lang, 'app.cancel')}
            </Button>
            {motionStore.isEditingActiveTrack() && (
              <Button variant="outline" disabled={form.pendingStopAndSave} onClick={() => void motionStore.stopPlaybackAndSave()}>
                {t(lang, 'import.stopAndSave')}
              </Button>
            )}
            <Button
              disabled={!importSupported || !!formError || busy}
              title={importSupported ? undefined : t(lang, 'import.pipelinePendingTitle')}
              onClick={() => void motionStore.submitImport()}
            >
              {editing ? t(lang, 'import.saveChanges') : t(lang, 'import.submitImport')}
            </Button>
          </DialogFooter>
        </DialogContent>
      </Dialog>

      <ImportPlacementModal
        posIndex={placementModalIndex}
        draft={placementDraft}
        onChange={setPlacementDraft}
        onCancel={() => setPlacementModalIndex(null)}
        onCommit={commitPlacementModal}
      />

      <CoverEditorModal owner="import" />
    </>
  )
}
