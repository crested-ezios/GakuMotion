import * as React from 'react'
import { Button } from '@/components/ui/button'
import { Input } from '@/components/ui/input'
import { Slider } from '@/components/ui/slider'
import { captureLabel as label } from '../captureLabels'
import { captureKey, exportFrames, type CaptureRange } from '../captureSettings'
import { useMotionLanguage, useMotionStore } from '../store'
import { formatTransportTime, parseTransportTime } from '../time'
import { PropertySection } from './PropertyGroup'

type Draft = { enabled: boolean; start: string; end: string | null }
const initial: Draft = { enabled: false, start: '0', end: null }
const timeText = (n: number) => String(Math.round(n * 1000000) / 1000000)

// Keep transport syntax, but parse the complete decimal once. Accumulating
// fractional digits can turn "0.3" into 0.30000000000000004.
export function parseMark(text: string) {
  if (parseTransportTime(text) === null) return NaN
  const [a, b] = text.trim().split(':')
  return b === undefined ? Number(a) : Number(a) * 60 + Number(b)
}

// The player sends float seconds. A six-decimal display can put an exact
// frame just beyond its own boundary, e.g. 1/60 -> 0.016667.
export function captureMark(time: number, fps: number, speed: number) {
  const grid = Math.round(time * fps / speed) / fps * speed
  const value = Math.fround(grid) === Math.fround(time) ? grid : time
  const text = timeText(value)
  const parsed = parseMark(text)
  if (parsed > grid && value <= grid) return timeText(parsed - 0.000001)
  if (parsed <= grid && value > grid) return timeText(parsed + 0.000001)
  return text
}

function loadDraft(key: string): Draft {
  try {
    const d = JSON.parse(sessionStorage.getItem(key) || 'null')
    if (typeof d?.enabled === 'boolean' && typeof d.start === 'string' && (d.end === null || typeof d.end === 'string')) return d
  } catch { /* Optional session storage. */ }
  return initial
}

export function useCaptureRange(offline: boolean, fps: number) {
  const song = useMotionStore(s => s.loaded.motionKey)
  const duration = useMotionStore(s => s.player.duration)
  const speed = useMotionStore(s => s.player.speed)
  const key = captureKey + '.selection.' + song
  const [saved, setSaved] = React.useState(() => ({ key, draft: loadDraft(key) }))
  const draft = saved.key === key ? saved.draft : loadDraft(key)
  const patch = (change: Partial<Draft>) => {
    const next = { ...draft, ...change }
    setSaved({ key, draft: next })
    if (song) {
      try { sessionStorage.setItem(key, JSON.stringify(next)) } catch { /* Keep the in-memory value. */ }
    }
  }
  // A null end is an explicit "to end" marker. Keep the exact duration
  // from the bridge instead of rounding the last source sample into another frame.
  const range: CaptureRange | undefined = offline && song && draft.enabled ? {
    inPoint: parseMark(draft.start),
    outPoint: draft.end === null || draft.end === timeText(duration) ? duration : parseMark(draft.end),
  } : undefined
  const frames = exportFrames(range?.inPoint ?? 0, range?.outPoint ?? duration, duration, fps, speed)
  return { range, draft, patch, duration, frames, fps, speed }
}

export function CaptureRangeEditor({ selection, disabled }: {
  selection: ReturnType<typeof useCaptureRange>; disabled: boolean
}) {
  const lang = useMotionLanguage()
  const { range, draft, patch, duration, frames, fps, speed } = selection
  const current = useMotionStore(s => s.player.time)
  const clamp = (n: number) => Math.min(duration, Math.max(0, n))
  const start = range && Number.isFinite(range.inPoint) ? clamp(range.inPoint) : 0
  const end = range && Number.isFinite(range.outPoint) ? clamp(range.outPoint) : duration
  const unavailable = disabled || !(duration > 0)
  return <PropertySection divided={false} bodyClassName="space-y-3 p-3.5">
    <div className="flex flex-wrap items-center justify-between gap-2">
      <span className="text-sm font-medium">{label(lang, 'selection')}</span>
      <div className="flex gap-1">
        {(['all', 'range'] as const).map(mode =>
          <Button key={mode} size="sm" disabled={unavailable} aria-pressed={!!range === (mode === 'range')}
            variant={!!range === (mode === 'range') ? 'default' : 'outline'}
            onClick={() => patch({ enabled: mode === 'range' })}>{label(lang, mode)}</Button>)}
      </div>
    </div>
    {range && <>
      <Slider className="my-1 h-5" disabled={unavailable} min={0} max={duration} step={0.001}
        value={[Math.min(start, end), Math.max(start, end)]}
        thumbLabels={[label(lang, 'in'), label(lang, 'out')]}
        onValueChange={([a, b]) => patch({ start: timeText(a), end: b >= duration - 0.0005 ? null : timeText(b) })} />
      <div className="grid grid-cols-[repeat(auto-fit,minmax(min(100%,13rem),1fr))] gap-3">
        {(['in', 'out'] as const).map(point => {
          const isStart = point === 'in'
          const update = (value: string) => patch(isStart ? { start: value } : { end: value })
          return <div key={point} className="space-y-1">
            <div className="text-xs text-muted-foreground">{label(lang, point)} · s / mm:ss</div>
            <div className="flex items-center gap-1.5">
              <Input className="min-w-0 tabular-nums" aria-label={label(lang, point)} disabled={unavailable}
                value={isStart ? draft.start : draft.end ?? timeText(duration)}
                inputMode="decimal" aria-invalid={!frames} onChange={e => update(e.target.value)} />
              <Button size="sm" variant="outline" disabled={unavailable}
                aria-label={label(lang, point) + ' · ' + label(lang, 'now')}
                onClick={() => update(current >= duration ? timeText(duration) : captureMark(clamp(current), fps, speed))}>{label(lang, 'now')}</Button>
            </div>
          </div>
        })}
      </div>
      <div className="flex flex-wrap items-center gap-2 text-xs">
        <span className="mr-auto tabular-nums">{frames > 0 && formatTransportTime(frames / fps) + ' · ' + frames + ' ' + label(lang, 'frames')}</span>
        <Button variant="ghost" size="sm" disabled={unavailable} onClick={() => patch({ end: null })}>{label(lang, 'end')}</Button>
        <Button variant="ghost" size="sm" disabled={unavailable} onClick={() => patch({ start: '0', end: null })}>{label(lang, 'reset')}</Button>
      </div>
    </>}
  </PropertySection>
}
