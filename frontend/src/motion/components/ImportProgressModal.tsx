import { Button } from '@/components/ui/button'
import { Dialog, DialogContent, DialogDescription, DialogFooter, DialogHeader, DialogTitle } from '@/components/ui/dialog'
import { Progress } from '@/components/ui/progress'
import { t } from '../i18n'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'

// Global import progress modal (fix-issue-5 semantics): visible across pages,
// 550ms minimum display, 250ms stale-success guard, error detail box.
export function ImportProgressModal() {
  const ui = useMotionStore((state) => state.importUi)
  const rebakeResult = useMotionStore((state) => state.rebakeResultOpen ? state.rebakeResult : null)
  const lang = useMotionLanguage()
  if (rebakeResult) {
    const failedTracks = rebakeResult.rebakeFailedTracks ?? []
    const truncated = rebakeResult.rebakeFailedTracksTruncated
    return (
      <Dialog open onOpenChange={(open) => { if (!open) motionStore.closeRebakeResult() }}>
        <DialogContent
          className="max-h-[calc(100%-2rem)] w-[calc(100%-2rem)] overflow-y-auto rounded-lg"
          showCloseButton={false}
        >
          <DialogHeader>
            <DialogTitle>{t(lang, 'settings.rebakeResultTitle')}</DialogTitle>
            <DialogDescription>
              {rebakeResult.statusText || t(lang, 'settings.rebakeResultFailed')}
            </DialogDescription>
          </DialogHeader>
          {(failedTracks.length > 0 || truncated) && (
            <div className="space-y-2">
              {failedTracks.length > 0 && (
                <>
                  <h3 className="text-sm font-medium">{t(lang, 'settings.rebakeFailedTracks')}</h3>
                  <ul className="max-h-40 list-disc space-y-1 overflow-auto rounded-md border bg-muted/40 py-2 pl-7 pr-3 text-sm [overflow-wrap:anywhere]">
                    {failedTracks.map((track, index) => <li key={index}>{track}</li>)}
                  </ul>
                </>
              )}
              {truncated && <p className="text-sm text-muted-foreground">{t(lang, 'settings.rebakeMoreFailures')}</p>}
              <p className="text-sm text-muted-foreground">{t(lang, 'settings.rebakeRecovery')}</p>
            </div>
          )}
          {!failedTracks.length && !truncated && rebakeResult.errorDetail && (
            <p className="max-h-28 overflow-auto whitespace-pre-wrap text-sm text-muted-foreground [overflow-wrap:anywhere]">
              {rebakeResult.errorDetail}
            </p>
          )}
          <DialogFooter>
            <Button size="sm" onClick={() => motionStore.closeRebakeResult()}>{t(lang, 'app.close')}</Button>
          </DialogFooter>
        </DialogContent>
      </Dialog>
    )
  }
  const open = ui.visible || ui.errorModalOpen
  if (!open) return null
  const isError = ui.errorModalOpen
  const percent = Math.round(ui.displayProgress * 100)
  return (
    <Dialog open={open} onOpenChange={(next) => { if (!next && isError) motionStore.closeImportError() }}>
      <DialogContent className="max-w-lg" data-testid="import-progress-modal">
        <DialogHeader>
          <DialogTitle>{isError ? t(lang, 'importProg.failedTitle') : t(lang, 'importProg.runningTitle')}</DialogTitle>
        </DialogHeader>
        {isError ? (
          <div className="space-y-3">
            <p className="text-sm text-destructive">{t(lang, 'importProg.failedDesc')}</p>
            <pre className="max-h-40 overflow-auto rounded border bg-muted p-2 text-xs whitespace-pre-wrap break-all [overflow-wrap:anywhere]">
              {ui.errorDetail || t(lang, 'importProg.noDetail')}
            </pre>
            <Button size="sm" onClick={() => motionStore.closeImportError()}>{t(lang, 'app.close')}</Button>
          </div>
        ) : (
          <div className="space-y-3">
            <Progress value={percent} />
            <p className="text-sm text-muted-foreground">
              {percent}%{ui.indeterminate ? t(lang, 'importProg.indeterminate') : ''}
            </p>
            <p className="text-xs text-muted-foreground">{ui.displayStatus || t(lang, 'importProg.processing')}</p>
          </div>
        )}
      </DialogContent>
    </Dialog>
  )
}
