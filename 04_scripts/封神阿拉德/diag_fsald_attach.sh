#!/usr/bin/env bash
# 封神阿拉德 诊断附加（一次性）— 任务私有 server + 单次只读 attach + 完整清理。
# 约束：不使用 MuMu 启动器；不 pkill/killall；不改 SELinux；不附加 adbd 或其他进程；
#       不覆盖 fs-x86_64/fs-arm64/fs.log；所有远端资源均在本目录内，清理前校验归属。
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SERIAL="${FSALD_SERIAL:-emulator-5554}"
PKG="${FSALD_PKG:-com.achao.ald.dev}"
PORT="${FSALD_DIAG_PORT:-27190}"
SERVER_LOCAL="$ROOT/01_tools/phantom-frida/x86_64/nxcodec-server-17.16.4-android-x86_64"
EXPECT_SHA="db29a7bce4287f634553f6cb9f7c1d25856ca788423f144a4552a705b6db8f15"
REMOTE_DIR="/data/local/tmp/fsald_diag_20261213"
REMOTE_BIN="$REMOTE_DIR/nxcodec-server-17.16.4-android-x86_64"
REMOTE_LOG="$REMOTE_DIR/server.log"
LOG_DIR="$ROOT/13_scratch/fsald_live_diag"
OBS="$LOG_DIR/fsald_observe.py"
mkdir -p "$LOG_DIR"

SERVER_PID=""
CLEAN_FORWARD=0
CLEAN_DIR=0
su_dev() { adb -s "$SERIAL" shell "su -c '$1'" 2>&1 </dev/null | tr -d '\r'; }

cleanup() {
  set +e
  echo; echo "== cleanup =="
  case "${SERVER_PID:-}" in ''|*[!0-9]*) SERVER_PID="" ;; esac
  if [ -z "${SERVER_PID:-}" ]; then
    LL="$(adb -s "$SERIAL" shell "su -c 'netstat -ltnp 2>/dev/null | grep :$PORT'" 2>/dev/null | tr -d '\r' | head -1)"
    SERVER_PID="$(printf '%s\n' "$LL" | awk -F/ '{print $1}' | awk '{print $NF}' | tail -1)"
  fi
  if [ -n "${SERVER_PID:-}" ]; then
    CMD="$(adb -s "$SERIAL" shell "su -c 'cat /proc/$SERVER_PID/cmdline 2>/dev/null'" 2>/dev/null | tr -d '\r')"
    case "$CMD" in
      *"$REMOTE_DIR"*)
        echo "[cleanup] kill server pid=$SERVER_PID (cmdline 含私目录，归属确认)"
        adb -s "$SERIAL" shell "su -c 'kill $SERVER_PID 2>/dev/null'" >/dev/null 2>&1
        sleep 1
        adb -s "$SERIAL" shell "su -c 'kill -9 $SERVER_PID 2>/dev/null'" >/dev/null 2>&1
        ;;
      *) echo "[cleanup] 跳过 kill：cmdline 不含私目录";;
    esac
  fi
  if [ "${CLEAN_FORWARD:-0}" = 1 ]; then
    adb -s "$SERIAL" forward --remove "tcp:$PORT" >/dev/null 2>&1
    echo "[cleanup] forward removed tcp:$PORT"
  fi
  if [ "${CLEAN_DIR:-0}" = 1 ]; then
    case "$REMOTE_DIR" in
      /data/local/tmp/fsald_diag_20261213)
        adb -s "$SERIAL" shell "su -c 'rm -f $REMOTE_BIN $REMOTE_LOG; rmdir $REMOTE_DIR 2>/dev/null'" >/dev/null 2>&1
        echo "[cleanup] removed $REMOTE_DIR (仅本任务文件)"
        ;;
    esac
  fi
  echo "[cleanup] forward list: $(adb -s "$SERIAL" forward --list 2>/dev/null | tr -d '\r' | tr '\n' ';')"
  echo "[cleanup] 残留进程: $(adb -s "$SERIAL" shell "su -c 'ps -A -o PID,ARGS 2>/dev/null | grep nxcodec | grep -v grep'" 2>/dev/null | tr -d '\r' | tr '\n' ';')"
  echo "[cleanup] 目录存在性: $(adb -s "$SERIAL" shell "su -c 'ls -d $REMOTE_DIR 2>/dev/null'" 2>/dev/null | tr -d '\r')"
}
trap cleanup EXIT

echo "== 0. 预检 =="
[ -f "$SERVER_LOCAL" ] || { echo "缺 server: $SERVER_LOCAL"; exit 1; }
[ -f "$OBS" ] || { echo "缺 observer: $OBS"; exit 1; }
LOCAL_SHA="$(sha256sum "$SERVER_LOCAL" | awk '{print $1}')"
[ "$LOCAL_SHA" = "$EXPECT_SHA" ] || { echo "server sha256 不符: $LOCAL_SHA"; exit 1; }
echo "[ok] server sha256=$LOCAL_SHA"
adb -s "$SERIAL" get-state >/dev/null 2>&1 || { echo "设备不在线"; exit 1; }
echo "[ok] 设备 $SERIAL online; getenforce=$(su_dev getenforce)"
echo "[ok] 端口占用检查(device): $(su_dev "netstat -ltn 2>/dev/null | grep -E :$PORT" | head -1 || true)"
echo "[ok] forward 现状: $(adb -s "$SERIAL" forward --list 2>/dev/null | tr -d '\r' | tr '\n' ';')"
if su_dev "ls -d $REMOTE_DIR 2>/dev/null" | grep -q fsald_diag; then
  echo "[abort] 私目录已存在，拒绝复用: $REMOTE_DIR"; exit 1
fi
su_dev "mkdir -p $REMOTE_DIR" >/dev/null
CLEAN_DIR=1
echo "[ok] 已建私目录 $REMOTE_DIR"

echo; echo "== 1. 推送 server（仅本任务私有路径）=="
adb -s "$SERIAL" push "$(cygpath -m "$SERVER_LOCAL")" "$REMOTE_BIN" 2>&1 | tail -1
su_dev "chmod 755 $REMOTE_BIN"
DEV_SHA="$(su_dev "sha256sum $REMOTE_BIN 2>/dev/null" | awk '{print $1}')"
echo "[check] 设备侧 sha256=$DEV_SHA"
[ "$DEV_SHA" = "$EXPECT_SHA" ] || { echo "设备侧 sha256 不符，中止"; exit 1; }

echo; echo "== 2. 启动 server（127.0.0.1:${PORT}，不使用 pkill）=="
timeout 20 adb -s "$SERIAL" shell "su -c 'nohup $REMOTE_BIN -P -D -l 127.0.0.1:$PORT </dev/null >$REMOTE_LOG 2>&1 &'" </dev/null >/dev/null 2>&1 || true
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
  if su_dev "netstat -ltn 2>/dev/null | grep -E :$PORT" | grep -q "$PORT"; then break; fi
  sleep 1
done
LISTEN="$(su_dev "netstat -ltnp 2>/dev/null | grep -E :$PORT" | head -1)"
echo "[check] listen: ${LISTEN:-NONE}"
[ -n "$LISTEN" ] || { echo "server 未监听，按失败处理"; exit 1; }
# toybox ps -A 只显示 15 字符进程名，改用监听行里的 pid/name 取 PID
SERVER_PID="$(printf '%s\n' "$LISTEN" | awk -F/ '{print $1}' | awk '{print $NF}' | tail -1)"
echo "[check] server pid=${SERVER_PID:-NONE}"
[ -n "$SERVER_PID" ] || { echo "找不到 server pid"; exit 1; }
CMDLINE="$(adb -s "$SERIAL" shell "su -c 'cat /proc/$SERVER_PID/cmdline 2>/dev/null'" 2>/dev/null | tr -d '\r')"
echo "[check] /proc/$SERVER_PID/cmdline=$CMDLINE"
case "$CMDLINE" in *"$REMOTE_DIR"*) echo "[ok] 归属确认";; *) echo "cmdline 不含私目录，中止"; exit 1;; esac

echo; echo "== 3. 转发（仅 127.0.0.1 环回）=="
adb -s "$SERIAL" forward "tcp:$PORT" "tcp:$PORT" >/dev/null
CLEAN_FORWARD=1
echo "[check] forward: $(adb -s "$SERIAL" forward --list | tr -d '\r' | tr '\n' ';')"

echo; echo "== 4. 客户端握手 =="
set +e
frida-ps -H "127.0.0.1:$PORT" 2>&1 | head -5
HS_RC=${PIPESTATUS[0]}
set -e
echo "[check] handshake rc=$HS_RC"

echo; echo "== 5. 目标进程复核 =="
GAME_PID="$(adb -s "$SERIAL" shell pidof "$PKG" 2>/dev/null | tr -d '\r')"
echo "[check] pidof=$GAME_PID"
[ -n "$GAME_PID" ] || { echo "目标未运行"; exit 1; }
GCMD="$(adb -s "$SERIAL" shell "su -c 'cat /proc/$GAME_PID/cmdline 2>/dev/null'" 2>/dev/null | tr -d '\r')"
echo "[check] /proc/$GAME_PID/cmdline=$GCMD"
case "$GCMD" in *"$PKG"*) echo "[ok] 目标 cmdline 含包名";; *) echo "cmdline 与包名不符，中止"; exit 1;; esac

echo; echo "== 6. 单次只读 attach =="
PYBIN="python3"
[ -x /d/Python313/python.exe ] && PYBIN=/d/Python313/python.exe
set +e
"$PYBIN" "$(cygpath -w "$OBS")" "$PORT" "$GAME_PID" 2>&1 | tail -5
OBS_RC=${PIPESTATUS[0]}
set -e
echo "[check] observer rc=$OBS_RC"

echo; echo "== 7. 游戏存活复核 =="
echo "[check] pidof after=$(adb -s "$SERIAL" shell pidof "$PKG" 2>/dev/null | tr -d '\r')"
echo "== DONE =="
