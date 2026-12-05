#!/usr/bin/env bash
# 迷雾大陆 16.0.0 — 外科组装（官方 dex/arsc 字节尽量不变）
# 玩法：MwdlMod se::evalString splice（get_ret 1..4 + 反作弊）
#
# 产物：08_output/迷雾大陆/迷雾大陆_16.0.0_surgical-releaseSigned.apk
#
# 用法:
#   bash scripts/surgical_mwdl_16.0.0.sh              # 只出包，不装机
#   STARRY_INSTALL=1 bash scripts/surgical_mwdl_16.0.0.sh
set -euo pipefail

BUILD_TYPE="${STARRY_BUILD_TYPE:-release}"
if [[ "$BUILD_TYPE" != "release" && "$BUILD_TYPE" != "debug" ]]; then
  echo "ERROR: STARRY_BUILD_TYPE must be release or debug"; exit 1
fi
if [[ "$BUILD_TYPE" == "release" ]]; then
  GRADLE_TASK="assembleRelease"; APK_NAME="app-release.apk"
else
  GRADLE_TASK="assembleDebug"; APK_NAME="app-debug.apk"
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
STARRY_SRC="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="${NIXIANG:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)}"
ORIG_APK="$NIXIANG/02_apks/迷雾大陆/迷雾大陆_16.0.0_taptap_official.apk"
OUT="$NIXIANG/08_output/迷雾大陆"
SIGNER="$NIXIANG/01_tools/uber-apk-signer.jar"
SMALI_BIN="$NIXIANG/01_tools/smali/smali"
BAKSMALI_BIN="$NIXIANG/01_tools/smali/baksmali"
# [win-adapt] SDK 根：mac=$HOME/Library/Android/sdk；Windows=LOCALAPPDATA 下的 Android/Sdk
if [[ -d "$HOME/Library/Android/sdk" ]]; then
  ANDROID_SDK="$HOME/Library/Android/sdk"
elif [[ -n "${ANDROID_SDK_ROOT:-}" ]]; then
  ANDROID_SDK="$(cygpath -u "$ANDROID_SDK_ROOT" 2>/dev/null || echo "$ANDROID_SDK_ROOT")"
elif [[ -d "/c/Users/Administrator/AppData/Local/Android/Sdk" ]]; then
  ANDROID_SDK="/c/Users/Administrator/AppData/Local/Android/Sdk"
else
  ANDROID_SDK="$HOME/Library/Android/sdk"
fi
NDK="${ANDROID_NDK_HOME:-$ANDROID_SDK/ndk/27.0.12077973}"
# [win-adapt] 主机工具链目录按实际存在选，不写死 darwin
NDK_PREBUILT="darwin-x86_64"
if [[ -d "$NDK/toolchains/llvm/prebuilt/windows-x86_64" ]]; then
  NDK_PREBUILT="windows-x86_64"
fi
NDK_CXX="$NDK/toolchains/llvm/prebuilt/$NDK_PREBUILT/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
KS="$NIXIANG/01_tools/starry_release.jks"
PKG="com.hortor.mwdl"
SIGNED="$OUT/迷雾大陆_16.0.0_surgical-releaseSigned.apk"
[[ "$BUILD_TYPE" == "debug" ]] && SIGNED="$OUT/迷雾大陆_16.0.0_surgical-debugSigned.apk"
MF_CACHE="$NIXIANG/07_patched/迷雾大陆/surgical_16.0.0/AndroidManifest.xml"
# 2026-10-31「双轨制」签名轨（B）：MT ApkSignatureKillerEx 形态的运行时签名替换。
# 为什么需要：游戏平台服务器按客户端上报的**应用签名指纹**校验，非官方签名 → 登录返回
#   errCode 10011 "[重定向请求返回业务失败] detail: 10045 指纹签名无效"（见
#   10_docs/迷雾大陆/热更失效根因与修复_20260909.md §七）。SignSpoof 已于 2026-10-28 整体删除
#   且禁止复活 ⇒ 改用 killer：换 PackageInfo.CREATOR + 清 PM/Parcel 缓存，dex 侧零改动。
# 挂载点：Manifest <application android:appComponentFactory=StarryAppComponentFactory>，
#   其 instantiateApplication 早于真实 Application 与一切 Provider。
KILLER_SMALI="${MWDL_KILLER_SMALI:-$NIXIANG/04_scripts/暗影格斗3/assets/sf3_killer_smali}"
KILLER_ROOT="$KILLER_SMALI"
if [[ -d "$KILLER_SMALI/bin/mt/signature" ]]; then
  KILLER_ROOT="$KILLER_SMALI/bin"
fi

export JAVA_HOME="${JAVA_HOME:-$(/usr/libexec/java_home -v 17 2>/dev/null || true)}"
# [win-adapt] Windows 侧 JAVA_HOME 为 C:\... 形态，转 POSIX 供 $JAVA_HOME/bin/javac 使用
if [[ -n "${JAVA_HOME:-}" && "$JAVA_HOME" == *:* ]]; then
  JAVA_HOME="$(cygpath -u "$JAVA_HOME")"
  export JAVA_HOME
fi
export PATH="${JAVA_HOME:+$JAVA_HOME/bin:}$PATH"

BT=""
# [win-adapt] 双平台 build-tools 探测：Windows 可执行名带 .exe，且新版本为 36.1.0
for v in 36.1.0 36.0.0 35.0.0 34.0.0; do
  for _root in "$ANDROID_SDK" "$HOME/Library/Android/sdk"; do
    if [[ -x "$_root/build-tools/$v/zipalign" || -x "$_root/build-tools/$v/zipalign.exe" ]]; then
      BT="$_root/build-tools/$v"; break 2
    fi
  done
done
# [win-adapt] 无 apktool 命令 ⇒ 统一走 jar（调用点文本不变）
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
apktool() { java -jar "$APKTOOL_JAR" "$@"; }

[[ -f "$ORIG_APK" ]] || { echo "ERROR: missing $ORIG_APK"; exit 1; }

# 底包身份断言（2026-11-14 按 reviewer C1）：不信「文件名+路径」，
# 读提取阶段写的元数据，逐项对齐 路径/md5/官方证书基线/无 starry so。
MWDL_META="${MWDL_META:-$NIXIANG/04_scripts/迷雾大陆/official_apk.json}"
[[ -f "$MWDL_META" ]] || { echo "ERROR: 缺少底包元数据 ${MWDL_META}（先跑 pipeline.sh 迷雾大陆 run fetch_official）"; exit 1; }
APKSIGNER_BIN="${NIXIANG_APKSIGNER:-$BT/apksigner}"
# [win-adapt] Windows build-tools 只有 apksigner.bat / d8.bat / zipalign.exe
# Windows build-tools 里同时存在 unix 脚本 apksigner 与 apksigner.bat；有 .bat 即用 .bat
if [[ -f "$BT/apksigner.bat" ]]; then
  APKSIGNER_BIN="$BT/apksigner.bat"
fi
D8_BIN="$BT/d8"
[[ -f "$D8_BIN" ]] || D8_BIN="$BT/d8.bat"
ZIPALIGN_BIN="$BT/zipalign"
[[ -f "$ZIPALIGN_BIN" ]] || ZIPALIGN_BIN="$BT/zipalign.exe"
# [win-adapt] python 段落用 java -jar 调 apksigner（.bat 不能被 CreateProcess 直接执行）
export NIXIANG_JAVA="$(command -v java)"
export NIXIANG_APKSIGNER_JAR="$BT/lib/apksigner.jar"
[[ -f "$APKSIGNER_BIN" ]] || { echo "ERROR: 找不到 apksigner（BT=${BT}）"; exit 1; }
python3 - "$ORIG_APK" "$MWDL_META" "$APKSIGNER_BIN" <<'PYB'
import hashlib, json, os, subprocess, sys
apk, meta, signer = sys.argv[1], sys.argv[2], sys.argv[3]
d = json.load(open(meta, encoding='utf-8'))
raw = open(apk, 'rb').read()
md5 = hashlib.md5(raw).hexdigest()
errs = []
if d.get('apk_path') != apk:
    # [win-adapt] meta 记的是 mac 绝对路径；跨平台只比基名，内容身份仍由 md5 + 官方证书基线锁定
    _mb = os.path.basename(d.get('apk_path', '').replace(chr(92), '/'))
    _ab = os.path.basename(apk.replace(chr(92), '/'))
    if _mb != _ab:
        errs.append('meta.apk_path=%r != %r（基名不一致）' % (d.get('apk_path'), apk))
    else:
        print('  [win-adapt] apk_path 前缀不同（mac vs Windows），基名一致')
if d.get('md5') != md5:
    errs.append('md5 实测 %s != meta %s' % (md5, d.get('md5')))
if d.get('cert_baseline_ok') is not True:
    errs.append('meta.cert_baseline_ok != true')
if not d.get('no_starry_lib'):
    errs.append('meta.no_starry_lib != true')
if not signer:
    errs.append('apksigner 不可用，无法复验证书')
else:
    cmd = [signer, 'verify', '--print-certs', apk]
    if signer.lower().endswith('.bat'):
        # [win-adapt] CreateProcess 不能直跑 .bat（WinError 193）⇒ 改走 java -jar lib/apksigner.jar
        cmd = [os.environ['NIXIANG_JAVA'], '-jar', os.environ['NIXIANG_APKSIGNER_JAR'],
               'verify', '--print-certs', apk]
    out = subprocess.run(cmd, capture_output=True, text=True).stdout
    s = [l.split(': ', 1)[1].strip() for l in out.splitlines()
         if l.startswith('Signer #1 certificate SHA-256 digest:')]
    if not s or s[0] != d.get('official_signer_sha256_baseline'):
        errs.append('signer=%s != baseline %s' % (s[0] if s else 'none',
                                                  d.get('official_signer_sha256_baseline')))
if errs:
    print('ERROR: 底包身份断言失败:')
    for e in errs:
        print('  -', e)
    sys.exit(1)
print('  底包身份 ✓ md5=%s signer_sha256=%s vn=%s' % (md5, s[0], d.get('version_name')))
PYB

[[ -x "$SMALI_BIN" ]] || { echo "ERROR: missing $SMALI_BIN"; exit 1; }
[[ -x "$BAKSMALI_BIN" ]] || { echo "ERROR: missing $BAKSMALI_BIN"; exit 1; }
SO_PREBUILT="${MWDL_SO:-$STARRY_SRC/app/src/libs_mwdl/arm64-v8a/libstarry_magic.so}"
[[ -f "$SO_PREBUILT" ]] \
  || { echo "ERROR: missing modern so ${SO_PREBUILT}（先跑 Android_mwdl.mk 构建）"; exit 1; }
echo "[check] modern so = $SO_PREBUILT"

LOCK_DIR="/tmp/mwdl_surgical.lockdir"
if ! mkdir "$LOCK_DIR" 2>/dev/null; then
  echo "ERROR: lock $LOCK_DIR held"; exit 1
fi
echo $$ >"$LOCK_DIR/pid"
WORK="$(mktemp -d /tmp/mwdl_surgical.XXXXXX)"
trap 'rm -rf "$WORK"; rm -rf "$LOCK_DIR"' EXIT
mkdir -p "$OUT" "$WORK" "$(dirname "$MF_CACHE")"

echo "[1/6] gradle $GRADLE_TASK + ndk (starry)"
# [win-adapt] 无 rsync：tar 管道等价（--delete 无意义，$WORK 为新建空目录）
mkdir -p "$WORK/starry"
tar -C "$STARRY_SRC" -cf - \
  --exclude='./.gradle' --exclude='./app/build' --exclude='./build' \
  --exclude='./auth-server/.venv' --exclude='./auth-server/data' --exclude='./.idea' . \
  | tar -C "$WORK/starry" -xf -
# [win-adapt] 仓库里的 local.properties 是 mac 路径；移走后用 ANDROID_HOME 定位 SDK
if [[ -f "$WORK/starry/local.properties" ]]; then
  mv "$WORK/starry/local.properties" "$WORK/starry/local.properties.mac"
fi
export ANDROID_HOME="$ANDROID_SDK"
export ANDROID_SDK_ROOT="$ANDROID_SDK"
(cd "$WORK/starry" && ./gradlew "$GRADLE_TASK" --console=plain)
STARRY_APK="$WORK/starry/app/build/outputs/apk/$BUILD_TYPE/$APK_NAME"
[[ -f "$STARRY_APK" ]] || { echo "ERROR: missing $STARRY_APK"; exit 1; }

echo "[2/6] apktool d starry → smali + so + certs"
apktool d -f -o "$WORK/starry_dec" "$STARRY_APK" >/dev/null

echo "[2b/6] 官方签名证书 DER（v2 签名块）→ 喂 killer"
[[ -d "$KILLER_ROOT/mt/signature" ]] \
  || { echo "ERROR: missing killer smali $KILLER_SMALI"; exit 1; }
python3 - "$ORIG_APK" "$WORK/official.der" <<'PYCERT'
import struct, sys, hashlib
apk, out = sys.argv[1], sys.argv[2]
d = open(apk, 'rb').read()
i = d.rfind(b'PK\x05\x06')
assert i > 0, 'EOCD not found'
cd_off = struct.unpack('<I', d[i + 16:i + 20])[0]
blk_size = struct.unpack('<Q', d[cd_off - 24:cd_off - 16])[0]
start = cd_off - blk_size - 8
assert d[start:start + 8] == struct.pack('<Q', blk_size), 'APK Signing Block magic mismatch'
pairs = d[start + 8:cd_off - 24]
off, v2 = 0, None
while off < len(pairs):
    plen = struct.unpack('<Q', pairs[off:off + 8])[0]
    pid = struct.unpack('<I', pairs[off + 8:off + 12])[0]
    val = pairs[off + 12:off + 8 + plen]
    if pid == 0x7109871a:
        v2 = val
    off += 8 + plen
assert v2, 'v2 signature block (0x7109871a) not found'
o = 4                                                    # signers seq len
o += 4                                                   # signer len
o += 4                                                   # signed-data len
dg = struct.unpack('<I', v2[o:o + 4])[0]; o += 4 + dg     # digests
o += 4                                                   # certificates seq len
ln = struct.unpack('<I', v2[o:o + 4])[0]; o += 4
der = v2[o:o + ln]
assert der[:1] == b'\x30', 'certificate DER malformed'
open(out, 'wb').write(der)
print('  cert DER %d B md5 %s' % (len(der), hashlib.md5(der).hexdigest()))
PYCERT
SIGNER_MD5="$("$APKSIGNER_BIN" verify --print-certs "$ORIG_APK" 2>/dev/null | sed -n 's/^Signer #1 certificate MD5 digest: //p' | head -1 | tr -d '\r')"
DER_MD5="$(md5 -q "$WORK/official.der" 2>/dev/null || md5sum "$WORK/official.der" | awk '{print $1}')"
echo "  证书 DER md5=${DER_MD5}（apksigner 报 ${SIGNER_MD5:-无}）"
[[ -z "$SIGNER_MD5" || "$DER_MD5" == "$SIGNER_MD5" ]] || { echo "ERROR: 证书 DER 与 apksigner 不一致 —— killer 喂错证书会静默不生效"; exit 1; }

echo "[3/6] collect com/starry smali → classes5.dex"
SMALI_ROOT="$WORK/smali_in"
mkdir -p "$SMALI_ROOT"
shopt -s nullglob
for d in "$WORK/starry_dec"/smali "$WORK/starry_dec"/smali_classes*; do
  [[ -d "$d/com/starry" ]] || continue
  # [win-adapt] cp -a 合并语义（rsync 尾斜杠 = 内容并入 com/starry，不生成嵌套）
  mkdir -p "$SMALI_ROOT/com/starry"
  cp -a "$d/com/starry/." "$SMALI_ROOT/com/starry/"
done
shopt -u nullglob
[[ -f "$SMALI_ROOT/com/starry/magic/StarryApp.smali" ]] \
  || { echo "ERROR: StarryApp.smali missing"; exit 1; }
# ---- 3a. 游戏私有 Hooks 类：按源码单独编译进 classes5（保持原类名/原方法名）----
# 根因（2026-11-14 真机）：框架 2026-11-10 起用 `-keep,allowobfuscation class com.starry.magic.**`
#   + `-repackageclasses 'com.starry.magic.o'`（commit 4476426c「注入 dex 混淆」），R8 会把
#   com.starry.magic.cocos.MwdlHooks 的方法名一起混淆并改包名；本作 classes4 注入 smali 按
#   **原类名+原方法名** invoke-static(getRet/getVal)，运行期 java.lang.NoClassDefFoundError
#   ⇒ 六项功能全部拿不到开关值（用户实测「全开全失效」）。15.0.0 出包早于该规则故未暴露。
# 修法：不动共享 proguard、不广 keep，只在本游戏私有打包步骤里用 javac+d8 把**现有源码**
#   编成同名的类放进 classes5（唯一权威仍是 app/src/main/java/.../MwdlHooks.java）。
HOOKS_SRC="$STARRY_SRC/app/src/main/java/com/starry/magic/cocos/MwdlHooks.java"
[[ -f "$HOOKS_SRC" ]] || { echo "ERROR: missing $HOOKS_SRC"; exit 1; }
AJAR=""
# [win-adapt] android.jar 同样双根探测（Windows 侧只有 android-35/36）
for v in android-36 android-35 android-34 android-33; do
  for _root in "$ANDROID_SDK" "$HOME/Library/Android/sdk"; do
    if [[ -f "$_root/platforms/$v/android.jar" ]]; then
      AJAR="$_root/platforms/$v/android.jar"; break 2
    fi
  done
done
[[ -n "$AJAR" ]] || { echo "ERROR: 找不到 android.jar（平台没装？）"; exit 1; }
mkdir -p "$WORK/hooks_cls"
"$JAVA_HOME/bin/javac" -encoding UTF-8 -source 8 -target 8 -nowarn -bootclasspath "$AJAR" \
  -d "$WORK/hooks_cls" "$HOOKS_SRC" 2>&1 | grep -v "^warning:" || true
[[ -f "$WORK/hooks_cls/com/starry/magic/cocos/MwdlHooks.class" ]] \
  || { echo "ERROR: MwdlHooks 编译失败"; exit 1; }
mkdir -p "$WORK/hooks_dex"
"$D8_BIN" --min-api 24 --output "$WORK/hooks_dex" "$WORK/hooks_cls/com/starry/magic/cocos/MwdlHooks.class" \
  || { echo "ERROR: d8 失败"; exit 1; }
"$BAKSMALI_BIN" d -o "$WORK/hooks_smali" "$WORK/hooks_dex/classes.dex" \
  || { echo "ERROR: baksmali 失败"; exit 1; }
mkdir -p "$SMALI_ROOT/com/starry/magic/cocos"
cp "$WORK/hooks_smali/com/starry/magic/cocos/MwdlHooks.smali" \
   "$SMALI_ROOT/com/starry/magic/cocos/MwdlHooks.smali"
echo "  hooks 类编译注入: Lcom/starry/magic/cocos/MwdlHooks;（源码 ${HOOKS_SRC}，android.jar=${AJAR}）"
# 防重复定义：整个 smali_in 里同名 .class 声明必须恰好 1 处
python3 - "$SMALI_ROOT" <<'PYDUP'
import io, os, sys
root = sys.argv[1]
hits = []
for dirpath, _d, files in os.walk(root):
    for fn in files:
        if not fn.endswith('.smali'):
            continue
        p = os.path.join(dirpath, fn)
        t = io.open(p, encoding="utf-8").read(4096)
        if '.class public final Lcom/starry/magic/cocos/MwdlHooks;' in t:
            hits.append(p)
assert len(hits) == 1, 'MwdlHooks 定义数 %d（期望 1）: %s' % (len(hits), hits)
print('  定义唯一 ✓ %s' % os.path.relpath(hits[0], root))
PYDUP
# 签名轨：killer 并入同一个 classes5（包名/证书按本底包现改，不写死）
mkdir -p "$SMALI_ROOT/bin"
cp -a "$KILLER_ROOT/." "$SMALI_ROOT/bin/"
[[ -f "$SMALI_ROOT/bin/mt/signature/KillerApplication193.smali" ]] || { echo "ERROR: killer smali copy failed"; exit 1; }
python3 - "$SMALI_ROOT" "$WORK/official.der" "$PKG" <<'PYKILLER'
import base64, io, os, re, sys
root, der_path, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
b64 = base64.b64encode(open(der_path, 'rb').read()).decode()
wrapped = '\\n'.join(b64[i:i + 76] for i in range(0, len(b64), 76))
p = os.path.join(root, 'bin/mt/signature/KillerApplication193.smali')
t = io.open(p, encoding='utf-8').read()
assert '.super Landroid/app/Application;' in t, 'killer 父类不是 android.app.Application'
if '@@CERT_B64_WRAPPED@@' in t or '@@PKG@@' in t:
    t = t.replace('@@CERT_B64_WRAPPED@@', wrapped).replace('@@PKG@@', pkg)
    assert '@@CERT_B64_WRAPPED@@' not in t and '@@PKG@@' not in t, 'killer 占位符残留'
else:
    t, n = re.subn(r'const-string v1, "[^"]*"', 'const-string v1, "%s"' % pkg, t, count=1)
    assert n == 1, 'killer 包名锚点未命中'
    j = t.find('const-string v0, "MI')
    assert j >= 0, 'killer 证书锚点未命中'
    k = t.find('"', j + len('const-string v0, '))
    k2 = t.find('"', k + 1)
    t = t[:j] + 'const-string v0, "%s"' % wrapped + t[k2 + 1:]
io.open(p, 'w', encoding='utf-8', newline='\n').write(t)
print('  killer: pkg=%s cert_b64=%d chars' % (pkg, len(b64)))
PYKILLER
"$SMALI_BIN" assemble -o "$WORK/classes5.dex" "$SMALI_ROOT"
ls -la "$WORK/classes5.dex"
# ---- 3a-断言：图 4 引用的 MwdlHooks 定义必须真在 classes5（2026-11-14 起硬门禁）----
# ---- 3a-断言：回读 classes5（baksmali）确认是**定义**且四方法原型齐 ----
# 为什么不用 dex 字符串计数：classes4 本次故障正是「有引用、无定义」；baksmali 的 .method 行
# 来自 encoded_methods（定义），天然带参数签名，不会把引用误判为定义。
"$BAKSMALI_BIN" d -o "$WORK/c5chk" "$WORK/classes5.dex" \
  || { echo "ERROR: baksmali classes5 失败"; exit 1; }
[[ -f "$WORK/c5chk/com/starry/magic/cocos/MwdlHooks.smali" ]] \
  || { echo "ERROR: classes5 无 Lcom/starry/magic/cocos/MwdlHooks; 定义（只有引用不算）"; exit 1; }
for m in "getRet(I)Z" "getVal(I)F" "setRet(IZ)V" "setVal(IF)V"; do
  grep -q "^\.method public static " "$WORK/c5chk/com/starry/magic/cocos/MwdlHooks.smali" \
    && grep -q "^\.method public static ${m}$" "$WORK/c5chk/com/starry/magic/cocos/MwdlHooks.smali" \
    || { echo "ERROR: classes5 的 MwdlHooks 缺方法 ${m}"; exit 1; }
done
echo "  classes5 定义+四方法原型 ✓ Lcom/starry/magic/cocos/MwdlHooks;"

SO_SRC="$SO_PREBUILT"
[[ -f "$SO_SRC" ]] || { echo "ERROR: missing libstarry_magic.so"; exit 1; }
mkdir -p "$WORK/lib/arm64-v8a"
cp "$SO_SRC" "$WORK/lib/arm64-v8a/"
[[ -f "$NDK_CXX" ]] && cp "$NDK_CXX" "$WORK/lib/arm64-v8a/libc++_shared.so"
if [[ -d "$WORK/starry_dec/assets/certs" ]]; then
  mkdir -p "$WORK/assets/certs"
  cp -R "$WORK/starry_dec/assets/certs/." "$WORK/assets/certs/"
fi

echo "[3b/6] patch classes3: GameApplication.attachBaseContext → loadLibrary（只加载 so）"
unzip -p "$ORIG_APK" classes3.dex > "$WORK/classes3_orig.dex"
"$BAKSMALI_BIN" d -o "$WORK/c3smali" "$WORK/classes3_orig.dex"
python3 - "$WORK/c3smali" <<'PY'
from pathlib import Path
import sys
app = Path(sys.argv[1]) / "com/hortorgames/gamesdk/GameApplication.smali"
t = app.read_text(encoding="utf-8")
if "starry_magic" in t and "SignSpoof" not in t:
    print("  GameApplication already patched")
else:
    inject = """
.method protected attachBaseContext(Landroid/content/Context;)V
    .locals 1
    .param p1, "base"    # Landroid/content/Context;

    invoke-super {p0, p1}, Landroidx/multidex/MultiDexApplication;->attachBaseContext(Landroid/content/Context;)V

    # starry：只 loadLibrary → JNI_OnLoad 起菜单服务。
    # 2026-10-28 用户指令已整体删除 sign/SignSpoof 且禁止复活（依赖隐藏 API 豁免，
    # Android 14 user 版必失败）；此处**不得**再注入 SignSpoof->install —— 框架里已无该类，
    # 注入即变成指向不存在类的硬引用，attachBaseContext 执行时 NoClassDefFoundError 启动崩溃。
    const-string v0, "starry_magic"

    invoke-static {v0}, Ljava/lang/System;->loadLibrary(Ljava/lang/String;)V

    return-void
.end method

"""
    marker = ".method public onCreate()V"
    if marker not in t:
        raise SystemExit("GameApplication.onCreate missing")
    t = t.replace(marker, inject + marker, 1)
    app.write_text(t, encoding="utf-8")
    print("  +attachBaseContext → loadLibrary only (no SignSpoof)")
PY
"$SMALI_BIN" assemble -o "$WORK/classes3.dex" "$WORK/c3smali"
ls -la "$WORK/classes3.dex"

echo "[3c/6] patch classes4: AppActivity + force TapTap WebLogin + get_ret"
unzip -p "$ORIG_APK" classes4.dex > "$WORK/classes4_orig.dex"
"$BAKSMALI_BIN" d -o "$WORK/c4smali" "$WORK/classes4_orig.dex"
python3 - "$WORK/c4smali" <<'PY'
from pathlib import Path
import re, sys
root = Path(sys.argv[1])

# 旧版 Tap SDK：ActivityHandler.authorize 会跳转 com.taptap 客户端 SSO（改签必失败）
# 抛 ActivityNotFoundException → LoginClient.sendLoginRequest catch 走 WebViewHandler
ah = root / "com/taptap/sdk/ui/ActivityHandler.smali"
if not ah.is_file():
    raise SystemExit(f"missing {ah}")
ah_t = ah.read_text(encoding="utf-8")
FORCE_WEB = """.method public authorize(Lcom/taptap/sdk/LoginRequest;)V
    .locals 1
    .param p1, "request"    # Lcom/taptap/sdk/LoginRequest;

    # starry: force WebLogin — 禁止跳转 TapTap 客户端 SSO
    new-instance v0, Landroid/content/ActivityNotFoundException;

    const-string p1, "starry_force_web_login"

    invoke-direct {v0, p1}, Landroid/content/ActivityNotFoundException;-><init>(Ljava/lang/String;)V

    throw v0
.end method"""
ah2, n = re.subn(
    r"\.method public authorize\(Lcom/taptap/sdk/LoginRequest;\)V[\s\S]*?\.end method",
    FORCE_WEB,
    ah_t,
    count=1,
)
if n != 1:
    raise SystemExit("ActivityHandler.authorize patch failed")
ah.write_text(ah2, encoding="utf-8")
print("  ActivityHandler.authorize → force WebLogin")

act = root / "org/cocos2dx/javascript/AppActivity.smali"
s = act.read_text(encoding="utf-8")

# onCreate 尾部启动 MenuService（在 return-void 前）
if "MenuService;->start" not in s:
    marker = """    invoke-virtual {v0, p1}, Lcom/hortorgames/gamesdk/common/AppSDK;->onCreate(Landroid/os/Bundle;)V

    return-void
.end method"""
    inject = """    invoke-virtual {v0, p1}, Lcom/hortorgames/gamesdk/common/AppSDK;->onCreate(Landroid/os/Bundle;)V

    invoke-static {p0}, Lcom/starry/magic/menu/MenuService;->start(Landroid/content/Context;)V

    return-void
.end method"""
    if marker not in s:
        raise SystemExit("AppActivity.onCreate tail not found")
    s = s.replace(marker, inject, 1)
    print("  onCreate → MenuService.start")
else:
    print("  MenuService.start already present")

if "MenuService;->notifyHostResumed" not in s:
    s2, n = re.subn(
        r"(\.method protected onResume\(\)V[\s\S]*?)(    return-void\n\.end method)",
        r"\1    invoke-static {p0}, Lcom/starry/magic/menu/MenuService;->notifyHostResumed(Landroid/app/Activity;)V\n\n\2",
        s, count=1)
    if n != 1:
        raise SystemExit("AppActivity.onResume patch failed")
    s = s2
    print("  onResume → notifyHostResumed")
else:
    print("  onResume already patched")

if "MenuService;->notifyHostLeaving" not in s:
    # onPause 末尾
    s2, n = re.subn(
        r"(\.method protected onPause\(\)V[\s\S]*?)(    return-void\n\.end method)",
        r"\1    invoke-static {}, Lcom/starry/magic/menu/MenuService;->notifyHostLeaving()V\n\n\2",
        s, count=1)
    if n != 1:
        raise SystemExit("AppActivity.onPause patch failed")
    s = s2
    print("  onPause → notifyHostLeaving")
else:
    print("  onPause already patched")

if "onUserLeaveHint" not in s:
    leave = """
.method protected onUserLeaveHint()V
    .locals 0

    invoke-super {p0}, Landroid/app/Activity;->onUserLeaveHint()V

    invoke-static {}, Lcom/starry/magic/menu/MenuService;->notifyHostLeaving()V

    return-void
.end method

"""
    marker = ".method protected onPause()V"
    if marker not in s:
        raise SystemExit("onPause marker missing")
    s = s.replace(marker, leave + marker, 1)
    print("  +onUserLeaveHint")

if "MwdlHooks;->getRet" not in s:
    s += """
.method public static get_ret(I)Z
    .locals 1
    .param p0, "index"    # I

    invoke-static {p0}, Lcom/starry/magic/cocos/MwdlHooks;->getRet(I)Z

    move-result v0

    return v0
.end method

.method public static set_ret(IZ)V
    .locals 0
    .param p0, "index"    # I
    .param p1, "on"    # Z

    invoke-static {p0, p1}, Lcom/starry/magic/cocos/MwdlHooks;->setRet(IZ)V

    return-void
.end method
"""
    print("  +get_ret/set_ret → MwdlHooks")
else:
    print("  get_ret already present")

if "MwdlHooks;->getVal" not in s:
    s += """
.method public static get_val(I)F
    .locals 1
    .param p0, "index"    # I

    invoke-static {p0}, Lcom/starry/magic/cocos/MwdlHooks;->getVal(I)F

    move-result v0

    return v0
.end method

.method public static set_val(IF)V
    .locals 0
    .param p0, "index"    # I
    .param p1, "v"    # F

    invoke-static {p0, p1}, Lcom/starry/magic/cocos/MwdlHooks;->setVal(IF)V

    return-void
.end method
"""
    print("  +get_val/set_val → MwdlHooks")
else:
    print("  get_val already present")

act.write_text(s, encoding="utf-8")
PY
"$SMALI_BIN" assemble -o "$WORK/classes4.dex" "$WORK/c4smali"
ls -la "$WORK/classes4.dex"

echo "[4/6] binary AndroidManifest（保留 GameApplication，加菜单权限/服务）"
if [[ -n "${MWDL_BINARY_MANIFEST:-}" && -f "$MWDL_BINARY_MANIFEST" ]]; then
  cp "$MWDL_BINARY_MANIFEST" "$WORK/AndroidManifest.xml"
elif [[ -f "$MF_CACHE" ]]; then
  cp "$MF_CACHE" "$WORK/AndroidManifest.xml"
  echo "  using cached $MF_CACHE"
else
  echo "  generate binary Manifest once (apktool d -s + b extract)"
  apktool d -f -s -o "$WORK/orig_dec" "$ORIG_APK" >/dev/null
  python3 - "$WORK/orig_dec/AndroidManifest.xml" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1])
t = p.read_text(encoding="utf-8")
perms = []
if "SYSTEM_ALERT_WINDOW" not in t:
    perms.append('    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>')
if 'name="android.permission.FOREGROUND_SERVICE"' not in t and "android.permission.FOREGROUND_SERVICE/" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE"/>')
if "FOREGROUND_SERVICE_SPECIAL_USE" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>')
if perms:
    i = t.find("<uses-permission")
    t = t[:i] + "\n".join(perms) + "\n" + t[i:]
# 保留 com.hortorgames.gamesdk.GameApplication，不换成 StarryApp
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
# 签名轨挂载点：appComponentFactory 早于真实 Application 与一切 Provider，
# 由它触发 bin.mt.signature.KillerApplication193.<clinit> 完成运行时签名替换。
# 官方清单原本就挂 androidx.core.app.CoreComponentFactory ⇒ 必须**替换**（直接追加会被守卫跳过的坑）
import re as _re
FACTORY = "com.starry.magic.sign.StarryAppComponentFactory"
if 'android:appComponentFactory="%s"' % FACTORY in t:
    print("  appComponentFactory already set")
elif 'android:appComponentFactory="' in t:
    t2, _n = _re.subn(r'android:appComponentFactory="[^"]*"',
                      'android:appComponentFactory="%s"' % FACTORY, t, count=1)
    if _n != 1:
        raise SystemExit("appComponentFactory replace failed")
    t = t2
else:
    _m = _re.search(r"<application\b[^>]*>", t)
    if not _m:
        raise SystemExit("application tag not found")
    _tag = _m.group(0)
    t = t.replace(_tag, _tag[:-1] + '\n        android:appComponentFactory="%s">' % FACTORY, 1)
p.write_text(t, encoding="utf-8")
print("  text Manifest patched (keep GameApplication + appComponentFactory)")
PY
  rm -rf "$WORK/orig_dec"/smali* 2>/dev/null || true
  apktool b -f "$WORK/orig_dec" -o "$WORK/mf_only.apk" >/dev/null
  unzip -p "$WORK/mf_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
  cp "$WORK/AndroidManifest.xml" "$MF_CACHE"
  echo "  cached → $MF_CACHE"
fi
ls -la "$WORK/AndroidManifest.xml"
# 硬自检：AXML 字符串池是 UTF-16LE，直接按字节找工厂类名
python3 - "$WORK/AndroidManifest.xml" <<'PYMF'
import sys
b = open(sys.argv[1], 'rb').read()
assert b[:4] == b'\x03\x00\x08\x00', 'manifest 不是二进制 AXML'
need = 'com.starry.magic.sign.StarryAppComponentFactory'.encode('utf-16-le')
assert need in b, 'appComponentFactory 未进 AXML（签名轨不会挂载）'
print('  AXML appComponentFactory ✓（%d B）' % len(b))
PYMF

echo "[5/6] zip surgical merge"
python3 - "$ORIG_APK" "$WORK" "$WORK/unsigned.apk" <<'PY'
import sys, zipfile, hashlib
from pathlib import Path

src, work, dst = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
mf = (work / "AndroidManifest.xml").read_bytes()
c3 = (work / "classes3.dex").read_bytes()
c4 = (work / "classes4.dex").read_bytes()
c5 = (work / "classes5.dex").read_bytes()
extras = {}
for p in (work / "lib").rglob("*"):
    if p.is_file():
        extras["lib/" + str(p.relative_to(work / "lib")).replace("\\", "/")] = p.read_bytes()
certs = work / "assets" / "certs"
if certs.is_dir():
    for p in certs.rglob("*"):
        if p.is_file():
            extras["assets/certs/" + str(p.relative_to(certs)).replace("\\", "/")] = p.read_bytes()

replace = {
    "AndroidManifest.xml": mf,
    "classes3.dex": c3,
    "classes4.dex": c4,
    "classes5.dex": c5,
}

zin = zipfile.ZipFile(src, "r")
assert "classes5.dex" not in zin.namelist(), "original APK already has classes5.dex"
zout = zipfile.ZipFile(dst, "w")
n = 0
for item in zin.infolist():
    name = item.filename
    if name.startswith("META-INF/"):
        continue
    if name in extras:
        continue
    if name in replace and name != "classes5.dex":
        data = replace[name]
    else:
        data = zin.read(item)
    info = zipfile.ZipInfo(name, item.date_time)
    if name == "resources.arsc":
        info.compress_type = zipfile.ZIP_STORED
    elif name == "AndroidManifest.xml":
        info.compress_type = zipfile.ZIP_DEFLATED
    else:
        info.compress_type = item.compress_type
    info.external_attr = item.external_attr
    info.create_system = 3
    zout.writestr(info, data)
    n += 1

# 新增 classes5（原包无）
info = zipfile.ZipInfo("classes5.dex")
info.compress_type = zipfile.ZIP_DEFLATED
info.create_system = 3
zout.writestr(info, c5)
n += 1

for name, data in sorted(extras.items()):
    info = zipfile.ZipInfo(name)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.create_system = 3
    zout.writestr(info, data)
    n += 1
zin.close(); zout.close()

zin2 = zipfile.ZipFile(src, "r")
zout2 = zipfile.ZipFile(dst, "r")
for name in ("resources.arsc", "classes.dex", "classes2.dex"):
    assert hashlib.sha256(zin2.read(name)).hexdigest() == hashlib.sha256(zout2.read(name)).hexdigest(), name
assert "classes5.dex" in zout2.namelist()
assert "lib/arm64-v8a/libstarry_magic.so" in zout2.namelist()
print(f"  merged ok; entries≈{n}; c3={len(c3)} c4={len(c4)} c5={len(c5)}")
zin2.close(); zout2.close()
PY

echo "[6/6] zipalign + sign → $SIGNED"
ALIGNED="$WORK/aligned.apk"
if [[ -n "$BT" ]]; then
  "$ZIPALIGN_BIN" -f -p 4 "$WORK/unsigned.apk" "$ALIGNED"
else
  cp "$WORK/unsigned.apk" "$ALIGNED"
fi
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
mkdir -p "$OUT"
if [[ -f "$KS" && -n "$BT" && -f "$APKSIGNER_BIN" ]]; then
  "$APKSIGNER_BIN" sign \
    --ks "$KS" --ks-key-alias "$KS_ALIAS" \
    --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" \
    --out "$SIGNED" "$ALIGNED"
  "$APKSIGNER_BIN" verify --print-certs "$SIGNED" 2>&1 | head -6 || true
else
  java -jar "$SIGNER" -a "$ALIGNED" --out "$OUT" --allowResign \
    --ks "$KS" --ksAlias "$KS_ALIAS" --ksPass "$KS_PASS" --ksKeyPass "$KS_PASS"
  CAND=$(ls -t "$OUT"/*surgical*Signed*.apk 2>/dev/null | head -1 || true)
  [[ -n "${CAND:-}" ]] && cp -f "$CAND" "$SIGNED"
fi
ls -lh "$SIGNED"

if [[ "${STARRY_INSTALL:-0}" == "1" ]]; then
  REMOTE="/data/local/tmp/mwdl_surgical.apk"
  adb push "$SIGNED" "$REMOTE"
  adb shell am force-stop "$PKG" 2>/dev/null || true
  # 大资源游戏：仅覆盖安装，禁止默认卸载
  if ! adb shell "su -c 'pm install -r -d --user 0 \"$REMOTE\"'" 2>/dev/null; then
    echo "[install] cover-install failed — 不自动卸载；请人工处理签名冲突后重试"
    exit 1
  fi
  adb shell "rm -f $REMOTE" 2>/dev/null || true
  echo "log: adb logcat -s StarryApp:V StarryMagic:V Mwdl:V MenuService:V StarrySignSpoof:V"
fi

echo "DONE: $SIGNED"
echo "NOTE: 默认未装机。需要覆盖装机时再 STARRY_INSTALL=1 并先在聊天确认。"
