import { afterEach, describe, expect, it, vi } from 'vitest'
import { MotionMockBridgeClient, type MockCapabilityProfile } from '@/motion/mock'
import { BridgeError } from '@/motion/protocol'
import { MotionStore, shallowEqual } from '@/motion/store'

async function startedStore(capabilityProfile: MockCapabilityProfile = 'full') {
  const bridge = new MotionMockBridgeClient({ capabilityProfile })
  const store = new MotionStore(bridge)
  await store.start()
  return { bridge, store }
}

afterEach(() => {
  vi.restoreAllMocks()
})

describe('MotionStore startup', () => {
  it('negotiates full capabilities by default and supports phase1 degradation profile', async () => {
    const { bridge, store } = await startedStore('full')
    const state = store.getState()
    expect(state.ready).toBe(true)
    expect(state.connected).toBe(true)
    expect(state.bridgeKind).toBe('mock')
    expect(state.library.entries.length).toBe(5)
    expect(state.permission.injectionAllowed).toBe(true)
    expect(store.supports('player.play')).toBe(true)
    expect(store.supports('library.import')).toBe(true)
    expect(store.supports('actors.getPortrait')).toBe(true)
    expect(store.supports('formation.selectSlot')).toBe(true)
    expect(store.supports('formation.swapSlots')).toBe(true)
    bridge.close()

    const phase1 = await startedStore('phase1')
    expect(phase1.store.supports('player.play')).toBe(true)
    expect(phase1.store.supports('library.import')).toBe(false)
    expect(phase1.store.supports('dialog.pickFile')).toBe(false)
    expect(phase1.store.supports('actors.getPortrait')).toBe(false)
    expect(phase1.store.supports('formation.selectSlot')).toBe(false)
    phase1.bridge.close()
  })
})

describe('MotionStore transport', () => {
  it('plays, pauses and stops a loaded motion', async () => {
    const { bridge, store } = await startedStore()
    await store.selectMotion('hikari-no-saki', true)
    expect(store.getState().player.state).toBe('playing')
    await store.pause()
    expect(store.getState().player.state).toBe('paused')
    await store.play()
    expect(store.getState().player.state).toBe('playing')
    await store.stop()
    expect(store.getState().player.state).toBe('stopped')
    expect(store.getState().player.time).toBe(0)
    bridge.close()
  })

  it('plays a preview from its current time and resumes a paused motion', async () => {
    const { bridge, store } = await startedStore()
    await store.selectMotion('hikari-no-saki', false)
    await bridge.request('player.scrubBegin', { seconds: 12 })
    await bridge.request('player.scrubEnd', { seconds: 12 })
    expect(store.getState().player).toMatchObject({ state: 'preview', time: 12 })
    const request = vi.spyOn(bridge, 'request')
    await store.play()
    expect(request).toHaveBeenLastCalledWith('player.play')
    expect(store.getState().player).toMatchObject({ state: 'playing', time: 12 })
    await store.pause()
    await store.play()
    expect(request).toHaveBeenLastCalledWith('player.resume')
    bridge.close()
  })

  it('seeks relative within clip bounds via seekRelative', async () => {
    const { bridge, store } = await startedStore()
    await store.selectMotion('hikari-no-saki', false)
    await store.seekRelative(10)
    expect(store.getState().player.time).toBeCloseTo(10)
    await store.seekRelative(-25)
    expect(store.getState().player.time).toBe(0)
    await store.seekRelative(9999)
    expect(store.getState().player.time).toBeCloseTo(store.getState().player.duration)
    bridge.close()
  })

  it('updates UI filter, sort, and precision panel preferences locally', async () => {
    const { bridge, store } = await startedStore()
    store.setLibraryFilter('camera')
    store.setLibrarySort('durationDesc')
    store.setSeekStepSeconds(10)
    store.setPrecisionPanelOpen(true)
    store.setPrecisionPanelPinned(true)
    expect(store.getState().libraryFilter).toBe('camera')
    expect(store.getState().librarySort).toBe('durationDesc')
    expect(store.getState().seekStepSeconds).toBe(10)
    expect(store.getState().precisionPanelOpen).toBe(true)
    expect(store.getState().precisionPanelPinned).toBe(true)
    bridge.close()
  })

  it('sends the three-stage scrub sequence', async () => {
    const { bridge, store } = await startedStore()
    await store.selectMotion('hikari-no-saki', false)
    const spy = vi.spyOn(bridge, 'request')
    store.scrubStart(10)
    store.scrubMove(20)
    store.scrubCommit(30)
    expect(spy.mock.calls.map((call) => call[0])).toEqual([
      'player.scrubBegin',
      'player.scrubUpdate',
      'player.scrubEnd',
    ])
    expect(store.getState().scrub.active).toBe(false)
    bridge.close()
  })

  it('does not let an older scrub rejection cancel a newer drag', async () => {
    const { bridge, store } = await startedStore()
    await store.selectMotion('hikari-no-saki', false)
    store.scrubStart(10)
    vi.spyOn(bridge, 'request').mockRejectedValueOnce(new BridgeError('not_allowed', 'old scrub'))
    store.scrubCommit(20)
    store.scrubStart(30)
    await Promise.resolve()
    expect(store.getState().scrub).toEqual({ active: true, value: 30 })
    expect(store.getState().actionError).toBeNull()
    store.reset()
    bridge.close()
  })

  it.each([false, true])('confirms the applied scrub beyond the target (event first: %s)', async (eventFirst) => {
    const { bridge, store } = await startedStore()
    await store.selectMotion('hikari-no-saki', false)
    store.scrubStart(10)
    vi.spyOn(bridge, 'request').mockResolvedValueOnce({ commitId: 8 })
    const player = { ...store.getState().player, state: 'playing' as const, fps: 30 }
    bridge.push('player.stateChanged', { ...player, time: 10, lastAppliedScrubCommitId: 7 })
    store.scrubCommit(12)

    bridge.push('player.stateChanged', { ...player, time: 12, lastAppliedScrubCommitId: 7 })
    expect(store.getState().scrub.pending).toBe(true)
    if (!eventFirst) await Promise.resolve()

    bridge.push('player.stateChanged', { ...player, time: 12.05, lastAppliedScrubCommitId: 8 })
    if (eventFirst) expect(store.getState().scrub.pending).toBe(true)
    await Promise.resolve()
    expect(store.getState().scrub.pending).toBeUndefined()
    expect(store.getState().player.time).toBe(12.05)
    store.reset()
    bridge.close()
  })

  it('falls back to the native time on a rejected or unconfirmed scrub', async () => {
    const { bridge, store } = await startedStore()
    await store.selectMotion('hikari-no-saki', false)
    vi.useFakeTimers()
    try {
      const request = vi.spyOn(bridge, 'request').mockResolvedValue({})
      store.scrubStart(10)
      request.mockRejectedValueOnce(new BridgeError('not_allowed', 'cannot scrub'))
      store.scrubCommit(20)
      await Promise.resolve()
      expect(store.getState().scrub.pending).toBeUndefined()
      expect(store.getState().actionError).toContain('cannot scrub')
      store.scrubStart(30)
      store.scrubCommit(40)
      bridge.push('player.stateChanged', { ...store.getState().player, time: 30 })
      expect(store.getState().scrub.pending).toBe(true)
      await vi.advanceTimersByTimeAsync(2000)
      expect(store.getState().scrub.pending).toBeUndefined()
      expect(store.getState().player.time).toBe(30)
    } finally {
      store.reset()
      bridge.close()
      vi.useRealTimers()
    }
  })

  it('drops an active scrub without committing on permission loss', async () => {
    const { bridge, store } = await startedStore()
    await store.selectMotion('hikari-no-saki', true)
    store.scrubStart(10)
    const spy = vi.spyOn(bridge, 'request')
    bridge.setPermission(false, '截图保护未就绪')
    expect(store.getState().scrub.active).toBe(false)
    expect(store.getState().permission.injectionAllowed).toBe(false)
    expect(spy.mock.calls.map((call) => call[0])).not.toContain('player.scrubEnd')
    bridge.close()
  })

  it('ignores a scrub receipt from before permission loss after a new commit', async () => {
    const { bridge, store } = await startedStore()
    try {
      await store.selectMotion('hikari-no-saki', false)
      const request = vi.spyOn(bridge, 'request')
      let resolveOld!: (receipt: { commitId: number }) => void
      let resolveCurrent!: (receipt: { commitId: number }) => void
      const oldReceipt = new Promise<{ commitId: number }>((resolve) => { resolveOld = resolve })
      const currentReceipt = new Promise<{ commitId: number }>((resolve) => { resolveCurrent = resolve })
      const player = store.getState().player

      store.scrubStart(0)
      request.mockReturnValueOnce(oldReceipt)
      store.scrubCommit(14)
      bridge.push('player.stateChanged', { ...player, time: 14, lastAppliedScrubCommitId: 11 })
      expect(store.getState().scrub).toMatchObject({ pending: true, value: 14 })

      bridge.setPermission(false, 'Photography ended')
      bridge.push('player.stateChanged', { ...player, state: 'stopped', time: 0, lastAppliedScrubCommitId: 11 })
      expect(store.getState().scrub).toEqual({ active: false, value: 0 })
      expect(store.getState().permission.injectionAllowed).toBe(false)

      bridge.setPermission(true)
      store.scrubStart(0)
      request.mockReturnValueOnce(currentReceipt)
      store.scrubCommit(6)
      bridge.push('player.stateChanged', { ...player, time: 6, lastAppliedScrubCommitId: 12 })
      resolveOld({ commitId: 11 })
      await Promise.resolve()
      expect(store.getState().scrub).toEqual({ active: false, value: 6, pending: true })
      expect(store.getState().actionError).toBeNull()

      resolveCurrent({ commitId: 12 })
      await Promise.resolve()
      expect(store.getState().scrub).toEqual({ active: false, value: 0 })
      expect(store.getState().player.time).toBe(6)
      expect(request.mock.calls.filter(([method]) => method === 'player.scrubEnd')).toEqual([
        ['player.scrubEnd', { seconds: 14 }],
        ['player.scrubEnd', { seconds: 6 }],
      ])
    } finally {
      store.reset()
      bridge.close()
    }
  })

  it('drops scrub when the loaded motion identity changes', async () => {
    const { bridge, store } = await startedStore()
    await store.selectMotion('hikari-no-saki', true)
    store.scrubStart(10)
    await store.selectMotion('starlight-step', true)
    expect(store.getState().scrub.active).toBe(false)
    bridge.close()
  })

  it('validates time and frame navigation inputs', async () => {
    const { bridge, store } = await startedStore()
    await store.selectMotion('hikari-no-saki', false)
    await store.seekTime('abc')
    expect(store.getState().navigationError).toContain('时间格式无效')
    await store.seekTime('99999')
    expect(store.getState().navigationError).toContain('时间超出演出时长')
    await store.seekTime('00:10.000')
    expect(store.getState().navigationError).toBeNull()
    expect(store.getState().player.time).toBeCloseTo(10)
    await store.seekFrame('-1')
    expect(store.getState().navigationError).toContain('帧号格式无效')
    await store.seekFrame('999999')
    expect(store.getState().navigationError).toContain('帧号超出范围')
    await store.seekFrame('60')
    expect(store.getState().navigationError).toBeNull()
    expect(store.getState().player.state).toBe('paused')
    bridge.close()
  })

  it('saves volume only on commit', async () => {
    const { bridge, store } = await startedStore()
    const spy = vi.spyOn(bridge, 'request')
    store.setVolume(40)
    expect(spy.mock.calls.map((call) => call[0])).not.toContain('player.saveVolume')
    store.commitVolume(40)
    const methods = spy.mock.calls.map((call) => call[0])
    expect(methods).toContain('player.setVolume')
    expect(methods).toContain('player.saveVolume')
    await new Promise((resolve) => setTimeout(resolve, 30))
    expect(bridge.savedVolume()).toBeCloseTo(0.4)
    bridge.close()
  })
})

describe('MotionStore library guards', () => {
  it('selects with the current revision and reports stale revisions', async () => {
    const { bridge, store } = await startedStore()
    await store.selectMotion('hikari-no-saki', true)
    expect(store.getState().loaded.motionKey).toBe('hikari-no-saki')
    await bridge.request('library.delete', { key: 'encore-demo', revision: store.getState().library.revision })
    vi.spyOn(bridge, 'request').mockImplementationOnce(async () => {
      throw new BridgeError('stale_revision', '曲库已变化')
    })
    await store.selectMotion('hikari-no-saki', true)
    expect(store.getState().actionError).toContain('曲库已变化')
    bridge.close()
  })

  it('deletes through the confirmation flow with a revision guard', async () => {
    const { bridge, store } = await startedStore()
    store.requestDelete('encore-demo')
    expect(store.getState().pendingDelete?.key).toBe('encore-demo')
    expect(store.deleteGuardChanged()).toBe(false)
    await store.confirmDelete()
    expect(store.getState().pendingDelete).toBeNull()
    expect(store.getState().library.entries.some((entry) => entry.id === 'encore-demo')).toBe(false)
    bridge.close()
  })

  it('blocks deletion when the library changed after the dialog opened', async () => {
    const { bridge, store } = await startedStore()
    store.requestDelete('encore-demo')
    await bridge.request('library.delete', { key: 'practice-room', revision: store.getState().library.revision })
    expect(store.deleteGuardChanged()).toBe(true)
    const spy = vi.spyOn(bridge, 'request')
    await store.confirmDelete()
    expect(spy).not.toHaveBeenCalled()
    expect(store.getState().pendingDelete).not.toBeNull()
    bridge.close()
  })

  it('marks the dialog stale when native rejects with stale_revision', async () => {
    const { bridge, store } = await startedStore()
    store.requestDelete('encore-demo')
    vi.spyOn(bridge, 'request').mockImplementationOnce(async () => {
      throw new BridgeError('stale_revision', '曲库已变化')
    })
    await store.confirmDelete()
    expect(store.getState().deleteStale).toBe(true)
    expect(store.deleteGuardChanged()).toBe(true)
    bridge.close()
  })

  it('cycles play modes through cyclePlayMode cleanly', async () => {
    const { bridge, store } = await startedStore()
    const initial = store.getState().player.playMode
    await store.cyclePlayMode()
    expect(store.getState().player.playMode).toBe((initial + 1) % 4)
    bridge.close()
  })
})

describe('MotionStore import transaction', () => {
  it.each(['library-first', 'receipt-first', 'unattributed', 'legacy-single'] as const)(
    'uses the import result to assign selection, preview and cover (%s)',
    async (order) => {
      const { bridge, store } = await startedStore()
      try {
        const library = store.getState().library
        const track = (id: string) => ({
          ...library.entries[0], id, title: id, directory: id, hasCover: false, hasAudio: false,
        })
        const actual = track('committed-track')
        const other = track('unrelated-track')
        const cover = 'data:image/png;base64,dGVzdA=='
        const updateLibrary = (...entries: typeof library.entries) => bridge.push('library.changed', {
          ...library, revision: store.getState().library.revision + 1, entries: [...entries, ...library.entries],
        })

        await store.openImportNew(['C:\\Drop\\Performance_motion.vmd'])
        store.setImportCover('custom', cover)
        const request = bridge.request.bind(bridge)
        const spy = vi.spyOn(bridge, 'request').mockImplementation(((method, params, options) =>
          method === 'library.import' ? Promise.resolve({ started: true }) : request(method, params, options)
        ) as typeof bridge.request)
        await store.submitImport()
        expect(spy).toHaveBeenCalledWith('library.import', expect.anything())
        const running = {
          active: true, finished: false, succeeded: false, progress: 0.5,
          stage: 'IMPORT', statusText: '', errorDetail: '',
        }
        if (order !== 'receipt-first') bridge.push('import.progress', running)
        const complete = {
          ...running, active: false, finished: true, succeeded: true, progress: 1,
          ...(order === 'legacy-single' ? {} : { importedKey: order === 'unattributed' ? '' : actual.id }),
        }

        if (order === 'library-first' || order === 'unattributed') {
          updateLibrary(other, actual)
          expect(store.getState().selectedLibraryKey).toBeNull()
        }
        bridge.push('import.progress', complete)
        if (order === 'receipt-first') {
          updateLibrary(other)
          expect(store.getState().selectedLibraryKey).toBeNull()
          updateLibrary(other, actual)
        } else if (order === 'legacy-single') {
          updateLibrary(actual)
        }

        if (order === 'unattributed') {
          expect(store.getState().selectedLibraryKey).toBeNull()
          expect(store.getState().coverCache[actual.id]).toBeUndefined()
          expect(spy.mock.calls.some(([method]) => method === 'library.select')).toBe(false)
        } else {
          await vi.waitFor(() => expect(store.getState().loaded.motionKey).toBe(actual.id))
          expect(store.getState().selectedLibraryKey).toBe(actual.id)
          expect(store.getState().coverCache[actual.id]).toBe(cover)
        }
        expect(store.getState().coverCache[other.id]).toBeUndefined()
      } finally {
        store.reset()
        bridge.close()
      }
    },
  )

  it('ignores a rejected submission from a closed draft and lets the new draft submit', async () => {
    const { bridge, store } = await startedStore()
    try {
      await store.openImportNew(['C:\\Drop\\Old_motion.vmd'])
      let rejectImport!: (error: Error) => void
      vi.spyOn(bridge, 'request').mockImplementationOnce(() =>
        new Promise((_, reject) => { rejectImport = reject }),
      )
      const stale = store.submitImport()
      store.closeImportForm()
      await store.openImportNew(['C:\\Drop\\Current_motion.vmd'])
      store.setImportTitle('Current Draft')

      rejectImport(new Error('Previous draft import failed'))
      await stale
      expect(store.getState().importForm).toMatchObject({ open: true, title: 'Current Draft' })
      expect(store.getState().actionError).toBeNull()
      await store.submitImport()
      expect(store.getState().importForm.open).toBe(false)
    } finally {
      store.reset()
      bridge.close()
    }
  })

  it('keeps the current draft waiting when an older stop request fails', async () => {
    const { bridge, store } = await startedStore()
    try {
      const key = 'hikari-no-saki'
      await store.selectMotion(key, true)
      await store.openImportEdit(key)
      const request = bridge.request.bind(bridge)
      const rejectStops: Array<(error: Error) => void> = []
      vi.spyOn(bridge, 'request').mockImplementation(((method, params, options) =>
        method === 'player.stop'
          ? new Promise((_, reject) => { rejectStops.push(reject) })
          : request(method, params, options)
      ) as typeof bridge.request)
      const previous = store.stopPlaybackAndSave()
      store.closeImportForm()
      await store.openImportEdit(key)
      const current = store.stopPlaybackAndSave()

      rejectStops[0](new Error('Previous stop failed'))
      await previous
      expect(store.getState().importForm.pendingStopAndSave).toBe(true)
      expect(store.getState().actionError).toBeNull()

      rejectStops[1](new Error('Current stop failed'))
      await current
      expect(store.getState().importForm.pendingStopAndSave).toBe(false)
      expect(store.getState().actionError).toBe('Current stop failed')
    } finally {
      store.reset()
      bridge.close()
    }
  })
})

describe('MotionStore camera and stage', () => {
  it('ignores an earlier camera preview failure and accepts native float precision', async () => {
    const { bridge, store } = await startedStore()
    try {
      let fail!: (err: Error) => void
      vi.spyOn(bridge, 'request')
        .mockImplementationOnce(() => new Promise<never>((_, reject) => { fail = reject }))
        .mockResolvedValueOnce({})
      const { camera } = store.getState()
      store.patchCameraDraft({ boundsMin: { ...camera.settings.boundsMin, x: -1 } })
      store.patchCameraDraft({ boundsMin: { ...camera.settings.boundsMin, x: -1.2 } })
      fail(new Error('Earlier drag failed'))
      await Promise.resolve()
      expect(store.getState().actionError).toBeNull()
      expect(store.getState().cameraPending).toBe(true)
      expect(store.getState().cameraDraft.boundsMin.x).toBe(-1.2)
      const boundsMin = { ...camera.settings.boundsMin, x: Math.fround(-1.2) }
      bridge.push('camera.changed', { ...camera, settings: { ...camera.settings, boundsMin } })
      expect(store.getState().cameraPending).toBe(false)
      expect(store.getState().cameraDraft.boundsMin).toEqual(boundsMin)
    } finally {
      store.reset()
      bridge.close()
    }
  })

  it('runs the draft-expected-pending camera acknowledgement', async () => {
    const { bridge, store } = await startedStore()
    const promise = store.setCameraQuickMode(2)
    expect(store.getState().cameraPending).toBe(true)
    await promise
    expect(store.getState().cameraPending).toBe(false)
    expect(store.getState().camera.settings.mode).toBe(2)
    expect(store.getState().camera.settings.followBehavior).toBe(1)
    expect(store.cameraQuickModeIndex()).toBe(2)
    bridge.close()
  })

  it('keeps the lighting→camera shadow linkage via stage.set', async () => {
    const { bridge, store } = await startedStore()
    store.patchStage({ lightingEffectsEnabled: false })
    await new Promise((resolve) => setTimeout(resolve, 30))
    expect(store.getState().stage.settings.lightingEffectsEnabled).toBe(false)
    expect(store.getState().camera.settings.actorShadowExperimentMode).toBe(2)
    store.patchStage({ lightingEffectsEnabled: true })
    await new Promise((resolve) => setTimeout(resolve, 30))
    expect(store.getState().camera.settings.actorShadowExperimentMode).toBe(1)
    bridge.close()
  })

  it('selects actors with token+epoch and reports stale rosters', async () => {
    const { bridge, store } = await startedStore()
    await store.selectActor(102)
    expect(store.getState().actors.targetLabel).toBe('月村手毬 (ttmr) · 2')
    vi.spyOn(bridge, 'request').mockImplementationOnce(async () => {
      throw new BridgeError('stale_token', '角色名单已变化')
    })
    await store.selectActor(101)
    expect(store.getState().actionError).toContain('角色名单已变化')
    bridge.close()
  })

  it('compares shallow records and arrays accurately in shallowEqual', () => {
    expect(shallowEqual({ a: 1, b: 'x' }, { a: 1, b: 'x' })).toBe(true)
    expect(shallowEqual({ a: 1, b: 'x' }, { a: 2, b: 'x' })).toBe(false)
    expect(shallowEqual({ a: 1 }, { a: 1, b: 2 })).toBe(false)
    expect(shallowEqual([1, 2, 3], [1, 2, 3])).toBe(true)
    expect(shallowEqual([1, 2, 3], [1, 2, 4])).toBe(false)
    expect(shallowEqual(null, {})).toBe(false)
  })

  it('skips drop polling while document.hidden is true and resumes when visible', async () => {
    const { bridge, store } = await startedStore()
    const spy = vi.spyOn(bridge, 'request')
    const hiddenSpy = vi.spyOn(document, 'hidden', 'get').mockReturnValue(true)

    store.retainDropWatch()
    await new Promise((resolve) => setTimeout(resolve, 40))
    const hiddenCalls = spy.mock.calls.filter((c) => c[0] === 'drop.peek' || c[0] === 'drop.poll')
    expect(hiddenCalls.length).toBe(0)

    hiddenSpy.mockReturnValue(false)
    document.dispatchEvent(new Event('visibilitychange'))
    await new Promise((resolve) => setTimeout(resolve, 40))
    const visibleCalls = spy.mock.calls.filter((c) => c[0] === 'drop.peek' || c[0] === 'drop.poll')
    expect(visibleCalls.length).toBeGreaterThan(0)

    store.releaseDropWatch()
    bridge.close()
  })
})
