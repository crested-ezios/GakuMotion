import * as React from 'react'
import { RiPauseFill, RiPlayFill, RiRewindStartFill, RiSkipBackMiniFill, RiSkipForwardMiniFill } from '@remixicon/react'
import { Button } from '@/components/ui/button'
import { Input } from '@/components/ui/input'
import { Slider } from '@/components/ui/slider'
import { t } from '../i18n'
import type { PerformanceAction, PerformanceState } from '../protocol/rpc'
import { useMotionLanguage, useMotionStore, motionStore } from '../store'
import { formatMmSs, framePosition } from '../time'

export function liveReading(seconds: number, fps: number, count: number) {
  const time = Number.isFinite(seconds) ? Math.max(0, seconds) : 0
  const us = Math.round(time * 1_000_000)
  const frame = Math.floor(framePosition(time, fps, count))
  return {
    frame, us,
    clock: formatMmSs(us / 1_000_000) + '.' + String(us % 1_000_000).padStart(6, '0'),
  }
}

type Props = {
  panel: PerformanceState
  busy: boolean
  send: (action: PerformanceAction, value?: number) => Promise<void>
}

export function LiveClock({ panel, busy, send }: Props) {
  const lang = useMotionLanguage()
  const player = useMotionStore(s => s.player)
  const scrub = useMotionStore(s => s.scrub)
  const [rate, setRate] = React.useState(60)
  const [seconds, setSeconds] = React.useState(false)
  const [drag, setDrag] = React.useState<number>()
  const [jump, setJump] = React.useState<'frame' | 'us'>()
  const [text, setText] = React.useState('')
  const motion = panel.active && player.totalFrames > 0 && player.fps > 0 && player.duration > 0
  const fps = motion ? player.fps : rate
  const duration = motion ? player.duration : panel.duration
  const count = motion ? player.totalFrames : Math.max(1, Math.ceil(duration * fps))
  const time = motion ? (scrub.active || scrub.pending ? scrub.value : player.time) : panel.time
  const reading = liveReading(drag ?? time, fps, count)
  const frozen = panel.active && !motion
  const disabled = busy || frozen || duration <= 0
  const playing = motion ? player.state === 'playing' : !panel.paused
  const playLabel = playing ? t(lang, 'performance.pause') : t(lang, 'performance.play')
  const clockLabel = t(lang, motion ? 'performance.motion' : 'performance.native')
  const end = liveReading(duration, fps, count)
  React.useEffect(() => { setDrag(undefined); setJump(undefined) }, [motion, panel.active, duration, fps])
  const seek = (v: number) => {
    setDrag(undefined)
    if (motion) void motionStore.seekTime(String(Math.min(duration, v)))
    else void send('seek', Math.min(duration, v))
  }
  const step = (direction: number) => {
    if (motion) void motionStore.stepFrame(direction)
    else void send('step', direction * fps)
  }
  const toggle = () => {
    if (motion) void (playing ? motionStore.pause() : motionStore.play())
    else void send('pause', Number(playing))
  }
  const showJump = (unit: 'frame' | 'us') => {
    setJump(unit)
    setText(String(reading[unit]))
  }
  const max = jump === 'frame' ? count - 1 : end.us
  const valid = /^[0-9]+$/.test(text) && Number(text) <= max
  const icon = 'size-8 shrink-0 p-0'
  return <div className="space-y-2.5">
    <div className="flex flex-wrap items-center gap-x-3 gap-y-1 text-xs tabular-nums">
      <span className="font-medium">{clockLabel}</span>
      <button type="button" title={t(lang, 'performance.position')} className="font-mono hover:text-primary"
        onClick={() => setSeconds(!seconds)}>
        {seconds ? (reading.us / 1e6).toFixed(6) + ' s' : reading.clock}
        <span className="text-muted-foreground"> / {seconds ? (end.us / 1e6).toFixed(6) + ' s' : end.clock}</span>
      </button>
      {!motion && !frozen && <div className="ml-auto flex items-center gap-1" role="group" aria-label={t(lang, 'performance.grid')}>
        <span className="mr-1 text-muted-foreground">{t(lang, 'performance.grid')}</span>
        {[30, 60].map(v => <Button key={v} size="sm" className="h-6 px-2 text-xs"
          variant={fps === v ? 'secondary' : 'ghost'} aria-pressed={fps === v}
          onClick={() => setRate(v)}>{v} fps</Button>)}
      </div>}
      {motion && <span className="ml-auto text-muted-foreground">{Number(fps.toFixed(3))} fps</span>}
    </div>
    {!frozen && <Slider aria-label={motion ? clockLabel : t(lang, 'performance.seek')} min={0}
      max={Math.max(duration, 0.001)} step={0.001} disabled={disabled}
      value={[Math.min(duration, drag ?? time)]} onValueChange={([v]) => setDrag(v)} onValueCommit={([v]) => seek(v)} />}
    <div className="flex flex-wrap items-center justify-between gap-2">
      <div className="flex flex-wrap items-center gap-2 font-mono text-xs tabular-nums" title={t(lang, 'performance.accuracy')}>
        <button type="button" className="rounded bg-muted px-2 py-1 hover:text-primary" disabled={disabled}
          onClick={() => showJump('frame')}>{t(lang, 'performance.frame')} {reading.frame} / {count - 1}</button>
        <button type="button" className="rounded bg-muted px-2 py-1 hover:text-primary" disabled={disabled}
          onClick={() => showJump('us')}>{reading.us} µs</button>
      </div>
      {!frozen && <div className="flex items-center gap-1">
        <Button className={icon} variant="ghost" disabled={disabled} aria-label={t(lang, 'performance.start')}
          title={t(lang, 'performance.start')} onClick={() => seek(0)}><RiRewindStartFill /></Button>
        <Button className={icon} variant="ghost" disabled={disabled || time <= 0} aria-label={t(lang, 'precision.prevFrame')}
          title={t(lang, 'precision.prevFrame')} onClick={() => step(-1)}><RiSkipBackMiniFill /></Button>
        <Button className={icon + ' rounded-full'} disabled={disabled} aria-label={playLabel}
          title={playLabel} onClick={toggle}>{playing ? <RiPauseFill /> : <RiPlayFill />}</Button>
        <Button className={icon} variant="ghost" disabled={disabled || reading.frame >= count - 1}
          aria-label={t(lang, 'precision.nextFrame')} title={t(lang, 'precision.nextFrame')}
          onClick={() => step(1)}><RiSkipForwardMiniFill /></Button>
      </div>}
    </div>
    {jump && !disabled && <form className="flex flex-wrap items-center gap-2" onSubmit={e => {
      e.preventDefault()
      if (!valid) return
      if (jump === 'frame' && motion) void motionStore.seekFrame(text)
      else seek(Number(text) / (jump === 'frame' ? rate : 1e6))
      setJump(undefined)
    }}>
      <Input className="h-8 w-36 font-mono text-xs" inputMode="numeric" aria-label={t(lang, 'performance.jump')}
        autoFocus value={text} aria-invalid={!valid} onChange={e => setText(e.target.value)}
        onKeyDown={e => { if (e.key === 'Escape') setJump(undefined) }} />
      <span className="text-xs text-muted-foreground">0 – {max} {jump === 'frame' ? t(lang, 'performance.frame') : 'µs'}</span>
      <Button type="submit" size="sm" disabled={!valid}>{t(lang, 'precision.jumpBtn')}</Button>
    </form>}
    {motion && <div className="text-xs tabular-nums text-muted-foreground">
      {t(lang, 'performance.native')} · {liveReading(panel.time, rate, 1).clock} · {Math.round(panel.time * 1e6)} µs
    </div>}
  </div>
}
