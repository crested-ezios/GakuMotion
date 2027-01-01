import { useEffect, useState } from 'react'
import { RiFolderAddLine, RiFolderLine, RiCloseLine } from '@remixicon/react'
import { Button } from '@/components/ui/button'
import { getMotionBridge } from '../bridge'
import { useMotionLanguage } from '../store'
import { PropertySection } from './PropertyGroup'

export function LibraryFolders() {
  const lang = useMotionLanguage()
  const tr = (cn: string, en: string, ja: string, tw = cn) =>
    lang === 'en' ? en : lang === 'ja' ? ja : lang === 'zh-TW' ? tw : cn
  const [paths, setPaths] = useState<string[]>([])
  const [draft, setDraft] = useState('')
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState('')
  async function change(op: 'list' | 'add' | 'remove', path?: string) {
    const bridge = getMotionBridge()
    if (!bridge) return
    setBusy(true)
    try {
      const result = await bridge.request('settings.folders', { op, path })
      setPaths(result.folders)
      if (op === 'add') setDraft('')
      setError('')
    } catch (ex) { setError(String(ex)) } finally { setBusy(false) }
  }
  useEffect(() => { void change('list') }, [])
  const title = tr('外部曲库', 'Library folders', '外部フォルダ', '外部曲庫')
  return <PropertySection moduleId="folders" title={title} actions={<span className="text-xs tabular-nums text-muted-foreground">{paths.length} / 32</span>}>
    <div className="space-y-3 px-3.5 py-3">
      {paths.map(path => <div key={path} className="flex items-center gap-2">
        <RiFolderLine className="size-4 shrink-0 text-primary" />
        <span title={path} className="flex-1 truncate text-sm">{path}</span>
        <Button variant="ghost" size="icon" className="size-7" disabled={busy}
          aria-label={tr('移除', 'Remove', '解除') + ' ' + path} onClick={() => void change('remove', path)}><RiCloseLine className="size-4" /></Button>
      </div>)}
      <form className="flex gap-2" onSubmit={event => { event.preventDefault(); if (!busy && draft.trim()) void change('add', draft.trim()) }}>
        <input value={draft} aria-label={title} placeholder={tr('粘贴完整文件夹路径', 'Paste an absolute folder path', 'フォルダの絶対パス', '貼上完整資料夾路徑')}
          className="min-w-0 flex-1 rounded-md border bg-background px-3 text-sm focus-visible:outline-primary"
          onChange={e => setDraft(e.target.value)} />
        <Button type="submit" size="sm" disabled={busy || !draft.trim() || paths.length >= 32}>
          <RiFolderAddLine className="size-4" />{tr('添加目录', 'Add folder', '追加', '新增目錄')}
        </Button>
      </form>
      <p className="text-xs text-muted-foreground">{tr('添加后自动扫描。移除只取消关联，原文件和转换缓存都会保留。', 'Scans automatically. Removing a link keeps the files and cache.', '追加後に自動検索。解除しても元ファイルとキャッシュは保持します。', '加入後自動掃描。移除會保留原檔和快取。')}</p>
      {error && <p role="alert" className="text-xs text-destructive">{error}</p>}
    </div>
  </PropertySection>
}
