import { RiToolsFill } from '@remixicon/react'
import { Badge } from '@/components/ui/badge'
import { cn } from '@/lib/utils'
import { t } from '../i18n'
import { useMotionLanguage } from '../store'

// Marks a control whose native bridge method is not implemented yet. The UI
// never pretends success for these: controls stay disabled and labeled.
export function PendingBadge({ className, label }: { className?: string; label?: string }) {
  const lang = useMotionLanguage()
  return (
    <Badge
      variant="outline"
      className={cn('border-warning/60 bg-warning/10 text-warning text-micro px-1.5 py-0', className)}
      title={t(lang, 'app.pendingMigrationTitle')}
    >
      {label ?? t(lang, 'app.pendingMigration')}
    </Badge>
  )
}

export function UnsupportedPanel({
  title,
  description,
  methods,
  className,
}: {
  title: string
  description?: string
  methods?: string[]
  className?: string
}) {
  const lang = useMotionLanguage()
  return (
    <div className={cn('rounded-md border border-dashed border-border bg-muted/30 p-4', className)} data-testid="unsupported-panel">
      <div className="flex items-center gap-2">
        <RiToolsFill className="size-4 text-warning" />
        <span className="text-sm font-medium">{title}</span>
        <PendingBadge label={t(lang, 'app.pendingMigrationFull')} />
      </div>
      {description && <p className="mt-2 text-sm text-muted-foreground">{description}</p>}
      {methods && methods.length > 0 && (
        <p className="mt-2 text-xs text-muted-foreground">
          {t(lang, 'app.waitingNativeMethods')}<code className="font-mono">{methods.join(', ')}</code>
        </p>
      )}
    </div>
  )
}
