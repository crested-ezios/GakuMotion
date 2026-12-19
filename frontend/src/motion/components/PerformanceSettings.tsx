import { Button } from '@/components/ui/button'
import { Checkbox } from '@/components/ui/checkbox'
import { Label } from '@/components/ui/label'
import { useMotionLanguage } from '../store'
import type { PerformanceEffects, PerformanceState } from '../protocol/rpc'
import { CollapsiblePropertySection as Section } from './PropertyGroup'
import { DragFloat } from './DragFloat'

type Props = {
  state: PerformanceState
  effects: PerformanceEffects
  locked: boolean
  send: (key: string, value: number) => Promise<void>
}
const body = 'space-y-3 px-3.5 py-3'
const row = 'flex flex-wrap items-center gap-2'
const grid = 'grid grid-cols-[repeat(auto-fit,minmax(150px,1fr))] gap-3'
const hint = 'text-xs text-muted-foreground break-words'

export function PerformanceSettings({ state, effects: e, locked, send }: Props) {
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
      disabled={locked} step={step} decimals={step === 1 ? 0 : 3} unit={min < 0 ? '°' : ''}
      onCommit={v => void send(key, v)} />
  const unavailable = tr('当前不可用', 'Unavailable', '利用不可', '目前無法使用')
  const lightNames = { key: tr('主光', 'Key', 'キー'), fill: tr('补光', 'Fill', 'フィル', '補光'), rim: tr('轮廓光', 'Rim', 'リム', '輪廓光') }
  const native = e.backend === 2
  const backend = native ? 'Native Swing' : e.backend === 1 ? tr('内建物理', 'Built-in', '内蔵', '內建物理') : tr('已关闭', 'Off', 'オフ', '已關閉')
  return <>
    <Section title={tr('画面与道具', 'Image & props', '映像と小道具', '畫面與道具')}
      summary={state.live ? 'Live' : tr('摄影', 'Photography', '撮影', '攝影')} defaultOpen bodyClassName={body}>
      <div className={grid}>
        {toggle('dof', tr('原生景深', 'Game depth of field', '被写界深度'), !e.dofReady)}
        {state.live && toggle('paraffin', tr('Paraffin 特效', 'Paraffin effect', 'パラフィン効果'), !e.paraffinReady)}
        {state.live && toggle('autoProps', tr('接管时扫描道具', 'Scan props on takeover', '開始時に小道具を検出', '接管時掃描道具'))}
      </div>
      {!locked && (!e.dofReady || (state.live && !e.paraffinReady)) &&
        <p className={hint}>{[!e.dofReady && 'DoF', state.live && !e.paraffinReady && 'Paraffin'].filter(Boolean).join(' / ')} · {unavailable}</p>}
    </Section>
    <Section title={tr('人物光照', 'Actor lighting', '人物照明')} bodyClassName={body}
      summary={e.lighting ? tr('固定', 'Fixed', '固定') : tr('跟随场景', 'Scene', 'シーン', '跟隨場景')}>
      <div className={row}>
        {toggle('lighting', tr('固定光照', 'Lock lighting', '照明を固定'))}
        {action('sample', tr('采样主角色', 'Sample lead', 'メインから取得', '取樣主角色'))}
        {action('resetLight', tr('重置参数', 'Reset', 'リセット', '重設參數'))}
      </div>
      {e.lighting && <>
        {field('weight', tr('混合权重', 'Blend', 'ブレンド', '混合權重'), 0, 1, 0.01)}
        {(['key', 'fill', 'rim'] as const).map(k => <div key={k} className={row + ' border-t border-border pt-2'}>
          <input type="color" aria-label={lightNames[k] + ' RGB'} className="size-7 rounded border border-border bg-transparent"
            value={'#' + e[`${k}Color`].toString(16).padStart(6, '0')} disabled={locked}
            onChange={ev => void send(`${k}Color`, parseInt(ev.target.value.slice(1), 16))} />
          {field(k, lightNames[k], 0, 10, 0.005)}
          {k !== 'fill' && <>{field(`${k}X`, lightNames[k] + ' X', -180, 180, 1)}
            {field(`${k}Y`, lightNames[k] + ' Y', -180, 180, 1)}</>}
        </div>)}
      </>}
      {e.lightingNotice && <p className={hint}>{e.lightingNotice}</p>}
    </Section>
    <Section title={tr('角色物理与风场', 'Physics & wind', '物理と風', '角色物理與風場')} summary={backend} bodyClassName={body}>
      <div className={grid}>
        {toggle('graph', tr('独立动画图', 'Independent graph', '独立グラフ', '獨立動畫圖'), !native)}
        {toggle('alignment', tr('Swing 渲染对齐', 'Swing frame alignment', 'Swing フレーム同期', 'Swing 渲染對齊'), !native)}
        {toggle('wind', tr('过滤场景风力', 'Filter scene forces', 'シーンの風を除外', '過濾場景風力'), native ? !e.forceSupported : !state.active)}
      </div>
      <p className={hint}>{native ? (e.forceSupported ? tr('按角色过滤，关闭后保留场景风力。', 'Filtered per actor. Turn off to keep scene wind.', '人物ごとに適用。オフで風を維持。', '按角色過濾，關閉後保留場景風力。') : 'Swing · ' + unavailable)
        : tr('仅 Live 接管时可暂停共享风场，归还后恢复。', 'Shared wind is restored on Live release.', 'Live 終了時に共有の風を復元します。', '僅 Live 接管時可暫停共享風場，歸還後恢復。')}</p>
      {action('alignVmd', tr('按原始 VMD 对齐队形', 'Align from source VMD', '元 VMD から整列', '依原始 VMD 對齊隊形'), !state.tracks.some(t => !t.detached))}
    </Section>
    <Section title={tr('游戏音频', 'Game audio', 'ゲーム音声', '遊戲音訊')} summary={tr('动作播放期间', 'During playback', '再生中', '動作播放期間')} bodyClassName={body}>
      <div className={grid}>
        {toggle('bgm', tr('静音背景音乐', 'Mute BGM', 'BGM 消音', '靜音背景音樂'))}
        {toggle('voice', tr('静音人声', 'Mute vocals', 'ボイス消音', '靜音人聲'))}
        {toggle('se', tr('静音音效', 'Mute SE', '効果音消音', '靜音音效'))}
      </div>
      {state.active && (e.sources > 0 ? <DragFloat label="Live" ariaLabel="Live audio" value={e.audioTime} unit="s"
        min={0} max={Math.max(0, e.audioDuration - 0.001)} step={0.01} decimals={3}
        disabled={locked || !state.paused} onCommit={v => void send('audioSeek', v)} /> :
        <p className={hint}>{tr('未检测到可定位的原生音轨', 'No seekable Live source', '操作できる音源なし', '未偵測到可定位的原生音軌')}</p>)}
    </Section>
    <Section title={tr('演出诊断', 'Performance diagnostics', '診断', '演出診斷')} summary={'Swing · ' + e.swing} bodyClassName={body}>
      <div className={grid + ' text-xs tabular-nums'}>
        <span>Graph · {e.graphs}</span><span>Swing · {e.swing}</span>
        <span>{tr('匹配次数', 'Matches', '一致', '匹配次數')} · {e.matches}</span>
        <span>{tr('失败次数', 'Failures', '失敗', '失敗次數')} · {e.failures + e.faults}</span>
      </div>
      <p className={hint}>{e.audioStatus}</p>
      <div className={row}>
        {toggle('arms', tr('手臂与袖部采样', 'Arm & sleeve sampling', '腕と袖の計測', '手臂與袖部取樣'))}
        {action('diagnose', tr('记录当前状态', 'Log snapshot', '状態を記録', '記錄目前狀態'))}
      </div>
      {e.report && <p role="status" className={hint}>{e.report}</p>}
    </Section>
  </>
}
