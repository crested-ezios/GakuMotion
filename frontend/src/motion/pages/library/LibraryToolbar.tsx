import * as React from 'react'
import {
  RiAddFill,
  RiFilter2Fill,
  RiFolderOpenFill,
  RiMoreFill,
  RiRefreshFill,
  RiSearchLine,
} from '@remixicon/react'
import { Button } from '@/components/ui/button'
import {
  DropdownMenu,
  DropdownMenuCheckboxItem,
  DropdownMenuContent,
  DropdownMenuLabel,
  DropdownMenuSeparator,
  DropdownMenuTrigger,
} from '@/components/ui/dropdown-menu'
import { Input } from '@/components/ui/input'
import { Popover, PopoverContent, PopoverTrigger } from '@/components/ui/popover'
import { cn } from '@/lib/utils'
import { libraryFilterLabel, t } from '../../i18n'
import type { LibraryEntry, LibraryState, LoadedState } from '../../protocol'
import { motionStore, useMotionLanguage, type LibraryFilter, type LibrarySort } from '../../store'
import { PendingBadge } from '../../components/Unsupported'

const FILTER_VALUES: readonly LibraryFilter[] = ['all', 'group', 'camera', 'audio', 'facial', 'motionOnly']

export function filterAndSortEntries(
  entries: LibraryEntry[],
  search: string,
  filter: LibraryFilter,
  sort: LibrarySort,
): LibraryEntry[] {
  const needle = search.trim().toLowerCase()
  const filtered = entries.filter((entry) => {
    if (
      needle &&
      !entry.title.toLowerCase().includes(needle) &&
      !entry.id.toLowerCase().includes(needle) &&
      !(entry.subtitle ?? '').toLowerCase().includes(needle)
    ) {
      return false
    }
    if (filter === 'group') return Boolean(entry.isGroup)
    if (filter === 'camera') return entry.hasCamera
    if (filter === 'audio') return entry.hasAudio
    if (filter === 'facial') return entry.hasFacial
    if (filter === 'motionOnly') return entry.hasMotion && !entry.hasCamera && !entry.hasAudio && !entry.hasFacial
    return true
  })
  if (sort === 'default') return filtered
  const copy = [...filtered]
  if (sort === 'title') copy.sort((a, b) => a.title.localeCompare(b.title, 'zh-CN'))
  else if (sort === 'durationDesc') copy.sort((a, b) => b.durationSeconds - a.durationSeconds)
  else if (sort === 'durationAsc') copy.sort((a, b) => a.durationSeconds - b.durationSeconds)
  return copy
}

export function LibraryToolbar({
  library,
  loaded,
  visibleCount,
  search,
  filter,
  dropNotice,
  playlistNotice,
  busy,
  supports,
}: {
  library: LibraryState
  loaded: LoadedState
  visibleCount: number
  search: string
  filter: LibraryFilter
  dropNotice: string
  playlistNotice: string
  busy: boolean
  supports: (method: string) => boolean
}) {
  const lang = useMotionLanguage()
  const [moreMenuOpen, setMoreMenuOpen] = React.useState(false)

  return (
    <>
      {/* Header Strip: Single primary CTA + icon overflow menu */}
      <div data-gm-module="catalog" className="flex flex-wrap items-center justify-between gap-2.5" onClick={(event) => event.stopPropagation()}>
        <div className="flex items-baseline gap-2.5">
          <h1 className="text-title font-semibold tracking-tight text-foreground">{t(lang, 'library.title')}</h1>
          <span
            className="rounded-[4px] bg-muted/70 px-2 py-0.5 text-xs tabular-nums text-muted-foreground"
            data-testid="library-count"
          >
            {t(lang, 'library.count', { visible: visibleCount, total: library.entries.length })}
          </span>
        </div>

        <div className="flex items-center gap-2">
          <Button
            variant="default"
            size="sm"
            className="h-[var(--gaku-control-height,34px)] px-3.5 text-sm"
            disabled={busy}
            onClick={() => void motionStore.openImportNew([])}
          >
            <RiAddFill className="size-4" />
            {t(lang, 'library.add')}
          </Button>

          <Popover open={moreMenuOpen} onOpenChange={setMoreMenuOpen}>
            <PopoverTrigger
              render={
                <Button
                  type="button"
                  variant="secondary"
                  size="icon"
                  className="size-[var(--gaku-control-height,34px)]"
                  aria-label={t(lang, 'library.moreAria')}
                  title={t(lang, 'library.moreTitle')}
                >
                  <RiMoreFill className="size-4" />
                </Button>
              }
            />
            <PopoverContent side="bottom" align="end" className="w-48 p-1">
              <button
                type="button"
                disabled={busy || !supports('library.refresh')}
                onClick={() => {
                  setMoreMenuOpen(false)
                  void motionStore.refreshLibrary()
                }}
                className="flex w-full items-center gap-2 rounded px-2.5 py-1.5 text-left text-sm text-foreground transition-colors hover:bg-accent disabled:pointer-events-none disabled:opacity-45"
              >
                <RiRefreshFill className={cn('size-3.5 text-muted-foreground', library.refreshing && 'animate-spin')} />
                <span>{library.refreshing ? t(lang, 'library.refreshing') : t(lang, 'library.refresh')}</span>
              </button>
              <button
                type="button"
                disabled={!supports('library.openFolder')}
                onClick={() => {
                  setMoreMenuOpen(false)
                  void motionStore.openLibraryFolder()
                }}
                className="flex w-full items-center gap-2 rounded px-2.5 py-1.5 text-left text-sm text-foreground transition-colors hover:bg-accent disabled:pointer-events-none disabled:opacity-45"
              >
                <RiFolderOpenFill className="size-3.5 text-muted-foreground" />
                <span>{t(lang, 'library.openFolder')}</span>
              </button>
              <button
                type="button"
                disabled={loaded.motionKey === '' || loaded.sourceMissing || busy || !supports('player.reload')}
                onClick={() => {
                  setMoreMenuOpen(false)
                  void motionStore.reloadMotion()
                }}
                className="flex w-full items-center gap-2 rounded px-2.5 py-1.5 text-left text-sm text-foreground transition-colors hover:bg-accent disabled:pointer-events-none disabled:opacity-45"
              >
                <RiRefreshFill className="size-3.5 text-muted-foreground" />
                <span>{t(lang, 'library.reloadCurrent')}</span>
              </button>
            </PopoverContent>
          </Popover>

          {!supports('library.import') && <PendingBadge />}
        </div>
      </div>

      {/* Notices */}
      {(dropNotice || library.notice || (playlistNotice && playlistNotice !== library.notice) || loaded.sourceMissing || loaded.sourceChanged) && (
        <div className="space-y-1" onClick={(event) => event.stopPropagation()}>
          {dropNotice && (
            <p className="rounded-md border border-warning/35 bg-warning/10 px-2.5 py-1.5 text-xs text-warning" data-testid="library-drop-notice">
              {dropNotice}
            </p>
          )}
          {library.notice && (
            <p className="rounded-md bg-card px-2.5 py-1.5 text-xs text-muted-foreground">{library.notice}</p>
          )}
          {playlistNotice && playlistNotice !== library.notice && (
            <p
              className={cn(
                'rounded-md border px-2.5 py-1.5 text-xs',
                /失败|错误|failed|error/i.test(playlistNotice)
                  ? 'border-destructive/40 bg-destructive/10 text-destructive'
                  : 'border-primary/30 bg-primary/10 text-primary',
              )}
            >
              {playlistNotice}
            </p>
          )}
          {loaded.sourceMissing && (
            <p className="rounded-md border border-warning/40 bg-warning/10 px-2.5 py-1.5 text-xs text-warning">
              {t(lang, 'library.sourceMissingWarn')}
            </p>
          )}
          {!loaded.sourceMissing && loaded.sourceChanged && (
            <p className="rounded-md border border-warning/40 bg-warning/10 px-2.5 py-1.5 text-xs text-warning">
              {t(lang, 'library.sourceChangedWarn')}
            </p>
          )}
        </div>
      )}

      {/* Search + Funnel Dropdown Filter Toolbar */}
      <div data-gm-module="search" className="flex items-center gap-2" onClick={(event) => event.stopPropagation()}>
        <div className="relative min-w-[220px] flex-1 sm:max-w-[280px]">
          <RiSearchLine className="pointer-events-none absolute left-3 top-1/2 size-4 -translate-y-1/2 text-muted-foreground" />
          <Input
            data-testid="library-search-input"
            className="h-[var(--gaku-control-height,34px)] rounded-md pl-9 pr-14 text-sm"
            placeholder={t(lang, 'library.searchPlaceholder')}
            aria-label={t(lang, 'library.searchAria')}
            value={search}
            onChange={(event) => motionStore.setLibrarySearch(event.target.value)}
          />
          {search !== '' && (
            <Button
              type="button"
              variant="ghost"
              size="sm"
              className="absolute right-1.5 top-1/2 h-6 -translate-y-1/2 px-2 text-xs"
              onClick={() => motionStore.setLibrarySearch('')}
            >
              {t(lang, 'app.clear')}
            </Button>
          )}
        </div>

        <DropdownMenu>
          <DropdownMenuTrigger
            render={
              <Button
                type="button"
                variant={filter !== 'all' ? 'secondary' : 'ghost'}
                size="icon"
                className={cn(
                  'relative size-[var(--gaku-control-height,34px)]',
                  filter !== 'all' ? 'text-primary' : 'text-muted-foreground hover:text-foreground',
                )}
                aria-label={t(lang, 'library.filterAria')}
              >
                <RiFilter2Fill className="size-4" />
                {filter !== 'all' && (
                  <span aria-hidden="true" className="absolute right-1.5 top-1.5 size-1.5 rounded-full bg-primary" />
                )}
              </Button>
            }
          />
          <DropdownMenuContent align="end">
            <DropdownMenuLabel>{t(lang, 'library.filterLabel')}</DropdownMenuLabel>
            <DropdownMenuSeparator />
            {FILTER_VALUES.map((value) => (
              <DropdownMenuCheckboxItem
                key={value}
                checked={filter === value}
                onCheckedChange={() =>
                  motionStore.setLibraryFilter(filter === value && value !== 'all' ? 'all' : value)
                }
              >
                {libraryFilterLabel(lang, value)}
              </DropdownMenuCheckboxItem>
            ))}
          </DropdownMenuContent>
        </DropdownMenu>
      </div>
    </>
  )
}
