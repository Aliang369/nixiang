#!/usr/bin/env bash
# git_push_main.sh —— 白名单归档后的快速推送；只在临时网络故障时重试。
# source 04_scripts/_common/git_push_main.sh && push_main main [--attempts N] [--wait S]
# 默认最多两次实际推送，间隔 2 秒。PUSH_ROUTES 指定通道顺序，按尝试次数轮换。
# --selftest 才逐条执行远端探测；正常成功以 Git 的回执为准。
# 0 已推或无需推送；1 未推送；2 参数错误；3 历史分叉或协调冲突。
# Windows 不保证 Git 能执行 pre-push；内联检查和钩子复用 push_preflight.py。
# 直接执行防护（2026-12-02 山海幻境收尾实测）：本文件是**可 source 的库**，脚本体只定义函数；
# `bash git_push_main.sh` 会瞬间 rc=0 且零输出，容易被误读成「已推送」。直接执行时明确报错。
if [[ "${BASH_SOURCE[0]:-}" == "$0" ]]; then
  echo "错误: git_push_main.sh 是可 source 的库，直接执行不会推送任何东西。" >&2
  echo "  推送:   source 04_scripts/_common/git_push_main.sh && push_main main" >&2
  echo "  体检:   source 04_scripts/_common/git_push_main.sh && push_main --selftest" >&2
  exit 2
fi

_pg_log() { [ "${PUSH_QUIET:-0}" = "1" ] || echo "[push] $*"; }

# 所有 git 调用共用的传输层参数（耐慢 + HTTP/1.1 抗代理抖动）。
# 低速阈值必须**非 0**：`lowSpeedLimit=0` = 不做低速判定（`lowSpeedTime` 随之失效），
# 代理一挂就会把单条通道挂满（v2.1 曾设 0/600 ⇒ 实测单轮卡 17 分钟）。默认 1000 B/s × 60 s。
_PG_LOWSPEED_LIMIT="${PUSH_HTTP_LOWSPEED_LIMIT:-1000}"
_PG_LOWSPEED_TIME="${PUSH_HTTP_LOWSPEED_TIME:-60}"
_PG_GIT_OPTS=( -c http.version=HTTP/1.1 \
               -c "http.lowSpeedLimit=${_PG_LOWSPEED_LIMIT}" \
               -c "http.lowSpeedTime=${_PG_LOWSPEED_TIME}" \
               -c http.postBuffer=524288000 )
_PG_SSH_OPTS="-o BatchMode=yes -o ConnectTimeout=8 -o ServerAliveInterval=10 -o ServerAliveCountMax=3"
_PG_SSH22=""
_PG_SSH443="-p 443 -o Hostname=ssh.github.com"

# gh token（HTTPS 通道用；只取一次并缓存）
_pg_token() {
  if [ -z "${_PG_TOKEN:-}" ]; then
    if command -v gh >/dev/null 2>&1; then _PG_TOKEN="$(gh auth token 2>/dev/null || true)"; fi
  fi
  printf '%s' "${_PG_TOKEN:-}"
}

# origin 是 SSH 形态时，HTTPS 通道必须把它改写成 HTTPS —— 否则 `-c http.proxy` /
# `-c credential.helper` 对 SSH 传输完全无效，本通道退化成「再试一次 SSH」（见头部 v2.2）。
# $1 = 远端 URL（显式传入以便单测，不传则空 ⇒ 输出空）；stdout = 单个 git `-c` 值，无需改写时为空。
_pg_https_insteadof_cfg() {
  local url="${1:-}" host path
  case "$url" in
    git@*:*)     host="${url#git@}"; host="${host%%:*}"; path="${url#*:}" ;;
    ssh://git@*) path="${url#ssh://git@}"; host="${path%%/*}"; path="${path#*/}" ;;
    *) return 0 ;;
  esac
  [ -n "$host" ] && [ -n "$path" ] || return 0
  printf 'url.https://%s/%s.insteadOf=%s' "$host" "$path" "$url"
}

# 当前 origin 的改写配置（origin 读不到 / 已是 HTTPS 时输出空）。
_pg_origin_insteadof_cfg() {
  _pg_https_insteadof_cfg "$(git remote get-url origin 2>/dev/null || true)"
}

# 内联 credential helper（用 gh token 当密码）；无 token 时输出空 ⇒ 不注入 helper。
# **引号只能写普通双引号，绝不能转义成 `\"`**：转义后 git 收到的那一行是 `"password=…`，
# 键名带了引号 ⇒ git 认为没有 password，转而去交互式索要密码，无 tty 时报
# `could not read Password for 'https://x-access-token@github.com'`
# （2026-10-16 实测 A/B：`\"` 形态 rc=128，普通引号形态 rc=0）。
# 之所以不易发现：探测用 `ls-remote`，而本仓是公开仓库 ⇒ 匿名即可通过探测，
# 只有真正需要认证的 push 才暴露（v2.1 因 HTTPS 通道压根没走通，这个坑一直没被踩到）。
_pg_cred_helper() {
  local tok
  tok="$(_pg_token)"
  [ -n "$tok" ] || return 0
  printf '!f(){ echo username=x-access-token; echo "password=%s"; };f' "$tok"
}

# 统一执行器：跑一条命令，**只把 stderr 收进 $_PG_LAST_ERR**（push/ls-remote 的正常进度都走 stderr，
# 故 err 非空 ≠ 失败；成败一律看返回码），并原样把返回码传出去。
_pg_exec() {
  local out rc=0
  out="$(LC_ALL=C GIT_TERMINAL_PROMPT=0 "$@" 2>&1 >/dev/null)" || rc=$?
  # Git 的真正原因通常在末两行提示之前；只公开分类，不打印远端 URL 或认证信息。
  case "$out" in
    *non-fast-forward*|*'fetch first'*|*'Updates were rejected'*|*'stale info'*) _PG_LAST_ERR=diverged ;;
    *'Permission denied'*|*'Authentication failed'*|*'access denied'*|*'could not read Username'*|*'returned error: 40'[13]*|*'Host key verification failed'*) _PG_LAST_ERR=denied ;;
    *'[rejected]'*|*'[remote rejected]'*|*'PREFLIGHT=FAIL'*|*'pre-receive hook declined'*) _PG_LAST_ERR=rejected ;;
    *'Could not resolve'*|*'could not resolve'*|*'Temporary failure in name resolution'*|*'Connection timed out'*|*'Connection reset'*|*'Connection refused'*|*'Connection closed'*|*'connection reset'*|*'timed out'*|*'Failed to connect'*|*'Network is unreachable'*|*'remote end hung up'*|*'unexpected disconnect'*|*'early EOF'*|*'returned error: 50'[0234]*|*'curl 28 '*|*'curl 56 '*) _PG_LAST_ERR=network ;;
    *) _PG_LAST_ERR=unknown ;;
  esac
  return "$rc"
}

# 统一的「跑一条通道」：$1=route $2=branch $3=probe|push
# probe 用 `git ls-remote --heads origin <branch>` —— 与 push 走**完全相同**的认证/DNS/代理路径。
_pg_run_route() {
  local route="$1" branch="$2" mode="$3" proxy helper
  _PG_LAST_ERR=""
  case "$route" in
    ssh22|ssh443)
      local ssho="$_PG_SSH22"
      [ "$route" = "ssh443" ] && ssho="$_PG_SSH443"
      if [ "$mode" = "probe" ]; then
        _pg_exec git "${_PG_GIT_OPTS[@]}" -c core.sshCommand="ssh $ssho $_PG_SSH_OPTS" \
          ls-remote --heads origin "$branch"
      else
        _pg_exec git "${_PG_GIT_OPTS[@]}" -c core.sshCommand="ssh $ssho $_PG_SSH_OPTS" \
          push origin "refs/heads/$branch:refs/heads/$branch"
      fi
      return $?;;
    https-proxy|https-direct)
      proxy="${HTTPS_PROXY:-${https_proxy:-http://127.0.0.1:7897}}"
      [ "$route" = "https-direct" ] && proxy=""
      helper="$(_pg_cred_helper)"
      # SSH 形态的 origin 必须改写成 HTTPS，否则本通道的代理/凭证参数对 SSH 传输无效（见头部 v2.2）。
      # `rw` 可能为空数组 ⇒ 一律用 ${rw[@]+"${rw[@]}"} 展开（bash 3.2 + set -u 下裸展开会报错）。
      local rw=() cfg
      cfg="$(_pg_origin_insteadof_cfg)"
      [ -n "$cfg" ] && rw=( -c "$cfg" )
      if [ -n "$proxy" ]; then
        if [ "$mode" = "probe" ]; then
          _pg_exec git "${_PG_GIT_OPTS[@]}" ${rw[@]+"${rw[@]}"} -c http.proxy="$proxy" \
            -c credential.helper= -c credential.helper="$helper" ls-remote --heads origin "$branch"
        else
          _pg_exec git "${_PG_GIT_OPTS[@]}" ${rw[@]+"${rw[@]}"} -c http.proxy="$proxy" \
            -c credential.helper= -c credential.helper="$helper" push origin "refs/heads/$branch:refs/heads/$branch"
        fi
      else
        if [ "$mode" = "probe" ]; then
          _pg_exec env -u HTTPS_PROXY -u https_proxy -u HTTP_PROXY -u http_proxy -u ALL_PROXY -u all_proxy \
            git "${_PG_GIT_OPTS[@]}" ${rw[@]+"${rw[@]}"} -c http.proxy= \
            -c credential.helper= -c credential.helper="$helper" \
            ls-remote --heads origin "$branch"
        else
          _pg_exec env -u HTTPS_PROXY -u https_proxy -u HTTP_PROXY -u http_proxy -u ALL_PROXY -u all_proxy \
            git "${_PG_GIT_OPTS[@]}" ${rw[@]+"${rw[@]}"} -c http.proxy= \
            -c credential.helper= -c credential.helper="$helper" \
            push origin "refs/heads/$branch:refs/heads/$branch"
        fi
      fi
      return $?;;
    *) _PG_LAST_ERR="未知通道 $route"; return 1;;
  esac
}

# 未配置镜像时必须 return 1（不能 0）：否则调用方把「没配镜像」当成「镜像已落盘」。
_pg_mirror_push() {  # $1 = 分支
  [ -n "${PUSH_MIRROR_DIR:-}" ] || return 1
  if git push "$PUSH_MIRROR_DIR" "$1" >/dev/null 2>&1; then
    _pg_log "MIRROR_OK dir=${PUSH_MIRROR_DIR}（不依赖网络，提交已落盘）"
    return 0
  fi
  _pg_log "MIRROR_FAIL dir=${PUSH_MIRROR_DIR}（检查该路径是否裸仓且可写）"
  return 1
}

# 本地相对跟踪引用的待推提交数（0 = 没东西要推；-1 = 算不出来）
_pg_pending_count() {  # $1 = 分支
  git rev-list --count "origin/$1..$1" 2>/dev/null || echo "-1"
}

# ── 推送前门禁（v2.3，2026-11-25）────────────────────────────────────────────
# 平台判定沿用 env.sh 的 NIXIANG_HOST（win/mac/linux）；未 source env.sh 时用 uname 兜底。
# 用途：① 日志写明哪台机器跑的 ② Win 侧一眼看出「门禁不是钩子跑的是 push_main 跑的」。
_pg_host() {
  if [ -n "${NIXIANG_HOST:-}" ]; then printf '%s' "$NIXIANG_HOST"; return 0; fi
  case "$(uname -s 2>/dev/null || echo unknown)" in
    Darwin)               printf 'mac' ;;
    MINGW*|MSYS*|CYGWIN*) printf 'win' ;;
    Linux)                printf 'linux' ;;
    *)                    printf 'unknown' ;;
  esac
}

_pg_preflight_gate() {
  NX_PUSH_CHECK=""
  if [ "${PUSH_SKIP_PREFLIGHT:-0}" = 1 ]; then
    echo '[push] 已跳过内联 preflight（PUSH_SKIP_PREFLIGHT=1），不复用回执' >&2
    return 0
  fi
  NX_PUSH_CHECK=$(PYTHONUTF8=1 python3 -B 04_scripts/_common/push_preflight.py --branch "$1") || return 1
  _pg_log "PREFLIGHT=PASS route=inline"
}

_pg_pending() {
  [ "$1" = main ] || return 0
  PYTHONUTF8=1 python3 -B 04_scripts/_common/workspace_coord.py pending "$2"
}

_pg_usage() {
  echo "[push] 用法：push_main [<branch>] [--attempts N] [--wait S] [--quiet] [--selftest]"
  echo "[push] 环境：PUSH_MAX_ATTEMPTS(2) PUSH_WAIT_SECS(2) PUSH_ROUTES(白名单) PUSH_MIRROR_DIR(本地裸仓)"
  echo "[push]       PUSH_HTTP_LOWSPEED_LIMIT(1000) PUSH_HTTP_LOWSPEED_TIME(60)"
  echo "[push]       PUSH_SKIP_PREFLIGHT(1=跳过推送前门禁，仅应急)"
}

# 通道体检：逐条真实探测并打印错误（诊断用，read-only，不推送）
push_selftest() {
  local branch="main" route ok=0 cfg
  [ $# -ge 1 ] && branch="$1"
  echo "[push] === 四通道体检（ls-remote，read-only）==="
  cfg="$(_pg_origin_insteadof_cfg)"
  if [ -n "$cfg" ]; then
    echo "[push] HTTPS 通道改写：已配置"
    echo "[push]   （origin 是 SSH 形态；没这一行时 https-* 通道会退化成「再试一次 SSH」）"
  else
    echo "[push] HTTPS 通道改写：无需（origin 已是 HTTPS 形态）"
  fi
  for route in $(printf '%s' "${PUSH_ROUTES:-ssh22,ssh443,https-proxy,https-direct}" | tr ',' ' '); do
    if _pg_run_route "$route" "$branch" probe; then
      echo "[push]   $route  OK"; ok=$((ok + 1))
    else
      echo "[push]   $route  FAIL  ${_PG_LAST_ERR:-（无错误输出）}"
    fi
  done
  echo "[push] 可用通道 $ok/4"
  [ "$ok" -gt 0 ] || return 1
  return 0
}

push_main() {
  local branch=main attempts="${PUSH_MAX_ATTEMPTS:-2}" wait_s="${PUSH_WAIT_SECS:-2}"
  local i=0 route pending head selftest=0 mirror_ok=0 NX_PUSH_CHECK='' PUSH_QUIET="${PUSH_QUIET:-0}"
  local -a routes
  # 诊断不需要仓库写锁。其他调用在仓库根协调，不依赖当前子目录。
  if [ "${NX_GIT_HELD:-0}" != 1 ]; then
    local coord
    coord="$(git --no-pager rev-parse --show-toplevel)"/04_scripts/_common/workspace_coord.py || return 1
    case " $* " in *' --selftest '*) push_selftest; return $? ;; esac
    PYTHONUTF8=1 python3 -B "$coord" git -- bash -c \
      'source 04_scripts/_common/git_push_main.sh && push_main "$@"' _ "$@"
    return $?
  fi
  while [ $# -gt 0 ]; do
    case "$1" in
      --attempts) [ $# -ge 2 ] || { _pg_usage; return 2; }; attempts="$2"; shift 2 ;;
      --wait) [ $# -ge 2 ] || { _pg_usage; return 2; }; wait_s="$2"; shift 2 ;;
      --quiet) PUSH_QUIET=1; shift ;;
      --selftest) selftest=1; shift ;;
      -*) _pg_usage; return 2 ;;
      *) branch="$1"; shift ;;
    esac
  done
  if [ "$selftest" = 1 ]; then push_selftest "$branch"; return $?; fi
  case "$attempts" in ''|0*|*[!0-9]*) _pg_usage; return 2 ;; esac
  case "$wait_s" in ''|*[!0-9]*) _pg_usage; return 2 ;; esac
  IFS=, read -r -a routes <<< "${PUSH_ROUTES:-ssh22,ssh443,https-proxy,https-direct}"
  [ "${#routes[@]}" -gt 0 ] || return 2
  for route in "${routes[@]}"; do
    case "$route" in ssh22|ssh443|https-proxy|https-direct) ;; *) _pg_usage; return 2 ;; esac
  done
  if [ "$(git --no-pager branch --show-current)" != "$branch" ] || [ -z "$branch" ]; then
    echo '[push] PUSH_RESULT=WRONG_BRANCH 当前分支与目标不一致'; return 1
  fi
  head=$(git --no-pager rev-parse --verify HEAD) || return 1
  pending=$(_pg_pending_count "$branch")
  if [ "$pending" != -1 ] && ! git --no-pager merge-base --is-ancestor "origin/$branch" "$head"; then
    _pg_pending "$branch" clear || return 1
    echo '[push] PUSH_RESULT=DIVERGED 远端已前进，停止自动操作'; return 3
  fi
  _pg_pending "$branch" clear || return 1
  if [ "$pending" = 0 ]; then
    _pg_log 'PUSH_RESULT=NOTHING_TO_PUSH（本地跟踪引用一致，未联网）'; return 0
  fi
  export NX_PUSH_CHECK
  _pg_preflight_gate "$branch" || { echo '[push] PUSH_RESULT=PREFLIGHT_FAILED'; return 1; }
  _pg_mirror_push "$branch" && mirror_ok=1
  while [ "$i" -lt "$attempts" ]; do
    route=${routes[$((i % ${#routes[@]}))]}
    i=$((i + 1))
    if [ "$(git --no-pager rev-parse --verify "refs/heads/$branch")" != "$head" ]; then
      echo '[push] PUSH_RESULT=CHANGED 推送范围已改变，停止'; return 1
    fi
    if _pg_run_route "$route" "$branch" push; then
      _pg_log "PUSH_RESULT=OK route=$route attempts=$i commit=$head"; return 0
    fi
    case "${_PG_LAST_ERR:-unknown}" in
      diverged) echo '[push] PUSH_RESULT=DIVERGED 禁止强推，先协调远端变化'; return 3 ;;
      network) ;;
      *) echo "[push] PUSH_RESULT=STOP reason=${_PG_LAST_ERR:-unknown}，不自动重试"; return 1 ;;
    esac
    if [ "$i" -lt "$attempts" ]; then
      _pg_log "网络暂时不可用，${wait_s}s 后重试（${i}/${attempts}）"
      sleep "$wait_s" || return 1
    fi
  done
  if [ "$branch" = main ] && _pg_pending main "$head"; then
    echo "[push] PUSH_RESULT=PENDING commit=$head attempts=$i mirror=$mirror_ok 已本地提交，待推送"
  else
    echo '[push] PUSH_RESULT=FAIL 未登记补推，请手动确认'
  fi
  return 1
}
