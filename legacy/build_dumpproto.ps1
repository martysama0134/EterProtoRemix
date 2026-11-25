param(
    [Parameter(Mandatory)][string]$Tree,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Toolset
)
$ErrorActionPreference = 'Stop'
$env:PATH = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer;$env:PATH"
&'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1' -Arch x86 -HostArch amd64 -SkipAutomaticLocation | Out-Null
$project = Join-Path $Tree 'client\Srcs\Tools\DumpProto\dump_proto\dump_proto.vcxproj'
$bin = Join-Path $OutDir 'bin\'
$obj = Join-Path $OutDir 'obj\'
New-Item -ItemType Directory -Force $bin, $obj | Out-Null
$properties = @('/p:Configuration=Release', '/p:Platform=Win32', "/p:OutDir=$bin", "/p:IntDir=$obj", '/p:TargetName=DumpProto')
if ($Toolset) { $properties += "/p:PlatformToolset=$Toolset" }
msbuild $project @properties /m /v:minimal
exit $LASTEXITCODE
