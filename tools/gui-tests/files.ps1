# GUI single files and the edit panel, run hidden through tools/gui-test.ps1 (no real input, focus or user settings).
#   .\tools\gui-tests\files.ps1 [-Release] [-Keep]
# Checks: packed item_proto / mob_proto dropped on the window open as tabs (whatever the file name) and the header's
# Save (1355 58) writes their txt and names files next to them, though no cell was edited; item_proto.txt dropped alone opens one tab and a names file dropped next updates its
# names; File > Open file opens a file too; the edit panel (hidden at first) hides with its X and comes back with Ctrl+E;
# File > Close asks about unsaved edits and leaves nothing open.
# Coordinates are for the default 1400x860 window.
param([switch]$Release, [switch]$Keep)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$work = Join-Path ([IO.Path]::GetTempPath()) ("eterproto-gui-files-" + [Guid]::NewGuid().ToString('N').Substring(0, 8))
$cli = Join-Path $repo ("build\x64\{0}\eterproto-cli.exe" -f ($(if ($Release) { 'Release' } else { 'Debug' })))
$golden = Join-Path $repo 'golden\r156\input'
$enc = [Text.Encoding]::GetEncoding(1252)

function Run-Steps([string]$name, [string]$folder, [string]$steps) {
    $script = Join-Path $work "$name.txt"
    Set-Content -Encoding ascii $script $steps.Replace('{WORK}', $work)
    $flags = @{ Script = $script }
    if ($folder) { $flags.Folder = $folder }
    if ($Release) { $flags.Release = $true }
    & (Join-Path $repo 'tools\gui-test.ps1') @flags | Out-Host
    if ($LASTEXITCODE) { throw "$name failed (exit $LASTEXITCODE); see $script.log" }
}

New-Item -ItemType Directory -Force (Join-Path $work 'bin'), (Join-Path $work 'txt'), (Join-Path $work 'names'), (Join-Path $work 'panel') | Out-Null
# Packed files; the item one under another name (it is recognised by its content).
& $cli pack all --schema r156 --in $golden --out (Join-Path $work 'bin') | Out-Null
if ($LASTEXITCODE -gt 0) { throw "pack failed ($LASTEXITCODE)" }
Rename-Item (Join-Path $work 'bin\item_proto') 'item_proto_x'
# A txt folder without names, and a names file elsewhere with one name changed.
Copy-Item (Join-Path $golden 'item_proto.txt'), (Join-Path $golden 'mob_proto.txt') (Join-Path $work 'txt')
$names = [IO.File]::ReadAllText((Join-Path $golden 'item_names.txt'), $enc).Replace("`n10`tSword+0`r", "`n10`tSpada+0`r")
[IO.File]::WriteAllText((Join-Path $work 'names\item_names.txt'), $names, $enc)
Copy-Item (Join-Path $golden '*.txt') (Join-Path $work 'panel')

# A folder with item_proto.txt, a numbered copy with its own names file, and a note that only has "item" in its name.
$copy = Join-Path $work 'copy'
New-Item -ItemType Directory -Force $copy | Out-Null
Copy-Item (Join-Path $golden 'item_proto.txt'), (Join-Path $golden 'item_names.txt') $copy
Copy-Item (Join-Path $golden 'item_proto.txt') (Join-Path $copy 'item_proto (1).txt')
Copy-Item (Join-Path $golden 'item_names.txt') (Join-Path $copy 'item_names (1).txt')
Set-Content -Encoding ascii (Join-Path $copy 'item_notes.txt') 'A note about items, not a proto.'
# Reload: the binary is replaced on disk by one whose item 10 is named Spada+0.
$spada = Join-Path $work 'spada'
New-Item -ItemType Directory -Force $spada, (Join-Path $work 'reload') | Out-Null
Copy-Item (Join-Path $golden 'item_proto.txt') $spada
Copy-Item (Join-Path $work 'names\item_names.txt') $spada
& $cli pack item --schema r156 --in $spada --out (Join-Path $spada 'bin') | Out-Null
if ($LASTEXITCODE -gt 0) { throw "pack failed ($LASTEXITCODE)" }
Copy-Item (Join-Path $work 'bin\item_proto_x') (Join-Path $work 'reload\item.bin')
# Mixed profiles in one folder: an r156 item and an r207 mob.
$mixed = Join-Path $work 'mixed'
New-Item -ItemType Directory -Force $mixed | Out-Null
& $cli migrate mob --to-profile r207 --schema r156 --in $golden --out (Join-Path $work 'r207') --lenient | Out-Null
& $cli pack mob --schema r207 --in (Join-Path $work 'r207') --out (Join-Path $work 'r207\bin') | Out-Null
if ($LASTEXITCODE -gt 0) { throw "r207 pack failed ($LASTEXITCODE)" }
Copy-Item (Join-Path $work 'bin\item_proto_x') (Join-Path $mixed 'item_proto')
Copy-Item (Join-Path $work 'bin\item_proto_x') (Join-Path $mixed 'item_proto_copy')
Copy-Item (Join-Path $work 'r207\bin\mob_proto') $mixed
# File > Close: a packed item and mob in one folder.
$close = Join-Path $work 'close'
New-Item -ItemType Directory -Force $close | Out-Null
Copy-Item (Join-Path $work 'bin\item_proto_x'), (Join-Path $work 'bin\mob_proto') $close
# Mass update examples: a txt folder.
$examples = Join-Path $work 'examples'
New-Item -ItemType Directory -Force $examples | Out-Null
Copy-Item (Join-Path $golden '*.txt') $examples
# Mass update's Where... builder: a txt folder.
$massWhere = Join-Path $work 'masswhere'
New-Item -ItemType Directory -Force $massWhere | Out-Null
Copy-Item (Join-Path $golden '*.txt') $massWhere

Run-Steps 'binary' $null @'
frames 20
drop {WORK}\bin\item_proto_x
frames 40
shot {WORK}\1-binary-item.png
drop {WORK}\bin\mob_proto
frames 40
shot {WORK}\2-binary-mob.png
move 1355 58
frames 3
click 1355 58
frames 30
shot {WORK}\3-binary-saved.png
exec cmd /c if not exist "{WORK}\bin\item_proto.txt" exit 1
exec cmd /c if not exist "{WORK}\bin\item_names.txt" exit 1
exec cmd /c if not exist "{WORK}\bin\mob_proto.txt" exit 1
exec cmd /c if not exist "{WORK}\bin\mob_names.txt" exit 1
close
'@

Run-Steps 'text-names' $null @'
frames 20
drop {WORK}\txt\item_proto.txt
frames 30
shot {WORK}\4-text-one-tab.png
drop {WORK}\names\item_names.txt
frames 20
shot {WORK}\5-names-dropped.png
key ctrl+s
frames 30
exec findstr /c:"Spada+0" "{WORK}\txt\item_names.txt"
exec cmd /c findstr /c:"Spada+0" "{WORK}\names\item_names.txt.bak-*" && exit 1 || exit 0
close
'@

# Ctrl+E shows the edit panel; its X at (1372, 168) when no row is picked.
Run-Steps 'panel' (Join-Path $work 'panel') @'
frames 20
key ctrl+e
frames 10
click 1372 168
frames 10
shot {WORK}\6-panel-hidden.png
key ctrl+e
frames 10
shot {WORK}\7-panel-back.png
close
'@

# A txt with another name opens itself with its numbered names file; a note with "item" in its name is refused.
Run-Steps 'other-name' $null @'
frames 20
drop {WORK}\copy\item_notes.txt
frames 10
shot {WORK}\9-note-refused.png
key escape
frames 5
drop {WORK}\copy\item_proto (1).txt
frames 30
drop {WORK}\names\item_names.txt
frames 20
key ctrl+s
frames 30
shot {WORK}\10-other-name-saved.png
exec findstr /c:"Spada+0" "{WORK}\copy\item_names (1).txt"
exec cmd /c findstr /c:"Spada+0" "{WORK}\copy\item_names.txt" && exit 1 || exit 0
close
'@

# File > Open file takes the queued pick; File > Reload re-reads the binary a tab came from.
Run-Steps 'reload' $null @'
frames 20
pick {WORK}\reload\item.bin
click 20 11
frames 5
click 65 63
frames 40
exec cmd /c copy /y "{WORK}\spada\bin\item_proto" "{WORK}\reload\item.bin"
click 20 11
frames 5
click 65 151
frames 40
shot {WORK}\11-binary-reloaded.png
key ctrl+s
frames 30
exec findstr /c:"Spada+0" "{WORK}\reload\item_names.txt"
close
'@

# An r207 mob next to an r156 item: two tabs, each with its profile; a second item replaces the item tab only.
Run-Steps 'mixed' $null @'
frames 20
drop {WORK}\mixed\item_proto
frames 30
drop {WORK}\mixed\mob_proto
frames 30
shot {WORK}\12-mixed-two-tabs.png
drop {WORK}\mixed\item_proto_copy
frames 30
shot {WORK}\13-mixed-item-replaced.png
key ctrl+shift+s
frames 30
exec cmd /c if not exist "{WORK}\mixed\item_proto.txt" exit 1
exec cmd /c if not exist "{WORK}\mixed\mob_proto.txt" exit 1
exec findstr /b /c:"VNUM" "{WORK}\mixed\mob_proto.txt"
close
'@

# File > Close (at 65 173) with an edit asks first (Discard 699 459), then leaves nothing open: the mob dropped next from
# the same folder opens by itself, so Save all writes only its files.
Run-Steps 'close' $null @'
frames 20
key ctrl+e
frames 5
drop {WORK}\close\item_proto_x
frames 30
move 30 227
frames 3
click 30 227
frames 10
click 1124 502
frames 5
click 20 11
frames 5
click 65 173
frames 10
shot {WORK}\14-close-unsaved.png
click 699 459
frames 10
shot {WORK}\15-closed.png
drop {WORK}\close\mob_proto
frames 30
key ctrl+shift+s
frames 30
exec cmd /c if not exist "{WORK}\close\mob_proto.txt" exit 1
exec cmd /c if exist "{WORK}\close\item_proto.txt" exit 1
close
'@

# Mass update (Ctrl+M) starts on GOLD for items; its Examples list (combo at 980 289) fills the statement: the item level
# one (at 600 433) lowers the level 30 requirement of item 290 to 25. Apply at 273 391.
Run-Steps 'examples' (Join-Path $work 'examples') @'
frames 20
key ctrl+m
frames 20
shot {WORK}\16-mass-update-gold.png
click 980 289
frames 10
shot {WORK}\17-examples.png
click 600 433
frames 20
click 273 391
frames 10
key ctrl+shift+s
frames 30
exec cmd /c dir /b "{WORK}\examples\item_proto.txt.bak-*"
exec powershell -NoProfile -Command "if (-not (Select-String -Path '{WORK}\examples\item_proto.txt' -Pattern '^290\t.*\tLEVEL\t25\t' -Quiet)) { exit 1 }"
close
'@

# Mass update's Where... (1134 289) opens the builder at the mouse: its value field 915 331, Add to WHERE 1158 331. The
# vnum = 290 it adds limits GOLD * 1.3 to item 290 (15000 -> 19500); item 11 keeps 100.
Run-Steps 'mass-where' $massWhere @'
frames 20
key ctrl+m
frames 20
move 1134 289
frames 3
click 1134 289
frames 10
move 915 331
frames 3
click 915 331
frames 5
type 290
frames 5
move 1158 331
frames 3
click 1158 331
frames 20
shot {WORK}\18-mass-where.png
click 273 391
frames 10
key ctrl+shift+s
frames 30
exec powershell -NoProfile -Command "if (-not (Select-String -Path '{WORK}\masswhere\item_proto.txt' -Pattern '^290\t([^\t]*\t){8}19500\t' -Quiet)) { exit 1 }"
exec powershell -NoProfile -Command "if (-not (Select-String -Path '{WORK}\masswhere\item_proto.txt' -Pattern '^11\t([^\t]*\t){8}100\t' -Quiet)) { exit 1 }"
close
'@

Write-Host "screenshots in $work"
if (-not $Keep) { Write-Host '(use -Keep to look at them; folder left in place for inspection either way)' }
