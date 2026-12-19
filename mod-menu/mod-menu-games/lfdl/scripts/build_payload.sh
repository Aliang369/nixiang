#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
LFDL="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$LFDL/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-/c/Users/Administrator/AppData/Local/Android/Sdk}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$LFDL/build/guard" "$LFDL/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games lfdl \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$LFDL/host/src/main/cpp/guard_params.h" \
  --state "$LFDL/build/guard/state.json" >/dev/null
rm -rf "$LFDL/host/.cxx" "$LFDL/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$LFDL/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$LFDL/host/src/main/cpp/guard.cpp"
(cd "$LFDL" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$LFDL/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$LFDL/build/payload"
cp -f "$APK" "$LFDL/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$LFDL/build/payload/menu.apk" "$LFDL/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/arm64-v8a/libstarryguard.so"
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("guard.so", len(data))
PY
bash "$LFDL/scripts/build_hook.sh"
cp -f "$LFDL/build/native/arm64-v8a/liblfdl_hook.so" "$LFDL/build/payload/liblfdl_hook.so"
for f in menu.apk libstarryguard.so liblfdl_hook.so; do
  [ -s "$LFDL/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$LFDL/build/payload/$f") B md5=$(md5 -q "$LFDL/build/payload/$f")"
done
