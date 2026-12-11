# Moves third_party\cdaw-plugins to the latest main of cdaw-plugins, then rebuilds and publishes CDAW
# (scripts\update-plugins.cmake does that, the same on every platform).
# -Restart is for CDAW's Plugins > Check for Plugin Updates, which runs this as it closes: wait for CDAW
# to close first (the running exe can't be replaced), and start it again once it's published.
param([switch] $Restart)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

if ($Restart) {
    Write-Host 'Waiting for CDAW to close...'
    $deadline = (Get-Date).AddMinutes(2)
    while (Get-Process CDAW -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$root\", 'OrdinalIgnoreCase') }) {
        if ((Get-Date) -gt $deadline) {
            Write-Host 'NOT updated: CDAW is still open. Close it, then run Update-Plugins.bat.'
            exit 1
        }
        Start-Sleep -Milliseconds 500
    }
}

. "$PSScriptRoot\msvc-env.ps1"
Initialize-BuildEnvironment

$ErrorActionPreference = 'Continue'
cmake -P "$PSScriptRoot\update-plugins.cmake"
$published = $LASTEXITCODE

if ($Restart -and $published -eq 0) {
    Write-Host 'Starting CDAW.'
    Start-Process "$root\dist\CDAW\CDAW.exe"
}
exit $published
