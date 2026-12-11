#!/usr/bin/env bash
# 冰原守卫者 — 从官方 base APK 只提取静态分析所需条目（不整包重建）。
# 用法: extract_apk_payload.sh <apk> <outdir>
# 产物: libil2cpp.so / global-metadata.dat / 各 classesN.dex /
#       AndroidManifest.xml / entries.txt / payload.sha256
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
rm -f "$OUTDIR/payload.sha256" "$OUTDIR/entries.txt"

extract_one() {
  local entry="$1" name="$2"
  local local_path="$OUTDIR/$name"
  local tmp="$local_path.part"
  unzip -p "$APK" "$entry" > "$tmp"
  [[ -s "$tmp" ]] || { echo "错误: APK 内条目为空或不存在: $entry" >&2; exit 1; }
  mv "$tmp" "$local_path"
  local hash size
  hash="$(sha256sum "$local_path" | awk '{print $1}')"
  size="$(wc -c <"$local_path" | tr -d ' ')"
  printf '%s  %s  %s\n' "$hash" "$size" "$name" >> "$OUTDIR/payload.sha256"
  echo "  $name: $size B sha256=$hash"
}

echo "apk=$APK"
extract_one "lib/arm64-v8a/libil2cpp.so" "libil2cpp.so"
extract_one "assets/bin/Data/Managed/Metadata/global-metadata.dat" "global-metadata.dat"
extract_one "AndroidManifest.xml" "AndroidManifest.xml"

for entry in $(unzip -l "$APK" | awk 'NR>3 && $4!="" {print $4}' | grep -E '^classes[0-9]*\.dex$' | sort); do
  extract_one "$entry" "$(basename "$entry")"
done

unzip -l "$APK" | awk 'NR>3 && $4!="" {print $4}' | sort > "$OUTDIR/entries.txt"
echo "output_dir=$OUTDIR"
echo "entries=$(wc -l <"$OUTDIR/entries.txt" | tr -d ' ')"
