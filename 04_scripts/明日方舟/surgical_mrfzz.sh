#!/usr/bin/env bash
# 明日方舟 (com.hypergryph.arknights) TapTap 官方包 — 星光外科组装【版本无关】
#
# 保留官方 classes.dex..classes5.dex / resources.arsc / assets / 全部原 so 字节不变。
# 改动：
#   - AndroidManifest：保留官方 Application com.u8.sdk.U8Application
#     和 appComponentFactory androidx.core.app.CoreComponentFactory
#     + StarryInitProvider + MenuService + FGS 权限
#   - 新增 classes6.dex：星光 Java/smali
#   - 新增 lib/arm64-v8a/libstarry_magic.so + libc++_shared.so
#
# 版本与底包指纹一律从 official_apk.json（fetch_official 产出）派生；
# 环境变量 MRFZZ_VERSION / MRFZZ_BASE_APK / MRFZZ_BASE_MD5 可覆盖。
# 产物：08_output/明日方舟/明日方舟_<version>_surgical-unsigned.apk
# 用法：bash 04_scripts/明日方舟/surgical_mrfzz.sh
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
# ---- 跨平台工具链与命令垫片（2026-11-27 Windows/Git Bash 适配）----
# env.sh 提供 NIXIANG_HOST / NIXIANG_JAVA17 / NIXIANG_BUILD_TOOLS / python3 垫片与 PATH 前置
[ -f "$NIXIANG/04_scripts/_common/env.sh" ] && source "$NIXIANG/04_scripts/_common/env.sh"
# md5 -q 在 Win 上不原生存在（仓库 ~/.nx_shims.sh 一般已垫片，这里再自带一份兜底）
if ! command -v md5 >/dev/null 2>&1; then
  md5() { case "${1:-}" in -q) shift; md5sum "$@" | awk '{print $1}' ;; *) md5sum "$@" ;; esac; }
fi
# 字节数：不依赖 BSD 的 stat -f（Win 上靠垫片，垫片缺了就会写进空串）
_size_bytes() { wc -c < "$1" | tr -d ' '; }
STARRY_SRC="$NIXIANG/mod菜单/starry-mod-menu"
GAME="明日方舟"
PKG="com.hypergryph.arknights"
META_FILE="$SCRIPT_DIR/official_apk.json"
[[ -f "$META_FILE" ]] || { echo "ERROR: missing ${META_FILE}（先跑 fetch_official 阶段）" >&2; exit 1; }
VERSION="${MRFZZ_VERSION:-$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1],encoding="utf-8"))["version_name"])' "$META_FILE")}"
ORIG_APK="${MRFZZ_BASE_APK:-$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1],encoding="utf-8"))["apk_path"])' "$META_FILE")}"
ORIG_MD5="${MRFZZ_BASE_MD5:-$(python3 -c 'import json,sys;print(json.load(open(sys.argv[1],encoding="utf-8"))["md5"])' "$META_FILE")}"
echo "[meta] version=$VERSION base_md5=$ORIG_MD5 base=$ORIG_APK"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_surgical-unsigned.apk"
# 新路径避免复用曾经替换 Application/factory 的旧缓存。
MF_CACHE="$NIXIANG/07_patched/$GAME/surgical_provider_only/AndroidManifest.xml"
SMALI_BIN="$NIXIANG/01_tools/smali/smali"
BAKSMALI_BIN="$NIXIANG/01_tools/smali/baksmali"
# 01_tools 里的 smali/baksmali/apktool 是 bash 包装脚本（调 java -jar），Win 上不会自动在 PATH
PATH="$NIXIANG/01_tools/apktool:$NIXIANG/01_tools/smali:$PATH"
export PATH
APKTOOL="$(command -v apktool 2>/dev/null || true)"
[ -n "$APKTOOL" ] || { echo "ERROR: 找不到 apktool（期望 $NIXIANG/01_tools/apktool/apktool）" >&2; exit 1; }
# NDK：ANDROID_NDK_HOME 优先；否则仓库内 01_tools 的 r27c，再退 SDK/ndk/*（Win / mac 通用）
NDK="${ANDROID_NDK_HOME:-}"
if [ -z "$NDK" ] || [ ! -d "$NDK" ]; then
  NDK=""
  for c in "$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c" \
           "${ANDROID_SDK_ROOT:-}"/ndk/* "${ANDROID_HOME:-}"/ndk/* ; do
    [ -d "$c" ] || continue
    NDK="$c"; break
  done
fi
[ -n "$NDK" ] || { echo "ERROR: 找不到 NDK（设 ANDROID_NDK_HOME）" >&2; exit 1; }
# libc++_shared.so：prebuilt 目录名随主机不同（Win 与 mac 不同名），用通配匹配，
# 不把主机名写死；sysroot 下 aarch64 的两种 lib 目录名都试一遍。
NDK_CXX=""
for c in "$NDK"/toolchains/llvm/prebuilt/*/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so \
         "$NDK"/toolchains/llvm/prebuilt/*/sysroot/usr/lib/aarch64-linux-gnu/libc++_shared.so ; do
  [ -f "$c" ] && { NDK_CXX="$c"; break; }
done
[ -n "$NDK_CXX" ] || { echo "ERROR: 找不到 libc++_shared.so（NDK=${NDK}）" >&2; exit 1; }
echo "[env] ndk=$NDK"
echo "[env] libc++_shared=$NDK_CXX"
AUTHORITY="$PKG.starryinit"
# aapt2：manifest 回读是硬判据 ⇒ 必须解析到真实可执行文件（Win 上是 aapt2.exe；
# bash 的 [ -x ] 不做扩展名补全，这里直接按候选逐个 [ -f ] 判定）
if [ -z "${AAPT2:-}" ]; then
  AAPT2=""
  for c in "$NIXIANG/01_tools/android-sdk/build-tools/android-15/aapt2.exe" \
           "${NIXIANG_BUILD_TOOLS:-}/aapt2.exe" "${NIXIANG_BUILD_TOOLS:-}/aapt2" \
           "${ANDROID_SDK_ROOT:-}"/build-tools/*/aapt2.exe "${ANDROID_SDK_ROOT:-}"/build-tools/*/aapt2 \
           "${ANDROID_HOME:-}"/build-tools/*/aapt2.exe "${ANDROID_HOME:-}"/build-tools/*/aapt2 \
           "$(command -v aapt2 2>/dev/null || true)" ; do
    [ -n "$c" ] && [ -f "$c" ] && { AAPT2="$c"; break; }
  done
fi
[ -n "${AAPT2:-}" ] || { echo "ERROR: 找不到 aapt2（设 AAPT2=/path/to/aapt2）" >&2; exit 1; }

# JDK17：env.sh 已按主机解析（Win 走 JAVA_HOME/winget 目录/PATH，mac 走 java_home）
if [ -z "${JAVA_HOME:-}" ] || [ ! -x "$JAVA_HOME/bin/java" ]; then
  JAVA_HOME="${NIXIANG_JAVA17:-}"
fi
[ -n "${JAVA_HOME:-}" ] || { echo "ERROR: 找不到 JDK17（env.sh 的 NIXIANG_JAVA17 为空）" >&2; exit 1; }
export JAVA_HOME
export PATH="$JAVA_HOME/bin:$PATH"

[[ -f "$ORIG_APK" ]] || { echo "ERROR: missing $ORIG_APK" >&2; exit 1; }
[[ -x "$SMALI_BIN" ]] || { echo "ERROR: missing $SMALI_BIN" >&2; exit 1; }
[[ -x "$BAKSMALI_BIN" ]] || { echo "ERROR: missing $BAKSMALI_BIN" >&2; exit 1; }
SO_PREBUILT="${MRFZZ_SO:-$STARRY_SRC/libs_mrfzz/arm64-v8a/libstarry_magic.so}"
[[ -f "$SO_PREBUILT" ]] \
  || { echo "ERROR: missing modern so ${SO_PREBUILT}（先跑 mrfzz_build_so.sh）" >&2; exit 1; }
echo "[check] modern so = $SO_PREBUILT ($(md5 -q "$SO_PREBUILT"))"
ACTUAL_MD5="$(md5 -q "$ORIG_APK" | tr -d '\\')"   # md5sum 对含反斜杠的 Windows 路径输出行首 `\` 转义，不去掉会永不相等
[[ "$ACTUAL_MD5" == "$ORIG_MD5" ]] \
  || { echo "ERROR: 官包指纹不符 ${ACTUAL_MD5}（期望 ${ORIG_MD5}）" >&2; exit 1; }

LOCK_DIR="/tmp/mrfzz_surgical.lockdir"
if ! mkdir "$LOCK_DIR" 2>/dev/null; then
  echo "ERROR: lock $LOCK_DIR held" >&2
  exit 1
fi
echo $$ > "$LOCK_DIR/pid"
# 暂存目录必须纯 ASCII 且在工作区内（stages.md「Windows 执行环境与中文路径硬规则」②）：
# /tmp 落在用户临时目录（工作区外，收尾必漏）；apktool 解包/重建一律在这里做，
# 产物再拷回中文路径。
STAGE_ROOT="$NIXIANG/13_scratch/mrfzz_stage"
mkdir -p "$STAGE_ROOT"
WORK="$STAGE_ROOT/work"
rm -rf "$WORK"
mkdir -p "$WORK"
trap 'rm -rf "$WORK"; rm -rf "$LOCK_DIR"' EXIT
mkdir -p "$OUT" "$WORK" "$(dirname "$MF_CACHE")"

echo "[1/6] gradle assembleRelease（starry Java 桥 → classes6.dex 的原料）"
# Win 的 Git Bash 没有 rsync ⇒ 用 tar 管道等价复制（同样排除构建缓存与各游戏 libs_*）
copy_tree() {  # $1=src $2=dst
  mkdir -p "$2"
  ( cd "$1" && tar -cf - \
      --exclude='./.gradle' --exclude='./app/build' --exclude='./build' \
      --exclude='./auth-server/.venv' --exclude='./auth-server/data' --exclude='./.idea' \
      --exclude='./obj_*' --exclude='./libs_*' . ) | ( cd "$2" && tar -xf - )
}
copy_tree "$STARRY_SRC" "$WORK/starry"
# 临时副本必须没有旧 build：否则 gradle 报 UP-TO-DATE，拿到上一轮的 dex（源码改了也不复编）
[ ! -d "$WORK/starry/app/build" ] || { echo "ERROR: 临时副本带入旧 app/build" >&2; exit 1; }

if [ "$NIXIANG_HOST" = "win" ]; then
  # 仓库 local.properties 写死另一台机器的 sdk.dir 且被 git 跟踪 ⇒ 临时副本里移走，
  # 改由 ANDROID_HOME 提供（stages.md ②：不要手写 sdk.dir，转义易错）
  rm -f "$WORK/starry/local.properties"
  SDK_ROOT="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-${LOCALAPPDATA:-$HOME/AppData/Local}/Android/Sdk}}"
  [ -d "$SDK_ROOT" ] || { echo "ERROR: 找不到 Android SDK（设 ANDROID_SDK_ROOT）" >&2; exit 1; }
  export ANDROID_SDK_ROOT="$SDK_ROOT"
  export ANDROID_HOME="$SDK_ROOT"
  # 镜像前置 + compileSdk/buildTools 回落 + 关 SDK 自动下载（只改临时副本）
  if [ -f "$NIXIANG/04_scripts/_common/gradle_localize.py" ]; then
    python3 "$NIXIANG/04_scripts/_common/gradle_localize.py" "$WORK/starry"       --sdk "$(cygpath -m "$SDK_ROOT")" || exit 1
  else
    echo "  WARN: 缺 gradle_localize.py，跳过镜像/SDK 本地化" >&2
  fi
  GRADLE_BAT=""
  for c in "$NIXIANG/01_tools/gradle"/*/bin/gradle.bat ; do
    [ -f "$c" ] && { GRADLE_BAT="$c"; break; }
  done
  [ -n "$GRADLE_BAT" ] || { echo "ERROR: 找不到 01_tools/gradle/*/bin/gradle.bat" >&2; exit 1; }
  echo "  gradle: $GRADLE_BAT (offline)"
  # Win 上只能走 gradle.bat；且它要求 JAVA_HOME 是 Windows 形式（POSIX 路径会被判非法）
  ( cd "$WORK/starry" && JAVA_HOME="$(cygpath -w "$JAVA_HOME")" \
      cmd.exe //c "$(cygpath -w "$GRADLE_BAT") assembleRelease --offline --console=plain" )
else
  ( cd "$WORK/starry" && ./gradlew assembleRelease --console=plain )
fi
STARRY_APK="$WORK/starry/app/build/outputs/apk/release/app-release.apk"
[[ -f "$STARRY_APK" ]] || { echo "ERROR: missing $STARRY_APK" >&2; exit 1; }

echo "[2/6] apktool d starry -> com/starry smali -> classes6.dex"
"$APKTOOL" d -f -o "$WORK/starry_dec" "$STARRY_APK" >/dev/null
SMALI_ROOT="$WORK/smali_in"
mkdir -p "$SMALI_ROOT"
shopt -s nullglob
for d in "$WORK/starry_dec"/smali "$WORK/starry_dec"/smali_classes*; do
  [[ -d "$d/com/starry" ]] || continue
  # cp -R 的目标父目录必须先存在，否则会把 starry 整个塞成 com（层级错一层，
  # 后面按 com/starry/magic/*.smali 断言就缺文件）
  mkdir -p "$SMALI_ROOT/com"
  cp -R "$d/com/starry" "$SMALI_ROOT/com/"
done
shopt -u nullglob
for need in \
  "com/starry/magic/StarryApp.smali" \
  "com/starry/magic/StarryInitProvider.smali" \
  "com/starry/magic/menu/MenuService.smali" \
  "com/starry/magic/sign/StarryAppComponentFactory.smali"; do
  [[ -f "$SMALI_ROOT/$need" ]] || { echo "ERROR: $need missing" >&2; exit 1; }
done

python3 - "$SMALI_ROOT/com/starry/magic/StarryApp.smali" <<'PY'
from pathlib import Path
import re
import sys

p = Path(sys.argv[1])
t = p.read_text(encoding="utf-8")
repls = [
    (".super Landroid/app/Application;", ".super Lcom/u8/sdk/U8Application;"),
    (
        "invoke-direct {p0}, Landroid/app/Application;-><init>()V",
        "invoke-direct {p0}, Lcom/u8/sdk/U8Application;-><init>()V",
    ),
    (
        "invoke-super {p0, p1}, Landroid/app/Application;->attachBaseContext(Landroid/content/Context;)V",
        "invoke-super {p0, p1}, Lcom/u8/sdk/U8Application;->attachBaseContext(Landroid/content/Context;)V",
    ),
    (
        "invoke-super {p0}, Landroid/app/Application;->onCreate()V",
        "invoke-super {p0}, Lcom/u8/sdk/U8Application;->onCreate()V",
    ),
]
changed = 0
for old, new in repls:
    if old in t:
        t = t.replace(old, new)
        changed += 1
if ".super Lcom/u8/sdk/U8Application;" not in t:
    raise SystemExit("ERROR: StarryApp.smali 未指向 U8Application")
for bad, _ in repls:
    if bad in t:
        raise SystemExit(f"ERROR: StarryApp.smali 残留旧 super 调用: {bad}")
p.write_text(t, encoding="utf-8")
print(f"  StarryApp -> U8Application ok ({changed} edits)")
PY

"$SMALI_BIN" assemble -o "$WORK/classes6.dex" "$SMALI_ROOT"
ls -la "$WORK/classes6.dex"
# 2026-10-28：SignSpoof 证书表已删除 ⇒ 不再断言 dex 内含 HyperGryph 包名/证书串。

# dex ↔ ModBridge native 声明交叉校验
MB_JAVA="$STARRY_SRC/app/src/main/java/com/starry/magic/bridge/ModBridge.java"
[[ -f "$MB_JAVA" ]] || { echo "ERROR: missing $MB_JAVA" >&2; exit 1; }
# 只取真正的 native 方法声明（"native <name>("），不把注释里出现的旧方法名当声明：
# OTA 下线后 ModBridge.java 仍有一行注释提到 nativeVerifyOtaSig / nativeApplyPlayPatch，
# 旧正则把注释词也当声明 ⇒ 断言 dex 里必须有，永久 FAIL（2026-11-27 实测，与本检查目的无关）
python3 - "$MB_JAVA" > "$WORK/native_decl.txt" <<'PY'
import re, sys
# 只看真正的 native 方法声明（public static native void nativeInit(...)），
# 先剥掉块注释与行注释：OTA 下线后源码里仍有一行注释提到 nativeApplyPlayPatch，
# 旧写法把注释里的词也当声明 ⇒ 断言 dex 必须有它，永久 FAIL（2026-11-27 实测）。
src = open(sys.argv[1], encoding="utf-8").read()
src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
src = re.sub(r"//[^\n]*", "", src)
names = sorted(set(re.findall(r"\bnative\s+[\w.<>\[\]]+\s+(native\w+)\s*\(", src)))
print("\n".join(names))
PY
NATIVE_TOTAL=0
while IFS= read -r m; do
  m="${m%$'\r'}"      # Windows python 的 print 输出 CRLF，不剥 \r 会让 grep 永不命中
  [ -n "$m" ] || continue
  NATIVE_TOTAL=$((NATIVE_TOTAL + 1))
  LC_ALL=C grep -aqF "$m" "$WORK/classes6.dex" \
    || { echo "ERROR: classes6.dex 缺 native 声明 $m" >&2; exit 1; }
done < "$WORK/native_decl.txt"
echo "  dex↔ModBridge native 声明校验通过（$NATIVE_TOTAL 项）"

mkdir -p "$WORK/lib/arm64-v8a"
cp "$SO_PREBUILT" "$WORK/lib/arm64-v8a/"
cp "$NDK_CXX" "$WORK/lib/arm64-v8a/libc++_shared.so"

STAGE_DIR="$NIXIANG/07_patched/$GAME/surgical"
mkdir -p "$STAGE_DIR"
cp -f "$WORK/classes6.dex" "$STAGE_DIR/classes6.dex"
echo "  classes6.dex -> $STAGE_DIR/classes6.dex ($(md5 -q "$STAGE_DIR/classes6.dex"))"

echo "[3/6] binary AndroidManifest（保留 U8Application/factory + provider/service）"
if [[ -n "${MRFZZ_BINARY_MANIFEST:-}" && -f "${MRFZZ_BINARY_MANIFEST:-}" ]]; then
  cp "$MRFZZ_BINARY_MANIFEST" "$WORK/AndroidManifest.xml"
  echo "  using $MRFZZ_BINARY_MANIFEST"
elif [[ -f "$MF_CACHE" ]]; then
  cp "$MF_CACHE" "$WORK/AndroidManifest.xml"
  echo "  using cached $MF_CACHE"
else
  "$APKTOOL" d -f -s --no-assets -o "$WORK/orig_dec" "$ORIG_APK" >/dev/null
  python3 - "$WORK/orig_dec/AndroidManifest.xml" "$AUTHORITY" <<'PY'
from pathlib import Path
import sys

p = Path(sys.argv[1])
authority = sys.argv[2]
t = p.read_text(encoding="utf-8")
perms = []
if "SYSTEM_ALERT_WINDOW" not in t:
    perms.append('    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>')
if 'android.permission.FOREGROUND_SERVICE"' not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE"/>')
if "FOREGROUND_SERVICE_SPECIAL_USE" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>')
if perms:
    i = t.find("<uses-permission")
    if i < 0:
        raise SystemExit("no <uses-permission> in manifest")
    t = t[:i] + "\n".join(perms) + "\n" + t[i:]

old_app = 'android:name="com.u8.sdk.U8Application"'
new_app = 'android:name="com.starry.magic.StarryApp"'
if old_app not in t:
    raise SystemExit("expected U8Application not found in manifest")
if new_app in t:
    raise SystemExit("refusing manifest with replaced Application")

old_factory = 'android:appComponentFactory="androidx.core.app.CoreComponentFactory"'
new_factory = 'android:appComponentFactory="com.starry.magic.sign.StarryAppComponentFactory"'
if old_factory not in t:
    raise SystemExit("expected CoreComponentFactory not found")
if new_factory in t:
    raise SystemExit("refusing manifest with replaced appComponentFactory")

if "com.starry.magic.StarryInitProvider" not in t:
    prov = '''
        <provider
            android:name="com.starry.magic.StarryInitProvider"
            android:authorities="%s"
            android:enabled="true"
            android:exported="false"
            android:initOrder="100" />
''' % authority
    t = t.replace("</application>", prov + "\n    </application>", 1)

if "com.starry.magic.menu.MenuService" not in t:
    svc = '''
        <service
            android:name="com.starry.magic.menu.MenuService"
            android:enabled="true"
            android:exported="false"
            android:foregroundServiceType="specialUse"
            android:stopWithTask="false">
            <property
                android:name="android.app.PROPERTY_SPECIAL_USE_FGS_SUBTYPE"
                android:value="MOD menu overlay" />
        </service>
'''
    t = t.replace("</application>", svc + "\n    </application>", 1)

p.write_text(t, encoding="utf-8")
print("  text Manifest patched")
PY
  rm -rf "$WORK/orig_dec"/smali* 2>/dev/null || true
  "$APKTOOL" b -f "$WORK/orig_dec" -o "$WORK/mf_only.apk" >/dev/null
  unzip -p "$WORK/mf_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
  cp "$WORK/AndroidManifest.xml" "$MF_CACHE"
  echo "  cached -> $MF_CACHE"
fi
ls -la "$WORK/AndroidManifest.xml"

echo "[4/6] binary Manifest 回读校验"
if [[ -f "$AAPT2" ]]; then
  "$AAPT2" dump xmltree --file AndroidManifest.xml "$ORIG_APK" > "$WORK/tree_orig.txt"
  python3 - "$WORK/AndroidManifest.xml" "$WORK/mf_check.apk" <<'PY'
import sys, zipfile

z = zipfile.ZipFile(sys.argv[2], "w")
i = zipfile.ZipInfo("AndroidManifest.xml")
i.compress_type = zipfile.ZIP_DEFLATED
z.writestr(i, open(sys.argv[1], "rb").read())
z.close()
PY
  "$AAPT2" dump xmltree --file AndroidManifest.xml "$WORK/mf_check.apk" > "$WORK/tree_new.txt" 2>/dev/null \
    || { echo "ERROR: aapt2 无法解析新 manifest" >&2; exit 1; }
  for need in \
    "com.u8.sdk.U8Application" \
    "androidx.core.app.CoreComponentFactory" \
    "com.starry.magic.StarryInitProvider" \
    "com.starry.magic.menu.MenuService" \
    "android.permission.FOREGROUND_SERVICE_SPECIAL_USE"; do
    grep -q "$need" "$WORK/tree_new.txt" \
      || { echo "ERROR: 新 manifest 缺 $need" >&2; exit 1; }
  done
  for forbidden in \
    "com.starry.magic.StarryApp" \
    "com.starry.magic.sign.StarryAppComponentFactory"; do
    if grep -q "$forbidden" "$WORK/tree_new.txt"; then
      echo "ERROR: 新 manifest 残留禁用组件 $forbidden" >&2
      exit 1
    fi
  done
  sed -E 's/\(line=[0-9]+\)//' "$WORK/tree_orig.txt" > "$WORK/o.norm"
  sed -E 's/\(line=[0-9]+\)//' "$WORK/tree_new.txt" > "$WORK/n.norm"
  python3 - "$WORK/o.norm" "$WORK/n.norm" <<'PY'
import re
import sys
from collections import Counter
from pathlib import Path


def canon(path):
    stack, out = [], []
    for ln in Path(path).read_text(encoding="utf-8").splitlines():
        if not ln.strip():
            continue
        ind = len(ln) - len(ln.lstrip(" "))
        core = ln.strip()
        if core.startswith("N:"):
            continue
        # aapt2 adds a decoded "(Raw: ...)" suffix for many rebuilt attributes
        # while original binary manifests often show only the typed value.
        # Raw text is redundant for this structural comparison.
        core = re.sub(r'\s+\(Raw:\s+.*\)$', '', core)
        if core.startswith("E:"):
            lv = (ind + 2) // 4
            stack = stack[: lv - 1]
            stack.append(core[2:].strip().split(" ")[0])
            out.append("/".join(stack))
        elif core.startswith("A:") and stack:
            out.append("/".join(stack[: ind // 4]) + "|" + core)
    return Counter(out)


o, n = canon(sys.argv[1]), canon(sys.argv[2])
dropped = o - n
added = sum((n - o).values())


unexpected = dict(dropped)
if unexpected:
    for k, v in list(unexpected.items())[:10]:
        print(f"  LOST x{v}: {k}", file=sys.stderr)
    raise SystemExit(f"manifest 重建丢失官方节点（{sum(unexpected.values())} 项）")
if not (12 <= added <= 30):
    raise SystemExit(f"manifest 新增节点数异常（{added} 项）")
print(f"  manifest ok (新增 {added} 项 / 官方节点零丢失)")
PY
else
  echo "ERROR: aapt2 不在 ${AAPT2}，manifest 回读是硬判据，不做静默跳过" >&2
  exit 1
fi

echo "[5/6] surgical zip merge（官方 dex/arsc/assets/原 so 字节不变）"
python3 - "$ORIG_APK" "$WORK" "$UNSIGNED" "$SO_PREBUILT" "$NDK_CXX" <<'PY'
import hashlib, struct, sys, zipfile
from pathlib import Path

src = Path(sys.argv[1])
work = Path(sys.argv[2])
dst = Path(sys.argv[3])
so = Path(sys.argv[4]).read_bytes()
cxx_path = Path(sys.argv[5])
cxx = cxx_path.read_bytes() if cxx_path.is_file() else b""
manifest = (work / "AndroidManifest.xml").read_bytes()
classes6 = (work / "classes6.dex").read_bytes()

replace = {"AndroidManifest.xml": manifest}
extras = {
    "classes6.dex": classes6,
    "lib/arm64-v8a/libstarry_magic.so": so,
}
if cxx:
    extras["lib/arm64-v8a/libc++_shared.so"] = cxx

GUARD = {
    "classes.dex", "classes2.dex", "classes3.dex", "classes4.dex", "classes5.dex",
    "resources.arsc", "lib/arm64-v8a/libil2cpp.so", "lib/arm64-v8a/libunity.so",
    "lib/arm64-v8a/libtapsdkcore.so", "lib/arm64-v8a/libmain.so",
    "lib/arm64-v8a/libthemis.so", "lib/arm64-v8a/libtprt.so",
    "assets/bin/Data/Managed/Metadata/global-metadata.dat",
}

with zipfile.ZipFile(src, "r") as zin, zipfile.ZipFile(dst, "w", allowZip64=True) as zout:
    original_names = zin.namelist()
    for item in zin.infolist():
        name = item.filename
        if name.startswith("META-INF/") and (
            name == "META-INF/MANIFEST.MF" or name.endswith((".SF", ".RSA", ".DSA", ".EC"))
        ):
            continue
        if name in extras:
            continue
        data = replace.get(name)
        if data is None:
            data = zin.read(item)
        info = zipfile.ZipInfo(name, item.date_time)
        info.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else item.compress_type
        info.external_attr = item.external_attr
        info.create_system = 3
        zout.writestr(info, data)
    for name, data in extras.items():
        info = zipfile.ZipInfo(name)
        info.compress_type = zipfile.ZIP_STORED if name.startswith("lib/") and name.endswith(".so") else zipfile.ZIP_DEFLATED
        info.create_system = 3
        zout.writestr(info, data)

with zipfile.ZipFile(src, "r") as zin, zipfile.ZipFile(dst, "r") as zout:
    out_names = set(zout.namelist())
    changed = 0
    for n in original_names:
        if n.startswith("META-INF/") and (
            n == "META-INF/MANIFEST.MF" or n.endswith((".SF", ".RSA", ".DSA", ".EC"))
        ):
            continue
        if n in replace or n in extras:
            continue
        if hashlib.sha256(zin.read(n)).digest() != hashlib.sha256(zout.read(n)).digest():
            raise SystemExit(f"unchanged entry changed: {n}")
        changed += 1
    for n in GUARD:
        if n not in out_names:
            raise SystemExit(f"{n} missing from output")
        if hashlib.sha256(zin.read(n)).digest() != hashlib.sha256(zout.read(n)).digest():
            raise SystemExit(f"protected entry changed: {n}")
    if "classes6.dex" not in out_names:
        raise SystemExit("classes6.dex missing")
    pkg_so = zout.read("lib/arm64-v8a/libstarry_magic.so")
    if hashlib.sha256(pkg_so).digest() != hashlib.sha256(so).digest():
        raise SystemExit("packaged libstarry_magic.so != build output")
print(f"surgical zip verified: {changed} 个原始条目字节不变 + classes6.dex + starry so")


def normalize_zip(path):
    f = open(path, "r+b")
    f.seek(0, 2)
    size = f.tell()
    f.seek(max(0, size - 65536))
    tail = f.read()
    e = tail.rfind(b"PK\x05\x06")
    assert e >= 0, "EOCD not found"
    _, _, _, _, n2, cdsize, cdoff, clen = struct.unpack("<IHHHHIIH", tail[e:e + 22])
    assert clen == 0, "unexpected EOCD comment"
    if cdoff == 0xFFFFFFFF or cdsize == 0xFFFFFFFF or n2 == 0xFFFF:
        e64 = e - 76
        assert e64 >= 0 and tail[e64:e64 + 4] == b"PK\x06\x06", "expected EOCD64 before EOCD"
        count64, = struct.unpack("<Q", tail[e64 + 32:e64 + 40])
        cdsize64, cdoff64 = struct.unpack("<QQ", tail[e64 + 40:e64 + 56])
        n2, cdsize, cdoff = count64, cdsize64, cdoff64
    f.seek(cdoff)
    cd = f.read(cdsize)
    out = bytearray()
    pos = fixed = 0
    while pos < len(cd):
        assert cd[pos:pos + 4] == b"PK\x01\x02", f"bad CD sig @{pos}"
        nlen, elen, clen2 = struct.unpack_from("<HHH", cd, pos + 28)
        hoff = struct.unpack_from("<I", cd, pos + 42)[0]
        vneed = struct.unpack_from("<H", cd, pos + 6)[0]
        total = 46 + nlen + elen + clen2
        rec = bytearray(cd[pos:pos + total])
        if hoff == 0xFFFFFFFF:
            name = cd[pos + 46:pos + 46 + nlen]
            extra = cd[pos + 46 + nlen:pos + 46 + nlen + elen]
            comment = cd[pos + 46 + nlen + elen:pos + total]
            real = None
            blocks = []
            q = 0
            while q + 4 <= len(extra):
                bid, bsz = struct.unpack_from("<HH", extra, q)
                payload = extra[q + 4:q + 4 + bsz]
                if bid == 1:
                    real = payload
                else:
                    blocks.append((bid, payload))
                q += 4 + bsz
            assert real is not None and len(real) == 8, "unexpected zip64 payload"
            real_off = struct.unpack("<Q", real)[0]
            assert real_off < 0xFFFFFFFF, "entry offset exceeds classic uint32"
            f.seek(real_off + 4)
            lver = struct.unpack("<H", f.read(2))[0]
            new_extra = b"".join(struct.pack("<HH", bid, len(pl)) + pl for bid, pl in blocks)
            rec = bytearray(cd[pos:pos + 46])
            struct.pack_into("<H", rec, 6, lver)
            struct.pack_into("<H", rec, 30, len(new_extra))
            struct.pack_into("<I", rec, 42, real_off)
            out += rec + name + new_extra + comment
            fixed += 1
        elif vneed == 45:
            f.seek(hoff + 4)
            lver = struct.unpack("<H", f.read(2))[0]
            struct.pack_into("<H", rec, 6, lver)
            out += rec
            fixed += 1
        else:
            out += rec
        pos += total
    new_cdsize = len(out)
    f.seek(cdoff)
    f.write(out)
    f.seek(cdoff + new_cdsize)
    f.write(struct.pack("<IHHHHIIH", 0x06054b50, 0, 0, n2, n2, new_cdsize, cdoff, 0))
    f.truncate()
    f.close()
    print(f"  normalized: zip64 extras stripped/vneed fixed={fixed}, classic EOCD ok")


normalize_zip(str(dst))
PY

echo "[6/6] unsigned output -> $UNSIGNED"
echo "unsigned_md5=$(md5 -q "$UNSIGNED")"
echo "unsigned_size=$(_size_bytes "$UNSIGNED")"
