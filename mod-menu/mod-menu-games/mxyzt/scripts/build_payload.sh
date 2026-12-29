#!/usr/bin/env bash
# 冒险与征途私有构建：Guard v2 prepare（新 seed/12 层随机）+ 私有菜单 APK + Guard so + clean hook。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
MXYZT="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$MXYZT/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$MXYZT/build/guard" "$MXYZT/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games mxyzt \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$MXYZT/host/src/main/cpp/guard_params.h" \
  --state "$MXYZT/build/guard/state.json" >/dev/null
rm -rf "$MXYZT/host/.cxx" "$MXYZT/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$MXYZT/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$MXYZT/host/src/main/cpp/guard.cpp"
(cd "$MXYZT" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$MXYZT/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$MXYZT/build/payload"
cp -f "$APK" "$MXYZT/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$MXYZT/build/payload/menu.apk" "$MXYZT/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
data = z.read('lib/arm64-v8a/libstarryguard.so')
open(sys.argv[2], 'wb').write(data)
print('guard.so', len(data))
PY
bash "$MXYZT/scripts/build_hook.sh"
if [ "${MXYZT_DIAG:-0}" = "1" ]; then
  HOOK="$MXYZT/build/native-diag/arm64-v8a/libmxyzt_hook.so"
  printf 'diag\n' > "$MXYZT/build/payload/variant.txt"
else
  HOOK="$MXYZT/build/native/arm64-v8a/libmxyzt_hook.so"
  printf 'release\n' > "$MXYZT/build/payload/variant.txt"
fi
cp -f "$HOOK" "$MXYZT/build/payload/libmxyzt_hook.so"
for f in menu.apk libstarryguard.so libmxyzt_hook.so; do
  [ -s "$MXYZT/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$MXYZT/build/payload/$f") B md5=$(md5sum "$MXYZT/build/payload/$f" | awk '{print $1}')"
done