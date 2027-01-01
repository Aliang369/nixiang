#!/usr/bin/env bash
# ================================================================
#  pipeline.sh — 机械操作统一入口（状态机管线）
#
#  铁律（详见 _common/stages.md）：
#    1. 机械操作（拆/打/注/移/签/装/清理）唯一合法入口=本脚本；
#       禁止直接敲 adb/apktool/zip/ndk-build 等命令序列。
#    2. 本文件与 pipeline.lock 的变更纪律（所有会话一体适用）：禁随手改、禁只改一边；
#       启动即校验 sha256 指纹。
#       唯一合法改法＝同一提交内改本文件 + 刷新 _common/pipeline.lock 的
#       `shasum -a 256` 并 push（另一台 git pull 后即一致；只改不推会让另一台
#       经 Syncthing 先拿到新脚本而 lock 仍旧 ⇒ 那台所有命令 die「指纹不匹配」）。
#       详见 _common/stages.md「真要改 pipeline.sh 时的跨机姿势」。
#    3. 阶段失败即停：读日志修原因，禁止换命令绕过。
#    4. 合法参数修改走 04_scripts/{游戏}/pipeline.json 的 params。
#
#  用法：
#    bash 04_scripts/pipeline.sh <游戏> status          # 查看状态（开工第一步；同时钉硬约束 + 台账）
#    bash 04_scripts/pipeline.sh <游戏> status --brief  # 精简状态（跳过 说明/前置 与 硬约束+台账 回显，≈1/3 输出）
#    bash 04_scripts/pipeline.sh <游戏> next            # 执行下一阶段
#    bash 04_scripts/pipeline.sh <游戏> next --loop 4   # 连跑最多 4 个阶段，逐次回显日志尾 40 行（失败即停）
#    bash 04_scripts/pipeline.sh <游戏> run <stage_id> # 显式执行某阶段
#    bash 04_scripts/pipeline.sh <游戏> reset <stage_id># 状态回退 pending
#    bash 04_scripts/pipeline.sh <游戏> verify <stage_id> [--set]  # 只校验产物不执行；--set 校验通过即置 done
#    bash 04_scripts/pipeline.sh <游戏> log [N]         # 只回显 pipeline.log 尾 N 行（默认 40）
#    bash 04_scripts/pipeline.sh <游戏> round <功能#> <有效|无效|未测> [摘要]   # 记一轮实测结果
#    bash 04_scripts/pipeline.sh <游戏> rounds          # 打假设矩阵（被轮次门禁拦住时照它填）
#    bash 04_scripts/pipeline.sh <游戏> gate <stage_id> # 只跑装机前轮次门禁，不执行阶段
# ================================================================
set -uo pipefail

# ---------- 输出编码（2026-10-03） ----------
# Windows 侧 python3 默认 cp936 stdout：打印状态符号 ⬜/✅ 时会直接
# UnicodeEncodeError 崩掉（'gbk' codec can't encode '\u2b1c'）⇒ 统一强制 UTF-8
# 输出（macOS/Linux 无副作用；已有显式设置时不覆盖）。
export PYTHONIOENCODING="${PYTHONIOENCODING:-utf-8}"
export PYTHONUTF8="${PYTHONUTF8:-1}"
export PYTHONDONTWRITEBYTECODE=1

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
COMMON_DIR="${SCRIPT_DIR}/_common"
LOCK_FILE="${COMMON_DIR}/pipeline.lock"
LOG_SEP="────────────────────────────────────────────"

die() { echo "❌ $*" >&2; exit 1; }

# ---------- 内循环 / 轮次门禁 / 硬约束 公共设施（2026-10-03，P1/P4/P5） ----------
# 逻辑原生放在本文件；04_scripts/_common/stage_next.sh 只做同义转发（兼容旧命令）。
#   P1 硬约束钉行：status 时把用户「必须/禁止/照 XX 做」的生效条目钉在屏幕上。
#   P4 轮次门禁：同一功能「改代码→装机→用户实测」连续 3 轮仍「无效」⇒ 拒绝装机阶段（exit 3）。
#   P5 内循环：next --loop N（逐次只回显日志尾 TAIL_LINES 行）+ log 动词。
# 覆盖开关：STAGE_NEXT_FORCE=1（仅用户当轮明确要求「再试一次」时用，会大声留痕）。
# 覆盖路径：STAGE_NEXT_DOC_DIR / STAGE_NEXT_LEDGER / STAGE_NEXT_TAIL（自检与跨目录文档用）。
TAIL_LINES="${STAGE_NEXT_TAIL:-40}"

doc_dir_of() {  # 文档目录名可能与管线游戏键不同名：优先同名，其次唯一模糊命中
  local game="$1" d cand
  d="$(cd "${SCRIPT_DIR}/.." && pwd)/10_docs/${game}"
  if [ ! -d "$d" ]; then
    cand="$(ls -d "${SCRIPT_DIR}/../10_docs/"*"${game}"* 2>/dev/null | grep -v -e '^.*/_[^/]*$' | head -1)"
    [ -n "${cand:-}" ] && [ -d "$cand" ] && d="$cand"
  fi
  if [ -n "${STAGE_NEXT_DOC_DIR:-}" ] && [ -d "${STAGE_NEXT_DOC_DIR}" ]; then d="$STAGE_NEXT_DOC_DIR"; fi
  echo "$d"
}

constraints_path() { echo "$(doc_dir_of "$1")/硬约束.md"; }

ledger_path() {
  if [ -n "${STAGE_NEXT_LEDGER:-}" ]; then
    echo "$STAGE_NEXT_LEDGER"
  else
    echo "$(doc_dir_of "$1")/轮次台账.tsv"
  fi
}

pin_constraints() {  # P1：开工第一步 / 装机前把用户硬约束钉在屏幕上
  local game="$1" f
  f="$(constraints_path "$game")"
  if [ ! -f "$f" ]; then
    echo "⚠  缺 ${f}（用户下达的「必须/禁止/照 XX 做」未落盘；模板 10_docs/_templates/硬约束.md）"
    return 0
  fi
  echo "──── 硬约束（生效条目，原文见 ${f}）────"
  grep -n '生效' "$f" | grep -v '已失效' | head -8
  echo "  （改功能代码前、装机前各回读一次；该文件永不删行，失效只改状态）"
}

ensure_ledger() {
  local game="$1" l
  l="$(ledger_path "$game")"
  [ -f "$l" ] && return 0
  [ -d "$(dirname "$l")" ] || die "文档目录不存在: $(dirname "$l")（无法记轮次台账）"
  {
    echo "# 轮次台账 — 同一功能「改代码 → 装机 → 用户实测」逐轮结果（pipeline.sh <游戏> round 追加）"
    echo "# 门禁规则：同一功能连续 3 轮「无效」⇒ 拒绝装机，先填假设矩阵（pipeline.sh <游戏> rounds）"
    printf '日期\t功能#\t轮次\t改动摘要\t装机结果\t用户结果\n'
  } > "$l"
  echo "▶ 已新建台账: ${l}"
}

ledger_round() {  # ledger_round <游戏> <功能#> <有效|无效|未测> [改动摘要]
  local game="$1" feat="$2" verdict="$3" note="${4:-}" l n
  case "$verdict" in 有效|无效|未测) ;; *) die "结果只能填 有效 / 无效 / 未测（收到: ${verdict}）";; esac
  l="$(ledger_path "$game")"
  ensure_ledger "$game"
  n="$(awk -F'\t' -v f="$feat" 'NR>3 && $2==f {c++} END{print (c+0)+1}' "$l")"
  printf '%s\t%s\t%s\t%s\t%s\t%s\n' \
    "$(date '+%Y-%m-%d %H:%M')" "$feat" "$n" "$note" "pipeline.log" "$verdict" >> "$l"
  echo "✅ 已记：功能#${feat} 第 ${n} 轮 → ${verdict}${note:+（${note}）}"
  if ledger_block_check "$game" "$feat"; then
    echo "⛔ 功能#${feat} 已连续 3 轮无效 —— 下次装机将被拒绝。先跑 pipeline.sh ${game} rounds 填假设矩阵并贴给用户。"
  fi
  return 0
}

ledger_block_check() {  # 0 = 已被门禁盯上（连续 >=3 轮无效）；1 = 未触发
  local game="$1" feat="$2" l streak
  l="$(ledger_path "$game")"
  [ -f "$l" ] || return 1
  streak="$(awk -F'\t' -v f="$feat" '
    NR>3 && $2==f {v[++n]=$6}
    END{ c=0; for(i=n;i>=1;i--){ if(v[i]=="无效") c++; else break } print c }' "$l")"
  [ "${streak:-0}" -ge 3 ] && return 0
  return 1
}

ledger_summary() {
  local game="$1" l
  l="$(ledger_path "$game")"
  if [ ! -f "$l" ]; then
    echo "──── 轮次台账：尚未建立（当前管线轮次无记录 ⇒ 门禁不会拦）────"
    return 0
  fi
  echo "──── 轮次台账 ${l} ────"
  awk -F'\t' 'NR>3' "$l" | tail -n 12 | while IFS= read -r line; do
    printf '  %s\n' "$(printf '%s' "$line" | tr '\t' ' ')"
  done
  echo "  连续无效轮次统计:"
  awk -F'\t' '
    NR>3 {f[$2]=1; v[$2"|"++n[$2]]=$6}
    END{ for (k in f) { c=0
           for(i=n[k];i>=1;i--){ if(v[k"|"i]=="无效") c++; else break }
           printf "    功能#%-4s 第 %d 轮后连续无效 %d 轮\n", k, n[k], c } }' "$l" | sort
}

print_matrix() {  # P4：被门禁拦住时照它填，填完贴给用户确认方向
  local game="$1"
  echo ""
  echo "════════ 假设矩阵（必须先填完再谈继续装机；pipeline.sh <游戏> rounds 生成）════════"
  ledger_summary "$game"
  echo ""
  echo "【已排除的假设】假设 / 反证证据行（文件:行 或 logcat 行）"
  echo "  1. "
  echo "  2. "
  echo "【待验证的假设】假设 / 验证方法（命令） / 代价（分钟）"
  echo "  1. "
  echo "  2. "
  echo "【已确定的事实】事实 / 证据行"
  echo "  1. "
  echo "════════ 填完贴给用户确认方向；确认前禁止再装机（第 3 轮起）════════"
}

gate_before_stage() {  # P4：只拦「装机」阶段；被拦即 exit 3（STAGE_NEXT_FORCE=1 放行）
  local game="$1" sid="$2" l blocked="" feat
  case "$sid" in
    *install*|*Install*) ;;
    *) return 0 ;;
  esac
  l="$(ledger_path "$game")"
  [ -f "$l" ] || return 0
  for feat in $(awk -F'\t' 'NR>3 {print $2}' "$l" | sort -u); do
    if ledger_block_check "$game" "$feat"; then blocked="${blocked} ${feat}"; fi
  done
  [ -n "$blocked" ] || return 0
  echo "" >&2
  echo "⛔ 轮次门禁：功能#${blocked# } 已连续 3 轮「改动→装机→仍无效」—— 拒绝执行装机阶段 [${sid}]。" >&2
  echo "   绕圈不是勤快，是烧用户的测试时间（AGENTS.md「执行纪律补充」P4）。" >&2
  print_matrix "$game" >&2
  if [ "${STAGE_NEXT_FORCE:-0}" = "1" ]; then
    echo "" >&2
    echo "⚠  STAGE_NEXT_FORCE=1：用户当轮明确要求再试一次 ⇒ 放行本次装机（已在日志与汇报中留痕）。" >&2
    return 0
  fi
  echo "   若用户当轮明确要求「再试一次」，用 STAGE_NEXT_FORCE=1 显式放行。" >&2
  exit 3
}

# ---------- 0. 指纹自检（防改脚本） ----------
self_check() {
  [ -f "$LOCK_FILE" ] || die "指纹锁缺失: ${LOCK_FILE}（请按 _common/stages.md「真要改 pipeline.sh 时的跨机姿势」重新生成，勿手工创建）"
  local expected actual
  expected="$(sed -n 's/^pipeline_sh_sha256=//p' "$LOCK_FILE" | tr -d '[:space:]')"
  actual="$(shasum -a 256 "$0" 2>/dev/null | awk '{print $1}')"
  [ -n "$expected" ] && [ "$expected" = "$actual" ] || die "pipeline.sh 已被改动（指纹不匹配）。
  机械管线禁止随手修改——请还原（git checkout）或按 _common/stages.md「真要改 pipeline.sh 时的跨机姿势」修复（同一提交改脚本 + 刷新 lock + push）。
  期望指纹: ${expected:-<lock缺失>}
  实际指纹: ${actual:-<计算失败>}"
  expected="$(sed -n 's/^pipeline_contract_sha256=//p' "$LOCK_FILE" | tr -d '[:space:]')"
  actual="$(shasum -a 256 "${COMMON_DIR}/pipeline_contract.py" 2>/dev/null | awk '{print $1}')"
  [ -n "$expected" ] && [ "$expected" = "$actual" ] || die "pipeline_contract.py 指纹不匹配；核心与指纹锁必须配套更新"
}

# ---------- 用法与游戏发现 ----------
list_games() {
  local d
  for d in "${SCRIPT_DIR}"/*/; do
    [ -f "${d}pipeline.json" ] && basename "$d"
  done
}

usage() {
  cat <<EOF
用法: bash 04_scripts/pipeline.sh <游戏> <动作> [参数]

动作:
  status [--brief]              查看状态（开工第一步；默认同时钉出硬约束生效条目与轮次台账；--brief 只回显阶段行 + 下一步）
  next [--loop N]               # 执行下一阶段；--loop N 连跑最多 N 个阶段（逐次回显日志尾 ${TAIL_LINES} 行）
  run <stage_id>                # 显式执行某阶段
  reset <stage_id>              # 状态回退 pending
  verify <stage_id> [--set]     # 默认只读；--set 仅能恢复输入与产物均仍有效的原执行记录
  plan                         # 只读查看当前状态、结果有效性和缺证原因
  log [N]                       # 只回显 pipeline.log 尾 N 行（默认 ${TAIL_LINES}）
  round <功能#> <有效|无效|未测> [摘要]   # 记一轮「改代码→装机→用户实测」结果（写 10_docs/<游戏>/轮次台账.tsv）
  rounds                        # 打假设矩阵（被轮次门禁拦住时照它填，填完贴给用户确认方向）
  gate <stage_id>               # 只跑装机前轮次门禁（不执行阶段；被拦时退出码 3）

已注册游戏（04_scripts/*/pipeline.json）:
$(list_games | sed 's/^/  - /')

规则见 ${COMMON_DIR}/stages.md（操作二分 / 阶段表 / 失败即停）

轮次门禁（P4，2026-10-03）:
  - 同一功能「改代码→装机→用户实测」连续 3 轮仍「无效」时，含 install 的阶段直接拒绝
    （退出码 3）并打印假设矩阵；仅当用户当轮明确要求「再试一次」时用 STAGE_NEXT_FORCE=1 放行。
  - 结果由 AI 用 `round` 动词逐轮登记，别靠记忆（AGENTS.md「执行纪律补充」P4）。

防旧产物直装机制（自动生效，无需记忆）:
  - 上游阶段产物变化后，仍处 done 的下游阶段自动回退 pending（next 连跑即刷新）
  - 上游链路过期时，本阶段拒绝执行（改了源码没重编、换了 so 没重打、都会拦）
  - install 阶段后端应接 _common/verify_installed_apk.sh 校验设备包 hash
EOF
}

# ---------- python3 json 助手 ----------
json_py() {  # json_py <json路径> <python代码>；游戏目录作为 P4Game 注入
  local jf="$1"; shift
  (
  unset MSYS_NO_PATHCONV MSYS2_ARG_CONV_EXCL
  python3 -B - "$jf" "$@" <<'PYEOF'
import json, sys, os, time, hashlib, uuid
from pathlib import Path
jf = os.path.abspath(sys.argv[1])
raw_state = Path(jf).read_bytes()
data = json.loads(raw_state.decode("utf-8"))
sys.path.insert(0, str(Path(jf).parents[1] / "_common"))
import pipeline_contract as contract

def out(x):
    print(x)

cmd = sys.argv[2] if len(sys.argv) > 2 else ""
gdir = os.path.dirname(jf)
workdir_root = data.get("workdir", gdir)
stages = data.get("stages", [])
if not isinstance(stages, list) or not all(isinstance(s, dict) and isinstance(s.get("id"), str) and s["id"] for s in stages):
    raise ValueError("stages 必须包含唯一的非空阶段 ID")
by_id = {s["id"]: s for s in stages}
if len(by_id) != len(stages):
    raise ValueError("阶段 ID 重复")
for stage in stages:
    requires = stage.get("requires", [])
    if not isinstance(requires, list) or not all(isinstance(sid, str) and sid in by_id for sid in requires):
        raise ValueError("前置阶段声明无效")
workdir_root = str(Path(workdir_root).resolve())

# ---------- 陈旧度机制公共设施（2026-09-10 实战教训固化） ----------
# 背景：reset build_so 后忘重跑下游 → 旧 so/旧包照常"装机成功"。产物指纹只防
# "产物被人改过"，防不了"上游换了新产物、本阶段没重跑"。故引入 inputs 快照：
# 阶段完成时记录其上游产物的 md5；之后任一环节发现快照≠现状 = 本阶段过期。
# 排除两类"活文件"：pipeline.json（状态机自身，每次写都会变）与 *.md（分析
# 文档，迭代期持续演进，不参与机器新鲜度判定）。
def _is_state_file(p):
    return os.path.basename(p) == "pipeline.json"

def _is_doc_file(p):
    return p.endswith(".md")

def _resolve(p):
    return p if os.path.isabs(p) else os.path.normpath(os.path.join(workdir_root, p))

def _md5_of(p):
    try:
        return contract.md5_file(p)
    except Exception:
        return None

def _stage_inputs_of(s):
    """本阶段上游产物快照：{path: md5}（剔除活文档/状态文件）"""
    inp = {}
    for r in s.get("requires", []):
        for p in (by_id.get(r, {}) or {}).get("artifacts", {}):
            if _is_state_file(p) or _is_doc_file(p):
                continue
            h = _md5_of(_resolve(p))
            if h:
                inp[p] = h
    return inp

def _stale_inputs(s):
    """inputs 快照 vs 上游产物现状；非空 = 本阶段在上游变化后未重跑"""
    bad = []
    for p, rec_h in (s.get("inputs") or {}).items():
        if _md5_of(_resolve(p)) != rec_h:
            bad.append(p)
    return bad

def _transitive_ancestors(sid):
    seen, stack = set(), list((by_id.get(sid, {}) or {}).get("requires", []))
    while stack:
        r = stack.pop()
        if r in seen:
            continue
        seen.add(r)
        stack.extend((by_id.get(r, {}) or {}).get("requires", []))
    return seen

def _save():
    # 与现有协调器共用短锁；并发变化时停止，不覆盖其他执行的回执。
    global raw_state
    from workspace_coord import gate, local, replace_text
    key = "pipeline-" + hashlib.sha256(jf.encode("utf-8")).hexdigest()
    with gate(local(Path(jf).parents[2]), key):
        if Path(jf).read_bytes() != raw_state:
            raise ValueError("管线状态已被并发修改，未覆盖")
        payload = json.dumps(data, ensure_ascii=False, indent=2) + "\n"
        replace_text(Path(jf), payload)
        raw_state = payload.encode("utf-8")

def _stage(sid):
    if sid not in by_id:
        raise ValueError("stage 不存在: " + sid)
    return by_id[sid]

def _assessment(sid, trail=()):
    if sid in trail:
        raise ValueError("阶段依赖存在环: " + sid)
    stage = _stage(sid)
    verdict, reasons = contract.assess(stage, data, by_id, workdir_root)
    for parent in stage.get("requires", []):
        upstream = _stage(parent)
        if upstream.get("status") != "done":
            return "STALE", ["前置阶段未完成: " + parent]
        state, why = _assessment(parent, (*trail, sid))
        if state not in ("REUSABLE", "CLEANED"):
            return state, [parent + ": " + "; ".join(why)]
    return verdict, reasons

def _reset(targets, reason):
    for sid in contract.descendants(stages, targets):
        stage = _stage(sid)
        if stage.get("status") == "running":
            raise ValueError("阶段仍在执行，不能重置: " + sid)
        stage["status"] = "pending"
        stage["invalidated_reason"] = reason
        for field in ("done_at", "failed_at", "error"):
            stage.pop(field, None)
        # 保留 provenance/inputs/artifacts，不抹掉历史执行来源。


if cmd == "status":
    brief = "--brief" in sys.argv
    gname = os.path.basename(gdir)
    stages = data.get("stages", [])
    cur = next((i for i, s in enumerate(stages) if s.get("status") == "pending"), len(stages))
    print(f"游戏: {data.get('game')}  版本: {data.get('version','')}  阶段: {cur}/{len(stages)}")
    if not brief:
        print(f"说明: {data.get('notes','')}")
    print("-" * 68)
    for i, s in enumerate(stages):
        mark = {"pending": "⬜", "done": "✅", "failed": "❌", "skipped": "⏭"}.get(s.get("status"), "❓")
        req = ",".join(s.get("requires", [])) or "-"
        arts = s.get("artifacts")
        art_str = ""
        if arts:
            changed = [k for k, v in arts.items() if isinstance(v, dict) and v.get("changed")]
            art_str = f"  [产物指纹{'⚠️已变化' if changed else '✓'}]" if arts else ""
        if s.get("status") == "done" and s.get("inputs") and _stale_inputs(s):
            art_str += "  [⚠️上游已更新，本阶段过期（需重跑）]"
        if brief:
            print(f" {mark} {i+1}. {s['id']:<12} {s.get('status'):<8}{art_str}")
            if s.get("status") == "failed" and s.get("error"):
                print(f"      错误: {s['error']}")
            continue
        print(f" {mark} {i+1}. {s['id']:<12} {s.get('name','')}")
        print(f"      前置: {req}   状态: {s.get('status')}{art_str}")
        if s.get("status") == "failed" and s.get("error"):
            print(f"      错误: {s['error']}")
    print("-" * 68)
    nxt = stages[cur] if cur < len(stages) else None
    if nxt:
        print(f"下一步: bash 04_scripts/pipeline.sh {gname} next   （将执行: {nxt['id']} {nxt.get('name','')}）")
    else:
        print("全部阶段完成或无待执行阶段。")
    if brief:
        print("（--brief：已省略 说明 / 阶段名 / 前置 与「硬约束 + 台账」回显；要全量用不带 --brief 的 status）")

elif cmd == "get_next":
    stages = data.get("stages", [])
    for s in stages:
        if s.get("status") == "pending":
            out(s["id"]); sys.exit(0)
    unfinished = [s["id"] for s in stages if s.get("status") in ("failed", "running")]
    if unfinished:
        raise ValueError("存在失败或执行中的阶段: " + ", ".join(unfinished))
    sys.exit(10)

elif cmd == "stage_info":
    sid = sys.argv[3]
    for s in data.get("stages", []):
        if s["id"] == sid:
            out(json.dumps(s, ensure_ascii=False)); sys.exit(0)
    print(f"stage 不存在: {sid}", file=sys.stderr); sys.exit(1)

elif cmd == "check_prereq":
    sid = sys.argv[3]
    stages = {s["id"]: s for s in data.get("stages", [])}
    missing = [r for r in stages.get(sid, {}).get("requires", []) if stages.get(r, {}).get("status") != "done"]
    if missing:
        print("前置未满足: " + ", ".join(missing)); sys.exit(1)
    sys.exit(0)

elif cmd == "verify":
    stage = _stage(sys.argv[3])
    report = contract.verify_rules(stage, workdir_root)
    fresh = "--fresh" in sys.argv[4:]
    if fresh and stage.get("status") != "running":
        raise ValueError("新执行校验只能消费本次运行记录")
    if not fresh:
        for value, record in (stage.get("artifacts") or {}).items():
            if _is_state_file(value) or _is_doc_file(value):
                continue
            report.append((_md5_of(_resolve(value)) == record.get("md5"), "产物指纹: " + value))
    ok = all(passed for passed, _ in report)
    out("校验通过:" if ok else "校验失败:")
    for passed, message in report:
        out(("  ✓ " if passed else "  ✗ ") + message)
    sys.exit(0 if ok else 1)

elif cmd == "check_stale":
    sid = sys.argv[3]
    _stage(sid)
    reasons = []
    for aid in sorted(_transitive_ancestors(sid)):
        state, why = _assessment(aid)
        if state != "REUSABLE":
            reasons.append(aid + " [" + state + "]: " + "; ".join(why))
    if reasons:
        for reason in reasons:
            out("  " + reason)
        sys.exit(1)
    sys.exit(0)

elif cmd == "plan":
    for stage in stages:
        verdict, reasons = _assessment(stage["id"])
        out(stage["id"] + " status=" + str(stage.get("status")) + " validity=" + verdict +
            (" reason=" + "; ".join(reasons) if reasons else ""))

elif cmd == "reconcile":
    stale = [s["id"] for s in stages if s.get("status") == "done"
             and s.get("provenance") and _assessment(s["id"])[0] == "STALE"]
    affected = contract.descendants(stages, stale)
    blocked = [sid for sid in affected if _stage(sid).get("replay_safe") is not True]
    if blocked:
        raise ValueError("以下阶段不能自动重放，先核对副作用与当前授权: " + ", ".join(sorted(blocked)))
    if stale:
        _reset(stale, "执行时输入或产物已过期")
        _save()
        out("已回退受影响阶段: " + ", ".join(sorted(affected)))

elif cmd == "check_device":
    contract.require_device_claim(_stage(sys.argv[3]), Path(jf).parents[2], workdir_root)

elif cmd == "begin":
    stage = _stage(sys.argv[3])
    contract.rules_of(stage)
    if any(s.get("status") == "running" for s in stages):
        raise ValueError("管线已有运行中的阶段；先核对实际执行结果，不能并发重放")
    snapshot = contract.capture_snapshot(stage, data, by_id, workdir_root)
    attempt = {"run_id": uuid.uuid4().hex, "started_at": time.strftime("%Y-%m-%d %H:%M:%S"),
               "snapshot": snapshot}
    stage["attempt"] = attempt
    stage["status"] = "running"
    for key in ("error", "failed_at", "invalidated_reason"):
        stage.pop(key, None)
    _save()
    out(attempt["run_id"])

elif cmd == "finish":
    stage = _stage(sys.argv[3])
    attempt = stage.get("attempt") or {}
    if stage.get("status") != "running" or attempt.get("run_id") != sys.argv[4]:
        raise ValueError("本次执行身份不匹配，未写入完成状态")
    try:
        report = contract.verify_rules(stage, workdir_root)
        if not all(ok for ok, _ in report):
            raise ValueError("阶段完成条件未满足")
        current = contract.capture_snapshot(stage, data, by_id, workdir_root)
        if current != attempt["snapshot"]:
            raise ValueError("执行期间输入发生变化，不接受本次构建来源")
        outputs = contract.output_records(stage, workdir_root)
    except (OSError, ValueError) as exc:
        stage["status"] = "failed"
        stage["error"] = str(exc)[:300]
        stage["failed_at"] = time.strftime("%Y-%m-%d %H:%M:%S")
        attempt["outcome"] = "failed"
        _save()
        out(stage["error"])
        sys.exit(1)
    stage["done_at"] = time.strftime("%Y-%m-%d %H:%M:%S")
    stage["provenance"] = {"schema_version": 1, **attempt, "outputs": outputs,
                           "completed_at": stage["done_at"]}
    attempt["outcome"] = "done"
    stage["artifacts"] = outputs
    stage["inputs"] = {**current["sources"], **current["upstream"]}
    stage["status"] = "done"
    stage.pop("cleaned", None)
    _save()

elif cmd == "set_status":
    sid, status = sys.argv[3], sys.argv[4]
    stage = _stage(sid)
    if status == "pending":
        _reset([sid], "显式重置；下游必须重新核对")
    elif status == "failed":
        if len(sys.argv) > 6 and (stage.get("attempt") or {}).get("run_id") != sys.argv[6]:
            raise ValueError("执行身份已变化，不覆盖其他运行状态")
        stage["status"] = status
        stage["failed_at"] = time.strftime("%Y-%m-%d %H:%M:%S")
        stage["error"] = (sys.argv[5] if len(sys.argv) > 5 else "")[:300]
        if stage.get("attempt"):
            stage["attempt"]["outcome"] = "failed"
    elif status == "done":
        if stage.get("status") == "running":
            raise ValueError("运行阶段只能由本次 finish 回执完成")
        verdict, reasons = _assessment(sid)
        if verdict != "REUSABLE":
            raise ValueError("校验不能补造执行来源: " + verdict + "; " + "; ".join(reasons))
        stage["status"] = "done"
        for key in ("failed_at", "error", "invalidated_reason"):
            stage.pop(key, None)
    else:
        raise ValueError("未知状态: " + status)
    _save()

elif cmd == "export_env":
    for k, v in data.get("env", {}).items():
        print(f"{k}\t{v}")

elif cmd == "workdir":
    out(data.get("workdir", gdir))
PYEOF
  )
}

# ---------- 阶段执行 ----------
run_stage() {
  local game="$1" sid="$2"
  local jf="${SCRIPT_DIR}/${game}/pipeline.json"
  local log="${SCRIPT_DIR}/${game}/pipeline.log"

  # 装机前轮次门禁（P4）：同一功能连续 3 轮无效 ⇒ 拒绝装机阶段（exit 3，除非 STAGE_NEXT_FORCE=1）
  gate_before_stage "$game" "$sid"

  # 前置检查
  if ! json_py "$jf" check_prereq "$sid"; then
    die "阶段 ${sid} 前置未满足（顺序执行是铁律；确需重跑请先 reset 前置阶段）"
  fi

  # 上游链路陈旧度门禁（防旧产物直装）：任一祖先阶段的产物/其上游快照与现状
  # 不符（如改了 Mod 源码没重编 so、换了 so 没重打 APK），本阶段拒绝执行
  if ! json_py "$jf" check_stale "$sid"; then
    die "阶段 ${sid} 上游链路已过期：旧产物直装风险。先重跑上游（reset <上游阶段> 后 next 连跑），不要绕过。"
  fi

  local stage_json workdir
  stage_json="$(json_py "$jf" stage_info "$sid")" || die "stage_info 失败"
  workdir="$(json_py "$jf" workdir)"
  workdir="${workdir%$'\r'}"   # Windows: python 输出 CRLF，命令替换只去 LF
  [ -d "$workdir" ] || die "workdir 不存在: ${workdir}"

  local command
  command="$(printf '%s' "$stage_json" | python3 -c 'import json,sys; print(json.load(sys.stdin).get("command","true"))')"
  command="${command%$'\r'}"   # Windows: 同上，否则 bash -c 收到带 CR 的命令

  # env 展开（来自 json 的 env 字段）
  while IFS=$'\t' read -r k v; do
    [ -n "$k" ] && export "$k=$v"
  done <<ENV
$(json_py "$jf" export_env)
ENV

  # preflight 机器关（阶段可声明 preflight 文件列表：执行命令前先过语法/格式检查）
  local pf_files pf_one
  pf_files="$(printf '%s' "$stage_json" | python3 -c 'import json,sys
files = json.load(sys.stdin).get("preflight", [])
print("\n".join(files))')"
  if [ -n "$pf_files" ]; then
    echo "▶ preflight 机器关（阶段声明文件，执行前先检查）"
    local pf_args=()
    while IFS= read -r pf_one; do
      pf_one="${pf_one%$'\r'}"   # Windows: preflight 列表带 CRLF，CR 会让 [ -f ] 判缺失
      [ -n "$pf_one" ] || continue
      case "$pf_one" in
        /*) pf_args+=("$pf_one") ;;
        *)  pf_args+=("${workdir}/${pf_one}") ;;
      esac
    done <<PFEOF
$pf_files
PFEOF
    if ! bash "${COMMON_DIR}/preflight.sh" "${pf_args[@]}"; then
      json_py "$jf" set_status "$sid" failed "preflight 机器关未通过（语法/格式错误，修复后重跑）"
      die "阶段 ${sid} preflight 未通过：改动的脚本/配置有语法或格式错误，先修复再执行。"
    fi
  fi

  json_py "$jf" check_device "$sid" || die "设备身份或当前会话占用不满足，未执行阶段命令"
  local run_id
  run_id="$(json_py "$jf" begin "$sid")" || die "执行前输入或完成条件不满足，阶段命令未运行"
  run_id="${run_id%$'\r'}"

  {
    echo ""
    echo "${LOG_SEP}"
    echo "[$(date '+%Y-%m-%d %H:%M:%S')] [${game}] stage=${sid} 开始"
    echo "命令: ${command}"
    echo "目录: ${workdir}"
  } >> "$log"

  echo "▶ 执行阶段 [${sid}]（日志: ${log}）"

  # 执行（stdout/stderr 同步入日志与终端）
  if ( cd "$workdir" && bash -c "$command" ) >> "$log" 2>&1; then
    echo "  命令执行成功，开始产物校验…"
  else
    local rc=$?
    json_py "$jf" set_status "$sid" failed "命令退出码 ${rc}（详见日志尾部）" "$run_id" || die "命令失败且状态无法写入；先核对本次副作用，禁止盲目重试"
    {
      echo "[$(date '+%Y-%m-%d %H:%M:%S')] [${game}] stage=${sid} 命令失败 rc=${rc}"
      echo "${LOG_SEP}"
    } >> "$log"
    tail -15 "$log"
    die "阶段 ${sid} 命令失败（rc=${rc}）。失败即停：读日志定位原因，修复后 reset 重跑；禁止换命令绕过。"
  fi

  # 产物校验
  if json_py "$jf" verify "$sid" --fresh; then
    json_py "$jf" finish "$sid" "$run_id" || die "输入证据或完成状态写入失败；不宣称完成，也不自动重放操作"
    {
      echo "[$(date '+%Y-%m-%d %H:%M:%S')] [${game}] stage=${sid} 完成（校验通过）"
      echo "${LOG_SEP}"
    } >> "$log"
    echo "✅ 阶段 [${sid}] 完成"
    echo "下一步: bash 04_scripts/pipeline.sh ${game} next"
  else
    json_py "$jf" set_status "$sid" failed "产物校验未通过（详见上方校验输出）" "$run_id" || die "校验失败且状态无法写入；先核对本次执行结果"
    {
      echo "[$(date '+%Y-%m-%d %H:%M:%S')] [${game}] stage=${sid} 校验失败"
      echo "${LOG_SEP}"
    } >> "$log"
    die "阶段 ${sid} 产物校验失败。失败即停：核对产物路径/标签是否正确。"
  fi
}

# ---------- 主流程 ----------
main() {
  [ $# -ge 2 ] || { usage; exit 1; }
  self_check

  local game="$1" action="$2"
  local jf="${SCRIPT_DIR}/${game}/pipeline.json"
  [ -f "$jf" ] || die "游戏未注册: ${game}（缺 ${jf}）。已注册: $(list_games | tr '\n' ' ')。新游戏管线按 _common/stages.md 的阶段定义生成。"

  case "$action" in
    status)
      local brief=0
      [ "${3:-}" = "--brief" ] && brief=1
      if [ "${brief}" = 0 ]; then
        pin_constraints "$game"
        echo ""
        json_py "$jf" status
        echo ""
        ledger_summary "$game"
      else
        json_py "$jf" status --brief
      fi
      ;;
    plan)
      json_py "$jf" plan || die "只读规划失败"
      ;;
    next)
      local sid rc i=0 loop=1
      case "${3:-}" in
        --loop|-n) loop="${4:-0}" ;;
        "") ;;
        *) die "用法: pipeline.sh ${game} next [--loop N]" ;;
      esac
      case "$loop" in ''|*[!0-9]*) die "用法: pipeline.sh ${game} next [--loop N]（N 为正整数）" ;; esac
      [ "$loop" -ge 1 ] || die "用法: pipeline.sh ${game} next [--loop N]（N 为正整数）"
      while [ "$i" -lt "$loop" ]; do
        i=$((i + 1))
        json_py "$jf" reconcile || die "续跑前有效性核验未通过"
        if sid="$(json_py "$jf" get_next)"; then
          sid="${sid%$'\r'}"
        else
          rc=$?
          if [ "$rc" -eq 10 ]; then
            echo "无待执行阶段；此结果不代表验收或交付通过，请用 plan 核对证据。"
            break
          fi
          die "无法选择下一阶段；先核对失败或运行中的记录"
        fi
        if [ "$loop" -gt 1 ]; then
          echo ""
          echo "──── next --loop ${i}/${loop} ────"
        fi
        echo "下一阶段: ${sid}"
        run_stage "$game" "$sid"
        if [ "$loop" -gt 1 ]; then
          echo "──── pipeline.log 尾 ${TAIL_LINES} 行 ────"
          tail -n "$TAIL_LINES" "${SCRIPT_DIR}/${game}/pipeline.log"
        fi
      done
      ;;
    run)
      [ $# -ge 3 ] || die "用法: pipeline.sh ${game} run <stage_id>"
      run_stage "$game" "$3"
      ;;
    reset)
      [ $# -ge 3 ] || die "用法: pipeline.sh ${game} reset <stage_id>"
      json_py "$jf" set_status "$3" pending || die "状态回退失败"
      echo "已回退 [${3}] 及依赖它的下游 → pending；历史执行来源保留"
      ;;
    verify)
      [ $# -ge 3 ] || die "用法: pipeline.sh ${game} verify <stage_id> [--set]"
      if json_py "$jf" verify "$3"; then
        if [ "${4:-}" = "--set" ]; then
          json_py "$jf" set_status "$3" done || die "缺少可复用执行证据，不能以校验补造来源"
          echo "✅ 已按原执行证据恢复 [${3}] → done（未重写构建来源）"
        fi
      else
        die "阶段 ${3} 产物校验未通过（--set 未生效）"
      fi
      ;;
    log)
      local logf="${SCRIPT_DIR}/${game}/pipeline.log" ln
      ln="${3:-$TAIL_LINES}"
      case "$ln" in ''|*[!0-9]*) die "用法: pipeline.sh ${game} log [N]" ;; esac
      [ -f "$logf" ] || die "无日志: ${logf}（本游戏尚无阶段执行记录）"
      echo "──── pipeline.log 尾 ${ln} 行 ────"
      tail -n "$ln" "$logf"
      ;;
    rounds)
      print_matrix "$game"
      ;;
    round)
      [ $# -ge 4 ] || die "用法: pipeline.sh ${game} round <功能#> <有效|无效|未测> [改动摘要]"
      ledger_round "$game" "$3" "$4" "${5:-}"
      ;;
    gate)
      [ $# -ge 3 ] || die "用法: pipeline.sh ${game} gate <stage_id>  # 只跑装机前轮次门禁，不执行阶段"
      gate_before_stage "$game" "$3"
      echo "✅ 轮次门禁：阶段 [${3}] 未被拦（无功能连续 3 轮无效）"
      ;;
    *)
      usage; die "未知动作: ${action}"
      ;;
  esac
}

main "$@"
