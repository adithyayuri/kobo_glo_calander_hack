#!/bin/sh
# Renders the fixture screens with the host binary (kobocal-host).
# Usage: sh tests/render_fixtures.sh [path/to/kobocal-host]
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
BIN=${1:-$HERE/../kobocal-host}
F="$HERE/fixtures"

"$BIN" --config "$F/config.yaml" --fixtures "$F" --now 2026-12-21T21:05 \
    --render "$HERE/out.png"
"$BIN" --config "$F/config.yaml" --fixtures "$F" --now 2026-12-21T21:05 \
    --expanded 2026-12-22 --render "$HERE/out_expanded.png"
"$BIN" --config /nonexistent/config.yaml --now 2026-12-21T21:05 \
    --render "$HERE/out_offline.png"
echo "Rendered out.png, out_expanded.png, out_offline.png in $HERE"
