#!/usr/bin/env bash
# Push 92c4e162 app.dcf to home-win and trigger Downloader 开始 (never 擦除).
set -euo pipefail
HOST="${HOME_WIN_HOST:-192.168.31.239}"
USER="${HOME_WIN_USER:-yjx}"
DCF_SRC="${DCF_SRC:-/home/yjx/rv1106b/ac658/sdk/app/projects/AB5682C_240/Output/bin/app.dcf}"
EXPECTED_SHA="87f12d5d15b26232b43512d14c2e889837958c66a846ace67123a0fe0ade2c44"
PS1="$(cd "$(dirname "$0")" && pwd)/flash_home_win.ps1"

sha256sum "$DCF_SRC" | awk -v e="$EXPECTED_SHA" '$1!=e{print "hash mismatch:",$1; exit 1}'
echo "local dcf ok"

scp -o BatchMode=yes "$DCF_SRC" "${USER}@${HOST}:D:/test/ac658.dcf"
scp -o BatchMode=yes "$PS1" "${USER}@${HOST}:D:/test/flash_home_win.ps1"
ssh -o BatchMode=yes "${USER}@${HOST}" powershell -NoProfile -ExecutionPolicy Bypass -File D:/test/flash_home_win.ps1
