#!/usr/bin/env bash
# 魂坠深境：只读拉取雷电模拟器-2（emulator-5558）当前安装的 TapTap 官方原版到底包目录。
# 门禁：单 APK、官方签名基线、无注入 so、ZIP 完整、同名不同 hash 不覆盖。
# 2026-12-28 底包换代 1.1.8/vc46 → 1.2.0/vc408。
# 只读：只做 pm path / dumpsys / pull / md5sum，禁 install、禁改设备。

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
# shellcheck source=/dev/null
if [ -f "$NIXIANG_ROOT/04_scripts/_common/env.sh" ]; then
  source "$NIXIANG_ROOT/04_scripts/_common/env.sh"
fi

PKG="${PKG:-com.chillyroom.containerofsoul.yw}"
GAME="魂坠深境"
# 用户指定：雷电模拟器-2 = LDPlayer 实例序号 2 = adb 序列号 emulator-5558。
SERIAL="${SERIAL:-emulator-5558}"
ADB_BIN="${ADB_BIN:-adb}"

META_FILE="$SCRIPT_DIR/official_apk.json"

# 官方 Chillyroom 证书（旧文档 1.1.8 实测）：DER 684 B / md5 a3e3c07b81aa322215f6315d7e60b151
# sha256 765f0ea053b08151a961fce09d02576ac993c876682a1ebd900c29b58ca9e516。换密钥须停下核实。
OFFICIAL_SIGNER_SHA256="${OFFICIAL_SIGNER_SHA256:-765f0ea053b08151a961fce09d02576ac993c876682a1ebd900c29b58ca9e516}"

command -v "$ADB_BIN" >/dev/null || { echo "错误: adb 不可用" >&2; exit 1; }
[[ "$("$ADB_BIN" -s "$SERIAL" get-state 2>/dev/null | tr -d "\r")" == "device" ]] \
  || { echo "错误: 设备 $SERIAL 不在 device 状态" >&2; exit 1; }

DUMP="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d "\r")" || { echo "错误: dumpsys 失败" >&2; exit 1; }
VERSION_NAME="$(printf "%s\n" "$DUMP" | sed -n "s/^[[:space:]]*versionName=//p" | head -1)"
VERSION_CODE="$(printf "%s\n" "$DUMP" | sed -n "s/^[[:space:]]*versionCode=//p" | head -1 | awk "{print \$1}")"
INSTALLER="$(printf "%s\n" "$DUMP" | sed -n "s/^[[:space:]]*installerPackageName=//p" | head -1)"
PRIMARY_ABI="$(printf "%s\n" "$DUMP" | sed -n "s/^[[:space:]]*primaryCpuAbi=//p" | head -1)"
[[ -n "$VERSION_NAME" ]] || { echo "错误: 读取 versionName 失败（$PKG 未安装？）" >&2; exit 1; }
[[ "$VERSION_NAME" =~ ^[A-Za-z0-9._-]+$ ]] || { echo "错误: versionName 含不安全字符: $VERSION_NAME" >&2; exit 1; }
[ "$INSTALLER" = "com.taptap" ] || { echo "错误: installer=${INSTALLER}，不是 TapTap" >&2; exit 1; }

PACKAGE_PATHS="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d "\r" | sed -n "s/^package://p")"
PATH_COUNT="$(printf "%s\n" "$PACKAGE_PATHS" | sed "/^$/d" | wc -l | tr -d " ")"
if [[ "$PATH_COUNT" -ne 1 ]]; then
  echo "错误: 检测到 $PATH_COUNT 个 APK 路径，拒绝只拉其一（会漏 split）:" >&2
  printf "%s\n" "$PACKAGE_PATHS" >&2
  exit 1
fi
REMOTE_APK="$(printf "%s\n" "$PACKAGE_PATHS" | sed -n "1p")"
case "$REMOTE_APK" in /data/app/*) ;; *) echo "错误: 非预期安装路径: $REMOTE_APK" >&2; exit 1 ;; esac

OUT_DIR="$NIXIANG_ROOT/02_apks/$GAME"
OUT="$OUT_DIR/${GAME}_${VERSION_NAME}_taptap_official.apk"
TMP="$OUT.part"
mkdir -p "$OUT_DIR"
if [ -d "$TMP" ]; then rmdir "$TMP" 2>/dev/null || true; fi
rm -f "$TMP"
trap 'if [ -f "$TMP" ]; then rm -f "$TMP"; fi' EXIT

NEED_PULL=1
if [[ -e "$OUT" ]]; then
  DEV_MD5="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'md5sum $REMOTE_APK'" 2>/dev/null | tr -d "\r" | awk "{print \$1}")"
  LOCAL_MD5="$(md5 -q "$OUT" 2>/dev/null || md5sum "$OUT" | awk "{print \$1}")"
  if [[ -n "$DEV_MD5" && "$DEV_MD5" == "$LOCAL_MD5" ]]; then
    echo "[fetch] 已存在且与设备一致，不覆盖: $OUT"
    NEED_PULL=0
  else
    echo "错误: 本地已有同名 APK 且与设备不一致，拒绝覆盖: $OUT" >&2
    echo "  本地 $LOCAL_MD5 / 设备 $DEV_MD5" >&2
    exit 1
  fi
fi

if [[ "$NEED_PULL" -eq 1 ]]; then
  "$ADB_BIN" -s "$SERIAL" pull "$REMOTE_APK" "$TMP"
  unzip -tq "$TMP" >/dev/null || { echo "错误: 拉取的 APK 无法通过 zip 完整性检查" >&2; exit 1; }
  STARRY_HITS="$(unzip -Z1 "$TMP" | grep -E "^lib/[^/]+/(libstarry_magic|libstarryguard|libhzsj_hook)\.so$" || true)"
  if [[ -n "$STARRY_HITS" ]]; then
    echo "错误: 设备上是改包/星光包（含注入 so），不是官方原版；拒绝入库:" >&2
    printf "%s\n" "$STARRY_HITS" >&2
    exit 1
  fi
  mv "$TMP" "$OUT"
fi

SIGNER_DN=""; SIGNER_SHA256=""; SIGNER_SHA1=""
if [[ -n "${NIXIANG_APKSIGNER:-}" ]]; then
  CERTS="$("$NIXIANG_APKSIGNER" verify --print-certs "$OUT" 2>/dev/null || true)"
  SIGNER_DN="$(printf "%s\n" "$CERTS" | sed -n "s/^Signer #1 certificate DN: //p" | head -1)"
  SIGNER_SHA256="$(printf "%s\n" "$CERTS" | sed -n "s/^Signer #1 certificate SHA-256 digest: //p" | head -1)"
  SIGNER_SHA1="$(printf "%s\n" "$CERTS" | sed -n "s/^Signer #1 certificate SHA-1 digest: //p" | head -1)"
fi
[[ -n "$SIGNER_SHA256" ]] || { echo "错误: 无法读取包签名（apksigner 缺失或验签失败）" >&2; exit 1; }
if [[ "$SIGNER_SHA256" != "$OFFICIAL_SIGNER_SHA256" ]]; then
  echo "错误: 签名 SHA-256 与官方基线不符 —— 这不是已知官方包:" >&2
  echo "  实测: $SIGNER_SHA256" >&2
  echo "  基线: $OFFICIAL_SIGNER_SHA256" >&2
  exit 1
fi

PY="${NIXIANG_PYTHON:-python3}"
"$PY" - "$META_FILE" "$OUT" "$VERSION_NAME" "$VERSION_CODE" "$INSTALLER" "$PRIMARY_ABI" \
  "$SERIAL" "$REMOTE_APK" "$SIGNER_DN" "$SIGNER_SHA256" "$SIGNER_SHA1" "$OFFICIAL_SIGNER_SHA256" "$PKG" <<'PYMETA'
import hashlib, json, os, sys, zipfile
from pathlib import Path
(meta, apk, vn, vc, installer, abi, serial, remote, signer_dn, signer_sha256, signer_sha1, baseline, pkg) = sys.argv[1:]
p = Path(apk)
raw = p.read_bytes()
with zipfile.ZipFile(p) as z:
    names = z.namelist()
    dex_count = sum(1 for n in names if n.startswith("classes") and n.endswith(".dex"))
    so_count = sum(1 for n in names if n.startswith("lib/") and n.endswith(".so"))
    starry = [n for n in names if n.endswith(("/libstarry_magic.so", "/libstarryguard.so", "/libhzsj_hook.so"))]
    key_entries = {}
    for n in names:
        if n in ("lib/arm64-v8a/libil2cpp.so","lib/arm64-v8a/libunity.so","assets/bin/Data/Managed/Metadata/global-metadata.dat") or n.endswith(".unity3d"):
            key_entries[n] = z.getinfo(n).file_size
data = {"package":pkg,"game":"魂坠深境","channel":"taptap","kind":"official_from_device","apk_path":apk,"apk_exists":p.is_file(),"version_name":vn,"version_code":int(vc) if vc.isdigit() else vc,"installer":installer,"primary_cpu_abi":abi,"serial":serial,"remote_path":remote,"size":os.stat(p).st_size,"sha256":hashlib.sha256(raw).hexdigest(),"md5":hashlib.md5(raw).hexdigest(),"signer_dn":signer_dn,"signer_sha256":signer_sha256,"signer_sha1":signer_sha1,"official_signer_sha256_baseline":baseline,"cert_baseline_ok":signer_sha256==baseline,"no_starry_lib":not starry,"starry_hits":starry,"so_count":so_count,"dex_count":dex_count,"key_entry_sizes":key_entries}
tmp = Path(str(meta)+".tmp")
tmp.write_text(json.dumps(data,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
os.replace(tmp,meta)
print(f"size={data['size']}\nmd5={data['md5']}\nsha256={data['sha256']}")
print(f"cert_baseline_ok={data['cert_baseline_ok']} no_starry_lib={data['no_starry_lib']} dex={dex_count} so={so_count}")
PYMETA

cat <<EOF
package=$PKG
versionName=$VERSION_NAME
versionCode=$VERSION_CODE
installer=$INSTALLER
primaryCpuAbi=$PRIMARY_ABI
serial=$SERIAL
remote=$REMOTE_APK
output=$OUT
signerDN=$SIGNER_DN
signerSHA256=$SIGNER_SHA256
signerSHA1=$SIGNER_SHA1
meta=$META_FILE
EOF
echo "DONE: $OUT"
