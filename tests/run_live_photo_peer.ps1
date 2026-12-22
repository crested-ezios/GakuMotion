# Run in an x64 MSVC developer shell.
$ErrorActionPreference = 'Stop'
$src = Join-Path $PSScriptRoot 'live_photo_peer.cpp'
$dir = Join-Path $PSScriptRoot '../build/photo-peer/mock'
New-Item -ItemType Directory -Force $dir | Out-Null
Push-Location $dir
try {
    $flags = @('/nologo', '/std:c++20', '/EHsc', '/MD')
    & cl.exe @flags /LD /DMOCK_PLUGIN $src /Fe:GakuMotion.dll
    if ($LASTEXITCODE) { throw 'Motion mock build failed' }
    & cl.exe @flags /LD /DMOCK_PLUGIN /DVRIFY_LIVE_PHOTO $src /Fe:GakuVRify.dll
    if ($LASTEXITCODE) { throw 'VR mock build failed' }
    & cl.exe @flags $src /Fe:test.exe
    if ($LASTEXITCODE) { throw 'Peer test build failed' }
    & ./test.exe
    if ($LASTEXITCODE) { throw 'Peer tests failed' }
} finally { Pop-Location }
