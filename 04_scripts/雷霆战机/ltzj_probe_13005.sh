#!/usr/bin/env bash
# 雷霆战机 1.30.5 · 存活探针（单变量）
#
# 每个模式只改一处，冷启观察 ACE 是否放行：
#   baseline  仅重签（对照）
#   asset     只 ADD 一个 assets 小文件
#   manifest  只 ADD 一条权限 + 一个空 service 声明（需 patch_ltzj_13005_manifest.py）
#
# 判据：冷启 90s 内主进程不换 pid、无 has died、无 Fatal signal 7/11 ⇒ SURVIVE
# 用法：
#   bash 04_scripts/雷霆战机/ltzj_probe_13005.sh asset            # 只出包
#   bash 04_scripts/雷霆战机/ltzj_probe_13005.sh asset --install   # 出包+装机+观测
#   INSTALL_APK=/path/x.apk bash 04_scripts/雷霆战机/ltzj_probe_13005.sh install   # 直接装已有包并观测
set -euo pipefail

NIXIANG="${NIXIANG:-/Users/aliang/Documents/nixiang}"
GAME="雷霆战机"
PKG="com.a5game.ltzj.jj"
BASE="${BASE:-$NIXIANG/02_apks/$GAME/ltzj_1.30.5_official.apk}"
OUT="$NIXIANG/08_output/$GAME/1.30.5_probe"
KS="$NIXIANG/01_tools/starry_release.jks"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
MODE="${1:-${MODE:-asset}}"
INSTALL=0
if [[ "${2:-}" == "--install" ]]; then INSTALL=1; fi
if [[ "${INSTALL_ONLY:-0}" == "1" ]]; then INSTALL=1; fi

export JAVA_HOME="${JAVA_HOME:-$(/usr/libexec/java_home -v 17 2>/dev/null || true)}"
export PATH="${JAVA_HOME:+$JAVA_HOME/bin:}$PATH"

BT=""
for v in 36.0.0 35.0.0 34.0.0; do
  if [[ -x "$HOME/Library/Android/sdk/build-tools/$v/apksigner" ]]; then BT="$HOME/Library/Android/sdk/build-tools/$v"; break; fi
done
mkdir -p "$OUT"

observe() {
  local apk="$1"
  echo "[6] 安装（先卸载：签名不同）"
  adb shell am force-stop "$PKG" || true
  adb shell pm uninstall "$PKG" || true
  adb push "$apk" /data/local/tmp/ltzj_probe.apk >/dev/null
  # ColorOS：普通 shell 的 pm install 会被 OEM 安装器拦截等人工确认；必须走 su 静默装
  if ! adb shell su -c "pm install -r -d --user 0 /data/local/tmp/ltzj_probe.apk"; then
    echo "WARN: su install failed, fallback plain pm install"
    adb shell pm install -r -d /data/local/tmp/ltzj_probe.apk
  fi
  adb shell appops set "$PKG" SYSTEM_ALERT_WINDOW allow || true
  adb shell rm -f /data/local/tmp/ltzj_probe.apk

  echo "[7] 冷启 + 90s 观测"
  adb logcat -c || true
  adb shell monkey -p "$PKG" -c android.intent.category.LAUNCHER 1 >/dev/null 2>&1 || true
  local LOG="$OUT/probe-${MODE}-$(date +%Y%m%d_%H%M%S).log"
  local FIRST="" VERDICT="UNKNOWN" i=0 PID COCOS
  while [[ $i -lt 18 ]]; do
    i=$((i+1))
    sleep 5
    PID="$(adb shell pidof "$PKG" 2>/dev/null | tr -d '\r')"
    COCOS=0
    if [[ -n "$PID" ]]; then
      COCOS="$(adb shell "grep -c libcocos /proc/$PID/maps 2>/dev/null" | tr -d '\r' | head -1)"
      if [[ -z "$COCOS" ]]; then COCOS=0; fi
    fi
    echo "t=$((i*5))s pid=${PID:-none} cocos=$COCOS" | tee -a "$LOG"
    if [[ -z "$FIRST" && -n "$PID" ]]; then FIRST="$PID"; fi
    if [[ -n "$FIRST" && -z "$PID" ]]; then VERDICT="DEAD"; break; fi
  done
  adb logcat -d -v time 2>/dev/null | grep -E "Fatal signal|has died|SIGBUS|SIGSEGV" | tail -10 | tee -a "$LOG" || true
  if [[ "$VERDICT" == "UNKNOWN" ]]; then VERDICT="SURVIVE_90s"; fi
  echo "RESULT=$VERDICT mode=$MODE first_pid=${FIRST:-none} log=$LOG"
}

if [[ -n "${INSTALL_APK:-}" ]]; then
  [[ -f "$INSTALL_APK" ]] || { echo "ERROR: INSTALL_APK missing" >&2; exit 1; }
  observe "$INSTALL_APK"
  exit 0
fi

[[ -n "$BT" ]] || { echo "ERROR: apksigner not found" >&2; exit 1; }
[[ -f "$BASE" ]] || { echo "ERROR: missing base $BASE" >&2; exit 1; }
[[ -f "$KS" ]] || { echo "ERROR: missing keystore $KS" >&2; exit 1; }

WORK="$(mktemp -d /tmp/ltzj_probe.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
APK="$WORK/probe.apk"
echo "[0] copy base"
cp "$BASE" "$APK"

case "$MODE" in
  baseline) : ;;
  asset)
    echo "[1] ADD assets/zz_probe_13005.txt"
    mkdir -p "$WORK/add/assets"
    printf 'starry probe %s\n' "$(date -u +%Y%m%dT%H%M%SZ)" > "$WORK/add/assets/zz_probe_13005.txt"
    ( cd "$WORK/add" && zip -X -0 -q "$APK" assets/zz_probe_13005.txt )
    ;;
  manifest)
    PATCHER="${MANIFEST_PATCHER:-$NIXIANG/04_scripts/$GAME/patch_ltzj_13005_manifest.py}"
    [[ -f "$PATCHER" ]] || { echo "ERROR: missing manifest patcher $PATCHER" >&2; exit 1; }
    echo "[1] patch AndroidManifest.xml（只加 MenuService + 2 条权限）"
    unzip -o -q -p "$BASE" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
    python3 "$PATCHER" "$WORK/AndroidManifest.xml" "$WORK/AndroidManifest.xml.new"
    mv "$WORK/AndroidManifest.xml.new" "$WORK/AndroidManifest.xml"
    ( cd "$WORK" && zip -X -0 -q "$APK" AndroidManifest.xml )
    ;;
  *) echo "ERROR: unknown mode $MODE" >&2; exit 1 ;;
esac

echo "[2] 结构自检"
python3 - "$BASE" "$APK" "$MODE" <<'PY'
import sys, zipfile
base, new, mode = sys.argv[1], sys.argv[2], sys.argv[3]
b = zipfile.ZipFile(base); n = zipfile.ZipFile(new)
bn, nn = b.namelist(), n.namelist()
bset, nset = set(bn), set(nn)
added = [x for x in nn if x not in bset]
removed = [x for x in bn if x not in nset]
changed = []
for x in bn:
    if x in nset:
        a, c = b.getinfo(x), n.getinfo(x)
        if (a.file_size, a.compress_size, a.CRC) != (c.file_size, c.compress_size, c.CRC):
            changed.append(x)
print("entries base=%d new=%d added=%s removed=%s changed=%d" % (len(bn), len(nn), added, removed, len(changed)))
if removed:
    print("FAIL: entries removed"); sys.exit(2)
if mode == "asset" and set(added) != {"assets/zz_probe_13005.txt"}:
    print("FAIL: unexpected added entries"); sys.exit(2)
if mode in ("baseline", "asset") and changed:
    print("FAIL: existing entries changed: %s" % changed[:5]); sys.exit(2)
if mode == "manifest" and changed != ["AndroidManifest.xml"]:
    print("FAIL: manifest mode must only change AndroidManifest.xml: %s" % changed[:5]); sys.exit(2)
print("OK")
PY

echo "[3] sign (apksigner)"
SIGNED="$OUT/ltzj_13005_probe-$MODE-releaseSigned.apk"
rm -f "$SIGNED" "$SIGNED.idsig"
"$BT/apksigner" sign --ks "$KS" --ks-key-alias "$KS_ALIAS" \
  --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" --out "$SIGNED" "$APK"
"$BT/apksigner" verify --print-certs "$SIGNED" | head -3

echo "[4] sign 后复核"
python3 - "$APK" "$SIGNED" <<'PY'
import sys, zipfile
a, b = zipfile.ZipFile(sys.argv[1]), zipfile.ZipFile(sys.argv[2])
an, bn = a.namelist(), b.namelist()
aset, bset = set(an), set(bn)
changed = [x for x in an if x in bset and (a.getinfo(x).CRC, a.getinfo(x).file_size) != (b.getinfo(x).CRC, b.getinfo(x).file_size)]
print("entries %d -> %d; changed=%s; added=%s" % (len(an), len(bn), changed, [x for x in bn if x not in aset]))
PY

echo "[5] 产物: $SIGNED"
if [[ "$INSTALL" != "1" ]]; then
  echo "[5] 未安装（加 --install 或 INSTALL_ONLY=1）"
  exit 0
fi
observe "$SIGNED"
