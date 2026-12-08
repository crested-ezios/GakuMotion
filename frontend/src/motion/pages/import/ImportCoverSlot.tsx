import * as React from 'react'
import { RiDeleteBinLine, RiImageEditFill } from '@remixicon/react'
import { Button } from '@/components/ui/button'
import { cn } from '@/lib/utils'
import { t } from '../../i18n'
import { motionStore, useMotionLanguage, type ImportFormState } from '../../store'
import { isSupportedImageExtension } from '../../validation'
import { AlbumCover } from '../../components/AlbumCover'

export function ImportCoverSlot({ form }: { form: ImportFormState }) {
  const lang = useMotionLanguage()
  const [coverDragOver, setCoverDragOver] = React.useState(false)

  const resolvedCoverPreview =
    form.coverMode === 'clear'
      ? ''
      : form.coverMode === 'custom'
        ? form.coverDataUri
        : form.audioProbe?.hasCover && form.audioProbe.coverDataUri
          ? form.audioProbe.coverDataUri
          : form.coverDataUri

  const handleCoverDrop = (event: React.DragEvent<HTMLDivElement>) => {
    event.preventDefault()
    setCoverDragOver(false)
    const file = event.dataTransfer.files?.[0]
    if (!file) return
    if (!file.type.startsWith('image/') && !isSupportedImageExtension(file.name)) return
    const reader = new FileReader()
    reader.onload = () => {
      if (typeof reader.result === 'string' && reader.result.startsWith('data:image/')) {
        motionStore.openCoverEditorForImport()
        motionStore.setCoverEditorImageUri(reader.result)
      }
    }
    reader.readAsDataURL(file)
  }

  return (
    <div
      onDragOver={(event) => {
        event.preventDefault()
        setCoverDragOver(true)
      }}
      onDragLeave={() => setCoverDragOver(false)}
      onDrop={handleCoverDrop}
      data-testid="import-cover-slot"
      className={cn(
        'flex flex-wrap items-center gap-3 rounded-lg border bg-card p-3 transition-colors',
        coverDragOver ? 'border-primary bg-primary/5' : 'border-border',
      )}
    >
      <button
        type="button"
        onClick={() => motionStore.openCoverEditorForImport()}
        className="relative size-14 shrink-0 overflow-hidden rounded-md border border-border/70 bg-muted/40 transition-opacity hover:opacity-90"
        title={t(lang, 'transport.editCoverTitle')}
      >
        <AlbumCover
          src={resolvedCoverPreview}
          imgTestId="import-slot-cover-img"
          defaultTestId="import-slot-default-cover"
        />
      </button>
      <div className="min-w-0 flex-1 space-y-0.5">
        <div className="text-base font-medium text-foreground">{t(lang, 'import.coverSlotTitle')}</div>
        <p className="text-xs text-muted-foreground">
          {form.coverMode === 'custom'
            ? t(lang, 'import.coverCustom')
            : form.coverMode === 'clear'
              ? t(lang, 'import.coverClear')
              : resolvedCoverPreview
                ? t(lang, 'import.coverEmbedded')
                : t(lang, 'import.coverOptional')}
        </p>
      </div>
      <div className="flex shrink-0 items-center gap-1.5">
        <Button
          type="button"
          variant="outline"
          size="sm"
          className="h-8 text-xs"
          onClick={() => motionStore.openCoverEditorForImport()}
          data-testid="import-edit-cover-btn"
        >
          <RiImageEditFill className="size-3.5" />
          {t(lang, 'import.coverEditBtn')}
        </Button>
        {(resolvedCoverPreview || form.coverMode === 'custom') && (
          <Button
            type="button"
            variant="ghost"
            size="sm"
            className="h-8 px-2 text-xs text-muted-foreground hover:text-destructive"
            onClick={() => motionStore.setImportCover('clear', '')}
          >
            <RiDeleteBinLine className="size-3.5" />
            {t(lang, 'import.coverClearBtn')}
          </Button>
        )}
      </div>
    </div>
  )
}
