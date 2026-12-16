#!/usr/bin/env bash
# 圣翼传说 7.8.16 (com.aiyue.wscq) — Windows/Git Bash 对齐 + 签名
# 蓝本：04_scripts/圣翼传说/wscq_sign.sh（mac）；本文件仅做 Windows 工具链适配。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="圣翼传说"
VERSION="${WSCQ_VERSION:-7.8.16}"
PKG="com.aiyue.wscq"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="${WSCQ_UNSIGNED:-$OUT/${GAME}_${VERSION}_surgical-unsigned.apk}"
SIGNED="${WSCQ_SIGNED:-$OUT/${GAME}_${VERSION}_surgical-releaseSigned.apk}"
EXPECT_IL2CPP_MD5="${WSCQ_EXPECT_IL2CPP_MD5:-69f17ce963a6328cd85ccf4e56c3df52}"
EXPECT_META_MD5="${WSCQ_EXPECT_META_MD5:-87742f099ad48c923619d577e6153daa}"
KS="$NIXIANG/01_tools/starry_release.jks"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
SO_BUILT="$NIXIANG/mod菜单/starry-mod-menu/libs_wscq/arm64-v8a/libstarry_magic.so"
BT="${NIXIANG_BUILD_TOOLS:-}"
ZIPALIGN="${NIXIANG_ZIPALIGN:-$BT/zipalign}"
APKSIGNER="${NIXIANG_APKSIGNER:-$BT/apksigner.bat}"

die() { echo "ERROR: $*" >&2; exit 1; }
md5f() { if command -v md5 >/dev/null 2>&1; then md5 -q "$1"; else md5sum "$1" | awk '{print $1}'; fi; }
sha256f() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | awk '{print $1}'; else shasum -a 256 "$1" | awk '{print $1}'; fi; }
filesize() { if stat -f %z "$1" >/dev/null 2>&1; then stat -f %z "$1"; else stat -c %s "$1"; fi; }
if [ -n "${JAVA_HOME:-}" ]; then JAVA_HOME="$(cygpath -m "$JAVA_HOME" 2>/dev/null || echo "$JAVA_HOME")"; JAVA_HOME="${JAVA_HOME%/}"; export JAVA_HOME; fi

[ -f "$UNSIGNED" ] || die "missing ${UNSIGNED}（先跑 wscq_surgical_win.sh）"
[ -f "$KS" ] || die "missing keystore $KS"
[ -f "$SO_BUILT" ] || die "missing $SO_BUILT"
[ -x "$ZIPALIGN" ] || die "missing zipalign: $ZIPALIGN"
[ -f "$APKSIGNER" ] || die "missing apksigner: $APKSIGNER"

WORK="$(mktemp -d "$NIXIANG/13_scratch/wscq_sign.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
ALIGNED="$WORK/aligned.apk"

echo "[sign] zipalign"
"$ZIPALIGN" -f -p 4 "$UNSIGNED" "$ALIGNED"
rm -f "$SIGNED"
echo "[sign] apksigner"
"$APKSIGNER" sign --ks "$KS" --ks-key-alias "$KS_ALIAS" --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" --out "$SIGNED" "$ALIGNED"
"$APKSIGNER" verify --print-certs "$SIGNED" > "$WORK/certs.txt" 2>&1 || die "apksigner verify failed"
grep -q "CN=StarryMagic" "$WORK/certs.txt" || die "signer is not StarryMagic"
sed -n '1,6p' "$WORK/certs.txt"

[ -f "$SIGNED" ] || die "sign failed"
unzip -l "$SIGNED" > "$WORK/entries.txt"
grep -q " classes.dex$" "$WORK/entries.txt" || die "classes.dex missing"
grep -q "lib/arm64-v8a/libstarry_magic.so" "$WORK/entries.txt" || die "starry so missing"
grep -q "lib/arm64-v8a/libc++_shared.so" "$WORK/entries.txt" || die "libc++_shared.so missing"

DEX_NAME="$(python3 - "$WORK/entries.txt" <<'PY'
import re, sys
names = open(sys.argv[1], encoding='utf-8', errors='replace').read()
used = set()
for n in re.findall(r'classes(\d*)\.dex', names):
    used.add(int(n) if n else 1)
if not used: raise SystemExit('ERROR: 包里没有任何 classesN.dex')
top = max(used)
missing = [str(j) for j in range(2, top + 1) if j not in used]
if missing: raise SystemExit('ERROR: dex 编号缺口 classes{%s}.dex' % ','.join(missing))
print('classes%d.dex' % top)
PY
)"
[ -n "$DEX_NAME" ] || die "无法确定星光 dex 名"
echo "[sign] 星光 dex = $DEX_NAME"
unzip -p "$SIGNED" "$DEX_NAME" > "$WORK/starry.dex"
LC_ALL=C grep -aqF "com/starry/magic/StarryInitProvider" "$WORK/starry.dex" || die "$DEX_NAME 缺 StarryInitProvider"
LC_ALL=C grep -aqF "com/taptap/sdk/LoginRequest" "$WORK/starry.dex" || die "$DEX_NAME 缺 YnttLoginRequest"

SO_MD5="$(md5f "$SO_BUILT")"
IN_SO_MD5="$(unzip -p "$SIGNED" lib/arm64-v8a/libstarry_magic.so | md5f /dev/stdin)"
[ "$SO_MD5" = "$IN_SO_MD5" ] || die "signed so ($IN_SO_MD5) != build_so ($SO_MD5)"
IL2CPP_MD5="$(unzip -p "$SIGNED" lib/arm64-v8a/libil2cpp.so | md5f /dev/stdin)"
[ "$IL2CPP_MD5" = "$EXPECT_IL2CPP_MD5" ] || die "libil2cpp.so 被改动（${IL2CPP_MD5}）"
META_MD5="$(unzip -p "$SIGNED" assets/bin/Data/Managed/Metadata/global-metadata.dat | md5f /dev/stdin)"
[ "$META_MD5" = "$EXPECT_META_MD5" ] || die "global-metadata.dat 被改动（${META_MD5}）"

echo "[sign] done → $SIGNED"
echo "[sign] pkg = $PKG"
echo "[sign] md5 = $(md5f "$SIGNED")"
echo "[sign] sha256 = $(sha256f "$SIGNED")"
echo "[sign] size = $(filesize "$SIGNED")"
ls -lh "$SIGNED"
