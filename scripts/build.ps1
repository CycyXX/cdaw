# Configures and builds CDAW inside a Visual Studio developer environment. The work itself is in
# scripts\build.cmake, which is the same on every platform.
#   .\scripts\build.ps1                       # RelWithDebInfo, build only
#   .\scripts\build.ps1 -Preset ninja-msvc-debug -Test
#   .\scripts\build.ps1 -Target CDAW_Tests -Test
param(
    [string] $Preset = 'ninja-msvc-relwithdebinfo',
    [string] $Target = '',
    [switch] $Test,
    [switch] $Fresh
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

. "$PSScriptRoot\msvc-env.ps1"
Initialize-BuildEnvironment

$cmakeArgs = @("-DPRESET=$Preset")
if ($Target) { $cmakeArgs += "-DTARGET=$Target" }
if ($Test)   { $cmakeArgs += '-DTEST=ON' }
if ($Fresh)  { $cmakeArgs += '-DFRESH=ON' }

# Native tools write warnings to stderr; judge success by the exit code only.
$ErrorActionPreference = 'Continue'
cmake @cmakeArgs -P "$PSScriptRoot\build.cmake"
exit $LASTEXITCODE
