#!/usr/bin/env bash
# 冰原守卫者 — 核对官方底包身份，落 md5/sha256，并列出关键条目。
# 用法: check_official.sh <apk> <package> <versionName>
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=../_common/env.sh
source "$SCRIPT_DIR/../_common/env.sh"

if [[ $# -ne 3 ]]; then
  echo "用法: $0 <apk> <package> <versionName>" >&2
  exit 1
fi

APK="$1"
PKG="$2"
VER="$3"

[[ -f "$APK" ]] || { echo "错误: APK 不存在: $APK" >&2; exit 1; }

AAPT2="${NIXIANG_AAPT2:-}"
if [[ -z "$AAPT2" || ! -x "$AAPT2" ]]; then
  AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"
fi
[[ -x "$AAPT2" ]] || { echo "错误: aapt2 不可用" >&2; exit 1; }

echo "== apk =="
echo "path=$APK"
echo "size=$(wc -c <"$APK" | tr -d ' ')"
echo "md5=$(md5sum "$APK" | awk '{print $1}')"
echo "sha256=$(sha256sum "$APK" | awk '{print $1}')"

echo "== badging =="
"$AAPT2" dump badging "$APK" | sed -n '1,20p'

echo "== signature =="
if [[ -n "${NIXIANG_APKSIGNER:-}" ]]; then
  "$NIXIANG_APKSIGNER" verify --print-certs "$APK" 2>&1 | sed -n '1,15p'
else
  echo "WARN: apksigner 不可用"
fi

IDENT="$("$AAPT2" dump badging "$APK" | sed -n '1p')"
case "$IDENT" in
  *"package: name='$PKG'"*) ;;
  *) echo "错误: 包名不匹配，期望 $PKG: $IDENT" >&2; exit 1 ;;
esac
case "$IDENT" in
  *"versionName='$VER'"*) ;;
  *) echo "错误: versionName 不匹配，期望 $VER: $IDENT" >&2; exit 1 ;;
esac

echo "== native / dex / metadata entries =="
unzip -l "$APK" | awk 'NR>3 && $4!="" {print $4}' | grep -E '^(lib/|assets/bin/Data/Managed/Metadata/|classes[0-9]*\.dex$)' | sort

md5sum "$APK" | awk '{print $1}' > "${APK%.apk}.md5"
sha256sum "$APK" | awk '{print $1}' > "${APK%.apk}.sha256"
echo "wrote: ${APK%.apk}.md5 ${APK%.apk}.sha256"
