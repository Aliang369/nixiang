#!/usr/bin/env bash
# 雷霆战机 1.30.5 · 星光打包（直装形态）
#
# 组成（全部经过单变量探针验证）：
#   1) classes2.dex 等长注入 Bootstrap（AppActivity.onCreate 一行）
#   2) assets/starry/{starry.dex,libstarry_magic.so,libc++_shared.so}
#   3) Manifest 加 MenuService + 两条前台服务权限（Application 不动）
#   4) apksigner 重签
#
# 用法：
#   bash 04_scripts/雷霆战机/ltzj_build_13005.sh [--so <so>] [--dex <starry.dex>] [--out <apk>]
#   bash 04_scripts/雷霆战机/ltzj_build_13005.sh --reuse <已注入的release包> [--so <so>] [--out <apk>]
#
#   --reuse：只迭代 native 玩法层时用（本轮 伤害/免广告 就属此类）。
#            跳过 classes2 等长注入与清单改写（release 包已完成），只替换
#            assets/starry 三件载荷后重签，保证 dex/清单与已验收包逐字节一致。
set -euo pipefail

NIXIANG="${NIXIANG:-/Users/aliang/Documents/nixiang}"
GAME="雷霆战机"
BASE="$NIXIANG/02_apks/$GAME/ltzj_1.30.5_official.apk"
TREE="$NIXIANG/13_scratch/ltzj_dex/smali_new"
SO="$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jniLibs/arm64-v8a/libstarry_magic.so"
DEX=""
REUSE=""
OUT="$NIXIANG/08_output/$GAME/1.30.5/ltzj_1.30.5_starry-releaseSigned.apk"
KS="$NIXIANG/01_tools/starry_release.jks"
NDK_CXX="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/27.0.12077973}/toolchains/llvm/prebuilt/darwin-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"

while [[ $# -gt 0 ]]; do
  case "$1" in
    --so) SO="$2"; shift 2 ;;
    --dex) DEX="$2"; shift 2 ;;
    --reuse) REUSE="$2"; shift 2 ;;
    --out) OUT="$2"; shift 2 ;;
    *) echo "unknown arg $1" >&2; exit 2 ;;
  esac
done

export JAVA_HOME="${JAVA_HOME:-$(/usr/libexec/java_home -v 17 2>/dev/null || true)}"
export PATH="${JAVA_HOME:+$JAVA_HOME/bin:}$PATH"
BT=""
for v in 36.0.0 35.0.0 34.0.0; do
  if [[ -x "$HOME/Library/Android/sdk/build-tools/$v/apksigner" ]]; then BT="$HOME/Library/Android/sdk/build-tools/$v"; break; fi
done
[[ -n "$BT" ]] || { echo "ERROR: apksigner not found" >&2; exit 1; }
[[ -f "$BASE" ]] || { echo "ERROR: base missing" >&2; exit 1; }
[[ -f "$SO" ]] || { echo "ERROR: so missing $SO" >&2; exit 1; }
[[ -f "$NDK_CXX" ]] || { echo "ERROR: libc++_shared missing $NDK_CXX" >&2; exit 1; }
if [[ -z "$DEX" ]]; then
  DEX="$NIXIANG/mod菜单/starry-mod-menu/app/build/outputs/apk/release/app-release.apk"
fi

WORK="$(mktemp -d /tmp/ltzj_build.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$(dirname "$OUT")" "$WORK/add/assets/starry"

if [[ -n "$REUSE" ]]; then
  echo "[1] 复用已注入包（只换载荷）：$REUSE"
  [[ -f "$REUSE" ]] || { echo "ERROR: reuse apk missing" >&2; exit 1; }
  cp "$REUSE" "$WORK/p.apk"
else
  echo "[1] classes2.dex 等长注入"
  python3 "$NIXIANG/04_scripts/$GAME/ltzj_dex_pack.py" \
    --tree "$TREE" --target-size 7601140 --base-apk "$BASE" --out-apk "$WORK/p.apk"
fi

echo "[2] 载荷 assets"
if [[ -n "$REUSE" ]]; then
  zip -q -d "$WORK/p.apk" assets/starry/starry.dex assets/starry/libstarry_magic.so assets/starry/libc++_shared.so
fi
if [[ "$DEX" == *.apk ]]; then
  unzip -o -q -p "$DEX" classes.dex > "$WORK/add/assets/starry/starry.dex"
else
  cp "$DEX" "$WORK/add/assets/starry/starry.dex"
fi
cp "$SO" "$WORK/add/assets/starry/libstarry_magic.so"
cp "$NDK_CXX" "$WORK/add/assets/starry/libc++_shared.so"
( cd "$WORK/add" && zip -X -0 -q "$WORK/p.apk" assets/starry/starry.dex assets/starry/libstarry_magic.so assets/starry/libc++_shared.so )

if [[ -z "$REUSE" ]]; then
  echo "[3] Manifest: MenuService + 权限"
  unzip -o -q -p "$BASE" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
  python3 "$NIXIANG/04_scripts/$GAME/patch_ltzj_13005_manifest.py" "$WORK/AndroidManifest.xml" "$WORK/mf.patched"
  mv "$WORK/mf.patched" "$WORK/AndroidManifest.xml"
  zip -q -d "$WORK/p.apk" AndroidManifest.xml >/dev/null
  ( cd "$WORK" && zip -X -0 -q "$WORK/p.apk" AndroidManifest.xml )
else
  echo "[3] Manifest: 复用包已含 MenuService，跳过"
fi

echo "[4] 签名"
rm -f "$OUT" "$OUT.idsig"
"$BT/apksigner" sign --ks "$KS" --ks-key-alias "${STARRY_KS_ALIAS:-starry}" \
  --ks-pass "pass:${STARRY_KS_PASS:-starry2026}" --key-pass "pass:${STARRY_KS_PASS:-starry2026}" \
  --out "$OUT" "$WORK/p.apk"
"$BT/apksigner" verify --print-certs "$OUT" | head -2
echo "[done] $OUT"
