#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YUJIAN="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YUJIAN/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$YUJIAN/build/guard" "$YUJIAN/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games yujian \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$YUJIAN/host/src/main/cpp/guard_params.h" \
  --state "$YUJIAN/build/guard/state.json" >/dev/null
rm -rf "$YUJIAN/host/.cxx" "$YUJIAN/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$YUJIAN/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$YUJIAN/host/src/main/cpp/guard.cpp"
(cd "$YUJIAN" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$YUJIAN/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$YUJIAN/build/payload"
cp -f "$APK" "$YUJIAN/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$YUJIAN/build/payload/menu.apk" "$YUJIAN/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/arm64-v8a/libstarryguard.so"
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("guard.so", len(data))
PY
bash "$YUJIAN/scripts/build_hook.sh"
cp -f "$YUJIAN/build/native/arm64-v8a/libyujian_hook.so" "$YUJIAN/build/payload/libyujian_hook.so"
for f in menu.apk libstarryguard.so libyujian_hook.so; do
  [ -s "$YUJIAN/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$YUJIAN/build/payload/$f") B md5=$(md5 -q "$YUJIAN/build/payload/$f")"
done
