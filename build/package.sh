#!/bin/sh
# package.sh - build a zip to unpack at the root of the Kobo drive.
# Layout inside the zip:
#   .adds/kobocal/...        binary, scripts, assets, example config
#   .adds/nm/kobocal         NickelMenu entry
# Never ships a real config.yaml and never includes credentials.
#
# Usage: sh build/package.sh [path/to/kobocal] [out.zip]
set -e

HERE=$(cd "$(dirname "$0")/.." && pwd)
BIN=${1:-$HERE/kobocal}
OUT=${2:-$HERE/kobocal-kobo.zip}
ZONEINFO=${ZONEINFO:-/usr/share/zoneinfo}
STRIP=${STRIP:-arm-kobo-linux-gnueabihf-strip}

[ -x "$BIN" ] || { echo "package.sh: binary not found: $BIN" >&2; exit 1; }

STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
A="$STAGE/.adds/kobocal"
mkdir -p "$A/fonts" "$A/zoneinfo" "$STAGE/.adds/nm"

cp "$BIN" "$A/kobocal"
if [ -x "$STRIP" ]; then "$STRIP" "$A/kobocal" || true; fi
chmod 755 "$A/kobocal"

cp "$HERE/scripts/start.sh" "$A/start.sh"
cp "$HERE/scripts/wifi.sh" "$A/wifi.sh"
chmod 755 "$A/start.sh" "$A/wifi.sh"

cp "$HERE/assets/config.example.yaml" "$A/config.example.yaml"
if [ -r "$HERE/assets/cacert.pem" ]; then
    cp "$HERE/assets/cacert.pem" "$A/cacert.pem"
else
    cp /etc/ssl/certs/ca-certificates.crt "$A/cacert.pem"
fi

# Fonts: regular + bold, with the DejaVu license.
cp "$HERE/assets/fonts/DejaVuSans.ttf" "$A/fonts/"
cp "$HERE/assets/fonts/DejaVuSans-Bold.ttf" "$A/fonts/"
cp "$HERE/assets/fonts/LICENSE-DejaVu.txt" "$A/fonts/"

# Third-party licenses (FBInk, curl, mbedTLS, libyaml, libical, expat,
# nlohmann/json, stb).
if [ -d "$HERE/assets/licenses" ]; then
    cp -r "$HERE/assets/licenses" "$A/licenses"
fi

# Developer helper: reboot after 5 minutes. Only copy it when explicitly
# asked (DEV_MODE=1), so a production install never auto-reboots.
if [ "${DEV_MODE:-0}" = "1" ]; then
    : > "$A/dev_mode"
fi

# Real copies of the zone files (cp -L follows symlinks like UTC -> Etc/UTC).
if [ -d "$ZONEINFO" ]; then
    SAVED_PWD=$(pwd)
    cd "$ZONEINFO"
    find . -type f ! -path './posix/*' ! -path './right/*' -print | while IFS= read -r f; do
        d="$A/zoneinfo/${f#./}"
        mkdir -p "$(dirname "$d")"
        cp -L "$f" "$d"
    done
    cd "$SAVED_PWD"
else
    echo "package.sh: warning: $ZONEINFO not found; timezone database missing" >&2
fi

# NickelMenu entry.
cat > "$STAGE/.adds/nm/kobocal" <<'EOF'
menu_item:main:Calendar:cmd_spawn:quiet:exec /mnt/onboard/.adds/kobocal/start.sh
EOF

rm -f -- "$OUT"
# Info-ZIP does not accept `--` before the archive name, so pass an absolute
# path instead (which also protects archives whose names start with '-').
OUT="$(cd "$(dirname "$OUT")" && pwd)/$(basename "$OUT")"
if command -v zip >/dev/null 2>&1; then
    (cd "$STAGE" && zip -qr -X "$OUT" .adds)
else
    python3 - "$STAGE" "$OUT" <<'PY'
import os, sys, zipfile
stage, out = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for root, dirs, files in os.walk(os.path.join(stage, '.adds')):
        dirs.sort()
        for name in sorted(files):
            full = os.path.join(root, name)
            rel = os.path.relpath(full, stage).replace(os.sep, '/')
            info = zipfile.ZipInfo(rel)
            st = os.stat(full)
            info.external_attr = ((st.st_mode & 0xFFFF) << 16) | 0o600
            info.compress_type = zipfile.ZIP_DEFLATED
            with open(full, 'rb') as f:
                z.writestr(info, f.read())
PY
fi

echo "Wrote $OUT"
python3 - "$OUT" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
names = z.namelist()
print("files: %d, size: %.1f MB" % (len(names), sum(i.file_size for i in z.infolist()) / 1e6))
for n in names:
    if n.startswith('.adds/nm') or n.endswith('kobocal') or n.endswith('config.example.yaml'):
        print("  " + n)
PY
