import {
  RiRefreshFill,
  RiRestartFill,
  RiSkipBackFill,
  RiSkipForwardFill,
  RiSpeedUpFill,
} from '@remixicon/react'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Slider } from '@/components/ui/slider'
import { cn } from '@/lib/utils'
import { clockSourceLabel, t } from '../../i18n'
import { PLAYBACK_SPEEDS, type ClockSource, type ClockState, type LoadedState } from '../../protocol'
import { motionStore, useMotionLanguage } from '../../store'

const CLOCK_SOURCE_IDS: readonly ClockSource[] = ['audio', 'engine_delta', 'fixed_step', 'external']

export function PrecisionSpeedClockSection({
  speed,
  clock,
  loaded,
  libraryEmpty,
  supports,
}: {
  speed: number
  clock: ClockState
  loaded: LoadedState
  libraryEmpty: boolean
  supports: (method: string) => boolean
}) {
  const lang = useMotionLanguage()
  const stepSpeed = (delta: number) => {
    const next = Math.min(Math.max(Math.round((speed + delta) * 100) / 100, 0.1), 3)
    void motionStore.setSpeed(next)
  }

  return (
    <>
      {/* Fine playback speed */}
      <div className="space-y-2 border-t border-border/60 pt-3">
        <div className="flex items-center justify-between">
          <span className="flex items-center gap-1.5 font-medium text-foreground">
            <RiSpeedUpFill className="size-3.5 text-primary" />
            {t(lang, 'precision.fineSpeed')}
          </span>
          <span className="text-xs font-semibold tabular-nums text-primary">
            {speed.toFixed(2)}x
          </span>
        </div>

        <div className="flex items-center gap-2">
          <Button
            type="button"
            variant="outline"
            size="sm"
            className="h-7 px-2 text-micro tabular-nums"
            disabled={!supports('player.setSpeed') || speed <= 0.1}
            onClick={() => stepSpeed(-0.05)}
          >
            -0.05x
          </Button>
          <Slider
            aria-label={t(lang, 'precision.fineSpeed')}
            className="flex-1"
            min={0.1}
            max={3}
            step={0.05}
            disabled={!supports('player.setSpeed')}
            value={[speed]}
            onValueChange={([value]) => void motionStore.setSpeed(Math.round(value * 100) / 100)}
          />
          <Button
            type="button"
            variant="outline"
            size="sm"
            className="h-7 px-2 text-micro tabular-nums"
            disabled={!supports('player.setSpeed') || speed >= 3}
            onClick={() => stepSpeed(0.05)}
          >
            +0.05x
          </Button>
          <Button
            type="button"
            variant="ghost"
            size="icon"
            className="size-7"
            aria-label={t(lang, 'precision.resetSpeedAria')}
            title={t(lang, 'precision.resetSpeed')}
            disabled={!supports('player.setSpeed') || Math.abs(speed - 1) < 0.001}
            onClick={() => void motionStore.setSpeed(1)}
          >
            <RiRestartFill className="size-3.5" />
          </Button>
        </div>

        <div className="flex flex-wrap gap-1">
          {PLAYBACK_SPEEDS.map((presetSpeed) => {
            const active = Math.abs(speed - presetSpeed) < 0.01
            return (
              <button
                key={presetSpeed}
                type="button"
                disabled={!supports('player.setSpeed')}
                onClick={() => void motionStore.setSpeed(presetSpeed)}
                className={cn(
                  'rounded-md border px-2 py-0.5 text-micro tabular-nums transition-colors disabled:opacity-50',
                  active
                    ? 'border-primary bg-primary text-primary-foreground'
                    : 'border-border/80 bg-background/60 text-muted-foreground hover:text-foreground',
                )}
              >
                {presetSpeed.toFixed(1)}x
              </button>
            )
          })}
        </div>
      </div>

      {/* Play mode & clock source decoupling */}
      <div className="space-y-2 border-t border-border/60 pt-3" data-testid="clock-mode-section">
        <div className="flex items-center justify-between gap-2">
          <span className="font-medium text-foreground">{t(lang, 'precision.clockMode')}</span>
          <div className="flex items-center gap-1">
            {clock.leaseId > 0 && (
              <Badge variant="outline" className="border-warning/40 bg-warning/10 px-1.5 py-0 text-micro text-warning">
                {t(lang, 'precision.leaseOwner', {
                  owner: clock.leaseOwner || t(lang, 'precision.leaseDefaultOwner'),
                })}
              </Badge>
            )}
            <Badge variant="secondary" className="px-1.5 py-0 text-micro tabular-nums">
              {clock.leaseId > 0 || (!clock.autoMode && clock.runMode === 'recording')
                ? t(lang, 'precision.runRecording')
                : clock.autoMode
                  ? t(lang, 'precision.runAuto')
                  : t(lang, 'precision.runRealtime')}
            </Badge>
          </div>
        </div>
        <div className="grid grid-cols-3 gap-1.5">
          <button
            type="button"
            data-testid="run-mode-auto"
            disabled={!supports('clock.setRunMode') || clock.leaseId > 0}
            onClick={() => void motionStore.setClockRunMode('auto')}
            className={cn(
              'rounded-md border px-2 py-1 text-xs font-medium transition-colors disabled:opacity-50',
              clock.autoMode
                ? 'border-primary bg-primary text-primary-foreground'
                : 'border-border/80 bg-background/60 text-muted-foreground hover:text-foreground',
            )}
          >
            {t(lang, 'precision.runAutoFull')}
          </button>
          <button
            type="button"
            data-testid="run-mode-realtime"
            disabled={!supports('clock.setRunMode') || clock.leaseId > 0}
            onClick={() => void motionStore.setClockRunMode('realtime')}
            className={cn(
              'rounded-md border px-2 py-1 text-xs font-medium transition-colors disabled:opacity-50',
              !clock.autoMode && clock.runMode === 'realtime'
                ? 'border-primary bg-primary text-primary-foreground'
                : 'border-border/80 bg-background/60 text-muted-foreground hover:text-foreground',
            )}
          >
            {t(lang, 'precision.runRealtimeFull')}
          </button>
          <button
            type="button"
            data-testid="run-mode-recording"
            disabled={!supports('clock.setRunMode') || clock.leaseId > 0}
            onClick={() => void motionStore.setClockRunMode('recording')}
            className={cn(
              'rounded-md border px-2 py-1 text-xs font-medium transition-colors disabled:opacity-50',
              !clock.autoMode && clock.runMode === 'recording'
                ? 'border-primary bg-primary text-primary-foreground'
                : 'border-border/80 bg-background/60 text-muted-foreground hover:text-foreground',
            )}
          >
            {t(lang, 'precision.runRecordingFull')}
          </button>
        </div>
        {!clock.autoMode && (
          <>
            <div className="flex flex-wrap items-center gap-1" data-testid="clock-source-options">
              {CLOCK_SOURCE_IDS.map((sourceId) => {
                const active = clock.configuredSource === sourceId
                return (
                  <button
                    key={sourceId}
                    type="button"
                    data-testid={`clock-source-${sourceId}`}
                    disabled={!supports('clock.configure') || clock.leaseId > 0}
                    onClick={() => void motionStore.configureClock({ source: sourceId })}
                    className={cn(
                      'rounded-md border px-2 py-0.5 text-micro transition-colors disabled:opacity-50',
                      active
                        ? 'border-primary/60 bg-primary/15 font-medium text-primary'
                        : 'border-border/80 bg-background/60 text-muted-foreground hover:text-foreground',
                    )}
                  >
                    {clockSourceLabel(lang, sourceId)}
                  </button>
                )
              })}
            </div>
            {(clock.runMode === 'recording' || clock.configuredSource === 'fixed_step') && (
              <div className="flex items-center justify-between gap-2 text-xs text-muted-foreground">
                <span>{t(lang, 'precision.stepFps')}</span>
                <div className="flex items-center gap-1">
                  {[30, 60, 120].map((fpsVal) => {
                    const active = clock.fpsNumerator === fpsVal && clock.fpsDenominator === 1
                    return (
                      <button
                        key={fpsVal}
                        type="button"
                        disabled={!supports('clock.configure') || clock.leaseId > 0}
                        onClick={() => void motionStore.configureClock({ fpsNumerator: fpsVal, fpsDenominator: 1 })}
                        className={cn(
                          'rounded border px-1.5 py-0.5 text-micro tabular-nums transition-colors disabled:opacity-50',
                          active
                            ? 'border-primary bg-primary text-primary-foreground'
                            : 'border-border/80 bg-background/60 text-muted-foreground hover:text-foreground',
                        )}
                      >
                        {fpsVal} fps
                      </button>
                    )
                  })}
                </div>
              </div>
            )}
          </>
        )}
        <div className="text-micro text-muted-foreground">
          {clock.autoMode
            ? clockSourceLabel(lang, clock.effectiveSource)
            : clock.runMode === 'recording'
              ? t(lang, 'precision.recordingHint')
              : t(lang, 'precision.realtimeHint')}
        </div>
      </div>

      {/* Secondary track controls */}
      <div className="space-y-2 border-t border-border/60 pt-3">
        <div className="flex items-center justify-between gap-2">
          <span className="font-medium text-foreground">{t(lang, 'precision.trackControl')}</span>
        </div>
        <div className="flex flex-wrap items-center gap-1.5">
          <Button
            type="button"
            variant="outline"
            size="sm"
            className="h-8 gap-1 px-2.5 text-xs"
            aria-label={t(lang, 'precision.prevTrack')}
            disabled={libraryEmpty || !supports('player.cycle')}
            onClick={() => void motionStore.cycle(-1)}
          >
            <RiSkipBackFill className="size-3.5" />
            {t(lang, 'precision.prevTrack')}
          </Button>
          <Button
            type="button"
            variant="outline"
            size="sm"
            className="h-8 gap-1 px-2.5 text-xs"
            aria-label={t(lang, 'precision.nextTrack')}
            disabled={libraryEmpty || !supports('player.cycle')}
            onClick={() => void motionStore.cycle(1)}
          >
            <RiSkipForwardFill className="size-3.5" />
            {t(lang, 'precision.nextTrack')}
          </Button>
          <Button
            type="button"
            variant="outline"
            size="sm"
            className="h-8 gap-1 px-2.5 text-xs"
            disabled={loaded.motionKey === '' || loaded.sourceMissing || !supports('player.reload')}
            onClick={() => void motionStore.reloadMotion()}
          >
            <RiRefreshFill className="size-3.5" />
            {t(lang, 'precision.reloadTrack')}
          </Button>
        </div>
      </div>
    </>
  )
}
