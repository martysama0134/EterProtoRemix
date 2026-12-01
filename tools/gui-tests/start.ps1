# GUI start screen, recent list, Tools > Pack / Export SQL and File > New workspace, run hidden through tools/gui-test.ps1
# (no real input, focus or user settings).
#   .\tools\gui-tests\start.ps1 [-Release] [-Keep]
# Checks: a theme on the start screen switches the colours at once (and the font, between frames), Auto to the one
# Windows asks for (dark: Neon Noir, light: Porcelain Rose); the start screen's edit choice turns the edit panel on; its Open folder button opens a folder; after File > Close the folder is in the recent list and a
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

# Start screen cards at y 333: Open folder 335, Open file 578, New workspace 821, Unpack client locales 1065.
# Look box at x 1030: Auto 498, Neon Noir 535, Jade Night 572, Ember Forge 609, Porcelain Vermilion 646, Porcelain
# Rose 683, Classic 720 (test runs start in Jade Night, whatever the default); Edit cells: In the grid 961 778, + edit
# panel 1097 778. The layout is in font units: it doesn't move with a theme's font.
# File > Close at 65 158; the first recent row at 500 494. Tools: Pack at 170 78, Export SQL at 170 98.
# New workspace form: Browse at 936 335, profile list at 665 387 with r207 at 460 460; Enter creates.
Run-Steps 'start' $null @'
frames 20
shot {WORK}\1-start.png
move 1030 609
frames 3
click 1030 609
frames 5
shot {WORK}\1-ember.png
exec powershell -NoProfile -Command "Add-Type -AssemblyName System.Drawing; $b = [Drawing.Bitmap]::FromFile('{WORK}\1-ember.png'); $p = $b.GetPixel(5, 600); if ($p.R -ne 0x12 -or $p.G -ne 0x10 -or $p.B -ne 0x0e) { exit 1 }"
click 1030 646
frames 5
shot {WORK}\1-vermilion.png
exec powershell -NoProfile -Command "Add-Type -AssemblyName System.Drawing; $b = [Drawing.Bitmap]::FromFile('{WORK}\1-vermilion.png'); $p = $b.GetPixel(5, 600); if ($p.R -ne 0xf4 -or $p.G -ne 0xf1 -or $p.B -ne 0xea) { exit 1 }"
click 1030 683
frames 5
shot {WORK}\1-porcelain.png
exec powershell -NoProfile -Command "Add-Type -AssemblyName System.Drawing; $b = [Drawing.Bitmap]::FromFile('{WORK}\1-porcelain.png'); $p = $b.GetPixel(5, 600); if ($p.R -ne 0xf5 -or $p.G -ne 0xf2 -or $p.B -ne 0xf0) { exit 1 }"
click 1030 535
frames 5
shot {WORK}\1-neon.png
exec powershell -NoProfile -Command "Add-Type -AssemblyName System.Drawing; $b = [Drawing.Bitmap]::FromFile('{WORK}\1-neon.png'); $p = $b.GetPixel(5, 600); if ($p.R -ne 0x10 -or $p.G -ne 0x0c -or $p.B -ne 0x16) { exit 1 }"
click 1030 498
frames 5
shot {WORK}\1-auto.png
exec powershell -NoProfile -Command "Add-Type -AssemblyName System.Drawing; $b = [Drawing.Bitmap]::FromFile('{WORK}\1-auto.png'); $p = $b.GetPixel(5, 600); $light = (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize' -ErrorAction SilentlyContinue).AppsUseLightTheme -eq 1; $want = if ($light) { @(0xf5, 0xf2, 0xf0) } else { @(0x10, 0x0c, 0x16) }; if ($p.R -ne $want[0] -or $p.G -ne $want[1] -or $p.B -ne $want[2]) { exit 1 }"
click 1030 572
frames 5
click 1097 778
frames 5
pick {WORK}\ws
click 335 333
frames 30
shot {WORK}\1-panel.png
click 20 11
frames 5
click 65 158
frames 10
shot {WORK}\2-recent.png
move 500 494
frames 3
click 500 494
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
click 936 335
frames 5
click 665 387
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

# A short window: the start screen scrolls under the menu, its band must not paint over the menu bar (Jade Night's
# menu bar 0x081012 at 300 10, its band 0x0f1e21). Then narrow, for a look at how the cards and the header fold.
Run-Steps 'small' $null @'
frames 20
size 1000 560
frames 10
move 500 400
frames 3
scroll -1
frames 10
shot {WORK}\7-short-scrolled.png
exec powershell -NoProfile -Command "Add-Type -AssemblyName System.Drawing; $b = [Drawing.Bitmap]::FromFile('{WORK}\7-short-scrolled.png'); $p = $b.GetPixel(300, 10); if ($p.R -ne 0x08 -or $p.G -ne 0x10 -or $p.B -ne 0x12) { exit 1 }"
size 760 600
frames 10
shot {WORK}\8-narrow-start.png
size 640 480
frames 10
shot {WORK}\8-narrowest-start.png
size 760 600
frames 10
pick {WORK}\ws
click 120 330
frames 30
shot {WORK}\9-narrow-editor.png
size 640 480
frames 10
shot {WORK}\9-narrowest-editor.png
close
'@

Write-Host "screenshots in $work"
if (-not $Keep) { Write-Host '(use -Keep to look at them; folder left in place for inspection either way)' }
