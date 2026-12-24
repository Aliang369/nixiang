#!/usr/bin/env bash
# 遇见：从已授权雷电只读拉取当前安装的官方原版到 02_apks/遇见/；不覆盖不同内容文件。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG_ROOT/04_scripts/_common/env.sh"
GAME="遇见"
PKG="${YUJIAN_PKG:-com.kqengine.meet}"
EXPECT_VERSION="${YUJIAN_EXPECT_VERSION:-2.0.3.0}"
EXPECT_VC="${YUJIAN_EXPECT_VC:-2030}"
SERIAL="${YUJIAN_SERIAL:-$(cat "$SCRIPT_DIR/.device_serial" 2>/dev/null || true)}"
ADB_BIN="${ADB_BIN:-adb}"
[ -n "$SERIAL" ] || { echo "ERROR: 缺设备 serial" >&2; exit 1; }
[ "$($ADB_BIN -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" = "device" ] || { echo "ERROR: 设备 $SERIAL 不在 device 状态" >&2; exit 1; }
DUMP="$($ADB_BIN -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')" || { echo "ERROR: dumpsys 失败" >&2; exit 1; }
VN="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VC="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionCode=//p' | head -1 | awk '{print $1}')"
ABI="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*primaryCpuAbi=//p' | head -1)"
INSTALLER="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
[ "$VN" = "$EXPECT_VERSION" ] || { echo "ERROR: versionName=$VN != $EXPECT_VERSION" >&2; exit 1; }
[ "$VC" = "$EXPECT_VC" ] || { echo "ERROR: versionCode=$VC != $EXPECT_VC" >&2; exit 1; }
PATHS="$($ADB_BIN -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
COUNT="$(printf '%s\n' "$PATHS" | sed '/^$/d' | wc -l | tr -d ' ')"
[ "$COUNT" -eq 1 ] || { echo "ERROR: 检测到 $COUNT 个 APK 路径，拒绝只拉其一" >&2; printf '%s\n' "$PATHS" >&2; exit 1; }
REMOTE="$(printf '%s\n' "$PATHS" | sed -n '1p')"
case "$REMOTE" in /data/app/*/base.apk) ;; *) echo "ERROR: 非预期 base APK 路径: $REMOTE" >&2; exit 1 ;; esac
OUT_DIR="$NIXIANG_ROOT/02_apks/$GAME"
OUT="$OUT_DIR/${GAME}_${VN}_official.apk"
mkdir -p "$OUT_DIR"
REMOTE_MD5="$($ADB_BIN -s "$SERIAL" shell "su -c 'md5sum $REMOTE'" 2>/dev/null | tr -d '\r\n' | awk '{print $1}')"
[ -n "$REMOTE_MD5" ] || { echo "ERROR: 无法读取设备 APK md5" >&2; exit 1; }
if [ -e "$OUT" ]; then
  LOCAL_MD5="$(md5sum "$OUT" | awk '{print $1}')"
  [ "$LOCAL_MD5" = "$REMOTE_MD5" ] || { echo "ERROR: 本地已有同名包且与设备不一致，拒绝覆盖: $OUT" >&2; exit 1; }
  echo "[fetch] existing official APK matches device md5=$LOCAL_MD5; skip pull"
else
  TMP="$OUT.part"
  TMP_WIN="$(cygpath -m "$TMP")"
  trap 'rm -f "$TMP" 2>/dev/null || true' EXIT
  "$ADB_BIN" -s "$SERIAL" shell "su -c 'cp $REMOTE /data/local/tmp/yujian_official_base.apk && chmod 644 /data/local/tmp/yujian_official_base.apk'"
  MSYS_NO_PATHCONV=1 "$ADB_BIN" -s "$SERIAL" pull /data/local/tmp/yujian_official_base.apk "$TMP_WIN"
  unzip -tq "$TMP" >/dev/null || { echo "ERROR: 拉取的 APK 未通过 zip 完整性检查" >&2; exit 1; }
  mv "$TMP" "$OUT"
  trap - EXIT
fi
"$ADB_BIN" -s "$SERIAL" shell "su -c 'rm -f /data/local/tmp/yujian_official_base.apk'" >/dev/null 2>&1 || true
SIGNER_DN=""; SIGNER_SHA256=""; SIGNER_SHA1=""
if [ -n "${NIXIANG_APKSIGNER:-}" ]; then
  CERTS="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" 2>/dev/null || true)"
  SIGNER_DN="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate DN: //p' | head -1)"
  SIGNER_SHA256="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p' | head -1)"
  SIGNER_SHA1="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-1 digest: //p' | head -1)"
fi
[ -n "$SIGNER_SHA256" ] || { echo "ERROR: 无法读取包签名" >&2; exit 1; }
printf '%s\n' "$SIGNER_DN" | grep -qi 'binge2' && { echo "ERROR: 当前安装包签名为斌哥，不是官方原版" >&2; exit 1; }
"$NIXIANG_PYTHON" - "$SCRIPT_DIR/official_apk.json" "$OUT" "$VN" "$VC" "$ABI" "$SERIAL" "$REMOTE" "$SIGNER_DN" "$SIGNER_SHA256" "$SIGNER_SHA1" "$REMOTE_MD5" "$INSTALLER" <<'PYMETA'
import hashlib, json, os, sys, zipfile
from pathlib import Path
(meta, apk, vn, vc, abi, serial, remote, signer_dn, signer_sha256, signer_sha1, remote_md5, installer) = sys.argv[1:]
p = Path(apk); raw = p.read_bytes()
with zipfile.ZipFile(p) as z:
    names = z.namelist()
    dex = [n for n in names if n.startswith('classes') and n.endswith('.dex')]
    libs = [n for n in names if n.startswith('lib/') and n.endswith('.so')]
    bad = [n for n in names if n in ('lib/arm64-v8a/libwbmod.so','lib/arm64-v8a/libSDKloading.so','lib/arm64-v8a/libtoolChecker.so') or n.startswith('assets/binge_sign/')]
data = {
  'game':'遇见','package':'com.kqengine.meet','kind':'official_from_device','apk_path':apk,
  'version_name':vn,'version_code':int(vc),'primary_cpu_abi':abi,'serial':serial,'remote_path':remote,'installer':installer,
  'size':os.stat(p).st_size,'md5':hashlib.md5(raw).hexdigest(),'sha256':hashlib.sha256(raw).hexdigest(),'device_md5':remote_md5,
  'signer_dn':signer_dn,'signer_sha256':signer_sha256,'signer_sha1':signer_sha1,
  'no_mod_shell':not bad,'bad_hits':bad,'dex_count':len(dex),'dex_names':dex,'so_count':len(libs),'so_names':libs[:80],
}
Path(meta).write_text(json.dumps(data, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
print(f"size={data['size']}\nmd5={data['md5']}\nsha256={data['sha256']}")
print(f"signer_dn={signer_dn}\nsigner_sha256={signer_sha256}\nno_mod_shell={data['no_mod_shell']}\nbad_hits={bad}")
PYMETA
cat <<EOF
package=$PKG
versionName=$VN
versionCode=$VC
serial=$SERIAL
remote=$REMOTE
output=$OUT
meta=$SCRIPT_DIR/official_apk.json
EOF
echo "DONE: $OUT"
