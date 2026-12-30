#!/usr/bin/env bash
# 蛮荒大陆（mhdldj）私有 native hook（HybridCLR 解释器入口 + 压帧桩，Dobby 静态链接）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
MHDL_DJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$MHDL_DJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
[ -d "$NDK" ] || NDK="$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
# --- 编译私有受管 Helper（直购盲盒按钮监听）并生成嵌入头 ---
PY="${NIXIANG_PYTHON:-python}"
BASE="$NIXIANG/02_apks/蛮荒大陆/蛮荒大陆_1.0_official_from_emulator-5558.apk"
REF="$MHDL_DJ/build/helper/ref"
mkdir -p "$REF" "$MHDL_DJ/build/helper" "$MHDL_DJ/native/Includes"
"$PY" - "$(cygpath -m "$BASE")" "$(cygpath -m "$REF")" <<'PY'
import os, sys, zipfile
apk, out = sys.argv[1], sys.argv[2]
want = ['mscorlib.dll', 'System.dll', 'System.Core.dll', 'UnityEngine.dll', 'UnityEngine.UI.dll', 'Assembly-CSharp.dll']
with zipfile.ZipFile(apk) as z:
    for w in want:
        dst = os.path.join(out, w)
        if os.path.exists(dst) and os.path.getsize(dst) > 0:
            continue
        open(dst, 'wb').write(z.read('assets/bin/Data/Managed/' + w))
PY
CSC="/c/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe"
HELPER_DLL="$MHDL_DJ/build/helper/MhdlHelper.dll"
"$CSC" -nologo -noconfig -target:library "-out:$(cygpath -w "$HELPER_DLL")" -nostdlib+ \
  "-r:$(cygpath -w "$REF/mscorlib.dll")" "-r:$(cygpath -w "$REF/System.dll")" \
  "-r:$(cygpath -w "$REF/System.Core.dll")" "-r:$(cygpath -w "$REF/UnityEngine.dll")" \
  "-r:$(cygpath -w "$REF/UnityEngine.UI.dll")" "-r:$(cygpath -w "$REF/Assembly-CSharp.dll")" \
  "$(cygpath -w "$MHDL_DJ/helper/MhdlHelper.cs")"
[ -s "$HELPER_DLL" ] || { echo "ERROR: MhdlHelper.dll missing" >&2; exit 1; }
"$PY" - "$(cygpath -m "$HELPER_DLL")" "$(cygpath -m "$MHDL_DJ/native/Includes/MhdlHelper_blob.h")" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
lines = ['#pragma once', 'static const unsigned char kMhdlHelperDll[] = {']
for i in range(0, len(b), 16):
    lines.append('  ' + ','.join(str(x) for x in b[i:i+16]) + ',')
lines.append('};')
lines.append('static const unsigned int kMhdlHelperDllSize = %d;' % len(b))
open(sys.argv[2], 'w').write('\n'.join(lines) + '\n')
print('[helper] MhdlHelper.dll', len(b), 'bytes')
PY

DIAG="${MHDL_DJ_DIAG:-0}"
if [ "$DIAG" = "1" ]; then
  STAGE="$NIXIANG/13_scratch/mhdldj_ndk_diag"
  OUTDIR="$MHDL_DJ/build/native-diag"
else
  STAGE="$NIXIANG/13_scratch/mhdldj_ndk"
  OUTDIR="$MHDL_DJ/build/native"
fi
rm -rf "$STAGE"
mkdir -p "$STAGE/src" "$STAGE/obj" "$STAGE/libs"
cp -R "$MHDL_DJ/native/." "$STAGE/src/"
w() { cygpath -m "$1"; }
if [ "$DIAG" = "1" ]; then
  "$NDK_BUILD" -C "$(w "$STAGE/src")" NDK_PROJECT_PATH="$(w "$STAGE/src")" \
    APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" APP_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
    NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" NDK_OUT="$(w "$STAGE/obj")" \
    NDK_LIBS_OUT="$(w "$STAGE/libs")" MHDL_DJ_GUNNER_DIAG=1 -j8
else
  "$NDK_BUILD" -C "$(w "$STAGE/src")" NDK_PROJECT_PATH="$(w "$STAGE/src")" \
    APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" APP_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
    NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" NDK_OUT="$(w "$STAGE/obj")" \
    NDK_LIBS_OUT="$(w "$STAGE/libs")" -j8
fi
[ -f "$STAGE/libs/armeabi-v7a/libmhdldj_hook.so" ] || { echo "ERROR: hook so missing" >&2; exit 1; }
mkdir -p "$OUTDIR/armeabi-v7a"
cp -f "$STAGE/libs/armeabi-v7a/libmhdldj_hook.so" "$OUTDIR/armeabi-v7a/libmhdldj_hook.so"
SO="$OUTDIR/armeabi-v7a/libmhdldj_hook.so"
LC_ALL=C grep -aqF "[mhdldj]" "$SO" || { echo "ERROR: hook so missing [mhdldj]" >&2; exit 1; }
echo "[hook] variant=$([ "$DIAG" = "1" ] && echo diag || echo release) -> $SO ($(wc -c < "$SO") B, md5 $(md5sum "$SO" | awk '{print $1}'))"