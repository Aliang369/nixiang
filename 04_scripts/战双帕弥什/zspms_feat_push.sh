#!/usr/bin/env bash
# ================================================================
#  zspms_feat_push.sh — 把功能 so 推到设备并让 agent 装载（全程不重装 APK）
#
#  用法:
#    bash 04_scripts/战双帕弥什/zspms_feat_push.sh v3            # 推 v3 并 load
#    bash 04_scripts/战双帕弥什/zspms_feat_push.sh path/to/x.so
#    bash 04_scripts/战双帕弥什/zspms_feat_push.sh v3 --mode force:TryDie
#    bash 04_scripts/战双帕弥什/zspms_feat_push.sh v3 --imm 1 --kill 0 --energy 1
#    bash 04_scripts/战双帕弥什/zspms_feat_push.sh --unload      # 只写卸载标记（换版本前）
#    bash 04_scripts/战双帕弥什/zspms_feat_push.sh v3 --no-load  # 只就位不发命令
#
#  做的事（按序）:
#    1) adb push 到 /data/local/tmp -> su cp 到 <pkg>/code_cache/starry/zspms_feat_vN.so
#       并 chown 给 app、chmod 644（否则 dlopen 打不开该文件）
#    2) 写 files/zspms/feat_unload 标记，等旧实例自毁钩子退出（--no-unload 可跳过）
#    3) 按参数写开关 files/zspms/{imm_on,kill_on,energy_on,feat_mode}
#    4) 通过 zspms_channel.py 发 load <绝对路径>，回读 out.txt 里的 # entry rc=
#
#  边界: 只写 app 私有目录与外部 files/zspms；不 force-stop、不启停游戏、不碰 APK。
#  bash 3.2 兼容
# ================================================================
# script-policy: {"purpose":"热装载功能 so 到运行中的战双进程","inputs":"zspms_feat_vN.so","outputs":"设备 code_cache 上的 so + out.txt","boundary":"只写 app 私有目录与 files/zspms 开关","evidence":"agent 命令协议 load <path> -> dlopen + dlsym(zspms_patch_entry)"}
set -uo pipefail
# Git Bash 会把 /data/... 这种设备路径改写成 C:/Program Files/Git/data/...（实测 push 直接失败）
export MSYS_NO_PATHCONV=1

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
[ -n "${NIXIANG_ROOT:-}" ] && ROOT="$NIXIANG_ROOT"

STAGE="$ROOT/13_scratch/zspms_menu_stage/feat"
CHANNEL="$HERE/zspms_channel.py"
SERIAL="${ZSPMS_SERIAL:-emulator-5554}"
PKG="${ZSPMS_PKG:-com.kurogame.haru.hero}"
CCDIR="/data/data/$PKG/code_cache/starry"
EXTDIR="/storage/emulated/0/Android/data/$PKG/files/zspms"

ARG=""
MODE=""
IMM=""
KILL=""
ENERGY=""
DO_LOAD=1
DO_UNLOAD=1
WAIT=4

die() { echo "✗ FAIL  $*" >&2; exit 1; }

while [ $# -gt 0 ]; do
  case "$1" in
    --mode)   MODE="${2:-}"; shift 2 ;;
    --imm)    IMM="${2:-}"; shift 2 ;;
    --kill)   KILL="${2:-}"; shift 2 ;;
    --energy) ENERGY="${2:-}"; shift 2 ;;
    --wait)   WAIT="${2:-4}"; shift 2 ;;
    --serial) SERIAL="${2:-}"; shift 2 ;;
    --pkg)    PKG="${2:-}"; CCDIR="/data/data/$PKG/code_cache/starry"; EXTDIR="/storage/emulated/0/Android/data/$PKG/files/zspms"; shift 2 ;;
    --no-load) DO_LOAD=0; shift ;;
    --no-unload) DO_UNLOAD=0; shift ;;
    --unload) DO_LOAD=0; shift ;;
    -h|--help) sed -n '2,24p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    -*) die "未知参数: $1" ;;
    *)  ARG="$1"; shift ;;
  esac
done

adbs() { adb -s "$SERIAL" "$@"; }
# Git Bash 的 /e/... 路径 Windows 版 adb 不认，必须转成 E:/...
to_win() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s' "$1"; fi; }
su_sh() { adbs shell "su -c '$1'"; }

set_flag() {
  local name="$1" val="$2"
  # 目录 777 / 文件 666：净底座的开关镜像（进程内以 app uid 写）必须能覆盖这几个文件，
  # 否则 root 建的 644 文件会让底座 tick 写失败（第六轮实测：底座 tick 静默不落盘）
  su_sh "mkdir -p $EXTDIR; chmod 777 $EXTDIR; echo $val > $EXTDIR/$name; chmod 666 $EXTDIR/$name" >/dev/null 2>&1
  echo "  开关 $name=$val"
}

# 卸钩标记：只在显式 --unload 时写，且内容带版本判据。
#   2026-12-02 实测两件事：
#     ① 裸标记（无内容）会在装载后十几秒误触发，把刚装好的钩全卸掉 ⇒ 现在内容为准；
#     ② unload 走 DobbyDestroy，houdini 的转译缓存仍指向已释放跳板，卸钩后数秒内
#        一旦被钩方法被调用就崩（fault 0xdead1007 @libhoudini）⇒ 换版本一律重启游戏。
if [ "$DO_UNLOAD" = "1" ] && [ "$DO_LOAD" = "0" ]; then
  su_sh "mkdir -p $EXTDIR; chmod 777 $EXTDIR; printf unload > $EXTDIR/feat_unload; chmod 666 $EXTDIR/feat_unload" >/dev/null 2>&1
  echo "== 已写 feat_unload(unload) 标记 =="
  sleep 3
  su_sh "rm -f $EXTDIR/feat_unload" >/dev/null 2>&1
fi
if [ "$DO_LOAD" = "1" ]; then
  echo "  提示: 若本进程已装过旧版本 so，请先重启游戏（unload 在 houdini 上不安全，脚本不自动卸）"
fi

if [ -n "$MODE" ];   then set_flag feat_mode "$MODE"; fi
if [ -n "$IMM" ];    then set_flag imm_on "$IMM"; fi
if [ -n "$KILL" ];   then set_flag kill_on "$KILL"; fi
if [ -n "$ENERGY" ]; then set_flag energy_on "$ENERGY"; fi

if [ -z "$ARG" ]; then
  echo "✓ 只做卸载/开关，未装载"
  exit 0
fi

SO="$ARG"
case "$ARG" in
  v[0-9]*) SO="$STAGE/zspms_feat_$ARG.so" ;;
esac
[ -f "$SO" ] || SO="$STAGE/$ARG"
[ -f "$SO" ] || die "找不到 so: ${ARG}（先跑 zspms_feat_build.sh）"

BASE="$(basename "$SO")"
REMOTE="$CCDIR/$BASE"
TMP="/data/local/tmp/$BASE"
SZB="$(wc -c < "$SO" | tr -d ' ')"

echo "== 推送 $BASE (${SZB} B) =="
adbs push "$(to_win "$SO")" "$TMP" >/dev/null || die "adb push 失败（${SO}）"
su_sh "mkdir -p $CCDIR; cp -f $TMP $REMOTE; chown \$(stat -c %u:%g $CCDIR) $REMOTE; chmod 644 $REMOTE; rm -f $TMP" >/dev/null 2>&1

REMOTE_SZ="$(su_sh "stat -c %s $REMOTE" 2>/dev/null | tr -d '\r\n ')"
[ "$REMOTE_SZ" = "$SZB" ] || die "设备侧尺寸不符 local=$SZB remote=${REMOTE_SZ:-?}"

if [ "$DO_LOAD" = "0" ]; then
  echo "✓ 已就位 ${REMOTE}（--no-load，未发装载命令）"
  exit 0
fi

PY=""
for c in python3 python py; do
  if command -v "$c" >/dev/null 2>&1; then PY="$c"; break; fi
done
[ -n "$PY" ] || die "找不到 python（通道客户端要用它写 cmd.txt）"

echo "== 发命令: load $REMOTE =="
# 通道客户端必须用「相对路径 + cd 进脚本目录」调用：Windows 版 python 拿 Git Bash 的
# /e/... 绝对路径会拼成 E:\e\...，中文目录还会被代码页吞掉（实测两次都打不开文件）
OUT="$(cd "$HERE" && "$PY" ./zspms_channel.py send "load $REMOTE" --wait "$WAIT" 2>&1)"
printf '%s\n' "$OUT"

printf '%s' "$OUT" | grep -q "entry rc=0" || {
  echo "✗ 未回报 entry rc=0 —— 查 logcat: bash 04_scripts/战双帕弥什/zspms_feat_log.sh --dump 60" >&2
  exit 1
}
echo "✓ 装载完成。日志: bash 04_scripts/战双帕弥什/zspms_feat_log.sh"
