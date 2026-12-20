import { PerformanceControls } from '../components/PerformanceControls'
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

// Match short names. Full paths also contain ancestor names.
const STAGE_NODE_FUNCTIONS = new Map<string, readonly I18nKey[]>([
  ['bloom', ['stage.function.bloom']],
  ['bloom&tonemapping', ['stage.function.bloom', 'stage.function.toneMapping']],
  ['directionallight', ['stage.function.directionalLight']],
  ['postprocessvolume', ['stage.function.postProcessing']],
  ['stagebackdropled', ['stage.nodeBg']],
  ['stagetrussframe', ['stage.function.truss']],
])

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

export function StagePage() {
  const lang = useMotionLanguage()
  const stage = useMotionStore((state) => state.stage)
  const rawNodes = useMotionStore((state) => state.stageNodes)
  const safeNodes = Array.isArray(rawNodes) ? rawNodes : []
  const supported = useMotionStore((state) => state.capabilities.includes('stage.set'))
  const hasEffects = useMotionStore(s => s.capabilities.includes('performance.get') && s.capabilities.includes('performance.control'))
  const scanSupported = useMotionStore((state) => state.capabilities.includes('stage.scan'))
  const [scanning, setScanning] = React.useState(false)
  const [nodeFilter, setNodeFilter] = React.useState('')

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
    return safeNodes.filter((node) => {
      const displayName = node.displayName.toLowerCase()
      if (displayName.includes(needle) || node.name.toLowerCase().includes(needle)) return true
      const identity = displayName.replace(/[\s_-]+/g, '')
      return STAGE_NODE_FUNCTIONS.get(identity)?.some((key) => t(lang, key).toLowerCase().includes(needle))
    })
  }, [safeNodes, nodeFilter, lang])

  return (
    <div className="mx-auto max-w-5xl space-y-4" data-gm-group="stage" data-testid="stage-page">
      <h1 className="text-title font-semibold tracking-tight text-foreground">{t(lang, 'stage.title')}</h1>

      {/* Stage Context Overview */}
      <PropertySection moduleId="scene" title={t(lang, 'stage.overviewTitle')}>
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

      {hasEffects && <PerformanceControls stageOnly />}

      {/* Stage Visual Controls */}
      <PropertySection moduleId="visual"
        title={t(lang, 'stage.visualTitle')}
        badge={!supported ? <PendingBadge /> : undefined}
      >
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
      <PropertySection moduleId="nodes" title={t(lang, 'stage.advancedNodesTitle')}
        badge={!supported ? <PendingBadge /> : undefined} divided={false} bodyClassName="p-3">
        <CollapsiblePropertySection title={t(lang, 'stage.nodeManagement')} defaultOpen={false}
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
      </PropertySection>
    </div>
  )
}
