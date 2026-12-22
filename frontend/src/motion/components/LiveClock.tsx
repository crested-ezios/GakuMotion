import * as React from 'react'
import { RiPauseFill, RiPlayFill, RiRewindStartFill, RiSkipBackMiniFill, RiSkipForwardMiniFill } from '@remixicon/react'
import { Button } from '@/components/ui/button'
import { Input } from '@/components/ui/input'
import { t } from '../i18n'
import type { PerformanceAction, PerformanceState } from '../protocol/rpc'
import { useMotionLanguage } from '../store'
import { formatMmSs, framePosition } from '../time'

export function liveReading(seconds: number, fps: number, count: number) {
  const time = Number.isFinite(seconds) ? Math.max(0, seconds) : 0
  const hundredths = Math.floor(time * 100 + 1e-9)
  const frame = Math.floor(framePosition(time, fps, count))
  return {
    frame,
    seconds: (hundredths / 100).toFixed(2),
    clock: formatMmSs(hundredths / 100) + '.' + String(hundredths % 100).padStart(2, '0'),
  }
}

type Props = {
  panel: PerformanceState
  busy: boolean
  send: (action: PerformanceAction, value?: number) => Promise<void>
}

let sessionRate = 60

export function LiveClock({ panel, busy, send }: Props) {
  const lang = useMotionLanguage()
  const [rate, setRate] = React.useState(sessionRate)
  const [target, setTarget] = React.useState<number>()
  const [hover, setHover] = React.useState<number>()
  const pointer = React.useRef<number | undefined>(undefined)
  const [seconds, setSeconds] = React.useState(false)
  const [drag, setDrag] = React.useState<number>()
  const [jump, setJump] = React.useState(false)
  const [text, setText] = React.useState('')
  const { time, duration } = panel
  const fps = rate
  const count = Math.max(1, Math.ceil(duration * fps))
  const shown = Math.min(duration, drag ?? target ?? time)
  const reading = liveReading(shown, fps, count)
  const disabled = busy || duration <= 0
  const playing = !panel.paused
  const playLabel = playing ? t(lang, 'performance.pause') : t(lang, 'performance.play')
  const clockLabel = t(lang, 'performance.native')
  const end = liveReading(duration, fps, count)
  React.useEffect(() => {
    pointer.current = undefined
    setDrag(undefined); setJump(false); setTarget(undefined); setHover(undefined)
  }, [panel.revision, panel.active])
  // An accepted RPC only queues a Unity command. Keep the cursor until a fresh sample arrives.
  React.useEffect(() => {
    if (target === undefined) return
    const timer = setTimeout(() => setTarget(undefined), 2000)
    return () => clearTimeout(timer)
  }, [target])
  React.useEffect(() => {
    if (target === undefined || busy) return
    const delta = time - target
    if (Math.abs(delta) < 0.001 || (playing && delta >= 0 && delta < 0.5)) setTarget(undefined)
  }, [target, time, playing, busy])
  const seek = (v: number) => {
    const next = Math.max(0, Math.min(duration, v))
    setDrag(undefined)
    setTarget(next)
    void send('seek', next)
  }
  const step = (direction: number) => {
    setTarget(undefined)
    void send('step', direction * fps)
  }
  const toggle = () => void send('pause', Number(playing))
  const position = (e: React.PointerEvent<HTMLDivElement>) => {
    const box = e.currentTarget.getBoundingClientRect()
    return Math.max(0, Math.min(1, (e.clientX - box.left) / Math.max(1, box.width))) * duration
  }
  const percent = (v: number) => 100 * v / (duration || 1) + '%'
  const preview = liveReading(drag ?? hover ?? shown, fps, count)
  const showJump = () => {
    setJump(true)
    setText(String(reading.frame))
  }
  const max = count - 1
  const valid = /^[0-9]+$/.test(text) && Number(text) <= max
  const icon = 'size-8 shrink-0 p-0'
  return <div className="space-y-2.5">
    <div className="flex flex-wrap items-center gap-x-3 gap-y-1 text-xs tabular-nums">
      <span className="font-medium">{clockLabel}</span>
      <button type="button" title={t(lang, 'performance.position')} className="font-mono hover:text-primary"
        onClick={() => setSeconds(!seconds)}>
        {seconds ? reading.seconds + ' s' : reading.clock}
        <span className="text-muted-foreground"> / {seconds ? end.seconds + ' s' : end.clock}</span>
      </button>
      <span className="inline-flex gap-1 text-muted-foreground">{t(lang, 'performance.outputFrames')}
        <strong className="min-w-[7ch] font-mono text-foreground">{(panel.outputFrames ?? -1) >= 0 ? panel.outputFrames : '—'}</strong>
      </span>
      <div className="ml-auto flex items-center gap-1" role="group" aria-label={t(lang, 'performance.grid')}>
        <span className="mr-1 text-muted-foreground">{t(lang, 'performance.grid')}</span>
        {[30, 60].map(v => <Button key={v} size="sm" className="h-6 px-2 text-xs"
          variant={fps === v ? 'secondary' : 'ghost'} aria-pressed={fps === v}
          onClick={() => { sessionRate = v; setRate(v) }}>{v} fps</Button>)}
      </div>
    </div>
    <div role="slider" tabIndex={disabled ? -1 : 0} aria-label={t(lang, 'performance.seek')}
      aria-valuemin={0} aria-valuemax={duration} aria-valuenow={shown} aria-disabled={disabled}
      aria-valuetext={reading.clock + ' · ' + reading.frame + ' f'}
      className="group relative mx-2 flex h-10 touch-none select-none items-center rounded cursor-pointer focus-visible:ring-2 focus-visible:ring-ring"
      onKeyDown={e => {
        if (disabled) return
        if (e.key === 'ArrowLeft' || e.key === 'ArrowDown') step(-1)
        else if (e.key === 'ArrowRight' || e.key === 'ArrowUp') step(1)
        else if (e.key === 'Home') seek(0)
        else if (e.key === 'End') seek((count - 1) / fps)
        else return
        e.preventDefault()
      }}
      onPointerDown={e => {
        if (disabled || e.button !== 0 || pointer.current !== undefined) return
        e.currentTarget.setPointerCapture(e.pointerId)
        pointer.current = e.pointerId
        setDrag(position(e))
      }}
      onPointerMove={e => {
        if (pointer.current === e.pointerId) setDrag(position(e))
        else if (pointer.current === undefined) setHover(position(e))
      }}
      onPointerLeave={() => setHover(undefined)}
      onLostPointerCapture={() => { pointer.current = undefined; setDrag(undefined); setHover(undefined) }}
      onPointerUp={e => {
        if (pointer.current !== e.pointerId) return
        pointer.current = undefined
        setHover(undefined)
        if (!disabled) seek(position(e))
        else setDrag(undefined)
      }}>
      <div className="h-2 w-full rounded-full bg-muted">
        <div className="h-full rounded-full bg-primary" style={{ width: percent(shown) }} />
      </div>
      <span className={'absolute size-4 -translate-x-1/2 rounded-full border-2 border-background bg-primary shadow transition-transform group-hover:scale-110 ' +
        (drag !== undefined || target !== undefined ? 'scale-125 ring-4 ring-primary/25' : '')} style={{ left: percent(shown) }} />
      {(drag !== undefined || hover !== undefined) && <span className="pointer-events-none absolute bottom-8 z-10 -translate-x-1/2 whitespace-nowrap rounded bg-popover px-2 py-1 font-mono text-xs text-popover-foreground shadow"
        style={{ left: 'clamp(6rem, ' + percent(drag ?? hover ?? shown) + ', 100% - 6rem)' }}>
        {t(lang, 'performance.frame')} {preview.frame} · {preview.clock}
      </span>}
    </div>
    <div className="flex flex-wrap items-center justify-between gap-2">
      <div className="flex flex-wrap items-center gap-2 font-mono text-xs tabular-nums" title={t(lang, 'performance.accuracy')}>
        <button type="button" className="rounded bg-muted px-2 py-1 hover:text-primary" disabled={disabled}
          onClick={showJump}>{t(lang, 'performance.frame')} {reading.frame} / {count - 1}</button>
        <span className="rounded bg-muted px-2 py-1" title={t(lang, 'performance.outputFrames')}>
          {panel.outputFps !== undefined && panel.outputFps >= 0 ? panel.outputFps.toFixed(1) : '—'} FPS
        </span>
      </div>
      <div className="flex items-center gap-1">
        <Button className={icon} variant="ghost" disabled={disabled} aria-label={t(lang, 'performance.start')}
          title={t(lang, 'performance.start')} onClick={() => seek(0)}><RiRewindStartFill /></Button>
        <Button className={icon} variant="ghost" disabled={disabled || time <= 0} aria-label={t(lang, 'precision.prevFrame')}
          title={t(lang, 'precision.prevFrame')} onClick={() => step(-1)}><RiSkipBackMiniFill /></Button>
        {!panel.active && <Button className={icon + ' rounded-full'} disabled={disabled} aria-label={playLabel}
          title={playLabel} onClick={toggle}>{playing ? <RiPauseFill /> : <RiPlayFill />}</Button>}
        <Button className={icon} variant="ghost" disabled={disabled || reading.frame >= count - 1}
          aria-label={t(lang, 'precision.nextFrame')} title={t(lang, 'precision.nextFrame')}
          onClick={() => step(1)}><RiSkipForwardMiniFill /></Button>
      </div>
    </div>
    {jump && !disabled && <form className="flex flex-wrap items-center gap-2" onSubmit={e => {
      e.preventDefault()
      if (!valid) return
      seek(Number(text) / rate)
      setJump(false)
    }}>
      <Input className="h-8 w-36 font-mono text-xs" inputMode="numeric" aria-label={t(lang, 'performance.jump')}
        autoFocus value={text} aria-invalid={!valid} onChange={e => setText(e.target.value)}
        onKeyDown={e => { if (e.key === 'Escape') setJump(false) }} />
      <span className="text-xs text-muted-foreground">0 – {max} {t(lang, 'performance.frame')}</span>
      <Button type="submit" size="sm" disabled={!valid}>{t(lang, 'precision.jumpBtn')}</Button>
    </form>}
  </div>
}
