param(
    [Parameter(Mandatory)][string]$Tree,
    [Parameter(Mandatory)][string]$Out,
    [string]$Reader,
    [string[]]$Include = @()
)
$ErrorActionPreference = 'Stop'
$env:PATH = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer;$env:PATH"
&'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1' -Arch x86 -HostArch amd64 -SkipAutomaticLocation | Out-Null
$src = Join-Path $Tree 'server\Srcs\Server\db\src'
if (-not $Reader) { $Reader = Join-Path $src 'ProtoReader.cpp' }
$extern = Join-Path $Tree 'server\Srcs\Extern\include'
$objDir = Join-Path (Split-Path $Out -Parent) 'obj'
New-Item -ItemType Directory -Force $objDir | Out-Null
$includes = @('/I', $src, '/I', $extern)
foreach ($dir in $Include) { $includes += @('/I', $dir) }
cl /nologo /std:c++20 /EHsc /O2 /MD /W3 /DWIN32 /D_WIN32 /D__WIN32__ /DNOMINMAX /DNDEBUG /D_CONSOLE /D_CRT_SECURE_NO_WARNINGS /D_USE_32BIT_TIME_T `
    @includes "/Fo$objDir/" "$PSScriptRoot\ProtoDump.cpp" $Reader "$src\CsvReader.cpp" "/Fe$Out"
exit $LASTEXITCODE
