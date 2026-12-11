#!/usr/bin/env bash
# Configures and builds CDAW on Linux (the counterpart of build.ps1). The work is in scripts/build.cmake.
#   ./scripts/build.sh                          # RelWithDebInfo, build only
#   ./scripts/build.sh --preset linux-debug --test
#   ./scripts/build.sh --target CDAW_Tests --test
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

args=()
while [ $# -gt 0 ]; do
    case "$1" in
        --preset) args+=("-DPRESET=$2"); shift 2 ;;
        --target) args+=("-DTARGET=$2"); shift 2 ;;
        --test)   args+=("-DTEST=ON"); shift ;;
        --fresh)  args+=("-DFRESH=ON"); shift ;;
        -h|--help) sed -n '2,5p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) echo "Unknown option: $1 (see --help)" >&2; exit 2 ;;
    esac
done

# Below normal priority, inherited by CMake, Ninja and the compilers: builds use every idle core
# but give way to whatever else you're working on.
exec nice -n 10 cmake "${args[@]}" -P "$root/scripts/build.cmake"
