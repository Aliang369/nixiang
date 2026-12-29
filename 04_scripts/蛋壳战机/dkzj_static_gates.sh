#!/usr/bin/env bash
# 蛋壳战机 1.7.0 静态门禁：Guard v2 / XGYX / 正式包清洁 / 装机前门禁 / 私有工程隔离。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="蛋壳战机"
VERSION="1.7.0"
PKG="com.survivor.acecn"
GAME_DIR="$NIXIANG/mod-menu/mod-menu-games/dkzj"
APK="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_official_vc77_from_emulator.apk"
PY="${NIXIANG_PYTHON:-python}"
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
[ -f "$BASE" ] || { echo "ERROR: missing $BASE" >&2; exit 1; }

echo "[1/5] Guard v2 release verify"
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$GAME_DIR" --game-id dkzj --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[2/5] release code clean"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$GAME_DIR/native/DkzjMod.cpp" --cpp "$GAME_DIR/native/DkzjEntry.cpp"

echo "[3/5] release APK clean"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game "$GAME" --require-aapt2

echo "[4/5] pre-install gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" \
  --cpp "$GAME_DIR/native/DkzjEntry.cpp" \
  --dex "$GAME_DIR/build/bootstrap/classes5.dex" \
  --so "$GAME_DIR/build/native/arm64-v8a/libdkzj_hook.so" \
  --apk "$APK" --base-apk "$BASE" --game "$GAME"

echo "[5/5] Guard state + template isolation"
"$PY" - "$GAME_DIR/build/guard/state.json" <<'PY'
import json, sys
s = json.load(open(sys.argv[1], encoding="utf-8"))
order = s.get("layer_order") or []
if sorted(order) != list(range(12)): raise SystemExit("layer_order is not a 12-layer permutation: %r" % order)
if len(s.get("seed", "")) != 64: raise SystemExit("guard seed missing/len")
if not s.get("core_build_id", "").startswith("gcb_"): raise SystemExit("core_build_id missing")
print("guard state ok core=%s layer_order=%r" % (s.get("core_build_id"), order))
PY
if ! git -C "$NIXIANG" diff --quiet -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/bootstrap-shared mod-menu/tools; then
  echo "ERROR: shared mod-menu template has uncommitted changes" >&2; exit 1
fi
echo "static gates PASS"
