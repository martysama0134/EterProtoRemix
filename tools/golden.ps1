# The game tree and its server conf folder come from ETERPROTO_GOLDEN_TREE / ETERPROTO_GOLDEN_CONF.
$Tree = $env:ETERPROTO_GOLDEN_TREE
$Conf = $env:ETERPROTO_GOLDEN_CONF
if (-not $Tree -or -not $Conf) { throw 'set ETERPROTO_GOLDEN_TREE (game tree) and ETERPROTO_GOLDEN_CONF (srv1\share\conf)' }
$Repo = Split-Path $PSScriptRoot -Parent
$Golden = Join-Path $Repo 'golden\r156'
$Exe = Join-Path $Repo 'build\x64\Release\eterproto-cli.exe'
$Schema = Join-Path $Repo 'schemas\r156.json'

# The folders whose sources the golden steps compile: an overwrite of an ignored file there would not show in git status.
$BuildSources = @(
    (Join-Path $Tree 'client\Srcs\Tools\DumpProto'),
    (Join-Path $Tree 'server\Srcs\Server\db\src')
)

# --no-optional-locks: plain "git status" may rewrite the tree's index file, which counts as touching it.
# --ignored=traditional with -uall lists every ignored file, so outputs dropped into ignored folders are caught too.
function Get-TreeState {
    $status = git -C $Tree --no-optional-locks status --porcelain=v1 --untracked-files=all --ignored=traditional | Out-String
    $files = Get-ChildItem $BuildSources -Recurse -File -Force |
        ForEach-Object { "$($_.FullName)|$($_.Length)|$($_.LastWriteTimeUtc.Ticks)" } | Out-String
    $status + $files
}

function Assert-TreeUntouched([string]$Before) {
    $after = (Get-TreeState).TrimEnd()
    $Before = $Before.TrimEnd()
    if ($after -ne $Before) {
        $diff = Compare-Object ($Before -split "`r?`n") ($after -split "`r?`n") | Out-String
        throw "the game tree changed:`n$diff"
    }
    Write-Host 'game tree untouched'
}
