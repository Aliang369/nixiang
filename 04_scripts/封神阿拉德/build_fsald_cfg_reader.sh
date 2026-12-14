#!/usr/bin/env bash
# 构建托管读取层（目标 = 游戏 mscorlib 2.0.0.0；/nostdlib 防宿主 CoreLib 混入）
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
CSC="/c/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe"
MSCORLIB="$ROOT/13_scratch/fsald_analysis/probe/managed_refs/mscorlib.dll"
SRC="$ROOT/04_scripts/封神阿拉德/FsaldCfgReader.cs"
OUT="$ROOT/13_scratch/fsald_bridge/FsaldCfgReader.dll"
mkdir -p "$(dirname "$OUT")"
[ -f "$MSCORLIB" ] || { echo "缺游戏 mscorlib: $MSCORLIB" >&2; exit 1; }
echo "game_mscorlib_sha256=$(sha256sum "$MSCORLIB" | awk '{print $1}')"
"$CSC" /nologo /nostdlib+ /r:"$(cygpath -w "$MSCORLIB")" /target:library /out:"$(cygpath -w "$OUT")" "$(cygpath -w "$SRC")"
echo "OUT=$OUT"
sha256sum "$OUT" | awk '{print "sha256=" $1}'
