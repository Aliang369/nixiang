#!/usr/bin/env bash
# 贪婪洞窟：只读拉取雷电当前安装的 TapTap 官方 base APK，并记录签名/版本/哈希。
# 设备侧只读：pm path / dumpsys package / adb pull。若直连 pull 失败，dev_pull_root.sh
# 会使用自己的 root 中转并清理中转件；不启动、不卸载、不清数据。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG_ROOT/04_scripts/_common/env.sh"

PKG="com.avalon.cave.cn.leiting"
GAME="贪婪洞窟"
SERIAL="${SERIAL:-emulator-5554}"
ADB_BIN="${ADB_BIN:-adb}"
CERT_MD5=""
CERT_SHA1=""
CERT_SHA256=""
CERT_DN=""

OUT_DIR="$NIXIANG_ROOT/02_apks/$GAME"
META_FILE="$SCRIPT_DIR/official_apk.json"

die() { echo "错误: $*" >&2; exit 1; }

command -v "$ADB_BIN" >/dev/null 2>&1 || die "adb 不可用"
[ "$("$ADB_BIN" -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" = "device" ] \
  || die "设备 $SERIAL 不在 device 状态"

DUMP="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')" \
  || die "dumpsys package 失败"
VERSION_NAME="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VERSION_CODE="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionCode=//p' | head -1 | awk '{print $1}')"
INSTALLER="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
PRIMARY_ABI="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*primaryCpuAbi=//p' | head -1)"

[ -n "$VERSION_NAME" ] || die "读取 versionName 失败（包未安装？）"
[ "$INSTALLER" = "com.taptap" ] || die "installerPackageName=${INSTALLER}，不是用户指定的 TapTap 原版"

PACKAGE_PATHS="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
PATH_COUNT="$(printf '%s\n' "$PACKAGE_PATHS" | sed '/^$/d' | wc -l | tr -d ' ')"
[ "$PATH_COUNT" -eq 1 ] || {
  echo "错误: pm path 返回 $PATH_COUNT 个 APK，当前单 base 取证口径拒绝漏拉 split:" >&2
  printf '%s\n' "$PACKAGE_PATHS" >&2
  exit 1
}
REMOTE_APK="$(printf '%s\n' "$PACKAGE_PATHS" | sed -n '1p')"
case "$REMOTE_APK" in
  /data/app/*/base.apk) ;;
  *) die "非预期安装路径: $REMOTE_APK" ;;
esac

OUT="$OUT_DIR/${GAME}_${VERSION_NAME}_vc${VERSION_CODE}_taptap_official.apk"
TMP="$OUT.part"
mkdir -p "$OUT_DIR"
if [ -d "$TMP" ]; then
  rmdir "$TMP" 2>/dev/null || die "临时路径是目录且非空: $TMP"
elif [ -e "$TMP" ]; then
  rm -f "$TMP"
fi
trap 'if [ -d "$TMP" ]; then rmdir "$TMP" 2>/dev/null || true; else rm -f "$TMP"; fi' EXIT

PULL_MODE="existing"
if [ -f "$OUT" ]; then
  echo "复用已拉取同路径官方包，稍后核对设备来源与哈希: $OUT"
else
  PULL_MODE="reused"
  bash "$NIXIANG_ROOT/04_scripts/_common/dev_pull_root.sh" \
    "$REMOTE_APK" "$TMP" --serial "$SERIAL" | tee "$OUT_DIR/pull.log"
  mv "$TMP" "$OUT"
  PULL_MODE="$(sed -n 's/.*mode=//p' "$OUT_DIR/pull.log" | tail -1)"
fi

[ -s "$OUT" ] || die "拉取结果为空"
unzip -tq "$OUT" >/dev/null || die "APK 未通过 zip 完整性检查"

STARRY_HITS="$(unzip -Z1 "$OUT" | grep -E '^lib/[^/]+/libstarry_magic\.so$' || true)"
[ -z "$STARRY_HITS" ] || die "设备包含 libstarry_magic.so，不是官方原版"
LAOMU_HITS="$(unzip -Z1 "$OUT" | grep -E '^lib/[^/]+/libLaoMu(Xs)?\.so$' || true)"
[ -z "$LAOMU_HITS" ] || die "设备包含老木 Hook 库，不是官方原版"

CERTS="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" 2>/dev/null)" \
  || die "apksigner 验签失败"
CERT_DN="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate DN: //p' | head -1)"
CERT_MD5="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate MD5 digest: //p' | head -1)"
CERT_SHA1="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-1 digest: //p' | head -1)"
CERT_SHA256="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p' | head -1)"
[ -n "$CERT_MD5" ] && [ -n "$CERT_SHA256" ] || die "无法读取签者证书"

"$NIXIANG_PYTHON" - "$OUT" "$META_FILE" "$PKG" "$GAME" "$VERSION_NAME" "$VERSION_CODE" \
  "$INSTALLER" "$PRIMARY_ABI" "$SERIAL" "$REMOTE_APK" "$PATH_COUNT" "$PULL_MODE" \
  "$CERT_DN" "$CERT_MD5" "$CERT_SHA1" "$CERT_SHA256" <<'PY'
import hashlib
import json
import os
import sys
import zipfile
from datetime import datetime
from pathlib import Path

(apk, meta, pkg, game, version_name, version_code, installer, abi, serial,
 remote, path_count, pull_mode, cert_dn, cert_md5, cert_sha1, cert_sha256) = sys.argv[1:]
apk = Path(apk)
raw = apk.read_bytes()
with zipfile.ZipFile(apk) as zf:
    names = zf.namelist()
dex_names = [n for n in names if n.endswith(".dex") and n.split("/")[-1].startswith("classes")]
arm64_so = [n for n in names if n.startswith("lib/arm64-v8a/") and n.endswith(".so")]
data = {
    "game": game,
    "package": pkg,
    "channel": "taptap",
    "kind": "official_from_device",
    "device_serial": serial,
    "installer_package_name": installer,
    "remote_path": remote,
    "pm_path_count": int(path_count),
    "pull_mode": pull_mode,
    "version_name": version_name,
    "version_code": int(version_code) if str(version_code).isdigit() else version_code,
    "primary_cpu_abi": abi or None,
    "apk_path": str(apk),
    "size": os.stat(apk).st_size,
    "sha256": hashlib.sha256(raw).hexdigest(),
    "md5": hashlib.md5(raw).hexdigest(),
    "signer_dn": cert_dn,
    "signer_cert_md5": cert_md5,
    "signer_cert_sha1": cert_sha1,
    "signer_cert_sha256": cert_sha256,
    "dex_names": dex_names,
    "arm64_so_count": len(arm64_so),
    "pulled_at": datetime.now().strftime("%Y-%m-%d %H:%M:%S"),
}
tmp = Path(meta + ".tmp")
tmp.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
os.replace(tmp, meta)
print(json.dumps(data, ensure_ascii=False, indent=2))
PY

echo "OFFICIAL_PULL_OK apk=$OUT"
