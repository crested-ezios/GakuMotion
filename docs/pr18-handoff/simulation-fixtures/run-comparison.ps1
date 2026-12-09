#Requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$Repository,
    [Parameter(Mandatory)][string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$repositoryPath = (Resolve-Path -LiteralPath $Repository).ProviderPath
$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
$compiler = (Get-Command cl.exe -CommandType Application).Source
$runPath = Join-Path $outputPath ("run-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $runPath | Out-Null

$references = [ordered]@{
    dev = '9cec5304ad634da9e0fab3a07acb087684f5d9c4'
    pr = 'dc84c72ac4f3c2d8771697670f8f115ad6493c55'
}
$programs = @('pure_solver', 'contact_compare', 'static-root')
Push-Location -LiteralPath $runPath
try {
    foreach ($reference in $references.GetEnumerator()) {
        $snapshot = Join-Path $runPath $reference.Key
        $archive = "$snapshot.zip"
        & git -C $repositoryPath archive '--format=zip' "--output=$archive" $reference.Value src include deps
        if ($LASTEXITCODE -ne 0) {
            throw "Cannot export $($reference.Key) at $($reference.Value). Fetch the historical refs from README.md."
        }
        Expand-Archive -LiteralPath $archive -DestinationPath $snapshot
        foreach ($program in $programs) {
            $name = "$program-$($reference.Key)"
            $objects = Join-Path $runPath "$name-objects"
            $exe = Join-Path $runPath "$name.exe"
            New-Item -ItemType Directory -Path $objects | Out-Null
            $options = @('/nologo', '/std:c++20', '/utf-8', '/O2', '/EHsc', '/MT',
                "/I$snapshot/src", "/I$snapshot/include", "/I$snapshot/deps/KineTexture/src",
                "/Fo$objects/", "/Fe$exe", (Join-Path $PSScriptRoot "$program.cpp"))
            if ($reference.Key -eq 'pr') {
                $options += '/DPR18_ANALYTIC'
            } elseif ($program -ne 'static-root') {
                $options += @("/I$snapshot/deps/ozz-animation/include", "$snapshot/src/GkOzzTwoBoneIk.cpp",
                    "/Tp$snapshot/deps/ozz-animation/src/animation/runtime/ik_two_bone_job.cc")
            }
            & $compiler @options > "$name-build.log"
            if ($LASTEXITCODE -ne 0) {
                throw "Failed to build $name. See $name-build.log in $runPath."
            }
            & $exe | Set-Content -LiteralPath "$name.csv" -Encoding utf8
            if ($LASTEXITCODE -ne 0) {
                throw "Fixture assertions failed for $name. See $name.csv in $runPath."
            }
            $rows = (Import-Csv -LiteralPath "$name.csv" | Measure-Object).Count
            $expectedRows = switch ($program) {
                pure_solver { 5 }
                contact_compare { 1000 }
                static-root { 13 }
            }
            if ($rows -ne $expectedRows) {
                throw "Expected $expectedRows rows in $name; got $rows."
            }
            "$name sha=$($reference.Value) rows=$rows"
        }
    }
    "Results: $runPath"
} finally {
    Pop-Location
}
