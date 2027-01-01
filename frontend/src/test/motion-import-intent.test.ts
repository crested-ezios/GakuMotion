import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest'
import { MotionMockBridgeClient } from '@/motion/mock'
import { IMPORT_SLOT, defaultPerformanceTiming, type EditEntryInfo } from '@/motion/protocol'
import { MotionStore } from '@/motion/store'

describe('Motion import edit intent', () => {
  let bridge: MotionMockBridgeClient
  let store: MotionStore

  beforeEach(async () => {
    bridge = new MotionMockBridgeClient({ capabilityProfile: 'full' })
    store = new MotionStore(bridge)
    await store.start()
  })

  afterEach(() => {
    store.reset()
    bridge.close()
    vi.restoreAllMocks()
  })

  async function edit(hasFacial: boolean[], hasMedia = false) {
    const info: EditEntryInfo = {
      key: 'starlight-step',
      title: 'Synthetic',
      hasFacial: hasFacial[0],
      hasAudio: hasMedia,
      hasCamera: hasMedia,
      isGroup: hasFacial.length > 1,
      timing: defaultPerformanceTiming(),
      positions: hasFacial.map((facial, i) => ({
        slot: i + 1, x: i, y: 0, z: 0, yawDegrees: 15 * i, hasMotion: true, hasFacial: facial,
      })),
    }
    vi.spyOn(bridge, 'request').mockResolvedValueOnce(info)
    await store.openImportEdit(info.key)
    expect(store.importFormError()).toBeNull()
  }

  function select(kind: 'motion' | 'facial', value: string, index = 0) {
    const slot = store.getState().importForm.positions[index][kind]
    const selection = slot.candidates.indexOf(value)
    expect(selection).toBeGreaterThanOrEqual(0)
    store.setImportPositionSelection(index, kind, selection)
  }

  it('leaves absent tracks alone on title, timing and camera edits', async () => {
    await edit([false])
    expect(store.importFormPicks()).toMatchObject({
      facial: IMPORT_SLOT.keepEmpty, camera: IMPORT_SLOT.keepEmpty, audio: IMPORT_SLOT.keepEmpty,
    })
    store.setImportTitle('Edited title')
    store.setImportTiming('facial', { speed: 0, offsetSeconds: -0.125 })
    expect(store.buildImportRequest()).toMatchObject({
      title: 'Edited title', disableMorph: false, clearAudio: false, clearCamera: false,
      sourceFps: 0, fps: 0, rebakeOutput: false, motionFile: '', facialFile: '',
      timing: { facial: { speed: 0, offsetSeconds: -0.125 } },
    })
    await store.importPickSlotFile('camera', 'camera.vmd')
    const request = store.buildImportRequest()
    expect(request).toMatchObject({ cameraFile: 'camera.vmd', clearCamera: false, disableMorph: false })
    expect(request).not.toHaveProperty('positions')
  })

  it.each([false, true])('distinguishes explicit clear from keep when tracks exist: %s', async (present) => {
    await edit([present], present)
    select('facial', IMPORT_SLOT.clear)
    for (const kind of ['camera', 'audio'] as const) {
      store.setImportSelection(kind, store.getState().importForm.slots[kind].candidates.indexOf(IMPORT_SLOT.clear))
    }
    await store.importAppendFiles(['face.vmd', 'camera.vmd', 'song.wav'])
    expect(store.buildImportRequest()).toMatchObject({
      disableMorph: true, clearAudio: true, clearCamera: true, facialFile: '', cameraFile: '', audioFile: '',
    })
    select('facial', present ? IMPORT_SLOT.keepTrack : IMPORT_SLOT.keepEmpty)
    expect(store.buildImportRequest().disableMorph).toBe(false)
    select('facial', 'face.vmd')
    expect(store.buildImportRequest()).toMatchObject({ disableMorph: false, facialFile: 'face.vmd' })
  })

  it('preserves source slots and independent timings across replace, swap, undo and shrink', async () => {
    await edit([true, false])
    store.setImportPositionTiming(1, 'motion', { speed: 1.25, offsetSeconds: -0.5 })
    store.setImportPositionTiming(1, 'facial', { speed: 0.75 })
    store.moveImportPosition(1, -1)
    const before = store.buildImportRequest()
    expect(before.disableMorph).toBe(false)
    expect(before.positions).toMatchObject([
      { slot: 1, sourceSlot: 2, preserveExisting: true, disableMorph: false, x: 0 },
      { slot: 2, sourceSlot: 1, preserveExisting: true, disableMorph: false, x: 1, yawDegrees: 15 },
    ])
    expect(before.timing.motion).toEqual({ speed: 1.25, offsetSeconds: -0.5 })
    expect(before.timing.facial.speed).toBe(0.75)
    await store.importPickPositionFile(0, 'motion', 'replacement.vmd')
    expect(store.buildImportRequest()).toMatchObject({
      motionFile: 'replacement.vmd', disableMorph: true,
      positions: [
        { sourceSlot: 2, motionVmd: 'replacement.vmd', preserveExisting: false, disableMorph: true },
        { sourceSlot: 1, preserveExisting: true, disableMorph: false },
      ],
    })
    select('motion', IMPORT_SLOT.keepMotion)
    expect(store.importFormError()).toBeNull()
    expect(store.buildImportRequest()).toEqual(before)
    select('facial', IMPORT_SLOT.clear, 1)
    expect(store.buildImportRequest().positions?.map(p => p.disableMorph)).toEqual([false, true])
    store.removeImportPosition(1)
    expect(store.buildImportRequest()).toMatchObject({
      isGroup: false, disableMorph: false,
      positions: [{ slot: 1, sourceSlot: 2, preserveExisting: true, disableMorph: false }],
    })
  })

  it('sends explicit frame rates to kept and replaced slots and removes them on reset', async () => {
    await edit([false, true])
    await store.importPickPositionFile(1, 'motion', 'replacement.vmd')
    const initial = store.buildImportRequest()
    store.setImportSourceFps(25)
    expect(store.buildImportRequest()).toMatchObject({
      sourceFps: 25, fps: 0, rebakeOutput: false,
      positions: [{ sourceFps: 25 }, { sourceFps: 25 }],
    })
    store.setImportOutputFps(60)
    const baked = store.buildImportRequest()
    expect(baked).toMatchObject({
      sourceFps: 25, fps: 60, rebakeOutput: true, disableMorph: false,
      positions: [
        { sourceSlot: 1, sourceFps: 25, rebakeOutput: true, preserveExisting: true, disableMorph: false },
        { sourceSlot: 2, sourceFps: 25, rebakeOutput: true, preserveExisting: false, disableMorph: false },
      ],
    })
    store.setImportSourceFps(0)
    store.setImportOutputFps(0)
    expect(store.buildImportRequest()).toEqual(initial)
    for (const slot of initial.positions!) {
      expect(slot).not.toHaveProperty('sourceFps')
      expect(slot).not.toHaveProperty('rebakeOutput')
    }
  })

  it('keeps a new import automatic except for explicitly skipped tracks when candidates change', async () => {
    await store.openImportNew(['one.vmd', 'two.vmd'])
    store.setImportSourceFps(30)
    store.setImportOutputFps(60)
    select('facial', IMPORT_SLOT.skip, 1)
    store.setImportSelection('audio', store.getState().importForm.slots.audio.candidates.indexOf(IMPORT_SLOT.skip))
    await store.importPickPositionFile(0, 'motion', 'other.vmd')
    await store.importAppendFiles(['face.vmd', 'song.wav'])
    expect(store.importFormError()).toBeNull()
    const request = store.buildImportRequest()
    expect(request).toMatchObject({
      editKey: '', sourceFps: 30, fps: 60, rebakeOutput: false, disableMorph: false,
      clearAudio: true, audioFile: '',
      positions: [
        { motionVmd: 'other.vmd', morphVmd: 'face.vmd', sourceFps: 30, disableMorph: false },
        { sourceFps: 30, disableMorph: true },
      ],
    })
    expect(request.positions?.[1]).not.toHaveProperty('morphVmd')
  })
})
