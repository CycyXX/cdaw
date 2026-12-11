#!/usr/bin/env bash
# Builds CDAW and puts it in dist/CDAW (the counterpart of Build-CDAW.bat).
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"

./scripts/build.sh --target CDAW || { echo; echo "BUILD FAILED"; exit 1; }
cmake -P scripts/publish.cmake || { echo; echo "PUBLISH FAILED: see the lines above"; exit 1; }
echo
echo "Done. Start CDAW from dist/CDAW/CDAW."
echo "The VST3s for other hosts are installed from cdaw-plugins."
