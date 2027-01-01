import * as React from 'react'
import { RiCameraFill, RiFolderOpenLine, RiRecordCircleFill, RiStopFill, RiVideoFill } from '@remixicon/react'
import { Button } from '@/components/ui/button'
import { Input } from '@/components/ui/input'
import { Progress } from '@/components/ui/progress'
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'
import { Tabs, TabsContent, TabsList, TabsTrigger } from '@/components/ui/tabs'
import { getMotionBridge } from '../bridge'
import { captureLabel as label } from '../captureLabels'
import { captureRequest, encoders, rates as frameRates, settingError, supportsCq } from '../captureSettings'
import { CaptureRangeEditor, useCaptureRange } from '../components/CaptureRangeEditor'
import { PropertyRow, PropertySection } from '../components/PropertyGroup'
import { UnsupportedPanel } from '../components/Unsupported'
import { t } from '../i18n'
import type { CaptureRequest, CaptureState } from '../protocol'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { formatMmSs } from '../time'

// The native session owns playback and capture. Navigation only tears down the status poll.
function useCaptureSession(supported: boolean) {
  const [state, setState] = React.useState<CaptureState>()
  const [pending, setPending] = React.useState(false)
  const [actionError, setActionError] = React.useState('')
  const [pollError, setPollError] = React.useState('')
  const sequence = React.useRef(0)
  const writing = React.useRef(false)

  const request = React.useCallback(async (params: CaptureRequest) => {
    const bridge = getMotionBridge()
    if (!supported || !bridge || writing.current) return
    const write = params.op !== 'status'
    // Invalidate any older status reply before sending a command.
    const id = ++sequence.current
    if (write) {
      writing.current = true
      setPending(true)
      setActionError('')
    }
    try {
      const result = await bridge.request('capture.session', params)
      if (id === sequence.current) {
        setState(result)
        setPollError('')
      }
    } catch (error) {
      if (id === sequence.current) {
        const message = error instanceof Error ? error.message : String(error)
        if (write) setActionError(message)
        // Stage may be submitting an offline frame. Keep the last owner and
        // the stop button visible until the next successful status reply.
        else setPollError(message)
      }
    } finally {
      if (write) {
        writing.current = false
        setPending(false)
      }
    }
  }, [supported])

  React.useEffect(() => {
    if (!supported) return
    let disposed = false
    let timer: ReturnType<typeof setTimeout>
    const tick = async () => {
      if (!document.hidden) await request({ op: 'status' })
      if (!disposed) timer = setTimeout(tick, state?.busy ? 250 : 800)
    }
    void tick()
    return () => {
      disposed = true
      clearTimeout(timer)
      sequence.current++
    }
  }, [request, supported, state?.busy])
  return { state, pending, stale: Boolean(pollError), error: pollError || actionError, request }
}

function Choice({ label, items, value, disabled, onChange }: {
  label: string
  items: Record<string, string>
  value: string
  disabled: boolean
  onChange: (value: string) => void
}) {
  return <div className="min-w-0 space-y-1">
    <div className="text-xs text-muted-foreground">{label}</div>
    <Select items={items} value={value} disabled={disabled} onValueChange={onChange}>
      <SelectTrigger aria-label={label}><SelectValue /></SelectTrigger>
      <SelectContent>
        {Object.entries(items).map(([id, name]) => <SelectItem key={id} value={id}>{name}</SelectItem>)}
      </SelectContent>
    </Select>
  </div>
}

const rates = Object.fromEntries(frameRates.map(fps => [fps, fps + ' FPS']))
const offlineRates = { '60': rates[60], '120': rates[120] }
const bitrates = Object.fromEntries([128, 192, 256, 320].map(kbps => [kbps, 'AAC · ' + kbps + ' kbps']))

function NumericField({ name, value, change, min, max, disabled, step = 1 }: {
  name: string; value: number; change: (n: number) => void; min: number; max: number; disabled: boolean; step?: number
}) {
  return <label className="min-w-0 space-y-1 text-xs text-muted-foreground">
    <span>{name}</span>
    <Input className="text-foreground tabular-nums" type="number" disabled={disabled} min={min} max={max} step={step}
      value={Number.isFinite(value) ? value : ''} onChange={e => change(e.target.valueAsNumber)} />
  </label>
}

function OutputSettings({ disabled, offline }: { disabled: boolean; offline: boolean }) {
  const lang = useMotionLanguage()
  const config = useMotionStore(s => s.captureSettings)
  const patch = motionStore.patchCaptureSettings
  const sizes = { source: t(lang, 'capture.source'), fit1080: t(lang, 'capture.fit'),
    '720': '720p', '1080': '1080p', '1440': '1440p', '1602': '1602p', '2160': '2160p', custom: label(lang, 'custom') }
  const { rateControl, size, encoder, width, height, fps } = config
  const vbr = rateControl === 'vbr'
  const cq = rateControl === 'cq'
  const modes: Record<string, string> = { quality: label(lang, 'quality'), cbr: label(lang, 'cbr'), vbr: label(lang, 'vbr') }
  if (supportsCq(encoder)) modes.cq = label(lang, 'cq') + ' · NVENC'
  const hevc = encoder.startsWith('hevc') || encoder === 'libx265'
  const pixels = size === 'custom' ? width * height : Math.pow(Number(size) || 1080, 2) * 16 / 9
  const target = Math.max(2, Math.min(120, Math.round((pixels || 2073600) / 1e6 * (hevc ? 6 : 9) * Math.sqrt(fps / 60))))
  return <PropertySection title={t(lang, 'capture.output')} divided={false}
    bodyClassName="grid grid-cols-[repeat(auto-fit,minmax(min(100%,13rem),1fr))] gap-3 p-3.5">
    <Choice label={t(lang, 'capture.size')} items={sizes} value={config.size}
      disabled={disabled} onChange={size => patch({ size })} />
    <Choice label={t(lang, 'capture.fps')} items={offline ? offlineRates : rates} value={String(config.fps)}
      disabled={disabled} onChange={value => patch({ fps: Number(value) })} />
    {size === 'custom' && <div className="col-span-full grid grid-cols-2 gap-3">
      <NumericField name={label(lang, 'width')} min={64} max={4096} step={2} value={width}
        disabled={disabled} change={width => patch({ width })} />
      <NumericField name={label(lang, 'height')} min={64} max={4096} step={2} value={height}
        disabled={disabled} change={height => patch({ height })} />
    </div>}
    <Choice label={t(lang, 'capture.format')} items={{ mp4: 'MP4', mkv: 'MKV', mov: 'MOV' }}
      value={config.format} disabled={disabled} onChange={format => patch({ format })} />
    <Choice label={t(lang, 'capture.encoder')} items={{ auto: t(lang, 'capture.auto'), ...encoders }} value={config.encoder}
      disabled={disabled} onChange={encoder => patch({ encoder })} />
    <Choice label={label(lang, 'control')} items={modes} value={rateControl}
      disabled={disabled} onChange={mode => patch({ rateControl: mode as typeof rateControl })} />
    {rateControl !== 'quality' && <>
      {cq ? <NumericField name="CQ" disabled={disabled} min={1} max={51} value={config.customCq}
        change={customCq => patch({ customCq })} /> :
        <NumericField name={label(lang, vbr ? 'average' : 'rate') + ' (Mbps)'} disabled={disabled}
          min={1} max={vbr ? 199 : 200} value={config.bitrateMbps} change={bitrateMbps => patch({ bitrateMbps })} />}
      {vbr && <NumericField name={label(lang, 'peak') + ' (Mbps)'} min={1} max={200} value={config.peakMbps}
        disabled={disabled} change={peakMbps => patch({ peakMbps })} />}
      <div className="col-span-full flex flex-wrap items-center gap-2">
        {(['compact', 'balanced', 'detail'] as const).map((name, i) => {
          const bitrateMbps = Math.round(target * [0.7, 1, 1.35][i])
          const peakMbps = Math.min(200, Math.ceil(bitrateMbps * 1.6))
          const customCq = (hevc ? 14 : 18) + [4, 0, -3][i]
          return <Button variant="outline" size="sm" key={name} disabled={disabled}
            onClick={() => patch(cq ? { customCq } : { bitrateMbps, peakMbps })}>
            {label(lang, name)} {cq ? 'CQ ' + customCq : bitrateMbps + (vbr ? ' / ' + peakMbps : '') + ' Mbps'}
          </Button>
        })}
        {cq && <span className="text-xs text-muted-foreground">{label(lang, 'cqHelp')}</span>}
      </div>
    </>}
    <Choice label={t(lang, 'capture.sound')}
      items={{ audio: t(lang, offline ? 'capture.trackAudio' : 'capture.mix'), silent: t(lang, 'capture.silent') }}
      value={config.audio ? 'audio' : 'silent'} disabled={disabled} onChange={value => patch({ audio: value === 'audio' })} />
    <Choice label={t(lang, 'capture.audioCodec')} disabled={disabled || !config.audio}
      items={config.format === 'mp4' ? { ...bitrates, alac: t(lang, 'capture.lossless') } : bitrates}
      value={config.audioCodec === 'alac' ? 'alac' : String(config.audioKbps)}
      onChange={value => patch(value === 'alac' ? { audioCodec: 'alac' } : { audioCodec: 'aac', audioKbps: Number(value) })} />
  </PropertySection>
}

export function CapturePage() {
  const lang = useMotionLanguage()
  const supported = useMotionStore(s => s.capabilities.includes('capture.session'))
  const config = useMotionStore(s => s.captureSettings)
  const title = useMotionStore(s => s.player.title)
  const generation = useMotionStore(s => s.loaded.generation)
  const hasTrack = useMotionStore(s => s.player.totalFrames > 0 && s.player.state !== 'stopped')
  const { state, request, pending, stale, error } = useCaptureSession(supported)
  const [tab, setTab] = React.useState('movie')
  const [photoClean, setPhotoClean] = React.useState(true)
  const movie = tab === 'movie'
  const path = movie ? state?.path : state?.photoPath
  const locked = pending || stale || !state?.available || state.busy
  const active = state?.busy && state.owned && state.phase !== 'photo'
  const whole = active ? state.whole : config.whole
  const offline = active ? state.offline : config.offline
  const clean = active ? state.clean : config.clean
  const selection = useCaptureRange(!!offline, config.fps)
  const range = active ? state.range : !!selection.range
  const invalid = settingError(config)
  const warming = state?.phase === 'preroll'
  const sources = { clean: t(lang, 'capture.clean'), window: t(lang, 'capture.gameWindow') }
  const unavailable = state && !state.available
  const blocked = state?.busy && !state.owned
  const notice = error || state?.message ||
    (unavailable ? t(lang, 'capture.unavailable') : blocked ? t(lang, 'capture.busy') : '')
  const photoWarning = !locked && photoClean && !state.canClean
  const movieWarning = locked ? '' :
    clean && !state.canClean ? t(lang, 'capture.noClean') :
    whole && !state.canPlay ? t(lang, hasTrack ? 'capture.playBlocked' : 'capture.needTrack') :
    offline && !state.canOffline ? t(lang, 'capture.noOffline') :
    invalid ? label(lang, invalid) :
    range && !selection.frames ? label(lang, 'badRange') :
    offline && config.audio && !state.hasAudio ? t(lang, 'capture.noAudio') : ''
  const heading = t(lang, 'nav.capture')

  if (!supported) return <UnsupportedPanel title={heading} methods={['capture.session']} />

  return <div className="mx-auto max-w-5xl space-y-4" data-testid="capture-page">
    <Tabs value={tab} onValueChange={value => setTab(String(value))}>
      <div className="flex flex-wrap items-center justify-between gap-2">
        <h1 className="text-title font-semibold tracking-tight text-foreground">{heading}</h1>
        <TabsList aria-label={heading}>
          <TabsTrigger value="movie"><RiVideoFill className="size-4" />{t(lang, 'capture.movie')}</TabsTrigger>
          <TabsTrigger value="photos"><RiCameraFill className="size-4" />{t(lang, 'capture.photos')}</TabsTrigger>
        </TabsList>
      </div>

      {notice && <p role={error ? 'alert' : 'status'} className={error ? 'mt-3 text-sm text-destructive' : 'mt-3 text-sm text-muted-foreground'}>{notice}</p>}
      {active && <PropertySection className="mt-3" bodyClassName="space-y-2 p-3.5" divided={false}>
        <div className="flex flex-wrap items-center justify-between gap-2">
          <div className="flex flex-wrap items-center gap-2 text-sm font-medium">
            <span role="status">{state.phase === 'preroll' ? label(lang, 'preroll') :
              t(lang, offline && state.phase === 'recording' ? 'capture.exporting' : `capture.${state.phase}`)}</span>
            <span className="tabular-nums">
              {warming ? (state.preparedFrames + ' / ' + state.preRollFrames + ' ' + label(lang, 'frames')) :
                formatMmSs(state.elapsed) + (whole && state.duration > 0 ? ' / ' + formatMmSs(state.duration) : '')}
            </span>
          </div>
          <Button size="sm" variant="destructive" disabled={pending || state.phase === 'finishing'}
            onClick={() => void request({ op: 'stop' })}>
            <RiStopFill />{t(lang, offline ? 'capture.stopExport' : 'capture.stop')}
          </Button>
        </div>
        {whole && state.duration > 0 && <Progress aria-label={t(lang, 'capture.progress')}
          value={warming ? (state.preparedFrames || 0) / (state.preRollFrames || 1) * 100 :
            Math.min(100, state.elapsed / state.duration * 100)} />}
        <div className="flex flex-wrap justify-between gap-2 text-xs tabular-nums text-muted-foreground">
          <span>{t(lang, 'capture.frames', { count: state.encoded, repeats: state.repeats })}</span>
          {!!state.eta && state.phase !== 'finishing' && <span>{label(lang, 'eta')} {formatMmSs(Math.ceil(state.eta))}</span>}
        </div>
      </PropertySection>}

      <TabsContent value="movie" className="space-y-4">
        <PropertySection>
          <div className="flex flex-wrap items-end gap-3 px-3.5 py-3">
            <div className="min-w-0 flex-[1_1_12rem]">
              <Choice label={t(lang, 'capture.mode')} disabled={locked} value={offline ? 'offline' : whole ? 'whole' : 'manual'}
                items={{ offline: t(lang, 'capture.offline'), whole: t(lang, 'capture.whole'), manual: t(lang, 'capture.manual') }}
                onChange={value => motionStore.patchCaptureSettings({
                  offline: value === 'offline', whole: value !== 'manual', clean: !offline && clean,
                })} />
            </div>
            <div className="min-w-0 flex-[1_1_12rem]">
              <Choice label={t(lang, 'capture.picture')} disabled={locked || offline} value={clean ? 'clean' : 'window'}
                items={sources} onChange={value => motionStore.patchCaptureSettings({ clean: value === 'clean' })} />
            </div>
            {!active && <Button disabled={locked || !!movieWarning}
              onClick={() => void request(captureRequest(config, generation, selection.range))}>
              <RiRecordCircleFill />{t(lang, offline ? 'capture.export' : 'capture.start')}
            </Button>}
          </div>
          <div className="space-y-1 px-3.5 py-2.5 text-xs text-muted-foreground">
            {movieWarning ? <p className="text-warning">{movieWarning}</p> :
              <p>{whole && title && <span className="mr-2 font-medium text-foreground">{title}</span>}
                {range ? label(lang, 'rangeHelp') : t(lang, offline ? 'capture.offlineHelp' : whole ? 'capture.wholeHelp' : 'capture.manualHelp')}</p>}
            <p>{t(lang, clean ? 'capture.cleanHelp' : 'capture.window')}</p>
          </div>
        </PropertySection>
        {offline && <CaptureRangeEditor selection={selection} disabled={locked} />}
        <OutputSettings disabled={locked} offline={offline} />
      </TabsContent>
      <TabsContent value="photos">
        <PropertySection>
          <div className="px-3.5 py-3">
            <Choice label={t(lang, 'capture.picture')} disabled={locked} value={photoClean ? 'clean' : 'window'}
              items={sources} onChange={value => setPhotoClean(value === 'clean')} />
            {photoWarning && <p className="mt-1 text-xs text-warning">{t(lang, 'capture.noClean')}</p>}
          </div>
          <PropertyRow label="PNG" description={t(lang, 'capture.photoHelp')}>
            <Button disabled={locked || photoWarning} onClick={() => void request({ op: 'photo', clean: photoClean })}>
              <RiCameraFill />{t(lang, state?.owned && state.phase === 'photo' ? 'capture.photo' : 'capture.take')}
            </Button>
          </PropertyRow>
        </PropertySection>
      </TabsContent>

      {path && <PropertySection title={t(lang, 'capture.saved')} className="mt-4">
        <div className="flex flex-wrap items-center gap-3 px-3.5 py-2.5">
          <span className="min-w-0 flex-[1_1_14rem] select-text break-all text-xs text-muted-foreground">{path}</span>
          <Button variant="outline" size="sm" disabled={locked}
            onClick={() => void request({ op: movie ? 'openMovie' : 'openPhoto' })}>
            <RiFolderOpenLine />{t(lang, 'settings.openFolder')}
          </Button>
        </div>
      </PropertySection>}
    </Tabs>
  </div>
}
