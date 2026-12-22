#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PPKDC2="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$PPKDC2/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$PPKDC2/build/guard" "$PPKDC2/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games ppkdc2 \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$PPKDC2/host/src/main/cpp/guard_params.h" \
  --state "$PPKDC2/build/guard/state.json" >/dev/null
rm -rf "$PPKDC2/host/.cxx" "$PPKDC2/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$PPKDC2/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$PPKDC2/host/src/main/cpp/guard.cpp"
# 私有 host 副本补丁（模板文件不改）：允许每个 INPUT 使用唯一 actionId 前缀 gameplay.custom.apply.*
"$NIXIANG_PYTHON" - "$DST_HOST/LocalMenuHost.java" <<'PY'
import sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
old = 'if ("gameplay.custom.apply".equals(actionId)) {'
new = 'if ("gameplay.custom.apply".equals(actionId) || actionId.startsWith("gameplay.custom.apply.")) {'
if old in s:
    s = s.replace(old, new, 1)
    open(p, "w", encoding="utf-8").write(s)
    print("patched private LocalMenuHost custom apply prefix")
elif new not in s:
    raise SystemExit("LocalMenuHost custom apply patch point not found")
PY
(cd "$PPKDC2" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$PPKDC2/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$PPKDC2/build/payload"
cp -f "$APK" "$PPKDC2/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$PPKDC2/build/payload/menu.apk" "$PPKDC2/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
name = "lib/arm64-v8a/libstarryguard.so"
data = z.read(name)
open(sys.argv[2], "wb").write(data)
print("guard.so", len(data))
PY
bash "$PPKDC2/scripts/build_hook.sh"
cp -f "$PPKDC2/build/native/arm64-v8a/libppkdc2_hook.so" "$PPKDC2/build/payload/libppkdc2_hook.so"
for f in menu.apk libstarryguard.so libppkdc2_hook.so; do
  [ -s "$PPKDC2/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$PPKDC2/build/payload/$f") B md5=$(md5 -q "$PPKDC2/build/payload/$f")"
done
# Guard schema2 finalize + XGYX cargo（pin 随 cargo 走，跑跑 ZIP 零新增条目）
PKG="com.tencent.tmgp.WePop"
CARGO="$PPKDC2/build/payload/cargo.bin"
PIN="$PPKDC2/build/payload/starry_guard_pin.json"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/pack_guard_payload.py" \
  --game-dir "$PPKDC2" --game-id ppkdc2 --package "$PKG" --version 1.0.0 \
  --menu-apk "$PPKDC2/build/payload/menu.apk" --hook-so "$PPKDC2/build/payload/libppkdc2_hook.so" \
  --hook-name libppkdc2_hook.so --guard-so "$PPKDC2/build/payload/libstarryguard.so" \
  --cargo-out "$CARGO" --pin-out "$PIN" --url https://auth.xgmfyx.cn
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/xgyx_tool.py" pack \
  --menu-apk "$PPKDC2/build/payload/menu.apk" --hook-so "$PPKDC2/build/payload/libppkdc2_hook.so" \
  --pin "$PIN" --out "$CARGO" --game-id ppkdc2
echo "[payload] cargo(pin) $(wc -c < "$CARGO") B md5=$(md5 -q "$CARGO")"