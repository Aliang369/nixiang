#!/usr/bin/env bash
# 冒险与征途：只读拉取雷电模拟器-2 当前安装的 TapTap 官方原版到底包目录。
# 门禁：单 APK、ZIP 完整、设备 sha256 一致、签名非星光改包、无注入 so、同名不同 hash 不覆盖。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
# shellcheck source=../_common/env.sh
source "$NIXIANG_ROOT/04_scripts/_common/env.sh"
PKG="${PKG:-com.mxyzt.gzmy}"
GAME="冒险与征途"
CHANNEL="TapTap"
SERIAL="${SERIAL:-}"
if [ -z "$SERIAL" ]; then
  [ -f "$SCRIPT_DIR/.device_serial" ] || { echo "ERROR: 缺少 .device_serial，请先跑 device_ready 阶段" >&2; exit 1; }
  SERIAL="$(tr -d '[:space:]' < "$SCRIPT_DIR/.device_serial")"
fi
[ "$SERIAL" = "emulator-5558" ] || { echo "ERROR: 只允许雷电模拟器-2 emulator-5558，实际 $SERIAL" >&2; exit 1; }
ADB_BIN="${ADB_BIN:-adb}"
PY="${NIXIANG_PYTHON:-python3}"
META_FILE="$SCRIPT_DIR/official_apk.json"
command -v "$ADB_BIN" >/dev/null || { echo "ERROR: adb 不可用" >&2; exit 1; }
command -v "$PY" >/dev/null || { echo "ERROR: python 不可用: $PY" >&2; exit 1; }
[ "$("$ADB_BIN" -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" = "device" ] || { echo "ERROR: 设备 $SERIAL 不在 device 状态" >&2; exit 1; }
DUMP="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')" || { echo "ERROR: dumpsys 失败" >&2; exit 1; }
VERSION_NAME="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VERSION_CODE="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionCode=//p' | head -1 | awk '{print $1}')"
INSTALLER="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
PRIMARY_ABI="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*primaryCpuAbi=//p' | head -1)"
[ -n "$VERSION_NAME" ] || { echo "ERROR: 读取 versionName 失败（$PKG 未安装？）" >&2; exit 1; }
[ -n "$VERSION_CODE" ] || { echo "ERROR: 读取 versionCode 失败" >&2; exit 1; }
[ "$INSTALLER" = "com.taptap" ] || { echo "ERROR: installer=${INSTALLER}，不是 TapTap" >&2; exit 1; }
case "$VERSION_NAME" in *[!A-Za-z0-9._-]*) echo "ERROR: versionName 含不安全字符: $VERSION_NAME" >&2; exit 1 ;; esac
PACKAGE_PATHS="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
PATH_COUNT="$(printf '%s\n' "$PACKAGE_PATHS" | sed '/^$/d' | wc -l | tr -d ' ')"
if [ "$PATH_COUNT" -ne 1 ]; then
  echo "ERROR: 检测到 $PATH_COUNT 个 APK 路径，拒绝只拉其一（会漏 split）:" >&2
  printf '%s\n' "$PACKAGE_PATHS" >&2
  exit 1
fi
REMOTE_APK="$(printf '%s\n' "$PACKAGE_PATHS" | sed -n '1p')"
case "$REMOTE_APK" in /data/app/*) ;; *) echo "ERROR: 非预期安装路径: $REMOTE_APK" >&2; exit 1 ;; esac
OUT_DIR="$NIXIANG_ROOT/02_apks/$GAME"
OUT="$OUT_DIR/${GAME}_${VERSION_NAME}_taptap_official_from_device.apk"
TMP="$OUT.part"
mkdir -p "$OUT_DIR"
if [ -d "$TMP" ]; then rmdir "$TMP" 2>/dev/null || true; fi
NEED_PULL=1
if [ -e "$OUT" ]; then
  DEV_MD5="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'md5sum $REMOTE_APK'" 2>/dev/null | tr -d '\r' | awk '{print $1}')"
  LOCAL_MD5="$(md5sum "$OUT" | awk '{print $1}')"
  if [ -n "$DEV_MD5" ] && [ "$DEV_MD5" = "$LOCAL_MD5" ]; then
    echo "[fetch] 已存在且与设备一致，不覆盖: $OUT"
    NEED_PULL=0
  else
    echo "ERROR: 本地已有同名 APK 且与设备不一致，拒绝覆盖: $OUT" >&2
    echo "  本地 $LOCAL_MD5 / 设备 $DEV_MD5" >&2
    exit 1
  fi
fi
if [ "$NEED_PULL" -eq 1 ]; then
  rm -f "$TMP"
  trap 'if [ -f "$TMP" ]; then rm -f "$TMP"; fi' EXIT
  echo "==> 直接只读拉取: $REMOTE_APK"
  if ! "$ADB_BIN" -s "$SERIAL" pull "$REMOTE_APK" "$TMP"; then
    echo "==> 直接拉取失败，改用 root 流式读取（设备端不落第二份大文件）"
    rm -f "$TMP"
    "$ADB_BIN" -s "$SERIAL" exec-out su -c "cat '$REMOTE_APK'" > "$TMP"
  fi
  [ -s "$TMP" ] || { echo "ERROR: 拉取结果为空" >&2; exit 1; }
  MOVED=0
  for _ in 1 2 3 4 5 6 7 8 9 10; do
    if mv "$TMP" "$OUT" 2>/dev/null; then MOVED=1; break; fi
    sleep 1
  done
  [ "$MOVED" = "1" ] || { echo "ERROR: 重命名失败（文件被同步进程占用）: ${TMP} -> ${OUT}" >&2; exit 1; }
  trap - EXIT
fi
"$PY" - "$(nixiang_win_path "$OUT")" <<'PYZIP'
import re, sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
bad = z.testzip()
if bad:
    raise SystemExit("ERROR: zip bad entry: " + bad)
names = z.namelist()
starry = [n for n in names if re.match(r"^lib/[^/]+/(libstarry.*|libmxyzt.*|libyimo_hook.*)\.so$", n) or n == "assets/starry_guard_pin.json"]
if starry:
    raise SystemExit("ERROR: 设备上是改包/星光包（含注入条目）: " + ", ".join(starry))
print("zip_entries=%d starry_hits=0" % len(names))
PYZIP
REMOTE_SIZE="$("$ADB_BIN" -s "$SERIAL" shell "stat -c %s '$REMOTE_APK'" | tr -d '\r' | awk '{print $1}')"
REMOTE_SHA256="$("$ADB_BIN" -s "$SERIAL" shell "sha256sum '$REMOTE_APK'" | tr -d '\r' | awk '{print $1}')"
LOCAL_SIZE="$(wc -c < "$OUT" | tr -d ' ')"
LOCAL_SHA256="$(sha256sum "$OUT" | awk '{print $1}')"
[ "$LOCAL_SIZE" = "$REMOTE_SIZE" ] || { echo "ERROR: 本地大小与设备不一致: local=$LOCAL_SIZE remote=$REMOTE_SIZE" >&2; exit 1; }
[ "$LOCAL_SHA256" = "$REMOTE_SHA256" ] || { echo "ERROR: 本地 SHA-256 与设备不一致" >&2; exit 1; }
SIGNER_DN=""; SIGNER_SHA256=""; SIGNER_SHA1=""
if [ -n "${NIXIANG_APKSIGNER:-}" ]; then
  CERTS="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" 2>/dev/null || true)"
  SIGNER_DN="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate DN: //p' | head -1)"
  SIGNER_SHA256="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p' | head -1)"
  SIGNER_SHA1="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-1 digest: //p' | head -1)"
fi
[ -n "$SIGNER_SHA256" ] || { echo "ERROR: 无法读取包签名（apksigner 缺失或验签失败）" >&2; exit 1; }
case "$SIGNER_DN" in *StarryMagic*|*binge*|*Binge*) echo "ERROR: 设备上是改包签名: $SIGNER_DN" >&2; exit 1 ;; esac
case "$SIGNER_SHA256" in 83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d) echo "ERROR: 设备上是 StarryMagic 签名改包" >&2; exit 1 ;; esac
MD5="$(md5sum "$OUT" | awk '{print $1}')"
"$PY" - "$(nixiang_win_path "$META_FILE")" "$(nixiang_win_path "$OUT")" "$VERSION_NAME" "$VERSION_CODE" "$INSTALLER" "$PRIMARY_ABI" "$SERIAL" "$REMOTE_APK" "$LOCAL_SIZE" "$LOCAL_SHA256" "$MD5" "$PKG" "$SIGNER_DN" "$SIGNER_SHA256" "$SIGNER_SHA1" "$CHANNEL" "$GAME" <<'PYMETA'
import hashlib, json, os, sys, zipfile
from pathlib import Path
(meta, apk, vn, vc, installer, abi, serial, remote, size, sha256, md5, pkg, signer_dn, signer_sha256, signer_sha1, channel, game) = sys.argv[1:]
p = Path(apk)
raw = p.read_bytes()
with zipfile.ZipFile(p) as z:
    names = z.namelist()
    dex_count = sum(1 for n in names if n.startswith("classes") and n.endswith(".dex"))
    so_entries = [{"name": n, "size": z.getinfo(n).file_size} for n in names if n.startswith("lib/") and n.endswith(".so")]
    dex_entries = [{"name": n, "size": z.getinfo(n).file_size} for n in names if n.startswith("classes") and n.endswith(".dex")]
    key_names = ("lib/arm64-v8a/libil2cpp.so", "lib/arm64-v8a/libunity.so", "assets/bin/Data/Managed/Metadata/global-metadata.dat")
    key_entries = {n: z.getinfo(n).file_size for n in key_names if n in names}
    unity3d = [{"name": n, "size": z.getinfo(n).file_size} for n in names if n.endswith(".unity3d")]
data = {
    "package": pkg, "game": game, "channel": channel, "kind": "official_from_device",
    "apk_path": p.resolve().as_posix(), "apk_exists": p.is_file(),
    "version_name": vn, "version_code": int(vc) if vc.isdigit() else vc,
    "installer": installer, "primary_cpu_abi": abi, "serial": serial, "remote_path": remote,
    "size": os.stat(p).st_size, "sha256": sha256, "md5": md5,
    "signer_dn": signer_dn, "signer_sha256": signer_sha256, "signer_sha1": signer_sha1,
    "signer_is_starry": False, "no_starry_lib": True, "starry_hits": [],
    "so_count": len(so_entries), "dex_count": dex_count,
    "key_entry_sizes": key_entries, "so_entries": so_entries, "dex_entries": dex_entries,
    "unity3d_entries": unity3d,
}
tmp = Path(str(meta) + ".tmp")
tmp.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
os.replace(tmp, meta)
print("size=%d" % data["size"])
print("md5=%s" % data["md5"])
print("sha256=%s" % data["sha256"])
print("signerDN=%s" % data["signer_dn"])
print("signerSHA256=%s" % data["signer_sha256"])
print("dex=%d so=%d" % (dex_count, len(so_entries)))
PYMETA
echo "output=$OUT"
echo "meta=$META_FILE"
echo "DONE: $OUT"