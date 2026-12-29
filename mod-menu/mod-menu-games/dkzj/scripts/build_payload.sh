#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
DKZJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$DKZJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$DKZJ/build/guard" "$DKZJ/host/src/main/cpp"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games dkzj \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$DKZJ/host/src/main/cpp/guard_params.h" \
  --state "$DKZJ/build/guard/state.json" >/dev/null
rm -rf "$DKZJ/host/.cxx" "$DKZJ/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$DKZJ/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$DKZJ/host/src/main/cpp/guard.cpp"
(cd "$DKZJ" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$DKZJ/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$DKZJ/build/payload"
cp -f "$APK" "$DKZJ/build/payload/menu.apk"
"$NIXIANG_PYTHON" - "$DKZJ/build/payload/menu.apk" "$DKZJ/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/arm64-v8a/libstarryguard.so"
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("guard.so", len(data))
PY
bash "$DKZJ/scripts/build_hook.sh"
cp -f "$DKZJ/build/native/arm64-v8a/libdkzj_hook.so" "$DKZJ/build/payload/libdkzj_hook.so"
printf 'release\n' > "$DKZJ/build/payload/variant.txt"
for f in menu.apk libstarryguard.so libdkzj_hook.so; do
  [ -s "$DKZJ/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$DKZJ/build/payload/$f") B md5=$(md5sum "$DKZJ/build/payload/$f" | awk '{print $1}')"
done
