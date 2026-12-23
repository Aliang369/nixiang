#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YIMO="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YIMO/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$YIMO/build/guard" "$YIMO/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games ym \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$YIMO/host/src/main/cpp/guard_params.h" \
  --state "$YIMO/build/guard/state.json" >/dev/null
rm -rf "$YIMO/host/.cxx" "$YIMO/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$YIMO/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$YIMO/host/src/main/cpp/guard.cpp"
(cd "$YIMO" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$YIMO/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$YIMO/build/payload"
cp -f "$APK" "$YIMO/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$YIMO/build/payload/menu.apk" "$YIMO/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/arm64-v8a/libstarryguard.so"
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("guard.so", len(data))
PY
bash "$YIMO/scripts/build_hook.sh"
if [ "${YIMO_DIAG:-0}" = "1" ]; then
  HOOK="$YIMO/build/native-diag/arm64-v8a/libyimo_hook.so"
  printf 'diag\n' > "$YIMO/build/payload/variant.txt"
else
  HOOK="$YIMO/build/native/arm64-v8a/libyimo_hook.so"
  printf 'release\n' > "$YIMO/build/payload/variant.txt"
fi
cp -f "$HOOK" "$YIMO/build/payload/libyimo_hook.so"
for f in menu.apk libstarryguard.so libyimo_hook.so; do
  [ -s "$YIMO/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$YIMO/build/payload/$f") B md5=$(md5sum "$YIMO/build/payload/$f" | awk '{print $1}')"
done
