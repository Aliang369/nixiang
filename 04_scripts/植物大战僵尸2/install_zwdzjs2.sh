#!/usr/bin/env bash
# 植物大战僵尸2 星光版装机闸门。
# 默认只做后台/签名预检；只有显式确认异签名卸载后才允许安装。
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
GAME="植物大战僵尸2"
PKG="com.popcap.pvz2cthdbk"
SERIAL="f9a116a2"
APK="$NIXIANG/08_output/$GAME/植物大战僵尸2_4.3.0_starry-releaseSigned.apk"

BOOTSTRAP="$(curl -fsS "https://auth.xgmfyx.cn/v1/bootstrap?game_id=zwdzjs2&device_id=dev_$(openssl rand -hex 16)")"
python3 - "$BOOTSTRAP" <<'PY'
import json, sys
try:
    d = json.loads(sys.argv[1]).get("data", {})
except Exception as e:
    raise SystemExit("bootstrap parse failed: %s" % e)
features = d.get("features", [])
names = [str(x.get("name", "")) for x in features if isinstance(x, dict)]
if len(features) != 2 or names != ["无限阳光", "放置无CD"] or not d.get("menu_enabled") or "grant2" not in d:
    raise SystemExit(
        "backend not ready: features=%d names=%r menu_enabled=%s grant2=%s" %
        (len(features), names, d.get("menu_enabled"), "grant2" in d))
print("backend ok: features=2 names=无限阳光/放置无CD menu_enabled=true grant2=true")
PY

if [[ "${ZWDZJS2_INSTALL_CONFIRM:-0}" != "1" ]]; then
  cat <<'EOF'
BLOCKED: 官方包与星光包异签名，安装会走“保护外置数据 → 卸载官方包 → 安装星光包”。
确认允许后设置：ZWDZJS2_INSTALL_CONFIRM=1 bash 04_scripts/植物大战僵尸2/install_zwdzjs2.sh
EOF
  exit 3
fi

bash "$NIXIANG/04_scripts/_common/install_starry_apk.sh" \
  --apk "$APK" --pkg "$PKG" --serial "$SERIAL" \
  --so-tag '[Zwdzjs2]' --game-id zwdzjs2 --clean

bash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh" \
  "$SERIAL" "$PKG" "$APK" --su

bash "$NIXIANG/04_scripts/_common/post_install_precheck.sh" \
  --game "$GAME" --serial "$SERIAL" --pkg "$PKG" \
  --markers "$NIXIANG/10_docs/$GAME/预检标记.txt" \
  --idle-min 3 --launch-timeout 120 --auth-timeout 300
