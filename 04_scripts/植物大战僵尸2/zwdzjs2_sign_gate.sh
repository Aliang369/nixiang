#!/usr/bin/env bash
# 植物大战僵尸2 包内复验 + 框架入口审计 + 装机前机器关
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
GAME="植物大战僵尸2"
PKG="com.popcap.pvz2cthdbk"
APK="$NIXIANG/08_output/$GAME/植物大战僵尸2_4.3.0_starry-releaseSigned.apk"
BASE="$NIXIANG/02_apks/$GAME/植物大战僵尸2_4.3.0_taptap_official_from_device.apk"
SO="$NIXIANG/mod菜单/starry-mod-menu/libs_zwdzjs2/arm64-v8a/libstarry_magic.so"
MENU_DEX="$NIXIANG/mod菜单/starry-mod-menu/templates/zwdzjs2_menu_current/classes10.dex"
JNI="$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jni"
TMP="$(mktemp -d /tmp/zwdzjs2_sign_gate.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

python3 "$SELF_DIR/verify_zwdzjs2.py" "$APK" "$BASE" "$SO" "$MENU_DEX"

bash "$NIXIANG/04_scripts/_common/menu_tpl_gate.sh" \
  --tpl "$NIXIANG/mod菜单/starry-mod-menu/templates/zwdzjs2_menu_current" \
  --dex-name classes10.dex --require-stamp

bash "$NIXIANG/04_scripts/_common/framework_entry_audit.sh" \
  --game "$GAME" --pkg "$PKG" --apk "$APK" --mk "$JNI/Android_zwdzjs2.mk"

unzip -p "$APK" classes10.dex > "$TMP/classes10.dex"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" \
  --apk "$APK" \
  --base-apk "$BASE" \
  --menu-dex "$APK" --menu-dex-name classes10.dex \
  --cpp "$JNI/MainModern.cpp" \
  --cpp "$JNI/Games/Zwdzjs2Mod.cpp" \
  --dex "$TMP/classes10.dex" \
  --needle 'com/starry/magic/StarryInitProvider' \
  --needle 'com/starry/magic/menu/MenuService' \
  --game "$GAME"

bash "$NIXIANG/04_scripts/_common/check_deleted_class_injection.sh" --root "$NIXIANG"
bash "$NIXIANG/04_scripts/_common/check_release_clean.sh" --tag Zwdzjs2 --so "$SO"

echo "SIGN_GATE=PASS"
