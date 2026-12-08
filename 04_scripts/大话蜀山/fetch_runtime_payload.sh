#!/usr/bin/env bash
# 只读提取《大话蜀山》运行时 il2cpp 热更载荷（root 设备）。
#
# 游戏实际执行的是 /data/data/<pkg>/files/libil2cpp.so +
# /sdcard/Android/data/<pkg>/files/il2cpp/Metadata/global-metadata.dat，
# 不是 APK 内置那份。偏移/挂点必须以本脚本产物为准。
#
# 只读：cp 到 /data/local/tmp 后 adb pull，再删除临时文件；
# 不安装、不清数据、不修改游戏私有目录。
#
# 用法: fetch_runtime_payload.sh <serial> <package> <outdir>
# 产物: <outdir>/libil2cpp.so、<outdir>/global-metadata.dat、<outdir>/payload.sha256
set -euo pipefail

if [[ $# -ne 3 ]]; then
  echo "用法: $0 <serial> <package> <outdir>" >&2
  exit 1
fi

SERIAL="$1"
PKG="$2"
OUTDIR="$3"

if ! adb -s "$SERIAL" get-state >/dev/null 2>&1; then
  echo "错误: 设备不可用: $SERIAL" >&2
  exit 1
fi

if ! adb -s "$SERIAL" shell 'su -c id' 2>/dev/null | grep -q 'uid=0'; then
  echo "错误: 设备无 root（su -c id 未返回 uid=0）" >&2
  exit 1
fi

mkdir -p "$OUTDIR"

pull_one() {  # pull_one <remote> <local-name>
  local remote="$1" name="$2"
  local local_path="$OUTDIR/$name"
  local tmp="$local_path.part"
  local stage="/data/local/tmp/dhss_pull_$$_$name"

  adb -s "$SERIAL" shell "su -c 'cp \"$remote\" \"$stage\" && chmod 644 \"$stage\"'" >/dev/null
  local remote_hash
  remote_hash="$(adb -s "$SERIAL" shell "su -c 'sha256sum \"$stage\"'" | tr -d '\r' | awk '{print $1}')"
  [[ -n "$remote_hash" ]] || { echo "错误: 无法读取远端哈希: $remote" >&2; exit 1; }

  rm -f "$tmp"
  adb -s "$SERIAL" pull "$stage" "$tmp" >/dev/null
  adb -s "$SERIAL" shell "su -c 'rm -f \"$stage\"'" >/dev/null || true

  [[ -s "$tmp" ]] || { echo "错误: 提取到空文件: $remote" >&2; exit 1; }
  local local_hash
  local_hash="$(shasum -a 256 "$tmp" | awk '{print $1}')"
  [[ "$local_hash" = "$remote_hash" ]] || {
    echo "错误: 哈希不一致 remote=$remote_hash local=$local_hash ($remote)" >&2
    exit 1
  }
  mv "$tmp" "$local_path"
  printf '%s  %s\n' "$local_hash" "$name" >> "$OUTDIR/payload.sha256"
  echo "  $name: $(wc -c <"$local_path" | tr -d ' ') B sha256=$local_hash"
}

rm -f "$OUTDIR/payload.sha256"

SO_CANDIDATES=(
  "/data/data/$PKG/files/libil2cpp.so"
)
META_CANDIDATES=(
  "/sdcard/Android/data/$PKG/files/il2cpp/Metadata/global-metadata.dat"
  "/data/data/$PKG/files/il2cpp/Metadata/global-metadata.dat"
)

SO_REMOTE=""
for p in "${SO_CANDIDATES[@]}"; do
  if adb -s "$SERIAL" shell "su -c 'test -s \"$p\"'" >/dev/null 2>&1; then SO_REMOTE="$p"; break; fi
done
[[ -n "$SO_REMOTE" ]] || { echo "错误: 未找到运行时 libil2cpp.so（候选: ${SO_CANDIDATES[*]}）" >&2; exit 1; }

META_REMOTE=""
for p in "${META_CANDIDATES[@]}"; do
  if adb -s "$SERIAL" shell "su -c 'test -s \"$p\"'" >/dev/null 2>&1; then META_REMOTE="$p"; break; fi
done
[[ -n "$META_REMOTE" ]] || { echo "错误: 未找到运行时 global-metadata.dat（候选: ${META_CANDIDATES[*]}）" >&2; exit 1; }

echo "serial=$SERIAL"
echo "package=$PKG"
echo "so_remote=$SO_REMOTE"
echo "metadata_remote=$META_REMOTE"

pull_one "$SO_REMOTE" "libil2cpp.so"
pull_one "$META_REMOTE" "global-metadata.dat"

echo "output_dir=$OUTDIR"
