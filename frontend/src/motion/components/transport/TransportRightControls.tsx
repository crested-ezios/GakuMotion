import * as React from 'react'
import {
  RiCameraFill,
  RiCheckFill,
  RiMusic2Fill,
  RiSpeedUpFill,
  RiVolumeDownFill,
  RiVolumeMuteFill,
  RiVolumeUpFill,
} from '@remixicon/react'
import { Button } from '@/components/ui/button'
import { Popover, PopoverContent, PopoverTrigger } from '@/components/ui/popover'
import { Slider } from '@/components/ui/slider'
import { Tooltip, TooltipContent, TooltipTrigger } from '@/components/ui/tooltip'
import { cn } from '@/lib/utils'
import { cameraModeLabel, localizeAudioEffectName, t } from '../../i18n'
import { PLAYBACK_SPEEDS, type AudioEffectState } from '../../protocol'
import { motionStore, useMotionLanguage } from '../../store'
import { PrecisionControlPanel } from '../PrecisionControlPanel'
import { PendingBadge } from '../Unsupported'

function IconTooltip({ label, children }: { label: string; children: React.ReactElement }) {
  return (
    <Tooltip>
      <TooltipTrigger render={children} />
      <TooltipContent side="top">{label}</TooltipContent>
    </Tooltip>
  )
}

export function TransportRightControls({
  audioEffect,
  cameraModeIndex,
  cameraPending,
  speed,
  volume,
  musicVolumeSupport,
  musicVolumeNotice,
  precisionOpen,
  precisionJumpOpen,
  navigationError,
  supports,
}: {
  audioEffect: AudioEffectState
  cameraModeIndex: number
  cameraPending: boolean
  speed: number
  volume: number
  musicVolumeSupport: number
  musicVolumeNotice: string
  precisionOpen: boolean
  precisionJumpOpen: boolean
  navigationError: string | null
  supports: (method: string) => boolean
}) {
  const [audioFxOpen, setAudioFxOpen] = React.useState(false)
  const [cameraOpen, setCameraOpen] = React.useState(false)
  const [speedOpen, setSpeedOpen] = React.useState(false)
  const [volumeOpen, setVolumeOpen] = React.useState(false)
  const lastVolumeRef = React.useRef<number>(100)
  const lang = useMotionLanguage()

  const volumePercent = Math.round(volume * 100)
  React.useEffect(() => {
    if (volumePercent > 0) lastVolumeRef.current = volumePercent
  }, [volumePercent])

  const activeEffectPreset = React.useMemo(
    () =>
      audioEffect.presets.find((p) => p.id === audioEffect.activeId) ??
      audioEffect.presets[0] ?? {
        id: 'flat',
        name: t(lang, 'transport.audioEffectOriginal'),
        category: 'flat',
        description: '',
      },
    [audioEffect.presets, audioEffect.activeId, lang],
  )
  const effectModified = audioEffect.activeId !== 'off' && audioEffect.activeId !== 'flat'
  const showVolumeNotice = musicVolumeSupport < 0 || musicVolumeNotice !== ''
  const VolumeIcon = volumePercent === 0 ? RiVolumeMuteFill : volumePercent < 50 ? RiVolumeDownFill : RiVolumeUpFill
  const speedModified = Math.abs(speed - 1) > 0.01

  return (
    <div className="flex min-w-0 flex-1 items-center justify-end gap-2">
      {/* Audio Effect Preset Badge */}
      <div className="flex items-center gap-1">
        <Popover open={audioFxOpen} onOpenChange={setAudioFxOpen}>
          <PopoverTrigger
            render={
              <button
                type="button"
                aria-label={t(lang, 'transport.audioEffectAria')}
                data-testid="audio-effect-badge"
                disabled={!supports('audioEffect.set')}
                title={
                  audioEffect.available
                    ? localizeAudioEffectName(lang, activeEffectPreset.id, activeEffectPreset.name)
                    : t(lang, 'transport.audioEffectUnavailable')
                }
                className={cn(
                  'inline-flex h-7 items-center gap-1.5 whitespace-nowrap rounded-[4px] border px-2.5 text-xs font-medium transition-colors focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-ring disabled:pointer-events-none disabled:opacity-50',
                  effectModified && audioEffect.available
                    ? 'border-primary/40 bg-primary/10 text-primary hover:border-primary/60'
                    : 'border-border bg-background/70 text-muted-foreground hover:border-foreground/30 hover:text-foreground',
                )}
              >
                <RiMusic2Fill className="size-3.5 shrink-0" />
                <span>{localizeAudioEffectName(lang, activeEffectPreset.id, activeEffectPreset.name)}</span>
              </button>
            }
          />
          <PopoverContent side="top" align="end" className="w-44 p-1">
            <div className="flex items-center justify-between px-2.5 py-1.5 text-micro font-medium text-muted-foreground">
              <span>{t(lang, 'transport.audioEffectMenuTitle')}</span>
              {!audioEffect.available && <span className="text-warning">{t(lang, 'transport.notLoadedShort')}</span>}
            </div>
            {audioEffect.presets.map((preset) => {
              const active = audioEffect.activeId === preset.id
              return (
                <button
                  key={preset.id}
                  type="button"
                  role="menuitemradio"
                  aria-checked={active}
                  disabled={!audioEffect.available}
                  onClick={() => {
                    setAudioFxOpen(false)
                    void motionStore.setAudioEffect(preset.id)
                  }}
                  className={cn(
                    'flex w-full items-center justify-between gap-2 rounded px-2.5 py-1.5 text-left text-sm transition-colors hover:bg-accent disabled:pointer-events-none disabled:opacity-50',
                    active ? 'font-semibold text-primary' : 'text-foreground',
                  )}
                >
                  <span className="truncate">{localizeAudioEffectName(lang, preset.id, preset.name)}</span>
                  {active && <RiCheckFill className="size-3.5 shrink-0 text-primary" />}
                </button>
              )
            })}
          </PopoverContent>
        </Popover>
      </div>

      {/* Compact Camera Mode Badge */}
      <div className="flex items-center gap-1">
        <Popover open={cameraOpen} onOpenChange={setCameraOpen}>
          <PopoverTrigger
            render={
              <button
                type="button"
                aria-label={t(lang, 'transport.cameraQuickAria')}
                data-testid="camera-mode-badge"
                disabled={!supports('camera.set')}
                className="inline-flex h-7 items-center gap-1.5 whitespace-nowrap rounded-[4px] border border-border bg-background/70 px-2.5 text-xs font-medium text-muted-foreground transition-colors hover:border-foreground/30 hover:text-foreground focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-ring disabled:pointer-events-none disabled:opacity-50"
              >
                <RiCameraFill className="size-3.5 shrink-0" />
                <span>{cameraModeLabel(lang, cameraModeIndex)}</span>
              </button>
            }
          />
          <PopoverContent side="top" align="end" className="w-40 p-1">
            <div className="px-2.5 py-1.5 text-micro font-medium text-muted-foreground">
              {t(lang, 'transport.cameraModeTitle')}
            </div>
            {[0, 1, 2, 3].map((index) => {
              const label = cameraModeLabel(lang, index)
              const active = cameraModeIndex === index
              return (
                <button
                  key={index}
                  type="button"
                  role="menuitemradio"
                  aria-checked={active}
                  onClick={() => {
                    setCameraOpen(false)
                    void motionStore.setCameraQuickMode(index)
                  }}
                  className={cn(
                    'flex w-full items-center justify-between rounded px-2.5 py-1.5 text-left text-sm transition-colors hover:bg-accent',
                    active ? 'font-semibold text-primary' : 'text-foreground',
                  )}
                >
                  <span>{label}</span>
                  {active && <RiCheckFill className="size-3.5 text-primary" />}
                </button>
              )
            })}
          </PopoverContent>
        </Popover>
        {cameraPending && (
          <span className="size-2 animate-pulse rounded-full bg-primary" title={t(lang, 'transport.cameraApplying')} />
        )}
        {!supports('camera.set') && <PendingBadge />}
      </div>

      {/* Speed Icon Only */}
      <Popover open={speedOpen} onOpenChange={setSpeedOpen}>
        <IconTooltip label={t(lang, 'transport.speedTooltip', { speed: speed.toFixed(2) })}>
          <PopoverTrigger
            render={
              <Button
                type="button"
                variant={speedModified ? 'secondary' : 'ghost'}
                size="icon"
                aria-label={t(lang, 'transport.speedAria')}
                className={cn(
                  'size-8 rounded-md',
                  speedModified ? 'text-primary' : 'text-muted-foreground hover:text-foreground',
                )}
              >
                <RiSpeedUpFill className="size-[18px]" />
              </Button>
            }
          />
        </IconTooltip>
        <PopoverContent side="top" align="end" className="w-60 space-y-2.5 p-3">
          <div className="flex items-center justify-between text-sm">
            <span className="font-semibold">{t(lang, 'transport.speedLabel')}</span>
            <span className="font-semibold tabular-nums text-primary">{speed.toFixed(2)}x</span>
          </div>
          <div className="grid grid-cols-3 gap-1.5">
            {PLAYBACK_SPEEDS.map((presetSpeed) => {
              const active = Math.abs(speed - presetSpeed) < 0.01
              return (
                <button
                  key={presetSpeed}
                  type="button"
                  disabled={!supports('player.setSpeed')}
                  onClick={() => void motionStore.setSpeed(presetSpeed)}
                  className={cn(
                    'rounded border px-2 py-1 text-xs tabular-nums transition-colors disabled:opacity-50',
                    active
                      ? 'border-primary bg-primary text-primary-foreground'
                      : 'border-border bg-background/60 text-muted-foreground hover:text-foreground',
                  )}
                >
                  {presetSpeed.toFixed(1)}x
                </button>
              )
            })}
          </div>
          <div className="flex items-center gap-2 pt-0.5">
            <Slider
              aria-label={t(lang, 'transport.fineSpeedAria')}
              min={0.1}
              max={3}
              step={0.05}
              disabled={!supports('player.setSpeed')}
              value={[speed]}
              onValueChange={([value]) => void motionStore.setSpeed(Math.round(value * 100) / 100)}
            />
          </div>
        </PopoverContent>
      </Popover>

      {/* Volume Icon Only + Vertical Volume Popover */}
      <Popover open={volumeOpen} onOpenChange={setVolumeOpen}>
        <IconTooltip label={t(lang, 'transport.volumeTooltip', { percent: volumePercent })}>
          <PopoverTrigger
            render={
              <Button
                type="button"
                variant={showVolumeNotice ? 'outline' : 'ghost'}
                size="icon"
                aria-label={t(lang, 'transport.volumeAria')}
                className={cn(
                  'size-8 rounded-md',
                  showVolumeNotice ? 'text-warning' : 'text-muted-foreground hover:text-foreground',
                )}
              >
                <VolumeIcon className="size-[18px]" />
              </Button>
            }
          />
        </IconTooltip>
        <PopoverContent
          side="top"
          align="center"
          className={cn(
            'flex flex-col items-center gap-2 p-2.5',
            showVolumeNotice ? 'w-44' : 'w-14',
          )}
        >
          <div className="flex h-28 w-full items-center justify-center py-1">
            <Slider
              orientation="vertical"
              aria-label={t(lang, 'transport.volumeSliderAria')}
              min={0}
              max={100}
              step={1}
              disabled={!supports('player.setVolume')}
              value={[volumePercent]}
              onValueChange={([value]) => motionStore.setVolume(value)}
              onValueCommit={([value]) => motionStore.commitVolume(value)}
            />
          </div>
          <span className="text-xs font-medium tabular-nums text-muted-foreground">
            {volumePercent}%
          </span>
          <Button
            type="button"
            variant="ghost"
            size="icon"
            className="size-8 shrink-0 rounded-md"
            aria-label={volumePercent === 0 ? t(lang, 'transport.unmute') : t(lang, 'transport.mute')}
            disabled={!supports('player.setVolume')}
            onClick={() => {
              const next = volumePercent === 0 ? lastVolumeRef.current || 100 : 0
              motionStore.commitVolume(next)
            }}
          >
            <VolumeIcon className="size-4" />
          </Button>
          {showVolumeNotice && (
            <p className="border-t border-border/60 pt-1.5 text-center text-xs leading-snug text-warning">
              {musicVolumeSupport < 0
                ? t(lang, 'transport.volumeUnsupported')
                : musicVolumeNotice}
            </p>
          )}
        </PopoverContent>
      </Popover>

      {/* Precision Control Menu & Jump Dialog */}
      <PrecisionControlPanel
        open={precisionOpen}
        jumpOpen={precisionJumpOpen}
        navigationError={navigationError}
        supports={supports}
      />
    </div>
  )
}
