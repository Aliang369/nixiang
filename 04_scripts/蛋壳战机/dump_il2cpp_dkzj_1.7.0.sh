#!/usr/bin/env bash
# 蛋壳战机国服 1.7.0 (vc77, taptap)：Il2CppDumper 静态符号 dump。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=../_common/env.sh
source "$SCRIPT_DIR/../_common/env.sh"

GAME="蛋壳战机"
VERSION="1.7.0"
APK="$NIXIANG_ROOT/02_apks/蛋壳战机/蛋壳战机_1.7.0_official_vc77_from_emulator.apk"
STATIC="$NIXIANG_ROOT/06_dumped/$GAME/static_inspect_$VERSION/key_files"
SO="$STATIC/libil2cpp.so"
META="$STATIC/global-metadata.dat"
OUT="$NIXIANG_ROOT/06_dumped/$GAME/il2cpp_dump_$VERSION"
DUMPER_DIR="$NIXIANG_ROOT/01_tools/il2cppdumper"
DUMPER="$DUMPER_DIR/Il2CppDumper.dll"

if [ -z "${NIXIANG_DOTNET:-}" ]; then
  for _d in "$NIXIANG_ROOT/01_tools/dotnet-sdk8/dotnet.exe" "$NIXIANG_ROOT/01_tools/dotnet/sdk-9/dotnet.exe"; do
    [ -f "$_d" ] && NIXIANG_DOTNET="$_d" && break
  done
fi

[[ -f "$APK" ]] || { echo "错误: APK 不存在: $APK" >&2; exit 1; }
[[ -f "$DUMPER" ]] || { echo "错误: Il2CppDumper.dll 不存在: $DUMPER" >&2; exit 1; }
[[ -n "${NIXIANG_DOTNET:-}" ]] || { echo "错误: dotnet 不可用" >&2; exit 1; }

mkdir -p "$STATIC"
if [ ! -f "$SO" ] || [ ! -f "$META" ]; then
  "$NIXIANG_PYTHON" - "$APK" "$STATIC" <<'PY'
import sys, zipfile
from pathlib import Path
apk, out = Path(sys.argv[1]), Path(sys.argv[2])
wanted = {
    'lib/arm64-v8a/libil2cpp.so': 'libil2cpp.so',
    'lib/arm64-v8a/libunity.so': 'libunity.so',
    'lib/arm64-v8a/libmain.so': 'libmain.so',
    'assets/bin/Data/Managed/Metadata/global-metadata.dat': 'global-metadata.dat',
}
with zipfile.ZipFile(apk) as z:
    for src, dst in wanted.items():
        (out / dst).write_bytes(z.read(src))
print('extracted', len(wanted), 'files ->', out)
PY
fi
[[ -f "$SO" ]] || { echo "错误: libil2cpp.so 不存在: $SO" >&2; exit 1; }
[[ -f "$META" ]] || { echo "错误: global-metadata.dat 不存在: $META" >&2; exit 1; }

TOOL_DIR="$OUT.tool"
rm -rf "$OUT" "$TOOL_DIR"
mkdir -p "$OUT" "$TOOL_DIR"
cp "$DUMPER" "$TOOL_DIR/"
cp "$DUMPER_DIR/Il2CppDumper.deps.json" "$TOOL_DIR/"
cp "$DUMPER_DIR/Il2CppDumper.runtimeconfig.json" "$TOOL_DIR/"
cp "$DUMPER_DIR"/Mono.Cecil*.dll "$TOOL_DIR/"
cp "$DUMPER_DIR/config.json" "$TOOL_DIR/"
"$NIXIANG_PYTHON" - "$TOOL_DIR/config.json" <<'PY'
import json
import sys
from pathlib import Path
path = Path(sys.argv[1])
config = json.loads(path.read_text(encoding='utf-8'))
config['GenerateStruct'] = True
path.write_text(json.dumps(config, indent=2) + '\n', encoding='utf-8')
PY

echo "==> Il2CppDumper"
"$NIXIANG_DOTNET" "$TOOL_DIR/Il2CppDumper.dll" "$SO" "$META" "$OUT"

[[ -s "$OUT/dump.cs" ]] || { echo "错误: Il2CppDumper 未产出 dump.cs" >&2; exit 1; }
[[ -s "$OUT/script.json" ]] || { echo "错误: Il2CppDumper 未产出 script.json" >&2; exit 1; }

{
  echo "apk=$APK"
  echo "apk_md5=$(md5 -q "$APK")"
  echo "libil2cpp_sha256=$(shasum -a 256 "$SO" | awk '{print $1}')"
  echo "metadata_sha256=$(shasum -a 256 "$META" | awk '{print $1}')"
  echo "dump_cs_sha256=$(shasum -a 256 "$OUT/dump.cs" | awk '{print $1}')"
  echo "script_json_sha256=$(shasum -a 256 "$OUT/script.json" | awk '{print $1}')"
} > "$OUT/inputs.sha256"

wc -l "$OUT/dump.cs"
ls -lh "$OUT/script.json" "$OUT/dump.cs"
echo "完成: $OUT"
