# GUI country mode, run hidden through tools/gui-test.ps1 (no real input, focus or user settings).
#   .\tools\gui-tests\countries.ps1 [-Release] [-Keep]
# Seeds a temp folder with the golden r156 txt plus de\ (all names) and it\ (names of vnums 1, 2, 10 and 11 missing),
# then checks: the Country picker swaps LOCALE_NAME and greys fallbacks; edits in two countries save into each country's
# names file with a .bak; undo walks back across a country switch; "Use fallback" removes the country's line; the
# all-countries view and the missing-names filter draw. Coordinates are for the default 1400x860 window.
param([switch]$Release, [switch]$Keep)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$work = Join-Path ([IO.Path]::GetTempPath()) ("eterproto-gui-countries-" + [Guid]::NewGuid().ToString('N').Substring(0, 8))

function Seed([string]$ws) {
    New-Item -ItemType Directory -Force (Join-Path $ws 'de'), (Join-Path $ws 'it') | Out-Null
    Copy-Item (Join-Path $repo 'golden\r156\input\*.txt') $ws
    Copy-Item (Join-Path $ws 'item_names.txt'), (Join-Path $ws 'mob_names.txt') (Join-Path $ws 'de')
    $enc = [Text.Encoding]::GetEncoding(1252)
    $lines = [IO.File]::ReadAllLines((Join-Path $ws 'item_names.txt'), $enc)
    [IO.File]::WriteAllLines((Join-Path $ws 'it\item_names.txt'), [string[]](@($lines[0]) + @($lines | Select-Object -Skip 5)), $enc)
}

function Run-Steps([string]$name, [string]$ws, [string]$steps) {
    $script = Join-Path $work "$name.txt"
    Set-Content -Encoding ascii $script ($steps.Replace('{WORK}', $work).Replace('{WS}', $ws))
    $flags = @{ Script = $script; Folder = $ws }
    if ($Release) { $flags.Release = $true }
    & (Join-Path $repo 'tools\gui-test.ps1') @flags | Out-Host
    if ($LASTEXITCODE) { throw "$name failed (exit $LASTEXITCODE); see $script.log" }
}

# Country combo at (830, 11); its list: (root) 38, de 66, it 88. Rows: vnum 10 at y 227, 11 at 249, 12 at 271.
# Edit panel: the country's locale_name field at (1225, 349), "Use fallback" under it at (1120, 375).
# Save all: ctrl+shift+s. View menu at (95, 11): All countries at (130, 85); missing names at (1128, 102).
New-Item -ItemType Directory -Force $work | Out-Null

$ws = Join-Path $work 'edit'
Seed $ws
Run-Steps 'edit' $ws @'
frames 20
key ctrl+e
frames 5
click 830 11
frames 5
click 830 88
frames 10
shot {WORK}\1-it-picked.png
move 30 227
frames 3
click 30 227
frames 10
dclick 1225 349
frames 3
key ctrl+a
type Spada+0
frames 3
click 30 271
frames 10
click 830 11
frames 5
click 830 66
frames 10
move 30 227
frames 3
click 30 227
frames 10
dclick 1225 349
frames 3
key ctrl+a
type Schwert+0
frames 3
click 30 271
frames 10
shot {WORK}\2-de-edited.png
key ctrl+shift+s
frames 20
shot {WORK}\3-saved.png
exec findstr /c:"Spada+0" "{WS}\it\item_names.txt"
exec findstr /c:"Schwert+0" "{WS}\de\item_names.txt"
exec cmd /c dir /b "{WS}\it\item_names.txt.bak-*"
exec cmd /c dir /b "{WS}\de\item_names.txt.bak-*"
exec cmd /c findstr /c:"Spada+0" "{WS}\item_names.txt" && exit 1 || exit 0
close
'@

$ws = Join-Path $work 'undo'
Seed $ws
Run-Steps 'undo' $ws @'
frames 20
key ctrl+e
frames 5
click 830 11
frames 5
click 830 88
frames 10
move 30 249
frames 3
click 30 249
frames 10
dclick 1225 349
frames 3
key ctrl+a
type Spada+1
frames 3
click 30 271
frames 10
click 830 11
frames 5
click 830 66
frames 10
move 30 249
frames 3
click 30 249
frames 10
dclick 1225 349
frames 3
key ctrl+a
type Schwert+1
frames 3
click 30 271
frames 10
key ctrl+z
frames 5
key ctrl+z
frames 5
shot {WORK}\4-undone.png
key ctrl+shift+s
frames 20
exec cmd /c findstr /c:"Spada+1" "{WS}\it\item_names.txt" && exit 1 || exit 0
exec cmd /c findstr /c:"Schwert+1" "{WS}\de\item_names.txt" && exit 1 || exit 0
close
'@

$ws = Join-Path $work 'fallback'
Seed $ws
Run-Steps 'fallback' $ws @'
frames 20
key ctrl+e
frames 5
click 830 11
frames 5
click 830 66
frames 10
move 30 271
frames 3
click 30 271
frames 10
shot {WORK}\5-de-row12.png
click 1120 375
frames 10
shot {WORK}\6-use-fallback.png
key ctrl+shift+s
frames 20
exec powershell -NoProfile -Command "if (Select-String -Path '{WS}\de\item_names.txt' -Pattern '^12\t' -Quiet) { exit 1 }"
exec powershell -NoProfile -Command "if (-not (Select-String -Path '{WS}\de\item_names.txt' -Pattern '^13\t' -Quiet)) { exit 1 }"
click 95 11
frames 5
click 130 85
frames 10
shot {WORK}\7-all-countries.png
click 1128 102
frames 10
shot {WORK}\8-missing-only.png
close
'@

# Tools menu at (139, 11): Pack all countries at (170, 63). Unsaved-changes prompt: Save 563, Discard 699, Cancel 835 at y 459.
$ws = Join-Path $work 'pack'
Seed $ws
Run-Steps 'pack' $ws @'
frames 20
click 139 11
frames 5
click 170 63
frames 60
shot {WORK}\9-packed.png
key enter
frames 5
exec cmd /c if not exist "{WS}\de\item_proto" exit 1
exec cmd /c if not exist "{WS}\it\mob_proto" exit 1
exec cmd /c if exist "{WS}\item_proto" exit 1
close
'@

$ws = Join-Path $work 'pack-unsaved'
Seed $ws
Run-Steps 'pack-unsaved' $ws @'
frames 20
key ctrl+e
frames 5
click 830 11
frames 5
click 830 66
frames 10
move 30 227
frames 3
click 30 227
frames 10
dclick 1225 349
frames 3
key ctrl+a
type Schwert+0
frames 3
click 30 271
frames 10
click 139 11
frames 5
click 170 63
frames 10
shot {WORK}\10-pack-asks.png
click 835 459
frames 10
exec cmd /c if exist "{WS}\de\item_proto" exit 1
click 139 11
frames 5
click 170 63
frames 10
click 563 459
frames 60
shot {WORK}\11-saved-and-packed.png
key enter
frames 5
exec findstr /c:"Schwert+0" "{WS}\de\item_names.txt"
exec cmd /c if not exist "{WS}\de\item_proto" exit 1
close
'@

# File menu at (20, 11): Unpack client locales... at (80, 129). The "pick" steps answer its two folder dialogs; the
# preview dialog takes Enter (Convert) and Escape (Cancel).
$ws = Join-Path $work 'source'
Seed $ws
$cli = Join-Path $repo ("build\x64\{0}\eterproto-cli.exe" -f ($(if ($Release) { 'Release' } else { 'Debug' })))
& $cli pack all --countries --schema r156 --in $ws --out (Join-Path $work 'client') | Out-Null
if ($LASTEXITCODE) { throw "packing the client failed (exit $LASTEXITCODE)" }
foreach ($name in 'import', 'import-cancel', 'import-other') { New-Item -ItemType Directory -Force (Join-Path $work $name) | Out-Null }
Set-Content -Encoding ascii (Join-Path $work 'import-other\eterproto.json') '{"schema": "r207"}'
Run-Steps 'import' $ws @'
frames 20
pick {WORK}\client
pick {WORK}\import
click 20 11
frames 5
click 80 129
frames 40
shot {WORK}\12-import-preview.png
key enter
frames 60
shot {WORK}\13-imported.png
exec cmd /c if not exist "{WORK}\import\item_proto.txt" exit 1
exec cmd /c if not exist "{WORK}\import\de\item_names.txt" exit 1
exec cmd /c if not exist "{WORK}\import\it\mob_names.txt" exit 1
exec findstr r156 "{WORK}\import\eterproto.json"
close
'@
Run-Steps 'import-cancel' $ws @'
frames 20
pick {WORK}\client
pick {WORK}\import-cancel
click 20 11
frames 5
click 80 129
frames 40
key escape
frames 10
exec cmd /c dir /b "{WORK}\import-cancel" | findstr . && exit 1 || exit 0
close
'@
Run-Steps 'import-other' $ws @'
frames 20
pick {WORK}\client
pick {WORK}\import-other
click 20 11
frames 5
click 80 129
frames 40
shot {WORK}\14-import-other-profile.png
key enter
frames 10
exec cmd /c if exist "{WORK}\import-other\item_proto.txt" exit 1
exec findstr r207 "{WORK}\import-other\eterproto.json"
close
'@

# Tools (139, 11) > Add language... (170, 157): the search "fr" leaves French as the first button (480, 338); Add
# (515, 511) creates fr\ with header-only names files and reopens the folder on fr.
$ws = Join-Path $work 'addlang'
Seed $ws
Run-Steps 'addlang' $ws @'
frames 30
click 139 11
frames 5
click 170 157
frames 10
type fr
frames 10
click 480 338
frames 5
shot {WORK}\14a-add-language.png
click 515 511
frames 40
shot {WORK}\14a-added.png
exec cmd /c if not exist "{WS}\fr\item_names.txt" exit 1
exec cmd /c if not exist "{WS}\fr\mob_names.txt" exit 1
close
'@
$ws = Join-Path $work 'source'

# A client that keeps its countries in <pack>\locale\<country>: picking the pack folder reads its locale folder.
& $cli pack all --countries --schema r156 --in $ws --out (Join-Path $work 'clientpack\locale') | Out-Null
if ($LASTEXITCODE) { throw "packing the nested client failed (exit $LASTEXITCODE)" }
New-Item -ItemType Directory -Force (Join-Path $work 'import-pack') | Out-Null
Run-Steps 'import-pack' $ws @'
frames 20
pick {WORK}\clientpack
pick {WORK}\import-pack
click 20 11
frames 5
click 80 129
frames 40
shot {WORK}\14b-import-pack.png
key enter
frames 60
exec cmd /c if not exist "{WORK}\import-pack\item_proto.txt" exit 1
exec cmd /c if not exist "{WORK}\import-pack\de\item_names.txt" exit 1
close
'@

# Open folder on a client (packed files only, no txt) is no error: the pack folder offers to unpack its countries or
# open one of them; a country folder opens its packed files.
Run-Steps 'open-client' (Join-Path $work 'clientpack') @'
frames 30
shot {WORK}\14d-client-locale.png
key escape
frames 5
close
'@
Run-Steps 'open-country' (Join-Path $work 'clientpack\locale\de') @'
frames 30
shot {WORK}\14e-country-packed.png
close
'@
foreach ($name in 'open-client', 'open-country') {
    if (Select-String -Path (Join-Path $work "$name.txt.log") -Pattern 'app error' -Quiet) { throw "${name}: the app showed an error (see $name.txt.log)" }
}

# "countries_out": Tools (139, 11) > Pack all countries (170, 63) writes into the client's <pack>\locale\<country>.
$ws = Join-Path $work 'packout'
Seed $ws
Set-Content -Encoding ascii (Join-Path $ws 'eterproto.json') '{"schema": "r156", "countries_out": "client/mypack/locale"}'
Run-Steps 'packout' $ws @'
frames 20
click 139 11
frames 5
click 170 63
frames 40
shot {WORK}\14c-packout.png
key escape
frames 10
exec cmd /c if not exist "{WS}\client\mypack\locale\de\item_proto" exit 1
exec cmd /c if exist "{WS}\de\item_proto" exit 1
close
'@

# Search box at (180, 102) also finds the picked country's names: de's 10 is renamed Schwert+0 here, and only the
# search can bring that row to the top (y 183) for "Use fallback".
$ws = Join-Path $work 'search'
Seed $ws
$deNames = Join-Path $ws 'de\item_names.txt'
$enc = [Text.Encoding]::GetEncoding(1252)
[IO.File]::WriteAllText($deNames, [IO.File]::ReadAllText($deNames, $enc).Replace("`n10`tSword+0`r", "`n10`tSchwert+0`r"), $enc)
Run-Steps 'search' $ws @'
frames 20
key ctrl+e
frames 5
click 830 11
frames 5
click 830 66
frames 10
click 180 102
frames 3
type Schwert
frames 20
shot {WORK}\15-search-country.png
move 30 183
frames 3
click 30 183
frames 10
click 1120 375
frames 10
key ctrl+shift+s
frames 20
exec powershell -NoProfile -Command "if (Select-String -Path '{WS}\de\item_names.txt' -Pattern 'Schwert' -Quiet) { exit 1 }"
close
'@

# A folder-local custom profile: the imported folder's eterproto.json must name it by path, so the folder opens.
$ws = Join-Path $work 'custom'
Seed $ws
New-Item -ItemType Directory -Force (Join-Path $ws 'schemas'), (Join-Path $work 'import-custom') | Out-Null
Set-Content -Encoding ascii (Join-Path $ws 'schemas\my-custom.json') '{"eterproto": 1, "extends": "r156"}'
Set-Content -Encoding ascii (Join-Path $ws 'eterproto.json') '{"schema": "my-custom"}'
Run-Steps 'import-custom' $ws @'
frames 20
pick {WORK}\client
pick {WORK}\import-custom
click 20 11
frames 5
click 80 129
frames 40
key enter
frames 60
shot {WORK}\16-imported-custom.png
exec findstr my-custom.json "{WORK}\import-custom\eterproto.json"
exec cmd /c if not exist "{WORK}\import-custom\item_proto.txt" exit 1
close
'@

Write-Host "screenshots in $work"
if (-not $Keep) { Write-Host '(use -Keep to look at them; folder left in place for inspection either way)' }
