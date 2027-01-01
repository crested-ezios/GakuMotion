// SPDX-License-Identifier: MIT
// Resolve notices from the exact dependencies used to build this release.
import { readFileSync, readdirSync, realpathSync } from 'node:fs'
import { join, resolve, sep } from 'node:path'

const root = resolve(import.meta.dirname, '..')
const read = path => JSON.parse(readFileSync(path, 'utf8').replace(/^\uFEFF/, ''))
const licenses = []
const ui = join(root, 'frontend')
const lock = read(join(ui, 'package-lock.json'))
const css = new Set(['node_modules/tailwindcss', 'node_modules/tailwindcss-animate'])
for (const [path, dependency] of Object.entries(lock.packages)) {
  if (!path || (dependency.dev && !css.has(path))) continue
  const name = path.slice('node_modules/'.length)
  if (!/^node_modules\/(?:@[\w.-]+\/)?[\w.-]+$/.test(path)) {
    throw new Error('Review the license path for ' + path)
  }
  const directory = realpathSync(join(ui, path))
  if (!directory.startsWith(realpathSync(join(ui, 'node_modules')) + sep)) {
    throw new Error('Refusing a linked dependency: ' + name)
  }
  const { version } = read(join(directory, 'package.json'))
  if (version !== dependency.version) throw new Error('Reinstall locked version of ' + name)
  const file = name === '@remixicon/react' && version === '4.9.0'
    ? join(ui, 'licenses', 'RemixIcon.txt')
    : join(directory, readdirSync(directory).find(file => /^licen[cs]e(?:\.\w+)?$/i.test(file)) ?? 'LICENSE')
  licenses.push({ source: file, target: 'licenses/ui/' + name + '-' + version + '.txt' })
}

const assets = read(join(root, 'build/obj/nativeaot/obj/GakuMotion.VmdImporter.Native/project.assets.json'))
const compiler = Object.values(assets.libraries).find(({ path }) =>
  /^runtime\.win-x64\.microsoft\.dotnet\.ilcompiler\/\d+\.\d+\.\d+$/.test(path))
if (!compiler) throw new Error('Build the Windows x64 NativeAOT importer before packaging')
const nuget = Object.keys(assets.packageFolders).find(folder => {
  try {
    return readdirSync(join(folder, compiler.path)).includes('LICENSE.TXT')
  } catch (error) {
    if (error.code !== 'ENOENT') throw error
    return false
  }
})
if (!nuget) throw new Error('Restore NativeAOT packages before packaging')
for (const file of ['LICENSE.TXT', 'THIRD-PARTY-NOTICES.TXT']) {
  licenses.push({ source: join(nuget, compiler.path, file), target: 'licenses/' + compiler.path + '/' + file })
}
// Keep paths lossless in Windows PowerShell 5.1, regardless of console code page.
process.stdout.write(JSON.stringify(licenses).replace(/[^\x20-\x7e]/g,
  char => '\\u' + char.charCodeAt(0).toString(16).padStart(4, '0')))
