import * as React from 'react'
import {
  RiCompass3Fill,
  RiEyeFill,
  RiFilmFill,
  RiFlaskFill,
  RiFolderOpenFill,
  RiLandscapeFill,
  RiPaletteFill,
  RiPauseFill,
  RiPlayFill,
  RiRestartFill,
  RiRulerFill,
  RiSunFill,
  RiTimeFill,
  RiUploadCloud2Fill,
} from '@remixicon/react'
import { Alert, AlertDescription } from '@/components/ui/alert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Checkbox } from '@/components/ui/checkbox'
import { Label } from '@/components/ui/label'
import {
  Select,
  SelectContent,
  SelectGroup,
  SelectItem,
  SelectLabel,
  SelectSeparator,
  SelectTrigger,
  SelectValue,
} from '@/components/ui/select'
import { getMotionBridge } from '../bridge'
import { type ForkState } from '../protocol'
import { useMotionStore } from '../store'
import { CollapsiblePropertySection, PropertyRow, PropertySection } from '../components/PropertyGroup'
import { StagePropTimeline } from '../components/StagePropTimeline'
import type { ForkCommand } from '../components/ForkWorkspace'

interface ExternalStagePreset {
  id: string
  name: string
  subtitle: string
  description: string
  source: 'builtin' | 'imported'
  fileName?: string
}

const STAGE_PRESETS: ReadonlyArray<ExternalStagePreset> = [
  {
    id: 'meni-shuki-rush',
    name: 'Meni Shuki Rush',
    subtitle: '摄影独立场景（已编译内置）',
    description: '开启后在摄影中加载该独立场景，关闭时自动恢复原生背景。',
    source: 'builtin',
    fileName: 'meni-shuki-rush-scene.bundle',
  },
]

interface GradePreset {
  id: string
  label: string
  hex: string
}

const GRADE_PRESETS: ReadonlyArray<GradePreset> = [
  { id: 'pink', label: '粉色调色', hex: '#f7b7d2' },
  { id: 'warm', label: '暖阳金橙', hex: '#ffd3a8' },
  { id: 'cool', label: '星空冷蓝', hex: '#a8c7ff' },
  { id: 'violet', label: '梦幻紫韵', hex: '#d8b8ff' },
  { id: 'mint', label: '清爽青绿', hex: '#b8f2e6' },
  { id: 'neutral', label: '自然中性', hex: '#ffffff' },
]

export function ExternalStagePage({
  fork,
  command,
}: {
  fork: ForkState | null
  command: ForkCommand
}) {
  const [strengthNotice, setStrengthNotice] = React.useState('')
  const [savingStrengths, setSavingStrengths] = React.useState(false)
  const [importNotice, setImportNotice] = React.useState('')
  const [importing, setImporting] = React.useState(false)
  const presets: ExternalStagePreset[] = [
    ...STAGE_PRESETS,
    ...(fork?.externalStagePackages ?? []).map((fileName): ExternalStagePreset => ({
      id: fileName,
      name: fileName.replace(/\.(bundle|unity3d)$/i, ''),
      subtitle: fileName,
      description: '在摄影中加载独立舞台，关闭后恢复原生背景。',
      source: 'imported',
      fileName,
    })),
  ]
  const selectedSceneId = fork?.externalStageSelection || STAGE_PRESETS[0].id
  const selectedPreset = presets.find((item) => item.id === selectedSceneId) ?? presets[0]
  const isMeni = selectedPreset.source === 'builtin'
  const gradeEnabled = fork?.externalStageGrade ?? true
  const gradeHex = '#' + (fork?.externalStageGradeColor ?? 0xf7b7d2).toString(16).padStart(6, '0')
  const gradeStrength = Math.round((fork?.externalStageGradeStrength ?? 1) * 100)
  const actorAmbient = fork?.externalStageActorAmbient ?? true
  const actorAmbientStrength = Math.round((fork?.externalStageActorAmbientStrength ?? 1) * 100)
  const applyGradeColor = (hex: string) =>
    void command('externalStage.gradeColor', { value: Number.parseInt(hex.slice(1), 16) })

  const updateStrengths = async (action: 'externalStage.saveStrengths' | 'externalStage.resetStrengths', target: 'grade' | 'ambient') => {
    setSavingStrengths(true)
    setStrengthNotice('')
    try {
      if (await command(action, { target }) === false) return
      setStrengthNotice(action === 'externalStage.saveStrengths' ? '强度已保存' : '已恢复为 100%，点击保存后记住')
    } finally {
      setSavingStrengths(false)
    }
  }

  const strengthButtons = (target: 'grade' | 'ambient', label: string) => (
    <div className="flex w-32 shrink-0 items-center justify-end gap-2">
      <Button type="button" size="sm" variant="outline" disabled={!fork || savingStrengths}
        aria-label={`重置${label}`} onClick={() => void updateStrengths('externalStage.resetStrengths', target)}>重置</Button>
      <Button type="button" size="sm" disabled={!fork || savingStrengths}
        aria-label={`保存${label}`} onClick={() => void updateStrengths('externalStage.saveStrengths', target)}>保存</Button>
    </div>
  )

  const handleImport = async () => {
    const bridge = getMotionBridge()
    if (!bridge || importing) return
    setImporting(true)
    setImportNotice('')
    try {
      const { dialogId } = await bridge.request('dialog.pickFile', { kind: 6, multiple: false })
      for (;;) {
        const result = await bridge.request('dialog.poll', { dialogId })
        if (result.state === 'pending') {
          await new Promise((resolve) => window.setTimeout(resolve, 200))
          continue
        }
        if (result.state === 'accepted' && result.paths[0]) {
          if (await command('externalStage.importBundle', { value: result.paths[0] }) === true)
            setImportNotice('已复制并选中舞台包。启用外部舞台后会尝试加载。')
        } else if (result.state === 'failed') {
          setImportNotice(result.notice || '无法选择舞台包')
        }
        break
      }
    } catch (error) {
      setImportNotice(error instanceof Error ? error.message : '无法导入舞台包')
    } finally {
      setImporting(false)
    }
  }

  const player = useMotionStore((state) => state.player)
  const scrub = useMotionStore((state) => state.scrub)
  const playerTime = scrub.active || scrub.pending ? scrub.value : player.time

  const enabled = fork?.externalStageEnabled ?? false
  const status = fork?.externalStageStatus ?? 0
  const loaded = status === 1
  const failed = status === -1
  const follow = fork?.externalStageFollow ?? false
  const playing = fork?.externalStagePlaying ?? false
  const time = follow ? playerTime : (fork?.externalStageTime ?? 0)
  const duration = fork?.externalStageDuration ?? 0
  const shadowSize = fork?.externalStageShadowSize ?? 1

  const hasTimeline = isMeni && duration > 0
  const hasVisualDetails =
    fork?.externalStageContactShadows !== undefined ||
    fork?.externalStageGroundOverlay !== undefined ||
    fork?.externalStageShadowSize !== undefined
  const hasVisibilityAxis =
    fork?.externalStageVisibilityFirst !== undefined ||
    fork?.externalStageVisibilitySecond !== undefined
  const hasPropTimeline = Array.isArray(fork?.externalStageCues)
  const propCueCount = fork?.externalStageCues?.length ?? 0

  const hasMeasurementOrLocate =
    fork?.externalStageLocateResult === 1 ||
    fork?.externalStageLocateResult === -1 ||
    (fork?.externalStageActorHeight ?? 0) > 0 ||
    fork?.externalStageActorHeight === -1

  return (
    <div className="mx-auto max-w-5xl space-y-4" data-testid="external-stage-page">
      {/* Scene Selection & Master Toggle */}
      <PropertySection
        title={
          <span className="inline-flex items-center gap-1.5">
            <RiLandscapeFill className="size-3.5 text-primary" />
            <span>外部舞台</span>
          </span>
        }
        description={selectedPreset.description}
        badge={
          failed ? (
            <Badge variant="destructive" className="rounded-[4px]">
              载入失败
            </Badge>
          ) : loaded ? (
            <Badge variant="success" className="rounded-[4px]" role="status">
              独立舞台已载入
            </Badge>
          ) : (
            <Badge variant="muted" className="rounded-[4px]">
              {enabled ? '等待摄影场景' : '未启用'}
            </Badge>
          )
        }
      >
        <PropertyRow
          label="选择场景预设"
          htmlFor="ext-stage-scene-select"
          description={selectedPreset.subtitle}
        >
          <div className="flex flex-wrap items-center gap-2">
            <Select value={selectedSceneId} onValueChange={(id) => void command('externalStage.select', { value: id === STAGE_PRESETS[0].id ? '' : id })}>
              <SelectTrigger
                id="ext-stage-scene-select"
                aria-label="选择场景预设"
                className="h-8 w-56 text-xs"
              >
                <SelectValue />
              </SelectTrigger>
              <SelectContent align="end" className="min-w-[260px]">
                <SelectGroup>
                  <SelectLabel className="text-[11px] font-medium text-muted-foreground">
                    内置场景
                  </SelectLabel>
                  {presets
                    .filter((preset) => preset.source === 'builtin')
                    .map((preset) => (
                      <SelectItem key={preset.id} value={preset.id} className="py-1.5">
                        <div className="flex items-center gap-2">
                          <span className="font-medium text-foreground">{preset.name}</span>
                          <span className="rounded bg-primary/15 px-1.5 py-0.5 text-[10px] text-primary">
                            内置
                          </span>
                        </div>
                      </SelectItem>
                    ))}
                </SelectGroup>

                {presets.some((preset) => preset.source === 'imported') && (
                  <>
                    <SelectSeparator />
                    <SelectGroup>
                      <SelectLabel className="text-[11px] font-medium text-muted-foreground">
                        已导入场景（{presets.filter((preset) => preset.source === 'imported').length}）
                      </SelectLabel>
                      {presets
                        .filter((preset) => preset.source === 'imported')
                        .map((preset) => (
                          <SelectItem key={preset.id} value={preset.id} className="py-1.5">
                            <div className="flex flex-col gap-0.5">
                              <div className="flex items-center gap-2">
                                <span className="font-medium text-foreground">{preset.name}</span>
                                <span className="rounded bg-muted px-1.5 py-0.5 text-[10px] text-muted-foreground">
                                  已导入
                                </span>
                              </div>
                              {preset.fileName && (
                                <span className="font-mono text-[10px] text-muted-foreground">
                                  {preset.fileName}
                                </span>
                              )}
                            </div>
                          </SelectItem>
                        ))}
                    </SelectGroup>
                  </>
                )}
              </SelectContent>
            </Select>
            <Button
              size="sm"
              variant="outline"
              type="button"
              disabled={!fork}
              onClick={() => void command('externalStage.openFolder')}
            >
              <RiFolderOpenFill className="size-3.5" />
              打开目录
            </Button>
            <Button
              size="sm"
              variant="outline"
              type="button"
              disabled={!fork || importing}
              onClick={() => void handleImport()}
            >
              <RiUploadCloud2Fill className="size-3.5" />
              导入舞台包
            </Button>
          </div>
        </PropertyRow>

        {importNotice && (
          <div className="px-3.5 py-2 text-xs text-muted-foreground">
            {importNotice}
          </div>
        )}

        <PropertyRow
          label="启用外部舞台"
          htmlFor="ext-stage-enable"
          description={`启用后加载「${selectedPreset.name}」并接管摄影背景`}
        >
          <Checkbox
            id="ext-stage-enable"
            disabled={!fork || !selectedSceneId}
            checked={enabled}
            onCheckedChange={(checked) => void command('externalStage.enable', { value: checked === true })}
          />
        </PropertyRow>

        {selectedSceneId && (
          <>
            <div className="space-y-2.5 px-3.5 py-2.5">
              <div className="flex items-center justify-between gap-3">
                <div className="space-y-0.5">
                  <Label htmlFor="ext-stage-grade" className="inline-flex cursor-pointer items-center gap-1.5 text-[13px] font-medium">
                    <RiPaletteFill className="size-3.5 text-primary" />
                    <span>舞台调色板</span>
                  </Label>
                  <span className="block text-xs text-muted-foreground">
                    开启后可选择预设氛围（含粉色调色）或自定义取色
                  </span>
                </div>
                <Checkbox
                  id="ext-stage-grade"
                  disabled={!fork}
                  checked={gradeEnabled}
                  onCheckedChange={(checked) => void command('externalStage.grade', { value: checked === true })}
                />
              </div>

              <div className="flex flex-wrap items-center gap-2 pt-0.5">
                <label className="inline-flex items-center gap-1.5 rounded-[4px] border border-border bg-background/70 px-2 py-1 text-xs">
                  <input
                    type="color"
                    aria-label="自定义调色颜色"
                    className="h-5 w-7 cursor-pointer rounded border-0 bg-transparent p-0 disabled:cursor-not-allowed disabled:opacity-50"
                    value={gradeHex}
                    disabled={!fork || !gradeEnabled}
                    onChange={(event) => applyGradeColor(event.target.value)}
                  />
                  <span className="font-mono text-[11px] uppercase text-muted-foreground">{gradeHex}</span>
                </label>

                <div className="flex flex-wrap items-center gap-1">
                  <span className="mr-0.5 text-xs text-muted-foreground">预设:</span>
                  {GRADE_PRESETS.map((preset) => {
                    const active = gradeHex.toLowerCase() === preset.hex.toLowerCase()
                    return (
                      <button
                        key={preset.id}
                        type="button"
                        aria-pressed={active}
                        disabled={!fork || !gradeEnabled}
                        onClick={() => applyGradeColor(preset.hex)}
                        className={
                          'flex items-center gap-1.5 rounded-[4px] border px-2 py-1 text-xs transition-colors disabled:cursor-not-allowed disabled:opacity-50 ' +
                          (active
                            ? 'border-primary bg-primary/15 font-medium text-foreground'
                            : 'border-border bg-background/70 text-muted-foreground hover:border-primary/50 hover:text-foreground')
                        }
                      >
                        <span
                          className="size-3 rounded-[2px] border border-black/20"
                          style={{ backgroundColor: preset.hex }}
                        />
                        <span>{preset.label}</span>
                      </button>
                    )
                  })}
                </div>
              </div>

              <div className="flex flex-wrap items-center justify-between gap-3 pt-1">
                <Label htmlFor="ext-stage-grade-strength" className="text-xs text-muted-foreground">
                  调色强度
                </Label>
                <div className="flex flex-wrap items-center justify-end gap-2.5">
                  {strengthButtons('grade', '调色强度')}
                  <input
                    id="ext-stage-grade-strength"
                    aria-label="调色强度"
                    type="range"
                    min={0}
                    max={200}
                    step={5}
                    value={gradeStrength}
                    disabled={!fork || !gradeEnabled}
                    className="w-36 cursor-pointer accent-primary disabled:cursor-not-allowed disabled:opacity-50"
                    onChange={(event) => void command('externalStage.gradeStrength', { value: event.target.valueAsNumber / 100 })}
                  />
                  <span className="w-10 text-right font-mono text-xs tabular-nums text-foreground">
                    {gradeStrength}%
                  </span>
                </div>
              </div>
            </div>

            <PropertyRow
              label="角色跟随舞台调光"
              htmlFor="ext-stage-actor-ambient"
              description={isMeni ? "让角色环境光随 Meni 舞台灯光变化同步，并停用角色单独高光" : "此舞台包没有 Meni 角色环境光轨"}
            >
              <Checkbox
                id="ext-stage-actor-ambient"
                disabled={!fork || !isMeni}
                checked={actorAmbient}
                onCheckedChange={(checked) => void command('externalStage.actorAmbient', { value: checked === true })}
              />
            </PropertyRow>
            {isMeni && (
              <PropertyRow label="跟随调光强度" htmlFor="ext-stage-actor-ambient-strength"
                description="0% 保留原生角色打光，100% 为默认，最高 200%">
                {strengthButtons('ambient', '跟随调光强度')}
                <input id="ext-stage-actor-ambient-strength" aria-label="跟随调光强度" type="range"
                  min={0} max={200} step={5} value={actorAmbientStrength} disabled={!fork || !actorAmbient}
                  className="w-36 cursor-pointer accent-primary disabled:cursor-not-allowed disabled:opacity-50"
                  onChange={(event) => void command('externalStage.actorAmbientStrength', {
                    value: event.currentTarget.valueAsNumber / 100,
                  })} />
                <span className="w-10 text-right font-mono text-xs tabular-nums">{actorAmbientStrength}%</span>
              </PropertyRow>
            )}
            <span role="status" className="sr-only">{strengthNotice}</span>
            {fork?.photographyLighting && (
              <PropertyRow label="角色固定打光（单独高光）" htmlFor="ext-stage-fixed-actor-lighting"
                description={fork.photographyLightingFollowsStage ? '跟随舞台调光已开启' : '在「舞台」页可调整光色、方向和强度'}>
                <Checkbox id="ext-stage-fixed-actor-lighting"
                  checked={Boolean(fork.photographyFixedActorLighting && !fork.photographyLightingFollowsStage)}
                  disabled={!fork.photographyLightingAvailable || fork.photographyLightingFollowsStage}
                  onCheckedChange={(checked) => void command('photography.fixedActorLighting', { value: checked === true })} />
              </PropertyRow>
            )}
          </>
        )}

        {failed && (
          <div className="px-3.5 py-2.5">
            <Alert variant="destructive">
              <AlertDescription role="alert">舞台载入失败，请查看 GakuLoader 日志。</AlertDescription>
            </Alert>
          </div>
        )}
      </PropertySection>

      {isMeni && loaded && fork && (
        <>
          {/* Playback & Timeline Sync — only when the scene has duration */}
          {hasTimeline && (
            <PropertySection
              title={
                <span className="inline-flex items-center gap-1.5">
                  <RiTimeFill className="size-3.5 text-primary" />
                  <span>舞台进度与同步</span>
                </span>
              }
              description="控制当前外部舞台动画时间轴，或跟随曲目进度同步播放"
              badge={
                follow ? (
                  <Badge variant="secondary" className="rounded-[4px]">
                    已跟随曲目
                  </Badge>
                ) : (
                  <Badge variant="outline" className="rounded-[4px] font-mono tabular-nums">
                    {time.toFixed(1)} / {duration.toFixed(1)} 秒
                  </Badge>
                )
              }
            >
              <PropertyRow
                label="跟随曲目"
                htmlFor="ext-stage-follow"
                description="开启后舞台进度与曲目播放自动绑定，手动进度与播放按钮将被锁定"
              >
                <Checkbox
                  id="ext-stage-follow"
                  checked={follow}
                  onCheckedChange={(checked) => void command('externalStage.follow', { value: checked === true })}
                />
              </PropertyRow>

              <div className="space-y-2.5 px-3.5 py-3">
                <div className="flex flex-wrap items-center justify-between gap-2">
                  <Label htmlFor="ext-stage-progress" className="text-xs font-medium text-foreground">
                    舞台进度
                  </Label>
                  <span className="font-mono text-xs tabular-nums text-muted-foreground">
                    {time.toFixed(1)} / {duration.toFixed(1)} 秒
                  </span>
                </div>
                <input
                  id="ext-stage-progress"
                  aria-label="舞台进度"
                  type="range"
                  min={0}
                  max={duration}
                  step={0.033333}
                  disabled={follow}
                  value={time}
                  className="block w-full cursor-pointer accent-primary disabled:cursor-not-allowed disabled:opacity-50"
                  onChange={(event) => void command('externalStage.seek', { value: event.target.valueAsNumber })}
                />
                <div className="flex flex-wrap items-center gap-2 pt-0.5">
                  <Button
                    size="sm"
                    variant={playing ? 'secondary' : 'default'}
                    type="button"
                    disabled={follow}
                    onClick={() => void command('externalStage.play', { value: !playing })}
                  >
                    {playing ? <RiPauseFill className="size-3.5" /> : <RiPlayFill className="size-3.5" />}
                    {playing ? '暂停舞台' : '播放舞台'}
                  </Button>
                  <Button
                    size="sm"
                    variant="outline"
                    type="button"
                    disabled={follow}
                    onClick={() => void command('externalStage.seek', { value: 0 })}
                  >
                    <RiRestartFill className="size-3.5" />
                    回到开头
                  </Button>
                </div>
              </div>
            </PropertySection>
          )}

          {/* Visual & Shadow Details — only when supported by the scene */}
          {hasVisualDetails && (
            <PropertySection
              title={
                <span className="inline-flex items-center gap-1.5">
                  <RiSunFill className="size-3.5 text-primary" />
                  <span>画面细节</span>
                </span>
              }
              description="调整当前场景的地面接触阴影与贴地材质细节"
            >
              {fork.externalStageContactShadows !== undefined && (
                <PropertyRow
                  label="人物脚下接触阴影"
                  htmlFor="ext-stage-contact-shadows"
                  description="在角色脚底投射柔和接地阴影，增强舞台立体感"
                >
                  <Checkbox
                    id="ext-stage-contact-shadows"
                    checked={fork.externalStageContactShadows}
                    onCheckedChange={(checked) =>
                      void command('externalStage.contactShadows', { value: checked === true })
                    }
                  />
                </PropertyRow>
              )}

              {fork.externalStageShadowSize !== undefined && (
                <div className="flex flex-wrap items-center justify-between gap-3 px-3.5 py-2.5">
                  <div className="space-y-0.5">
                    <Label htmlFor="ext-stage-shadow-size" className="text-[13px] font-medium">
                      接触阴影大小
                    </Label>
                    <span className="block text-xs text-muted-foreground">调节角色脚下阴影的缩放倍率（0.25–3.00 倍）</span>
                  </div>
                  <div className="flex items-center gap-3">
                    <input
                      id="ext-stage-shadow-size"
                      aria-label="接触阴影大小"
                      type="range"
                      min={0.25}
                      max={3}
                      step={0.05}
                      value={shadowSize}
                      disabled={fork.externalStageContactShadows === false}
                      className="w-36 cursor-pointer accent-primary disabled:cursor-not-allowed disabled:opacity-50"
                      onChange={(event) =>
                        void command('externalStage.shadowSize', { value: event.target.valueAsNumber })
                      }
                    />
                    <span className="w-14 text-right font-mono text-xs tabular-nums text-foreground">
                      {shadowSize.toFixed(2)} 倍
                    </span>
                  </div>
                </div>
              )}

              {fork.externalStageGroundOverlay !== undefined && (
                <PropertyRow
                  label="舞台贴地暗纹（material_08）"
                  htmlFor="ext-stage-ground-overlay"
                  description="控制地面装饰暗纹材质的显示状态"
                >
                  <Checkbox
                    id="ext-stage-ground-overlay"
                    checked={fork.externalStageGroundOverlay}
                    onCheckedChange={(checked) =>
                      void command('externalStage.groundOverlay', { value: checked === true })
                    }
                  />
                </PropertyRow>
              )}
            </PropertySection>
          )}

          {/* Character Visibility Axis — dedicated section, only rendered when present */}
          {hasVisibilityAxis && (
            <PropertySection
              title={
                <span className="inline-flex items-center gap-1.5">
                  <RiEyeFill className="size-3.5 text-primary" />
                  <span>角色显隐轴</span>
                </span>
              }
              description="当前场景包含角色显隐编排轴，可按分段独立控制副角色的出场显隐"
              badge={
                <Badge variant="outline" className="rounded-[4px]">
                  场景专属
                </Badge>
              }
            >
              {fork.externalStageVisibilityFirst !== undefined && (
                <PropertyRow
                  label="前段显隐轴（07 / 08 / 10）"
                  htmlFor="ext-stage-vis-first"
                  description="按曲目编排自动控制前段副角色的出场显隐"
                >
                  <Checkbox
                    id="ext-stage-vis-first"
                    checked={fork.externalStageVisibilityFirst}
                    onCheckedChange={(checked) =>
                      void command('externalStage.visibilityFirst', { value: checked === true })
                    }
                  />
                </PropertyRow>
              )}

              {fork.externalStageVisibilitySecond !== undefined && (
                <PropertyRow
                  label="后段显隐轴（07 / 08 / 10）"
                  htmlFor="ext-stage-vis-second"
                  description="按曲目编排自动控制后段副角色的出场显隐"
                >
                  <Checkbox
                    id="ext-stage-vis-second"
                    checked={fork.externalStageVisibilitySecond}
                    onCheckedChange={(checked) =>
                      void command('externalStage.visibilitySecond', { value: checked === true })
                    }
                  />
                </PropertyRow>
              )}
            </PropertySection>
          )}

          {/* Prop Timeline — collapsed container */}
          {hasPropTimeline && fork.externalStageCues && (
            <CollapsiblePropertySection
              title={
                <span className="inline-flex items-center gap-1.5">
                  <RiFilmFill className="size-3.5 text-primary" />
                  <span>道具时间轴</span>
                </span>
              }
              description="收纳管理各道具轨道片段；点击片段仅选中编辑，不会强制跳转当前播放头"
              summary={propCueCount > 0 ? `已配置 ${propCueCount} 个片段` : '暂无片段'}
            >
              <StagePropTimeline
                cues={fork.externalStageCues}
                time={time}
                samples={fork.externalStagePropSamples}
                command={command}
              />
            </CollapsiblePropertySection>
          )}

          {/* Experimental & Calibration Tools */}
          <CollapsiblePropertySection
            title={
              <span className="inline-flex items-center gap-1.5">
                <RiFlaskFill className="size-3.5 text-warning" />
                <span>站位与校准工具</span>
              </span>
            }
            description="用于快速对齐 1 号起始站位或测量角色与舞台道具尺寸比例"
            badge={
              <Badge variant="warning" className="rounded-[4px]">
                实验性
              </Badge>
            }
            summary="默认折叠"
            defaultOpen={hasMeasurementOrLocate}
          >
            <div className="space-y-2.5">
              <div className="flex flex-wrap items-center justify-between gap-2">
                <div>
                  <h3 className="text-xs font-semibold text-foreground">站位定位与尺寸参考</h3>
                  <p className="text-[11px] text-muted-foreground">快速将主角色对齐到 1 号起始站位，或测量角色与舞台道具比例</p>
                </div>
                <div className="flex flex-wrap items-center gap-2">
                  <Button
                    size="sm"
                    variant="outline"
                    type="button"
                    onClick={() => void command('externalStage.locate', {})}
                  >
                    <RiCompass3Fill className="size-3.5" />
                    定位到 1 号起始站位
                  </Button>
                  <Button
                    size="sm"
                    variant="outline"
                    type="button"
                    onClick={() => void command('externalStage.measure', {})}
                  >
                    <RiRulerFill className="size-3.5" />
                    测量当前角色高度
                  </Button>
                </div>
              </div>

              {hasMeasurementOrLocate && (
                <div className="space-y-1 rounded-md border border-border/70 bg-muted/40 px-3 py-2 text-xs">
                  {fork.externalStageLocateResult === 1 && (
                    <p role="status" className="text-emerald-600 dark:text-emerald-400">
                      已定位到 1 号位
                    </p>
                  )}
                  {fork.externalStageLocateResult === -1 && (
                    <p role="status" className="text-warning">
                      请先载入并预览主角色动作
                    </p>
                  )}
                  {(fork.externalStageActorHeight ?? 0) > 0 && (
                    <p role="status" className="font-mono text-foreground">
                      角色 {fork.externalStageActorHeight?.toFixed(2)} m · 铁门 2.52 m · 长椅 0.89 m
                    </p>
                  )}
                  {fork.externalStageActorHeight === -1 && (
                    <p role="status" className="text-warning">
                      当前角色尺寸不可读
                    </p>
                  )}
                </div>
              )}
            </div>
          </CollapsiblePropertySection>
        </>
      )}
    </div>
  )
}
