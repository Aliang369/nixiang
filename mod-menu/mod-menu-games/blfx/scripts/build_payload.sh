#!/usr/bin/env bash
# 爆裂防线 blfx 私有 payload：Guard v2 prepare 新 seed -> 重编 guard.so + menu.apk + libblfx_hook.so
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BLFX="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$BLFX/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python3}"
export ANDROID_HOME="$(cygpath -m "${ANDROID_HOME:-${LOCALAPPDATA:-$HOME/AppData/Local}/Android/Sdk}" 2>/dev/null || echo "${ANDROID_HOME}")"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$(cygpath -m "$NIXIANG_JAVA17" 2>/dev/null || printf '%s' "$NIXIANG_JAVA17")"
rm -f "$BLFX/local.properties"
mkdir -p "$BLFX/build/guard" "$BLFX/host/src/main/cpp"
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games blfx \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$BLFX/host/src/main/cpp/guard_params.h" \
  --state "$BLFX/build/guard/state.json" > "$BLFX/build/guard/prepare_result.json"
"$PY" - "$BLFX" <<'EOF'
import json, sys, pathlib
b = pathlib.Path(sys.argv[1])
state = json.loads((b / 'build/guard/state.json').read_text(encoding='utf-8'))
order = state['layer_order']
assert len(order) == 12 and sorted(order) == list(range(12)), 'invalid 12-layer permutation: %r' % order
hdr = (b / 'host/src/main/cpp/guard_params.h').read_text(encoding='utf-8')
assert 'GUARD_LAYER_ORDER[12]' in hdr and state['core_build_id'] in hdr and state['watermark'] in hdr
print('[guard prepare] core_build_id=%s watermark=%s params_variant=%s layer_order=%s' % (
    state['core_build_id'], state['watermark'], state['params_variant'], order))
EOF
rm -rf "$BLFX/host/.cxx" "$BLFX/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$BLFX/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$BLFX/host/src/main/cpp/guard.cpp"
(cd "$BLFX" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$BLFX/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$BLFX/build/payload"
cp -f "$APK" "$BLFX/build/payload/menu.apk"
"$PY" - "$(cygpath -m "$BLFX/build/payload/menu.apk")" "$(cygpath -m "$BLFX/build/payload/libstarryguard.so")" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    data = z.read('lib/arm64-v8a/libstarryguard.so')
    dex = z.read('classes.dex')
assert len(data) > 100000, 'guard so too small'
for tok in (b'com/starry/menu/host/BlfxOverlayHost', b'com/starry/menu/host/BlfxMenuHost', b'com/starry/menu/host/StarlightCatalog'):
    assert tok in dex, 'menu.apk missing ' + tok.decode()
for tok in (b'combat.damageMultiplier', b'combat.invincible', b'combat.battleSpeed'):
    assert tok in dex, 'menu.apk missing feature id ' + tok.decode()
open(sys.argv[2], 'wb').write(data)
print('guard.so', len(data), 'extracted from menu.apk; menu classes verified')
PY
bash "$BLFX/scripts/build_hook.sh"
cp -f "$BLFX/build/native/arm64-v8a/libblfx_hook.so" "$BLFX/build/payload/libblfx_hook.so"
for f in menu.apk libstarryguard.so libblfx_hook.so; do
  [ -s "$BLFX/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$BLFX/build/payload/$f" | tr -d ' ') B sha256=$($PY -c "import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest())" "$(cygpath -m "$BLFX/build/payload/$f")")"
done
