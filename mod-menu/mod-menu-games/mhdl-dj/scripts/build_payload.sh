#!/usr/bin/env bash
# 蛮荒大陆私有构建：Guard v2 prepare（新 seed/12 层随机）+ 私有菜单 APK + Guard so + clean hook。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
MHDL_DJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$MHDL_DJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-$(cd "$NIXIANG_BUILD_TOOLS/../.." && pwd)}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$MHDL_DJ/build/guard" "$MHDL_DJ/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games mhdldj \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$MHDL_DJ/host/src/main/cpp/guard_params.h" \
  --state "$MHDL_DJ/build/guard/state.json" >/dev/null
rm -rf "$MHDL_DJ/host/.cxx" "$MHDL_DJ/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$MHDL_DJ/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$MHDL_DJ/host/src/main/cpp/guard.cpp"
(cd "$MHDL_DJ" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$MHDL_DJ/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$MHDL_DJ/build/payload"
cp -f "$APK" "$MHDL_DJ/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$MHDL_DJ/build/payload/menu.apk" "$MHDL_DJ/build/payload/libstarryguard.so" <<'PY'
import os, sys, zipfile
apk, out = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(apk) as z:
    data = z.read('lib/armeabi-v7a/libstarryguard.so')
    items = [(i, z.read(i.filename)) for i in z.infolist()]
open(out, 'wb').write(data)
names = {i.filename for i, _ in items}
if 'lib/arm64-v8a/libstarryguard.so' in names:
    raise SystemExit('unexpected preexisting arm64 guard entry')
# 共享 GuardBoot 固定读取 menu.apk 内 lib/arm64-v8a/libstarryguard.so；
# 本游戏 32 位，真实加载顶层 lib/armeabi-v7a/libstarryguard.so。
# 这里在私有 menu.apk 内补一份同字节 arm64 锚点条目，不改模板与校验链。
tmp = apk + '.tmp'
with zipfile.ZipFile(tmp, 'w') as zo:
    for info, payload in items:
        zo.writestr(info, payload)
    anchor = zipfile.ZipInfo('lib/arm64-v8a/libstarryguard.so', date_time=(2020, 1, 1, 0, 0, 0))
    anchor.compress_type = zipfile.ZIP_DEFLATED
    anchor.external_attr = 0o644 << 16
    zo.writestr(anchor, data)
os.replace(tmp, apk)
print('guard.so', len(data), 'anchor=lib/arm64-v8a/libstarryguard.so')
PY
bash "$MHDL_DJ/scripts/build_hook.sh"
if [ "${MHDL_DJ_DIAG:-0}" = "1" ]; then
  HOOK="$MHDL_DJ/build/native-diag/armeabi-v7a/libmhdldj_hook.so"
  printf 'diag\n' > "$MHDL_DJ/build/payload/variant.txt"
else
  HOOK="$MHDL_DJ/build/native/armeabi-v7a/libmhdldj_hook.so"
  printf 'release\n' > "$MHDL_DJ/build/payload/variant.txt"
fi
cp -f "$HOOK" "$MHDL_DJ/build/payload/libmhdldj_hook.so"
for f in menu.apk libstarryguard.so libmhdldj_hook.so; do
  [ -s "$MHDL_DJ/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$MHDL_DJ/build/payload/$f") B md5=$(md5sum "$MHDL_DJ/build/payload/$f" | awk '{print $1}')"
done