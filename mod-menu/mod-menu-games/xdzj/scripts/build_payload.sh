#!/usr/bin/env bash
# 现代战舰 — xdzj 私有 payload：Guard v2 prepare（每次新 seed/随机12层）+ 私有 menu.apk + guard.so + hook.so
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
XDZJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$XDZJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
export GRADLE_OPTS="-Dfile.encoding=UTF-8 ${GRADLE_OPTS:-}"
export JAVA_TOOL_OPTIONS="-Dfile.encoding=UTF-8 ${JAVA_TOOL_OPTIONS:-}"
mkdir -p "$XDZJ/build/guard" "$XDZJ/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games xdzj \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$XDZJ/host/src/main/cpp/guard_params.h" \
  --state "$XDZJ/build/guard/state.json" >/dev/null

python - "$XDZJ/build/guard/state.json" <<'PY'
import json, sys
s = json.load(open(sys.argv[1], encoding="utf-8"))
lo = s.get("layer_order")
if sorted(lo or []) != list(range(12)):
    raise SystemExit("guard state layer_order is not a permutation of 0..11")
if s.get("schema") != 2:
    raise SystemExit("guard state schema != 2")
print("[guard-prepare] core=%s wm=%s variant=%s layer_order=%s" % (s["core_build_id"], s["watermark"], s["params_variant"], lo))
PY

rm -rf "$XDZJ/host/.cxx" "$XDZJ/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$XDZJ/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$XDZJ/host/src/main/cpp/guard.cpp"
(cd "$XDZJ" && bash ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$XDZJ/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$XDZJ/build/payload"
cp -f "$APK" "$XDZJ/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$XDZJ/build/payload/menu.apk" "$XDZJ/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/arm64-v8a/libstarryguard.so"
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("[payload] inner guard.so", len(data), "B")
PY
bash "$XDZJ/scripts/build_hook.sh"
cp -f "$XDZJ/build/native/arm64-v8a/libxdzj_hook.so" "$XDZJ/build/payload/libxdzj_hook.so"
for f in menu.apk libstarryguard.so libxdzj_hook.so; do
  [ -s "$XDZJ/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$XDZJ/build/payload/$f") B md5=$(md5sum "$XDZJ/build/payload/$f" | awk '{print $1}')"
done
