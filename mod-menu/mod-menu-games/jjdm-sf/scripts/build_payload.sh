#!/usr/bin/env bash
# 境界刀鸣私服：Guard v2 prepare（新 seed/12 层随机）+ 私有菜单 APK + Guard so(arm64+x86_64) + clean hook(arm64+x86_64)。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GAME_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$GAME_DIR/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$GAME_DIR/build/guard" "$GAME_DIR/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games "jjdm-sf" \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$GAME_DIR/host/src/main/cpp/guard_params.h" \
  --state "$GAME_DIR/build/guard/state.json" >/dev/null
rm -rf "$GAME_DIR/host/.cxx" "$GAME_DIR/host/build"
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
for abi in arm64-v8a x86_64; do
  "${NIXIANG_PYTHON:-python}" - "$GAME_DIR/build/payload/menu.apk" "$GAME_DIR/build/payload/libstarryguard-$abi.so" "$abi" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/%s/libstarryguard.so" % sys.argv[3]
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("guard.so", sys.argv[3], len(data))
PY
done
bash "$GAME_DIR/scripts/build_hook.sh"
for abi in arm64-v8a x86_64; do
  cp -f "$GAME_DIR/build/native/$abi/libjjdm_sf_hook.so" "$GAME_DIR/build/payload/libjjdm_sf_hook-$abi.so"
done
printf 'release\n' > "$GAME_DIR/build/payload/variant.txt"
for f in menu.apk libstarryguard-arm64-v8a.so libstarryguard-x86_64.so libjjdm_sf_hook-arm64-v8a.so libjjdm_sf_hook-x86_64.so; do
  [ -s "$GAME_DIR/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$GAME_DIR/build/payload/$f") B md5=$(md5sum "$GAME_DIR/build/payload/$f" | awk '{print $1}')"
done
