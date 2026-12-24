#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YSZX="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YSZX/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export ANDROID_HOME="${ANDROID_HOME:-/c/Users/Administrator/AppData/Local/Android/Sdk}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export JAVA_HOME="$NIXIANG_JAVA17"
mkdir -p "$YSZX/build/guard" "$YSZX/host/src/main/cpp"
"${NIXIANG_PYTHON:-python}" "$NIXIANG/mod-menu/tools/guard_build.py" prepare \
  --version "1.0.0" --games yszx \
  --host-cert-sha256 "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" \
  --header "$YSZX/host/src/main/cpp/guard_params.h" \
  --state "$YSZX/build/guard/state.json" >/dev/null
# 勇士之心运行时签名伪装使 PackageManager 返回官方证书；GuardBoot 需同时信任官方与星光证书。
"${NIXIANG_PYTHON:-python}" - "$YSZX/build/guard/state.json" <<'PY'
import json, sys
p = sys.argv[1]
s = json.load(open(p, encoding='utf-8'))
off = 'de8a75d30a1831f3ddc83f38f285513110fde9ab919fb4e471653f86b5083e0a'
if off not in s['host_certs']:
    s['host_certs'].append(off)
json.dump(s, open(p, 'w', encoding='utf-8'), ensure_ascii=False, indent=2)
print('host_certs', s['host_certs'])
PY
rm -rf "$YSZX/host/.cxx" "$YSZX/host/build"
TPL_HOST="$NIXIANG/mod-menu/app/src/main/java/com/starry/menu/host"
DST_HOST="$YSZX/host/src/main/java/com/starry/menu/host"
for f in GuardAccountCache.java LocalMenuHost.java MenuShellActivity.java RemoteAccountGateway.java RemoteNativeMenuGateway.java; do
  cp -f "$TPL_HOST/$f" "$DST_HOST/$f"
done
cp -f "$NIXIANG/mod-menu/app/src/main/cpp/guard.cpp" "$YSZX/host/src/main/cpp/guard.cpp"
(cd "$YSZX" && ./gradlew :host:assembleRelease --offline --console=plain --no-daemon)
APK="$YSZX/host/build/outputs/apk/release/host-release-unsigned.apk"
[ -f "$APK" ] || { echo "ERROR: payload APK missing: $APK" >&2; exit 1; }
mkdir -p "$YSZX/build/payload"
cp -f "$APK" "$YSZX/build/payload/menu.apk"
"${NIXIANG_PYTHON:-python}" - "$YSZX/build/payload/menu.apk" "$YSZX/build/payload/libstarryguard.so" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
data = z.read('lib/arm64-v8a/libstarryguard.so')
open(sys.argv[2], 'wb').write(data)
print('guard.so', len(data))
PY
bash "$YSZX/scripts/build_hook.sh"
cp -f "$YSZX/build/native/arm64-v8a/libyszx_hook.so" "$YSZX/build/payload/libyszx_hook.so"
for f in menu.apk libstarryguard.so libyszx_hook.so; do
  [ -s "$YSZX/build/payload/$f" ] || { echo "ERROR: missing payload/$f" >&2; exit 1; }
  echo "[payload] $f $(wc -c < "$YSZX/build/payload/$f") B md5=$(md5 -q "$YSZX/build/payload/$f")"
done
