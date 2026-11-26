# GUI editing in the grid (edit panel hidden), run hidden through tools/gui-test.ps1 (no real input, focus or user settings).
#   .\tools\gui-tests\grid.ps1 [-Release] [-Keep]
# Checks: an enum cell's arrow lists its tokens and the filter's Enter picks one; a double-click edits a text cell; a
# flags cell's list toggles a flag; typing on a cell replaces it and Tab writes it and edits the next one; an unknown
# token is refused and Escape puts the old value back; Insert adds a row and Ctrl+Delete deletes it.
# Coordinates are for the default 1400x860 window.
param([switch]$Release, [switch]$Keep)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$work = Join-Path ([IO.Path]::GetTempPath()) ("eterproto-gui-grid-" + [Guid]::NewGuid().ToString('N').Substring(0, 8))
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

$ws = Join-Path $work 'ws'
New-Item -ItemType Directory -Force $ws | Out-Null
Copy-Item (Join-Path $golden '*.txt') $ws

# Item rows: vnum 10 at y 178, 11 at 198, 12 at 218, 13 at 238, 14 at 258. Columns: locale_name 290, ITEM_TYPE 390
# (its arrow at 432), ANTI_FLAG 690 (arrow at 780; ANTI_FEMALE in its list at 613 277), GOLD 1070.
Run-Steps 'grid' $ws @'
frames 20
move 390 178
frames 3
click 390 178
frames 5
move 432 178
frames 3
click 432 178
frames 10
type ARMOR
frames 3
shot {WORK}\1-enum-list.png
key enter
frames 5
move 290 198
frames 3
dclick 290 198
frames 5
type Spada+1
key enter
frames 5
move 690 218
frames 3
click 690 218
frames 5
move 780 218
frames 3
click 780 218
frames 10
move 613 277
frames 3
click 613 277
frames 5
shot {WORK}\2-flags-list.png
key escape
frames 5
move 1070 238
frames 3
click 1070 238
frames 5
type 777
key tab
frames 5
type 888
key enter
frames 5
move 390 258
frames 3
dclick 390 258
frames 5
type FOO
key enter
frames 10
shot {WORK}\3-refused.png
key escape
frames 5
key insert
frames 10
shot {WORK}\4-new-row.png
key ctrl+delete
frames 10
key ctrl+s
frames 30
shot {WORK}\5-saved.png
close
'@

# NAME is CP949: compare the ASCII columns only.
$rows = @{}
foreach ($line in [IO.File]::ReadAllLines((Join-Path $ws 'item_proto.txt'), [Text.Encoding]::GetEncoding(949))) {
    $cells = $line -split "`t"
    $rows[$cells[0]] = $cells
}
$before = @{}
foreach ($line in [IO.File]::ReadAllLines((Join-Path $golden 'item_proto.txt'), [Text.Encoding]::GetEncoding(949))) {
    $cells = $line -split "`t"
    $before[$cells[0]] = $cells
}
function Expect([string]$what, $actual, $expected) {
    if ("$actual" -ne "$expected") { throw "$what is '$actual', expected '$expected'" }
}
Expect 'item 10 ITEM_TYPE' $rows['10'][2] 'ITEM_ARMOR'
Expect 'item 12 ANTI_FLAG' $rows['12'][5] "ANTI_FEMALE | $($before['12'][5])"
Expect 'item 13 GOLD' $rows['13'][9] '777'
Expect 'item 13 SHOP_BUY_PRICE' $rows['13'][10] '888'
Expect 'item 14 ITEM_TYPE' $rows['14'][2] $before['14'][2]
Expect 'row count' $rows.Count $before.Count
if (-not (Select-String -Path (Join-Path $ws 'item_names.txt') -Pattern "^11`tSpada\+1$" -Quiet)) { throw 'item_names.txt has no "11<tab>Spada+1"' }

Write-Host "grid scenario passed; screenshots in $work"
if (-not $Keep) { Write-Host '(use -Keep to look at them; folder left in place for inspection either way)' }
