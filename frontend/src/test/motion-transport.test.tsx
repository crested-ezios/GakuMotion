import { act, render, screen, waitFor, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest'
import { TooltipProvider } from '@/components/ui/tooltip'
import { TransportBar } from '@/motion/components/TransportBar'
import { setMotionBridge } from '@/motion/bridge'
import { MotionMockBridgeClient } from '@/motion/mock'
import { motionStore } from '@/motion/store'

let bridge: MotionMockBridgeClient

function renderBar() {
  return render(
    <TooltipProvider>
      <TransportBar />
    </TooltipProvider>,
  )
}

beforeEach(async () => {
  bridge = new MotionMockBridgeClient()
  setMotionBridge(bridge)
  motionStore.reset()
  await motionStore.start()
})

afterEach(() => {
  bridge.close()
  motionStore.reset()
  setMotionBridge(null)
  vi.useRealTimers()
  vi.restoreAllMocks()
})

describe('Mock playback at the end of a track', () => {
  beforeEach(async () => {
    // Advance the playback clock independently of the bridge's async request delay.
    vi.useFakeTimers({ toFake: ['setInterval', 'clearInterval'] })
    await motionStore.setPlayMode(0)
    await motionStore.selectMotion('hikari-no-saki', true)
    await motionStore.seekRelative(motionStore.getState().player.duration - 0.05)
  })

  it('holds the final pose through reload and resumes from zero without previewing frame zero first', async () => {
    const { duration } = motionStore.getState().player
    const offset = { x: 1, y: 0, z: -2, yawDegrees: 10 }
    await bridge.request('formation.setSlotOffset', { slotIndex: 0, ...offset })
    const times: number[] = []
    bridge.on('player.stateChanged', (player) => times.push(player.time))
    vi.advanceTimersByTime(500)
    expect(motionStore.getState().player).toMatchObject({ state: 'paused', time: duration })
    await motionStore.reloadMotion()
    expect(times).toEqual([duration, duration])
    expect(motionStore.getState().player).toMatchObject({ state: 'paused', time: duration })
    expect(bridge.snapshot().formation.slots[0].offset).toEqual(offset)
    renderBar()
    expect(screen.getByRole('slider', { name: '播放进度' })).toHaveAttribute('aria-valuenow', String(duration))
    expect(screen.getByRole('button', { name: '播放' })).toBeEnabled()
    await act(async () => motionStore.play())
    expect(motionStore.getState().player).toMatchObject({ state: 'playing', time: 0 })
  })

  it('restarts on direct play but preserves the position of an ordinary pause', async () => {
    vi.advanceTimersByTime(100)
    await bridge.request('player.play')
    expect(motionStore.getState().player).toMatchObject({ state: 'playing', time: 0 })
    vi.advanceTimersByTime(100)
    await motionStore.pause()
    await motionStore.play()
    expect(motionStore.getState().player).toMatchObject({ state: 'playing', time: 0.1 })
  })

  it('cancels the end hold on frame stepping and scrubbing', async () => {
    vi.advanceTimersByTime(100)
    await motionStore.stepFrame(-1)
    const { time, duration } = motionStore.getState().player
    expect(time).toBeLessThan(duration)
    await motionStore.play()
    expect(motionStore.getState().player).toMatchObject({ state: 'playing', time })
    vi.advanceTimersByTime(100)
    expect(motionStore.getState().player.state).toBe('paused')
    await bridge.request('player.scrubBegin', { seconds: duration })
    await bridge.request('player.scrubUpdate', { seconds: 10 })
    await bridge.request('player.scrubEnd', { seconds: 8 })
    await motionStore.play()
    expect(motionStore.getState().player).toMatchObject({ state: 'playing', time: 8 })
  })

  it('still resets on explicit stop', async () => {
    vi.advanceTimersByTime(100)
    await motionStore.stop()
    expect(motionStore.getState().player).toMatchObject({ state: 'stopped', time: 0 })
  })

  it('clears the hold when selecting another track', async () => {
    vi.advanceTimersByTime(100)
    await motionStore.selectMotion('practice-room', false)
    expect(motionStore.getState().loaded.motionKey).toBe('practice-room')
    expect(motionStore.getState().player).toMatchObject({ state: 'preview', time: 0 })
  })

  it.each([1, 2, 3])('continues playback in loop or shuffle mode %i', async (mode) => {
    await motionStore.setPlayMode(mode)
    const { generation } = motionStore.getState().loaded
    vi.advanceTimersByTime(100)
    expect(motionStore.getState().player).toMatchObject({ state: 'playing', time: 0 })
    expect(motionStore.getState().loaded.generation).toBe(mode === 1 ? generation : generation + 1)
  })
})

describe('TransportBar', () => {
  it('shows the stopped state and disables playback without a clip', async () => {
    const user = userEvent.setup()
    renderBar()
    expect(screen.getByTestId('transport-title')).toHaveTextContent('未加载曲目')
    expect(screen.getByRole('button', { name: '播放' })).toBeDisabled()
    expect(screen.getByRole('button', { name: '预览第一帧' })).toBeDisabled()
    expect(screen.queryByRole('button', { name: '停止' })).not.toBeInTheDocument()
    expect(screen.getByRole('button', { name: '上一帧' })).toBeDisabled()
    expect(screen.getByRole('button', { name: '下一帧' })).toBeDisabled()
    expect(screen.getByRole('slider', { name: '播放进度' })).toHaveAttribute('data-disabled', '')
    // Secondary prev/next controls are tucked inside PrecisionControlPanel, not in the center main bar
    expect(screen.queryByRole('button', { name: '上一曲' })).not.toBeInTheDocument()

    // Stop & reset in precision menu is disabled when no clip is loaded
    await user.click(screen.getByTestId('precision-control-trigger'))
    const menu = await screen.findByTestId('precision-control-menu')
    expect(within(menu).getByRole('menuitem', { name: '停止并复位' })).toHaveAttribute('aria-disabled', 'true')
  })

  it('steps one motion frame in either direction independently of the keyboard seek interval', async () => {
    await motionStore.selectMotion('hikari-no-saki', false)
    motionStore.setSeekStepSeconds(15)
    const user = userEvent.setup()
    const rpc = vi.spyOn(bridge, 'request')
    renderBar()
    expect(screen.queryByRole('button', { name: /快退|快进/ })).toBeNull()
    const fps = motionStore.getState().player.fps
    await user.click(screen.getByRole('button', { name: '下一帧' }))
    await waitFor(() => expect(motionStore.getState().player.time).toBeCloseTo(1 / fps, 6))
    expect(motionStore.getState().player.state).toBe('paused')
    await user.click(screen.getByRole('button', { name: '上一帧' }))
    await waitFor(() => expect(motionStore.getState().player.time).toBe(0))
    expect(rpc.mock.calls.filter(([op]) => op.startsWith('player.'))).toEqual([
      ['player.stepFrame', { delta: 1 }],
      ['player.stepFrame', { delta: -1 }],
    ])
  })

  it('plays, pauses, and stops a loaded motion via precision menu', async () => {
    await motionStore.selectMotion('hikari-no-saki', false)
    const user = userEvent.setup()
    renderBar()
    expect(screen.getByTestId('transport-title')).toHaveTextContent('輝きの先へ')
    await user.click(screen.getByRole('button', { name: '播放' }))
    await waitFor(() => expect(motionStore.getState().player.state).toBe('playing'))

    await user.click(screen.getByRole('button', { name: '暂停' }))
    await waitFor(() => expect(motionStore.getState().player.state).toBe('paused'))

    await user.click(screen.getByTestId('precision-control-trigger'))
    const menu = await screen.findByTestId('precision-control-menu')
    const stopItem = within(menu).getByRole('menuitem', { name: '停止并复位' })
    expect(stopItem).not.toHaveAttribute('aria-disabled', 'true')
    await user.click(stopItem)
    await waitFor(() => expect(motionStore.getState().player.state).toBe('stopped'))
  })

  it('previews frame zero of the current motion without reloading it', async () => {
    await motionStore.selectMotion('hikari-no-saki', false)
    await motionStore.play()
    await motionStore.seekRelative(5)
    renderBar()
    const spy = vi.spyOn(bridge, 'request')
    await userEvent.setup().click(screen.getByRole('button', { name: '预览第一帧' }))
    await waitFor(() => expect(motionStore.getState().player).toMatchObject({ state: 'paused', time: 0 }))
    expect(spy.mock.calls).toEqual([['player.seekFrame', { frame: 0 }]])
    await userEvent.setup().click(screen.getByRole('button', { name: '卸载动作' }))
    await waitFor(() => expect(motionStore.getState().player.state).toBe('stopped'))
    expect(spy.mock.calls.at(-1)?.[0]).toBe('player.stop')
    expect(motionStore.getState().loaded.motionKey).toBe('hikari-no-saki')
  })

  it('runs the three-stage scrub from the full-width slider keyboard interaction', async () => {
    await motionStore.selectMotion('hikari-no-saki', false)
    const spy = vi.spyOn(bridge, 'request')
    renderBar()
    const slider = screen.getByRole('slider', { name: '播放进度' })
    slider.focus()
    const user = userEvent.setup()
    await user.keyboard('{ArrowRight}')
    await waitFor(() => expect(motionStore.getState().scrub.active).toBe(false))
    const methods = spy.mock.calls.map((call) => call[0])
    expect(methods).toContain('player.scrubBegin')
    expect(methods).toContain('player.scrubEnd')
    expect(methods.indexOf('player.scrubBegin')).toBeLessThan(methods.indexOf('player.scrubEnd'))
  })

  it('keeps the scrubber at the chosen time until the native seek catches up', async () => {
    await motionStore.selectMotion('hikari-no-saki', false)
    renderBar()
    const slider = screen.getByRole('slider', { name: '播放进度' })
    const request = vi.spyOn(bridge, 'request')
    act(() => {
      motionStore.scrubStart(5)
      request.mockResolvedValueOnce({})
      motionStore.scrubCommit(12)
      bridge.push('player.stateChanged', { ...motionStore.getState().player, time: 6 })
    })
    expect(slider).toHaveAttribute('aria-valuenow', '12')
    act(() => bridge.push('player.stateChanged', { ...motionStore.getState().player, time: 12 }))
    expect(motionStore.getState().scrub.pending).toBeUndefined()
    expect(slider).toHaveAttribute('aria-valuenow', '12')
  })

  it('opens precision dropdown menu for frame stepping, step size, fine speed, and jump dialog', async () => {
    await motionStore.selectMotion('hikari-no-saki', false)
    const spy = vi.spyOn(bridge, 'request')
    const user = userEvent.setup()
    renderBar()

    await user.click(screen.getByTestId('precision-control-trigger'))
    const menu = await screen.findByTestId('precision-control-menu')
    expect(menu).toBeInTheDocument()
    expect(within(menu).getByTestId('transport-frame-info')).toHaveTextContent('动作帧')
    expect(within(menu).queryAllByRole('textbox')).toHaveLength(0)

    // Open 逐帧定位 submenu -> step frame & open jump dialog
    const frameSubTrigger = within(menu).getByTestId('precision-frame-submenu-trigger')
    act(() => frameSubTrigger.focus())
    await user.keyboard('{ArrowRight}')
    const nextFrameItem = await screen.findByRole('menuitem', { name: '下一帧' })
    await user.click(nextFrameItem)
    expect(spy.mock.calls.some((c) => c[0] === 'player.stepFrame')).toBe(true)

    await user.click(await screen.findByRole('menuitem', { name: '精确时间 / 帧号跳转…' }))
    await waitFor(() => expect(screen.queryByTestId('precision-control-menu')).not.toBeInTheDocument())
    const dialog = await screen.findByTestId('precision-jump-dialog')

    // Invalid time & out-of-range frame checks
    const timeInput = within(dialog).getByRole('textbox', { name: '时间定位' })
    await user.clear(timeInput)
    await user.type(timeInput, 'abc{Enter}')
    expect(within(dialog).getByTestId('transport-navigation-error')).toHaveTextContent('时间格式无效')

    const frameInput = within(dialog).getByRole('textbox', { name: '动作帧定位' })
    await user.clear(frameInput)
    await user.type(frameInput, '999999{Enter}')
    expect(within(dialog).getByTestId('transport-navigation-error')).toHaveTextContent('帧号超出范围')

    await user.clear(frameInput)
    await user.type(frameInput, '120{Enter}')
    await waitFor(() => expect(within(dialog).queryByTestId('transport-navigation-error')).not.toBeInTheDocument())

    // Close dialog does not affect playback/loaded state
    await user.click(within(dialog).getByRole('button', { name: 'Close' }))
    await waitFor(() => expect(screen.queryByTestId('precision-jump-dialog')).not.toBeInTheDocument())
    expect(motionStore.getState().loaded.motionKey).toBe('hikari-no-saki')

    // Re-open menu: seek step size & fine speed nudge
    await user.click(screen.getByTestId('precision-control-trigger'))
    const reopenedMenu = await screen.findByTestId('precision-control-menu')
    const stepSubTrigger = within(reopenedMenu).getByTestId('precision-step-submenu-trigger')
    act(() => stepSubTrigger.focus())
    await user.keyboard('{ArrowRight}')
    await user.click(await screen.findByRole('menuitemradio', { name: '10s' }))
    expect(motionStore.getState().seekStepSeconds).toBe(10)

    const speedSubTrigger = within(reopenedMenu).getByTestId('precision-speed-submenu-trigger')
    act(() => speedSubTrigger.focus())
    await user.keyboard('{ArrowRight}')
    await user.click(await screen.findByRole('menuitem', { name: '+0.05x' }))
    await waitFor(() => expect(motionStore.getState().player.speed).toBeCloseTo(1.05))
  })

  it('hot-cycles playMode and selects camera mode from badge popover', async () => {
    const user = userEvent.setup()
    renderBar()
    const before = motionStore.getState().player.playMode
    await user.click(screen.getByTestId('transport-playmode-toggle'))
    await waitFor(() => expect(motionStore.getState().player.playMode).toBe((before + 1) % 4))

    await user.click(screen.getByTestId('camera-mode-badge'))
    await user.click(await screen.findByRole('menuitemradio', { name: '跟随' }))
    await waitFor(() => expect(motionStore.getState().camera.settings.mode).toBe(2))
  })

  it('keeps prev/next enabled inside precision menu with multi-actor stage formation', async () => {
    await motionStore.selectMotion('hikari-no-saki', false)
    const user = userEvent.setup()
    renderBar()
    await user.click(screen.getByTestId('precision-control-trigger'))
    const menu = await screen.findByTestId('precision-control-menu')

    const prevItem = within(menu).getByRole('menuitem', { name: '上一曲' })
    const nextItem = within(menu).getByRole('menuitem', { name: '下一曲' })
    expect(prevItem).not.toHaveAttribute('aria-disabled', 'true')
    expect(nextItem).not.toHaveAttribute('aria-disabled', 'true')
    await user.click(nextItem)
    await waitFor(() => expect(motionStore.getState().loaded.motionKey).not.toBe('hikari-no-saki'))
  })

  it('opens vertical volume popover and saves volume on slider commit', async () => {
    const spy = vi.spyOn(bridge, 'request')
    const user = userEvent.setup()
    renderBar()
    await user.click(screen.getByRole('button', { name: '音量控制' }))
    const slider = await screen.findByRole('slider', { name: '音频音量' })
    expect(slider).toHaveAttribute('aria-orientation', 'vertical')
    slider.focus()
    await user.keyboard('{ArrowDown}')
    const methods = spy.mock.calls.map((call) => call[0])
    expect(methods).toContain('player.setVolume')
    expect(methods).toContain('player.saveVolume')
    await waitFor(() => {
      expect(motionStore.getState().player.volume).toBeLessThan(1)
      expect(bridge.savedVolume()).toBeLessThan(1)
    })
  })

  it('opens speed popover and applies speed preset', async () => {
    const user = userEvent.setup()
    renderBar()
    await user.click(screen.getByRole('button', { name: '播放速度' }))
    await user.click(screen.getByRole('button', { name: '1.5x' }))
    await waitFor(() => expect(motionStore.getState().player.speed).toBeCloseTo(1.5))
  })

  it('places audio-effect-badge left of camera-mode-badge and switches presets cleanly without descriptions', async () => {
    const user = userEvent.setup()
    renderBar()
    const audioFx = screen.getByTestId('audio-effect-badge')
    const camera = screen.getByTestId('camera-mode-badge')
    expect(audioFx.compareDocumentPosition(camera) & Node.DOCUMENT_POSITION_FOLLOWING).toBeTruthy()
    await user.click(audioFx)
    expect(screen.queryByRole('menuitemradio', { name: /3D环绕/ })).toBeNull()
    expect(screen.queryByRole('menuitemradio', { name: /纯净ACG/ })).toBeNull()
    const concertItem = await screen.findByRole('menuitemradio', { name: '演唱会现场' })
    expect(concertItem).toHaveTextContent('演唱会现场')
    expect(screen.queryByText('直通输出')).not.toBeInTheDocument()
    await user.click(concertItem)
    await waitFor(() => expect(motionStore.getState().audioEffect.activeId).toBe('concert_arena'))
    expect(screen.getByTestId('audio-effect-badge')).toHaveTextContent('演唱会现场')
  })

  it('defaults to auto clock mode, hides manual clock sources, and switches effective clock on audio/lease changes', async () => {
    const user = userEvent.setup()
    await motionStore.selectMotion('hikari-no-saki', false)
    renderBar()

    expect(motionStore.getState().clock.autoMode).toBe(true)
    expect(motionStore.getState().clock.effectiveSource).toBe('audio')

    await user.click(screen.getByTestId('precision-control-trigger'))
    const menu = await screen.findByTestId('precision-control-menu')
    const clockSubTrigger = within(menu).getByTestId('clock-mode-trigger')
    expect(clockSubTrigger).toHaveTextContent('自动')
    act(() => clockSubTrigger.focus())
    await user.keyboard('{ArrowRight}')

    const autoItem = await screen.findByTestId('run-mode-auto')
    expect(autoItem).toHaveAttribute('aria-checked', 'true')
    expect(screen.queryByTestId('clock-source-audio')).not.toBeInTheDocument()
    expect(screen.queryByTestId('clock-source-engine_delta')).not.toBeInTheDocument()
    expect(screen.queryByTestId('clock-source-fixed_step')).not.toBeInTheDocument()
    expect(screen.queryByTestId('clock-source-external')).not.toBeInTheDocument()
    expect(screen.getByTestId('clock-auto-effective')).toHaveTextContent('音频主时钟')

    await motionStore.selectMotion('practice-room', false)
    await waitFor(() => expect(motionStore.getState().clock.effectiveSource).toBe('engine_delta'))
    expect(screen.getByTestId('clock-auto-effective')).toHaveTextContent('引擎帧间隔')

    act(() => {
      bridge.push('clock.changed', {
        ...motionStore.getState().clock,
        autoMode: true,
        runMode: 'recording',
        effectiveSource: 'external',
        leaseId: 7,
        leaseOwner: 'VideoExporter',
      })
    })
    await waitFor(() => expect(screen.getByTestId('clock-auto-effective')).toHaveTextContent('外部时钟'))
    expect(screen.getByTestId('run-mode-auto')).toHaveAttribute('aria-disabled', 'true')
  })

  it('toggles realtime/recording play mode and clock source in precision clock submenu', async () => {
    const user = userEvent.setup()
    renderBar()
    await user.click(screen.getByTestId('precision-control-trigger'))
    const menu = await screen.findByTestId('precision-control-menu')
    const clockSubTrigger = within(menu).getByTestId('clock-mode-trigger')
    act(() => clockSubTrigger.focus())
    await user.keyboard('{ArrowRight}')

    const recordingItem = await screen.findByTestId('run-mode-recording')
    await user.click(recordingItem)
    await waitFor(() => expect(motionStore.getState().clock.runMode).toBe('recording'))
    expect(motionStore.getState().clock.autoMode).toBe(false)
    expect(screen.getByTestId('transport-recording-badge')).toHaveTextContent('供录制')

    await user.click(screen.getByTestId('clock-source-engine_delta'))
    await waitFor(() => expect(motionStore.getState().clock.configuredSource).toBe('engine_delta'))
    expect(screen.getByRole('menuitemradio', { name: '60 fps' })).toBeInTheDocument()

    await user.click(screen.getByTestId('run-mode-auto'))
    await waitFor(() => expect(motionStore.getState().clock.autoMode).toBe(true))
    expect(screen.queryByTestId('clock-source-engine_delta')).not.toBeInTheDocument()
  })

  it('renders embedded track cover image in TransportBar when available and keeps cover across track switch and refresh', async () => {
    await motionStore.selectMotion('hikari-no-saki', false)
    renderBar()
    await waitFor(() => expect(screen.getByTestId('transport-cover-img')).toBeInTheDocument())

    // Refreshing library re-fetches cover in TransportBar instead of staying blank
    await motionStore.refreshLibrary()
    await waitFor(() => expect(screen.getByTestId('transport-cover-img')).toBeInTheDocument())

    // Switching to a track without cover displays the default album cover
    await motionStore.selectMotion('encore-demo', false)
    await waitFor(() => expect(screen.getByTestId('transport-default-cover')).toBeInTheDocument())

    // Switching back restores cover image
    await motionStore.selectMotion('hikari-no-saki', false)
    await waitFor(() => expect(screen.getByTestId('transport-cover-img')).toBeInTheDocument())
  })

  it('isolates 10Hz player.time and clock.changed updates to TransportScrubber without re-rendering TransportBar', async () => {
    await motionStore.selectMotion('hikari-no-saki', false)
    const rightSpy = vi.fn()
    const origChild = await import('@/motion/components/transport/TransportRightControls')
    vi.spyOn(origChild, 'TransportRightControls').mockImplementation((props) => {
      rightSpy()
      return <div data-testid="mock-right-controls" data-speed={props.speed} />
    })

    renderBar()
    const initialRenders = rightSpy.mock.calls.length
    const basePlayer = motionStore.getState().player
    const baseClock = motionStore.getState().clock

    act(() => {
      for (let i = 1; i <= 5; i += 1) {
        bridge.push('player.stateChanged', { ...basePlayer, time: i * 0.5 })
        bridge.push('clock.changed', { ...baseClock, evaluatedFrameSerial: 100 + i })
      }
    })

    expect(rightSpy.mock.calls.length).toBe(initialRenders)
    expect(screen.getByRole('slider', { name: '播放进度' })).toHaveAttribute('aria-valuenow', '2.5')
  })
})
