#!/usr/bin/env bash
# 境界刀鸣私服正式包交付前静态门禁。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
FINAL="$NIXIANG/08_output/境界刀鸣私服/境界刀鸣私服_1.27.174003_jjdm-sf-releaseSigned.apk"
GAME_DIR="$NIXIANG/mod-menu/mod-menu-games/jjdm-sf"
HOOK="$GAME_DIR/build/payload/libjjdm_sf_hook-arm64-v8a.so"
HOOK_X86="$GAME_DIR/build/payload/libjjdm_sf_hook-x86_64.so"
[ -f "$FINAL" ] || { echo "ERROR: missing release APK" >&2; exit 1; }
[ -f "$HOOK" ] || { echo "ERROR: missing release hook so" >&2; exit 1; }
[ -f "$HOOK_X86" ] || { echo "ERROR: missing release hook so x86" >&2; exit 1; }
echo "[static] Guard release verify (private dual-ABI verifier)"
"$PY" "$GAME_DIR/scripts/verify_jjdmsf_guard.py" --apk "$FINAL" --game-dir "$GAME_DIR" --game-id "jjdm-sf" --package "com.blade.bd" --release --apksigner "$NIXIANG_APKSIGNER" >/dev/null
echo "[static] XGYX container verify"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX >/dev/null
echo "[static] release code clean"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$GAME_DIR/native/JjdmsfMod.cpp"
echo "[static] release native has no diagnostic channel markers"
"$PY" - "$HOOK" "$HOOK_X86" <<'PY'
import sys
for p in sys.argv[1:]:
    d = open(p, 'rb').read()
    for s in (b'StarryDiag', b'jjdm_diag', b'_diagTick', b'STARRY_DIAG', b'__jjdm_state'):
        if s in d: raise SystemExit('diagnostic marker in release hook: ' + s.decode())
print('  clean')
PY
echo "[static] shared template unchanged"
git -C "$NIXIANG" diff --quiet -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/bootstrap-shared mod-menu/tools mod-menu/guard mod-menu/README.md mod-menu/MENU_DEFENSE_PLAN.md || { echo "ERROR: shared template changed" >&2; exit 1; }
echo "[static] final apk md5=$(md5sum "$FINAL" | awk '{print $1}') sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "DONE static_gates"
