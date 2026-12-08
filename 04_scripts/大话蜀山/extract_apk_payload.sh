#!/usr/bin/env bash
# 大话蜀山 — 从官方 base APK 中只提取静态分析所需条目（不整包 apktool 重建）。
#
# 产物用于与运行时热更载荷对照：APK 内置 libil2cpp.so / global-metadata.dat
# 往往不是游戏实际执行的那份，必须两份都留指纹。
#
# 用法: extract_apk_payload.sh <apk> <outdir>
# 产物: libil2cpp.so、global-metadata.dat、classes2.dex、AndroidManifest.xml、
#       payload.sha256
set -euo pipefail

if [[ $# -ne 2 ]]; then
  echo "用法: $0 <apk> <outdir>" >&2
  exit 1
fi

APK="$1"
OUTDIR="$2"

[[ -f "$APK" ]] || { echo "错误: APK 不存在: $APK" >&2; exit 1; }
command -v unzip >/dev/null || { echo "错误: unzip 不可用" >&2; exit 1; }

mkdir -p "$OUTDIR"
rm -f "$OUTDIR/payload.sha256"

extract_one() {  # extract_one <zip-entry> <local-name>
  local entry="$1" name="$2"
  local local_path="$OUTDIR/$name"
  local tmp="$local_path.part"
  unzip -p "$APK" "$entry" > "$tmp"
  [[ -s "$tmp" ]] || { echo "错误: APK 内条目为空或不存在: $entry" >&2; exit 1; }
  mv "$tmp" "$local_path"
  local hash size
  hash="$(shasum -a 256 "$local_path" | awk '{print $1}')"
  size="$(wc -c <"$local_path" | tr -d ' ')"
  printf '%s  %s  %s\n' "$hash" "$size" "$name" >> "$OUTDIR/payload.sha256"
  echo "  $name: $size B sha256=$hash"
}

echo "apk=$APK"
extract_one "lib/arm64-v8a/libil2cpp.so" "libil2cpp.so"
extract_one "assets/bin/Data/Managed/Metadata/global-metadata.dat" "global-metadata.dat"
extract_one "classes2.dex" "classes2.dex"
extract_one "AndroidManifest.xml" "AndroidManifest.xml"

echo "output_dir=$OUTDIR"
