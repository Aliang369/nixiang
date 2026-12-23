#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BYZC="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$BYZC/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$BYZC/build/guard" "$BYZC/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games byzc \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$BYZC/host/src/main/cpp/guard_params.h" \
  --state "$BYZC/build/guard/state.json" >/dev/null
rm -rf "$BYZC/host/.cxx" "$BYZC/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$BYZC/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$BYZC/host/src/main/cpp/guard.cpp"
(cd "$BYZC" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$BYZC/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$BYZC/build/payload"
cp -f "$APK" "$BYZC/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$BYZC/build/payload/menu.apk" "$BYZC/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/arm64-v8a/libstarryguard.so"
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("guard.so", len(data))
PY
bash "$BYZC/scripts/build_hook.sh"
cp -f "$BYZC/build/native/arm64-v8a/libbyzc_hook.so" "$BYZC/build/payload/libbyzc_hook.so"
for f in menu.apk libstarryguard.so libbyzc_hook.so; do
  [ -s "$BYZC/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$BYZC/build/payload/$f") B md5=$(md5 -q "$BYZC/build/payload/$f")"
done
