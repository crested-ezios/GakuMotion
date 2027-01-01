import type { CaptureRequest, CaptureSettings } from './protocol'

export const captureKey = 'gakumotion.capture.v2'
export const rates = [24, 25, 30, 48, 50, 60, 90, 120]
export const encoders = {
  h264_nvenc: 'H.264 · NVENC', hevc_nvenc: 'HEVC · NVENC',
  h264_amf: 'H.264 · AMF', hevc_amf: 'HEVC · AMF',
  h264_qsv: 'H.264 · QSV', hevc_qsv: 'HEVC · QSV',
  libx264: 'H.264 · x264', libx265: 'HEVC · x265',
}
export const supportsCq = (id: string) => id === 'auto' || id.endsWith('_nvenc')

const defaults: CaptureSettings = {
  whole: true, offline: true, clean: true, fps: 60, size: 'fit1080', format: 'mp4', encoder: 'auto',
  audio: true, audioCodec: 'aac', audioKbps: 256, width: 1920, height: 1080,
  rateControl: 'quality', bitrateMbps: 24, peakMbps: 40, customCq: 18,
}

export function normalizeCaptureSettings(input: CaptureSettings) {
  const next = { ...input }
  if (next.offline) {
    next.whole = next.clean = true
    if (next.fps !== 120) next.fps = 60
  }
  if (next.format !== 'mp4' && next.audioCodec === 'alac') {
    next.audioCodec = 'aac'
    next.audioKbps = 256
  }
  if (!supportsCq(next.encoder) && next.rateControl === 'cq') next.rateControl = 'quality'
  return next
}

const integerIn = (value: number, min: number, max: number) =>
  Number.isInteger(value) && value >= min && value <= max

export function settingError(s: CaptureSettings) {
  if (s.size === 'custom' && (![s.width, s.height].every(n => integerIn(n, 64, 4096) && n % 2 === 0)
    || s.width * s.height > 4096 * 2160)) return 'badSize'
  if (s.rateControl === 'cq' && (!supportsCq(s.encoder) || !integerIn(s.customCq, 1, 51))) return 'badCq'
  if ((s.rateControl === 'cbr' || s.rateControl === 'vbr') && !integerIn(s.bitrateMbps, 1, 200)) return 'badRate'
  if (s.rateControl === 'vbr' && !integerIn(s.peakMbps, s.bitrateMbps + 1, 200)) return 'badPeak'
}

export function readCaptureSettings(): CaptureSettings {
  try {
    const raw = JSON.parse(localStorage.getItem(captureKey) || '{}')
    const s = { ...defaults }
    for (const key of Object.keys(s) as Array<keyof CaptureSettings>) {
      if (typeof raw[key] === typeof s[key]) Object.assign(s, { [key]: raw[key] })
    }
    if (!rates.includes(s.fps) || ![128, 192, 256, 320].includes(s.audioKbps) ||
      !['quality', 'cbr', 'vbr', 'cq'].includes(s.rateControl) ||
      !['source', 'fit1080', '720', '1080', '1440', '1602', '2160', 'custom'].includes(s.size) ||
      !['mp4', 'mkv', 'mov'].includes(s.format) || !['aac', 'alac'].includes(s.audioCodec) ||
      (s.encoder !== 'auto' && !Object.hasOwn(encoders, s.encoder)) || settingError(s)) return { ...defaults }
    return normalizeCaptureSettings(s)
  } catch { return { ...defaults } }
}

export function saveCaptureSettings(s: CaptureSettings) {
  if (settingError(s)) return
  try { localStorage.setItem(captureKey, JSON.stringify(s)) } catch { /* Storage is optional in WebView. */ }
}

export interface CaptureRange { inPoint: number; outPoint: number }

// Never forward hidden controls, stale range points or a dormant CQ/peak setting.
export function captureRequest(s: CaptureSettings, generation: number, range?: CaptureRange): CaptureRequest {
  const { rateControl, bitrateMbps, peakMbps, customCq, width, height, ...base } = s
  return {
    op: 'start', ...base,
    ...(s.size === 'custom' ? { width, height } : {}),
    ...(rateControl === 'quality' ? {} : { rateControl }),
    ...(rateControl === 'vbr' || rateControl === 'cbr' ? { bitrateMbps } : {}),
    ...(rateControl === 'vbr' ? { peakMbps } : {}),
    ...(rateControl === 'cq' ? { customCq } : {}),
    ...(s.offline && range ? { range: true, generation, ...range } : {}),
  }
}

export function exportFrames(start: number, end: number, duration: number, fps: number, speed: number) {
  if (!(start >= 0 && end <= duration && start < end && speed > 0)) return 0
  const index = (time: number) => {
    const i = Math.floor(time * fps / speed)
    return i / fps * speed < time ? i + 1 : i
  }
  const stop = index(end)
  const extra = stop > 1 && Math.fround((stop - 1) / fps * speed) >= duration ? 1 : 0
  return Math.max(0, stop - extra - index(start))
}
