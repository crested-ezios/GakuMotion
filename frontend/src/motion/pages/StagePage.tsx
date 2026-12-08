import { NumberField } from '../components/NumberField'
import { ForkPropNodes } from '../components/ForkExtensions'
import { NativeLightingSettingsPanel } from '../components/NativeLightingSettingsPanel'
import type { ForkCommand } from '../components/ForkWorkspace'
import type { ForkState } from '../protocol'
import * as React from 'react'
import {
  RiPaletteFill,
  RiRefreshFill,
  RiSearchFill,
} from '@remixicon/react'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Checkbox } from '@/components/ui/checkbox'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { cn } from '@/lib/utils'
import { localizeStageSceneName, localizeStageStatusNotice, t, type I18nKey } from '../i18n'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { CollapsiblePropertySection, PropertyRow, PropertySection } from '../components/PropertyGroup'
import { PendingBadge } from '../components/Unsupported'

const COLOR_PRESETS: Array<{ labelKey: I18nKey; rgb: [number, number, number] }> = [
  { labelKey: 'stage.color.white', rgb: [1, 1, 1] },
  { labelKey: 'stage.color.gray', rgb: [0.5, 0.5, 0.5] },
  { labelKey: 'stage.color.black', rgb: [0, 0, 0] },
  { labelKey: 'stage.color.green', rgb: [0, 1, 0] },
  { labelKey: 'stage.color.blue', rgb: [0, 0.35, 0.85] },
]

function rgbToHex(rgb: [number, number, number]): string {
  return `#${rgb.map((channel) => Math.round(Math.min(Math.max(channel, 0), 1) * 255).toString(16).padStart(2, '0')).join('')}`
}

function hexToRgb(hex: string): [number, number, number] {
  const value = hex.replace('#', '')
  return [0, 2, 4].map((offset) => parseInt(value.slice(offset, offset + 2), 16) / 255) as [number, number, number]
}

export function StagePage({ fork, forkCommand }: { fork?: ForkState | null; forkCommand?: ForkCommand } = {}) {
  const lang = useMotionLanguage()
  const stage = useMotionStore((state) => state.stage)
  const rawNodes = useMotionStore((state) => state.stageNodes)
  const safeNodes = Array.isArray(rawNodes) ? rawNodes : []
  const supported = useMotionStore((state) => state.capabilities.includes('stage.set'))
  const scanSupported = useMotionStore((state) => state.capabilities.includes('stage.scan'))
  const [scanning, setScanning] = React.useState(false)
  const [nodeFilter, setNodeFilter] = React.useState('')

  const photographyLighting = fork?.photographyLighting === true
  const lightingFollowsStage = photographyLighting && fork?.photographyLightingFollowsStage
  const lightingAvailable = photographyLighting ? fork?.photographyLightingAvailable && !lightingFollowsStage : fork?.active
  const fixedLighting = photographyLighting ? fork?.photographyFixedActorLighting && !lightingFollowsStage : fork?.fixedActorLighting
  const lightingAction = (action: string) => (photographyLighting ? 'photography.' : 'live.') + action
  const lightingStyle = fork?.actorLightingStyle
  const lightingStrengths = fork?.actorLightingStrengths
  const settings = stage.settings
  const sceneBgEnabled = !settings.hideBackground
  const customNodeActive = settings.customNodeControl
  const disabled = !supported

  const triggerScan = React.useCallback(async () => {
    if (!scanSupported || scanning) return
    setScanning(true)
    try {
      await motionStore.scanStageNodes()
    } finally {
      setScanning(false)
    }
  }, [scanSupported, scanning])

  const filteredNodes = React.useMemo(() => {
    const needle = nodeFilter.trim().toLowerCase()
    if (!needle) return safeNodes
    return safeNodes.filter(
      (node) => node.displayName.toLowerCase().includes(needle) || node.name.toLowerCase().includes(needle),
    )
  }, [safeNodes, nodeFilter])

  return (
    <div className="mx-auto max-w-5xl space-y-4" data-testid="stage-page">
      <h1 className="text-title font-semibold tracking-tight text-foreground">{t(lang, 'stage.title')}</h1>

      {/* Stage Context Overview */}
      <PropertySection title={t(lang, 'stage.overviewTitle')}>
        <PropertyRow label={t(lang, 'stage.currentScene')}>
          <span className="rounded-[4px] border border-border bg-muted/60 px-2 py-0.5 text-xs text-foreground">
            {stage.sceneName ? localizeStageSceneName(lang, stage.sceneName) : t(lang, 'stage.defaultScene')}
          </span>
        </PropertyRow>
        <PropertyRow label={t(lang, 'stage.renderMode')}>
          <Badge variant={settings.lightingEffectsEnabled ? 'success' : 'muted'} className="rounded-[4px]">
            {settings.lightingEffectsEnabled ? t(lang, 'stage.lightingOn') : t(lang, 'stage.lightingOff')}
          </Badge>
          <Badge variant={sceneBgEnabled ? 'outline' : 'warning'} className="rounded-[4px]">
            {sceneBgEnabled ? t(lang, 'stage.bgNative') : t(lang, 'stage.bgSolid')}
          </Badge>
        </PropertyRow>
        {(stage.statusNotice || settings.loadReplacementKey !== '') && (
          <div className="space-y-1.5 px-3.5 py-2.5 text-xs">
            {stage.statusNotice && (
              <p className={cn(/失败|错误|failed|error/i.test(stage.statusNotice) ? 'text-destructive' : 'text-muted-foreground')}>
                {t(lang, 'stage.statusPrefix')}{localizeStageStatusNotice(lang, stage.statusNotice)}
              </p>
            )}
            {settings.loadReplacementKey !== '' && (
              <p className="rounded border border-warning/35 bg-warning/10 px-2.5 py-1.5 text-warning">
                {t(lang, 'stage.replacementNotice')}
              </p>
            )}
          </div>
        )}
      </PropertySection>

      {fork?.nativeLighting && forkCommand && <NativeLightingSettingsPanel key={fork.session} state={fork.nativeLighting} command={forkCommand} />}
      {fork && forkCommand && <ForkPropNodes state={fork} command={forkCommand} />}

      {/* Stage Visual Controls */}
      <PropertySection
        title={t(lang, 'stage.visualTitle')}
        badge={!supported ? <PendingBadge /> : undefined}
      >
        {fork && forkCommand && fork.livePostEffects && (
          <>
            <PropertyRow label="镜头光晕（Paraffin）" htmlFor="stage-live-paraffin"
              description={fork.active && !fork.livePostEffects.paraffinAvailable ? '当前光晕接口不可用' : undefined}>
              <Checkbox id="stage-live-paraffin" checked={fork.livePostEffects.paraffinEnabled}
                disabled={!fork.active || !fork.livePostEffects.paraffinAvailable}
                onCheckedChange={(checked) => void forkCommand('live.paraffin', { value: checked === true })} />
            </PropertyRow>
            <PropertyRow label="关闭 Live 景深" htmlFor="stage-live-depth-of-field"
              description={fork.livePostEffects.depthOfFieldUnavailable ? '当前景深接口不可用'
                : fork.livePostEffects.manualDepthOfField ? '当前 Live 使用手动设置' : '自动：VMD 运镜时关闭'}>
              {fork.livePostEffects.manualDepthOfField && (
                <Button size="sm" variant="outline" disabled={!fork.active}
                  onClick={() => void forkCommand('live.depthOfFieldAuto')}>恢复自动</Button>
              )}
              <Checkbox id="stage-live-depth-of-field" checked={fork.livePostEffects.disableDepthOfField}
                disabled={!fork.active}
                onCheckedChange={(checked) => void forkCommand('live.depthOfField', { value: checked === true })} />
            </PropertyRow>
          </>
        )}

        {fork && forkCommand && fixedLighting !== undefined && (
          <>
            <div className="flex items-center justify-between gap-3 px-3.5 py-2.5">
              <div className="space-y-0.5">
                <Label htmlFor="stage-fixed-actor-lighting" className="text-[13px] font-medium">{photographyLighting ? "角色固定打光（单独高光）" : "角色固定打光"}</Label>
                <span className="block text-xs text-muted-foreground">
                  {lightingFollowsStage ? '跟随舞台调光已开启' : fork.fixedActorLightingNotice || (lightingAvailable
                    ? '为角色应用统一的主光、补光与轮廓光'
                    : photographyLighting ? '当前摄影暂不可调整角色打光' : '接管 Live 后可开启')}
                </span>
              </div>
              <Checkbox
                id="stage-fixed-actor-lighting"
                checked={Boolean(fixedLighting)}
                disabled={!lightingAvailable}
                onCheckedChange={(checked) => void forkCommand(lightingAction('fixedActorLighting'), { value: checked === true })}
              />
            </div>
            {lightingAvailable && fixedLighting && lightingStrengths && (
              <div className="flex flex-wrap items-center gap-3 px-3.5 pb-2.5">
                {([{ channel: 'key', label: '主光', max: 100 },
                  { channel: 'fill', label: '暗部补光', max: 25 },
                  { channel: 'rim', label: '轮廓光', max: 25 }] as const).map(({ channel, label, max }) => (
                  <NumberField
                    key={channel}
                    label={label}
                    ariaLabel={label}
                    unit="%"
                    min={0}
                    max={Math.max(max, (fork.actorLightingLimits?.[channel] ?? 0) * 100)}
                    step={0.5}
                    decimals={1}
                    value={lightingStrengths[channel] * 100}
                    onChange={(value) => void forkCommand(lightingAction('actorLightingStrength'), { channel, value: value / 100 }, true)}
                    onCommit={(value) => void forkCommand(lightingAction('actorLightingStrength'), { channel, value: value / 100 })}
                  />
                ))}
              </div>
            )}
            {(fork.actorLightingLimits || (lightingAvailable && fixedLighting && lightingStrengths)) && (
              <div className="flex flex-wrap items-center gap-2 px-3.5 pb-2.5">
                {fork.actorLightingLimits && (
                  <Button size="sm" variant="outline" disabled={!lightingAvailable}
                    onClick={() => void forkCommand(lightingAction('actorLightingSample'))}>
                    读取并应用主角色打光
                  </Button>
                )}
                {lightingAvailable && fixedLighting && lightingStrengths && (
                  <Button size="sm" variant="outline" onClick={() => void forkCommand(lightingAction('actorLightingReset'))}>
                    恢复默认打光
                  </Button>
                )}
              </div>
            )}
            {lightingAvailable && fixedLighting && lightingStyle && (
              <CollapsiblePropertySection title={lightingStyle.keyAngle ? "颜色、打光方向与原场光照混合" : "颜色与原场光照混合"} className="mx-3.5 mb-2.5">
                <div className="flex flex-wrap items-center gap-4">
                  {([{ channel: 'key', label: '主光颜色' },
                    { channel: 'fill', label: '暗部补光颜色' },
                    { channel: 'rim', label: '轮廓光颜色' }] as const).map(({ channel, label }) => {
                    const color = lightingStyle[channel]
                    return <label key={channel} className="flex items-center gap-2 text-xs text-muted-foreground">
                      {label}
                      <input type="color" className="h-7 w-10 cursor-pointer rounded border bg-background"
                        value={rgbToHex([color.x, color.y, color.z])}
                        onChange={event => {
                          const [x, y, z] = hexToRgb(event.currentTarget.value)
                          void forkCommand(lightingAction('actorLightingColor'), { channel, value: { x, y, z } })
                        }} />
                    </label>
                  })}
                  <NumberField label="固定打光占比" ariaLabel="固定打光占比" unit="%"
                    min={0} max={100} step={1} decimals={0} value={lightingStyle.weight * 100}
                    onChange={value => void forkCommand(lightingAction('actorLightingWeight'), { value: value / 100 }, true)}
                    onCommit={value => void forkCommand(lightingAction('actorLightingWeight'), { value: value / 100 })} />
                </div>
                {([{ channel: 'key', label: '主光方向', angle: lightingStyle.keyAngle },
                  { channel: 'rim', label: '轮廓光方向', angle: lightingStyle.rimAngle }] as const)
                  .map(({ channel, label, angle }) => angle && (
                    <div key={channel} className="mt-2 flex flex-wrap items-center gap-3">
                      <span className="text-xs text-muted-foreground">{label}</span>
                      {([{ axis: 'x', axisLabel: '水平' }, { axis: 'y', axisLabel: '垂直' }] as const)
                        .map(({ axis, axisLabel }) => (
                          <NumberField key={axis} label={axisLabel} ariaLabel={label + axisLabel} unit="°"
                            min={-180} max={180} step={1} decimals={1} value={angle[axis]}
                            onChange={value => void forkCommand(lightingAction('actorLightingDirection'), { channel, axis, value }, true)}
                            onCommit={value => void forkCommand(lightingAction('actorLightingDirection'), { channel, axis, value })} />
                        ))}
                    </div>
                  ))}
                <p className="mt-2 text-xs text-muted-foreground">0% 使用原场角色光照，100% 使用固定打光。</p>
              </CollapsiblePropertySection>
            )}
          </>
        )}

        {customNodeActive && (
          <div className="bg-warning/10 px-3.5 py-2 text-xs text-warning">
            {t(lang, 'stage.customNodeLocked')}
          </div>
        )}

        <div
          className="flex items-center justify-between gap-3 px-3.5 py-2.5"
          title={t(lang, 'stage.lightingTooltip')}
        >
          <Label htmlFor="stage-lighting" className="cursor-pointer text-sm font-medium">
            {t(lang, 'stage.lightingLabel')}
          </Label>
          <Checkbox
            id="stage-lighting"
            checked={settings.lightingEffectsEnabled}
            disabled={disabled || customNodeActive}
            onCheckedChange={(checked) => motionStore.patchStage({ lightingEffectsEnabled: checked === true })}
          />
        </div>

        <div
          className="flex items-center justify-between gap-3 px-3.5 py-2.5"
          title={t(lang, 'stage.bgTooltip')}
        >
          <Label htmlFor="stage-background" className="cursor-pointer text-sm font-medium">
            {t(lang, 'stage.bgLabel')}
          </Label>
          <Checkbox
            id="stage-background"
            checked={sceneBgEnabled}
            disabled={disabled || customNodeActive}
            onCheckedChange={(checked) => {
              const hide = checked !== true
              motionStore.patchStage({
                hideBackground: hide,
                greenScreenActive: hide,
                overrideCameraClear: hide,
              })
            }}
          />
        </div>

        <div className="flex flex-wrap items-center justify-between gap-3 px-3.5 py-2.5">
          <div className="flex items-center gap-2">
            <RiPaletteFill className="size-3.5 text-primary" />
            <span className="text-sm font-medium">{t(lang, 'stage.bgColor')}</span>
          </div>
          <div className="flex flex-wrap items-center gap-2">
            <input
              type="color"
              aria-label={t(lang, 'stage.bgColor')}
              className="h-7 w-10 cursor-pointer rounded border border-input bg-card disabled:cursor-not-allowed disabled:opacity-50"
              value={rgbToHex([settings.greenScreenColor[0], settings.greenScreenColor[1], settings.greenScreenColor[2]])}
              disabled={disabled || customNodeActive || sceneBgEnabled}
              onChange={(event) => {
                const rgb = hexToRgb(event.target.value)
                motionStore.patchStage({ greenScreenColor: [rgb[0], rgb[1], rgb[2], 1] })
              }}
            />
            <div className="flex flex-wrap items-center gap-1">
              <span className="mr-0.5 text-xs text-muted-foreground">{t(lang, 'stage.presetsPrefix')}</span>
              {COLOR_PRESETS.map((preset) => {
                const label = t(lang, preset.labelKey)
                return (
                  <button
                    key={preset.labelKey}
                    type="button"
                    title={`${label} (${preset.rgb.join(', ')})`}
                    aria-label={t(lang, 'stage.presetAria', { label })}
                    className="flex items-center gap-1.5 rounded-[4px] border border-border bg-background/70 px-2 py-1 text-xs transition-colors hover:border-primary/50 disabled:cursor-not-allowed disabled:opacity-50"
                    disabled={disabled || customNodeActive || sceneBgEnabled}
                    onClick={() =>
                      motionStore.patchStage({ greenScreenColor: [preset.rgb[0], preset.rgb[1], preset.rgb[2], 1] })
                    }
                  >
                    <span className="size-3 rounded-[2px] border border-border" style={{ backgroundColor: rgbToHex(preset.rgb) }} />
                    <span>{label}</span>
                  </button>
                )
              })}
            </div>
          </div>
        </div>
      </PropertySection>

      {/* Advanced Scene Nodes */}
      <CollapsiblePropertySection
        title={t(lang, 'stage.advancedNodesTitle')}
        badge={!supported ? <PendingBadge /> : undefined}
        summary={safeNodes.length > 0 ? t(lang, 'stage.nodesScanned', { count: safeNodes.length }) : t(lang, 'stage.nodesUnscanned')}
      >
        <div className="space-y-3">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <div className="flex items-center gap-2">
              <Checkbox
                id="stage-custom-nodes"
                checked={settings.customNodeControl}
                disabled={disabled}
                onCheckedChange={(checked) => {
                  const enabled = checked === true
                  motionStore.patchStage({ customNodeControl: enabled })
                  if (enabled && safeNodes.length === 0 && scanSupported) void triggerScan()
                }}
              />
              <Label htmlFor="stage-custom-nodes">{t(lang, 'stage.customNodes')}</Label>
            </div>

            {settings.customNodeControl && (
              <div className="flex flex-wrap items-center gap-2">
                <div className="relative">
                  <RiSearchFill className="pointer-events-none absolute left-2 top-1/2 size-3.5 -translate-y-1/2 text-muted-foreground" />
                  <Input
                    className="h-7 w-44 pl-7 text-xs"
                    placeholder={t(lang, 'stage.filterNodesPlaceholder')}
                    aria-label={t(lang, 'stage.filterNodesAria')}
                    value={nodeFilter}
                    onChange={(event) => setNodeFilter(event.target.value)}
                  />
                </div>
                <Button
                  variant="outline"
                  size="sm"
                  className="h-7 text-xs"
                  disabled={!scanSupported || scanning}
                  onClick={() => void triggerScan()}
                >
                  <RiRefreshFill className={cn('size-3.5', scanning && 'animate-spin')} />
                  {scanning ? t(lang, 'stage.scanning') : t(lang, 'stage.scanNodes')}
                </Button>
                {!scanSupported && <PendingBadge />}
              </div>
            )}
          </div>

          {settings.customNodeControl && (
            <>
              <p className="text-xs text-warning">{t(lang, 'stage.customNodesWarn')}</p>
              <div className="max-h-72 divide-y divide-border/40 overflow-y-auto rounded-md border bg-background/60 p-1.5" data-testid="stage-node-tree">
                {filteredNodes.length === 0 ? (
                  <p className="py-4 text-center text-xs text-muted-foreground">{t(lang, 'stage.noNodes')}</p>
                ) : (
                  filteredNodes.map((node) => {
                    const parentInactive = safeNodes.some(
                      (candidate) => candidate.index === node.parentIndex && !candidate.currentlyActive,
                    )
                    return (
                      <div
                        key={node.index}
                        className="flex items-center gap-2 rounded px-2 py-1 hover:bg-accent/45"
                        style={{ paddingLeft: `${8 + node.depth * 14}px` }}
                      >
                        <Checkbox
                          checked={node.currentlyActive}
                          disabled={node.isColliderLocked || parentInactive || !scanSupported}
                          onCheckedChange={(checked) => void motionStore.toggleStageNode(node.index, checked === true)}
                        />
                        <span className="text-xs text-foreground">{node.displayName}</span>
                        {node.isLightingRoot && <Badge variant="secondary" className="rounded-[4px]">{t(lang, 'stage.nodeLighting')}</Badge>}
                        {node.isIdentifiedBackground && <Badge variant="secondary" className="rounded-[4px]">{t(lang, 'stage.nodeBg')}</Badge>}
                        {node.isColliderLocked && <Badge variant="outline" className="rounded-[4px]">{t(lang, 'stage.nodeLocked')}</Badge>}
                      </div>
                    )
                  })
                )}
              </div>
            </>
          )}
        </div>
      </CollapsiblePropertySection>
    </div>
  )
}
