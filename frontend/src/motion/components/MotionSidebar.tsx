import {
  RiFilmFill,
  RiCameraFill,
  RiRefreshFill,
  RiFlaskFill,
  RiMusic2Fill,
  RiPlayList2Fill,
  RiSettings3Fill,
  RiSparkling2Fill,
  RiVideoFill,
  type RemixiconComponentType,
} from '@remixicon/react'
import wordmarkDark from '../../assets/gakumotion-wordmark-dark.svg'
import wordmarkLight from '../../assets/gakumotion-wordmark-light.svg'
import { Button } from '@/components/ui/button'
import { cn } from '@/lib/utils'
import { t, type I18nKey } from '../i18n'
import { motionStore, useMotionLanguage, useMotionStore, type MotionPage } from '../store'

const PRIMARY_NAV: Array<{ page: MotionPage; labelKey: I18nKey; icon: RemixiconComponentType }> = [
  { page: 'library', labelKey: 'nav.library', icon: RiPlayList2Fill },
  { page: 'motion', labelKey: 'nav.motion', icon: RiMusic2Fill },
  { page: 'camera', labelKey: 'nav.camera', icon: RiCameraFill },
  { page: 'stage', labelKey: 'nav.stage', icon: RiSparkling2Fill },
  { page: 'capture', labelKey: 'nav.capture', icon: RiVideoFill },
]

export function MotionSidebar() {
  const activePage = useMotionStore((state) => state.page)
  const developerMode = useMotionStore((state) => state.developerMode)
  const libraryCount = useMotionStore((state) => state.library.entries.length)
  const theme = useMotionStore((state) => state.appearance?.theme ?? 0)
  const lang = useMotionLanguage()
  const isLightTheme = theme === 2 || theme === 3

  const live = useMotionStore(s => s.permission.liveTakeover)

  const renderItem = (page: MotionPage, label: string, Icon: RemixiconComponentType, badgeText?: string) => {
    const active = activePage === page
    return (
      <Button
        key={page}
        variant="ghost"
        aria-label={label}
        aria-current={active ? 'page' : undefined}
        onClick={() => motionStore.setPage(page)}
        className={cn(
          'relative h-10 w-full justify-start gap-3 rounded-lg px-3 text-base transition-colors',
          active
            ? 'bg-primary/10 font-semibold text-primary'
            : 'font-normal text-sidebar-foreground/85 hover:bg-foreground/[0.06] hover:text-sidebar-foreground',
        )}
      >
        {active && (
          <span
            aria-hidden="true"
            className="absolute left-0 top-2 bottom-2 w-[3px] rounded-r bg-primary"
          />
        )}
        <Icon className={cn('size-[18px] shrink-0', active ? 'text-primary' : 'text-muted-foreground')} />
        <span className="truncate">{label}</span>
        {badgeText && (
          <span
            aria-hidden="true"
            className={cn(
              'ml-auto rounded-[4px] px-1.5 py-0.5 text-micro font-medium leading-none tabular-nums',
              active ? 'bg-primary/15 text-primary' : 'text-muted-foreground',
            )}
          >
            {badgeText}
          </span>
        )}
      </Button>
    )
  }

  return (
    <nav
      className="flex w-[192px] shrink-0 flex-col overflow-y-auto border-r border-border/60 bg-sidebar px-3 py-3"
      aria-label={t(lang, 'nav.mainAria')}
      data-testid="motion-sidebar"
    >
      {/* Brand header — original ImGui Light / Dark wordmark */}
      <div className="mb-4 flex items-center gap-1 border-b border-border/60 pb-3">
        <img
          src={isLightTheme ? wordmarkLight : wordmarkDark}
          alt="GakuMotion"
          className="h-11 min-w-0 max-w-[132px] select-none object-contain"
          draggable={false}
        />
        <Button variant="ghost" size="icon" className="ml-auto size-8 shrink-0 text-muted-foreground"
          title={t(lang, 'motion.refreshUi')} aria-label={t(lang, 'motion.refreshUi')}
          onClick={() => {
            try {
              sessionStorage.setItem('gakumotion.reload.page', activePage)
              if (activePage === 'motion') {
                const tab = document.querySelector('[data-motion-panel]')?.getAttribute('data-motion-panel')
                sessionStorage.setItem('gakumotion.reload.motionPanel', tab ?? 'edit')
              }
            } catch { /* Refresh is still available without storage. */ }
            window.location.reload()
          }}>
          <RiRefreshFill className="size-4" aria-hidden="true" />
        </Button>
      </div>

      {/* Music & Stage workspace */}
      <div className="px-2.5 pb-1.5 text-xs font-medium tracking-wider text-muted-foreground">
        {t(lang, 'nav.workspace')}
      </div>
      <div className="flex flex-col gap-1">
        {PRIMARY_NAV.map((item) =>
          renderItem(
            item.page,
            t(lang, item.labelKey),
            item.icon,
            item.page === 'library' && libraryCount > 0 ? String(libraryCount) : undefined,
          ),
        )}
      </div>

      {/* System & developer bottom rail */}
      <div className="mt-auto space-y-1 border-t border-border/60 pt-3">
        {live && renderItem('live', t(lang, 'performance.live'), RiFilmFill)}
        {renderItem('settings', t(lang, 'nav.settings'), RiSettings3Fill)}
        {developerMode && renderItem('developer', t(lang, 'nav.developer'), RiFlaskFill)}
      </div>
    </nav>
  )
}
