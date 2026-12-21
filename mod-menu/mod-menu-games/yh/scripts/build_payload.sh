#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YH="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YH/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$YH/build/guard" "$YH/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games yh \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$YH/host/src/main/cpp/guard_params.h" \
  --state "$YH/build/guard/state.json" >/dev/null
rm -rf "$YH/host/.cxx" "$YH/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$YH/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$YH/host/src/main/cpp/guard.cpp"
(cd "$YH" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$YH/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$YH/build/payload"
cp -f "$APK" "$YH/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$YH/build/payload/menu.apk" "$YH/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/arm64-v8a/libstarryguard.so"
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("guard.so", len(data))
PY
bash "$YH/scripts/build_hook.sh"
cp -f "$YH/build/native/arm64-v8a/libyh_hook.so" "$YH/build/payload/libyh_hook.so"
for f in menu.apk libstarryguard.so libyh_hook.so; do
  [ -s "$YH/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$YH/build/payload/$f") B md5=$(md5 -q "$YH/build/payload/$f")"
done
# Guard schema2 finalize + XGYX cargo（pin 随 cargo 走，异环 ZIP 零新增条目）
PKG="com.hottagames.yh.laohu"
CARGO="$YH/build/payload/cargo.bin"
PIN="$YH/build/payload/starry_guard_pin.json"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$YH" --game-id yh --package "$PKG" --version 1.0.0 \
  --menu-apk "$YH/build/payload/menu.apk" --hook-so "$YH/build/payload/libyh_hook.so" \
  --hook-name libyh_hook.so --guard-so "$YH/build/payload/libstarryguard.so" \
  --cargo-out "$CARGO" --pin-out "$PIN" --url https://auth.xgmfyx.cn
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/xgyx_tool.py" pack \
  --menu-apk "$YH/build/payload/menu.apk" --hook-so "$YH/build/payload/libyh_hook.so" \
  --pin "$PIN" --out "$CARGO" --game-id yh
echo "[payload] cargo(pin) $(wc -c < "$CARGO") B md5=$(md5 -q "$CARGO")"
