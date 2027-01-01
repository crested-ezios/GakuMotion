import { physicsBackendLabel, t } from '../i18n'
import { createPortal } from 'react-dom'
import { PropertySection } from './PropertyGroup'
import { Button } from '@/components/ui/button'
import { Checkbox } from '@/components/ui/checkbox'
import { Label } from '@/components/ui/label'
import { useEffect } from 'react'
import { useMotionLanguage, useMotionStore } from '../store'
import type { PerformanceEffects, PerformanceState } from '../protocol/rpc'
import { CollapsiblePropertySection as Section } from './PropertyGroup'
import { DragFloat } from './DragFloat'

type Props = {
  stageOnly?: boolean
  advanced?: HTMLElement | null
  state: PerformanceState
  effects: PerformanceEffects
  locked: boolean
  send: (key: string, value: number) => Promise<void>
}
const body = 'space-y-3 px-3.5 py-3'
const row = 'flex flex-wrap items-center gap-2'
const grid = 'grid grid-cols-[repeat(auto-fit,minmax(150px,1fr))] gap-3'
const hint = 'text-xs text-muted-foreground break-words'

export function physicsMode(value: string) {
  if (value === 'native') return 'native'
  if (value.startsWith('fallback:')) return 'builtin'
  if (value === 'off') return 'off'
  if (value === 'capture_destroy_unconfirmed') return 'release'
  if (value.startsWith('native unavailable:') || value.includes('native_pending_stale')) return 'failed'
  if (value.startsWith('native pending:')) return 'pending'
  return 'idle'
}

export function PerformanceSettings({ stageOnly = false, advanced, state, effects: e, locked, send }: Props) {
  const lang = useMotionLanguage()
  const tr = (cn: string, en: string, ja: string, tw = cn) =>
    lang === 'ja' ? ja : lang === 'en' ? en : lang === 'zh-TW' ? tw : cn
  const toggle = (key: keyof PerformanceEffects, label: string, disabled = false) =>
    <Label className="flex items-center gap-2 text-xs">
      <Checkbox checked={!!e[key]} disabled={locked || disabled} onCheckedChange={v => void send(key, Number(v === true))} />
      {label}
    </Label>
  const action = (key: string, label: string, disabled = false) =>
    <Button variant="outline" size="sm" disabled={locked || disabled} onClick={() => void send(key, 1)}>{label}</Button>
  const field = (key: keyof PerformanceEffects, label: string, min: number, max: number, step: number) =>
    <DragFloat label={label} ariaLabel={label} value={Number(e[key])} min={min} max={max}
      disabled={locked || (!e.lighting && key !== 'share')} step={step} decimals={step === 1 ? 0 : 3} unit={min === -180 ? '°' : ''}
      onChange={v => void send(key, v)}
      onCommit={v => void send(key, v)} />
  const lightNames = { key: tr('主光', 'Key', 'キー'), fill: tr('补光', 'Fill', 'フィル', '補光'), rim: tr('轮廓光', 'Rim', 'リム', '輪廓光') }
  const native = e.backend === 2
  const slots = Array.from({ length: Math.min(64, e.slotCount || 0) }, (_, i) => tSlot(i))
  function tSlot(i: number) { return tr('位置', 'Slot', '位置') + ' ' + (i + 1) }
  const report = (text: string) => text && <pre className="max-h-56 overflow-auto whitespace-pre-wrap break-words rounded-md bg-muted/60 p-3 font-mono text-xs leading-relaxed">{text}</pre>
  const selected = useMotionStore(s => s.formation.selectedSlotIndex)
  const actor = useMotionStore(s => s.formation.slots.find(slot => slot.slotIndex === Math.max(0, selected)))
  const stopped = useMotionStore(s => !s.loaded.motionKey || s.player.state === 'stopped')
  const bound = actor?.occupied && actor.hasTrackMotion
  const raw = bound && !stopped ? actor.physicsBackend : ''
  const mode = physicsMode(raw)
  const actual = !bound ? tr('未接管', 'Unbound', '未接続', '未接管') :
    mode === 'native' ? tr('原生物理已生效', 'Native physics active', 'ネイティブ物理が有効', '原生物理已生效') :
    mode === 'builtin' ? physicsBackendLabel(lang, 1) :
    mode === 'off' ? physicsBackendLabel(lang, 0) :
    mode === 'release' ? t(lang, 'settings.physicsReleasePending') :
    mode === 'failed' ? t(lang, 'settings.physicsUnavailable') :
    mode === 'pending' ? t(lang, 'settings.physicsPending') :
    tr('尚未运行', 'Idle', '待機中', '尚未運行')
  const detail = raw.includes('result=-4') ? tr('物理桥接不可用', 'Bridge unavailable', 'ブリッジ利用不可', '物理橋接不可用') :
    raw.includes('native_pending_stale') ? tr('骨骼写入中断', 'Writes stalled', '書き込み停止', '骨骼寫入中斷') :
    mode === 'pending' ? tr('等待骨骼写入', 'Awaiting bone writes', '書き込み待ち', '等待骨骼寫入') : ''
  useEffect(() => {
    if (advanced && !locked && selected >= 0 && selected < e.slotCount && selected !== e.armSlot)
      void send('armSlot', selected)
  }, [advanced, selected, e.slotCount, e.armSlot, state.writable])
  if (stageOnly) return <>
    <PropertySection moduleId="audio" title={tr('游戏音频', 'Game audio', 'ゲーム音声', '遊戲音訊')} divided={false} bodyClassName={body}>
      <div className={grid}>
        {toggle('bgm', tr('静音背景音乐', 'Mute BGM', 'BGM 消音', '靜音背景音樂'))}
        {toggle('voice', tr('静音人声', 'Mute vocals', 'ボイス消音', '靜音人聲'))}
        {toggle('se', tr('静音音效', 'Mute SE', '効果音消音', '靜音音效'))}
      </div>
      {state.live && state.active && (e.sources > 0 ? <DragFloat key={state.revision} label="Live" ariaLabel="Live audio" value={e.audioTime} unit="s"
        min={0} max={Math.max(0, e.audioDuration - 0.001)} step={0.01} decimals={3}
        disabled={locked || !state.paused}
        onChange={v => void send('audioSeek', v)} onCommit={v => void send('audioSeek', v)} /> :
        <p className={hint}>{tr('未检测到可定位的原生音轨', 'No seekable Live source', '操作できる音源なし', '未偵測到可定位的原生音軌')}</p>)}
    </PropertySection>
    <PropertySection moduleId="lighting" title={tr('人物光照', 'Actor lighting', '人物照明')} divided={false} bodyClassName={body}>
      <div className={row}>
        {toggle('lighting', tr('固定光照', 'Lock lighting', '照明を固定'))}
        {action('sample', tr('采样主角色', 'Sample lead', 'メインから取得', '取樣主角色'), !e.lighting)}
        {action('resetLight', tr('重置参数', 'Reset', 'リセット', '重設參數'), !e.lighting)}
      </div>
      <Section title={tr('光照参数', 'Lighting parameters', '照明パラメーター', '光照參數')} defaultOpen={false}>
        <fieldset key={state.revision} disabled={!e.lighting || locked} className="min-w-0 space-y-3 disabled:pointer-events-none disabled:opacity-40">
          {field('weight', tr('混合权重', 'Blend', 'ブレンド', '混合權重'), 0, 1, 0.01)}
          {(['key', 'fill', 'rim'] as const).map(k => <div key={k} className={row + ' border-t border-border pt-2'}>
            <input type="color" aria-label={lightNames[k] + ' RGB'} className="size-7 rounded border border-border bg-transparent"
              value={'#' + e[`${k}Color`].toString(16).padStart(6, '0')} disabled={locked}
              onChange={ev => void send(`${k}Color`, parseInt(ev.target.value.slice(1), 16))} />
            {field(k, lightNames[k], 0, 10, 0.005)}
            {k !== 'fill' && <>{field(`${k}X`, lightNames[k] + ' X', -180, 180, 1)}
              {field(`${k}Y`, lightNames[k] + ' Y', -180, 180, 1)}</>}
          </div>)}
        </fieldset>
      </Section>
      {e.lightingNotice && <p className={hint}>{e.lightingNotice}</p>}
    </PropertySection>
  </>
  return <>
    <PropertySection moduleId="arms" title="角色物理" bodyClassName="px-3.5 py-3">
        <div className="flex flex-wrap items-center gap-x-3 gap-y-1 pb-3 text-xs" data-testid="physics-runtime">
          <span className="text-muted-foreground">{tSlot(Math.max(0, selected))} · {tr('设定', 'Target', '設定', '設定')} {physicsBackendLabel(lang, e.backend)}</span>
          <span className="ml-auto inline-flex items-center gap-1.5 font-medium" title={raw}>
            <span aria-hidden className={'size-1.5 rounded-full ' + (mode === 'native' ? 'bg-emerald-500' : mode === 'failed' || mode === 'release' ? 'bg-warning' : mode === 'builtin' ? 'bg-primary' : 'bg-muted-foreground')} />
            {actual}
          </span>
          {detail && <span className={hint}>{detail}</span>}
        </div>
        <div className="flex items-center pt-3 pb-1">
          {toggle('wind', tr('过滤场景风力', 'Filter scene forces', 'シーンの風を除外', '過濾場景風力'), native ? !e.forceSupported : !state.active)}
        </div>
    </PropertySection>
    {advanced && createPortal(<>
      <div className="order-first"><Section title="手臂校准" summary={slots[e.armSlot] ?? '—'} bodyClassName={body}>
      <div className={grid} key={state.revision + ':' + e.armSlot}>
        {field('share', tr('手腕扭转分配', 'Wrist twist share', '手首のねじり', '手腕扭轉分配'), -1, 1, 0.01)}
        <DragFloat label={tr('前臂轴角', 'Forearm axis', '前腕軸', '前臂軸角')} ariaLabel="Forearm axis"
          value={e.axis} min={-90} max={90} step={0.5} decimals={1} unit="°"
          disabled={locked || e.lockAxis}
          onChange={v => void send('axis', v)} onCommit={v => void send('axis', v)} />
      </div>
      <div className={row}>
        {toggle('lockAxis', tr('锁定轴角', 'Lock axis', '軸を固定', '鎖定軸角'))}
        {action('armReset', tr('恢复 45°', 'Reset to 45°', '45° に戻す', '恢復 45°'), e.lockAxis)}
      </div>
      </Section></div>
      <div className="order-last">
    <Section title={tr('演出诊断', 'Performance diagnostics', '診断', '演出診斷')} summary={'Swing · ' + e.swing} bodyClassName={body}>
      <div className={grid + ' text-xs tabular-nums'}>
        <span>Graph · {e.graphs}</span><span>Swing · {e.swing}</span>
        <span>{tr('匹配次数', 'Matches', '一致', '匹配次數')} · {e.matches}</span>
        <span>{tr('失败次数', 'Failures', '失敗', '失敗次數')} · {e.failures + e.faults}</span>
      </div>
      <p className={hint}>{e.audioStatus}</p>
      <div className={row}>
        {action('wrist', tr('采集手腕报告', 'Capture wrist report', '手首の計測', '採集手腕報告'))}
        {toggle('arms', tr('手臂与袖部采样', 'Arm & sleeve sampling', '腕と袖の計測', '手臂與袖部取樣'))}
        {action('history', tr('读取 Swing 历史报告', 'Load Swing report', '過去の Swing 記録', '讀取 Swing 歷史報告'))}
        {action('diagnose', tr('记录当前状态', 'Log snapshot', '状態を記録', '記錄目前狀態'))}
      </div>
      {report(e.wrist)}
      {report(e.history)}
      {e.report && <p role="status" className={hint}>{e.report}</p>}
    </Section>
      </div>
    </>, advanced)}
  </>
}
