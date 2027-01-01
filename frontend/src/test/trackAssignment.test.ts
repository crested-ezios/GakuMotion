import { expect, it } from 'vitest'
import { alignableSlots, matchingTrack } from '../motion/trackAssignment'
import type { LibraryEntry, StageSlotState } from '../motion/protocol/coreTypes'

const slots = Array.from({ length: 5 }, (_, i) => ({
  slotIndex: i, sourceSlotIndex: i, occupied: true, hasTrackMotion: i === 0,
} as StageSlotState))
const song = {
  title: 'Song_01', directory: 'songs/one',
  positions: [1, 2, 3].map(slot => ({ slot, hasMotion: true })),
} as LibraryEntry
const next = { ...song, id: 'two', title: 'Song_02', directory: 'songs/two', hasMotion: true }

it('uses embedded tracks first and leaves extra actors untouched', () => {
  expect(slots.map(slot => matchingTrack(song, [next], slot))).toEqual([null, '', '', null, null])
  expect(alignableSlots(song, slots)).toEqual(slots.slice(1, 3))
  expect(alignableSlots(song, [slots[0], slots[2], slots[4]])).toEqual([slots[2]])
  expect(alignableSlots(song, slots.slice(1))).toEqual([])
  expect(matchingTrack(song, [], { ...slots[1], hasTrackMotion: true })).toBeNull()
})

it('falls back to a unique sibling only', () => {
  const solo = { ...song, positions: [] }
  expect(matchingTrack(solo, [next], slots[1])).toBe('two')
  expect(matchingTrack(solo, [next, next], slots[1])).toBeNull()
  expect(matchingTrack(solo, [{ ...next, directory: 'other/two' }], slots[1])).toBeNull()
})

it('recognizes directional, Place and numbered cast tracks without guessing duplicates', () => {
  const match = (title: string, names: string[], index: number) => matchingTrack(
    { ...song, id: 'main', title, positions: [] },
    names.map(title => ({ ...next, title, id: title })), slots[index])
  expect(match('Dance_C', ['Dance_L', 'Dance_R'], 1)).toBe('Dance_L')
  expect(match('Dance_C', ['Dance_L', 'Dance_R'], 2)).toBe('Dance_R')
  expect(match('Dance_C', ['Dance_R'], 1)).toBeNull()
  expect(match('Dance_C', ['Dance_D'], 1)).toBe('Dance_D')
  expect(match('Dance_Place01', ['Dance_Place02'], 1)).toBe('Dance_Place02')
  expect(match('Dance_01_Aya', ['Dance_02_Bob'], 1)).toBe('Dance_02_Bob')
  expect(match('Dance_01_Aya', ['Dance_02_Bob', 'Dance_02_Eve'], 1)).toBeNull()
})
