# GUI start screen, recent list, Tools > Pack / Export SQL and File > New workspace, run hidden through tools/gui-test.ps1
# (no real input, focus or user settings).
#   .\tools\gui-tests\start.ps1 [-Release] [-Keep]
# Checks: a theme swatch on the start screen switches the colours at once; the start screen's edit choice turns the edit panel on; its Open folder button opens a folder; after File > Close the folder is in the recent list and a
# click there opens it again; Tools > Pack writes item_proto / mob_proto and Tools > Export SQL the .sql files; Ctrl+N
# makes a workspace of another profile (r207) with empty txt files, Insert adds a row, Save and Ctrl+P
# write it. Coordinates are for the default 1400x860 window.
param([switch]$Release, [switch]$Keep)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$work = Join-Path ([IO.Path]::GetTempPath()) ("eterproto-gui-start-" + [Guid]::NewGuid().ToString('N').Substring(0, 8))
$golden = Join-Path $repo 'golden\r156\input'

function Run-Steps([string]$name, [string]$folder, [string]$steps) {
    $script = Join-Path $work "$name.txt"
    Set-Content -Encoding ascii $script $steps.Replace('{WORK}', $work)
    $flags = @{ Script = $script }
    if ($folder) { $flags.Folder = $folder }
    if ($Release) { $flags.Release = $true }
    & (Join-Path $repo 'tools\gui-test.ps1') @flags | Out-Host
    if ($LASTEXITCODE) { throw "$name failed (exit $LASTEXITCODE); see $script.log" }
}

New-Item -ItemType Directory -Force (Join-Path $work 'ws') | Out-Null
Copy-Item (Join-Path $golden '*.txt') (Join-Path $work 'ws')

# Start screen buttons at y 158: Open folder 357, Open file 585, New workspace 813, Unpack client locales 1041.
# Edit cells: In the grid 326 249, In the grid + edit panel 424 249. Theme swatches at y 410: Dark 368, Slate 511,
# Amber 654, Light 797, Black 940, Neon Noir 1084.
# File > Close at 65 158; the first recent row at 600 328. Tools: Pack at 170 78, Export SQL at 170 98.
# New workspace form: Browse at 940 347, profile list at 665 393 with r207 at 460 460; Enter creates.
Run-Steps 'start' $null @'
frames 20
shot {WORK}\1-start.png
move 511 410
frames 3
click 511 410
frames 5
shot {WORK}\1-slate.png
exec powershell -NoProfile -Command "Add-Type -AssemblyName System.Drawing; $b = [Drawing.Bitmap]::FromFile('{WORK}\1-slate.png'); $p = $b.GetPixel(5, 600); if ($p.R -ne 0x1d -or $p.G -ne 0x21 -or $p.B -ne 0x25) { exit 1 }"
click 940 410
frames 5
shot {WORK}\1-black.png
exec powershell -NoProfile -Command "Add-Type -AssemblyName System.Drawing; $b = [Drawing.Bitmap]::FromFile('{WORK}\1-black.png'); $p = $b.GetPixel(5, 600); if ($p.R -ne 0x1e -or $p.G -ne 0x1e -or $p.B -ne 0x1e) { exit 1 }"
click 1084 410
frames 5
shot {WORK}\1-neonnoir.png
exec powershell -NoProfile -Command "Add-Type -AssemblyName System.Drawing; $b = [Drawing.Bitmap]::FromFile('{WORK}\1-neonnoir.png'); $p = $b.GetPixel(5, 600); if ($p.R -ne 0x14 -or $p.G -ne 0x11 -or $p.B -ne 0x18) { exit 1 }"
click 511 410
frames 5
click 424 249
frames 5
pick {WORK}\ws
click 357 158
frames 30
shot {WORK}\1-panel.png
click 20 11
frames 5
click 65 158
frames 10
shot {WORK}\2-recent.png
move 600 328
frames 3
click 600 328
frames 30
click 139 11
frames 5
click 170 78
frames 30
shot {WORK}\3-packed.png
key enter
frames 5
exec cmd /c if not exist "{WORK}\ws\item_proto" exit 1
exec cmd /c if not exist "{WORK}\ws\mob_proto" exit 1
click 139 11
frames 5
click 170 98
frames 30
key enter
frames 5
exec findstr /b /c:"INSERT INTO" "{WORK}\ws\item_proto.sql"
exec findstr /b /c:"INSERT INTO" "{WORK}\ws\mob_proto.sql"
key ctrl+n
frames 10
pick {WORK}\new
click 940 347
frames 5
click 665 393
frames 10
click 460 460
frames 10
shot {WORK}\4-new-form.png
key enter
frames 30
shot {WORK}\5-new-opened.png
exec findstr r207 "{WORK}\new\eterproto.json"
key insert
frames 10
key ctrl+shift+s
frames 30
exec powershell -NoProfile -Command "if (-not (Select-String -Path '{WORK}\new\item_proto.txt' -Pattern '^1\t' -Quiet)) { exit 1 }"
key ctrl+p
frames 30
shot {WORK}\6-new-packed.png
key enter
frames 5
exec cmd /c if not exist "{WORK}\new\item_proto" exit 1
close
'@

Write-Host "screenshots in $work"
if (-not $Keep) { Write-Host '(use -Keep to look at them; folder left in place for inspection either way)' }
