import { t } from '../i18n'
import { useMotionLanguage, useMotionStore } from '../store'

export function DropOverlay() {
  const drop = useMotionStore((state) => state.drop)
  const coverEditorOpen = useMotionStore((state) => state.coverEditor.open)
  const lang = useMotionLanguage()
  if (coverEditorOpen || drop.visual === 'none') return null
  const isHover = drop.visual === 'hover'
  const isInvalid = drop.visual === 'invalid'
  return (
    <div
      className={`pointer-events-none absolute inset-2 z-40 flex flex-col items-center justify-center gap-1 rounded-lg border-2 border-dashed ${
        isHover ? 'border-primary bg-primary/10' : isInvalid ? 'border-destructive bg-destructive/10' : 'border-muted-foreground/40 bg-muted/20'
      }`}
      data-testid="drop-overlay"
    >
      <p className="text-md font-medium">
        {isInvalid
          ? t(lang, 'drop.invalid')
          : isHover
            ? t(lang, 'drop.accept', { count: drop.accepted })
            : t(lang, 'drop.prompt')}
      </p>
      {drop.fileCount > 0 && (
        <p className="text-xs text-muted-foreground">{t(lang, 'drop.fileCount', { count: drop.fileCount })}</p>
      )}
      {(drop.hostElevated || drop.hostBlocked) && (
        <p className="max-w-md px-6 text-center text-xs text-muted-foreground">
          {drop.hostElevated ? t(lang, 'drop.elevated') : t(lang, 'drop.blocked')}
        </p>
      )}
    </div>
  )
}
