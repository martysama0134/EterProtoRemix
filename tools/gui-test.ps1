# Runs eterproto-gui hidden on a step script (format: gui/Automation.cpp) and prints its log.
# Input goes straight into the app and screenshots come from its back buffer, so the real mouse,
# keyboard, focus and the user's GUI settings are left alone.
#   .\tools\gui-test.ps1 my-steps.txt -Folder D:\protos [-Size 1600x900] [-Release]
param(
    [Parameter(Mandatory)][string]$Script,
    [string]$Folder,
    [string]$Size = '1400x860',
    [switch]$Release
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $repo ("build\x64\{0}\eterproto-gui.exe" -f ($(if ($Release) { 'Release' } else { 'Debug' })))
if (-not (Test-Path $exe)) { throw "$exe not found; build eterproto_gui first" }
$scriptPath = (Resolve-Path $Script).Path

$arguments = @()
if ($Folder) { $arguments += "`"$((Resolve-Path $Folder).Path)`"" }
$arguments += '--automate', "`"$scriptPath`"", '--size', $Size
$process = Start-Process $exe -ArgumentList $arguments -PassThru -Wait
Get-Content "$scriptPath.log"
exit $process.ExitCode
