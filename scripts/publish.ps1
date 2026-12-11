# Copies the CDAW build to dist\CDAW: scripts\publish.cmake, the same on every platform. This only makes sure
# CMake is on PATH first. The VST3s for Cubase and other hosts are installed from cdaw-plugins, by its
# Install-Plugins.bat.
param([string] $Preset = 'ninja-msvc-relwithdebinfo')

foreach ($p in @("$env:ProgramFiles\CMake\bin", "$env:LOCALAPPDATA\Microsoft\WinGet\Links")) {
    if ((Test-Path $p) -and ($env:Path -notlike "*$p*")) { $env:Path = "$p;$env:Path" }
}

cmake "-DPRESET=$Preset" -P "$PSScriptRoot\publish.cmake"
exit $LASTEXITCODE
