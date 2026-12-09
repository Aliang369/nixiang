#!/usr/bin/env bash
# script-policy: {"purpose":"斗破苍穹去卡密包的装机后运行时预检（L2 机器关）：冷启一次，判「门禁没再拉起 / 游戏进程起得来 / 没崩」","inputs":"设备 emulator-5554 上已装的 com.djcqo.my","outputs":"终端 PASS/FAIL + 日志切片（不落盘）","boundary":"只读 logcat / dumpsys / ps；不点按、不截图、不猜坐标；不改设备文件","prior_art":"04_scripts/_common/post_install_precheck.sh（星光菜单形态专用，标记项 menu_load/menu_shown/auth 不适用于本包）","difference":"本包没有星光菜单层，门禁是 Lark 插件；判据换成「激活页/激活请求/插件进程不得出现」+「Unity 必须起来」","evidence":"10_docs/斗破苍穹/去卡密实现_20261209.md"}
# ================================================================
#  斗破苍穹：巅峰对决 — 去卡密包运行时预检
#
#  判据（全过才 PASS）:
#    1) 进程活着，logcat 无 FATAL EXCEPTION / ANR in com.djcqo.my
#    2) Unity/IL2CPP 起来了（I/Unity 或 IL2CPP JNI_OnLoad）
#    3) 门禁没再拉起：无「显示激活码界面」、无 /feature/register/verify 请求、
#       无 PluginProxyActivity 顶层、无 :lark_plugin0 进程
#
#  用法:
#    bash 04_scripts/斗破苍穹/dpcq_postcheck.sh [--serial emulator-5554] [--wait 45] [--no-launch]
#  退出码: 0=PASS  1=FAIL
# ================================================================
set -u   # 不开 pipefail：本脚本大量用 `echo "$LOG" | grep -q` 做判据，pipefail 下 grep -q 提前退出会让 echo 吃 SIGPIPE(141) ⇒ 命中反被判假

SERIAL="emulator-5554"
WAIT=45
LAUNCH=1
while [ $# -gt 0 ]; do
  case "$1" in
    --serial) SERIAL="$2"; shift 2 ;;
    --wait)   WAIT="$2"; shift 2 ;;
    --no-launch) LAUNCH=0; shift ;;
    *) echo "用法: $0 [--serial S] [--wait N] [--no-launch]" >&2; exit 2 ;;
  esac
done

PKG="com.djcqo.my"
LAUNCHER="$PKG/com.supersdk.application.MySplashActivity"
FAIL=0
say() { echo "[postcheck] $*"; }
bad() { echo "[postcheck] ✗ $*"; FAIL=1; }

if [ "$LAUNCH" = "1" ]; then
  say "冷启 ${LAUNCHER}（先 force-stop + 清 logcat）"
  adb -s "$SERIAL" shell am force-stop "$PKG" >/dev/null 2>&1
  adb -s "$SERIAL" logcat -c >/dev/null 2>&1
  adb -s "$SERIAL" shell am start -n "$LAUNCHER" >/dev/null 2>&1 || { bad "am start 失败"; exit 1; }
  say "等待 ${WAIT}s（Unity 初始化 + SDK 登录页）"
  sleep "$WAIT"
fi

LOG="$(adb -s "$SERIAL" logcat -d -v time 2>/dev/null)"
TOP="$(adb -s "$SERIAL" shell dumpsys activity activities 2>/dev/null | tr -d '\r' | grep -m1 'topResumedActivity')"
PS="$(adb -s "$SERIAL" shell ps -A 2>/dev/null | tr -d '\r')"

echo "$LOG" | grep -q 'FATAL EXCEPTION' && bad "logcat 出现 FATAL EXCEPTION"
echo "$LOG" | grep -q "ANR in $PKG" && bad "logcat 出现 ANR in $PKG"

echo "$PS" | grep -q "$PKG" || bad "进程 $PKG 不在"
if echo "$PS" | grep -q "$PKG:lark_plugin0"; then bad "Lark 插件进程仍在（:lark_plugin0）"; else say "✓ 无 :lark_plugin0 插件进程"; fi

if echo "$LOG" | grep -qE 'I/Unity|IL2CPP.*JNI_OnLoad'; then
  say "✓ Unity/IL2CPP 已启动"
else
  bad "未见 Unity/IL2CPP 启动迹象（I/Unity 或 JNI_OnLoad）"
fi

if echo "$LOG" | grep -q '显示激活码界面'; then bad "出现「显示激活码界面」"; else say "✓ 未出现激活码界面"; fi
if echo "$LOG" | grep -q '/feature/register/verify'; then bad "仍在请求 /feature/register/verify"; else say "✓ 无 /feature/register/verify 请求"; fi
if echo "$TOP" | grep -q 'PluginProxyActivity'; then bad "顶层仍是 Lark 插件容器：$TOP"; else say "✓ 顶层不是 PluginProxyActivity"; fi

say "顶层 Activity: $(echo "$TOP" | sed 's/.*topResumedActivity=//')"
if [ "$FAIL" = "0" ]; then
  echo "[postcheck] PASS_TO_HUMAN：机器层全过，请用户上手实测（登录 → 进游戏 → 试修改功能）"
  exit 0
fi
echo "[postcheck] FAIL：见上方 ✗ 项"
exit 1
