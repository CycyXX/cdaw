#!/usr/bin/env bash
# Moves CDAW's plugins to the latest cdaw-plugins, then rebuilds and publishes CDAW: scripts/update-plugins.cmake
# (the counterpart of Update-Plugins.bat).
# CDAW's Plugins > Check for Plugin Updates runs this with --restart <pid>, to wait for that CDAW to close and
# start it again.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
root="$(pwd)"

restart=0 pid=""
if [ "${1:-}" = "--restart" ]; then
    restart=1
    pid="${2:-}"
fi

fail() { echo; echo "UPDATE FAILED: see the lines above. Start CDAW from dist/CDAW/CDAW."; [ "$restart" = 1 ] && read -rp "Press Enter to close. " _; exit 1; }

if [ "$restart" = 1 ] && [ -n "$pid" ]; then
    echo "Waiting for CDAW to close..."
    for _ in $(seq 1 240); do
        kill -0 "$pid" 2>/dev/null || break
        sleep 0.5
    done
    if kill -0 "$pid" 2>/dev/null; then
        echo "NOT updated: CDAW is still open. Close it, then run Update-Plugins.sh."
        fail
    fi
fi

nice -n 10 cmake -P scripts/update-plugins.cmake || fail

if [ "$restart" = 1 ]; then
    echo; echo "Starting CDAW."
    setsid nohup "$root/dist/CDAW/CDAW" >/dev/null 2>&1 &
    sleep 1
else
    echo; echo "Done. Start CDAW from dist/CDAW/CDAW."
fi
