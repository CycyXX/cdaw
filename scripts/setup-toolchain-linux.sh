#!/usr/bin/env bash
# Installs what CDAW needs to build on Linux (the counterpart of setup-toolchain.ps1): a C++ compiler, CMake,
# Ninja and the development files JUCE links against. Supports Fedora (dnf) and Debian / Ubuntu (apt).
# Asks for your password through sudo. Add --no-sudo to print the command instead of running it.
set -euo pipefail

if [ -r /etc/os-release ]; then . /etc/os-release; fi
ids=" ${ID:-} ${ID_LIKE:-} "

pre=()
if [[ "$ids" == *" fedora "* || "$ids" == *" rhel "* ]]; then
    cmd=(dnf install -y gcc-c++ cmake ninja-build git pkgconf-pkg-config
         alsa-lib-devel pipewire-jack-audio-connection-kit-devel
         freetype-devel fontconfig-devel
         libX11-devel libXext-devel libXinerama-devel libXrandr-devel libXcursor-devel libXcomposite-devel libXrender-devel
         mesa-libGL-devel lame-libs ccache)
elif [[ "$ids" == *" debian "* || "$ids" == *" ubuntu "* ]]; then
    pre=(apt-get update)
    cmd=(apt-get install -y g++ cmake ninja-build git pkg-config
         libasound2-dev libjack-jackd2-dev libfreetype-dev libfontconfig1-dev
         libx11-dev libxext-dev libxinerama-dev libxrandr-dev libxcursor-dev libxcomposite-dev libxrender-dev
         libglu1-mesa-dev mesa-common-dev libmp3lame0 ccache xvfb)
else
    echo "Unknown distribution (${PRETTY_NAME:-?}). You need: a C++20 compiler, CMake 3.25+, Ninja, git, and the" >&2
    echo "development packages for ALSA, JACK, FreeType, Fontconfig, X11 (Xext Xinerama Xrandr Xcursor Xcomposite Xrender) and OpenGL." >&2
    exit 1
fi

if [ "${1:-}" = "--no-sudo" ] || [ "$(id -u)" = 0 ]; then
    prefix=()
else
    prefix=(sudo)
fi

if [ "${1:-}" = "--no-sudo" ]; then
    if [ ${#pre[@]} -gt 0 ]; then echo "${pre[*]}"; fi
    echo "${cmd[*]}"
    exit 0
fi

if [ ${#pre[@]} -gt 0 ]; then "${prefix[@]}" "${pre[@]}"; fi
"${prefix[@]}" "${cmd[@]}"
