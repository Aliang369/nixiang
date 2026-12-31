#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GAME_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$GAME_DIR/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export PYTHONUTF8=1
NDK="${ANDROID_NDK_HOME:-$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973}"
[ -d "$NDK" ] || NDK="$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c"
NDK_BUILD="$NDK/ndk-build.cmd"
[ -f "$NDK_BUILD" ] || NDK_BUILD="$NDK/ndk-build"
[ -f "$NDK_BUILD" ] || { echo "ERROR: ndk-build missing at $NDK" >&2; exit 1; }
STAGE="$NIXIANG/13_scratch/wlda_ndk"
rm -rf "$STAGE"
mkdir -p "$STAGE/src" "$STAGE/obj" "$STAGE/libs"
cp "$GAME_DIR/native/WldaMod.cpp" "$GAME_DIR/native/WldaTargets.h" "$GAME_DIR/native/Android.mk" "$GAME_DIR/native/Application.mk" "$STAGE/src/"
cp -r "$GAME_DIR/native/Includes" "$GAME_DIR/native/Dobby" "$STAGE/src/"
w() { cygpath -m "$1"; }
"$NDK_BUILD" -C "$(w "$STAGE/src")" \
  NDK_PROJECT_PATH="$(w "$STAGE/src")" \
  APP_BUILD_SCRIPT="$(w "$STAGE/src/Android.mk")" \
  APP_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" NDK_APPLICATION_MK="$(w "$STAGE/src/Application.mk")" \
  NDK_OUT="$(w "$STAGE/obj")" \
  NDK_LIBS_OUT="$(w "$STAGE/libs")" \
  -j8
SO="$STAGE/libs/arm64-v8a/libwlda_hook.so"
[ -f "$SO" ] || { echo "ERROR: hook so missing arm64-v8a" >&2; exit 1; }
mkdir -p "$GAME_DIR/build/native/arm64-v8a"
cp -f "$SO" "$GAME_DIR/build/native/arm64-v8a/libwlda_hook.so"
SO="$GAME_DIR/build/native/arm64-v8a/libwlda_hook.so"
LC_ALL=C grep -aqF "[Wlda]" "$SO" || { echo "ERROR: hook so missing [Wlda]" >&2; exit 1; }

# 静态链 STL 与 ABI 校验：e_machine=183(AARCH64)，NEEDED 不得含 libc++_shared.so
"${NIXIANG_PYTHON:-python}" - "$SO" <<'PY'
import struct, sys
p = sys.argv[1]
d = open(p, 'rb').read()
assert d[:4] == b'\x7fELF' and d[4] == 2 and d[5] == 1, 'not ELF64 LE'
em = struct.unpack_from('<H', d, 18)[0]
assert em == 183, 'e_machine != AArch64: %d' % em
phoff = struct.unpack_from('<Q', d, 32)[0]
phentsize, phnum = struct.unpack_from('<HH', d, 54)
loads, dyn = [], None
for i in range(phnum):
    v = struct.unpack_from('<IIQQQQQQ', d, phoff + i*phentsize)
    if v[0] == 1: loads.append(v)
    if v[0] == 2: dyn = v
def v2o(va):
    for l in loads:
        if l[3] <= va < l[3] + l[5]: return l[2] + (va - l[3])
    raise SystemExit('va not in PT_LOAD')
strtab = None
needed_off = []
for i in range(dyn[5] // 16):
    tag, val = struct.unpack_from('<qQ', d, dyn[2] + i*16)
    if tag == 0: break
    if tag == 5: strtab = val
    if tag == 1: needed_off.append(val)
soff = v2o(strtab)
names = []
for n in needed_off:
    e = d.index(b'\0', soff + n)
    names.append(d[soff + n:e].decode('ascii'))
assert 'libc++_shared.so' not in names, 'dynamic libc++_shared forbidden in signing-block cargo: %r' % names
print('[hook] ELF AARCH64 OK, DT_NEEDED=%r' % names)
PY
echo "[hook] abi=arm64-v8a -> $SO ($(wc -c < "$SO") B, md5 $(md5sum "$SO" | awk '{print $1}'))"
