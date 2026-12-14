#!/usr/bin/env bash
# 封神阿拉德：只读提取用户指定的设备（雷电 emulator-5554）上当前安装的原包 base APK，
# 落到 02_apks/封神阿拉德/。版本无关：不写死 versionName/versionCode。
# 先例：04_scripts/旷野征途/fetch_installed_official_kyzt.sh（最小适配，门禁保持不变）。
#
# 发布判据（全部校验通过后才把 .part 发布为最终 APK；失败只留 .part，由 trap 清理）：
#   1) 单 base APK：pm path 多路径直接拒收（防漏 split）
#   2) archive 结构：zip 完整性 + 星光注入 so 拒收
#   3) 包身份/版本：aapt2 badging 的 package/versionName/versionCode 必须与 dumpsys 一致
#   4) 签名：official_apk.json 有基线则严格比对；首次拉取把实测证书 SHA-256 记为
#      「首拉观测签名基线」（TOFU：只证明与本次从该设备读到的证书一致，不是外部官方真实性核验）
#   5) hash：设备端 sha256（su 只读）vs 本地 .part（流式分块），必须一致
#   6) 原子：.part -> mv 只在校验全过后；metadata 用 .partial -> mv，最后写
#   7) 同名不同 hash 拒覆盖（原包只读，不覆盖既有输入）
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG_ROOT/04_scripts/_common/env.sh"

PY="${NIXIANG_PYTHON:-python3}"
PKG="${PKG:-com.achao.ald.dev}"
GAME="封神阿拉德"
SERIAL="${SERIAL:-emulator-5554}"
ADB_BIN="${ADB_BIN:-adb}"
META_FILE="$SCRIPT_DIR/official_apk.json"
# 签名基线：留空 = 用 official_apk.json 已记录的基线；两者都无 = 首次拉取，TOFU 记录实测值。
# 设了值 = 强制用该值。TOFU 不声称外部官方真实性已核验。
OFFICIAL_SIGNER_SHA256="${OFFICIAL_SIGNER_SHA256:-}"

# 跨平台流式 hash（win/ mac 通用，不整包进内存）
hash_file() {
  "$PY" - "$1" "$2" <<'PYHASH'
import hashlib, sys
alg, path = sys.argv[1], sys.argv[2]
h = hashlib.new(alg)
with open(path, 'rb') as f:
    for chunk in iter(lambda: f.read(8 * 1024 * 1024), b''):
        h.update(chunk)
print(h.hexdigest())
PYHASH
}

command -v "$ADB_BIN" >/dev/null || { echo "错误: adb 不可用" >&2; exit 1; }
[[ "$("$ADB_BIN" -s "$SERIAL" get-state 2>/dev/null | tr -d '\r')" == "device" ]] \
  || { echo "错误: 设备 $SERIAL 不在 device 状态" >&2; exit 1; }

# aapt2（与 dumpsys 做包身份/版本交叉核对）
AAPT2=""
if [[ -n "${NIXIANG_BUILD_TOOLS:-}" ]]; then
  for cand in "$NIXIANG_BUILD_TOOLS/aapt2" "$NIXIANG_BUILD_TOOLS/aapt2.exe"; do
    if [[ -f "$cand" ]]; then AAPT2="$cand"; break; fi
  done
fi
[[ -n "$AAPT2" ]] || { echo "错误: 找不到 aapt2（NIXIANG_BUILD_TOOLS=${NIXIANG_BUILD_TOOLS:-<empty>}）" >&2; exit 1; }

DUMP="$("$ADB_BIN" -s "$SERIAL" shell dumpsys package "$PKG" | tr -d '\r')" || { echo "错误: dumpsys 失败" >&2; exit 1; }
VERSION_NAME="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionName=//p' | head -1)"
VERSION_CODE="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*versionCode=//p' | head -1 | awk '{print $1}')"
INSTALLER="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*installerPackageName=//p' | head -1)"
PRIMARY_ABI="$(printf '%s\n' "$DUMP" | sed -n 's/^[[:space:]]*primaryCpuAbi=//p' | head -1)"

[[ -n "$VERSION_NAME" ]] || { echo "错误: 读取 versionName 失败（$PKG 未安装？）" >&2; exit 1; }
[[ "$VERSION_NAME" =~ ^[A-Za-z0-9._-]+$ ]] || { echo "错误: versionName 含不安全字符: $VERSION_NAME" >&2; exit 1; }

PACKAGE_PATHS="$("$ADB_BIN" -s "$SERIAL" shell pm path "$PKG" | tr -d '\r' | sed -n 's/^package://p')"
PATH_COUNT="$(printf '%s\n' "$PACKAGE_PATHS" | sed '/^$/d' | wc -l | tr -d ' ')"
if [[ "$PATH_COUNT" -ne 1 ]]; then
  echo "错误: 检测到 $PATH_COUNT 个 APK 路径，拒绝只拉其一（会漏 split）:" >&2
  printf '%s\n' "$PACKAGE_PATHS" >&2
  exit 1
fi
REMOTE_APK="$(printf '%s\n' "$PACKAGE_PATHS" | sed -n '1p')"
case "$REMOTE_APK" in
  /data/app/*) ;;
  *) echo "错误: 非预期安装路径: $REMOTE_APK" >&2; exit 1 ;;
esac

OUT_DIR="$NIXIANG_ROOT/02_apks/$GAME"
OUT="$OUT_DIR/${GAME}_${VERSION_NAME}_device_original.apk"
TMP="$OUT.part"
mkdir -p "$OUT_DIR"
rm -f "$TMP"
trap 'rm -f "$TMP"' EXIT

NEED_PULL=1
if [[ -e "$OUT" ]]; then
  # 已有同名输入：设备侧 sha256（只读）对比本地，一致则不重拉、不覆盖
  DEV_EXIST_SHA="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'sha256sum $REMOTE_APK'" 2>/dev/null | tr -d '\r' | awk '{print $1}')"
  LOCAL_EXIST_SHA="$(hash_file sha256 "$OUT")"
  if [[ -n "$DEV_EXIST_SHA" && "$DEV_EXIST_SHA" == "$LOCAL_EXIST_SHA" ]]; then
    echo "[fetch] 已存在且与设备 sha256 一致，不覆盖: $OUT"
    NEED_PULL=0
  else
    echo "错误: 本地已有同名 APK 且与设备不一致，拒绝覆盖: $OUT" >&2
    echo "  本地 $LOCAL_EXIST_SHA / 设备 $DEV_EXIST_SHA" >&2
    exit 1
  fi
fi

TARGET_FOR_CHECK="$OUT"
if [[ "$NEED_PULL" -eq 1 ]]; then
  # 空间预检：剩余空间不足直接拒绝（不半途而废）
  REMOTE_SIZE="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'stat -c %s $REMOTE_APK'" 2>/dev/null | tr -d '\r' | head -1)"
  if [[ -n "$REMOTE_SIZE" && "$REMOTE_SIZE" =~ ^[0-9]+$ ]]; then
    AVAIL_KB="$(df -k "$OUT_DIR" | awk 'NR==2{print $4}')"
    NEED_KB=$(( REMOTE_SIZE / 1024 * 105 / 100 ))
    if [[ -n "$AVAIL_KB" && "$AVAIL_KB" -lt "$NEED_KB" ]]; then
      echo "错误: 工作区剩余空间不足（需要约 $((REMOTE_SIZE/1024/1024)) MB，可用 $((AVAIL_KB/1024)) MB）" >&2
      exit 1
    fi
  fi
  "$ADB_BIN" -s "$SERIAL" pull "$REMOTE_APK" "$TMP"
  TARGET_FOR_CHECK="$TMP"
fi

# ---- 全部校验针对待发布文件（.part 或已存在的同名一致文件）----
unzip -tq "$TARGET_FOR_CHECK" >/dev/null || { echo "错误: APK 无法通过 zip 完整性检查" >&2; exit 1; }

STARRY_HITS="$(unzip -Z1 "$TARGET_FOR_CHECK" | grep -E '^lib/[^/]+/(libstarry_magic|libwbmod|libwbtext)\.so$' || true)"
if [[ -n "$STARRY_HITS" ]]; then
  echo "错误: 该包含星光/改包注入 so，不是原包；拒绝入库:" >&2
  printf '%s\n' "$STARRY_HITS" >&2
  exit 1
fi

BADGING="$("$AAPT2" dump badging "$TARGET_FOR_CHECK" 2>/dev/null | head -3)"
APK_PKG="$(printf '%s\n' "$BADGING" | sed -n "s/^package: name='\([^']*\)'.*/\1/p" | head -1)"
APK_VER_NAME="$(printf '%s\n' "$BADGING" | sed -n "s/^package: .*versionName='\([^']*\)'.*/\1/p" | head -1)"
APK_VER_CODE="$(printf '%s\n' "$BADGING" | sed -n "s/^package: .*versionCode='\([^']*\)'.*/\1/p" | head -1)"
[[ "$APK_PKG" == "$PKG" ]] || { echo "错误: APK 包名 '$APK_PKG' 与目标 '$PKG' 不一致" >&2; exit 1; }
[[ "$APK_VER_NAME" == "$VERSION_NAME" ]] || { echo "错误: APK versionName '$APK_VER_NAME' 与 dumpsys '$VERSION_NAME' 不一致" >&2; exit 1; }
[[ "$APK_VER_CODE" == "$VERSION_CODE" ]] || { echo "错误: APK versionCode '$APK_VER_CODE' 与 dumpsys '$VERSION_CODE' 不一致" >&2; exit 1; }

SIGNER_DN=""; SIGNER_SHA256=""; SIGNER_SHA1=""
CERTS="$("$NIXIANG_APKSIGNER" verify --print-certs "$TARGET_FOR_CHECK" 2>/dev/null || true)"
SIGNER_DN="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate DN: //p' | head -1)"
SIGNER_SHA256="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p' | head -1)"
SIGNER_SHA1="$(printf '%s\n' "$CERTS" | sed -n 's/^Signer #1 certificate SHA-1 digest: //p' | head -1)"
[[ -n "$SIGNER_SHA256" ]] || { echo "错误: 无法读取包签名（apksigner 缺失或验签失败）" >&2; exit 1; }

# 基线：env 覆盖 > official_apk.json 记录 > 首拉观测（TOFU）
PREV_BASELINE=""
if [[ -f "$META_FILE" ]]; then
  PREV_BASELINE="$("$PY" - "$META_FILE" <<'PYBASE' 2>/dev/null || true
import json, sys
try:
    print(json.load(open(sys.argv[1], encoding='utf-8')).get('official_signer_sha256_baseline') or '')
except Exception:
    print('')
PYBASE
)"
fi
if [[ -n "$OFFICIAL_SIGNER_SHA256" ]]; then
  BASELINE_USED="$OFFICIAL_SIGNER_SHA256"
  BASELINE_SOURCE="env override"
elif [[ -n "$PREV_BASELINE" ]]; then
  BASELINE_USED="$PREV_BASELINE"
  BASELINE_SOURCE="official_apk.json 记录"
else
  BASELINE_USED="$SIGNER_SHA256"
  BASELINE_SOURCE="首拉观测签名基线(TOFU)"
  echo "[fetch] WARN: 首次拉取无既有基线；记录首拉观测签名基线（非外部官方真实性核验）: $SIGNER_SHA256" >&2
fi
if [[ "$BASELINE_SOURCE" != "首拉观测签名基线(TOFU)" && "$SIGNER_SHA256" != "$BASELINE_USED" ]]; then
  echo "错误: 签名 SHA-256 与基线不符 —— 这不是同一设备安装原包:" >&2
  echo "  实测: $SIGNER_SHA256" >&2
  echo "  基线: ${BASELINE_USED}（来源: ${BASELINE_SOURCE}）" >&2
  exit 1
fi

# hash：设备端 vs 本地（流式）
DEV_SHA256="$("$ADB_BIN" -s "$SERIAL" shell "su -c 'sha256sum $REMOTE_APK'" 2>/dev/null | tr -d '\r' | awk '{print $1}')"
LOCAL_SHA256="$(hash_file sha256 "$TARGET_FOR_CHECK")"
if [[ -n "$DEV_SHA256" && "$DEV_SHA256" != "$LOCAL_SHA256" ]]; then
  echo "错误: 拉取产物 sha256 与设备不一致（传输不完整）:" >&2
  echo "  本地 $LOCAL_SHA256" >&2
  echo "  设备 $DEV_SHA256" >&2
  exit 1
fi
LOCAL_MD5="$(hash_file md5 "$TARGET_FOR_CHECK")"

# ---- 全部校验通过后才发布 ----
if [[ "$NEED_PULL" -eq 1 ]]; then
  mv "$TMP" "$OUT"
fi
echo "[fetch] 校验全部通过，已发布: $OUT"

# metadata 最后写（.partial -> mv；失败则退出非零、既有文件不动）
"$PY" - "$META_FILE" "$OUT" "$VERSION_NAME" "$VERSION_CODE" "$INSTALLER" "$PRIMARY_ABI" \
  "$SERIAL" "$REMOTE_APK" "$SIGNER_DN" "$SIGNER_SHA256" "$SIGNER_SHA1" "$BASELINE_USED" \
  "$BASELINE_SOURCE" "$GAME" "$PKG" "$DEV_SHA256" "$LOCAL_SHA256" "$LOCAL_MD5" <<'PYMETA'
import json, os, sys, zipfile
from pathlib import Path

(meta, apk, vn, vc, installer, abi, serial, remote, signer_dn, signer_sha256,
 signer_sha1, baseline, baseline_source, game, pkg, dev_sha, sha256, md5) = sys.argv[1:]
p = Path(apk)
size = os.stat(p).st_size
with zipfile.ZipFile(p) as z:
    names = z.namelist()
dex_count = sum(1 for n in names if n.startswith('classes') and n.endswith('.dex'))
so_count = sum(1 for n in names if n.startswith('lib/') and n.endswith('.so'))
starry = [n for n in names if n.endswith(('/libstarry_magic.so', '/libwbmod.so', '/libwbtext.so'))]
libset = sorted({n.split('/')[1] for n in names if n.startswith('lib/') and n.endswith('.so')})
key_sizes = {}
for n in names:
    if n in ('assets/bin/Data/Managed/Assembly-CSharp.dll', 'lib/armeabi-v7a/libmono.so',
             'lib/armeabi-v7a/libunity.so', 'lib/armeabi-v7a/libxlua.so'):
        key_sizes[n] = z.getinfo(n).file_size
data = {
    "package": pkg,
    "game": game,
    "channel": "device",
    "kind": "device_installed_original",
    "apk_path": apk,
    "apk_exists": p.is_file(),
    "version_name": vn,
    "version_code": int(vc) if vc.isdigit() else vc,
    "installer": installer,
    "primary_cpu_abi": abi,
    "serial": serial,
    "remote_path": remote,
    "size": size,
    "sha256": sha256,
    "device_sha256": dev_sha or None,
    "device_sha256_match": (dev_sha == sha256) if dev_sha else None,
    "md5": md5,
    "signer_dn": signer_dn,
    "signer_sha256": signer_sha256,
    "signer_sha1": signer_sha1,
    "official_signer_sha256_baseline": baseline,
    "official_signer_baseline_source": baseline_source,
    "cert_baseline_ok": (signer_sha256 == baseline) if baseline else None,
    "no_starry_lib": not starry,
    "starry_hits": starry,
    "so_count": so_count,
    "dex_count": dex_count,
    "lib_abis": libset,
    "key_entry_sizes": key_sizes,
    "complete": True,
}
tmp = Path(str(meta) + ".partial")
tmp.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
PYMETA
mv "$META_FILE.partial" "$META_FILE"
print_meta() {
  cat <<EOF
package=$PKG
versionName=$VERSION_NAME
versionCode=$VERSION_CODE
installer=$INSTALLER
primaryCpuAbi=$PRIMARY_ABI
serial=$SERIAL
remote=$REMOTE_APK
output=$OUT
size=$("$PY" -c "import os,sys;print(os.stat(sys.argv[1]).st_size)" "$OUT")
sha256=$LOCAL_SHA256
md5=$LOCAL_MD5
device_sha256=$DEV_SHA256
signerDN=$SIGNER_DN
signerSHA256=$SIGNER_SHA256
signerSHA1=$SIGNER_SHA1
baseline_used=$BASELINE_USED
baseline_source=$BASELINE_SOURCE
meta=$META_FILE
EOF
}
print_meta
echo "DONE: $OUT"
