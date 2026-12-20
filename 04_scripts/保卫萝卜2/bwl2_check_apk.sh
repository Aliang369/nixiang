#!/usr/bin/env bash
# ================================================================
# 保卫萝卜2 输入 APK 身份核对（只读，不碰设备）
#
# 用户 2026-12-20 指定：把 02 目录内的 保卫萝卜2 5.2.8 斌哥改包装到真机。
# 本阶段只核对文件身份（size/md5/sha256/包名/版本/ABI/签名），不改包。
# ================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
# shellcheck source=/dev/null
source "$NIXIANG/04_scripts/_common/env.sh"

APK="$NIXIANG/02_apks/保卫萝卜2/保卫萝卜2_5.2.8_斌哥改包.apk"
EXPECT_SIZE=147054685
EXPECT_MD5=f8e1c3141eda98f17d0dbc4ab9379411
EXPECT_SHA256=ed88631931a740d45c97782483582fc06474b9a5397b02ddbebc64bd7a3de60f
EXPECT_PKG=com.carrot.iceworld
EXPECT_VC=822
EXPECT_VN=5.2.8
EXPECT_ABI=arm64-v8a
EXPECT_CERT_SHA256=11491cb602665c768f565bc2ae530bddbdf8365af5628d9fdb5ced80238b5eba
EXPECT_ACTIVITY=com.carrot.iceworld.Agreement

[ -f "$APK" ] || { echo "ERROR: 缺输入 APK: $APK" >&2; exit 1; }

SIZE="$(wc -c < "$APK" | tr -d ' ')"
MD5="$(md5 -q "$APK")"
SHA256="$(shasum -a 256 "$APK" | awk '{print $1}')"
echo "[check_apk] size=$SIZE md5=$MD5 sha256=$SHA256"
[ "$SIZE" = "$EXPECT_SIZE" ] || { echo "ERROR: size 不符: $SIZE != $EXPECT_SIZE" >&2; exit 1; }
[ "$MD5" = "$EXPECT_MD5" ] || { echo "ERROR: md5 不符: $MD5 != $EXPECT_MD5" >&2; exit 1; }
[ "$SHA256" = "$EXPECT_SHA256" ] || { echo "ERROR: sha256 不符: $SHA256 != $EXPECT_SHA256" >&2; exit 1; }

AAPT2="${NIXIANG_BUILD_TOOLS:-}/aapt2"
[ -x "$AAPT2" ] || { echo "ERROR: aapt2 不可用: $AAPT2" >&2; exit 1; }
BADGE="$("$AAPT2" dump badging "$APK" 2>/dev/null)" || { echo "ERROR: aapt2 dump badging 失败" >&2; exit 1; }
printf '%s\n' "$BADGE" | grep -q "^package: name='$EXPECT_PKG' versionCode='$EXPECT_VC' versionName='$EXPECT_VN'" || { echo "ERROR: 包名/版本不符" >&2; printf '%s\n' "$BADGE" | head -1 >&2; exit 1; }
printf '%s\n' "$BADGE" | grep -q "^native-code: '$EXPECT_ABI'" || { echo "ERROR: native-code 非 $EXPECT_ABI" >&2; exit 1; }
printf '%s\n' "$BADGE" | grep -q "^launchable-activity: name='$EXPECT_ACTIVITY'" || { echo "ERROR: launchable-activity 不是 $EXPECT_ACTIVITY" >&2; exit 1; }

CERT="$("$NIXIANG_APKSIGNER" verify --print-certs "$APK" 2>/dev/null | sed -n 's/^Signer #1 certificate SHA-256 digest: //p' | head -1 | tr 'A-F' 'a-f')"
[ "$CERT" = "$EXPECT_CERT_SHA256" ] || { echo "ERROR: 签名证书不符: $CERT != $EXPECT_CERT_SHA256" >&2; exit 1; }

echo "[check_apk] OK package=$EXPECT_PKG vc=$EXPECT_VC vn=$EXPECT_VN abi=$EXPECT_ABI activity=$EXPECT_ACTIVITY cert=$CERT"
