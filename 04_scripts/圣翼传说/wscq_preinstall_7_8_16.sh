#!/usr/bin/env bash
# 圣翼传说 7.8.16 装机前 L1 静态门禁（Windows/Git Bash，只读本地产物 + 设备画像）。
# 蓝本：wscq_preinstall_7_7_13.sh；门禁项与判据一致，只替换版本/哈希/RVA/序列号与平台路径。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="圣翼传说"
VERSION="${WSCQ_VERSION:-7.8.16}"
VC="${WSCQ_VC:-7816}"
PKG="com.aiyue.wscq"
SERIAL="${SERIAL:-emulator-5554}"

BASE_APK="$NIXIANG/02_apks/$GAME/7.8.16_base/base.apk"
BASE_MD5="0feee4da735a3535d12f447f9c1947ca"
APK="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_surgical-releaseSigned.apk"
SO="$NIXIANG/mod菜单/starry-mod-menu/libs_wscq/arm64-v8a/libstarry_magic.so"
DEX="$NIXIANG/07_patched/$GAME/surgical_7.8.16/classes2.dex"
MENU_JSON="$NIXIANG/10_docs/$GAME/sycs_menu_template.json"
STARRY_CPP="$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jni/Games/WscqMod.cpp"
ENTRY_CPP="$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jni/Games/WscqEntry.cpp"
MAIN_CPP="$NIXIANG/mod菜单/starry-mod-menu/app/src/main/jni/MainModern.cpp"
REPORT_DIR="$NIXIANG/09_test/$GAME/base_20261217/preinstall"
REPORT="$REPORT_DIR/preinstall_${VERSION}_20261217.txt"
IL2CPP_SHA256="c76fb6d8910e0c17fd03c50e436e73e9a81fbb30eec2f1b1108ec312560b3958"
META_SHA256="6b4dc91b641f319eb0e455965efbd433f9715e7e9d5d208b91bcd91ebda7c154"

die() { echo "ERROR: $*" >&2; exit 1; }
md5f() { if command -v md5 >/dev/null 2>&1; then md5 -q "$1"; else md5sum "$1" | awk '{print $1}'; fi; }
filesize() { if stat -f %z "$1" >/dev/null 2>&1; then stat -f %z "$1"; else stat -c %s "$1"; fi; }

for f in "$BASE_APK" "$APK" "$SO" "$DEX" "$MENU_JSON" "$STARRY_CPP" "$ENTRY_CPP" "$MAIN_CPP"; do
  [ -f "$f" ] || die "missing $f"
done
[ "$(md5f "$BASE_APK")" = "$BASE_MD5" ] || die "base APK md5 mismatch"

mkdir -p "$REPORT_DIR"
: > "$REPORT"
exec > >(tee -a "$REPORT") 2>&1

echo "[preinstall] game=$GAME version=$VERSION vc=$VC package=$PKG"
echo "[preinstall] apk=$(md5f "$APK") size=$(filesize "$APK")"
echo "[preinstall] base=$(md5f "$BASE_APK") so=$(md5f "$SO")"

BT="${NIXIANG_BUILD_TOOLS:-}"
AAPT2="$BT/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$BT/aapt2"
[ -n "$BT" ] && [ -f "$AAPT2" ] || die "Android build-tools/aapt2 not found"
APKSIGNER="${NIXIANG_APKSIGNER:-$BT/apksigner.bat}"
[ -f "$APKSIGNER" ] || die "apksigner not found"

BADGING="$("$AAPT2" dump badging "$APK")"
printf '%s\n' "$BADGING" | grep -q "package: name='$PKG' versionCode='$VC' versionName='$VERSION'" \
  || die "package/version mismatch"
if printf '%s\n' "$BADGING" | grep -q 'application-debuggable'; then die "debuggable package"; fi
"$APKSIGNER" verify --print-certs "$APK" | grep -q 'CN=StarryMagic' \
  || die "signer is not StarryMagic"

ENTRIES="$(unzip -l "$APK")"
for e in classes.dex classes2.dex AndroidManifest.xml \
         lib/arm64-v8a/libstarry_magic.so lib/arm64-v8a/libc++_shared.so \
         lib/arm64-v8a/libil2cpp.so \
         assets/bin/Data/Managed/Metadata/global-metadata.dat; do
  printf '%s\n' "$ENTRIES" | grep -q " $e$" || die "missing package entry $e"
done

SO_BUILT_MD5="$(md5f "$SO")"
SO_PKG_MD5="$(unzip -p "$APK" lib/arm64-v8a/libstarry_magic.so | md5f /dev/stdin)"
[ "$SO_BUILT_MD5" = "$SO_PKG_MD5" ] || die "packaged starry so != build output"
SO_SHA256="$(unzip -p "$APK" lib/arm64-v8a/libil2cpp.so | sha256sum | awk '{print $1}')"
META_SHA256_ACTUAL="$(unzip -p "$APK" assets/bin/Data/Managed/Metadata/global-metadata.dat | sha256sum | awk '{print $1}')"
[ "$SO_SHA256" = "$IL2CPP_SHA256" ] || die "libil2cpp sha256 mismatch ($SO_SHA256)"
[ "$META_SHA256_ACTUAL" = "$META_SHA256" ] || die "metadata sha256 mismatch ($META_SHA256_ACTUAL)"

echo "[1/4] clean release"
bash "$NIXIANG/04_scripts/_common/check_release_clean.sh" \
  --src "$STARRY_CPP" --src "$MAIN_CPP" --src "$ENTRY_CPP" --so "$SO"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" \
  --apk "$APK" --game "$GAME" --expect-vc "$VC" --expect-vn "$VERSION"

echo "[2/4] package cross-check"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" \
  --apk "$APK" --base-apk "$BASE_APK" \
  --expect-so-sha256 "$IL2CPP_SHA256" \
  --expect-metadata-sha256 "$META_SHA256" \
  --cpp "$STARRY_CPP" --cpp "$MAIN_CPP" --cpp "$ENTRY_CPP" --dex "$DEX" --so "$SO" \
  --menu-json "$MENU_JSON" \
  --needle 'com/starry/magic/StarryInitProvider' \
  --needle 'com/starry/magic/menu/MenuService' \
  --needle 'com/starry/magic/sign/StarryAppComponentFactory' \
  --needle 'com/starry/magic/sign/TapLoginForceWeb' \
  --needle 'com/starry/magic/sign/YnttLoginRequest' \
  --needle 'com/taptap/sdk/LoginRequest' \
  --needle 'com/starry/magic/bridge/ModBridge' \
  --game "$GAME" --rounds-threshold 3

echo "[3/4] menu fidelity"
python3 - "$MENU_JSON" "$ENTRY_CPP" <<'PY'
import json, sys, re
from pathlib import Path
want = [(1, "伤害倍率"), (2, "玩家无敌"), (3, "全屏攻击")]
data = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
assert set(data) == {"template_id", "name", "package", "source", "features"}, sorted(data)
assert data["template_id"] == "sycs" and data["name"] == "圣翼传说" and data["package"] == "com.aiyue.wscq"
feats = data.get("features", [])
got = [(item.get("feat_num"), item.get("name")) for item in feats]
assert all(set(item) == {"feat_num", "name"} for item in feats), feats
if got != want: raise SystemExit(f"menu mismatch: {got!r}")
entry = Path(sys.argv[2]).read_text(encoding="utf-8")
for name in ("SeekBar_伤害倍率_1_1000_1", "Toggle_玩家无敌", "Toggle_全屏攻击"):
    if name not in entry: raise SystemExit(f"entry missing {name}")
print("menu OK: feature set is exactly 3 requested capabilities")
PY
for s in 'SeekBar_伤害倍率_1_1000_1' 'Toggle_玩家无敌' 'Toggle_全屏攻击'; do
  n="$(unzip -p "$APK" lib/arm64-v8a/libstarry_magic.so | LC_ALL=C grep -acF "$s" || true)"
  [ "${n:-0}" -ge 1 ] || die "missing menu literal $s"
done

echo "[4/4] device profile"
# 本机模拟器无 /system/bin/monkey（device_profile --launch 会静默失败），改为显式 am start。
if [ -z "$(adb -s "$SERIAL" shell "pidof $PKG" 2>/dev/null | tr -d '\r\n ')" ]; then
  adb -s "$SERIAL" shell "am start -n $PKG/com.unity3d.player.PrivacyActivity" >/dev/null 2>&1 || true
  sleep 8
fi
DP_OUT="$REPORT_DIR/device_profile_${VERSION}_20261217.txt"
set +e
bash "$NIXIANG/04_scripts/_common/device_profile.sh" \
  --serial "$SERIAL" --pkg "$PKG" \
  --rva EnemyGetHurt=0x1337638 \
  --rva PlayerGetHurt=0x13FC734 \
  --rva PlayerFixed=0x13FE4B0 \
  --rva EnemyCtr2Fixed=0x13BDEF8 > "$DP_OUT" 2>&1
DP_RC=$?
set -e
cat "$DP_OUT"
if [ "$DP_RC" -ne 0 ]; then
  if grep -qE '无 x 段|选中只读影子副本|未落在任何段|进程里【没有 libil2cpp.so】' "$DP_OUT"; then
    echo "[preinstall] WARN device_profile rc=${DP_RC}：houdini/翻译层无 x 段属该环境常态（hook-rules §30.2；WscqMod.cpp FileOffToVa 已退回只读段），功能有效性以装后日志与用户实测为准"
  else
    die "device_profile failed rc=$DP_RC"
  fi
fi

bash "$NIXIANG/04_scripts/_common/install_guard.sh" "$GAME" --policy

echo "[preinstall] PASS repo=$REPORT"
