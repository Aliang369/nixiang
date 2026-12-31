#!/usr/bin/env bash
# 蔚蓝档案 3.0.2：Guard v2 prepare（每次新随机 seed/12 层顺序）+ 私有菜单 APK（仅 arm64-v8a）+ guard.so + hook.so。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GAME_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$GAME_DIR/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export PYTHONUTF8=1
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
rm -f "$GAME_DIR/local.properties"
mkdir -p "$GAME_DIR/build/guard" "$GAME_DIR/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games "wlda" \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$GAME_DIR/host/src/main/cpp/guard_params.h" \
  --state "$GAME_DIR/build/guard/state.json" > "$GAME_DIR/build/guard/prepare_out.json"

# 断言每次构建产生 12 层合法随机置换，且 state 含新 seed/watermark/core_build_id
"${NIXIANG_PYTHON:-python}" - "$GAME_DIR/build/guard/state.json" <<'PY'
import json, sys
s = json.load(open(sys.argv[1], encoding='utf-8'))
lo = s.get('layer_order') or []
assert len(lo) == 12 and sorted(lo) == list(range(12)), 'layer_order not 12-layer permutation: %r' % lo
assert len(s.get('seed', '')) == 64 and s.get('core_build_id', '').startswith('gcb_'), 'bad guard state identity'
print('[guard] prepare core=%s wm=%s params_variant=%s layer_order=%s' % (s['core_build_id'], s['watermark'], s['params_variant'], lo))
PY

rm -rf "$GAME_DIR/host/.cxx" "$GAME_DIR/host/build" "$GAME_DIR/build/template"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$GAME_DIR/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$GAME_DIR/host/src/main/cpp/guard.cpp"
(cd "$GAME_DIR" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$GAME_DIR/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$GAME_DIR/build/payload"
cp -f "$APK" "$GAME_DIR/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$GAME_DIR/build/payload/menu.apk" "$GAME_DIR/build/payload/libstarryguard-arm64-v8a.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
names = z.namelist()
assert 'lib/arm64-v8a/libstarryguard.so' in names, 'menu.apk missing arm64 guard.so'
assert 'lib/x86_64/libstarryguard.so' not in names, 'menu.apk must be arm64-only per ABI constraint'
data = z.read('lib/arm64-v8a/libstarryguard.so')
open(sys.argv[2], 'wb').write(data)
print('guard.so arm64-v8a', len(data))
PY
bash "$GAME_DIR/scripts/build_hook.sh"
cp -f "$GAME_DIR/build/native/arm64-v8a/libwlda_hook.so" "$GAME_DIR/build/payload/libwlda_hook-arm64-v8a.so"
printf 'release\n' > "$GAME_DIR/build/payload/variant.txt"
for f in menu.apk libstarryguard-arm64-v8a.so libwlda_hook-arm64-v8a.so; do
  [ -s "$GAME_DIR/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$GAME_DIR/build/payload/$f") B md5=$(md5sum "$GAME_DIR/build/payload/$f" | awk '{print $1}')"
done
