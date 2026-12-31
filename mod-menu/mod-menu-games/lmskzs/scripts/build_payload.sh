#!/usr/bin/env bash
# 绿梦新 mod-menu 私有载荷：Guard prepare 新 seed + 模板通用 host 同步 + Gradle menu.apk + hook.so + guard.so
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
LMSKZS="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$LMSKZS/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$LMSKZS/build/guard" "$LMSKZS/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games lmskzs \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$LMSKZS/host/src/main/cpp/guard_params.h" \
  --state "$LMSKZS/build/guard/state.json" >/dev/null
rm -rf "$LMSKZS/host/.cxx" "$LMSKZS/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$LMSKZS/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$LMSKZS/host/src/main/cpp/guard.cpp"
(cd "$LMSKZS" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$LMSKZS/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$LMSKZS/build/payload"
cp -f "$APK" "$LMSKZS/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$LMSKZS/build/payload/menu.apk" "$LMSKZS/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/arm64-v8a/libstarryguard.so"
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("guard.so", len(data))
PY
bash "$LMSKZS/scripts/build_hook.sh"
if [ "${LMSKZS_DIAG:-0}" = "1" ]; then
  HOOK="$LMSKZS/build/native-diag/arm64-v8a/liblmskzs_hook.so"
  printf 'diag\n' > "$LMSKZS/build/payload/variant.txt"
else
  HOOK="$LMSKZS/build/native/arm64-v8a/liblmskzs_hook.so"
  printf 'release\n' > "$LMSKZS/build/payload/variant.txt"
fi
cp -f "$HOOK" "$LMSKZS/build/payload/liblmskzs_hook.so"
for f in menu.apk libstarryguard.so liblmskzs_hook.so; do
  [ -s "$LMSKZS/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$LMSKZS/build/payload/$f") B md5=$(md5sum "$LMSKZS/build/payload/$f" | awk '{print $1}')"
done
