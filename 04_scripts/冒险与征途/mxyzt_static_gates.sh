#!/usr/bin/env bash
# 冒险与征途正式包交付前静态门禁（Guard v2 / XGYX / 代码清洁 / 模板隔离）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
GAME="冒险与征途"
VERSION="1.5.9"
PKG="com.mxyzt.gzmy"
FINAL="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_mxyzt-releaseSigned.apk"
MXYZT="$NIXIANG/mod-menu/mod-menu-games/mxyzt"
[ -f "$FINAL" ] || { echo "ERROR: missing release APK" >&2; exit 1; }
echo "[static] Guard release verify"
"$PY" "$(cygpath -m "$NIXIANG/mod-menu/tools/guard_build.py")" verify --apk "$(cygpath -m "$FINAL")" --game-dir "$(cygpath -m "$MXYZT")" --game-id mxyzt --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER" >/dev/null
echo "[static] XGYX container verify"
"$PY" "$(cygpath -m "$NIXIANG/mod-menu/tools/xgyx_tool.py")" verify "$(cygpath -m "$FINAL")" --id XGYX >/dev/null
echo "[static] release code clean"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$MXYZT/native/MxytzMod.cpp" --cpp "$MXYZT/native/MxytzBattle.cpp" --cpp "$MXYZT/native/MxyztJni.cpp"
echo "[static] release native has no diagnostic channel markers"
"$PY" - "$(cygpath -m "$MXYZT/build/payload/libmxyzt_hook.so")" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read()
for s in (b'MXYZT_GUNNER_DIAG', b'GUNNER_DIAG', b'StarryDiag', b'__DIAG', b'diagProbe'):
    if s in d: raise SystemExit('diagnostic marker in release hook: ' + s.decode())
print('  clean')
PY
echo "[static] shared template unchanged"
git -C "$NIXIANG" diff --quiet -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/bootstrap-shared mod-menu/tools mod-menu/README.md mod-menu/MENU_DEFENSE_PLAN.md
echo "[static] other private games unchanged (allow pre-existing hlsd edits)"
changed="$(git -C "$NIXIANG" status --porcelain -- mod-menu/mod-menu-games | awk '{print $2}' | grep -v '^mod-menu/mod-menu-games/mxyzt/' | grep -v '^mod-menu/mod-menu-games/hlsd/' || true)"
[ -z "$changed" ] || { echo "ERROR: other game project changed: $changed" >&2; exit 1; }
echo "[static] final apk md5=$(md5sum "$FINAL" | awk '{print $1}') sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "DONE static_gates"