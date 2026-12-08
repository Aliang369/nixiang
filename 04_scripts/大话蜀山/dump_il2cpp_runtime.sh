#!/usr/bin/env bash
# 大话蜀山 — 对「运行时热更载荷」跑 Il2CppDumper（不是 APK 内置那份）。
#
# 用法: dump_il2cpp_runtime.sh <version> <payload_dir> [tag]
#   例: dump_il2cpp_runtime.sh 2.8 06_dumped/大话蜀山/runtime_2.8
# 产物: 06_dumped/大话蜀山/il2cpp_dump_<version>_<tag>/{dump.cs,script.json,inputs.sha256}
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=../_common/env.sh
source "$SCRIPT_DIR/../_common/env.sh"

if [[ $# -lt 2 ]]; then
  echo "用法: $0 <version> <payload_dir> [tag]" >&2
  exit 1
fi

GAME="大话蜀山"
VERSION="$1"
PAYLOAD_DIR="$2"
TAG="${3:-runtime}"
OUT="$NIXIANG_ROOT/06_dumped/$GAME/il2cpp_dump_${VERSION}_${TAG}"
DUMPER="$NIXIANG_ROOT/01_tools/Il2CppDumper/Il2CppDumper.dll"
SO="$PAYLOAD_DIR/libil2cpp.so"
META="$PAYLOAD_DIR/global-metadata.dat"

[[ -f "$SO" ]] || { echo "错误: libil2cpp.so 不存在: $SO" >&2; exit 1; }
[[ -f "$META" ]] || { echo "错误: global-metadata.dat 不存在: $META" >&2; exit 1; }
[[ -f "$DUMPER" ]] || { echo "错误: Il2CppDumper.dll 不存在: $DUMPER" >&2; exit 1; }
command -v dotnet >/dev/null || { echo "错误: dotnet 不可用" >&2; exit 1; }

TOOL_DIR="$OUT.tool"
rm -rf "$OUT" "$TOOL_DIR"
mkdir -p "$OUT" "$TOOL_DIR"

cp "$DUMPER" "$TOOL_DIR/"
cp "$NIXIANG_ROOT/01_tools/Il2CppDumper/Il2CppDumper.deps.json" "$TOOL_DIR/"
cp "$NIXIANG_ROOT/01_tools/Il2CppDumper/Il2CppDumper.runtimeconfig.json" "$TOOL_DIR/"
cp "$NIXIANG_ROOT/01_tools/Il2CppDumper"/Mono.Cecil*.dll "$TOOL_DIR/"
cat > "$TOOL_DIR/config.json" <<'JSON'
{
  "DumpMethod": true,
  "DumpField": true,
  "DumpProperty": true,
  "DumpAttribute": false,
  "DumpFieldOffset": true,
  "DumpMethodOffset": true,
  "DumpTypeDefIndex": true,
  "GenerateDummyDll": true,
  "GenerateStruct": true,
  "DummyDllAddToken": true,
  "RequireAnyKey": false,
  "ForceIl2CppVersion": false,
  "ForceVersion": 16,
  "ForceDump": false,
  "NoRedirectedPointer": false
}
JSON

echo "==> Il2CppDumper (runtime payload $VERSION)"
dotnet "$TOOL_DIR/Il2CppDumper.dll" "$SO" "$META" "$OUT"

[[ -s "$OUT/dump.cs" ]] || { echo "错误: Il2CppDumper 未产出 dump.cs" >&2; exit 1; }
[[ -s "$OUT/script.json" ]] || { echo "错误: Il2CppDumper 未产出 script.json" >&2; exit 1; }

{
  echo "payload_dir=$PAYLOAD_DIR"
  echo "libil2cpp_sha256=$(shasum -a 256 "$SO" | awk '{print $1}')"
  echo "metadata_sha256=$(shasum -a 256 "$META" | awk '{print $1}')"
  echo "dump_cs_sha256=$(shasum -a 256 "$OUT/dump.cs" | awk '{print $1}')"
  echo "script_json_sha256=$(shasum -a 256 "$OUT/script.json" | awk '{print $1}')"
} > "$OUT/inputs.sha256"

wc -l "$OUT/dump.cs"
ls -lh "$OUT/script.json" "$OUT/dump.cs"
echo "完成: $OUT"
