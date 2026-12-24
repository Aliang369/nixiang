#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NHSY2="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$NHSY2/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$NHSY2/build/guard" "$NHSY2/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games nhsy2 \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$NHSY2/host/src/main/cpp/guard_params.h" \
  --state "$NHSY2/build/guard/state.json" >/dev/null
rm -rf "$NHSY2/host/.cxx" "$NHSY2/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$NHSY2/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$NHSY2/host/src/main/cpp/guard.cpp"
(cd "$NHSY2" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$NHSY2/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$NHSY2/build/payload"
cp -f "$APK" "$NHSY2/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$NHSY2/build/payload/menu.apk" "$NHSY2/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/arm64-v8a/libstarryguard.so"
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("guard.so", len(data))
PY
bash "$NHSY2/scripts/build_hook.sh"
cp -f "$NHSY2/build/native/arm64-v8a/libnhsy2_hook.so" "$NHSY2/build/payload/libnhsy2_hook.so"
for f in menu.apk libstarryguard.so libnhsy2_hook.so; do
  [ -s "$NHSY2/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$NHSY2/build/payload/$f") B md5=$(md5 -q "$NHSY2/build/payload/$f")"
done
