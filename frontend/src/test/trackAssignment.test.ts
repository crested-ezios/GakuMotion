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
