import type { LibraryEntry, StageSlotState } from './protocol/coreTypes'

// Match only sibling clips with the same stem and a numeric or alphabetic suffix.
export function siblingTrack(name: string, index: number) {
  const match = name.match(/^(.*?)([ _.-]+)(\d+|[A-Za-z])$/)
  if (!match) return null
  const suffix = match[3]
  if (/^\d+$/.test(suffix)) return match[1] + match[2] + String(Number(suffix) + index).padStart(suffix.length, '0')
  const code = suffix.charCodeAt(0) + index
  if (code > (suffix === suffix.toLowerCase() ? 122 : 90)) return null
  return match[1] + match[2] + String.fromCharCode(code)
}

// Empty string selects an embedded track. null means no unique match.
export function matchingTrack(song: LibraryEntry, library: LibraryEntry[], slot: StageSlotState): string | null {
  if (!slot.occupied || !slot.slotIndex || slot.hasTrackMotion) return null
  if (song.positions.some(p => p.slot === slot.sourceSlotIndex + 1 && p.hasMotion)) return ''
  const parent = (path: string) => path.replaceAll('\\', '/').split('/').slice(0, -1).join('/')
  const peers = library.filter(m => m.hasMotion && m.id !== song.id && parent(m.directory) === parent(song.directory))
  const index = slot.slotIndex
  const name = siblingTrack(song.title, index)
  let results = peers.filter(m => m.title === name)
  // A centre/left/right set takes precedence over sequential letters.
  if (/[ _.-]c$/i.test(song.title)) {
    const stem = song.title.slice(0, -1)
    const sides = peers.filter(m => m.title.slice(0, -1) === stem && /[lr]$/i.test(m.title))
    if (sides.length) results = sides.filter(m => m.title.slice(-1).toUpperCase() === ['C', 'L', 'R'][index])
  }
  if (!name) {
    const numbered = song.title.match(/^(.+?[ _.-](?:Place)?)(\d+)(?:[ _.-].+)?$/i)
    if (numbered) {
      const prefix = numbered[1] + String(Number(numbered[2]) + index).padStart(numbered[2].length, '0')
      results = peers.filter(m => m.title === prefix ||
        (m.title.startsWith(prefix) && /^[ _.-]/.test(m.title.slice(prefix.length))))
    }
  }
  return results.length === 1 ? results[0].id : null
}

export function alignableSlots(song: LibraryEntry, slots: StageSlotState[]) {
  const hasPosition = (s: StageSlotState) => s.occupied && song.positions.some(p => p.slot === s.sourceSlotIndex + 1)
  if (!slots.some(s => s.slotIndex === 0 && hasPosition(s))) return []
  return slots.filter(s => s.slotIndex > 0 && hasPosition(s))
}
