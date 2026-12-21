#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
JFQS="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$JFQS/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$JFQS/build/guard" "$JFQS/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games jfqs \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$JFQS/host/src/main/cpp/guard_params.h" \
  --state "$JFQS/build/guard/state.json" >/dev/null
rm -rf "$JFQS/host/.cxx" "$JFQS/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$JFQS/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$JFQS/host/src/main/cpp/guard.cpp"
(cd "$JFQS" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$JFQS/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$JFQS/build/payload"
cp -f "$APK" "$JFQS/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$JFQS/build/payload/menu.apk" "$JFQS/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/arm64-v8a/libstarryguard.so"
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("guard.so", len(data))
PY
bash "$JFQS/scripts/build_hook.sh"
cp -f "$JFQS/build/native/arm64-v8a/libjfqs_hook.so" "$JFQS/build/payload/libjfqs_hook.so"
for f in menu.apk libstarryguard.so libjfqs_hook.so; do
  [ -s "$JFQS/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$JFQS/build/payload/$f") B md5=$(md5 -q "$JFQS/build/payload/$f")"
done
