#!/usr/bin/env bash
# 追迹迷城 1.0.20261231：按名重定位 17 挂点并做代码反推验证。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
VERSION="1.0.20261231"
VC="109503"
SO_MD5="f9ac46e3b9bbb24c54cf2750d5009205"
META_MD5="062e9d88e42080864a0d5f08217750a4"
DUMP="$NIXIANG/13_scratch/zjmc/${VERSION}_il2cpp"
"$NIXIANG_PYTHON" "$SCRIPT_DIR/find_rva_zjmc.py" --dump "$DUMP/dump.cs" --json "$DUMP/rva_targets.json" \
  --libil2cpp-md5 "$SO_MD5" --metadata-md5 "$META_MD5" --version "$VERSION" --vc "$VC"
"$NIXIANG_PYTHON" "$SCRIPT_DIR/verify_rva_zjmc.py" --script-json "$DUMP/script.json" \
  --so "$NIXIANG/13_scratch/zjmc/inputs/libil2cpp.so" --json "$DUMP/rva_verify.json"
