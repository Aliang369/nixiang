#!/usr/bin/env bash
# ================================================================
#  盗墓长生印 3.3.8 (com.beipai.csj.daomu · TapTap) · 星空直装包构建
#
#  组成：
#    1) classes3.dex：TapTap 四处改点 + Strap 引导（AppActivity.onCreate 首行）
#    2) AndroidManifest.xml：+MenuService（specialUse）+3 条权限（binary patch）
#    3) assets/starry/{starry.dex, libstarry_magic.so, libc++_shared.so}
#    4) zipalign(-P 4) + apksigner(StarryMagic)
#
#  用法： bash 04_scripts/盗墓长生印/build_dmcy.sh [--out APK] [--work DIR] [--tapfix]
#         --tapfix  只做 TapTap 四处改点（不带菜单，用于单独验证登录链路）
# ================================================================
set -euo pipefail
NIXIANG="${NIXIANG:-/Users/aliang/Documents/nixiang}"
GAME="盗墓长生印"
BASE="$NIXIANG/02_apks/$GAME/official_3.3.8_base.apk"
SO="$NIXIANG/mod菜单/starry-mod-menu/libs_dm/arm64-v8a/libstarry_magic.so"
CXX="$NIXIANG/mod菜单/starry-mod-menu/libs_dm/arm64-v8a/libc++_shared.so"
MENU="$NIXIANG/mod菜单/starry-mod-menu/app/build/outputs/apk/release/app-release.apk"
KS="$NIXIANG/01_tools/starry_release.jks"
OUT="$NIXIANG/08_output/$GAME/盗墓长生印_3.3.8_starry-releaseSigned.apk"
WORK="${TMPDIR:-/tmp}/dmcy_build"
TAPFIX=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    --out) OUT="$2"; shift 2 ;;
    --work) WORK="$2"; shift 2 ;;
    --tapfix) TAPFIX=1; shift ;;
    *) echo "unknown $1" >&2; exit 2 ;;
  esac
done

FILES=("$BASE" "$KS")
[[ $TAPFIX -eq 0 ]] && FILES+=("$SO" "$CXX" "$MENU")
for f in "${FILES[@]}"; do [[ -f "$f" ]] || { echo "ERROR missing $f" >&2; exit 1; }; done
export JAVA_HOME="${JAVA_HOME:-$HOME/Library/Java/JavaVirtualMachines/jdk-17.0.2.jdk/Contents/Home}"
BT="$HOME/Library/Android/sdk/build-tools/36.0.0"
SMALI="$NIXIANG/01_tools/smali"

rm -rf "$WORK"; mkdir -p "$WORK" "$(dirname "$OUT")"

echo "[1] 反编译 classes3.dex"
unzip -o -q -p "$BASE" classes3.dex > "$WORK/classes3.dex"
bash "$SMALI/baksmali" d "$WORK/classes3.dex" -o "$WORK/tree" >/dev/null
echo "    classes=$(find "$WORK/tree" -name '*.smali' | wc -l | tr -d ' ')"

echo "[2] TapTap 四处改点"
python3 "$NIXIANG/04_scripts/$GAME/patch_tap_login.py" "$WORK/tree"

if [[ $TAPFIX -eq 0 ]]; then
  echo "[3] Strap 引导 + onCreate 插桩"
  cp -r "$NIXIANG/04_scripts/$GAME/boot_smali/com" "$WORK/tree/"
  python3 "$NIXIANG/04_scripts/$GAME/patch_bootstrap.py" "$WORK/tree/org/cocos2dx/cpp/AppActivity.smali"
else
  echo "[3] (tapfix) 跳过引导"
fi

echo "[4] 回汇编"
bash "$SMALI/smali" a -a 34 -o "$WORK/classes3.new.dex" "$WORK/tree" >/dev/null
ls -l "$WORK/classes3.new.dex" | awk '{print "    new dex bytes=" $5}'

echo "[5] 组包"
cp "$BASE" "$WORK/p.apk"
cd "$WORK"
zip -q -d p.apk classes3.dex >/dev/null
cp classes3.new.dex classes3.dex
zip -X -q p.apk classes3.dex

if [[ $TAPFIX -eq 0 ]]; then
  echo "[6] Manifest 补丁（MenuService + 权限）"
  unzip -o -q -p "$BASE" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
  python3 "$NIXIANG/04_scripts/$GAME/patch_dmcy_binary_manifest.py" "$WORK/AndroidManifest.xml" "$WORK/mf.patched" | tail -3
  zip -q -d p.apk AndroidManifest.xml >/dev/null
  cp mf.patched AndroidManifest.xml
  zip -X -q p.apk AndroidManifest.xml

  echo "[7] 载荷 assets/starry"
  rm -rf add; mkdir -p add/assets/starry
  unzip -o -q -p "$MENU" classes.dex > add/assets/starry/starry.dex
  cp "$SO" add/assets/starry/libstarry_magic.so
  cp "$CXX" add/assets/starry/libc++_shared.so
  cp "$NIXIANG/04_scripts/$GAME/assets/dmcy_items.txt" add/assets/dmcy_items.txt
  ( cd add && zip -X -1 -q "$WORK/p.apk" assets/starry/starry.dex assets/starry/libstarry_magic.so assets/starry/libc++_shared.so assets/dmcy_items.txt )
  unzip -l p.apk | grep -E "assets/starry" | awk '{print "    " $4, $1}'
fi

echo "[8] zipalign (页 4K) + 签名"
"$BT/zipalign" -f -P 4 4 p.apk aligned.apk >/dev/null
"$BT/zipalign" -c -P 4 4 aligned.apk && echo "    align OK"
rm -f "$OUT" "$OUT.idsig"
"$BT/apksigner" sign --ks "$KS" --ks-key-alias starry \
  --ks-pass "pass:${STARRY_KS_PASS:-starry2026}" --key-pass "pass:${STARRY_KS_PASS:-starry2026}" \
  --out "$OUT" aligned.apk
"$BT/apksigner" verify --print-certs "$OUT" | grep -E "Signer #1 certificate (DN|SHA-256)" | sed 's/^/    /'
shasum -a 256 "$OUT" | sed 's/^/    sha256 /'
ls -l "$OUT" | awk '{print "    bytes=" $5}'
echo "[done] $OUT"
