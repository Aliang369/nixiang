#!/usr/bin/env bash
# 大话蜀山 — 签名阶段（pipeline sign）；双机通用（mac / win Git Bash）
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
# shellcheck source=../_common/env.sh
source "$NIXIANG/04_scripts/_common/env.sh"

GAME="大话蜀山"
VERSION="${DHSS_VERSION:-2.8}"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_surgical-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_surgical-releaseSigned.apk"
SIGNER="$NIXIANG/01_tools/uber-apk-signer.jar"
KS="$NIXIANG/01_tools/starry_release.jks"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"

md5f() { if command -v md5sum >/dev/null 2>&1; then md5sum "$1" | awk '{print $1}'; else md5 -q "$1"; fi; }
md5stdin() { if command -v md5sum >/dev/null 2>&1; then md5sum | awk '{print $1}'; else md5 -q -; fi; }
sha256f() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | awk '{print $1}'; else shasum -a 256 "$1" | awk '{print $1}'; fi; }
sizeb() { wc -c <"$1" | tr -d ' '; }

[[ -f "$UNSIGNED" ]] || { echo "ERROR: missing ${UNSIGNED}（先跑 surgical）" >&2; exit 1; }
[[ -f "$KS" ]] || { echo "ERROR: missing keystore $KS" >&2; exit 1; }

BT="${NIXIANG_BUILD_TOOLS:-}"
ZIPALIGN=""; APKSIGNER=""
if [[ -n "$BT" ]]; then
  for z in "$BT/zipalign" "$BT/zipalign.exe"; do [[ -f "$z" ]] && { ZIPALIGN="$z"; break; }; done
  for a in "$BT/apksigner" "$BT/apksigner.bat" "$BT/apksigner.exe"; do [[ -f "$a" ]] && { APKSIGNER="$a"; break; }; done
fi
command -v zipalign >/dev/null 2>&1 && [[ -z "$ZIPALIGN" ]] && ZIPALIGN="$(command -v zipalign)"
command -v apksigner >/dev/null 2>&1 && [[ -z "$APKSIGNER" ]] && APKSIGNER="$(command -v apksigner)"
echo "[sign] zipalign=$ZIPALIGN"
echo "[sign] apksigner=$APKSIGNER"

WORK="$NIXIANG/13_scratch/dhss_sign"
rm -rf "$WORK"; mkdir -p "$WORK"
trap 'rm -rf "$WORK"' EXIT
ALIGNED="$WORK/aligned.apk"

if [[ -n "$ZIPALIGN" ]]; then
  "$ZIPALIGN" -f -p 4 "$UNSIGNED" "$ALIGNED"
else
  cp "$UNSIGNED" "$ALIGNED"
fi

rm -f "$SIGNED"
if [[ -n "$APKSIGNER" ]]; then
  "$APKSIGNER" sign \
    --ks "$KS" --ks-key-alias "$KS_ALIAS" \
    --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" \
    --out "$SIGNED" "$ALIGNED"
  "$APKSIGNER" verify --print-certs "$SIGNED" 2>&1 | sed -n '1,6p' || true
fi

if [[ ! -f "$SIGNED" ]]; then
  echo "[sign] apksigner 不可用 → uber-apk-signer"
  java -jar "$SIGNER" -a "$ALIGNED" --out "$WORK/signed" --allowResign \
    --ks "$KS" --ksAlias "$KS_ALIAS" --ksPass "$KS_PASS" --ksKeyPass "$KS_PASS" >/dev/null
  CAND="$(ls -t "$WORK"/signed/*Signed*.apk 2>/dev/null | sed -n '1p' || true)"
  [[ -n "${CAND:-}" ]] || { echo "ERROR: uber-apk-signer produced nothing" >&2; exit 1; }
  cp -f "$CAND" "$SIGNED"
fi

[[ -f "$SIGNED" ]] || { echo "ERROR: sign failed" >&2; exit 1; }

if [[ -n "$APKSIGNER" ]]; then
  "$APKSIGNER" verify "$SIGNED" >/dev/null || { echo "ERROR: apksigner verify failed" >&2; exit 1; }
fi

unzip -l "$SIGNED" > "$WORK/entries.txt"
for e in classes.dex classes2.dex classes3.dex classes4.dex classes5.dex \
         lib/arm64-v8a/libstarry_magic.so resources.arsc; do
  grep -q " $e\$" "$WORK/entries.txt" || { echo "ERROR: $e missing in signed apk" >&2; exit 1; }
done

SO_MD5="$(md5f "$NIXIANG/mod菜单/starry-mod-menu/libs_dhss/arm64-v8a/libstarry_magic.so" 2>/dev/null || echo none)"
IN_SO_MD5="$(unzip -p "$SIGNED" lib/arm64-v8a/libstarry_magic.so | md5stdin)"
[[ "$SO_MD5" == "$IN_SO_MD5" ]] \
  || { echo "ERROR: signed so ($IN_SO_MD5) != build_so ($SO_MD5)" >&2; exit 1; }

echo "[sign] done → $SIGNED"
echo "[sign] size=$(sizeb "$SIGNED")"
echo "[sign] md5=$(md5f "$SIGNED")"
echo "[sign] sha256=$(sha256f "$SIGNED")"
echo "[sign] so_md5=$IN_SO_MD5"
