import { act, fireEvent, render, screen, waitFor, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest'
import { CameraPage } from '@/motion/pages/CameraPage'
import { DeveloperPage } from '@/motion/pages/DeveloperPage'
import { StagePage } from '@/motion/pages/StagePage'
import { SettingsPage } from '@/motion/pages/SettingsPage'
import { PermissionGate } from '@/motion/components/PermissionGate'
import { LiveClock, liveReading } from '@/motion/components/LiveClock'
import { MotionSidebar } from '@/motion/components/MotionSidebar'
import { PerformanceControls, siblingTrack } from '@/motion/components/PerformanceControls'
import { MotionPage } from '@/motion/pages/MotionPage'
import { ImportProgressModal } from '@/motion/components/ImportProgressModal'
import { setMotionBridge } from '@/motion/bridge'
import { MotionMockBridgeClient } from '@/motion/mock'
import { motionStore } from '@/motion/store'

let bridge: MotionMockBridgeClient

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
  vi.restoreAllMocks()
})

describe('CameraPage', () => {
  it('keeps an unavailable filter disabled without asking for Live takeover in Photography', async () => {
    const state = await bridge.request('performance.get', {})
    vi.spyOn(bridge, 'request').mockResolvedValue({
      ...state, live: false, active: false, writable: true,
      effects: { ...state.effects!, paraffinReady: false, paraffin: false },
    })
    render(<CameraPage />)
    const filter = await screen.findByRole('checkbox', { name: '屏蔽滤镜' })
    expect(filter).toBeVisible()
    expect(filter).toBeDisabled()
    expect(filter).not.toBeChecked()
    expect(filter).toHaveAccessibleDescription('当前场景的滤镜接口不可用')
    expect(filter.closest('section')).toBe(screen.getByRole('checkbox', { name: '取消景深' }).closest('section'))
  })

  it('uses only the filter API in Photography without requesting Live or camera ownership', async () => {
    const state = await bridge.request('performance.get', {})
    const photo = { ...state, live: false, active: false, writable: true, viewing: false }
    const spy = vi.spyOn(bridge, 'request').mockResolvedValue(photo)
    render(<CameraPage />)
    const toggle = await screen.findByRole('checkbox', { name: '屏蔽滤镜' })
    expect(toggle).toBeEnabled()
    await userEvent.click(toggle)
    expect(spy.mock.calls.filter(([method]) => method !== 'performance.get')).toEqual([
      ['performance.control', expect.objectContaining({ action: 'effect', key: 'paraffin', value: 0 })],
    ])
  })

  it('gates Live filter suppression on takeover and keeps depth of field independent', async () => {
    const { unmount } = render(<CameraPage />)
    expect(await screen.findByRole('checkbox', { name: '屏蔽滤镜' })).toBeDisabled()
    unmount()
    await bridge.request('performance.control', { action: 'takeover', value: 1, key: '', revision: 1, motion: '' })
    render(<CameraPage />)
    const filter = await screen.findByRole('checkbox', { name: '屏蔽滤镜' })
    expect(filter).not.toBeChecked()
    for (const suppressed of [true, false]) {
      await userEvent.click(filter)
      await waitFor(() => expect(filter).toHaveAttribute('aria-checked', String(suppressed)))
      const { effects } = await bridge.request('performance.get', {})
      expect(effects?.paraffin).toBe(!suppressed)
      expect(effects?.dof).toBe(false)
    }
  })

  it('disables depth of field by default and restores it on demand', async () => {
    await bridge.request('performance.control', { action: 'takeover', value: 1, key: '', revision: 1, motion: '' })
    render(<CameraPage />)
    const toggle = await screen.findByRole('checkbox', { name: '取消景深' })
    expect(toggle).toBeChecked()
    for (const enabled of [true, false]) {
      await userEvent.click(toggle)
      await waitFor(() => expect(toggle).toHaveAttribute('aria-checked', String(!enabled)))
      expect((await bridge.request('performance.get', {})).effects?.dof).toBe(enabled)
    }
  })

  it('renders a top-level h1 title without decorative icons on secondary section headers', () => {
    const { container } = render(<CameraPage />)
    expect(screen.getByRole('heading', { level: 1, name: '镜头设置' })).toBeInTheDocument()
    const sectionTitles = container.querySelectorAll('section h3')
    for (const heading of sectionTitles) {
      expect(heading.querySelector('svg')).toBeNull()
    }
  })

  it('applies mode changes through the pending acknowledgement flow', async () => {
    const user = userEvent.setup()
    const spy = vi.spyOn(bridge, 'request')
    render(<CameraPage />)
    await user.click(screen.getByRole('button', { name: '跟随' }))
    await waitFor(() => expect(motionStore.getState().cameraPending).toBe(false))
    expect(motionStore.getState().camera.settings.mode).toBe(2)
    expect(motionStore.getState().camera.settings.followBehavior).toBe(1)
    expect(spy.mock.calls.some((call) => call[0] === 'camera.set')).toBe(true)
  })

  it('saves camera settings explicitly', async () => {
    const user = userEvent.setup()
    const spy = vi.spyOn(bridge, 'request')
    render(<CameraPage />)
    const bind = screen.getByRole('button', { name: '绑定人物朝向', pressed: false })
    expect(bind.closest('section')).toHaveAttribute('data-gm-module', 'transform')
    expect(bind.closest('section')).toHaveTextContent('镜头位置与旋转偏移')
    await user.click(bind)
    await waitFor(() => expect(bind.getAttribute('aria-pressed')).toBe('true'))
    await waitFor(() => expect(motionStore.getState().camera.settings.followPlacementYaw).toBe(true))
    await user.click(screen.getByRole('checkbox', { name: '按角色中心缩放轨迹' }))
    await waitFor(() => expect(motionStore.getState().camera.settings.vmdScaleAroundActor).toBe(true))
    await user.click(screen.getByRole('button', { name: '保存镜头设置' }))
    expect(spy.mock.calls.some((call) => call[0] === 'camera.save')).toBe(true)
  })

  it('previews both scene bounds during a drag without saving the camera', async () => {
    const rpc = vi.spyOn(bridge, 'request')
    render(<CameraPage />)
    await userEvent.click(screen.getByRole('checkbox', { name: '限制镜头在场景范围内' }))
    for (const [name, field, expected] of [['最小边界 X', 'boundsMin', -4], ['最大边界 X', 'boundsMax', 6]] as const) {
      const input = screen.getByRole('textbox', { name })
      fireEvent.pointerDown(input, { button: 0, clientX: 100 })
      fireEvent.pointerMove(window, { clientX: 120 })
      await waitFor(() => expect(bridge.snapshot().camera.settings[field].x).toBe(expected))
      fireEvent.pointerUp(window)
    }
    await waitFor(() => expect(motionStore.getState().cameraPending).toBe(false))
    expect(rpc.mock.calls.some(([method]) => method === 'camera.save')).toBe(false)
  })
})

describe('StagePage', () => {
  async function openLighting() {
    await bridge.request('performance.control', { revision: 1, action: 'takeover', key: '', value: 1 })
    await bridge.request('performance.control', { revision: 1, action: 'effect', key: 'lighting', value: 1 })
    render(<StagePage />)
    await userEvent.click(await screen.findByText('光照参数'))
    return screen.getByRole('textbox', { name: '主光' })
  }

  it('streams lighting while the pointer is down and delivers the release value across busy samples', async () => {
    const input = await openLighting()
    const request = bridge.request.bind(bridge)
    const old = await request('performance.get', {})
    let writes = 0
    let busySample = false
    const rpc = vi.spyOn(bridge, 'request').mockImplementation(((method, params, options) => {
      if (method === 'performance.control') writes++
      if (method === 'performance.get' && writes === 1) {
        busySample = true
        return Promise.resolve({ ...old, busy: true })
      }
      return request(method, params, options)
    }) as typeof bridge.request)
    fireEvent.pointerDown(input, { button: 0, clientX: 100 })
    fireEvent.pointerMove(window, { clientX: 120 })
    await waitFor(() => expect(busySample).toBe(true))
    expect(input).toBeEnabled()
    expect(input).toHaveValue('0.450')
    expect((await request('performance.get', {})).effects?.key).toBe(0.45)
    fireEvent.pointerMove(window, { clientX: 140 })
    fireEvent.pointerMove(window, { clientX: 160 })
    fireEvent.pointerUp(window)
    expect(input).toHaveValue('0.550')
    await waitFor(async () => expect((await request('performance.get', {})).effects?.key).toBe(0.55))
    const controls = rpc.mock.calls.filter(([method]) => method === 'performance.control')
    expect(controls.at(-1)?.[1]).toMatchObject({ action: 'effect', key: 'key', value: 0.55 })
    expect(controls.length).toBeLessThanOrEqual(3)
    expect(rpc.mock.calls.some(([method]) => method.endsWith('.save'))).toBe(false)
  })

  it('drops queued drag values when the scene revision changes', async () => {
    const input = await openLighting()
    const next = await bridge.request('performance.get', {})
    next.revision++
    next.effects!.key = 3
    const rpc = vi.spyOn(bridge, 'request').mockResolvedValue(next)
    fireEvent.pointerDown(input, { button: 0, clientX: 100 })
    fireEvent.pointerMove(window, { clientX: 120 })
    fireEvent.pointerMove(window, { clientX: 140 })
    await waitFor(() => expect(screen.getByRole('textbox', { name: '主光' })).toHaveValue('3.000'))
    fireEvent.pointerUp(window)
    expect(rpc.mock.calls.filter(([method]) => method === 'performance.control')).toHaveLength(1)
  })

  it('renders a top-level h1 title without decorative icons on secondary section headers', () => {
    const { container } = render(<StagePage />)
    expect(screen.getByRole('heading', { level: 1, name: '舞台设置' })).toBeInTheDocument()
    for (const heading of container.querySelectorAll('section h3')) {
      expect(heading.querySelector('svg')).toBeNull()
    }
  })

  it('toggles lighting and keeps the native camera shadow linkage', async () => {
    const user = userEvent.setup()
    render(<StagePage />)
    await user.click(screen.getByRole('checkbox', { name: '光影效果' }))
    await waitFor(() => expect(motionStore.getState().camera.settings.actorShadowExperimentMode).toBe(2))
    expect(motionStore.getState().stage.settings.lightingEffectsEnabled).toBe(false)
  })

  it('switches to solid background with green-screen defaults', async () => {
    const user = userEvent.setup()
    render(<StagePage />)
    await user.click(screen.getByRole('checkbox', { name: '场景背景' }))
    await waitFor(() => expect(motionStore.getState().stage.settings.hideBackground).toBe(true))
    const settings = motionStore.getState().stage.settings
    expect(settings.greenScreenActive).toBe(true)
    expect(settings.overrideCameraClear).toBe(true)
  })
})

describe('DeveloperPage', () => {
  it('renders a top-level h1 title', () => {
    render(<DeveloperPage />)
    expect(screen.getByRole('heading', { level: 1, name: '开发者选项' })).toBeInTheDocument()
  })

  it('defaults muteNativeSoundEffects on and toggles it via experiments.set', async () => {
    const user = userEvent.setup()
    render(<DeveloperPage />)
    expect(screen.queryByRole('checkbox', { name: '腰部支撑' })).toBeNull()
    expect(screen.queryByRole('checkbox', { name: 'BeforeQuartz' })).toBeNull()
    const checkbox = screen.getByRole('checkbox', { name: '播放 MMD 时屏蔽游戏音效' })
    expect(checkbox).toBeChecked()
    await user.click(checkbox)
    await waitFor(() => expect(motionStore.getState().experiments.settings.muteNativeSoundEffects).toBe(false))
  })
})

describe('SettingsPage', () => {
  it('adds and unlinks library folders without deleting a motion', async () => {
    render(<SettingsPage />)
    const input = await screen.findByRole('textbox', { name: '外部曲库' })
    fireEvent.change(input, { target: { value: 'G:/Songs' } })
    await userEvent.click(screen.getByRole('button', { name: '添加目录' }))
    await userEvent.click(await screen.findByRole('button', { name: '移除 G:/Songs' }))
    await waitFor(() => expect(screen.queryByText('G:/Songs')).toBeNull())
  })
  it('displays reported physics per occupied slot and clears unverified results', async () => {
    const base = motionStore.getState().formation
    const slot = base.slots[0]
    const formation = {
      ...base, active: true, verified: true, available: true, slotCount: 3, revision: base.revision + 1,
      slots: ['native', 'fallback: missing_api', 'native pending: discovering'].map((physicsBackend, i) => ({
        ...slot, slotIndex: i, actorToken: i + 1, occupied: i < 2, displayName: 'Actor ' + i, physicsBackend,
      })),
    }
    render(<SettingsPage />)
    act(() => bridge.push('formation.changed', formation))
    const list = within(await screen.findByRole('list', { name: '多人角色物理' }))
    expect(list.getByText('原生物理')).toBeTruthy()
    expect(list.getByText('内建物理').title).toBe('fallback: missing_api')
    expect(list.queryByText('等待原生物理')).toBeNull()
    act(() => bridge.push('formation.changed', { ...formation, revision: formation.revision + 1, verified: false }))
    await waitFor(() => expect(screen.queryByRole('list', { name: '多人角色物理' })).toBeNull())
  })


  it('lists failed migration tracks across pages and does not reopen an acknowledged result', async () => {
    bridge.close()
    bridge = new MotionMockBridgeClient({ rebakeScenario: 'failures' })
    const subscriptions = vi.spyOn(bridge, 'on')
    setMotionBridge(bridge)
    motionStore.reset()
    await motionStore.start()
    const failureTitles = motionStore.getState().library.entries.slice(0, 2).map((entry) => entry.title)
    expect(failureTitles).toHaveLength(2)
    const user = userEvent.setup()
    const { rerender } = render(<><SettingsPage /><ImportProgressModal /></>)

    await act(async () => { await motionStore.rebakeLibrary() })
    rerender(<><CameraPage /><ImportProgressModal /></>)

    const dialog = await screen.findByRole('dialog', { name: '批量重烘焙结果' })
    for (const title of failureTitles) expect(within(dialog).getByText(title)).toBeInTheDocument()
    expect(within(dialog).getByText('建议手动删除这些曲目，再用原素材重新导入。')).toBeInTheDocument()
    await user.click(within(dialog).getByRole('button', { name: '关闭' }))

    const subscription = subscriptions.mock.calls.find(([event]) => event === 'import.progress')
    const result = motionStore.getState().rebakeResult
    if (!subscription || !result) throw new Error('Expected a batch result and its progress subscription')
    await act(async () => subscription[1]({ ...result }))
    expect(screen.queryByRole('dialog', { name: '批量重烘焙结果' })).not.toBeInTheDocument()

    rerender(<><SettingsPage /><ImportProgressModal /></>)
    await user.click(screen.getByRole('button', { name: '查看上次结果' }))
    expect(screen.getByRole('dialog', { name: '批量重烘焙结果' })).toBeInTheDocument()
  })


  it('shows existing batch results without offering or automatically starting another rebake', async () => {
    const requests = vi.spyOn(bridge, 'request')
    const selected = motionStore.getState().selectedLibraryKey
    render(<SettingsPage />)

    expect(screen.queryByText('身体动作缓存')).not.toBeInTheDocument()
    expect(screen.queryByRole('button', { name: '一键重烘焙' })).not.toBeInTheDocument()
    expect(requests.mock.calls.some(([method]) => method === 'library.rebakeAll')).toBe(false)

    // An existing batch can still publish progress and results through the bridge.
    await act(async () => { await motionStore.rebakeLibrary() })
    await waitFor(() => expect(screen.getByRole('status')).toHaveTextContent('批量重烘焙完成（模拟）'))
    expect(screen.getByRole('button', { name: '查看上次结果' })).toBeEnabled()
    expect(screen.queryByRole('button', { name: '一键重烘焙' })).not.toBeInTheDocument()
    expect(requests.mock.calls.filter(([method]) => method === 'library.rebakeAll')).toHaveLength(1)
    expect(motionStore.getState().selectedLibraryKey).toBe(selected)
  })

  it('renders a top-level h1 title without decorative icons on secondary section headers', () => {
    const { container } = render(<SettingsPage />)
    expect(screen.getByRole('heading', { level: 1, name: '设置' })).toBeInTheDocument()
    for (const heading of container.querySelectorAll('section h3')) {
      expect(heading.querySelector('svg')).toBeNull()
    }
  })

  it('lists the static hotkey table and switches physics backend', async () => {
    const user = userEvent.setup()
    render(<SettingsPage />)
    expect(screen.getByText('Ctrl + M')).toBeInTheDocument()
    expect(screen.getByText('F9')).toBeInTheDocument()
    expect(screen.getByText('F8')).toBeInTheDocument()
    expect(screen.getByText('\\')).toBeInTheDocument()
    expect(screen.getByText('[ / ]')).toBeInTheDocument()
    expect(screen.getByText(';')).toBeInTheDocument()
    expect(screen.getByText('Shift + F11')).toBeInTheDocument()
    await user.click(screen.getByRole('combobox', { name: '物理引擎' }))
    await user.click(await screen.findByRole('option', { name: '内建物理' }))
    await waitFor(() => expect(motionStore.getState().physicsBackend).toBe(1))
  })

  it('applies and saves solo studio focus from developer options', async () => {
    const user = userEvent.setup()
    const requests = vi.spyOn(bridge, 'request')
    const { unmount } = render(<SettingsPage />)
    expect(screen.queryByRole('combobox', { name: '摄影棚焦点' })).not.toBeInTheDocument()
    await user.click(screen.getByRole('switch', { name: '开发者模式' }))
    const mode = screen.getByRole('combobox', { name: '摄影棚焦点' })
    expect(mode).toHaveTextContent('跟踪双眼')
    expect(screen.queryByRole('textbox', { name: '固定对焦距离' })).not.toBeInTheDocument()

    await user.click(mode)
    expect(await screen.findByRole('option', { name: '原生对焦' })).toBeInTheDocument()
    expect(screen.getByRole('option', { name: '跟踪头部' })).toBeInTheDocument()
    await user.click(screen.getByRole('option', { name: '固定距离' }))
    const distance = await screen.findByRole('textbox', { name: '固定对焦距离' })
    expect(distance).toHaveValue('2.00 m')
    distance.focus()
    await user.keyboard('{ArrowUp}')
    await waitFor(() => expect(motionStore.getState().cameraPending).toBe(false))
    const studioFocusDistance = Math.fround(2.05)
    expect(motionStore.getState().camera.settings).toMatchObject({ studioFocusMode: 3, studioFocusDistance })
    expect(requests).toHaveBeenCalledWith('camera.set', {
      settings: expect.objectContaining({ studioFocusMode: 3, studioFocusDistance }),
    })
    fireEvent.pointerDown(distance, { button: 0, clientX: 100 })
    fireEvent.pointerMove(window, { clientX: 120 })
    await waitFor(() => expect(bridge.snapshot().camera.settings.studioFocusDistance).toBe(Math.fround(2.55)))
    fireEvent.pointerMove(window, { clientX: 100 })
    fireEvent.pointerUp(window)
    await waitFor(() => expect(bridge.snapshot().camera.settings.studioFocusDistance).toBe(studioFocusDistance))
    expect(requests.mock.calls.some(([method]) => method === 'camera.save')).toBe(false)
    await user.click(screen.getByRole('button', { name: '保存镜头设置' }))
    expect(requests).toHaveBeenCalledWith('camera.save')
    expect(await screen.findByText('已保存镜头设置（mock）')).toBeInTheDocument()

    unmount()
    motionStore.reset()
    await motionStore.start()
    render(<SettingsPage />)
    await user.click(screen.getByRole('switch', { name: '开发者模式' }))
    expect(screen.getByRole('combobox', { name: '摄影棚焦点' })).toHaveTextContent('固定距离')
    expect(screen.getByRole('textbox', { name: '固定对焦距离' })).toHaveValue('2.05 m')
  })
})

describe('MotionPage', () => {
  it('truncates elapsed time to hundredths and snaps float noise at the zero-based frame boundary', () => {
    expect(liveReading(36.648605, 60, 3000).seconds).toBe('36.64')
    expect(liveReading(0, 60, 300).frame).toBe(0)
    expect(liveReading(Math.fround(31 / 60), 60, 300).frame).toBe(31)
    expect(liveReading(12.345678, 30, 900)).toEqual({ frame: 370, seconds: '12.34', clock: '00:12.34' })
    expect(liveReading(59.9999998, 60, 3600)).toEqual({ frame: 3599, seconds: '59.99', clock: '00:59.99' })
  })

  it('keeps Live out of action editing and hides the sidebar entry until takeover', async () => {
    render(<><MotionPage /><MotionSidebar /></>)
    expect(await screen.findByTestId('actor-slot-strip')).toBeVisible()
    expect(screen.queryByRole('button', { name: 'Live 接管' })).toBeNull()
  })

  it('shows measured game FPS independently of the Live clock, frame total and step size', async () => {
    const p = { ...await bridge.request('performance.get', {}), paused: true, time: 12, duration: 100 }
    const send = vi.fn(async () => {})
    const clock = (outputFps?: number) =>
      <LiveClock panel={{ ...p, outputFps, outputFrames: 43210 }} send={send} busy={false} />
    const view = render(clock())
    expect(screen.getByText('游戏帧率')).toBeVisible()
    expect(screen.queryByText('43210')).toBeNull()
    expect(screen.getByText('— FPS')).toBeVisible()
    view.rerender(clock(120))
    expect(screen.getByText('120.0 FPS')).toBeVisible()
    fireEvent.click(screen.getByRole('button', { name: '1/30 s' }))
    expect(screen.getByText('120.0 FPS')).toBeVisible()
    fireEvent.click(screen.getByRole('button', { name: '1/60 s' }))
    view.rerender(clock(60))
    expect(screen.getByText('60.0 FPS')).toBeVisible()
    view.rerender(clock(0))
    expect(screen.getByText('0.0 FPS')).toBeVisible()
    for (const fps of [-1, NaN, Infinity]) {
      view.rerender(clock(fps))
      expect(screen.getByText('— FPS')).toBeVisible()
    }
    expect(send).not.toHaveBeenCalled()
  })

  it('keeps a frozen Live cursor under the pointer across stale samples and sends one seek', async () => {
    const p = { ...await bridge.request('performance.get', {}), active: true, paused: true, duration: 100, outputFrames: 1234, outputFps: 87.65 }
    const send = vi.fn(async () => {})
    const clock = (time: number) => <LiveClock panel={{ ...p, time }} send={send} busy={false} />
    const view = render(clock(12))
    expect(screen.queryByText('1234')).toBeNull()
    expect(screen.getByText('87.7 FPS')).toBeVisible()
    expect(screen.queryByText(/µs/)).toBeNull()
    const slider = screen.getByRole('slider')
    slider.setPointerCapture = vi.fn()
    slider.getBoundingClientRect = () => new DOMRect(10, 20, 200, 40)
    fireEvent.pointerDown(slider, { pointerId: 1, button: 0, clientX: 60 })
    expect(slider).toHaveAttribute('aria-valuenow', '25')
    fireEvent.pointerMove(slider, { pointerId: 1, clientX: 160 })
    view.rerender(clock(13))
    expect(slider).toHaveAttribute('aria-valuenow', '75')
    expect(send).not.toHaveBeenCalled()
    fireEvent.pointerUp(slider, { pointerId: 1, clientX: 160 })
    expect(send).toHaveBeenCalledExactlyOnceWith('seek', 75)
    view.rerender(clock(14))
    expect(slider).toHaveAttribute('aria-valuenow', '75')
    view.rerender(clock(75))
    view.rerender(clock(76))
    expect(slider).toHaveAttribute('aria-valuenow', '76')
  })

  it('pauses when stepping native Live, changes the time grid and validates frame jumps', async () => {
    const user = userEvent.setup()
    render(<PerformanceControls transportOnly />)
    await user.click(await screen.findByRole('button', { name: '下一帧' }))
    await screen.findByRole('button', { name: '继续' })
    await screen.findByText(/00:12\.01/)
    await user.click(screen.getByRole('button', { name: '1/30 s' }))
    await user.click(screen.getByRole('button', { name: '上一帧' }))
    await user.click(await screen.findByRole('button', { name: /帧 359 \// }))
    const input = screen.getByRole('textbox', { name: '精确定位' })
    fireEvent.change(input, { target: { value: '999999999' } })
    const go = screen.getByRole('button', { name: '定位' })
    expect(go).toBeDisabled()
    fireEvent.change(input, { target: { value: '46' } })
    await user.click(go)
    expect(await screen.findByText(/00:01\.53/)).toBeInTheDocument()
  })

  it.each([false, true])('retains the native 16:9 selection (%s) through takeover and restore', async wide => {
    const user = userEvent.setup()
    render(<PermissionGate />)
    const box = await screen.findByRole('checkbox', { name: '原生 16:9' })
    if (wide) await user.click(box)
    await user.click(await screen.findByRole('button', { name: '接管动作' }))
    const restore = await screen.findByRole('button', { name: '还原 Live' })
    expect((await bridge.request('performance.get', {})).wide).toBe(wide)
    await user.click(restore)
    expect(await screen.findByRole('checkbox', { name: '原生 16:9' })).toHaveAttribute('aria-checked', String(wide))
  })

  it('offers only verified Live transport before injection permission', async () => {
    act(() => bridge.setPermission(false, '摄影控制未启用'))
    render(<PermissionGate />)
    const take = await screen.findByRole('button', { name: '接管动作' })
    expect(take).toBeEnabled()
    expect(screen.queryByText('控制已禁用')).not.toBeInTheDocument()
    expect(screen.queryByText('角色显隐')).not.toBeInTheDocument()
    expect(screen.queryByText('场景道具')).not.toBeInTheDocument()
    await userEvent.setup().click(take)
    expect(await screen.findByRole('button', { name: '还原 Live' })).toBeEnabled()
  })
  it('toggles a single actor from the slot footer while automatic hiding is available', async () => {
    const user = userEvent.setup()
    await bridge.request('performance.control', { action: 'takeover', value: 1, key: '', revision: 1, motion: '' })
    const panel = await bridge.request('performance.get', {})
    await bridge.request('performance.control', { action: 'attached', value: 1, key: panel.actors[1].key, revision: panel.revision, motion: '' })
    render(<MotionPage />)
    const boxes = await screen.findAllByRole('checkbox', { name: /^隐藏人物 · / })
    expect(boxes[1]).not.toBeChecked()
    expect(boxes.length).toBeGreaterThan(1)
    const selected = motionStore.getState().formation.selectedSlotIndex
    await user.click(screen.getAllByText('隐藏人物')[1])
    await waitFor(() => expect(boxes[1]).toBeChecked())
    expect(boxes[0]).not.toBeChecked()
    await user.click(boxes[1])
    await waitFor(() => expect(boxes[1]).not.toBeChecked())
    expect(motionStore.getState().formation.selectedSlotIndex).toBe(selected)
  })

  it('keeps the track chooser usable after unload and explains unmatched assignment on click', async () => {
    const user = userEvent.setup()
    await bridge.request('performance.control', { action: 'takeover', value: 1, key: '', revision: 1, motion: '' })
    await bridge.request('player.stop', undefined)
    render(<MotionPage />)
    const auto = await screen.findByRole('button', { name: '按名称自动分配' })
    expect(auto).toBeEnabled()
    await user.click(auto)
    expect(await screen.findByText(/请先在 1 号位绑定主动作/)).toBeInTheDocument()
    const chooser = screen.getByRole('combobox', { name: /绑定动作/ })
    expect(chooser).toBeEnabled()
    await user.click(chooser)
    const choices = await screen.findAllByRole('option')
    expect(choices.length).toBeGreaterThan(1)
    await user.click(choices[1])
    expect(await screen.findByText(/已选择，点击/)).toBeInTheDocument()
    expect(screen.getByRole('button', { name: '绑定动作' })).toBeEnabled()
  })

  it('matches numbered and lettered siblings without guessing unrelated titles', () => {
    expect(siblingTrack('曲名_01', 2)).toBe('曲名_03')
    expect(siblingTrack('曲名-A', 1)).toBe('曲名-B')
    expect(siblingTrack('曲名', 1)).toBeNull()
    expect(siblingTrack('曲名-Z', 1)).toBeNull()
  })

  it('controls native playback, takes over, scans without hiding, toggles a group and releases', async () => {
    render(<><MotionPage /><MotionSidebar /><PerformanceControls transportOnly /></>)
    const user = userEvent.setup()
    const click = async (name: string) => user.click(await screen.findByRole('button', { name }))
    await click('暂停')
    await screen.findByRole('button', { name: '继续' })
    await click('接管动作')
    await screen.findByRole('button', { name: '还原 Live' })
    await click('下一帧')
    expect(screen.queryByRole('button', { name: '继续' })).toBeNull()
    expect(screen.getByRole('heading', { name: '高级动作设置' })).toBeVisible()
    expect(screen.queryByTestId('bone-section')).toBeNull()
    await user.click(await screen.findByText('角色与道具显隐'))
    await click('扫描道具')
    expect(await screen.findByText('Penlight A')).toBeInTheDocument()
    await click('隐藏整组')
    await click('恢复整组')
    await click('Live 接管')
    expect(motionStore.getState().page).toBe('live')
    await waitFor(() => expect(screen.getByRole('button', { name: '还原 Live' })).toBeEnabled())
    await click('还原 Live')
    await waitFor(() => expect(screen.queryByRole('button', { name: 'Live 接管' })).toBeNull())
    expect(motionStore.getState().page).toBe('motion')
    await screen.findByText(/00:12\.00/)
    await screen.findByRole('button', { name: '接管动作' })
    await waitFor(() => expect(screen.queryByText('Penlight A')).not.toBeInTheDocument())
  })

  it('keeps visibility preference while Actors takes and returns control', () => {
    render(<MotionPage />)
    const base = motionStore.getState().formation
    const toggle = screen.getByRole('checkbox', { name: /隐藏未接管角色/ })
    act(() => bridge.push('formation.changed', { ...base, visualHandoff: 1 }))
    expect(toggle).toBeDisabled()
    expect(screen.getByText(/正在为 GakuActors/)).toBeInTheDocument()
    act(() => bridge.push('formation.changed', { ...base, visualHandoff: 2 }))
    expect(screen.getByText(/GakuActors 正在控制/)).toBeInTheDocument()
    act(() => bridge.push('formation.changed', { ...base, visualHandoff: 0 }))
    expect(toggle).toBeEnabled()
    expect(toggle).toBeChecked()
  })

  it('toggles photography visibility in the formation panel', async () => {
    render(<MotionPage />)
    const toggle = screen.getByRole('checkbox', { name: /隐藏未接管角色/ })
    expect(toggle).toBeChecked()
    await userEvent.setup().click(toggle)
    await waitFor(() => expect(motionStore.getState().formation.hideUnboundPhotographyActors).toBe(false))
    expect(toggle).not.toBeChecked()
    const formation = motionStore.getState().formation
    act(() => bridge.push('formation.changed', { ...formation, revision: formation.revision + 1 }))
    expect(toggle).not.toBeChecked()
  })

  it('renders ActorSlotStrip, expands BoneSection, and labels phase1 unsupported badges', async () => {
    bridge.close()
    bridge = new MotionMockBridgeClient({ capabilityProfile: 'phase1' })
    setMotionBridge(bridge)
    motionStore.reset()
    await motionStore.start()

    const user = userEvent.setup()
    const { container } = render(<MotionPage />)
    expect(screen.getAllByRole('heading', { level: 1 })).toHaveLength(1)
    expect(screen.getByRole('heading', { level: 1, name: '动作编辑' })).toBeInTheDocument()
    for (const heading of container.querySelectorAll('section h3')) {
      expect(heading.querySelector('svg')).toBeNull()
    }
    expect(screen.getByTestId('actor-slot-strip')).toBeInTheDocument()
    expect(screen.getByText('1号位')).toBeInTheDocument()
    expect(screen.getByRole('heading', { name: '高级动作设置' })).toBeVisible()
    expect(screen.queryByTestId('bone-section')).toBeNull()
    await user.click(screen.getByText('角色模型调整'))
    expect(screen.getByTestId('bone-section')).toBeInTheDocument()
    expect(screen.getAllByText('待迁移').length).toBeGreaterThan(0)
  })

  it('commits facial weight changes through rotary knobs and saves them', async () => {
    const user = userEvent.setup()
    const spy = vi.spyOn(bridge, 'request')
    render(<MotionPage />)
    const slider = screen.getByRole('slider', { name: '表情幅度 整体' })
    slider.focus()
    await user.keyboard('{ArrowRight}')
    await waitFor(() => expect(spy.mock.calls.some((call) => call[0] === 'facial.setWeights')).toBe(true))
    await user.click(screen.getByRole('button', { name: '保存表情幅度' }))
    expect(spy.mock.calls.some((call) => call[0] === 'facial.save')).toBe(true)
  })

  it('dynamically renders >3 stage slots and supports slot selection and offset updates', async () => {
    const user = userEvent.setup()
    const spy = vi.spyOn(bridge, 'request')
    const baseActors = motionStore.getState().actors
    bridge.push('actors.changed', {
      ...baseActors,
      actors: [
        { token: 101, label: '咲季', character: 'hski', displayName: '花海咲季', shortName: '咲季', selected: true },
        { token: 102, label: '手毬', character: 'ttmr', displayName: '月村手毬', shortName: '手毬', selected: false },
        { token: 103, label: '千奈', character: 'kcna', displayName: '仓本千奈', shortName: '千奈', selected: false },
        { token: 104, label: '琴音', character: 'fktn', displayName: '藤田琴音', shortName: '琴音', selected: false },
        { token: 105, label: '広', character: 'shro', displayName: '篠澤広', shortName: '広', selected: false },
      ],
    })
    bridge.push('formation.changed', {
      ...motionStore.getState().formation,
      active: true,
      isGroupSong: true,
      trackPositionCount: 3,
      slotCount: 5,
      selectedSlotIndex: 0,
      slots: [0, 1, 2, 3, 4].map((idx) => ({
        slotIndex: idx,
        occupied: true,
        actorToken: 101 + idx,
        actorInstanceId: 1000 + idx,
        character: ['hski', 'ttmr', 'kcna', 'fktn', 'shro'][idx],
        shortName: ['咲季', '手毬', '千奈', '琴音', '広'][idx],
        displayName: ['花海咲季', '月村手毬', '仓本千奈', '藤田琴音', '篠澤広'][idx],
        isOverflow: idx >= 3,
        hasTrackMotion: idx < 3,
        sourceSlotIndex: idx < 3 ? idx : 0,
        placementDirty: false,
        hasActorBoneOverrides: false,
        physicsBackend: '原生',
        offset: { x: idx * 0.5, y: 0, z: 0, yawDegrees: 0 },
        facialWeights: { overall: 1, brow: 1, eye: 1, mouth: 1 },
      })),
    })

    const { rerender } = render(<MotionPage />)
    await waitFor(() => expect(screen.getByText('4号位')).toBeInTheDocument())
    expect(screen.getByText('5号位')).toBeInTheDocument()

    await user.click(screen.getByTestId('actor-slot-card-3'))
    await waitFor(() =>
      expect(spy.mock.calls.some((call) => call[0] === 'formation.selectSlot')).toBe(true),
    )

    rerender(<StagePage />)
    expect(screen.queryByText('舞台角色阵容')).not.toBeInTheDocument()
  })

  it('uses pointer events (without draggable attribute) in ActorSlotStrip for click select, >5px swap, and cancel/<5px/self/outside guards', async () => {
    const user = userEvent.setup()
    const spy = vi.spyOn(bridge, 'request')
    render(<MotionPage />)
    await waitFor(() => expect(screen.getByTestId('actor-slot-card-0')).toBeInTheDocument())

    const card0 = screen.getByTestId('actor-slot-card-0')
    const card1 = screen.getByTestId('actor-slot-card-1')
    const viewport = screen.getByTestId('actor-slot-strip-viewport')

    expect(card0).not.toHaveAttribute('draggable')
    expect(card1).not.toHaveAttribute('draggable')
    expect(card0.className).toContain('cursor-grab')

    const makeRect = (left: number, width = 136): DOMRect =>
      ({ left, right: left + width, top: 10, bottom: 160, width, height: 150, x: left, y: 10, toJSON: () => {} }) as DOMRect
    vi.spyOn(viewport, 'getBoundingClientRect').mockReturnValue(makeRect(0, 500))
    vi.spyOn(card0, 'getBoundingClientRect').mockReturnValue(makeRect(0, 136))
    vi.spyOn(card1, 'getBoundingClientRect').mockReturnValue(makeRect(144, 136))

    // <5px movement does not swap; click selects slot
    fireEvent.pointerDown(card0, { button: 0, clientX: 40, clientY: 50 })
    fireEvent.pointerMove(window, { clientX: 42, clientY: 52 })
    fireEvent.pointerUp(window, { button: 0, clientX: 42, clientY: 52 })
    expect(spy.mock.calls.some((c) => c[0] === 'formation.swapSlots')).toBe(false)
    await user.click(card1)
    await waitFor(() =>
      expect(spy.mock.calls.some((c) => c[0] === 'formation.selectSlot' && (c[1] as { slotIndex?: number }).slotIndex === 1)).toBe(true),
    )

    // >5px drag to self or outside strip does not swap
    fireEvent.pointerDown(card0, { button: 0, clientX: 40, clientY: 50 })
    fireEvent.pointerMove(window, { clientX: 60, clientY: 50 })
    expect(document.body.style.cursor).toBe('grabbing')
    fireEvent.pointerUp(window, { button: 0, clientX: 60, clientY: 50 })
    expect(document.body.style.cursor).toBe('')
    expect(spy.mock.calls.some((c) => c[0] === 'formation.swapSlots')).toBe(false)

    // pointercancel restores cursor and does not swap
    fireEvent.pointerDown(card0, { button: 0, clientX: 40, clientY: 50 })
    fireEvent.pointerMove(window, { clientX: 200, clientY: 50 })
    expect(document.body.style.cursor).toBe('grabbing')
    fireEvent.pointerCancel(window)
    expect(document.body.style.cursor).toBe('')
    expect(spy.mock.calls.some((c) => c[0] === 'formation.swapSlots')).toBe(false)

    // Release outside viewport does not swap even after hovering card1
    fireEvent.pointerDown(card0, { button: 0, clientX: 40, clientY: 50 })
    fireEvent.pointerMove(window, { clientX: 200, clientY: 50 })
    fireEvent.pointerUp(window, { button: 0, clientX: 800, clientY: 50 })
    expect(spy.mock.calls.some((c) => c[0] === 'formation.swapSlots')).toBe(false)

    // >5px drag from card0 onto card1 swaps slots and suppresses ensuing synthetic click
    const selectCountBefore = spy.mock.calls.filter((c) => c[0] === 'formation.selectSlot').length
    fireEvent.pointerDown(card0, { button: 0, clientX: 40, clientY: 50 })
    fireEvent.pointerMove(window, { clientX: 200, clientY: 50 })
    expect(card0.className).not.toContain('opacity-50')
    expect(document.querySelector('.actor-ghost')?.textContent).toBe(card0.textContent)
    expect(card1.className).toContain('bg-primary/20')
    fireEvent.pointerUp(window, { button: 0, clientX: 200, clientY: 50 })
    fireEvent.click(card0)

    await waitFor(() =>
      expect(
        spy.mock.calls.some(
          (c) =>
            c[0] === 'formation.swapSlots' &&
            (c[1] as { fromSlotIndex?: number; toSlotIndex?: number }).fromSlotIndex === 0 &&
            (c[1] as { toSlotIndex?: number }).toSlotIndex === 1,
        ),
      ).toBe(true),
    )
    await waitFor(() => expect(spy.mock.calls.filter(c => c[0] === 'formation.selectSlot')
      .slice(selectCountBefore).map(c => c[1])).toEqual([{slotIndex: 1}]))

    // Subsequent real click after drag macrotask still works normally
    await new Promise((resolve) => setTimeout(resolve, 10))
    await user.click(card0)
    await waitFor(() =>
      expect(spy.mock.calls.filter((c) => c[0] === 'formation.selectSlot').length).toBe(selectCountBefore + 2),
    )
  })
})
