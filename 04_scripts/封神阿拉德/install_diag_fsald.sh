#!/usr/bin/env bash
# 封神阿拉德 诊断包私有安装入口（无备份；仅 emulator-5554 / com.achao.ald.dev）。
# 用户 2026-12-13 明确授权卸载重装且不做任何数据备份；不调用含 .nxreserve 搬运的公共安装器。
# 模式：默认无授权=只跑门禁退出 10；FSALD_INSTALL_AUTHORIZED=1=按设备真实状态执行。
# mock: FSALD_MOCK=1 + FSALD_MOCK_STATE=absent|target|original|other（不访问设备）。
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
source "$ROOT/04_scripts/_common/env.sh"

if [ -n "${FSALD_SERIAL:-}" ] && [ "${FSALD_SERIAL}" != "emulator-5554" ]; then
  echo "[FAIL] FSALD_SERIAL=${FSALD_SERIAL} 与硬锁 emulator-5554 冲突" >&2; exit 2
fi
if [ -n "${ANDROID_SERIAL:-}" ] && [ "${ANDROID_SERIAL}" != "emulator-5554" ]; then
  echo "[FAIL] ANDROID_SERIAL=${ANDROID_SERIAL} 与硬锁 emulator-5554 冲突" >&2; exit 2
fi
SERIAL="emulator-5554"
PKG="com.achao.ald.dev"

APK="$ROOT/08_output/封神阿拉德/fsald_diag_20261213_fix1.apk"
ORIG_APK="$ROOT/02_apks/封神阿拉德/封神阿拉德_1.0_device_original.apk"
LOG="${FSALD_LOG:-$ROOT/13_scratch/fsald_live_diag/install_once.log}"

EXPECT_APK_SHA="0a8e713cd704cc86fdea93f8fe315d8b7bab9aec2e876652b0ef9be3fd0431d1"
KNOWN_OLD_DIAG_SHA="ce02e204772abb2ff03a0b9f7bc65d96fe7c2699e157598325c18fbec3328f95"
EXPECT_APK_SIZE=1549582618
EXPECT_ORIG_SHA="5ee8dba11f39e8ebeea773e012fa5f291290c1a88048fc6c4fb88871c9b811e1"
EXPECT_CERT="83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d"

MOCK="${FSALD_MOCK:-0}"
MOCK_STATE="${FSALD_MOCK_STATE:-target}"
MOCK_AVAIL_KB="${FSALD_MOCK_AVAIL_KB:-999999999}"
MOCK_INSTALLED_SHA="${FSALD_MOCK_INSTALLED_SHA:-}"
REAL_LOG="$ROOT/13_scratch/fsald_live_diag/install_once.log"
if [ "$MOCK" = 1 ]; then
  # mock 永不写真实日志：未指定或显式指向真实路径时，强制隔离到临时文件
  if [ -z "${FSALD_LOG:-}" ] || [ "${FSALD_LOG}" = "$REAL_LOG" ]; then
    LOG="$(mktemp "${TMPDIR:-/tmp}/fsald_mock_XXXXXX.log")"
    echo "[gate] mock 日志已隔离: $LOG"
  else
    echo "[gate] mock 使用自定义日志: $LOG"
  fi
fi

gate() { echo "[gate] $*"; }
die() { echo "[FAIL] $*" >&2; exit 1; }
logln() { echo "$*" | tee -a "$LOG" >/dev/null; }

dev_pkg_present() {
  if [ "$MOCK" = 1 ]; then [ "$MOCK_STATE" != "absent" ]; return $?; fi
  adb -s "$SERIAL" shell pm list packages "$PKG" 2>/dev/null | tr -d '\r' | grep -qx "package:$PKG"
}
dev_installed_sha() {
  if [ "$MOCK" = 1 ]; then
    case "$MOCK_STATE" in
      target) echo "$EXPECT_APK_SHA" ;;
      olddiag) echo "$KNOWN_OLD_DIAG_SHA" ;;
      original) echo "$EXPECT_ORIG_SHA" ;;
      other) echo "$MOCK_INSTALLED_SHA" ;;
      absent) echo "" ;;
    esac
    return 0
  fi
  local path
  path="$(adb -s "$SERIAL" shell pm path "$PKG" 2>/dev/null | tr -d '\r' | sed -n 's/^package://p' | head -1)"
  [ -n "$path" ] || { echo ""; return 0; }
  adb -s "$SERIAL" shell "su -c 'sha256sum $path'" 2>/dev/null | tr -d '\r' | awk '{print $1}' | head -1
}
dev_avail_kb() {
  if [ "$MOCK" = 1 ]; then echo "$MOCK_AVAIL_KB"; return 0; fi
  adb -s "$SERIAL" shell df -k /data 2>/dev/null | tr -d '\r' | awk 'NR==2{print $4}' | head -1
}
do_install() { if [ "$MOCK" = 1 ]; then echo "[mock] adb install $APK"; else adb -s "$SERIAL" install "$APK"; fi }
do_install_r() { if [ "$MOCK" = 1 ]; then echo "[mock] adb install -r $APK"; else adb -s "$SERIAL" install -r "$APK"; fi }

[ -f "$APK" ] || die "缺诊断 APK: $APK"
[ -f "$ORIG_APK" ] || die "缺原包: $ORIG_APK"
APK_SIZE="$(stat -c %s "$APK")"
[ "$APK_SIZE" = "$EXPECT_APK_SIZE" ] || die "诊断 APK 大小不符: $APK_SIZE != $EXPECT_APK_SIZE"
if [ "$MOCK" = 1 ] && [ "${FSALD_MOCK_FAST:-0}" = 1 ]; then
  gate "mock-fast：跳过本地大文件哈希（仅状态机测试）"
else
  APK_SHA="$(sha256sum "$APK" | awk '{print $1}')"
  ORIG_SHA="$(sha256sum "$ORIG_APK" | awk '{print $1}')"
  [ "$APK_SHA" = "$EXPECT_APK_SHA" ] || die "诊断 APK sha256 不符: $APK_SHA"
  [ "$ORIG_SHA" = "$EXPECT_ORIG_SHA" ] || die "原包 sha256 不符: $ORIG_SHA"
fi

CERT="$("$NIXIANG_APKSIGNER" verify --print-certs "$APK" | sed -n 's/^Signer #1 certificate SHA-256 digest: //p')"
[ "$CERT" = "$EXPECT_CERT" ] || die "签名证书不符: $CERT"
BADGING="$("$NIXIANG_BUILD_TOOLS/aapt2" dump badging "$APK" 2>/dev/null | head -2)"
printf '%s\n' "$BADGING" | grep -q "package: name='$PKG'" || die "包名不符"
printf '%s\n' "$BADGING" | grep -q "versionName='1.0'" || die "versionName 不符"
printf '%s\n' "$BADGING" | grep -q "versionCode='1'" || die "versionCode 不符"
ABIS="$(python3 - "$APK" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
print(','.join(sorted({n.split('/')[1] for n in z.namelist() if n.startswith('lib/') and n.endswith('.so')})))
PY
)"
[ "$ABIS" = "armeabi-v7a" ] || die "ABI 非纯 v7a: $ABIS"
STARRY="$(python3 - "$APK" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
print(','.join(n for n in z.namelist() if n.endswith(('/libstarry_magic.so','/libwbmod.so','/libwbtext.so'))))
PY
)"
[ -z "$STARRY" ] || die "诊断包不应携带星光 so: $STARRY"
gate "L1 通过：size/sha/签名/包名/版本/ABI/无星光 so"

if [ "$MOCK" != 1 ]; then
  adb -s "$SERIAL" get-state >/dev/null 2>&1 || die "设备 $SERIAL 不在线"
fi

AVAIL_KB="$(dev_avail_kb)"
[ -n "$AVAIL_KB" ] || die "无法读取 /data 可用空间"
AVAIL_B=$(( AVAIL_KB * 1024 ))
NEED_B=$(( EXPECT_APK_SIZE * 2 + 268435456 ))
gate "容量：可用 $AVAIL_B B / 需求 $NEED_B B（=APK×2 + 256MiB 余量）"
if [ "$AVAIL_B" -lt "$NEED_B" ]; then
  die "空间不足，拒绝卸载/安装（不把卸载后释放当既有可用空间）"
fi

mkdir -p "$(dirname "$LOG")"
logln "RUN serial=$SERIAL pkg=$PKG target_sha=$EXPECT_APK_SHA ts=$(date +%Y-%m-%dT%H:%M:%S)"
HAS_UNINSTALL_RECORD=0
UNCLOSED_BEGIN=0
if [ -f "$LOG" ]; then
  BEGINS=$(grep -c "ACTION uninstall begin .*serial=$SERIAL pkg=$PKG target_sha=$EXPECT_APK_SHA" "$LOG" 2>/dev/null || true)
  DONES=$(grep -c "UNINSTALLED .*serial=$SERIAL pkg=$PKG target_sha=$EXPECT_APK_SHA" "$LOG" 2>/dev/null || true)
  BEGINS="${BEGINS:-0}"; DONES="${DONES:-0}"
  [ "$DONES" -gt 0 ] && HAS_UNINSTALL_RECORD=1
  [ "$BEGINS" -gt "$DONES" ] && UNCLOSED_BEGIN=1
  gate "历史配对：begin=$BEGINS uninstalled=$DONES"
fi
gate "历史卸载记录=$HAS_UNINSTALL_RECORD 未闭合begin=$UNCLOSED_BEGIN (仅历史, 不永久阻断)"

AUTH="${FSALD_INSTALL_AUTHORIZED:-0}"
if [ "$AUTH" != "1" ]; then
  gate "未授权（FSALD_INSTALL_AUTHORIZED!=1）：只跑门禁，不卸载不安装"
  exit 10
fi

if ! dev_pkg_present; then
  die "设备无包：本轮仅允许已知旧诊断受限升级，不启用原版初装分支"
fi

CUR_SHA="$(dev_installed_sha)"
gate "设备已安装包 sha=$CUR_SHA"
if [ "$CUR_SHA" = "$EXPECT_APK_SHA" ]; then
  logln "IDEMPOTENT $PKG sha=$EXPECT_APK_SHA ts=$(date +%Y-%m-%dT%H:%M:%S)"
  gate "已与目标包完全匹配：幂等成功，不重复安装"
  exit 0
fi
if [ "$CUR_SHA" = "$KNOWN_OLD_DIAG_SHA" ]; then
  gate "已知旧诊断包：受限覆盖升级（adb install -r，不卸载）"
  logln "UPGRADE from=$KNOWN_OLD_DIAG_SHA to=$EXPECT_APK_SHA serial=$SERIAL pkg=$PKG ts=$(date +%Y-%m-%dT%H:%M:%S)"
  OUT="$(do_install_r)"
  echo "$OUT" | tee -a "$LOG"
  echo "$OUT" | grep -q "Success" || [ "$MOCK" = 1 ] || die "覆盖升级失败"
  if [ "$MOCK" != 1 ]; then
    NEW_SHA="$(dev_installed_sha)"
    [ "$NEW_SHA" = "$EXPECT_APK_SHA" ] || die "升级后设备包 sha 不符: $NEW_SHA"
  fi
  logln "UPGRADED $PKG sha=$EXPECT_APK_SHA ts=$(date +%Y-%m-%dT%H:%M:%S)"
  gate "覆盖升级完成（未卸载）"
  exit 0
fi
if [ "$CUR_SHA" = "$EXPECT_ORIG_SHA" ]; then
  die "设备为原版：本轮不启用卸载/初装分支（仅已知旧诊断受限升级）"
fi
die "未知包 (sha=${CUR_SHA})：停止，禁止覆盖/卸载"
