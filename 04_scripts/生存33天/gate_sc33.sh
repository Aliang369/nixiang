#!/usr/bin/env bash
# 生存33天 1.0.26 正式包发布门禁：代码清洁、APK 禁用串/版本、Guard v2 release verify、v1/v2/v3 签名。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$NIXIANG/08_output/生存33天/生存33天_1.0.26_xgyx-releaseSigned.apk"
GAME_DIR="$NIXIANG/mod-menu/mod-menu-games/sc33"
PKG="com.lgcb.scsst.sc33ttaptapwz37zgx3.dayssurvive"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$GAME_DIR/native/Sc33Mod.cpp"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game "生存33天" --expect-vc 60 --expect-vn 1.0.26 --require-aapt2
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$GAME_DIR" --game-id sc33 --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 21 --verbose "$APK" | sed -n "1,10p"
echo "[gate] PASS"
