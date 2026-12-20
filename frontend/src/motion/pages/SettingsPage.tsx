import { LibraryFolders } from '../components/LibraryFolders'
import { useState } from 'react'
import { RiFolderOpenFill } from '@remixicon/react'
import {
  AlertDialog,
  AlertDialogAction,
  AlertDialogCancel,
  AlertDialogContent,
  AlertDialogDescription,
  AlertDialogFooter,
  AlertDialogHeader,
  AlertDialogTitle,
} from '@/components/ui/alert-dialog'
import { Button } from '@/components/ui/button'
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'
import { Switch } from '@/components/ui/switch'
import { Table, TableBody, TableCell, TableHead, TableHeader, TableRow } from '@/components/ui/table'
import { physicsBackendLabel, studioFocusModeLabel, t, type I18nKey } from '../i18n'
import { PHYSICS_BACKENDS, STUDIO_FOCUS_DISTANCE_MAX, STUDIO_FOCUS_DISTANCE_MIN, STUDIO_FOCUS_MODES } from '../protocol'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { NumberField } from '../components/NumberField'
import { CollapsiblePropertySection, PropertyRow, PropertySection } from '../components/PropertyGroup'
import { PendingBadge } from '../components/Unsupported'

const HOTKEY_ROWS: Array<{ key: string; labelKey: I18nKey; descKey: I18nKey }> = [
  { key: 'Ctrl + M', labelKey: 'settings.hk.m', descKey: 'settings.hk.mDesc' },
  { key: 'F9', labelKey: 'settings.hk.f9', descKey: 'settings.hk.f9Desc' },
  { key: 'F10', labelKey: 'settings.hk.f10', descKey: 'settings.hk.f10Desc' },
  { key: ', / .', labelKey: 'settings.hk.cycle', descKey: 'settings.hk.cycleDesc' },
  { key: '- / =', labelKey: 'settings.hk.seek', descKey: 'settings.hk.seekDesc' },
  { key: 'F8', labelKey: 'settings.hk.f8', descKey: 'settings.hk.f8Desc' },
  { key: '\\', labelKey: 'settings.hk.gaze', descKey: 'settings.hk.gazeDesc' },
  { key: '[ / ]', labelKey: 'settings.hk.armRoll', descKey: 'settings.hk.armRollDesc' },
  { key: ';', labelKey: 'settings.hk.restPose', descKey: 'settings.hk.restPoseDesc' },
  { key: 'Shift + F11', labelKey: 'settings.hk.reloadBone', descKey: 'settings.hk.reloadBoneDesc' },
  { key: 'Ctrl + F11', labelKey: 'settings.hk.toggleBone', descKey: 'settings.hk.toggleBoneDesc' },
]

const PANEL_SHORTCUTS: Array<{ key: string; descKey: I18nKey }> = [
  { key: 'Space', descKey: 'settings.ps.space' },
  { key: '← / →', descKey: 'settings.ps.arrows' },
  { key: 'Shift + ← / →', descKey: 'settings.ps.shiftArrows' },
  { key: 'Ctrl + K / /', descKey: 'settings.ps.search' },
]

function StudioFocusSettings() {
  const lang = useMotionLanguage()
  const mode = useMotionStore((state) => state.cameraDraft.studioFocusMode)
  const distance = useMotionStore((state) => state.cameraDraft.studioFocusDistance)
  const pending = useMotionStore((state) => state.cameraPending)
  const notice = useMotionStore((state) => state.camera.notice)
  const supported = useMotionStore((state) => state.capabilities.includes('camera.set'))
  const canSave = useMotionStore((state) => state.capabilities.includes('camera.save'))

  const focusOptions = Object.fromEntries(
    STUDIO_FOCUS_MODES.map((_, index) => [String(index), studioFocusModeLabel(lang, index)]),
  )

  return (
    <>
      <PropertyRow label={t(lang, 'settings.studioFocus')}>
        {!supported && <PendingBadge />}
        <Select
          items={focusOptions}
          value={String(mode)}
          disabled={!supported}
          onValueChange={(value) => {
            if (value !== null) motionStore.patchCameraDraft({ studioFocusMode: Number(value) })
          }}
        >
          <SelectTrigger className="h-8 w-36 text-xs" aria-label={t(lang, 'settings.studioFocus')}>
            <SelectValue />
          </SelectTrigger>
          <SelectContent>
            {STUDIO_FOCUS_MODES.map((key, index) => (
              <SelectItem key={key} value={String(index)}>
                {studioFocusModeLabel(lang, index)}
              </SelectItem>
            ))}
          </SelectContent>
        </Select>
      </PropertyRow>
      {mode === 3 && (
        <PropertyRow label={t(lang, 'settings.studioFocusDistance')}>
          <NumberField
            ariaLabel={t(lang, 'settings.studioFocusDistance')}
            value={distance}
            min={STUDIO_FOCUS_DISTANCE_MIN}
            max={STUDIO_FOCUS_DISTANCE_MAX}
            step={0.05}
            unit="m"
            disabled={!supported}
            onCommit={(studioFocusDistance) => {
              // The acknowledgement returns the native float's exact value.
              motionStore.patchCameraDraft({ studioFocusDistance: Math.fround(studioFocusDistance) })
            }}
          />
        </PropertyRow>
      )}
      <PropertyRow label={t(lang, 'settings.localConfig')} description={notice || undefined}>
        <Button size="sm" variant="outline" disabled={!canSave || pending} onClick={() => void motionStore.saveCamera()}>
          {t(lang, 'camera.saveSettings')}
        </Button>
      </PropertyRow>
    </>
  )
}

function FormationPhysics() {
  const lang = useMotionLanguage()
  const formation = useMotionStore((state) => state.formation)
  if (!formation.active || !formation.verified) return null
  const slots = formation.slots.filter((slot) => slot.occupied && slot.physicsBackend)
  if (!slots.length) return null

  function label(value: string) {
    if (value === 'native') return physicsBackendLabel(lang, 2)
    if (value === 'off') return physicsBackendLabel(lang, 0)
    if (value.startsWith('fallback:')) return physicsBackendLabel(lang, 1)
    if (value.startsWith('native pending:')) return t(lang, 'settings.physicsPending')
    if (value.startsWith('native unavailable:')) return t(lang, 'settings.physicsUnavailable')
    if (value === 'capture_destroy_unconfirmed') return t(lang, 'settings.physicsReleasePending')
    return value
  }

  return (
    <PropertyRow label={t(lang, 'settings.slotPhysics')}>
      <ul className="min-w-0 space-y-1 text-xs" aria-label={t(lang, 'settings.slotPhysics')}>
        {slots.map((slot) => (
          <li key={slot.slotIndex} className="flex items-center justify-between gap-3">
            <span className="truncate text-muted-foreground">
              #{slot.slotIndex + 1} {slot.displayName || slot.shortName || slot.character}
            </span>
            <span className="shrink-0" title={slot.physicsBackend}>{label(slot.physicsBackend)}</span>
          </li>
        ))}
      </ul>
    </PropertyRow>
  )
}

export function SettingsPage() {
  const lang = useMotionLanguage()
  const physicsBackend = useMotionStore((state) => state.physicsBackend)
  const developerMode = useMotionStore((state) => state.developerMode)
  const motionsRoot = useMotionStore((state) => state.motionsRoot)
  const pluginVersion = useMotionStore((state) => state.pluginVersion)
  const bridgeKind = useMotionStore((state) => state.bridgeKind)
  const capabilities = useMotionStore((state) => state.capabilities)
  const physicsSupported = capabilities.includes('settings.setPhysics')
  const openFolderSupported = capabilities.includes('library.openFolder')
  const rebakeSupported = capabilities.includes('library.rebakeAll')
  const playback = useMotionStore((state) => state.player.state)
  const importProgress = useMotionStore((state) => state.importProgress)
  const previousRebakeResult = useMotionStore((state) => state.rebakeResult)
  const maintenanceBusy = useMotionStore((state) => state.library.refreshing || state.importUi.visible)
  const [rebakeOpen, setRebakeOpen] = useState(false)
  const playbackBlocksRebake = playback === 'playing' || playback === 'paused'
  const canRebake = rebakeSupported && !playbackBlocksRebake && !importProgress?.active && !maintenanceBusy
  const rebakeStatus = importProgress?.stage === 'REBAKE' ? importProgress : previousRebakeResult

  return (
    <div className="mx-auto max-w-4xl space-y-4" data-gm-group="settings" data-testid="settings-page">
      <h1 className="text-title font-semibold tracking-tight text-foreground">{t(lang, 'settings.title')}</h1>

      {/* Physics & Runtime */}
      <PropertySection moduleId="engine"
        title={t(lang, 'settings.physicsSectionTitle')}
        badge={!physicsSupported ? <PendingBadge /> : undefined}
      >
        <PropertyRow label={t(lang, 'settings.physicsLabel')}>
          <Select
            items={Object.fromEntries(
              PHYSICS_BACKENDS.map((_, index) => [String(index), physicsBackendLabel(lang, index)]),
            )}
            value={String(physicsBackend)}
            disabled={!physicsSupported}
            onValueChange={(value) => void motionStore.setPhysicsBackend(Number(value))}
          >
            <SelectTrigger className="h-8 w-[248px] text-xs" aria-label={t(lang, 'settings.physicsLabel')}>
              <SelectValue />
            </SelectTrigger>
            <SelectContent>
              {PHYSICS_BACKENDS.map((key, index) => (
                <SelectItem key={key} value={String(index)}>
                  {physicsBackendLabel(lang, index)}
                </SelectItem>
              ))}
            </SelectContent>
          </Select>
        </PropertyRow>

        <FormationPhysics />
        {physicsBackend === 2 && (
          <div className="bg-warning/10 px-3.5 py-2 text-xs text-warning">
            {t(lang, 'settings.physicsNativeWarn')}
          </div>
        )}
        {physicsBackend === 1 && (
          <div className="bg-muted/35 px-3.5 py-2 text-xs text-muted-foreground">
            {t(lang, 'settings.physicsBuiltinHint')}
          </div>
        )}
      </PropertySection>

      {/* Keyboard Shortcuts (Progressive disclosure) */}
      <CollapsiblePropertySection moduleId="shortcuts"
        title={t(lang, 'settings.shortcutsTitle')}
        defaultOpen
        summary={t(lang, 'settings.shortcutsSummary', {
          hotkeys: HOTKEY_ROWS.length,
          panel: PANEL_SHORTCUTS.length,
        })}
      >
        <div className="space-y-3.5">
          <div className="overflow-hidden rounded-md border bg-background/60">
            <Table>
              <TableHeader>
                <TableRow>
                  <TableHead className="w-[120px]">{t(lang, 'settings.hotkeyColKey')}</TableHead>
                  <TableHead className="w-[170px]">{t(lang, 'settings.hotkeyColAction')}</TableHead>
                  <TableHead>{t(lang, 'settings.hotkeyColScope')}</TableHead>
                </TableRow>
              </TableHeader>
              <TableBody>
                {HOTKEY_ROWS.map((row) => (
                  <TableRow key={row.key}>
                    <TableCell>
                      <kbd className="rounded border border-border bg-muted px-1.5 py-0.5 font-mono text-xs text-primary">
                        {row.key}
                      </kbd>
                    </TableCell>
                    <TableCell className="text-sm font-medium">{t(lang, row.labelKey)}</TableCell>
                    <TableCell className="text-xs text-muted-foreground">{t(lang, row.descKey)}</TableCell>
                  </TableRow>
                ))}
              </TableBody>
            </Table>
          </div>

          <div className="space-y-1.5">
            <p className="text-xs font-medium text-muted-foreground">{t(lang, 'settings.panelShortcutsLabel')}</p>
            <div className="overflow-hidden rounded-md border bg-background/60">
              <Table>
                <TableBody>
                  {PANEL_SHORTCUTS.map((item) => (
                    <TableRow key={item.key}>
                      <TableCell className="w-[140px]">
                        <kbd className="rounded border border-border bg-muted px-1.5 py-0.5 font-mono text-xs text-foreground">
                          {item.key}
                        </kbd>
                      </TableCell>
                      <TableCell className="text-xs text-muted-foreground">{t(lang, item.descKey)}</TableCell>
                    </TableRow>
                  ))}
                </TableBody>
              </Table>
            </div>
          </div>
        </div>
      </CollapsiblePropertySection>

      {capabilities.includes('settings.folders') && <LibraryFolders />}
      {/* Workspace & Developer Options */}
      <PropertySection moduleId="workspace" title={t(lang, 'settings.workspaceTitle')}>
        <PropertyRow
          label={t(lang, 'settings.motionsRoot')}
          description={<code className="font-mono text-xs">{motionsRoot || 'gakumas-local/motions'}</code>}
        >
          <Button
            variant="outline"
            size="sm"
            className="h-8 text-xs"
            disabled={!openFolderSupported}
            onClick={() => void motionStore.openLibraryFolder()}
          >
            <RiFolderOpenFill className="size-3.5" />
            {t(lang, 'settings.openFolder')}
          </Button>
        </PropertyRow>

        <PropertyRow
          label={t(lang, 'settings.rebakeLabel')}
          description={
            rebakeStatus ? (
              <span role="status" className="whitespace-pre-line">
                {rebakeStatus.errorDetail || rebakeStatus.statusText}
              </span>
            ) : t(lang, playbackBlocksRebake ? 'settings.rebakeStop' : 'settings.rebakeRecommended')
          }
        >
          {!rebakeSupported && <PendingBadge />}
          {(rebakeStatus?.finished || previousRebakeResult) && (
            <Button variant="outline" size="sm" disabled={maintenanceBusy || importProgress?.active}
              onClick={() => motionStore.showRebakeResult()}>
              {t(lang, 'settings.rebakeViewResult')}
            </Button>
          )}
          <Button variant="outline" size="sm" disabled={!canRebake} onClick={() => setRebakeOpen(true)}>
            {t(lang, 'settings.rebakeAction')}
          </Button>
        </PropertyRow>
        <AlertDialog open={rebakeOpen} onOpenChange={setRebakeOpen}>
          <AlertDialogContent className="max-h-[calc(100%-2rem)] w-[calc(100%-2rem)] overflow-y-auto rounded-lg">
            <AlertDialogHeader>
              <AlertDialogTitle>{t(lang, 'settings.rebakeTitle')}</AlertDialogTitle>
              <AlertDialogDescription className="space-y-3">
                <strong className="block rounded-md border border-destructive/30 bg-destructive/10 px-3 py-2 text-foreground">
                  {t(lang, 'settings.rebakeIrreversible')}
                </strong>
                <span className="block">{t(lang, 'settings.rebakeConfirm')}</span>
              </AlertDialogDescription>
            </AlertDialogHeader>
            <AlertDialogFooter>
              <AlertDialogCancel>{t(lang, 'app.cancel')}</AlertDialogCancel>
              <AlertDialogAction
                className="border border-destructive/70 bg-destructive/20 text-foreground hover:bg-destructive/30"
                disabled={!canRebake}
                onClick={() => {
                  setRebakeOpen(false)
                  void motionStore.rebakeLibrary()
                }}
              >
                {t(lang, 'settings.rebakeStart')}
              </AlertDialogAction>
            </AlertDialogFooter>
          </AlertDialogContent>
        </AlertDialog>

        <PropertyRow label={t(lang, 'settings.developerMode')} htmlFor="developer-mode">
          <span className="rounded-[4px] border border-border bg-muted/60 px-1.5 py-0.5 font-mono text-micro text-muted-foreground">
            {bridgeKind} {pluginVersion || ''}
          </span>
          <Switch
            id="developer-mode"
            checked={developerMode}
            onCheckedChange={(checked) => motionStore.setDeveloperMode(checked)}
          />
        </PropertyRow>
        {developerMode && <StudioFocusSettings />}
      </PropertySection>
    </div>
  )
}
