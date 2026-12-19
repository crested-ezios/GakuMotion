import { RiShieldKeyholeFill, RiWrenchFill } from '@remixicon/react'
import { Alert, AlertDescription, AlertTitle } from '@/components/ui/alert'
import { Switch } from '@/components/ui/switch'
import { t } from '../i18n'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'
import { StageReplacementTab, StudioTab } from '../pages/DeveloperPage'
import { PerformanceControls } from './PerformanceControls'
import { MotionStatusBar } from './MotionStatusBar'
import { CollapsiblePropertySection, PropertyRow, PropertySection } from './PropertyGroup'
import { UnsupportedPanel } from './Unsupported'

// injectionAllowed=false replaces the whole shell (no sidebar/transport), but
// keeps the status bar and the developer options, exactly like GkGuiOverlay.
export function PermissionGate() {
  const permission = useMotionStore((state) => state.permission)
  const developerMode = useMotionStore((state) => state.developerMode)
  const stage = useMotionStore((state) => state.stage)
  const capabilities = useMotionStore((state) => state.capabilities)
  const lang = useMotionLanguage()
  const replacementSupported = capabilities.includes('stage.setLoadReplacement')
  const studioSupported = capabilities.includes('studio.set')

  const blockedNotice = (
    <Alert variant="destructive" className="rounded-lg p-4">
      <RiShieldKeyholeFill className="size-4" />
      <AlertTitle className="text-md font-semibold">{t(lang, 'perm.title')}</AlertTitle>
      <AlertDescription className="mt-1 text-sm leading-relaxed">
        {permission.notice || t(lang, 'perm.defaultNotice')}
      </AlertDescription>
    </Alert>
  )
  return (
    <div className="flex h-full w-full flex-col overflow-hidden bg-background" data-testid="permission-gate">
      <MotionStatusBar />
      <div className="min-h-0 flex-1 overflow-y-auto px-6 py-5">
        <div className="mx-auto max-w-3xl space-y-4">
          {capabilities.includes('performance.get') && capabilities.includes('performance.control')
            ? <PerformanceControls transportOnly fallback={blockedNotice} />
            : blockedNotice}

          {stage.settings.loadReplacementKey !== '' && (
            <div className="rounded-lg border border-warning/40 bg-warning/5 px-3.5 py-2.5 text-xs text-muted-foreground">
              {t(lang, 'perm.retainedStage', { key: stage.settings.loadReplacementKey })}
            </div>
          )}

          <CollapsiblePropertySection
            title={t(lang, 'perm.devOptions')}
            summary={<RiWrenchFill className="size-3.5 text-muted-foreground" />}
            bodyClassName="space-y-3 p-0"
          >
            <PropertyRow label={t(lang, 'perm.devMode')} htmlFor="permission-developer-mode">
              <Switch
                id="permission-developer-mode"
                checked={developerMode}
                onCheckedChange={(checked) => motionStore.setDeveloperMode(checked)}
              />
            </PropertyRow>

            {developerMode && (
              <div className="space-y-3 border-t border-border/60 p-3.5">
                {replacementSupported ? (
                  <PropertySection title={t(lang, 'perm.stageReplacement')} bodyClassName="p-3.5">
                    <StageReplacementTab />
                  </PropertySection>
                ) : (
                  <UnsupportedPanel
                    title={t(lang, 'perm.stageReplacement')}
                    methods={['stage.setLoadReplacement']}
                  />
                )}
                {studioSupported ? (
                  <PropertySection title={t(lang, 'perm.studioTitle')} bodyClassName="p-3.5">
                    <StudioTab />
                  </PropertySection>
                ) : (
                  <UnsupportedPanel
                    title={t(lang, 'perm.studioTitle')}
                    methods={['studio.*']}
                  />
                )}
              </div>
            )}
          </CollapsiblePropertySection>
        </div>
      </div>
    </div>
  )
}
