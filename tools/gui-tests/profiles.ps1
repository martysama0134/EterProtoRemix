# GUI profile switching, run hidden through tools/gui-test.ps1 (no real input, focus or user settings).
#   .\tools\gui-tests\profiles.ps1 [-Release] [-Keep]
# Seeds a temp folder with the golden r156 txt and a workspace profile (schemas\my-custom.json extending r156),
# then checks: a compatible switch writes "schema" and reloads; an incompatible one (r207) offers a conversion and
# Cancel changes nothing; with unsaved edits the Save/Discard/Cancel prompt comes first and Cancel keeps everything; a read-only
# eterproto.json is refused; a second run opens with the saved profile. Coordinates are for the default 1400x860 window.
param([switch]$Release, [switch]$Keep)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$work = Join-Path ([IO.Path]::GetTempPath()) ("eterproto-gui-profiles-" + [Guid]::NewGuid().ToString('N').Substring(0, 8))
$cli = Join-Path $repo ("build\x64\{0}\eterproto-cli.exe" -f ($(if ($Release) { 'Release' } else { 'Debug' })))
$ws = Join-Path $work 'ws'
New-Item -ItemType Directory -Force (Join-Path $ws 'schemas') | Out-Null
Copy-Item (Join-Path $repo 'golden\r156\input\*.txt') $ws
Set-Content -Encoding ascii (Join-Path $ws 'schemas\my-custom.json') '{"eterproto": 1, "extends": "r156", "description": "r156 with my notes"}'
$config = Join-Path $ws 'eterproto.json'

function Run-Steps([string]$name, [string]$steps) {
    $script = Join-Path $work "$name.txt"
    Set-Content -Encoding ascii $script ($steps.Replace('{WORK}', $work).Replace('{CONFIG}', $config))
    $flags = @{ Script = $script; Folder = $ws }
    if ($Release) { $flags.Release = $true }
    & (Join-Path $repo 'tools\gui-test.ps1') @flags | Out-Host
    if ($LASTEXITCODE) { throw "$name failed (exit $LASTEXITCODE); see $script.log" }
}

# Profile combo at (1025, 11); its list: my-custom 41, r156 63, r199 85, r207 107.
# Unsaved-changes prompt: Save 563, Discard 699, Cancel 835 at y 459.
Run-Steps 'switch' @"
frames 20
key ctrl+e
frames 5
shot {WORK}\1-default.png
click 1025 11
frames 5
shot {WORK}\1b-profile-list.png
click 980 41
frames 30
shot {WORK}\2-my-custom.png
exec findstr my-custom "{CONFIG}"
click 1025 11
frames 5
click 980 107
frames 10
shot {WORK}\3-r207-convert-prompt.png
key escape
frames 5
exec findstr my-custom "{CONFIG}"
exec cmd /c if exist "$ws\item_proto.txt.bak-*" exit 1
move 30 227
frames 3
click 30 227
frames 10
click 1124 502
frames 5
click 1025 11
frames 5
click 980 63
frames 10
shot {WORK}\4-unsaved-prompt.png
key escape
frames 5
exec findstr my-custom "{CONFIG}"
exec attrib +r "{CONFIG}"
click 1025 11
frames 5
click 980 63
frames 10
click 699 459
frames 10
shot {WORK}\5-read-only-refused.png
key enter
frames 5
exec findstr my-custom "{CONFIG}"
key ctrl+z
frames 5
close
"@
Run-Steps 'restart' @'
frames 20
shot {WORK}\6-restart.png
exec attrib -r "{CONFIG}"
close
'@

# Converting: a profile whose columns differ offers to convert the txt files; Convert writes them (with .bak copies),
# saves "schema" and reloads. Fresh r156 folder, so the list is r156 41, r199 63, r207 85; Convert at (408, 600).
$convert = Join-Path $work 'convert'
New-Item -ItemType Directory -Force $convert | Out-Null
Copy-Item (Join-Path $repo 'golden\r156\input\*.txt') $convert
$ws = $convert
$config = Join-Path $convert 'eterproto.json'
Run-Steps 'convert' @"
frames 20
click 1025 11
frames 5
click 980 63
frames 30
shot {WORK}\9-convert-prompt.png
click 408 600
frames 60
shot {WORK}\10-converted.png
exec findstr r199 "{CONFIG}"
exec findstr MASK_TYPE "$convert\item_proto.txt"
exec dir /b "$convert\item_proto.txt.bak-*"
close
"@

# The <proto>_proto* binary in $dir whose records are $layout (file names don't say which struct a file has).
function Find-Sample([string]$dir, [string]$proto, [string]$layout) {
    $probe = Join-Path $work 'probe'
    foreach ($file in Get-ChildItem $dir -File -Filter "$($proto)_proto*" | Where-Object { -not $_.Extension }) {
        Remove-Item -Recurse -Force $probe -ErrorAction SilentlyContinue
        New-Item -ItemType Directory $probe | Out-Null
        Copy-Item $file.FullName (Join-Path $probe "$($proto)_proto")
        $report = (& $cli unpack $proto --schema r199 --in $probe --out $probe --json 2>$null | Out-String) | ConvertFrom-Json
        if ($report.protos[0].layout -eq $layout) { return $file.FullName }
    }
    return $null
}

# Optional: an r199 txt folder made from a real v24 sample, when ETERPROTO_SAMPLES_V24 points at the locale folder.
$sample = if ($env:ETERPROTO_SAMPLES_V24) { Join-Path $env:ETERPROTO_SAMPLES_V24 'de' } else { '' }
$mobSample = if ($sample) { Find-Sample $sample 'mob' 'r288' } else { $null }
$itemSample = if ($sample) { Find-Sample $sample 'item' 'r199' } else { $null }
if ($mobSample -and $itemSample) {
    $v24 = Join-Path $work 'v24'
    New-Item -ItemType Directory -Force $v24 | Out-Null
    Copy-Item $mobSample (Join-Path $v24 'mob_proto')
    Copy-Item $itemSample (Join-Path $v24 'item_proto')
    Set-Content -Encoding ascii (Join-Path $v24 'eterproto.json') '{"schema": "r199", "codepage": "de"}'
    & $cli unpack all --in $v24 --out $v24 | Out-Host
    if ($LASTEXITCODE) { throw "unpacking the sample failed (exit $LASTEXITCODE)" }
    $ws = $v24
    Run-Steps 'v24' @'
frames 20
shot {WORK}\7-v24-item.png
move 292 58
frames 3
click 292 58
frames 10
shot {WORK}\8-v24-mob.png
close
'@
}

Write-Host "screenshots in $work"
if (-not $Keep) { Write-Host '(use -Keep to look at them; folder left in place for inspection either way)' }
