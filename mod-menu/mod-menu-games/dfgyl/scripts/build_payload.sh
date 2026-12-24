#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
DFGYL="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$DFGYL/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$DFGYL/build/guard" "$DFGYL/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games dfgyl \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$DFGYL/host/src/main/cpp/guard_params.h" \
  --state "$DFGYL/build/guard/state.json" >/dev/null
rm -rf "$DFGYL/host/.cxx" "$DFGYL/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$DFGYL/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$DFGYL/host/src/main/cpp/guard.cpp"
(cd "$DFGYL" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$DFGYL/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$DFGYL/build/payload"
cp -f "$APK" "$DFGYL/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$DFGYL/build/payload/menu.apk" "$DFGYL/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/arm64-v8a/libstarryguard.so"
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("guard.so", len(data))
PY
bash "$DFGYL/scripts/build_hook.sh"
cp -f "$DFGYL/build/native/arm64-v8a/libdfgyl_hook.so" "$DFGYL/build/payload/libdfgyl_hook.so"
for f in menu.apk libstarryguard.so libdfgyl_hook.so; do
  [ -s "$DFGYL/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$DFGYL/build/payload/$f") B md5=$(md5 -q "$DFGYL/build/payload/$f")"
done
