# GUI editing in the grid (edit panel hidden), run hidden through tools/gui-test.ps1 (no real input, focus or user settings).
#   .\tools\gui-tests\grid.ps1 [-Release] [-Keep]
# Checks: an enum cell's arrow lists its tokens and the filter's Enter picks one; a double-click edits a text cell; a
# flags cell's list toggles a flag; typing on a cell replaces it and Tab writes it and edits the next one; an unknown
# token is kept (shown red); Insert adds a row and Ctrl+Delete deletes it; the Where builder and a cell's right-click
# Filter narrow the rows; the Sort panel sorts by two columns; LEVEL (items) filters and sorts; Duplicate rows copies
# a Shift-selected +0..+9 chain to the nearest free ten-block with its refine chain, saved in vnum order; Ctrl+C /
# Ctrl+V paste a cell block and whole rows; Insert's draft row is added with the bar's check mark.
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

# Item rows: vnum 10 at y 178, 11 at 198, 12 at 218, 13 at 238, 14 at 258. Columns: locale_name 268, ITEM_TYPE 368
# (its arrow at 430), ANTI_FLAG 678 (arrow at 816; ANTI_FEMALE in its list at 631 277), GOLD 1148.
Run-Steps 'grid' $ws @'
frames 20
move 368 178
frames 3
click 368 178
frames 5
move 430 178
frames 3
click 430 178
frames 10
type ARMOR
frames 3
shot {WORK}\1-enum-list.png
key enter
frames 5
move 268 198
frames 3
dclick 268 198
frames 5
type Spada+1
key enter
frames 5
move 678 218
frames 3
click 678 218
frames 5
move 816 218
frames 3
click 816 218
frames 10
move 631 277
frames 3
click 631 277
frames 5
shot {WORK}\2-flags-list.png
key escape
frames 5
move 1148 238
frames 3
click 1148 238
frames 5
type 777
key tab
frames 5
type 888
key enter
frames 5
move 368 258
frames 3
dclick 368 258
frames 5
type FOO
key enter
frames 10
shot {WORK}\3-unknown.png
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
Expect 'item 14 ITEM_TYPE' $rows['14'][2] 'FOO'
Expect 'row count' $rows.Count $before.Count
if (-not (Select-String -Path (Join-Path $ws 'item_names.txt') -Pattern "^11`tSpada\+1$" -Quiet)) { throw 'item_names.txt has no "11<tab>Spada+1"' }

# Where built with the builder (Filter at 1083 93: column 205 119, its "..." values 718 119; the grid filters live,
# Filter again closes it): ITEM_TYPE = ITEM_ARMOR, whose first row is 9001 ARMOR_BODY. A right-click on its SUB_TYPE (488 138) > Filter >
# "SUB_TYPE != ARMOR_BODY" adds to it: the first row is then 9600, deleted and saved.
$ws2 = Join-Path $work 'ws2'
New-Item -ItemType Directory -Force $ws2 | Out-Null
Copy-Item (Join-Path $golden '*.txt') $ws2
Run-Steps 'builder' $ws2 @'
frames 20
move 1083 93
frames 3
click 1083 93
frames 10
move 205 119
frames 3
click 205 119
frames 10
type ITEM_TYPE
key enter
frames 5
move 718 119
frames 3
click 718 119
frames 10
type ARMOR
key enter
frames 5
shot {WORK}\6-builder.png
move 1083 93
frames 3
click 1083 93
frames 20
move 488 138
frames 3
rclick 488 138
frames 10
move 548 154
frames 15
move 786 174
frames 5
shot {WORK}\7-cell-filter.png
click 786 174
frames 20
shot {WORK}\8-filtered.png
move 60 138
frames 3
click 60 138
frames 5
key ctrl+delete
frames 10
key ctrl+s
frames 30
close
'@
$kept = [IO.File]::ReadAllLines((Join-Path $ws2 'item_proto.txt'), [Text.Encoding]::GetEncoding(949)) | ForEach-Object { ($_ -split "`t")[0] }
if ($kept -contains '9600') { throw 'item 9600 should be deleted (the first row of ITEM_TYPE = ITEM_ARMOR AND SUB_TYPE != ARMOR_BODY)' }
if ($kept -notcontains '9001') { throw 'item 9001 should stay' }

# Sort... (1140 93): ORDER BY ITEM_TYPE (column 200 119), + (478 119) adds GOLD (200 145) switched to DESC (339 145),
# Apply (520 145, on the last row). The first row is then the ITEM_NONE with the most GOLD, 28530 (28531 and 28532 have as much and come
# after it in file order): deleted and saved.
$ws3 = Join-Path $work 'ws3'
New-Item -ItemType Directory -Force $ws3 | Out-Null
Copy-Item (Join-Path $golden '*.txt') $ws3
Run-Steps 'sort' $ws3 @'
frames 20
move 1140 93
frames 3
click 1140 93
frames 10
move 200 119
frames 3
click 200 119
frames 10
type ITEM_TYPE
key enter
frames 5
move 478 119
frames 3
click 478 119
frames 5
move 200 145
frames 3
click 200 145
frames 10
type GOLD
key enter
frames 5
move 339 145
frames 3
click 339 145
frames 5
shot {WORK}\9-sort-panel.png
move 520 145
frames 3
click 520 145
frames 20
shot {WORK}\10-sorted.png
move 60 138
frames 3
click 60 138
frames 5
key ctrl+delete
frames 10
key ctrl+s
frames 30
close
'@
$kept = [IO.File]::ReadAllLines((Join-Path $ws3 'item_proto.txt'), [Text.Encoding]::GetEncoding(949)) | ForEach-Object { ($_ -split "`t")[0] }
if ($kept -contains '28530') { throw 'item 28530 should be deleted (the first row of ITEM_TYPE ASC, GOLD DESC)' }
if ($kept -notcontains '28531') { throw 'item 28531 should stay' }

# LEVEL, the items' limit of type LEVEL, leads the builder's and the Sort panel's column lists. The builder's
# LEVEL = 75 (value 600 119; Filter again closes the builder) leaves 180..189 first: 180 is deleted. Sort LEVEL DESC (339 119), Apply (520 119) puts
# the level 120 items first, 360 first of them: deleted too.
$ws4 = Join-Path $work 'ws4'
New-Item -ItemType Directory -Force $ws4 | Out-Null
Copy-Item (Join-Path $golden '*.txt') $ws4
Run-Steps 'level-where' $ws4 @'
frames 20
move 1083 93
frames 3
click 1083 93
frames 10
move 205 119
frames 3
click 205 119
frames 10
type LEVEL
key enter
frames 5
move 600 119
frames 3
click 600 119
frames 3
type 75
frames 5
move 1083 93
frames 3
click 1083 93
frames 20
shot {WORK}\11-level-where.png
move 60 138
frames 3
click 60 138
frames 5
key ctrl+delete
frames 10
key ctrl+s
frames 30
close
'@
Run-Steps 'level-sort' $ws4 @'
frames 20
move 1140 93
frames 3
click 1140 93
frames 10
move 200 119
frames 3
click 200 119
frames 10
type LEVEL
key enter
frames 5
move 339 119
frames 3
click 339 119
frames 5
move 520 119
frames 3
click 520 119
frames 20
shot {WORK}\12-level-sorted.png
move 60 138
frames 3
click 60 138
frames 5
key ctrl+delete
frames 10
key ctrl+s
frames 30
close
'@
$kept = [IO.File]::ReadAllLines((Join-Path $ws4 'item_proto.txt'), [Text.Encoding]::GetEncoding(949)) | ForEach-Object { ($_ -split "`t")[0] }
if ($kept -contains '180') { throw 'item 180 should be deleted (the first row of LEVEL = 75)' }
if ($kept -contains '360') { throw 'item 360 should be deleted (the first row of LEVEL DESC)' }
if ($kept -notcontains '181' -or $kept -notcontains '361') { throw 'items 181 and 361 should stay' }

# Duplicate rows: click vnum 10, Shift+click vnum 19 (Sword+0..+9), Ctrl+D proposes 400 (the nearest free ten-block),
# Enter duplicates; the copied refine chain points inside the copy and the saved txt stays in vnum order.
$ws5 = Join-Path $work 'ws5'
New-Item -ItemType Directory -Force $ws5 | Out-Null
Copy-Item (Join-Path $golden '*.txt') $ws5
Run-Steps 'duplicate' $ws5 @'
frames 20
move 40 178
frames 3
click 40 178
frames 5
move 40 358
frames 3
click shift 40 358
frames 5
key ctrl+d
frames 10
shot {WORK}\9-duplicate.png
key enter
frames 20
shot {WORK}\9-duplicated.png
key ctrl+s
frames 30
close
'@
$lines = [IO.File]::ReadAllLines((Join-Path $ws5 'item_proto.txt'), [Text.Encoding]::GetEncoding(949)) | Select-Object -Skip 1
$vnums = $lines | ForEach-Object { [long](($_ -split "`t")[0] -split '~')[0] }
for ($i = 1; $i -lt $vnums.Count; $i++) { if ($vnums[$i] -lt $vnums[$i - 1]) { throw "item_proto.txt out of vnum order at $($vnums[$i])" } }
$refine = @{}
foreach ($line in $lines) { $cells = $line -split "`t"; $refine[$cells[0]] = $cells[11] }
for ($v = 400; $v -le 408; $v++) { if ($refine["$v"] -ne "$($v + 1)") { throw "item $v should refine into $($v + 1), not $($refine["$v"])" } }
if ($refine['409'] -ne '0') { throw 'item 409 (+9) should not refine' }
if ($refine['10'] -ne '11') { throw 'the original item 10 should still refine into 11' }

# Copy and paste (the run has its own clipboard) and the row bar under the grid (+ 22, check mark 84, at y 815):
# "777<TAB>888" pasted on item 12's GOLD (1148 218) fills GOLD and SHOP_BUY_PRICE; Ctrl+C on items 10-11 and Ctrl+V pastes them
# as new rows at 400-401 (their vnums are taken; by tens) with the refine link between them; Insert opens a draft row
# after the current one (402), typed into and added with the check mark; everything saved in vnum order.
$ws6 = Join-Path $work 'ws6'
New-Item -ItemType Directory -Force $ws6 | Out-Null
Copy-Item (Join-Path $golden '*.txt') $ws6
Run-Steps 'clipboard' $ws6 @'
frames 20
move 1148 218
frames 3
click 1148 218
frames 5
clip 777\t888
key ctrl+v
frames 10
move 40 178
frames 3
click 40 178
frames 5
move 40 198
frames 3
click shift 40 198
frames 5
key ctrl+c
frames 3
key ctrl+v
frames 15
shot {WORK}\10-pasted.png
key insert
frames 10
key right
frames 3
type Prova
key enter
frames 5
shot {WORK}\10-draft.png
move 84 815
frames 3
click 84 815
frames 15
shot {WORK}\10-added.png
key ctrl+s
frames 30
close
'@
if (Select-String -Path (Join-Path $work 'clipboard.txt.log') -Pattern 'app error' -Quiet) { throw 'clipboard: the app showed an error (see clipboard.txt.log)' }
$rows = @{}
$order = @()
$header = $null
foreach ($line in [IO.File]::ReadAllLines((Join-Path $ws6 'item_proto.txt'), [Text.Encoding]::GetEncoding(949))) {
    $cells = $line -split "`t"
    if (-not $header) { $header = $cells; continue }
    $rows[$cells[0]] = $cells
    $order += [long](($cells[0] -split '~')[0])
}
for ($i = 1; $i -lt $order.Count; $i++) { if ($order[$i] -lt $order[$i - 1]) { throw "clipboard: item_proto.txt out of vnum order at $($order[$i])" } }
$gold = [array]::IndexOf($header, 'GOLD'); $shop = [array]::IndexOf($header, 'SHOP_BUY_PRICE'); $ref = [array]::IndexOf($header, 'REFINE')
if ($rows['12'][$gold] -ne '777' -or $rows['12'][$shop] -ne '888') { throw 'clipboard: item 12 should have GOLD 777 and SHOP_BUY_PRICE 888' }
if (-not $rows['400'] -or -not $rows['401']) { throw 'clipboard: the pasted rows should be 400 and 401' }
if ($rows['400'][$ref] -ne '401') { throw 'clipboard: pasted 400 should refine into 401' }
if (-not $rows['402'] -or $rows['402'][1] -ne 'Prova') { throw 'clipboard: the draft row 402 named Prova should be saved' }

# The bar's minus (52, 815) asks first: Escape keeps item 11, Enter deletes it.
$ws7 = Join-Path $work 'ws7'
New-Item -ItemType Directory -Force $ws7 | Out-Null
Copy-Item (Join-Path $golden '*.txt') $ws7
Run-Steps 'delete-ask' $ws7 @'
frames 20
move 40 198
frames 3
click 40 198
frames 5
move 52 815
frames 3
click 52 815
frames 10
shot {WORK}\11-delete-ask.png
key escape
frames 5
key ctrl+s
frames 20
exec cmd /c findstr /b /c:"11	" "{WORK}\ws7\item_proto.txt"
move 52 815
frames 3
click 52 815
frames 10
key enter
frames 10
key ctrl+s
frames 30
close
'@
$kept = [IO.File]::ReadAllLines((Join-Path $ws7 'item_proto.txt'), [Text.Encoding]::GetEncoding(949)) | ForEach-Object { ($_ -split "`t")[0] }
if ($kept -contains '11') { throw 'delete-ask: item 11 should be deleted after Enter' }
if ($kept -notcontains '10' -or $kept -notcontains '12') { throw 'delete-ask: items 10 and 12 should stay' }

Write-Host "grid scenario passed; screenshots in $work"
if (-not $Keep) { Write-Host '(use -Keep to look at them; folder left in place for inspection either way)' }
