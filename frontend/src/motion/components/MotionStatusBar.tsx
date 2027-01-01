import {
  RiAlertFill,
  RiDiscFill,
  RiMapPin2Fill,
} from '@remixicon/react'
import { Badge } from '@/components/ui/badge'
import { localizeStageSceneName, t } from '../i18n'
import { useMotionLanguage, useMotionStore } from '../store'

// Studio context header bar: active track, active scene, and resource warnings.
export function MotionStatusBar() {
  const playerTitle = useMotionStore((state) => state.player.title)
  const loadedMotionKey = useMotionStore((state) => state.loaded.motionKey)
  const sourceMissing = useMotionStore((state) => state.loaded.sourceMissing)
  const sourceChanged = useMotionStore((state) => state.loaded.sourceChanged)
  const selectedTitle = useMotionStore((state) => {
    if (state.loaded.motionKey || !state.selectedLibraryKey) return ''
    return state.library.entries.find((entry) => entry.id === state.selectedLibraryKey)?.title ?? ''
  })
  const stageSceneName = useMotionStore((state) => state.stage.sceneName)
  const lang = useMotionLanguage()
  const counts = useMotionStore(s => {
    const slots = s.formation.slots.filter(slot => slot.occupied)
    return slots.length ? slots.filter(slot => slot.hasTrackMotion).length + ' / ' + slots.length : ''
  })
  const boundLabel = lang === 'ja' ? '割当済' : lang === 'en' ? 'Bound' : lang === 'zh-TW' ? '已綁定' : '已绑定'

  let trackName = t(lang, 'app.noTrack')
  if (loadedMotionKey) {
    trackName = playerTitle
  } else if (selectedTitle) {
    trackName = selectedTitle
  }

  return (
    <header
      className="flex min-h-[38px] shrink-0 items-center gap-3 border-b border-border/60 bg-card/50 px-5 py-2 text-xs"
      data-testid="motion-status-bar"
    >
      {(sourceMissing || sourceChanged) && (
        <Badge variant="warning" className="gap-1 rounded-[4px]">
          <RiAlertFill className="size-3.5" />
          <span>{sourceMissing ? t(lang, 'app.sourceMissingBadge') : t(lang, 'app.sourceChangedBadge')}</span>
        </Badge>
      )}

      <span className="hidden items-center gap-1.5 text-muted-foreground lg:inline-flex">
        <RiDiscFill className="size-3.5 shrink-0" />
        <span className="max-w-[200px] truncate">{t(lang, 'app.trackPrefix')}: {trackName}</span>
      </span>

      <span className="ml-auto" />
      {counts && <span className="inline-flex shrink-0 items-center gap-1.5 text-muted-foreground">
        <span className="size-1.5 rounded-full bg-primary" />{boundLabel}
        <span className="font-medium tabular-nums text-foreground">{counts}</span>
      </span>}
      {stageSceneName && (
        <span className="hidden items-center gap-1 rounded-full bg-muted px-2 py-0.5 text-muted-foreground sm:inline-flex">
          <RiMapPin2Fill className="size-3.5" />
          <span className="max-w-[140px] truncate">{localizeStageSceneName(lang, stageSceneName)}</span>
        </span>
      )}
    </header>
  )
}
