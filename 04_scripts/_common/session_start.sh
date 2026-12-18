#!/usr/bin/env bash
# session_start.sh — 默认只读汇总；显式 --prepare 才建骨架并签发开工凭证。
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)" || exit 1
GAME=""; SERIAL=""; PKG=""; QUIET=0; MODE=""
usage() {
  cat <<'EOF'
用法: bash 04_scripts/_common/session_start.sh <游戏> [--quiet] [--read-only | --prepare [--serial S [--pkg P]]]
  默认只读：不加载本机配置，不建档、不签发凭证、不访问设备；不替代开工三读。
  --prepare  在已认领范围内准备执行，补缺失骨架，检查通过后写凭证。
  --serial   仅明确授权后指定目标做只读设备检查；不修改设备设置。
  --quiet    仅保留异常、约束入口、禁止重试项和结论，不改变执行模式。
退出码: 0=检查通过 / 1=检查失败 / 2=用法错
EOF
}
while [ $# -gt 0 ]; do
  case "$1" in
    --prepare|--read-only) [ -z "$MODE" ] || { usage; exit 2; }; MODE="$1"; shift ;;
    --serial|--pkg)
      case "${2:-}" in ''|-*) usage; exit 2 ;; esac
      if [ "$1" = --serial ]; then SERIAL="$2"; else PKG="$2"; fi
      shift 2 ;;
    --quiet) QUIET=1; shift ;;
    -h|--help) usage; exit 0 ;;
    -*|.|..|*/*|*\\*|*:*) usage; exit 2 ;;
    *) [ -z "$GAME" ] || { usage; exit 2; }; GAME="$1"; shift ;;
  esac
done
[ -n "$MODE" ] || MODE=--read-only
if [ -z "$GAME" ] || { [ -n "$PKG" ] && [ -z "$SERIAL" ]; } ||
   { [ -n "$SERIAL" ] && [ "$MODE" != --prepare ]; }; then usage; exit 2; fi
if [ "$MODE" = --prepare ]; then
  source "$SCRIPT_DIR/env.sh" || exit 1
  TODAY="$(date +%Y%m%d)"
else
  NIXIANG_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)" || exit 1
fi
DOC_DIR="$NIXIANG_ROOT/10_docs/$GAME"
SCRIPT_GAME_DIR="$NIXIANG_ROOT/04_scripts/$GAME"
TPL_DIR="$NIXIANG_ROOT/10_docs/_templates"
fail=0; warn=0

ok()   { [ "$QUIET" = 1 ] || echo "  ✓ $*"; }
bad()  { echo "  ✗ $*"; fail=$((fail+1)); }
note() { echo "  ⚠ $*"; warn=$((warn+1)); }
head_() { [ "$QUIET" = "1" ] || echo; [ "$QUIET" = "1" ] || echo "── $* ──"; }
kv()   { [ "$QUIET" = "1" ] && return 0; echo "  · $*"; }

head_ "开工检查：$GAME ($MODE)"

# ---------- 查1 硬约束 ----------
head_ "查1 硬约束（用户原话）"
CONSTRAINT="$DOC_DIR/硬约束.md"
if [ ! -f "$CONSTRAINT" ]; then
  if [ "$MODE" = --prepare ]; then
    # 与权威模板共用 A/B 结构；示例不能充当用户原话。
    mkdir -p "$DOC_DIR" || exit 1
    if [ -f "$TPL_DIR/硬约束.md" ]; then
      ( set -C; awk -v game="$GAME" -v today="$TODAY" '
        /^## 5\. /{ready=1; next} ready && /^```/{if (inside) exit; inside=1; next}
        inside && /^# / {print "# " game " 硬约束"; next}
        inside {if (/^\| 1 \| A \|/) next; gsub(/YYYYMMDD/,today); print}' \
        "$TPL_DIR/硬约束.md" > "$CONSTRAINT" ) || exit 1
    fi
  fi
  bad "缺少硬约束原文，请按模板核对并记录：$CONSTRAINT"
else
  # A/B 合表、分表及未分区的旧表。分区文件不以历史行或变更记录充数。
  HC_ROWS="$(awk '
    /^##[[:space:]]/ {
      active=($0 ~ /A\/B|^##[[:space:]]+[AB][.、： ]/)
      if (active || $0 ~ /^##[[:space:]]+[CDEF][.、： ]/) zoned=1
    }
    /^\|[[:space:]]*[0-9]+[[:space:]]*\|/ {
      if (active) print; else if ($0 ~ /^\| *[0-9]+ *\| *「/) legacy=legacy $0 "\n"
    }
    END {if (!zoned) printf "%s",legacy}' "$CONSTRAINT")" || exit 1
  rows=$(printf '%s\n' "$HC_ROWS" | grep -c . || true)
  if [ -z "$HC_ROWS" ] || printf '%s\n' "$HC_ROWS" | grep -E '「…+」' >/dev/null; then
    bad "硬约束缺有效行或仍有占位符：$CONSTRAINT"
  else
    echo "▌约束入口（$rows 行）：$CONSTRAINT"
    [ "$QUIET" = 1 ] || printf '%s\n' "$HC_ROWS"
  fi
fi

# ---------- 查2 路线锁定 ----------
head_ "查2 路线锁定（移植/照抄对照）"
ROUTE="$DOC_DIR/路线锁定.md"
if [ -f "$ROUTE" ]; then
  unconfirmed=$(grep -c '未确认' "$ROUTE" 2>/dev/null || true)
  if [ "$unconfirmed" -gt 0 ] 2>/dev/null; then
    note "路线锁定.md 有 $unconfirmed 处「未确认」偏离 ⇒ 偏离未获用户确认时不得装机：$ROUTE"
  else
    ok "路线锁定.md 在位，无未确认偏离"
  fi
else
  note "路线锁定.md 不存在（仅当本轮存在「照某包做」的对照任务时才必需）：$ROUTE"
fi

# ---------- 查3 台账（已否证 = 禁止重试清单） ----------
head_ "查3 台账：已否证 = 禁止重试清单"
LEDGER="$DOC_DIR/台账.md"
if [ ! -f "$LEDGER" ] && [ "$MODE" != --prepare ]; then
  bad "缺少台账：$LEDGER"
elif [ ! -f "$LEDGER" ]; then
  mkdir -p "$DOC_DIR"
  if [ -f "$TPL_DIR/台账.md" ]; then
    {
      echo "# 台账（${GAME}，append-only）"
      echo
      echo "> 由 session_start.sh 于 $TODAY 从 10_docs/_templates/台账.md 生成骨架；只追加、不删行。"
      echo "> 列含义与三条纪律见模板：10_docs/_templates/台账.md"
      echo
      sed -n '/^## 已成立/,$p' "$TPL_DIR/台账.md"
    } > "$LEDGER"
  else
    printf '# 台账（%s，append-only）\n\n## 已成立\n\n| 结论 | 决定性证据 | 状态 | 归属 |\n|---|---|---|---|\n\n## 已否证（禁止重试区）\n\n| 曾经的假设 | 否证证据 | 状态 | 归属 |\n|---|---|---|---|\n\n## 未验证（等什么）\n\n| 待验证的结论 | 需要的实验 / 证据 | 状态 | 归属 |\n|---|---|---|---|\n' "$GAME" > "$LEDGER"
  fi
  bad "台账.md 缺失 ⇒ 已生成骨架：${LEDGER}（本会话结论要当轮落行）"
else
  denied=$(grep -c '已否证' "$LEDGER" 2>/dev/null || true)
  ok "台账.md 在位（含「已否证」标记 $denied 行）"
  if [ "$denied" -gt 0 ] 2>/dev/null; then
    echo "  ★ 禁止重试清单（不得再试，除非写出新证据推翻它）："
    grep '已否证' "$LEDGER" | grep '^|' | awk -F'|' '{print $2}' | sed 's/^ *//;s/ *$//' | grep -v '^曾经的假设$' | nl -w2 -s'. ' | sed 's/^/     /'
  fi
  # 未验证区也打印（避免把"还没验"当成"已验"）
  if [ "$QUIET" != "1" ]; then
    pend=$(awk '/^## 未验证/{f=1} f' "$LEDGER" | grep '^|' | awk -F'|' '{print $2}' | sed 's/^ *//;s/ *$//' | grep -v '^待验证的结论$' | grep -v '^---')
    if [ -n "$pend" ]; then echo "  · 未验证条目："; echo "$pend" | nl -w2 -s'. ' | sed 's/^/     /'; fi
  fi
fi

# ---------- 查4 管线出口 ----------
head_ "查4 机械动作的管线出口"
if [ -f "$SCRIPT_GAME_DIR/pipeline.json" ]; then
  ok "pipeline.json 在位：$SCRIPT_GAME_DIR/pipeline.json"
  [ "$QUIET" = "1" ] || grep -o '"name"[^,]*' "$SCRIPT_GAME_DIR/pipeline.json" 2>/dev/null | head -20 | sed 's/^/     /'
  # 装机策略（P1-⑥）：本游戏若是 uninstall_only，就在开工时把规则喊出来，别等翻车。
  POL="$(LC_ALL=C grep -o '"install_policy"[[:space:]]*:[[:space:]]*"[^"]*"' "$SCRIPT_GAME_DIR/pipeline.json" 2>/dev/null | head -1 | sed 's/.*"\([^"]*\)"$/\1/')"
  case "$POL" in
    uninstall_only)
      echo "  █ install_policy=uninstall_only：本游戏禁止覆盖安装（禁 adb install -r / -d / --replace）"
      echo "    ⇒ 按本游戏硬约束核对授权与恢复方案，未经确认不得卸载。"
      ;;
    "") : ;;
    *) kv "install_policy=$POL" ;;
  esac
else
  note "无 04_scripts/$GAME/pipeline.json ⇒ 本游戏的机械动作没有登记出口；改包/重打/装机前先写清「本次出口命令」或补 pipeline"
fi

if [ "$MODE" = --read-only ]; then
  echo "只读汇总：FAIL=$fail WARN=${warn}（未生成凭证）"
  [ "$fail" = 0 ] || exit 1
  exit 0
fi

kv "本机坑位按需查 TOOLBOOK.md。设备检查仅限已授权的指定目标。"
if [ -n "$SERIAL" ]; then
  ADB="${ADB:-adb}"
  if [ "$("$ADB" -s "$SERIAL" get-state 2>/dev/null)" != device ]; then
    bad "指定设备不可达：$SERIAL"
  elif [ -n "$PKG" ]; then
    VN="$("$ADB" -s "$SERIAL" shell dumpsys package "$PKG" 2>/dev/null | grep -m1 'versionName=' | tr -d '\r' | sed 's/.*versionName=//')"
    if [ -n "$VN" ]; then kv "目标包 $PKG versionName=$VN"; else note "目标包 $PKG 未安装或查不到 versionName"; fi
  fi
fi

kv "先例与外部检索按需查 skill/diagnosis-index.md；少而准、命中即止。"

# ---------- 查8 分析工具链（2026-11-04 新增，档1 自动化） ----------
# 为什么要有这一查：01_工具清单与安装状态.md 自己写明「均为历史观测，不是实时事实」，
# 而 apktool 大版本跃迁、frida 客户端↔设备服务端版本错配都是静默雷。
# 只跑 env_deps --quick（分析工具链那一段），不碰真机；缺项不阻断开工，只记账。
head_ "查8 分析工具链（apktool / jadx / IDA / IL2CPP / frida）"
_ENVDEPS="${NIXIANG_ROOT}/04_scripts/_common/env_deps.sh"
if [ -f "$_ENVDEPS" ]; then
  _tool_out="$(bash "$_ENVDEPS" --quick 2>&1)"
  [ "$QUIET" = 1 ] || printf '%s\n' "$_tool_out" | sed -n '/\[6\/7\]/,/\[7\/7\]/p' | sed '1d;$d'
  _tool_bad="$(printf '%s' "$_tool_out" | grep -c '✗' || true)"
  _tool_warn="$(printf '%s' "$_tool_out" | grep -c '⚠' || true)"
  if [ "${_tool_bad:-0}" -gt 0 ]; then
    note "分析工具链 ${_tool_bad} 项 FAIL（apktool / jadx 缺失会直接挡住拆包，见上）"
  elif [ "${_tool_warn:-0}" -gt 0 ]; then
    note "分析工具链 ${_tool_warn} 项 WARN（按需项缺失，只在用到时补）"
  else
    ok "分析工具链齐全"
  fi
else
  note "未找到 04_scripts/_common/env_deps.sh，跳过工具链体检"
fi

kv "出包审计与装机前门禁见 04_scripts/_common/stages.md。"

# ---------- preflight 凭证（2026-10-10 第二轮复盘 P10 硬化） ----------
# 为什么要有凭证：P10 一直只是「说给人听的纪律」。第二轮复盘发现它**又被整段旁路**
# （本会话没跑 preflight 就改了 v3.6~v3.9 四版代码、装了 4 次机，其中 2 版白做）。
# 纪律要能生效就得有闸门 ⇒ 这里在通过时落一份签章凭证（含硬约束台账 md5），
# gradle_cycle.sh --install 只认它：凭证缺失 / 超过 12h / 硬约束台账被改过 ⇒ 拒绝装机。
STAMP_DIR="${NIXIANG_ROOT}/10_docs/_state/机器心跳"
STAMP="${STAMP_DIR}/preflight_${GAME}.stamp"
HC_MD="${NIXIANG_ROOT}/10_docs/${GAME}/硬约束.md"
hc_md5="-"; hc_rows=0
if [ -f "$HC_MD" ]; then
  hc_md5="$(md5 -q "$HC_MD" 2>/dev/null || md5sum "$HC_MD" | awk '{print $1}')"
  hc_rows="$(grep -cE '^\| [0-9]+ \|' "$HC_MD" 2>/dev/null || true)"
  [ -n "$hc_rows" ] || hc_rows=0
fi
if [ "$fail" -gt 0 ]; then
  kv "preflight 未通过 ⇒ 不落凭证（${STAMP}）；此时 gradle_cycle.sh --install 会被拒"
else
  [[ "$hc_md5" =~ ^[0-9a-fA-F]{32}$ ]] || { echo "硬约束指纹无效，未签发凭证"; exit 1; }
  mkdir -p "$STAMP_DIR" || exit 1
  {
    echo "t=$(date '+%Y-%m-%d %H:%M:%S')"
    echo "epoch=$(date +%s)"
    echo "host=${NIXIANG_HOST}"
    echo "game=${GAME}"
    echo "serial=${SERIAL:-（未检查设备）}"
    echo "pkg=${PKG:-（未传 --pkg）}"
    echo "hard_constraints_md5=${hc_md5}"
    echo "hard_constraints_rows=${hc_rows}"
    echo "warn=${warn}"
    echo "by=session_start.sh"
  } > "$STAMP" || exit 1
  ok "preflight 凭证已落：${STAMP}（硬约束 md5=${hc_md5} 行数=${hc_rows}；12h 内有效）"
fi

echo "执行准备：FAIL=$fail WARN=$warn"
[ "$fail" = 0 ] || exit 1
exit 0
