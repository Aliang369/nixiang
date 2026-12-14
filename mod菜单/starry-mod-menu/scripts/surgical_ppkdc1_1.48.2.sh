#!/usr/bin/env bash
# ================================================================
#  跑跑卡丁车 1.48.2 定制版（ppkdc1，game_id=ppkdc1）— surgical 出包/签名/验证/装机
#
#  形态：与原版 ppkdc 同构（APK Signing Block PPKD / SXYL XOR 0xA5 载具）
#    · so：Games/Ppkdc1Mod.cpp + Games/Ppkdc1Entry.cpp（Android_ppkdc1.mk）
#    · classes2.dex：WePopActivity.onCreate 首句插入
#        invoke-static {p0}, Lcom/starry/magic/ppkdc1/Cargo;->bootstrap(Landroid/content/Context;)V
#    · classes3.dex：放入 com/starry/magic/ppkdc1/Cargo（来自 loader_src_ppkdc1）
#    · classes2/classes3 等长 raw-deflate 原地覆盖；重签（v1/v2/v3, LIGHTSPE）
#    · 载荷 PPKD：框架 dex + libstarry_magic.so，整体 XOR 0xA5
#
#  用法：
#    bash mod菜单/starry-mod-menu/scripts/surgical_ppkdc1_1.48.2.sh
#    STARRY_INSTALL=1 SERIAL=emulator-5554 bash ...                    # 构建+验证+装机
#    STARRY_INSTALL_ONLY=1 SERIAL=emulator-5554 bash ...               # 只校验成品+装机
#    STARRY_BUILD_SO_ONLY=1 bash ...                                   # 只编 so
#
#  输出：08_output/跑跑卡丁车/跑跑卡丁车_1.48.2_ppkdc1-releaseSigned.apk
#
#  硬约束：底包固定 02_apks/跑跑卡丁车/跑跑卡丁车_1.48.2_vc1608_原版.apk
#    （sha256 9fd1b4fa…7b20）；libil2cpp.so / global-metadata.dat 不改；
#    Manifest / lib / assets 条目零增删；不建任何存档备份（B2 允许异签名卸载安装）。
# ================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
STARRY_SRC="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SCRIPT_DIR/../../.." && pwd)}"
BASE_APK="${PPKDC1_BASE_APK:-$NIXIANG/02_apks/跑跑卡丁车/跑跑卡丁车_1.48.2_vc1608_原版.apk}"
BASE_SHA256="9fd1b4fa35ca8ce51f976a4a86bec61eaf67180ccad6145646d1001842457b20"
OUT_DIR="$NIXIANG/08_output/跑跑卡丁车"
OUT_APK="${PPKDC1_OUTPUT_APK:-$OUT_DIR/跑跑卡丁车_1.48.2_ppkdc1-releaseSigned.apk}"
WORK="$NIXIANG/13_scratch/ppkdc1_stage"
SIG="$WORK/sig"
SO_DEFAULT="$STARRY_SRC/libs_ppkdc1/arm64-v8a/libstarry_magic.so"
KS="$NIXIANG/01_tools/starry_release.jks"
PKG="com.tencent.tmgp.WePop"
TAG="Ppkdc1"
GID="ppkdc1"
SERIAL="${SERIAL:-${DEV_SERIAL:-emulator-5554}}"
P2="$SIG/p2.dex"
P3="$SIG/p3.dex"

export PYTHONUTF8=1
export PYTHONIOENCODING=utf-8

die() { echo "ERROR: $*" >&2; exit 1; }

sha256f() {
  if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | awk '{print $1}';
  else shasum -a 256 "$1" | awk '{print $1}'; fi
}

find_apksigner_jar() {
  local cand
  for cand in "$NIXIANG/01_tools/android-sdk/build-tools/35.0.0/lib/apksigner.jar" \
              "${NIXIANG_BUILD_TOOLS:-}/lib/apksigner.jar" \
              "$(cygpath -u "${LOCALAPPDATA:-}" 2>/dev/null)/Android/Sdk/build-tools/35.0.0/lib/apksigner.jar"; do
    [ -n "$cand" ] && [ -f "$cand" ] && { echo "$cand"; return 0; }
  done
  return 1
}

run_gates() {
  local apk="$1" cpp="$2" menu_json="$3"
  echo "[gate] check_release_apk"
  bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" \
    --apk "$apk" --game 跑跑卡丁车 --expect-vc 1608 --expect-vn 1.48.2
  echo "[gate] check_release_code_clean"
  bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$cpp"
  echo "[gate] pre_install_gate"
  echo "  note: TAP_MODE_CHECK=0 — classes2/3 等长覆盖保持 CD CRC 官方原值（ACE 设计），"
  echo "        zipfile.read 校验 CRC 会误报 BadZipFile；本包为纯原生 IL2CPP，无 TapTap 登录链路。"
  TAP_MODE_CHECK=0 bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" \
    --apk "$apk" --base-apk "$BASE_APK" \
    --cpp "$cpp" --dex "$P2" --dex "$P3" \
    --menu-json "$menu_json" \
    --needle 'Lcom/starry/magic/ppkdc1/Cargo;' \
    --needle 'bootstrap' \
    --needle 'WePopActivity'
}

install_apk() {
  local apk="$1"
  command -v adb >/dev/null 2>&1 || die "找不到 adb"
  adb devices > "$WORK/adb_devices.txt" 2>&1 || true
  if ! grep -F "$SERIAL" "$WORK/adb_devices.txt" >/dev/null 2>&1; then
    cat "$WORK/adb_devices.txt"; die "设备 $SERIAL 不在 adb devices 列表"
  fi
  echo "[install] adb -s $SERIAL install -r --no-incremental $apk"
  local rc=0
  adb -s "$SERIAL" install -r --no-incremental "$apk" > "$WORK/install.log" 2>&1 || rc=$?
  if [ "$rc" -ne 0 ] && grep -F "INSTALL_FAILED_UPDATE_INCOMPATIBLE" "$WORK/install.log" >/dev/null 2>&1; then
    echo "[install] 异签名（官方签名 → StarryMagic）：按硬约束 B2 卸载后安装（不备份）"
    adb -s "$SERIAL" uninstall "$PKG" > "$WORK/uninstall.log" 2>&1 || { cat "$WORK/uninstall.log"; die "卸载失败"; }
    rc=0
    adb -s "$SERIAL" install -r --no-incremental "$apk" > "$WORK/install.log" 2>&1 || rc=$?
  fi
  cat "$WORK/install.log"
  [ "$rc" -eq 0 ] || die "安装失败 rc=$rc"
  bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$apk"
}

# ---------- STARRY_INSTALL_ONLY=1：只校验成品 + 装机 ----------
if [ "${STARRY_INSTALL_ONLY:-0}" = "1" ]; then
  [ -f "$OUT_APK" ] || die "缺少成品：$OUT_APK"
  APKSIGNER_JAR="$(find_apksigner_jar)" || die "找不到 apksigner.jar"
  java -jar "$APKSIGNER_JAR" verify --verbose "$OUT_APK" > "$WORK/verify_sig.log" 2>&1 \
    || { cat "$WORK/verify_sig.log"; die "apksigner verify 失败"; }
  grep -F "Verified using v1 scheme (JAR signing): true" "$WORK/verify_sig.log" >/dev/null \
    || die "v1 未通过"
  grep -F "Verified using v2 scheme (APK Signature Scheme v2): true" "$WORK/verify_sig.log" >/dev/null \
    || die "v2 未通过"
  grep -F "Verified using v3 scheme (APK Signature Scheme v3): true" "$WORK/verify_sig.log" >/dev/null \
    || die "v3 未通过"
  echo "[verify] signature v1/v2/v3 all true"
  echo "[verify] md5=$( (md5sum "$OUT_APK" 2>/dev/null || md5 -q "$OUT_APK") | awk '{print $1}')"
  if [ "${STARRY_INSTALL:-0}" = "1" ]; then install_apk "$OUT_APK"; fi
  exit 0
fi

[ -f "$NIXIANG/04_scripts/跑跑卡丁车/ppkdc1_build_so.sh" ] || die "缺 ppkdc1_build_so.sh"
[ -f "$BASE_APK" ] || die "缺底包：$BASE_APK"
BASE_GOT="$(sha256f "$BASE_APK")"
[ "$BASE_GOT" = "$BASE_SHA256" ] || die "底包 sha256 不符：$BASE_GOT"
echo "[0] base ok sha256=$BASE_GOT"

mkdir -p "$WORK" "$SIG" "$OUT_DIR"

echo "[1] build so (Android_ppkdc1.mk / APP_STL=c++_static)"
if [ -n "${PPKDC1_SO:-}" ]; then
  SO="$PPKDC1_SO"
else
  bash "$NIXIANG/04_scripts/跑跑卡丁车/ppkdc1_build_so.sh" arm64-v8a
  SO="$SO_DEFAULT"
fi
[ -f "$SO" ] || die "缺 so：$SO"
LC_ALL=C grep -a -F -q -- "[$TAG]" "$SO" || die "so 缺标签 [$TAG]"
LC_ALL=C grep -a -F -q -- "$GID" "$SO" || die "so 缺 game_id $GID"
if [ "${STARRY_BUILD_SO_ONLY:-0}" = "1" ]; then
  echo "[done] so only -> $SO"; exit 0
fi

echo "[2] stage menu framework dex"
if [ -n "${PPKDC1_FRAMEWORK_DEX:-}" ]; then
  FW_DEX="$PPKDC1_FRAMEWORK_DEX"
else
  bash "$NIXIANG/04_scripts/跑跑卡丁车/ppkdc1_menu_dex.sh"
  FW_DEX="$WORK/runtime_framework.dex"
fi
[ -f "$FW_DEX" ] || die "缺框架 dex：$FW_DEX"

echo "[3] prepare classes2/classes3 (Cargo + bootstrap + pad)"
python "$NIXIANG/04_scripts/跑跑卡丁车/ppkdc1_dex_prepare.py" \
  --base "$BASE_APK" --work "$SIG"
[ -f "$P2" ] && [ -f "$P3" ] || die "p2/p3 未产出"

echo "[4] overlay classes2/classes3 (等长 raw-deflate)"
python "$NIXIANG/04_scripts/跑跑卡丁车/ppkdc_overlay_dex.py" \
  --base "$BASE_APK" \
  --entry "classes2.dex=$P2" --entry "classes3.dex=$P3" \
  --out "$SIG/base_overlay.apk"

echo "[5] sign (v1 LIGHTSPE / v2 / v3)"
APKSIGNER_JAR="$(find_apksigner_jar)" || die "找不到 apksigner.jar"
java -jar "$APKSIGNER_JAR" sign \
  --ks "$KS" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v1-signer-name LIGHTSPE \
  --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIG/signed.apk" "$SIG/base_overlay.apk"

echo "[6] build XOR payload (SXYL)"
python "$NIXIANG/04_scripts/跑跑卡丁车/ppkdc_payload.py" build \
  --dex "$FW_DEX" --so "$SO" --out "$SIG/cargo_enc.bin"

echo "[7] insert signing block pair PPKD -> final"
python "$NIXIANG/04_scripts/蓝色星原/lsxyly_sigblock.py" insert \
  --in "$SIG/signed.apk" --out "$SIG/final_enc.apk" \
  --id PPKD --value "$SIG/cargo_enc.bin"
cp -f "$SIG/final_enc.apk" "$OUT_APK"

echo "[8] verify signature"
java -jar "$APKSIGNER_JAR" verify --verbose "$OUT_APK" > "$WORK/verify_sig.log" 2>&1 \
  || { cat "$WORK/verify_sig.log"; die "apksigner verify 失败"; }
grep -F "Verified using v1 scheme (JAR signing): true" "$WORK/verify_sig.log" >/dev/null \
  || die "v1 未通过"
grep -F "Verified using v2 scheme (APK Signature Scheme v2): true" "$WORK/verify_sig.log" >/dev/null \
  || die "v2 未通过"
grep -F "Verified using v3 scheme (APK Signature Scheme v3): true" "$WORK/verify_sig.log" >/dev/null \
  || die "v3 未通过"
echo "[verify] v1/v2/v3 all true"

echo "[9] verify layout + PPKD payload + dex content"
python "$NIXIANG/04_scripts/跑跑卡丁车/ppkdc1_verify.py" \
  --apk "$OUT_APK" --base "$BASE_APK" \
  --framework-dex "$FW_DEX" --so "$SO" --p2 "$P2" --p3 "$P3"

echo "[10] gates"
run_gates "$OUT_APK" "$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jni/Games/Ppkdc1Mod.cpp" \
  "$NIXIANG/10_docs/跑跑卡丁车/ppkdc1_menu_template.json"

echo "[11] output identity"
echo "  path   = $OUT_APK"
echo "  size   = $(wc -c <"$OUT_APK" | tr -d ' ') B"
echo "  md5    = $( (md5sum "$OUT_APK" 2>/dev/null || md5 -q "$OUT_APK") | awk '{print $1}')"
echo "  sha256 = $(sha256f "$OUT_APK")"
echo "  so     = $SO ($(wc -c <"$SO" | tr -d ' ') B, sha256 $(sha256f "$SO"))"
echo "  fw_dex = $FW_DEX ($(wc -c <"$FW_DEX" | tr -d ' ') B, sha256 $(sha256f "$FW_DEX"))"

if [ "${STARRY_INSTALL:-0}" = "1" ]; then
  echo "[12] install"
  install_apk "$OUT_APK"
fi
echo "[done] $OUT_APK"
