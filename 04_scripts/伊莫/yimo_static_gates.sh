#!/usr/bin/env bash
# 伊莫 1.2.0 正式包交付前静态门禁。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
FINAL="$NIXIANG/08_output/伊莫/伊莫_1.2.0_yimo-releaseSigned.apk"
YIMO="$NIXIANG/mod-menu/mod-menu-games/yimo"
[ -f "$FINAL" ] || { echo "ERROR: missing release APK" >&2; exit 1; }
echo "[static] Guard release verify"
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$YIMO" --game-id ym --package com.x.yimoo.official --release --apksigner "$NIXIANG_APKSIGNER" >/dev/null
echo "[static] XGYX container verify"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX >/dev/null
echo "[static] release code clean"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$YIMO/native/YimoMod.cpp"
echo "[static] release native has no diagnostic channel markers"
"$PY" - "$YIMO/build/payload/libyimo_hook.so" <<'PY'
import sys
d=open(sys.argv[1],'rb').read()
for s in (b'StarryDiag',b'yimo_diag_lua',b'_diagTick',b'motionprobe',b'STARRY_DIAG'):
    if s in d: raise SystemExit('diagnostic marker in release hook: '+s.decode())
print('  clean')
PY
echo "[static] shared template unchanged"
git -C "$NIXIANG" diff --quiet -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/bootstrap-shared mod-menu/tools mod-menu/README.md mod-menu/MENU_DEFENSE_PLAN.md
echo "[static] other private games unchanged"
changed="$(git -C "$NIXIANG" diff --name-only -- mod-menu/mod-menu-games | grep -v '^mod-menu/mod-menu-games/yimo/' || true)"
[ -z "$changed" ] || { echo "ERROR: other game project changed: $changed" >&2; exit 1; }
echo "[static] final apk md5=$(md5sum "$FINAL" | awk '{print $1}') sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "DONE static_gates"
