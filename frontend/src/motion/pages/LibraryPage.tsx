import * as React from 'react'
import {
  RiAddFill,
  RiArrowDownFill,
  RiArrowUpDownFill,
  RiArrowUpFill,
  RiDeleteBinFill,
  RiEyeFill,
  RiImageEditFill,
  RiPauseFill,
  RiPencilFill,
  RiPlayFill,
} from '@remixicon/react'
import {
  AlertDialog,
  AlertDialogAction,
  AlertDialogCancel,
  AlertDialogContent,
  AlertDialogDescription,
  AlertDialogFooter,
  AlertDialogHeader,
  AlertDialogTitle,
} from '@/components/ui/alert-dialog'
import { Button } from '@/components/ui/button'
import { t } from '../i18n'
import type { LibraryEntry } from '../protocol'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { ContextMenu, type ContextMenuEntry } from '../components/ContextMenu'
import { CoverEditorModal } from '../components/CoverEditorModal'
import { ImportDialog } from './ImportDialog'
import { LibraryRow } from './library/LibraryRow'
import { LibraryToolbar, filterAndSortEntries } from './library/LibraryToolbar'

const ROW_HEIGHT = 56
const ROW_GAP = 4
const ROW_STRIDE = ROW_HEIGHT + ROW_GAP
const OVERSCAN = 5
const WINDOW_BAND = 2
const VIRTUALIZE_THRESHOLD = 25
const VIRTUAL_ROW_STYLE: React.CSSProperties = { height: ROW_HEIGHT }

function computeVisibleRange(
  scrollTop: number,
  viewportHeight: number,
  totalCount: number,
): { start: number; end: number } {
  if (totalCount <= 0) return { start: 0, end: 0 }
  const effectiveHeight = viewportHeight > 0 ? viewportHeight : 480
  const rawStart = Math.max(0, Math.floor(scrollTop / ROW_STRIDE) - OVERSCAN)
  const rawEnd = Math.min(totalCount, Math.ceil((scrollTop + effectiveHeight) / ROW_STRIDE) + OVERSCAN)
  // Quantize to 2-row bands so steady scrolling only re-renders when crossing a band boundary.
  const start = Math.floor(rawStart / WINDOW_BAND) * WINDOW_BAND
  const end = Math.min(totalCount, Math.ceil(rawEnd / WINDOW_BAND) * WINDOW_BAND)
  return { start, end }
}

export function LibraryPage() {
  const lang = useMotionLanguage()
  const library = useMotionStore((state) => state.library)
  const loaded = useMotionStore((state) => state.loaded)
  const playerState = useMotionStore((state) => state.player.state)
  const selectedKey = useMotionStore((state) => state.selectedLibraryKey)
  const search = useMotionStore((state) => state.librarySearch)
  const filter = useMotionStore((state) => state.libraryFilter)
  const sort = useMotionStore((state) => state.librarySort)
  const pendingDelete = useMotionStore((state) => state.pendingDelete)
  const playlistNotice = useMotionStore((state) => state.playlist.notice)
  const dropNotice = useMotionStore((state) => state.dropNotice)
  const importFormOpen = useMotionStore((state) => state.importForm.open)
  const importUiVisible = useMotionStore((state) => state.importUi.visible)
  const coverEditorOpen = useMotionStore((state) => state.coverEditor.open)
  const dialogBusy = useMotionStore((state) => state.dialogBusy)
  const injectionAllowed = useMotionStore((state) => state.permission.injectionAllowed)
  const capabilities = useMotionStore((state) => state.capabilities)
  const importBusy = useMotionStore((state) => state.importProgress?.active === true)

  const [contextMenu, setContextMenu] = React.useState<{
    open: boolean
    x: number
    y: number
    entry: LibraryEntry | null
  }>({ open: false, x: 0, y: 0, entry: null })

  const supports = React.useCallback((method: string) => capabilities.includes(method), [capabilities])
  const busy = library.refreshing || importBusy

  React.useEffect(() => {
    motionStore.retainDropWatch()
    return () => motionStore.releaseDropWatch()
  }, [capabilities])

  React.useEffect(() => {
    motionStore.syncDropTarget()
  }, [injectionAllowed, importFormOpen, importUiVisible, coverEditorOpen, dialogBusy, busy, pendingDelete])

  const visibleEntries = React.useMemo(
    () => filterAndSortEntries(library.entries, search, filter, sort),
    [library.entries, search, filter, sort],
  )

  // Windowing for libraries larger than VIRTUALIZE_THRESHOLD.
  const scrollRef = React.useRef<HTMLDivElement>(null)
  const viewportHeightRef = React.useRef(480)
  const scrollRafRef = React.useRef<number | null>(null)
  const [scrollRange, setScrollRange] = React.useState<{ start: number; end: number }>({ start: 0, end: 24 })

  const visibleCount = visibleEntries.length
  const virtualize = visibleCount > VIRTUALIZE_THRESHOLD
  const hasTable = visibleCount > 0
  const visibleCountRef = React.useRef(visibleCount)
  const virtualizeRef = React.useRef(virtualize)
  visibleCountRef.current = visibleCount
  virtualizeRef.current = virtualize

  const syncScrollWindow = React.useCallback((totalCount: number, isVirtualized: boolean) => {
    if (!isVirtualized) return
    const el = scrollRef.current
    const scrollTop = el ? el.scrollTop : 0
    const height = el && el.clientHeight > 0 ? el.clientHeight : viewportHeightRef.current
    viewportHeightRef.current = height
    const next = computeVisibleRange(scrollTop, height, totalCount)
    setScrollRange((prev) => (prev.start === next.start && prev.end === next.end ? prev : next))
  }, [])

  React.useEffect(() => {
    if (!hasTable) return
    const element = scrollRef.current
    if (!element) return
    const update = () => {
      if (element.clientHeight > 0) viewportHeightRef.current = element.clientHeight
      syncScrollWindow(visibleCountRef.current, virtualizeRef.current)
    }
    const observer = new ResizeObserver(update)
    observer.observe(element)
    update()
    return () => observer.disconnect()
  }, [hasTable, syncScrollWindow])

  React.useEffect(() => {
    syncScrollWindow(visibleCount, virtualize)
  }, [visibleCount, virtualize, syncScrollWindow])

  React.useEffect(
    () => () => {
      if (scrollRafRef.current !== null) {
        cancelAnimationFrame(scrollRafRef.current)
        scrollRafRef.current = null
      }
    },
    [],
  )

  const handleTableScroll = React.useCallback(() => {
    if (!virtualizeRef.current) return
    if (scrollRafRef.current !== null) return
    scrollRafRef.current = requestAnimationFrame(() => {
      scrollRafRef.current = null
      syncScrollWindow(visibleCountRef.current, virtualizeRef.current)
    })
  }, [syncScrollWindow])

  const startIndex = virtualize ? Math.min(scrollRange.start, visibleCount) : 0
  const endIndex = virtualize ? Math.min(scrollRange.end, visibleCount) : visibleCount
  const rendered = React.useMemo(
    () => visibleEntries.slice(startIndex, endIndex),
    [visibleEntries, startIndex, endIndex],
  )

  const deleteChanged = motionStore.deleteGuardChanged()

  const handlePlayEntry = React.useCallback((entry: LibraryEntry) => {
    const st = motionStore.getState()
    if (st.loaded.motionKey === entry.id && (st.player.state === 'paused' || st.player.state === 'preview')) {
      void motionStore.play()
    } else {
      void motionStore.selectMotion(entry.id, true)
    }
  }, [])

  const handleRowSelect = React.useCallback((id: string) => {
    motionStore.selectLibrary(id)
  }, [])

  const handleRowDoubleClick = React.useCallback((id: string) => {
    void motionStore.selectMotion(id, true)
  }, [])

  const handleRowContextMenu = React.useCallback(
    (event: React.MouseEvent<HTMLDivElement>, entry: LibraryEntry) => {
      event.preventDefault()
      motionStore.selectLibrary(entry.id)
      setContextMenu({ open: true, x: event.clientX, y: event.clientY, entry })
    },
    [],
  )

  const handleRowPause = React.useCallback(() => {
    void motionStore.pause()
  }, [])

  const handleRowPreview = React.useCallback((id: string) => {
    void motionStore.selectMotion(id, false)
  }, [])

  const handleRowEdit = React.useCallback((id: string) => {
    void motionStore.openImportEdit(id)
  }, [])

  const handleRowDelete = React.useCallback((id: string) => {
    motionStore.requestDelete(id)
  }, [])

  const cycleTitleSort = () => {
    motionStore.setLibrarySort(sort === 'title' ? 'default' : 'title')
  }

  const cycleDurationSort = () => {
    if (sort === 'durationDesc') motionStore.setLibrarySort('durationAsc')
    else if (sort === 'durationAsc') motionStore.setLibrarySort('default')
    else motionStore.setLibrarySort('durationDesc')
  }

  const contextItems = React.useMemo<ContextMenuEntry[]>(() => {
    const entry = contextMenu.entry
    if (!entry) return []
    const isPlaying = loaded.motionKey === entry.id && playerState === 'playing'
    return [
      isPlaying
        ? {
            id: 'pause',
            label: t(lang, 'library.ctx.pause'),
            icon: <RiPauseFill className="size-4" />,
            disabled: busy || !supports('player.pause'),
            onSelect: () => void motionStore.pause(),
          }
        : {
            id: 'play',
            label: t(lang, 'library.ctx.play'),
            icon: <RiPlayFill className="size-4" />,
            disabled: busy || !supports('library.select'),
            onSelect: () => handlePlayEntry(entry),
          },
      {
        id: 'preview',
        label: t(lang, 'library.ctx.preview'),
        icon: <RiEyeFill className="size-4" />,
        disabled: busy || !supports('library.select'),
        onSelect: () => void motionStore.selectMotion(entry.id, false),
      },
      {
        id: 'edit',
        label: t(lang, 'library.ctx.edit'),
        icon: <RiPencilFill className="size-4" />,
        disabled: busy || !supports('library.startEdit'),
        onSelect: () => void motionStore.openImportEdit(entry.id),
      },
      {
        id: 'cover',
        label: t(lang, 'library.ctx.cover'),
        icon: <RiImageEditFill className="size-4" />,
        disabled: busy,
        onSelect: () => motionStore.openCoverEditorForTrack(entry.id, 'library'),
      },
      { type: 'separator', id: 'sep-1' },
      {
        id: 'delete',
        label: t(lang, 'library.ctx.delete'),
        icon: <RiDeleteBinFill className="size-4" />,
        destructive: true,
        disabled: busy || !supports('library.delete'),
        onSelect: () => motionStore.requestDelete(entry.id),
      },
    ]
  }, [contextMenu.entry, loaded.motionKey, playerState, busy, capabilities, lang])

  return (
    <div
      className="flex h-full flex-col gap-3"
      data-gm-group="library" data-testid="library-page"
      onClick={() => motionStore.selectLibrary(null)}
    >
      <LibraryToolbar
        library={library}
        loaded={loaded}
        visibleCount={visibleEntries.length}
        search={search}
        filter={filter}
        dropNotice={dropNotice}
        playlistNotice={playlistNotice}
        busy={busy}
        supports={supports}
      />

      {/* Implicit Borderless List (horizontal padding prevents left/right card shadow clipping) */}
      {library.entries.length === 0 ? (
        <div
          data-gm-module="songs" className="flex flex-1 flex-col items-center justify-center gap-3 rounded-lg border border-dashed bg-card/40 p-8 text-center"
          onClick={(event) => event.stopPropagation()}
        >
          <p className="text-sm font-medium text-foreground">{t(lang, 'library.emptyTitle')}</p>
          <Button size="sm" disabled={busy} onClick={() => void motionStore.openImportNew([])}>
            <RiAddFill className="size-4" />
            {t(lang, 'library.emptyAction')}
          </Button>
        </div>
      ) : visibleEntries.length === 0 ? (
        <div
          data-gm-module="songs" className="flex flex-1 flex-col items-center justify-center gap-2 rounded-lg border border-dashed bg-card/40 p-8 text-center"
          onClick={(event) => event.stopPropagation()}
        >
          <p className="text-sm text-muted-foreground">{t(lang, 'library.noMatches')}</p>
          <Button
            variant="outline"
            size="sm"
            onClick={() => {
              motionStore.setLibrarySearch('')
              motionStore.setLibraryFilter('all')
            }}
          >
            {t(lang, 'library.resetFilters')}
          </Button>
        </div>
      ) : (
        <div
          ref={scrollRef}
          role="table"
          aria-label={t(lang, 'library.tableAria')}
          className="-mx-2 min-h-0 flex-1 overflow-y-auto px-2"
          onScroll={handleTableScroll}
          onClick={() => motionStore.selectLibrary(null)}
          data-gm-module="songs" data-testid="library-table-scroll"
        >
          {/* Minimal Implicit Header */}
          <div
            role="row"
            onClick={(event) => event.stopPropagation()}
            className="sticky top-0 z-10 flex items-center gap-3.5 bg-background px-3 py-2 text-xs font-medium text-muted-foreground"
          >
            <div role="columnheader" className="w-8 shrink-0 text-center">
              #
            </div>
            <div role="columnheader" className="min-w-0 flex-1">
              <button
                type="button"
                onClick={cycleTitleSort}
                className="inline-flex items-center gap-1 rounded px-1 py-0.5 text-xs font-medium text-muted-foreground transition-colors hover:text-foreground"
              >
                <span>{t(lang, 'library.colTitle')}</span>
                {sort === 'title' ? (
                  <RiArrowUpFill className="size-3.5 text-primary" />
                ) : (
                  <RiArrowUpDownFill className="size-3.5 opacity-55" />
                )}
              </button>
            </div>
            <div role="columnheader" className="hidden w-[220px] shrink-0 sm:block">
              {t(lang, 'library.colTracks')}
            </div>
            <div role="columnheader" className="w-16 shrink-0 text-right">
              <button
                type="button"
                onClick={cycleDurationSort}
                className="inline-flex items-center justify-end gap-1 rounded px-1 py-0.5 text-xs font-medium text-muted-foreground transition-colors hover:text-foreground"
              >
                <span>{t(lang, 'library.colDuration')}</span>
                {sort === 'durationDesc' ? (
                  <RiArrowDownFill className="size-3.5 text-primary" />
                ) : sort === 'durationAsc' ? (
                  <RiArrowUpFill className="size-3.5 text-primary" />
                ) : (
                  <RiArrowUpDownFill className="size-3.5 opacity-55" />
                )}
              </button>
            </div>
          </div>

          <div role="rowgroup" className="space-y-1 py-1.5">
            {virtualize && startIndex > 0 && (
              <div aria-hidden style={{ height: startIndex * ROW_STRIDE - ROW_GAP }} />
            )}
            {rendered.map((entry, idx) => (
              <LibraryRow
                key={entry.id}
                entry={entry}
                index={startIndex + idx}
                selected={selectedKey === entry.id}
                loadedStatus={loaded.motionKey === entry.id ? playerState : null}
                busy={busy}
                canSelect={supports('library.select')}
                canPause={supports('player.pause')}
                canEdit={supports('library.startEdit')}
                canDelete={supports('library.delete')}
                style={virtualize ? VIRTUAL_ROW_STYLE : undefined}
                onSelect={handleRowSelect}
                onDoubleClick={handleRowDoubleClick}
                onContextMenu={handleRowContextMenu}
                onPlay={handlePlayEntry}
                onPause={handleRowPause}
                onPreview={handleRowPreview}
                onEdit={handleRowEdit}
                onDelete={handleRowDelete}
              />
            ))}
            {virtualize && endIndex < visibleCount && (
              <div aria-hidden style={{ height: Math.max(0, (visibleCount - endIndex) * ROW_STRIDE - ROW_GAP) }} />
            )}
          </div>
        </div>
      )}

      {/* Row Right-Click Context Menu */}
      <ContextMenu
        open={contextMenu.open}
        x={contextMenu.x}
        y={contextMenu.y}
        items={contextItems}
        onClose={() => setContextMenu((prev) => ({ ...prev, open: false }))}
        testId="library-context-menu"
      />

      {/* Single Delete Confirmation */}
      <AlertDialog
        open={pendingDelete !== null}
        onOpenChange={(open) => {
          if (!open) motionStore.cancelDelete()
        }}
      >
        <AlertDialogContent
          className="flex max-h-[85vh] w-[calc(100vw-2rem)] max-w-lg flex-col gap-0 overflow-hidden p-0"
          data-testid="delete-dialog"
        >
          <AlertDialogHeader className="shrink-0 border-b border-border/60 px-5 pt-5 pb-3">
            <AlertDialogTitle>{t(lang, 'library.deleteTitle')}</AlertDialogTitle>
          </AlertDialogHeader>
          <div className="min-h-0 flex-1 overflow-y-auto px-5 py-4">
            <AlertDialogDescription render={<div />} className="min-w-0 space-y-2.5 text-sm text-muted-foreground">
              <p className="min-w-0 break-all [overflow-wrap:anywhere]">
                {t(lang, 'library.deleteTarget')}<span className="font-medium text-foreground">{pendingDelete?.key}</span>
              </p>
              <div className="min-w-0 space-y-1">
                <p>{t(lang, 'library.deleteScope')}</p>
                <p className="min-w-0 rounded-md border border-border/60 bg-muted/40 px-2.5 py-1.5 font-mono text-xs text-foreground break-all [overflow-wrap:anywhere]">
                  {pendingDelete?.directory}
                </p>
              </div>
              <p>{t(lang, 'library.deleteIrreversible')}</p>
              {deleteChanged && <p className="text-warning">{t(lang, 'library.deleteStale')}</p>}
            </AlertDialogDescription>
          </div>
          <AlertDialogFooter className="shrink-0 border-t border-border/60 bg-background px-5 py-3.5">
            <AlertDialogCancel onClick={() => motionStore.cancelDelete()}>{t(lang, 'library.deleteCancel')}</AlertDialogCancel>
            <AlertDialogAction
              disabled={deleteChanged || busy}
              onClick={(event) => {
                event.preventDefault()
                void motionStore.confirmDelete()
              }}
            >
              {t(lang, 'library.deleteConfirm')}
            </AlertDialogAction>
          </AlertDialogFooter>
        </AlertDialogContent>
      </AlertDialog>

      <ImportDialog />
      <CoverEditorModal owner="library" />
    </div>
  )
}
