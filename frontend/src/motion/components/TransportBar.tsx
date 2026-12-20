import * as React from 'react'
import {
  RiOrderPlayFill,
  RiPauseFill,
  RiPlayFill,
  RiRepeatFill,
  RiRepeatOneFill,
  RiRewindFill,
  RiShuffleFill,
  RiSpeedFill,
  RiSkipBackFill,
  RiStopFill,
} from '@remixicon/react'
import { Button } from '@/components/ui/button'
import { Tooltip, TooltipContent, TooltipProvider, TooltipTrigger } from '@/components/ui/tooltip'
import { cn } from '@/lib/utils'
import { playModeLabel, t } from '../i18n'
import { motionStore, useMotionLanguage, useMotionShallow, useMotionStore } from '../store'
import { validTimeline } from '../time'
import { AlbumCover } from './AlbumCover'
import { CoverEditorModal } from './CoverEditorModal'
import { PendingBadge } from './Unsupported'
import { TransportRightControls } from './transport/TransportRightControls'
import { TransportScrubber } from './transport/TransportScrubber'

function IconTooltip({ label, children }: { label: string; children: React.ReactElement }) {
  return (
    <Tooltip>
      <TooltipTrigger render={children} />
      <TooltipContent side="top">{label}</TooltipContent>
    </Tooltip>
  )
}

function playModeIcon(mode: number) {
  if (mode === 1) return RiRepeatOneFill
  if (mode === 2) return RiRepeatFill
  if (mode === 3) return RiShuffleFill
  return RiOrderPlayFill
}

export function TransportBar() {
  // Subscribe only to low-frequency player fields so 10Hz player.time updates stay isolated in TransportScrubber.
  const player = useMotionShallow((state) => ({
    state: state.player.state,
    title: state.player.title,
    duration: state.player.duration,
    fps: state.player.fps,
    totalFrames: state.player.totalFrames,
    playMode: state.player.playMode,
    speed: state.player.speed,
    volume: state.player.volume,
  }))
  const loaded = useMotionStore((state) => state.loaded)
  const currentEntry = useMotionStore(
    (state) => state.library.entries.find((entry) => entry.id === state.loaded.motionKey) ?? null,
  )
  const libraryRevision = useMotionStore((state) => state.library.revision)
  const musicVolumeSupport = useMotionStore((state) => state.musicVolumeSupport)
  const musicVolumeNotice = useMotionStore((state) => state.musicVolumeNotice)
  const navigationError = useMotionStore((state) => state.navigationError)
  const actionError = useMotionStore((state) => state.actionError)
  const cameraPending = useMotionStore((state) => state.cameraPending)
  const clockRunMode = useMotionStore((state) => state.clock.runMode)
  const audioEffect = useMotionStore((state) => state.audioEffect)
  const capabilities = useMotionStore((state) => state.capabilities)
  const seekStepSeconds = useMotionStore((state) => state.seekStepSeconds)
  const precisionOpen = useMotionStore((state) => state.precisionPanelOpen)
  const precisionJumpOpen = useMotionStore((state) => state.precisionJumpOpen)
  const scrubActive = useMotionStore((state) => state.scrub.active)
  const cameraModeIndex = useMotionStore(() => motionStore.cameraQuickModeIndex())
  const lang = useMotionLanguage()

  const supports = React.useCallback((method: string) => capabilities.includes(method), [capabilities])
  const hasClip = validTimeline(player.totalFrames, player.fps)
  const duration = player.duration > 0 ? player.duration : 0
  const scrubEnabled = hasClip && duration > 0 && supports('player.scrubBegin')
  const transportSupported = supports('player.play')

  const isPlaying = player.state === 'playing'
  const isPaused = player.state === 'paused'
  const isPreview = player.state === 'preview'

  const currentEntryId = currentEntry?.id ?? ''
  const hasCachedCover = useMotionStore((state) =>
    currentEntryId ? Object.prototype.hasOwnProperty.call(state.coverCache, currentEntryId) : true,
  )
  const currentCoverUri = useMotionStore((state) =>
    currentEntryId ? (state.coverCache[currentEntryId] ?? '') : '',
  )
  React.useEffect(() => {
    if (currentEntry && (currentEntry.hasCover || currentEntry.hasAudio) && !hasCachedCover) {
      void motionStore.ensureTrackCover(currentEntry.id)
    }
  }, [currentEntry?.id, currentEntry?.hasCover, currentEntry?.hasAudio, hasCachedCover, libraryRevision])
  const currentSubtitle = React.useMemo(() => {
    if (!currentEntry?.subtitle) return ''
    return currentEntry.subtitle
      .split(',')
      .map((s) => s.trim())
      .filter(Boolean)
      .join(' / ')
  }, [currentEntry?.subtitle])

  const normalizedPlayMode = player.playMode >= 0 && player.playMode < 4 ? player.playMode : 1
  const currentPlayModeLabel = playModeLabel(lang, normalizedPlayMode)
  const PlayModeIcon = playModeIcon(normalizedPlayMode)

  const showSourceNotice = loaded.sourceMissing || loaded.sourceChanged
  const displayTitle = loaded.motionKey ? player.title : t(lang, 'app.noTrack')

  return (
    <TooltipProvider delayDuration={300}>
      <footer className="relative z-30 shrink-0 bg-playerBar select-none" data-testid="transport-bar">
        <TransportScrubber
          hasClip={hasClip}
          duration={duration}
          fps={player.fps}
          totalFrames={player.totalFrames}
          scrubEnabled={scrubEnabled}
          actionError={actionError}
          showSourceNotice={showSourceNotice}
          sourceMissing={loaded.sourceMissing}
          navigationError={navigationError}
          precisionOpen={precisionOpen}
          precisionJumpOpen={precisionJumpOpen}
        />

        {/* Main 3-Zone Player Bar */}
        <div className="gm-transport flex min-h-[68px] items-center justify-between gap-4 px-5 py-2.5">
          {/* Left: Album cover + Title + Status */}
          <div className="flex min-w-0 flex-1 items-center gap-3">
            {currentEntry ? (
              <button
                type="button"
                title={t(lang, 'transport.editCoverTitle')}
                aria-label={t(lang, 'transport.editCoverAria', { title: currentEntry.title })}
                data-testid="transport-cover-button"
                onClick={() => motionStore.openCoverEditorForTrack(currentEntry.id, 'transport')}
                className={cn(
                  'flex size-[var(--gaku-cover-player,48px)] shrink-0 items-center justify-center overflow-hidden rounded-md border transition-opacity hover:opacity-90 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-ring',
                  hasClip
                    ? 'border-primary/25 bg-primary/10 text-primary'
                    : 'border-border bg-muted/60 text-muted-foreground',
                )}
              >
                <AlbumCover
                  src={currentCoverUri}
                  imgTestId="transport-cover-img"
                  defaultTestId="transport-default-cover"
                />
              </button>
            ) : (
              <div
                aria-hidden="true"
                className="flex size-[var(--gaku-cover-player,48px)] shrink-0 items-center justify-center overflow-hidden rounded-md border border-border bg-muted/60 text-muted-foreground"
              >
                <AlbumCover defaultTestId="transport-default-cover" />
              </div>
            )}
            <div className="min-w-0 flex-1 space-y-0.5">
              <div className="flex items-center gap-2">
                <div
                  className="min-w-0 truncate text-base font-semibold leading-snug text-foreground"
                  data-testid="transport-title"
                >
                  {displayTitle}
                </div>
                {clockRunMode === 'recording' && (
                  <span
                    data-testid="transport-recording-badge"
                    className="shrink-0 rounded border border-warning/40 bg-warning/10 px-1.5 py-0.5 text-micro font-medium text-warning"
                  >
                    {t(lang, 'transport.recordingBadge')}
                  </span>
                )}
                {!supports('player.scrubBegin') && <PendingBadge />}
              </div>
              <div className="flex min-w-0 items-center gap-2 text-xs text-muted-foreground">
                <span className="shrink-0 text-micro">{lang === 'en' ? 'Follow lead' : lang === 'ja' ? 'メインに追従' : lang === 'zh-TW' ? '跟隨主角色' : '跟随主角色'}</span>
                <span className="truncate">
                  {currentSubtitle || (hasClip ? t(lang, 'transport.loadedState') : '')}
                </span>
              </div>
            </div>
          </div>

          {/* Center: PlayMode hot-toggle + Rewind + Play/Pause + Fast-Forward + Preview First Frame */}
          <div className="gm-controls flex shrink-0 items-center gap-1.5">
            <IconTooltip label={t(lang, 'transport.playModeTooltip', { mode: currentPlayModeLabel })}>
              <Button
                type="button"
                variant="ghost"
                size="icon"
                className="size-9 rounded-md text-muted-foreground hover:bg-accent hover:text-foreground"
                aria-label={t(lang, 'transport.cyclePlayModeAria')}
                data-testid="transport-playmode-toggle"
                disabled={!supports('playlist.setMode')}
                onClick={() => void motionStore.cyclePlayMode()}
              >
                <PlayModeIcon className="size-[18px]" />
              </Button>
            </IconTooltip>

            <IconTooltip label={t(lang, 'transport.rewindTooltip', { seconds: seekStepSeconds })}>
              <Button
                type="button"
                variant="ghost"
                size="icon"
                className="size-9 rounded-md text-foreground/85 hover:bg-accent"
                aria-label={t(lang, 'transport.rewindAria')}
                disabled={!hasClip || !supports('player.seek')}
                onClick={() => void motionStore.seekRelative(-seekStepSeconds)}
              >
                <RiRewindFill className="size-[18px]" />
              </Button>
            </IconTooltip>

            <IconTooltip
              label={
                isPlaying
                  ? t(lang, 'transport.pauseTooltip')
                  : isPaused || isPreview
                    ? t(lang, 'transport.resumeTooltip')
                    : t(lang, 'transport.playTooltip')
              }
            >
              <Button
                type="button"
                variant="default"
                size="icon"
                className="size-10 rounded-full shadow-sm transition-transform active:scale-95"
                aria-label={isPlaying ? t(lang, 'transport.pause') : t(lang, 'transport.play')}
                disabled={!hasClip || !transportSupported}
                onClick={() => void (isPlaying ? motionStore.pause() : motionStore.play())}
              >
                {isPlaying ? <RiPauseFill className="size-5" /> : <RiPlayFill className="size-5 translate-x-[0.5px]" />}
              </Button>
            </IconTooltip>

            <IconTooltip label={t(lang, 'transport.forwardTooltip', { seconds: seekStepSeconds })}>
              <Button
                type="button"
                variant="ghost"
                size="icon"
                className="size-9 rounded-md text-foreground/85 hover:bg-accent"
                aria-label={t(lang, 'transport.forwardAria')}
                disabled={!hasClip || !supports('player.seek')}
                onClick={() => void motionStore.seekRelative(seekStepSeconds)}
              >
                <RiSpeedFill className="size-[18px]" />
              </Button>
            </IconTooltip>

            <span aria-hidden="true" className="mx-1 h-4 w-px bg-border" />
            <IconTooltip label={t(lang, 'transport.previewFirstFrameTooltip')}>
              <Button
                type="button"
                variant="ghost"
                size="icon"
                className="size-9 rounded-md text-muted-foreground hover:bg-accent hover:text-foreground"
                aria-label={t(lang, 'transport.previewFirstFrame')}
                disabled={!hasClip || !supports('player.seekFrame') || scrubActive}
                onClick={() => void motionStore.seekFrame('0')}
              >
                <RiSkipBackFill className="size-[18px]" />
              </Button>
            </IconTooltip>
            <IconTooltip label={t(lang, 'transport.stopTooltip')}>
              <Button
                type="button"
                variant="ghost"
                size="icon"
                className="size-9 rounded-md text-muted-foreground hover:bg-accent hover:text-foreground"
                aria-label={t(lang, 'transport.unload')}
                disabled={!hasClip || !supports('player.stop') || scrubActive}
                onClick={() => void motionStore.stop()}
              >
                <RiStopFill className="size-[18px]" />
              </Button>
            </IconTooltip>
            {!transportSupported && <PendingBadge />}
          </div>

          <TransportRightControls
            audioEffect={audioEffect}
            cameraModeIndex={cameraModeIndex}
            cameraPending={cameraPending}
            speed={player.speed}
            volume={player.volume}
            musicVolumeSupport={musicVolumeSupport}
            musicVolumeNotice={musicVolumeNotice}
            precisionOpen={precisionOpen}
            precisionJumpOpen={precisionJumpOpen}
            navigationError={navigationError}
            supports={supports}
          />
        </div>
        <CoverEditorModal owner="transport" />
      </footer>
    </TooltipProvider>
  )
}
