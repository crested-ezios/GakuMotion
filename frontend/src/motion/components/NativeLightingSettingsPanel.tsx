import { useState } from 'react'
import { Button } from '@/components/ui/button'
import { Checkbox } from '@/components/ui/checkbox'
import type { NativeLightingSettings, NativeLightingState } from '../protocol'
import type { ForkCommand } from './ForkWorkspace'
import { NumberField } from './NumberField'
import { CollapsiblePropertySection, PropertyRow } from './PropertyGroup'

const modes = ['原生舞台', '静态染色', '呼吸', '色彩循环', '原生演出模板', '自动节拍']
const selectStyle = 'h-8 max-w-full rounded-md border bg-background px-2 text-xs'
const layers = [
  ['environment', '环境渲染'],
  ['monitor', '舞台大屏'],
  ['audience', '观众与荧光棒'],
] as const

function colorHex(rgb: [number, number, number]) {
  return '#' + rgb.map(value => Math.round(value * 255).toString(16).padStart(2, '0')).join('')
}

export function NativeLightingSettingsPanel({ state, command }: {
  state: NativeLightingState
  command: ForkCommand
}) {
  const [edits, setEdits] = useState<Partial<NativeLightingSettings>>({})
  const [saving, setSaving] = useState(false)
  const settings = { ...state.settings, ...edits }
  const patch = (value: Partial<NativeLightingSettings>) => setEdits(previous => ({ ...previous, ...value }))
  const custom = settings.palette === state.palettes.length - 1
  const nativeTemplate = settings.mode === 4
  const automaticBeat = settings.mode === 5
  const song = state.songs.find(item => item.key === settings.song_key)
  const save = async () => {
    setSaving(true)
    try {
      if (await command('stage.nativeLighting', { settings })) setEdits({})
    } finally {
      setSaving(false)
    }
  }
  return (
    <CollapsiblePropertySection title="摄影灯光与演出模板" summary={modes[settings.mode]}>
      <PropertyRow label="灯光模式">
        <select className={selectStyle} aria-label="灯光模式" value={settings.mode}
          onChange={event => patch({ mode: Number(event.currentTarget.value) })}>
          {modes.map((label, index) => <option key={label} value={index}>{label}</option>)}
        </select>
      </PropertyRow>
      {settings.mode !== 0 && !nativeTemplate && <>
        <PropertyRow label="调色板">
          <select className={selectStyle} aria-label="调色板" value={settings.palette}
            onChange={event => patch({ palette: Number(event.currentTarget.value) })}>
            {state.palettes.map((label, index) => <option key={label} value={index}>{label}</option>)}
          </select>
        </PropertyRow>
        {custom && <PropertyRow label="自定义颜色">
          <select className={selectStyle} aria-label="颜色数量" value={settings.custom_count}
            onChange={event => patch({ custom_count: Number(event.currentTarget.value) })}>
            {[2, 3, 4].map(count => <option key={count} value={count}>{count}</option>)}
          </select>
          {settings.custom_colors.slice(0, settings.custom_count).map((color, index) =>
            <input key={index} type="color" aria-label={`自定义颜色 ${index + 1}`} value={colorHex(color)}
              onChange={event => {
                const hex = event.currentTarget.value
                const rgb: [number, number, number] = [1, 3, 5].map(i =>
                  parseInt(hex.slice(i, i + 2), 16) / 255) as [number, number, number]
                patch({ custom_colors: settings.custom_colors.map((item, slot) => slot === index ? rgb : item) })
              }} />)}
        </PropertyRow>}
        <PropertyRow label="灯光强度">
          <NumberField ariaLabel="灯光强度" value={settings.strength} min={0} max={3} step={0.05}
            onCommit={strength => patch({ strength })} />
        </PropertyRow>
        {settings.mode !== 1 && <PropertyRow label="灯光速度">
          <NumberField ariaLabel="灯光速度" value={settings.speed} min={0.1} max={3} step={0.05}
            onCommit={speed => patch({ speed })} />
        </PropertyRow>}
        {!automaticBeat && settings.mode !== 1 && <PropertyRow label="手动 BPM">
          <NumberField ariaLabel="手动 BPM" value={settings.bpm} min={30} max={240} step={1}
            onCommit={bpm => patch({ bpm })} />
        </PropertyRow>}
      </>}
      {nativeTemplate && <>
        <PropertyRow label="原生灯光模板" description={song?.stage ?? state.catalogNotice}>
          <select className={selectStyle} aria-label="原生灯光模板" value={settings.song_key}
            onChange={event => patch({ song_key: event.currentTarget.value })}>
            <option value="">自动匹配当前舞台</option>
            {settings.song_key && !song && <option value={settings.song_key}>已保存模板未就绪</option>}
            {state.songs.map(item => <option key={item.key} value={item.key}>{item.title}</option>)}
          </select>
        </PropertyRow>
        <PropertyRow label="灯光拍点偏移">
          <NumberField ariaLabel="灯光拍点偏移" value={settings.native_offset} min={-120} max={120}
            step={0.05} unit="s" onCommit={native_offset => patch({ native_offset })} />
        </PropertyRow>
        {layers.map(([field, label]) => <PropertyRow key={field} label={label}>
          <Checkbox aria-label={label} checked={settings[field]} onCheckedChange={enabled => patch({ [field]: enabled === true })} />
        </PropertyRow>)}
      </>}
      {(nativeTemplate || automaticBeat) && <PropertyRow label="曲库节拍">
        <span>{state.tempo.analyzing ? '正在分析…' : state.tempo.bpm > 0
          ? `${state.tempo.bpm.toFixed(2)} BPM · ${state.tempo.source}` : state.tempo.notice || '等待曲目'}</span>
      </PropertyRow>}
      <div className="flex flex-wrap items-center gap-2 px-3.5 py-2.5">
        <Button size="sm" disabled={saving || Object.keys(edits).length === 0} onClick={() => void save()}>保存灯光</Button>
        {nativeTemplate && <>
          <Button size="sm" variant="outline" onClick={() => void command('stage.nativeLighting.refresh')}>刷新模板</Button>
          <Button size="sm" variant="outline" onClick={() => void command('stage.nativeLighting.retry')}>重试原生灯光</Button>
        </>}
        {state.notice && <span role="status" className="text-xs text-muted-foreground">{state.notice}</span>}
      </div>
    </CollapsiblePropertySection>
  )
}
