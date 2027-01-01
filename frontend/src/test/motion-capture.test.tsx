import { act, fireEvent, render, screen, waitFor } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest'
import { setMotionBridge, MotionMockBridgeClient } from '@/motion/bridge'
import MotionApp from '@/motion/components/MotionApp'
import { CapturePage } from '@/motion/pages/CapturePage'
import { captureMark, parseMark } from '@/motion/components/CaptureRangeEditor'
import { motionStore } from '@/motion/store'
import { captureKey, captureRequest, exportFrames, readCaptureSettings, settingError } from '@/motion/captureSettings'

let bridge: MotionMockBridgeClient

beforeEach(async () => {
  localStorage.removeItem(captureKey)
  sessionStorage.clear()
  bridge = new MotionMockBridgeClient()
  setMotionBridge(bridge)
  motionStore.reset()
  await motionStore.start()
})

afterEach(() => {
  vi.restoreAllMocks()
  bridge.close()
  motionStore.reset()
  setMotionBridge(null)
})

describe('Motion capture', () => {
  it('edits in and out with the playhead and supports minutes without changing the transport', async () => {
    const user = userEvent.setup()
    await motionStore.selectMotion('hikari-no-saki', false)
    await motionStore.seekRelative(5)
    await motionStore.pause()
    const rpc = vi.spyOn(bridge, 'request')
    const view = render(<CapturePage />)
    const expand = screen.getByRole('button', { name: '自定义区间' })
    await waitFor(() => expect(expand).toBeEnabled())
    await user.click(expand)
    expect(await screen.findByRole('slider', { name: '入点' })).toBeEnabled()
    expect(screen.getByRole('slider', { name: '出点' })).toBeEnabled()
    await user.click(screen.getByRole('button', { name: '入点 · 用当前位置' }))
    expect(screen.getByRole('textbox', { name: '入点' })).toHaveValue('5')
    const end = screen.getByRole('textbox', { name: '出点' })
    const start = screen.getByRole('button', { name: '开始导出' })
    for (const invalid of ['4', '5', '5:90', '', '999999']) {
      fireEvent.change(end, { target: { value: invalid } })
      expect(start).toBeDisabled()
    }
    fireEvent.change(end, { target: { value: '0:06.25' } })
    expect(screen.getByText(/75 帧/)).toBeVisible()
    await user.click(start)
    expect(rpc).toHaveBeenCalledWith('capture.session', expect.objectContaining({
      op: 'start', range: true, inPoint: 5, outPoint: 6.25, generation: motionStore.getState().loaded.generation,
    }))
    expect(await screen.findByText('正在预演')).toBeVisible()
    expect(end).toBeDisabled()
    expect(rpc.mock.calls.every(([method]) => !method.startsWith('player.'))).toBe(true)
    await user.click(screen.getByRole('button', { name: '停止导出' }))
    await waitFor(() => expect(end).toBeEnabled())
    view.unmount()
    render(<CapturePage />)
    expect(screen.getByRole('textbox', { name: '出点' })).toHaveValue('0:06.25')
    await act(async () => motionStore.selectMotion('practice-room', false))
    expect(screen.queryByRole('textbox', { name: '出点' })).toBeNull()
  })

  it('sends only active encoding fields and blocks malformed VBR and custom dimensions', async () => {
    const user = userEvent.setup()
    await motionStore.selectMotion('hikari-no-saki', false)
    const rpc = vi.spyOn(bridge, 'request')
    render(<CapturePage />)
    const start = screen.getByRole('button', { name: '开始导出' })
    await waitFor(() => expect(start).toBeEnabled())
    const choose = async (name: string, value: string) => {
      await user.click(screen.getByRole('combobox', { name }))
      await user.click(await screen.findByRole('option', { name: value }))
    }
    const number = (name: string, value: number) =>
      fireEvent.change(screen.getByRole('spinbutton', { name }), { target: { value: String(value) } })
    await choose('输出尺寸', '自定义宽高')
    number('宽度', 1079)
    expect(start).toBeDisabled()
    number('宽度', 1080)
    number('高度', 1920)
    await choose('码率控制', 'VBR · 可变码率')
    number('平均码率 (Mbps)', 30)
    number('峰值码率 (Mbps)', 30)
    expect(start).toBeDisabled()
    number('峰值码率 (Mbps)', 45)
    expect(readCaptureSettings()).toMatchObject({ rateControl: 'vbr', peakMbps: 45, width: 1080, height: 1920 })
    await user.click(start)
    expect(rpc).toHaveBeenCalledWith('capture.session', expect.objectContaining({
      op: 'start', rateControl: 'vbr', bitrateMbps: 30, peakMbps: 45, size: 'custom', width: 1080, height: 1920,
    }))
    expect(rpc.mock.calls.find(([, p]) => (p as { op?: string }).op === 'start')?.[1]).not.toHaveProperty('customCq')
  })

  it('normalizes CQ, rejects invalid values, and excludes range settings from real-time takes', () => {
    const patch = motionStore.patchCaptureSettings
    patch({ rateControl: 'cq', customCq: 52 })
    expect(settingError(motionStore.getState().captureSettings)).toBe('badCq')
    patch({ customCq: 14 })
    const cq = captureRequest(motionStore.getState().captureSettings, 3)
    expect(cq).toMatchObject({ rateControl: 'cq', customCq: 14 })
    expect(cq).not.toHaveProperty('bitrateMbps')
    patch({ encoder: 'libx265' })
    expect(motionStore.getState().captureSettings.rateControl).toBe('quality')
    patch({ rateControl: 'cbr', bitrateMbps: 201 })
    expect(settingError(motionStore.getState().captureSettings)).toBe('badRate')
    patch({ offline: false, bitrateMbps: 25 })
    const cbr = captureRequest(motionStore.getState().captureSettings, 3, { inPoint: 1, outPoint: 2 })
    expect(cbr).toMatchObject({ rateControl: 'cbr', bitrateMbps: 25 })
    for (const key of ['range', 'inPoint', 'peakMbps', 'width', 'height', 'customCq']) expect(cbr).not.toHaveProperty(key)
    expect(exportFrames(0.001, 0.005, 4, 60, 1)).toBe(0)
    expect(exportFrames(0.5, 1.5, 4, 120, 1.25)).toBe(96)
    expect(exportFrames(0, parseMark('00:00.3'), 4, 60, 1)).toBe(18)
    for (const fps of [60, 120]) for (const speed of [1, 1.25, Math.fround(0.9)]) {
      for (const frame of [1, 2, 18, 751, 13425]) {
        const mark = captureMark(Math.fround(frame / fps * speed), fps, speed)
        expect(exportFrames(0, parseMark(mark), 450, fps, speed)).toBe(frame)
      }
    }
  })

  it('defaults to a whole-track offline export and keeps it running across navigation', async () => {
    const user = userEvent.setup()
    await motionStore.selectMotion('hikari-no-saki', false)
    const rpc = vi.spyOn(bridge, 'request')
    render(<MotionApp />)
    const click = async (name: string) => user.click(await screen.findByRole('button', { name }))
    await click('拍摄')
    const start = await screen.findByRole('button', { name: '开始导出' })
    await waitFor(() => expect(start).toBeEnabled())
    expect(screen.getByRole('combobox', { name: '画面来源' })).toBeDisabled()
    expect(screen.getByRole('combobox', { name: '画面来源' })).toHaveTextContent('净画面')
    expect(screen.getByRole('combobox', { name: '声音来源' })).toHaveTextContent('导入的音轨')
    await user.click(start)
    expect(await screen.findByRole('progressbar', { name: '录制进度' })).toBeVisible()
    expect(rpc).toHaveBeenCalledWith('capture.session', {
      op: 'start', offline: true, clean: true, whole: true, fps: 60, encoder: 'auto', size: 'fit1080', format: 'mp4',
      audio: true, audioCodec: 'aac', audioKbps: 256,
    })
    await click('舞台')
    expect(rpc).not.toHaveBeenCalledWith('capture.session', { op: 'stop' })
    await click('拍摄')
    await user.click(await screen.findByRole('tab', { name: '照片' }))
    expect(screen.getByRole('button', { name: '直接截图' })).toBeDisabled()
    await click('停止导出')
    await user.click(screen.getByRole('tab', { name: '游戏内录' }))
    expect(await screen.findByText(/preview\.mp4/)).toBeVisible()
    await click('打开文件夹')
    expect(rpc).toHaveBeenCalledWith('capture.session', { op: 'openMovie' })
    expect(rpc.mock.calls.some(([method]) => ['player.play', 'player.seek', 'performance.control'].includes(method))).toBe(false)
  })

  it('keeps manual recording and direct PNG available without a track and enforces the MP4-only ALAC rule', async () => {
    const user = userEvent.setup()
    const rpc = vi.spyOn(bridge, 'request')
    render(<CapturePage />)
    await screen.findByText(/请先在曲库载入/)
    const start = screen.getByRole('button', { name: '开始导出' })
    expect(start).toBeDisabled()
    const choose = async (name: string, value: string) => {
      await user.click(screen.getByRole('combobox', { name }))
      await user.click(await screen.findByRole('option', { name: value }))
    }
    await choose('录制方式', '手动录制')
    expect(screen.getByRole('combobox', { name: '画面来源' })).toHaveTextContent('游戏窗口')
    expect(screen.getByRole('combobox', { name: '声音来源' })).toHaveTextContent('游戏进程混音')
    await choose('音频编码', 'ALAC 无损')
    await choose('视频格式', 'MKV')
    expect(screen.getByRole('combobox', { name: '音频编码' })).toHaveTextContent('AAC · 256 kbps')
    await choose('声音来源', '静音')
    expect(screen.getByRole('combobox', { name: '音频编码' })).toBeDisabled()
    await user.click(start)
    await user.click(await screen.findByRole('button', { name: '停止录制' }))
    expect(await screen.findByText(/preview\.mkv/)).toBeVisible()
    expect(rpc).toHaveBeenCalledWith('capture.session',
      expect.objectContaining({ op: 'start', offline: false, clean: false, whole: false, format: 'mkv', audioCodec: 'aac', audio: false }))
    await user.click(screen.getByRole('tab', { name: '照片' }))
    await user.click(screen.getByRole('button', { name: '直接截图' }))
    expect(await screen.findByText(/clean\.png/)).toBeVisible()
    expect(rpc).toHaveBeenCalledWith('capture.session', { op: 'photo', clean: true })
    await choose('画面来源', '游戏窗口')
    await user.click(screen.getByRole('button', { name: '直接截图' }))
    expect(rpc).toHaveBeenCalledWith('capture.session', { op: 'photo', clean: false })
    expect(await screen.findByText(/preview\.png/)).toBeVisible()
    await user.click(screen.getByRole('button', { name: '打开文件夹' }))
    expect(rpc).toHaveBeenCalledWith('capture.session', { op: 'openPhoto' })
    expect(rpc.mock.calls.some(([method]) => method === 'screenshot.capture')).toBe(false)
  })

  it('honors real-time clean feed and limits offline rates to 60 and 120 FPS', async () => {
    await motionStore.selectMotion('hikari-no-saki', false)
    const rpc = vi.spyOn(bridge, 'request')
    const user = userEvent.setup()
    render(<CapturePage />)
    await waitFor(() => expect(screen.getByRole('button', { name: '开始导出' })).toBeEnabled())
    const choose = async (name: string, value: string) => {
      await user.click(screen.getByRole('combobox', { name }))
      await user.click(await screen.findByRole('option', { name: value }))
    }
    await choose('录制方式', '实时整曲录制')
    await choose('画面来源', '净画面')
    await choose('帧率', '30 FPS')
    await user.click(screen.getByRole('button', { name: '开始录制' }))
    expect(rpc).toHaveBeenCalledWith('capture.session', expect.objectContaining({
      op: 'start', offline: false, whole: true, clean: true, fps: 30, audio: true,
    }))
    await user.click(await screen.findByRole('button', { name: '停止录制' }))
    await screen.findByText(/preview\.mp4/)
    await choose('录制方式', '离线导出')
    const fps = screen.getByRole('combobox', { name: '帧率' })
    expect(fps).toHaveTextContent('60 FPS')
    await user.click(fps)
    expect((await screen.findAllByRole('option')).map(el => el.textContent)).toEqual(['60 FPS', '120 FPS'])
    await user.click(screen.getByRole('option', { name: '120 FPS' }))
    await user.click(screen.getByRole('button', { name: '开始导出' }))
    expect(rpc).toHaveBeenCalledWith('capture.session', expect.objectContaining({
      op: 'start', offline: true, clean: true, whole: true, fps: 120,
    }))
  })

  it('requires explicit silence when a motion has no audio track', async () => {
    await motionStore.selectMotion('practice-room', false)
    const user = userEvent.setup()
    const rpc = vi.spyOn(bridge, 'request')
    render(<CapturePage />)
    expect(await screen.findByText(/没有可用音轨/)).toBeVisible()
    const start = screen.getByRole('button', { name: '开始导出' })
    expect(start).toBeDisabled()
    await user.click(screen.getByRole('combobox', { name: '声音来源' }))
    await user.click(await screen.findByRole('option', { name: '静音' }))
    await user.click(start)
    expect(rpc).toHaveBeenCalledWith('capture.session', expect.objectContaining({ op: 'start', offline: true, audio: false }))
  })

  it('never silently downgrades a missing clean feed to a window capture', async () => {
    const status = await bridge.request('capture.session', { op: 'status' })
    vi.spyOn(bridge, 'request').mockResolvedValue({ ...status, canPlay: true, canClean: false })
    const user = userEvent.setup()
    render(<CapturePage />)
    await screen.findByText(/当前无法读取净画面.*更新 GakuStage/)
    expect(screen.getByRole('button', { name: '开始导出' })).toBeDisabled()
    await user.click(screen.getByRole('tab', { name: '照片' }))
    const take = screen.getByRole('button', { name: '直接截图' })
    expect(take).toBeDisabled()
    await user.click(screen.getByRole('combobox', { name: '画面来源' }))
    await user.click(await screen.findByRole('option', { name: '游戏窗口' }))
    expect(take).toBeEnabled()
  })

  it('shows binding and clock guidance if a loaded track cannot start', async () => {
    await motionStore.selectMotion('hikari-no-saki', false)
    const status = await bridge.request('capture.session', { op: 'status' })
    vi.spyOn(bridge, 'request').mockResolvedValue({ ...status, canPlay: false })
    render(<CapturePage />)
    expect(await screen.findByText(/请检查角色绑定、场景控制权和播放时钟/)).toBeVisible()
    expect(screen.queryByText(/请先在曲库载入/)).toBeNull()
    expect(screen.getByRole('button', { name: '开始导出' })).toBeDisabled()
  })

  it.each([['waiting', '等待首帧'], ['paused', '已暂停']] as const)(
    'keeps the stop button available when a status poll fails during %s', async (phase, label) => {
      const status = await bridge.request('capture.session', { op: 'status' })
      vi.spyOn(bridge, 'request')
        .mockResolvedValueOnce({ ...status, phase, offline: true, whole: true, busy: true, owned: true })
        .mockRejectedValue(new Error('Stage 正在更新画面'))
      render(<CapturePage />)
      await screen.findByText('Stage 正在更新画面')
      expect(screen.getByText(label)).toBeVisible()
      expect(screen.getByRole('button', { name: '停止导出' })).toBeEnabled()
      expect(screen.queryByRole('button', { name: '开始导出' })).toBeNull()
    },
  )

  it.each([
    { available: true, busy: true, message: 'Stage 正在录制' },
    { available: false, busy: false, message: '未检测到拍摄服务' },
  ])('does not offer to stop another owner or start a conflicting capture ($message)', async blocked => {
    const status = await bridge.request('capture.session', { op: 'status' })
    vi.spyOn(bridge, 'request').mockResolvedValue({ ...status, canPlay: true, ...blocked })
    render(<CapturePage />)
    expect(await screen.findByText(blocked.message)).toBeVisible()
    expect(screen.queryByRole('button', { name: '停止录制' })).toBeNull()
    expect(screen.getByRole('button', { name: '开始导出' })).toBeDisabled()
    await userEvent.setup().click(screen.getByRole('tab', { name: '照片' }))
    expect(screen.getByRole('button', { name: '直接截图' })).toBeDisabled()
  })

  it('blocks another start while the owner is finalizing', async () => {
    const status = await bridge.request('capture.session', { op: 'status' })
    vi.spyOn(bridge, 'request').mockResolvedValue({ ...status, busy: true, owned: true, phase: 'finishing' })
    render(<CapturePage />)
    expect(await screen.findByText('正在写入文件')).toBeVisible()
    expect(screen.queryByRole('button', { name: '开始录制' })).toBeNull()
    expect(screen.getByRole('button', { name: '停止录制' })).toBeDisabled()
  })
})
