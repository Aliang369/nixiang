#!/usr/bin/env bash
# 魂坠深境 1.2.0 正式包交付前静态门禁。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="$NIXIANG_PYTHON"
FINAL="$NIXIANG/08_output/魂坠深境/魂坠深境_1.2.0_hzsj-releaseSigned.apk"
BASE="$NIXIANG/02_apks/魂坠深境/魂坠深境_1.2.0_taptap_official.apk"
HZSJ="$NIXIANG/mod-menu/mod-menu-games/hzsj"
[ -f "$FINAL" ] || { echo "ERROR: missing release APK" >&2; exit 1; }
[ -f "$BASE" ] || { echo "ERROR: missing base APK" >&2; exit 1; }
echo "[static] Guard release verify"
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$HZSJ" --game-id hzsj --package com.chillyroom.containerofsoul.yw --release --apksigner "$NIXIANG_APKSIGNER" >/dev/null
echo "[static] XGYX container verify"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX >/dev/null
echo "[static] release code clean"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$HZSJ/native/HzsjMod.cpp" --cpp "$HZSJ/native/HzsjEntry.cpp"
echo "[static] release native has no diagnostic channel markers"
"$PY" - "$HZSJ/build/payload/libhzsj_hook.so" <<'PY'
import sys
d=open(sys.argv[1],'rb').read()
for s in (b'StarryDiag',b'hzsj_diag',b'STARRY_HZSJ_PROBE'):
    if s in d: raise SystemExit('diagnostic marker in release hook: '+s.decode())
print('  clean')
PY
echo "[static] shared template unchanged (会话前既有工作区改动白名单除外)"
tpl_changed="$(git -C "$NIXIANG" diff --name-only -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/bootstrap-shared mod-menu/tools mod-menu/README.md mod-menu/MENU_DEFENSE_PLAN.md || true)"
tpl_extra="$(printf '%s\n' "$tpl_changed" | grep -vxF -e 'mod-menu/bootstrap-shared/src/com/starry/magic/guard/GuardBoot.java' -e 'mod-menu/tools/guard_build.py' -e 'mod-menu/tools/xgyx_tool.py' | grep -v '^$' || true)"
[ -z "$tpl_extra" ] || { echo "ERROR: 模板在本轮被改动: $tpl_extra" >&2; exit 1; }
echo "[static] other private games unchanged (会话前既有工作区改动白名单除外)"
changed="$(git -C "$NIXIANG" diff --name-only -- mod-menu/mod-menu-games | grep -v '^mod-menu/mod-menu-games/hzsj/' || true)"
other_extra="$(printf '%s\n' "$changed" | grep -vxF -e 'mod-menu/mod-menu-games/hlsd/host/src/main/java/com/starry/menu/host/HlsdMenuHost.java' -e 'mod-menu/mod-menu-games/hlsd/host/src/main/java/com/starry/menu/host/HlsdOverlayHost.java' -e 'mod-menu/mod-menu-games/hlsd/host/src/main/java/com/starry/menu/host/StarlightCatalog.java' -e 'mod-menu/mod-menu-games/hlsd/native/HlsdTrack.h' -e 'mod-menu/mod-menu-games/yqqs/bootstrap/src/com/starry/magic/yqqs/YqqsPayloadLoader.java' -e 'mod-menu/mod-menu-games/yqqs/scripts/assemble_yqqs.sh' -e 'mod-menu/mod-menu-games/yqqs/scripts/build_bootstrap.sh' -e 'mod-menu/mod-menu-games/yqqs/scripts/pack_payload.sh' | grep -v '^$' || true)"
[ -z "$other_extra" ] || { echo "ERROR: other game project changed: $other_extra" >&2; exit 1; }
echo "[static] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$FINAL" --base-apk "$BASE"
echo "[static] check_release_apk"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$FINAL" --game 魂坠深境
echo "[static] final apk md5=$(md5sum "$FINAL" | awk '{print $1}') sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "DONE static_gates"
