#!/usr/bin/env bash
set -euo pipefail
ROOT="${NIXIANG_ROOT:-/e/nixiang}"
source "$ROOT/04_scripts/_common/env.sh"
SRC="$ROOT/13_scratch/mhdl_dj_ndk_libs/armeabi-v7a/libstarry_magic.so"
DST="$ROOT/mod菜单/starry-mod-menu/libs_mhdl_dj/armeabi-v7a/libstarry_magic.so"
[[ -f "$SRC" ]] || { echo "ERROR: native build missing: $SRC" >&2; exit 1; }
mkdir -p "$(dirname "$DST")"
cp -f "$SRC" "$DST"
python3 - "$DST" <<'PY'
import hashlib,sys
p=sys.argv[1]
data=open(p,'rb').read()
print("build_so path=%s size=%d sha256=%s"%(p,len(data),hashlib.sha256(data).hexdigest()))
PY
