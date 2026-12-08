import { Button } from '@/components/ui/button'
import { Dialog, DialogContent, DialogHeader, DialogTitle } from '@/components/ui/dialog'
import { Progress } from '@/components/ui/progress'
import { t } from '../i18n'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'

// Global import progress modal (fix-issue-5 semantics): visible across pages,
// 550ms minimum display, 250ms stale-success guard, error detail box.
export function ImportProgressModal() {
  const ui = useMotionStore((state) => state.importUi)
  const lang = useMotionLanguage()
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
