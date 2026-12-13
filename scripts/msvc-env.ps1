# Dot-sourced by the Windows launchers (build.ps1, update-plugins.ps1): puts the MSVC x64 compiler and CMake on
# PATH. Everything else (configure, build, test, publish, update) is in the CMake scripts next to this, shared with
# Linux and macOS.

function Enter-MsvcEnvironment {
    if ($env:VSCMD_ARG_TGT_ARCH -eq 'x64' -and (Get-Command cl -ErrorAction SilentlyContinue)) { return }

    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { throw "vswhere not found. Run scripts\setup-toolchain.ps1 first." }

    $vs = & $vswhere -latest -products * -version "[17.0,19.0)" `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw "No Visual Studio with the C++ x64 tools found. Run scripts\setup-toolchain.ps1." }

    # Visual Studio's own setup scripts call vswhere by name, and print an error if it isn't on PATH.
    $env:Path = "$(Split-Path $vswhere);$env:Path"
    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
}

function Initialize-BuildEnvironment {
    # Below normal priority, inherited by CMake, Ninja and the compilers: builds use every idle core
    # but give way to whatever else you're working on.
    (Get-Process -Id $PID).PriorityClass = 'BelowNormal'

    Enter-MsvcEnvironment

    # Make sure freshly installed tools are visible even in an old shell.
    foreach ($p in @("$env:ProgramFiles\CMake\bin", "$env:LOCALAPPDATA\Microsoft\WinGet\Links")) {
        if ((Test-Path $p) -and ($env:Path -notlike "*$p*")) { $env:Path = "$p;$env:Path" }
    }
}
