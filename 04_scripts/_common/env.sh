# nixiang shared env — source from other _common scripts
# shellcheck shell=bash
#
# 2026-10-01 双机协作：本文件同时服务 mac 与 win(Git Bash)。
#   改动必须保持 bash 3.2 兼容（mac 侧 bash 是 3.2.57）：
#   不要用 mapfile / readarray / declare -A / local -n / ${v^^} / ;;& / &>>。
#   改动后两台机器都要跑：bash 04_scripts/_common/preflight.sh 04_scripts/_common/env.sh

# --- 环境自愈（2026-12-01 实测）-----------------------------------------------
# AI 会话 / python 子进程里跑脚本时，exec 环境可能缺 HOME 且 PATH 里没有 /sbin：
#   缺 HOME ⇒ SDK 默认路径前少一级用户目录（`$HOME` 为空），build-tools
#             三项（BUILD_TOOLS/ZIPALIGN/APKSIGNER）解析为空；
#   缺 /sbin ⇒ `md5` 直接 command not found，依赖它的校验静默拿到空哈希（假 PASS）。
# 登录 shell 里两者都正常（md5 在 /sbin，登录 PATH 自带），故只在此处自愈，
# 各脚本的 `md5 -q` / `${HOME}/...` 调用写法一律不动。
if [ -z "${HOME:-}" ]; then
  _h="$(getent passwd "$(id -un)" 2>/dev/null | cut -d: -f6)"
  [ -n "$_h" ] || _h="$(dscl . -read "/Users/$(id -un)" NFSHomeDirectory 2>/dev/null | awk '{print $2}')"
  [ -n "$_h" ] || _h="$(cd ~ 2>/dev/null && pwd -P)"
  if [ -n "$_h" ] && [ -d "$_h" ]; then HOME="$_h"; export HOME; fi
  unset _h
fi
if ! command -v md5 >/dev/null 2>&1 && [ -x /sbin/md5 ]; then
  PATH="/sbin:/usr/sbin:$PATH"
  export PATH
fi
NIXIANG_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
export NIXIANG_ROOT

# --- 主机判定（双机协作 2026）---
case "$(uname -s 2>/dev/null || echo unknown)" in
  Darwin)               NIXIANG_HOST=mac ;;
  MINGW*|MSYS*|CYGWIN*) NIXIANG_HOST=win ;;
  Linux)                NIXIANG_HOST=linux ;;
  *)                    NIXIANG_HOST=unknown ;;
esac
export NIXIANG_HOST

# --- 路径转换 helper（双机 2026-10-04）---
# 把 POSIX 路径转成"交给原生 Windows 程序"用的形式。mac 上没有 cygpath，直接原样
# 返回；win 上 cygpath 也必须用 command -v 守护（不能无条件调）。
# 为什么需要它：脚本一旦 `export MSYS_NO_PATHCONV=1`（为了阻止 Git Bash 擅自改写
# 传给 adb.exe / java.exe 的参数），argv 里的 POSIX 路径就会被原生程序当成
# 当前盘根路径 —— 典型报错：java FileNotFoundException: \e\nixiang\...
# 或 python FileNotFoundError: '\tmp\trash_paths.XXXXXX'。
nixiang_win_path() {
  if command -v cygpath >/dev/null 2>&1; then
    cygpath -m "$1"
  else
    printf '%s' "$1"
  fi
}

# Prefer brew python3.11 for RE libs (pycryptodome/xxtea/keystone/yara)
# Git Bash 没有 brew，用 PATH 上的 python3（winget 装的 Python 3.11）。
if [ "$NIXIANG_HOST" = "win" ]; then
  # --- 2026-10-04 双机：`python3.11` 垫片 ---
  # 全仓 43 个 .sh 里共 81 处直接调 `python3.11`（mac 侧由 brew 提供，带
  # pycryptodome/xxtea/keystone/yara）。Windows 上没有这个命令名，那些脚本
  # 全部 command not found。改 81 处会动 43 个文件、且与 mac 侧大范围冲突，
  # 因此改为把一个垫片目录前置进 PATH：81 处一行不改，mac 侧永不进这个分支。
  # 垫片本体 = 04_scripts/_common/win_shims/python3.11（按"真导入"打分挑
  # 可用 python，并透明转发 argv/stdin/退出码）。
  # 不 source env.sh 的脚本看不到这个前置，需要机器级安装：
  #   bash 04_scripts/_common/win_shims/install_win_shims.sh
  NIXIANG_SHIM_DIR="$NIXIANG_ROOT/04_scripts/_common/win_shims"
  if [ -d "$NIXIANG_SHIM_DIR" ]; then
    case ":$PATH:" in
      *":$NIXIANG_SHIM_DIR:"*) : ;;
      *) PATH="$NIXIANG_SHIM_DIR:$PATH" ;;
    esac
  fi
  export NIXIANG_SHIM_DIR PATH
  # 2026-10-01 双机协作实测修正：%LOCALAPPDATA%\Microsoft\WindowsApps\ 下的
  # python3.exe 是 App Execution Alias 存根（0 字节 ReparsePoint），执行它会弹
  # Microsoft Store、退出码 9009、`--version` 无输出。旧写法 `command -v python3`
  # 恰好命中它，于是 NIXIANG_PYTHON 不可用 —— 而下面的 `${NIXIANG_PYTHON:-...}`
  # 兜底是 macOS 路径，在 Win 上救不回来。
  # 逐个候选解析，跳过落在 WindowsApps 下的那个；都没有就留空（比指向存根好）。
  NIXIANG_PYTHON=""
  for _pc in python3 python python3.11 python3.12; do
    _pv="$(command -v "$_pc" 2>/dev/null || true)"
    [ -n "$_pv" ] || continue
    case "$_pv" in
      *Microsoft/WindowsApps/*)    continue ;;
      *Microsoft\\WindowsApps\\*)  continue ;;
    esac
    NIXIANG_PYTHON="$_pv"
    break
  done
  unset _pc _pv
  export NIXIANG_PYTHON
  # 2026-10-27 双机：win 下 python3 默认按 ANSI 代码页(cp936)写 stdout，凡是
  # `python3 ... | grep '<中文>'` 的脚本都会编码错位 —— grep 把输出判成 binary，
  # 中文模式匹配恒失败（实测 run_audit_tests.sh 第 5 步把 250 个加固缺口报成 0）。
  # 统一强制 UTF-8；mac 侧本来默认 UTF-8，不受影响。
  export PYTHONUTF8=1
  export PYTHONIOENCODING=utf-8
elif [ -x /opt/homebrew/bin/python3.11 ]; then
  export NIXIANG_PYTHON=/opt/homebrew/bin/python3.11
else
  export NIXIANG_PYTHON="$(command -v python3)"
fi

# Android SDK build-tools (zipalign / apksigner) — not always on PATH
# Win 上它们是 zipalign.exe / apksigner.bat，而 bash 的 [ -x ] / [ -f ] 不做扩展名
# 补全，必须显式带扩展名判定；否则 SDK 装好了也解析不到（旧写法在 Win 上恒为假）。
# 另外：可执行时 MSYS 会自动补 .exe，所以 NIXIANG_ZIPALIGN 仍可给无扩展名路径，
# 但这里显式解析到真实文件，便于 -x 校验与日志可读。
_resolve_build_tools() {
  local sdk _default_sdk
  if [ "$NIXIANG_HOST" = "win" ]; then
    _default_sdk="${LOCALAPPDATA:-$HOME/AppData/Local}/Android/Sdk"
  else
    _default_sdk="$HOME/Library/Android/sdk"
  fi
  sdk="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$_default_sdk}}"
  local preferred=(36.0.0 35.0.0 34.0.0)
  local v dir
  if [ ! -d "$sdk/build-tools" ]; then
    return 1
  fi
  for v in "${preferred[@]}"; do
    dir="$sdk/build-tools/$v"
    if [ -x "$dir/zipalign" ] || [ -x "$dir/zipalign.exe" ]; then
      echo "$dir"
      return 0
    fi
  done
  # newest directory name
  dir="$(ls -1 "$sdk/build-tools" 2>/dev/null | sort -V | tail -1)"
  if [ -n "$dir" ] && { [ -x "$sdk/build-tools/$dir/zipalign" ] || [ -x "$sdk/build-tools/$dir/zipalign.exe" ]; }; then
    echo "$sdk/build-tools/$dir"
    return 0
  fi
  return 1
}

NIXIANG_BUILD_TOOLS="$(_resolve_build_tools || true)"
export NIXIANG_BUILD_TOOLS

if [ -n "${NIXIANG_BUILD_TOOLS:-}" ]; then
  _za="$NIXIANG_BUILD_TOOLS/zipalign"
  [ -x "$_za" ] || _za="$NIXIANG_BUILD_TOOLS/zipalign.exe"
  _as="$NIXIANG_BUILD_TOOLS/apksigner"
  # Win 上 apksigner 只有 apksigner.bat，而 MSYS 对 .bat 的 [ -x ] 恒为假（实测
  # zipalign.exe -x=yes / apksigner.bat -x=no,-f=yes），故这里一律用 [ -f ] 判定；
  # 用 [ -x ] 会退回无扩展名路径，脚本里再 [-x] 校验就报 missing apksigner。
  [ -f "$_as" ] || _as="$NIXIANG_BUILD_TOOLS/apksigner.bat"
  [ -f "$_as" ] || _as="$NIXIANG_BUILD_TOOLS/apksigner.exe"
  export NIXIANG_ZIPALIGN="$_za"
  export NIXIANG_APKSIGNER="$_as"
  unset _za _as
else
  export NIXIANG_ZIPALIGN="$(command -v zipalign || true)"
  export NIXIANG_APKSIGNER="$(command -v apksigner || true)"
fi

# ===== R8（注入 dex 混淆用，2026-11-10）=====
# build-tools 里只有 d8；`d8 --release` 只去调试信息、**不做混淆**，混淆引擎在
# cmdline-tools 的 r8.jar 里。11 个 `*_build_dex.sh` 都要用，故解析一次放这里，
# 各脚本读 NIXIANG_R8_JAR，不要各写一份探测逻辑。
NIXIANG_R8_JAR=""
_sdk_root="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-}}"
[ -n "$_sdk_root" ] || _sdk_root="$HOME/Library/Android/sdk"
[ -d "$_sdk_root" ] || _sdk_root="${LOCALAPPDATA:-$HOME}/Android/Sdk"
for _r8 in \
  "$_sdk_root/cmdline-tools/latest/lib/r8.jar" \
  "$_sdk_root"/cmdline-tools/*/lib/r8.jar; do
  [ -f "$_r8" ] && { NIXIANG_R8_JAR="$_r8"; break; }
done
export NIXIANG_R8_JAR
unset _sdk_root _r8

export NIXIANG_UBER_SIGNER="$NIXIANG_ROOT/01_tools/uber-apk-signer.jar"

# Mod-menu / Gradle builds need JDK 17
# Win：/usr/libexec/java_home 不存在，改从 JAVA_HOME / winget 安装位置 / PATH 探测，
#      并强制要求同级目录有 javac（可过滤掉 C:\Windows\System32\java.exe 这个存根）。
# 2026-10-01 双机协作实测修正：旧写法只校验 bin/javac 存在、并且把 ${JAVA_HOME:-} 当
#      第一候选 —— 于是 JAVA_HOME 指向 JDK 25 时它也会被当作 17。本机当初"解析正确"
#      纯粹是 MSI 装 JDK 17 时顺手改了 JAVA_HOME 的巧合，不是这个函数的功劳。
#      现在每个候选都必须能证明自己是 17：目录名含 17，或 bin/java -version 首行含 "17."。
_is_win_jdk17() {
  local d first
  d="${1//\\//}"          # JAVA_HOME 可能是 C:\...\ 这种反斜杠 + 尾斜杠写法
  d="${d%/}"
  [ -n "$d" ] || return 1
  { [ -f "$d/bin/javac" ] || [ -f "$d/bin/javac.exe" ]; } || return 1
  case "$(basename "$d")" in
    *17*) return 0 ;;
  esac
  first="$("$d/bin/java" -version 2>&1 | head -1)"
  case "$first" in
    *17.*) return 0 ;;
  esac
  return 1
}

_find_win_jdk17() {
  local cand
  for cand in "${JAVA_HOME:-}" \
              "/c/Program Files/Microsoft/jdk-17"* \
              "/c/Program Files/Eclipse Adoptium/jdk-17"* \
              "/c/Program Files/Java/jdk-17"* ; do
    if _is_win_jdk17 "$cand"; then
      cand="${cand//\\//}"
      echo "${cand%/}"
      return 0
    fi
  done
  cand="$(command -v java || true)"
  if [ -n "$cand" ]; then
    cand="$(cd "$(dirname "$cand")/.." 2>/dev/null && pwd)"
    if _is_win_jdk17 "$cand"; then
      echo "$cand"
      return 0
    fi
  fi
  return 1
}

_is_mac_jdk17() {
  local d first
  d="${1:-}"
  d="${d%/}"
  [ -n "$d" ] || return 1
  [ -f "$d/bin/javac" ] || return 1
  case "$(basename "$d")" in
    *17*) return 0 ;;
  esac
  first="$("$d/bin/java" -version 2>&1 | head -1)"
  case "$first" in
    *17.*) return 0 ;;
  esac
  return 1
}

_find_mac_jdk17() {
  local cand
  if _is_mac_jdk17 "${JAVA_HOME:-}"; then
    echo "${JAVA_HOME%/}"
    return 0
  fi
  cand="$(/usr/libexec/java_home -v 17 2>/dev/null || true)"
  if _is_mac_jdk17 "$cand"; then
    echo "${cand%/}"
    return 0
  fi
  for cand in /Library/Java/JavaVirtualMachines/*17*/Contents/Home \
              "$HOME/Library/Java/JavaVirtualMachines/"*17*/Contents/Home \
              /opt/homebrew/opt/openjdk@17 \
              /usr/local/opt/openjdk@17 \
              "$HOME"/jdk*17* ; do
    if _is_mac_jdk17 "$cand"; then
      echo "${cand%/}"
      return 0
    fi
  done
  cand="$(command -v java || true)"
  if [ -n "$cand" ]; then
    cand="$(cd "$(dirname "$cand")/.." 2>/dev/null && pwd)"
    if _is_mac_jdk17 "$cand"; then
      echo "$cand"
      return 0
    fi
  fi
  return 1
}

if [ "$NIXIANG_HOST" = "win" ]; then
  _jdk="$( _find_win_jdk17 || true )"
  if [ -n "$_jdk" ]; then
    export NIXIANG_JAVA17="$_jdk"
  fi
  unset _jdk
else
  _jdk="$( _find_mac_jdk17 || true )"
  if [ -n "$_jdk" ]; then
    export NIXIANG_JAVA17="$_jdk"
  fi
  unset _jdk
fi
