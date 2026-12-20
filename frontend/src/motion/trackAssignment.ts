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
  const name = siblingTrack(song.title, slot.slotIndex)
  if (!name) return null
  const parent = (path: string) => path.replaceAll('\\', '/').split('/').slice(0, -1).join('/')
  const results = library.filter(m => m.hasMotion && m.title === name && parent(m.directory) === parent(song.directory))
  return results.length === 1 ? results[0].id : null
}

export function alignableSlots(song: LibraryEntry, slots: StageSlotState[]) {
  const hasPosition = (s: StageSlotState) => s.occupied && song.positions.some(p => p.slot === s.sourceSlotIndex + 1)
  if (!slots.some(s => s.slotIndex === 0 && hasPosition(s))) return []
  return slots.filter(s => s.slotIndex > 0 && hasPosition(s))
}
