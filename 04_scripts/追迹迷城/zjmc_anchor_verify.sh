#!/usr/bin/env bash
# 追迹迷城 1.0.20261221：按名重定位 17 挂点并做代码反推验证。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
VERSION="1.0.20261221"
VC="108501"
SO_MD5="172f29b4afbeafb750baecc0827bdba7"
META_MD5="47c6375ec87d1f3c4a1a71d0136b490b"
DUMP="$NIXIANG/06_dumped/追迹迷城/${VERSION}_il2cpp"
"$NIXIANG_PYTHON" "$SCRIPT_DIR/find_rva_zjmc.py" --dump "$DUMP/dump.cs" --json "$DUMP/rva_targets.json" \
  --libil2cpp-md5 "$SO_MD5" --metadata-md5 "$META_MD5" --version "$VERSION" --vc "$VC"
"$NIXIANG_PYTHON" "$SCRIPT_DIR/verify_rva_zjmc.py" --script-json "$DUMP/script.json" \
  --so "$NIXIANG/06_dumped/追迹迷城/inputs/libil2cpp.so" --json "$DUMP/rva_verify.json"
