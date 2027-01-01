import { LayoutEditor } from './LayoutEditor'
import * as React from 'react'
import {
  RiFlaskFill,
  RiPlugFill,
  RiRefreshFill,
  RiUploadCloud2Fill,
  RiWindowFill,
} from '@remixicon/react'
import { Alert, AlertDescription } from '@/components/ui/alert'
import { Button } from '@/components/ui/button'
import {
  DropdownMenu,
  DropdownMenuContent,
  DropdownMenuItem,
  DropdownMenuLabel,
  DropdownMenuSeparator,
  DropdownMenuTrigger,
} from '@/components/ui/dropdown-menu'
import { TooltipProvider } from '@/components/ui/tooltip'
import { t, UI_LANGUAGE_LABELS } from '../i18n'
import type { UiLanguage } from '../protocol'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { getMotionBridge, MotionMockBridgeClient, setMotionBridge } from '../bridge'
import { useMotionAppearanceEffect, useMotionKeyboardShortcuts, useMotionTextInputBridge } from '../hooks'
import { DropOverlay } from './DropOverlay'
import { ImportProgressModal } from './ImportProgressModal'
import { MotionErrorBoundary } from './MotionErrorBoundary'
import { MotionSidebar } from './MotionSidebar'
import { MotionStatusBar } from './MotionStatusBar'
import { PermissionGate } from './PermissionGate'
import { TransportBar } from './TransportBar'
import { PerformanceControls } from './PerformanceControls'
import { LibraryPage } from '../pages/LibraryPage'
import { MotionPage, pendingMotionPanel } from '../pages/MotionPage'
import { CameraPage } from '../pages/CameraPage'
import { StagePage } from '../pages/StagePage'
import { CapturePage } from '../pages/CapturePage'
import { SettingsPage } from '../pages/SettingsPage'
import { DeveloperPage } from '../pages/DeveloperPage'

function MotionBootSkeleton({ lang }: { lang: UiLanguage }) {
  return (
    <div
      data-testid="motion-boot-skeleton"
      aria-busy="true"
      aria-label={t(lang, 'app.connectingAria')}
      className="flex h-full w-full flex-col overflow-hidden bg-background text-foreground"
    >
      {/* Top header skeleton */}
      <div className="flex h-11 shrink-0 items-center justify-between border-b border-border/70 bg-card/70 px-4">
        <div className="flex items-center gap-2.5">
          <div className="h-4 w-24 animate-pulse rounded bg-muted" />
          <div className="h-4 w-28 animate-pulse rounded-full bg-muted/80" />
        </div>
        <div className="flex items-center gap-2">
          <span className="text-xs text-muted-foreground">{t(lang, 'app.connecting')}</span>
          <div className="h-7 w-7 animate-pulse rounded-md bg-muted" />
        </div>
      </div>

      {/* Main body: sidebar + content skeleton */}
      <div className="flex min-h-0 flex-1 overflow-hidden">
        <aside className="hidden w-[200px] shrink-0 flex-col gap-2 border-r border-border/70 bg-card/40 p-3 sm:flex">
          {Array.from({ length: 6 }, (_, idx) => (
            <div key={idx} className="h-8 w-full animate-pulse rounded-md bg-muted/75" />
          ))}
        </aside>

        <main className="flex min-w-0 flex-1 flex-col gap-3 p-4">
          <div className="flex items-center justify-between gap-2">
            <div className="h-8 flex-1 max-w-sm animate-pulse rounded-md bg-muted" />
            <div className="flex items-center gap-2">
              <div className="h-8 w-20 animate-pulse rounded-md bg-muted" />
              <div className="h-8 w-24 animate-pulse rounded-md bg-muted/90" />
            </div>
          </div>

          <div className="flex flex-1 flex-col divide-y divide-border/50 overflow-hidden rounded-xl border border-border/60 bg-card/50">
            {Array.from({ length: 6 }, (_, idx) => (
              <div key={idx} className="flex items-center gap-3 px-3.5 py-2.5">
                <div className="size-[42px] shrink-0 animate-pulse rounded-md bg-muted" />
                <div className="flex min-w-0 flex-1 flex-col gap-1.5">
                  <div className="h-4 w-48 max-w-[60%] animate-pulse rounded bg-muted" />
                  <div className="h-3 w-32 max-w-[40%] animate-pulse rounded bg-muted/70" />
                </div>
                <div className="h-3.5 w-12 shrink-0 animate-pulse rounded bg-muted/70" />
              </div>
            ))}
          </div>
        </main>
      </div>

      {/* Bottom transport bar skeleton */}
      <div className="flex h-16 shrink-0 items-center justify-between border-t border-border/70 bg-card/85 px-4">
        <div className="flex items-center gap-3">
          <div className="size-10 animate-pulse rounded-md bg-muted" />
          <div className="space-y-1.5">
            <div className="h-3.5 w-28 animate-pulse rounded bg-muted" />
            <div className="h-3 w-20 animate-pulse rounded bg-muted/70" />
          </div>
        </div>
        <div className="flex items-center gap-2">
          <div className="size-8 animate-pulse rounded-full bg-muted" />
          <div className="h-2 w-48 animate-pulse rounded-full bg-muted/80" />
        </div>
        <div className="hidden items-center gap-2 sm:flex">
          <div className="h-7 w-16 animate-pulse rounded-md bg-muted" />
          <div className="h-7 w-7 animate-pulse rounded-md bg-muted" />
        </div>
      </div>
    </div>
  )
}

function BootScreen({ error, canReconnect, lang }: { error: string | null; canReconnect: boolean; lang: UiLanguage }) {
  if (!error) {
    return <MotionBootSkeleton lang={lang} />
  }
  return (
    <div className="flex h-full w-full flex-col items-center justify-center gap-4 bg-background p-6 text-muted-foreground">
      <div className="flex max-w-md flex-col items-center gap-3 rounded-xl border bg-card/85 p-6 text-center shadow-sm">
        <div className="flex size-11 items-center justify-center rounded-full bg-destructive/15 text-destructive">
          <RiPlugFill className="size-5" />
        </div>
        <div className="space-y-1">
          <p className="text-base font-medium text-foreground">{t(lang, 'app.bridgeUnavailable')}</p>
          <p className="text-xs leading-relaxed text-muted-foreground">{error}</p>
        </div>
        {canReconnect && (
          <Button type="button" variant="outline" size="sm" onClick={() => void motionStore.restart()}>
            <RiRefreshFill className="size-3.5" />
            {t(lang, 'app.reconnect')}
          </Button>
        )}
      </div>
    </div>
  )
}

function ActivePage() {
  const page = useMotionStore((state) => state.page)
  switch (page) {
    case 'library':
      return <LibraryPage />
    case 'motion':
      return <MotionPage />
    case 'camera':
      return <CameraPage />
    case 'stage':
      return <StagePage />
    case 'capture':
      return <CapturePage />
    case 'live':
      return <PerformanceControls transportOnly />
    case 'settings':
      return <SettingsPage />
    case 'developer':
      return <DeveloperPage />
  }
}

function isStandalonePreview(): boolean {
  if (import.meta.env.MODE === 'preview') return true
  if (typeof window === 'undefined') return false
  return new URLSearchParams(window.location.search).get('preview') === '1'
}

const PREVIEW_THEMES = [
  { value: 0, label: 'Dark' },
  { value: 1, label: 'Sapphire' },
  { value: 2, label: 'Paper & Ink' },
  { value: 3, label: 'Apple Light' },
  { value: 4, label: 'Apple Dark' },
]

const PREVIEW_SCALES = [0.75, 1, 1.25, 1.5]

function PreviewFontStats({ appearance, lang }: { appearance: { theme: number; uiScale: number }; lang: UiLanguage }) {
  const [stats, setStats] = React.useState({ rootPx: 16, bodyPx: 14, dpr: 1 })

  React.useEffect(() => {
    const measure = () => {
      const rootPx = Number.parseFloat(window.getComputedStyle(document.documentElement).fontSize) || 16
      const bodyPx = Number.parseFloat(window.getComputedStyle(document.body).fontSize) || rootPx
      const dpr = window.devicePixelRatio || 1
      setStats({ rootPx, bodyPx, dpr })
    }
    const raf = window.requestAnimationFrame(measure)
    window.addEventListener('resize', measure)
    return () => {
      window.cancelAnimationFrame(raf)
      window.removeEventListener('resize', measure)
    }
  }, [appearance.theme, appearance.uiScale])

  const effectivePx = stats.bodyPx * appearance.uiScale
  return (
    <span
      className="inline-flex h-6 items-center rounded border bg-background/80 px-2 font-mono text-micro text-muted-foreground"
      data-testid="preview-font-stats"
      title={`html: ${stats.rootPx.toFixed(1)}px | body: ${stats.bodyPx.toFixed(1)}px | zoom: ${Math.round(appearance.uiScale * 100)}% | DPR: ${stats.dpr.toFixed(2)}`}
    >
      {t(lang, 'preview.fontStats', {
        root: stats.rootPx.toFixed(0),
        body: stats.bodyPx.toFixed(0),
        eff: effectivePx.toFixed(1),
      })}
    </span>
  )
}

function PreviewToolbar({
  appearance,
  language,
  injectionAllowed,
}: {
  appearance: { theme: number; uiScale: number }
  language: UiLanguage
  injectionAllowed: boolean
}) {
  const client = getMotionBridge()
  const mock = client instanceof MotionMockBridgeClient ? client : null
  const [profile, setProfile] = React.useState<'full' | 'phase1'>(() =>
    mock?.getCapabilityProfile() ?? 'full',
  )
  const entries = useMotionStore((state) => state.library.entries)
  const sceneName = useMotionStore(s => s.stage.sceneName)
  if (!mock) return null
  return (
    <div className="ml-auto flex flex-wrap items-center gap-2" data-testid="preview-toolbar">
      <label className="flex items-center gap-1 text-xs">模拟场景
        <select className="h-6 rounded border bg-background px-1.5 text-xs text-foreground" aria-label="模拟场景"
          value={sceneName} onChange={e => mock.setPreviewScene(e.target.value)}>
          <option value="Live">Live</option><option value="摄影棚 A">摄影棚 A</option>
        </select>
      </label>
      <PreviewFontStats appearance={appearance} lang={language} />
      <label className="flex items-center gap-1 text-xs">
        <span className="text-muted-foreground">{t(language, 'preview.theme')}</span>
        <select
          aria-label="预览主题"
          className="h-6 rounded border bg-background px-1.5 text-xs text-foreground"
          value={appearance.theme}
          onChange={(e) => mock.setAppearance(Number(e.target.value), appearance.uiScale)}
        >
          {PREVIEW_THEMES.map((item) => (
            <option key={item.value} value={item.value}>
              {item.label}
            </option>
          ))}
        </select>
      </label>
      <label className="flex items-center gap-1 text-xs">
        <span className="text-muted-foreground">{t(language, 'preview.scale')}</span>
        <select
          aria-label="预览缩放"
          className="h-6 rounded border bg-background px-1.5 text-xs text-foreground"
          value={appearance.uiScale}
          onChange={(e) => mock.setAppearance(appearance.theme, Number(e.target.value))}
        >
          {PREVIEW_SCALES.map((s) => (
            <option key={s} value={s}>
              {Math.round(s * 100)}%
            </option>
          ))}
        </select>
      </label>
      <label className="flex items-center gap-1 text-xs">
        <span className="text-muted-foreground">{t(language, 'preview.language')}</span>
        <select
          aria-label="预览语言"
          className="h-6 rounded border bg-background px-1.5 text-xs text-foreground"
          value={language}
          onChange={(e) => mock.setLanguage(e.target.value as UiLanguage)}
        >
          {(Object.keys(UI_LANGUAGE_LABELS) as UiLanguage[]).map((code) => (
            <option key={code} value={code}>
              {UI_LANGUAGE_LABELS[code]}
            </option>
          ))}
        </select>
      </label>
      <label className="flex items-center gap-1 text-xs">
        <span className="text-muted-foreground">{t(language, 'preview.capabilities')}</span>
        <select
          aria-label="模拟能力集"
          className="h-6 rounded border bg-background px-1.5 text-xs text-foreground"
          value={profile}
          onChange={(e) => {
            const next = e.target.value === 'phase1' ? 'phase1' : 'full'
            setProfile(next)
            mock.setCapabilityProfile(next)
            void motionStore.resync()
          }}
        >
          <option value="full">{t(language, 'preview.capFull')}</option>
          <option value="phase1">{t(language, 'preview.capPhase1')}</option>
        </select>
      </label>
      <DropdownMenu>
        <DropdownMenuTrigger
          render={
            <Button
              type="button"
              variant="outline"
              size="sm"
              className="h-6 px-2 text-xs"
              data-testid="preview-special-modals-trigger"
            >
              <RiWindowFill className="size-3" />
              {t(language, 'preview.specialModals')}
            </Button>
          }
        />
        <DropdownMenuContent align="end" className="w-64">
          <DropdownMenuLabel>导入流程弹窗（Issue #5）</DropdownMenuLabel>
          <DropdownMenuItem onClick={() => motionStore.previewImportFlow('success')}>
            导入中 → 导入成功弹窗
          </DropdownMenuItem>
          <DropdownMenuItem onClick={() => motionStore.previewImportFlow('error')}>
            导入中 → 导入出错弹窗 (IOException)
          </DropdownMenuItem>
          <DropdownMenuItem onClick={() => motionStore.previewImportErrorDirect()}>
            直接打开导入出错弹窗
          </DropdownMenuItem>
          <DropdownMenuItem
            disabled={!injectionAllowed || entries.length === 0}
            onClick={() => {
              const target = entries[0]
              if (!target) return
              motionStore.setPage('library')
              void (async () => {
                await motionStore.selectMotion(target.id, true)
                await motionStore.openImportEdit(target.id)
              })()
            }}
          >
            编辑播放中曲目（停止并保存保护）
          </DropdownMenuItem>
          <DropdownMenuSeparator />
          <DropdownMenuLabel>曲库与删除确认</DropdownMenuLabel>
          <DropdownMenuItem
            disabled={!injectionAllowed || entries.length === 0}
            onClick={() => motionStore.previewDeleteDialog(false)}
          >
            删除确认弹窗
          </DropdownMenuItem>
          <DropdownMenuItem
            disabled={!injectionAllowed || entries.length === 0}
            onClick={() => motionStore.previewDeleteDialog(true)}
          >
            曲库过期冲突删除弹窗
          </DropdownMenuItem>
          <DropdownMenuSeparator />
          <DropdownMenuLabel>拖放遮罩（DropOverlay）</DropdownMenuLabel>
          <DropdownMenuItem
            disabled={!injectionAllowed}
            onClick={() => {
              motionStore.setPage('library')
              motionStore.previewDropOverlay({
                visual: 'hover',
                fileCount: 3,
                accepted: 3,
                hostElevated: false,
                hostBlocked: false,
              })
            }}
          >
            拖放悬停遮罩（有效文件）
          </DropdownMenuItem>
          <DropdownMenuItem
            disabled={!injectionAllowed}
            onClick={() => {
              motionStore.setPage('library')
              motionStore.previewDropOverlay({
                visual: 'hover',
                fileCount: 2,
                accepted: 0,
                hostElevated: true,
                hostBlocked: false,
              })
            }}
          >
            拖放遮罩（管理员提权提示）
          </DropdownMenuItem>
          <DropdownMenuItem
            disabled={!injectionAllowed}
            onClick={() => {
              motionStore.setPage('library')
              motionStore.previewDropOverlay({
                visual: 'invalid',
                fileCount: 2,
                accepted: 0,
                hostElevated: false,
                hostBlocked: false,
              })
            }}
          >
            拖放遮罩（无效文件）
          </DropdownMenuItem>
          <DropdownMenuItem
            onClick={() =>
              motionStore.previewDropOverlay({
                visual: 'none',
                fileCount: 0,
                accepted: 0,
                hostElevated: false,
                hostBlocked: false,
              })
            }
          >
            关闭拖放遮罩
          </DropdownMenuItem>
          <DropdownMenuSeparator />
          <DropdownMenuLabel>系统异常状态</DropdownMenuLabel>
          <DropdownMenuItem
            onClick={() =>
              motionStore.previewActionError(
                '播放中禁止覆盖当前曲目：请先停止播放后再保存（Issue #5 IOException 防护）',
              )
            }
          >
            全局操作错误横幅
          </DropdownMenuItem>
          <DropdownMenuItem onClick={() => motionStore.previewDisconnect()}>
            原生桥接断连重连页
          </DropdownMenuItem>
        </DropdownMenuContent>
      </DropdownMenu>
      <Button
        type="button"
        variant="outline"
        size="sm"
        className="h-6 px-2 text-xs"
        disabled={!injectionAllowed || profile !== 'full'}
        onClick={() => {
          motionStore.setPage('library')
          mock.simulateFileDrop([
            'C:\\Preview\\DemoLive_motion.vmd',
            'C:\\Preview\\DemoLive_camera.vmd',
            'C:\\Preview\\DemoLive_song.wav',
          ])
        }}
      >
        <RiUploadCloud2Fill className="size-3" />
        {t(language, 'preview.simulateDrop')}
      </Button>
      <Button
        type="button"
        variant="outline"
        size="sm"
        className="h-6 px-2 text-xs"
        onClick={() =>
          mock.setPermission(!injectionAllowed, injectionAllowed ? t(language, 'perm.defaultNotice') : '')
        }
      >
        {injectionAllowed ? t(language, 'preview.disableControl') : t(language, 'preview.enableControl')}
      </Button>
      <Button
        type="button"
        variant="outline"
        size="sm"
        className="h-6 px-2 text-xs"
        onClick={() => {
          mock.close()
          setMotionBridge(null)
          motionStore.reset()
          void motionStore.start()
        }}
      >
        <RiRefreshFill className="size-3" />
        {t(language, 'preview.resetSession')}
      </Button>
    </div>
  )
}

export default function MotionApp() {
  const ready = useMotionStore((state) => state.ready)
  const connected = useMotionStore((state) => state.connected)
  const error = useMotionStore((state) => state.error)
  const bridgeKind = useMotionStore((state) => state.bridgeKind)
  const permission = useMotionStore((state) => state.permission)
  const appearance = useMotionStore((state) => state.appearance)
  const language = useMotionLanguage()
  const page = useMotionStore((state) => state.page)
  const capabilities = useMotionStore((state) => state.capabilities)
  const textInputSupported = capabilities.includes('shell.setTextInputActive')
  const standalonePreview = isStandalonePreview()
  const draftStarted = React.useRef(false)
  React.useEffect(() => {
    if (import.meta.env.MODE !== 'preview' || !ready || draftStarted.current) return
    draftStarted.current=true
    motionStore.setPage('motion')
    const song = motionStore.getState().library.entries[0]
    if (song) void motionStore.selectMotion(song.id,false)
  }, [ready])
  const mainScrollRef = React.useRef<HTMLDivElement>(null)

  React.useEffect(() => {
    try {
      const last = sessionStorage.getItem('gakumotion.reload.page')
      sessionStorage.removeItem('gakumotion.reload.page')
      if (last === 'library' || last === 'motion' || last === 'camera' ||
          last === 'stage' || last === 'capture' || last === 'settings' || last === 'developer') motionStore.setPage(last)
      else if (pendingMotionPanel()) motionStore.setPage('motion')
    } catch { /* Storage may be unavailable in WebView. */ }
    void motionStore.start()
  }, [])

  React.useEffect(() => {
    if (!ready || !connected || !permission.injectionAllowed) return
    motionStore.retainDropWatch()
    return () => motionStore.releaseDropWatch()
  }, [ready, connected, permission.injectionAllowed, capabilities])

  React.useEffect(() => {
    if (mainScrollRef.current) mainScrollRef.current.scrollTop = 0
  }, [page])

  useMotionAppearanceEffect(appearance, language)
  useMotionTextInputBridge(textInputSupported)
  useMotionKeyboardShortcuts(ready && connected)

  return (
    <MotionErrorBoundary scope="app" onRestart={() => void motionStore.restart()}>
      {!ready || !connected ? (
        <BootScreen error={error ?? (ready ? t(language, 'app.disconnected') : null)} canReconnect={ready} lang={language} />
      ) : (
        <TooltipProvider delayDuration={250}>
          <div className="gm-shell relative flex h-full w-full flex-col overflow-hidden bg-background text-foreground">
            {bridgeKind === 'mock' && (
              <Alert variant="warning" className="rounded-none border-x-0 border-t-0 py-1.5" data-testid="mock-banner">
                <RiFlaskFill className="size-4" />
                <AlertDescription className="flex flex-wrap items-center gap-2 text-xs">
                  <span>
                    {standalonePreview
                      ? t(language, 'app.mockBannerPreview')
                      : t(language, 'app.mockBannerDev')}
                  </span>
                  {standalonePreview && (
                    <details className="gm-preview-options"><summary className="cursor-pointer">模拟设置</summary><div className="flex flex-wrap gap-2 py-1"><PreviewToolbar
                      appearance={appearance ?? { theme: 0, uiScale: 1 }}
                      language={language}
                      injectionAllowed={permission.injectionAllowed}
                    /></div></details>
                  )}
                </AlertDescription>
              </Alert>
            )}
            {permission.injectionAllowed ? (
              <>
                <div className="flex min-h-0 flex-1 overflow-hidden">
                  <MotionSidebar />
                  <main className="flex min-w-0 flex-1 flex-col overflow-hidden bg-background">
                    {standalonePreview && bridgeKind === 'mock' && <LayoutEditor page={page} />}
                    <MotionStatusBar />
                    <div ref={mainScrollRef} className="gm-content min-h-0 flex-1 overflow-y-auto px-6 py-4">
                      <MotionErrorBoundary
                        scope="page"
                        resetKey={page}
                        onResync={() => void motionStore.resync()}
                        onNavigateLibrary={() => motionStore.setPage('library')}
                      >
                        <ActivePage />
                      </MotionErrorBoundary>
                    </div>
                  </main>
                </div>
                {page !== 'live' && <TransportBar />}
              </>
            ) : (
              <PermissionGate />
            )}
            <DropOverlay />
            <ImportProgressModal />
          </div>
        </TooltipProvider>
      )}
    </MotionErrorBoundary>
  )
}
