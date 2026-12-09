#!/usr/bin/env bash
# script-policy: {"purpose": "造梦西游·黎尤浩劫 1.1.0 vc3（4399 渠道，雷电模拟器 pull）Windows/Git Bash 外科组装：loadLibrary 引导 + 4399/FN 签名静态回灌 + 新增 classes7 菜单 dex + 私有 mk 重编 so + 最小 Manifest", "inputs": "02_apks/造梦西游/base_official.apk、13_scratch 热更明文（可选 ZMXY_HOT_JS 做锚点门）、mod菜单/starry-mod-menu、01_tools/starry_release.jks", "outputs": "08_output/造梦西游/造梦西游_1.1.0_surgical-releaseSigned.apk", "boundary": "只做 zip 外科；禁止 apktool b 整包、禁止改 Main.cpp/MainModern.cpp/GameConfig.h/公共 Android.mk、禁止复活 SignSpoof、脚本内不卸载不安装", "prior_art": "scripts/surgical_zmxy_1.1.0.sh（mac 版）、surgical_zmws_1.34_vc79_win.sh（Windows 平台蓝本）", "evidence": "10_docs/造梦西游/造梦西游_星光复刻_1.1.0_20261209.md"}
# 造梦西游·黎尤浩劫 1.1.0 / vc3 / 4399（雷电模拟器 pull）— Windows 版
#
# 与 2026-09-29 mac 版的差异：
#   1) SignSpoof 已删除（2026-10-28）→ 改为静态回灌官方证书值：
#        classes.dex  cn.m4399.operate.support.AppInfo.d()            -> SHA-256(cert DER)
#        classes5.dex com.ssjj.fnsdk.core.util.ApkUtil.getSignMd5Str  -> MD5(cert DER)
#        classes3.dex com.ssjj.fnsdk.core.SsjjFNUtility.getApkSign    -> MD5(cert DER)
#   2) Windows 工具链（ndk-build.cmd / apksigner.bat / md5sum / 纯 ASCII 工作区）
#   3) 脚本只出包，不装机；异签名卸载需用户当轮确认
#
# 用法：
#   bash scripts/surgical_zmxy_1.1.0_win.sh
#   ZMXY_HOT_JS=/path/to/index.js bash scripts/surgical_zmxy_1.1.0_win.sh   # 额外做最新热更锚点门
set -euo pipefail

if [[ "${STARRY_INSTALL:-0}" != "0" ]]; then
  echo "ERROR: 本脚本只出包不装机（异签名卸载需用户当轮确认）" >&2
  exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
STARRY_SRC="$(cd "$SCRIPT_DIR/.." && pwd)"
source "$STARRY_SRC/../../04_scripts/_common/env.sh"
NIXIANG="$NIXIANG_ROOT"

GAME="造梦西游"
VER="1.1.0"
VC="3"
PKG="com.xm4399.zmxy6hj"
ORIG_APK="$NIXIANG/02_apks/$GAME/base_official.apk"
ORIG_MD5="d5ca19093f94b47b2cced7054d34177d"
# 官方证书（apksigner verify --print-certs 02_apks/造梦西游/base_official.apk）
CERT_SHA256="ae5cd161e3fdee00fec086bfb2cc38cbeb832a4767212a649265b6c5f0244c42"
CERT_MD5="c07390da1d165f6d004588f7d3847d77"

OUT="$NIXIANG/08_output/$GAME"
SIGNED="$OUT/${GAME}_${VER}_surgical-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/zmxy_1.1.0_build"
B="$WORK/work"
STARRY_WORK="$WORK/starry"

SMALI_JAR="$NIXIANG/01_tools/smali/smali-fat.jar"
BAKSMALI_JAR="$NIXIANG/01_tools/smali/baksmali-fat.jar"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
KS="$NIXIANG/01_tools/starry_release.jks"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"

BT="${NIXIANG_BUILD_TOOLS:-}"
[[ -n "$BT" ]] || { echo "ERROR: build-tools 未解析（NIXIANG_BUILD_TOOLS 空）" >&2; exit 1; }
AAPT2="$BT/aapt2.exe"; [[ -x "$AAPT2" ]] || AAPT2="$BT/aapt2"
ZIPALIGN="$BT/zipalign.exe"; [[ -x "$ZIPALIGN" ]] || ZIPALIGN="$BT/zipalign"
APKSIGNER="$BT/apksigner.bat"
[[ -f "$APKSIGNER" ]] || { echo "ERROR: apksigner.bat missing in $BT" >&2; exit 1; }

NDK="${ANDROID_NDK_HOME:-${NIXIANG_NDK_HOME:-$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c}}"
NDK_BUILD="$NDK/build/ndk-build"
[[ -x "$NDK_BUILD" ]] || NDK_BUILD="$NDK/ndk-build"
NDK_BUILD_CMD="$NDK/ndk-build.cmd"
[[ -f "$NDK_BUILD_CMD" ]] || NDK_BUILD_CMD=""
GNUMAKE="${GNUMAKE:-$NDK/prebuilt/windows-x86_64/bin/make.exe}"
NDK_CXX="$NDK/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"

JAVA_HOME="${JAVA_HOME:-${NIXIANG_JAVA17:-}}"
[[ -n "$JAVA_HOME" ]] || { echo "ERROR: JAVA_HOME 未解析" >&2; exit 1; }
export PATH="$JAVA_HOME/bin:$PATH"
JAVA_HOME_W="$(cygpath -w "$JAVA_HOME" 2>/dev/null || echo "$JAVA_HOME")"
ANDROID_HOME="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-/c/Users/Administrator/AppData/Local/Android/Sdk}}"
ANDROID_HOME="$(cygpath -w "$ANDROID_HOME" 2>/dev/null || echo "$ANDROID_HOME")"
export ANDROID_HOME ANDROID_SDK_ROOT="$ANDROID_HOME"
export GNUMAKE

PASS() { echo "  PASS  $*"; }
FAIL() { echo "  FAIL  $*" >&2; exit 1; }
STEP() { echo; echo "== $* =="; }
md5f() { md5sum "$1" | cut -d' ' -f1; }

apksigner_bat() {
  ( JAVA_HOME="$JAVA_HOME_W"; "$APKSIGNER" "$@" )
}

STEP "[0/9] 预检"
[[ -f "$ORIG_APK" ]] || FAIL "missing $ORIG_APK"
[[ "$(md5f "$ORIG_APK")" == "$ORIG_MD5" ]] || FAIL "底包 md5 不符"
[[ -f "$SMALI_JAR" && -f "$BAKSMALI_JAR" && -f "$APKTOOL_JAR" && -f "$KS" ]] || FAIL "工具缺失"
{ [[ -x "$NDK_BUILD" ]] || [[ -f "$NDK_BUILD_CMD" ]]; } || FAIL "missing ndk-build"
[[ -f "$NDK_CXX" ]] || FAIL "missing libc++_shared.so"
JS_HDR="$STARRY_SRC/app/src/main/jni/Games/ZmxyPatchJs.h"
MK="$STARRY_SRC/app/src/main/jni/Android_zmxy.mk"
[[ -f "$JS_HDR" && -f "$MK" ]] || FAIL "missing ZmxyPatchJs.h / Android_zmxy.mk"
grep -q 'Games/ZmxyMod.cpp' "$MK" || FAIL "$MK 未指向 ZmxyMod"
grep -q '"get_val","(I)I",1' "$JS_HDR" || FAIL "伤害倍率未走 get_val(I)I"
grep -q '"get_ret","(I)Z",2' "$JS_HDR" || FAIL "无敌未走 get_ret(2)"
grep -q '"get_ret","(I)Z",3' "$JS_HDR" || FAIL "无限技能未走 get_ret(3)"
if grep -q '"get_val","(I)I",2' "$JS_HDR" || grep -q '"get_val","(I)I",3' "$JS_HDR"; then
  FAIL "toggle 走了 get_val 数值读"
fi
PASS "底包 md5、工具链、NDK、keystore、控件读取方式"

mkdir -p "$OUT" "$B" "$WORK"
LOCK_DIR="$WORK/.lock"
mkdir "$LOCK_DIR" 2>/dev/null || FAIL "lock $LOCK_DIR held"
echo $$ >"$LOCK_DIR/pid"
trap 'rm -rf "$LOCK_DIR"' EXIT

STEP "[0b/9] 静态锚点门（合成脚本语法 + 可选最新热更明文）"
python3.11 - "$JS_HDR" "$B/zmxy_js_spliced.js" <<'PY'
import re, sys
from pathlib import Path
src = Path(sys.argv[1]).read_text(encoding="utf-8")
dst = Path(sys.argv[2])
ACT = "com.xm4399.zm6.AppActivity"

def grab(name):
    m = re.search(r'const char\*\s+' + name + r'\s*=\s*R"ZMXYJS\((.*?)\)ZMXYJS";', src, re.S)
    if not m:
        raise SystemExit("ERROR: 未找到拼接体 " + name)
    body = m.group(1)
    if body.count("%s") != (2 if name == "kZmxyDmgHookFmt" else 1):
        raise SystemExit("ERROR: %s 的 %%s 占位数量异常" % name)
    return body.replace("%s", ACT)

dmg = grab("kZmxyDmgHookFmt")
uls = grab("kZmxySkillHookFmt")
DMG_ANCHORS = ["if (0 == e || this.isDead()) return 0;", "if(0==e||this.isDead())return 0;"]
SKILL_ANCHORS = [
    'if (this.mPlayer.isDead() || this.mPlayer.mBuffMgr && !this.mPlayer.mBuffMgr.isCanReleaseSkill()) return "1";',
    'if(this.mPlayer.isDead()||this.mPlayer.mBuffMgr&&!this.mPlayer.mBuffMgr.isCanReleaseSkill())return"1";',
]
s = (
    "function _takeDamage(e) {\n"
    "  if (0 == e || this.isDead()) return 0;\n"
    "  return e;\n"
    "}\n"
    "function _trySkill() {\n"
    '  if (this.mPlayer.isDead() || this.mPlayer.mBuffMgr && !this.mPlayer.mBuffMgr.isCanReleaseSkill()) return "1";\n'
    "  return null;\n"
    "}\n"
)
hit = 0
for a in DMG_ANCHORS:
    p = s.find(a)
    if p >= 0:
        s = s[: p + len(a)] + dmg + s[p + len(a):]
        hit |= 1
        break
for a in SKILL_ANCHORS:
    p = s.find(a)
    if p >= 0:
        s = s[:p] + uls + s[p:]
        hit |= 2
        break
if hit != 3:
    raise SystemExit("ERROR: 合成脚本锚点命中失败 dmg=%d uls=%d" % (hit & 1, (hit >> 1) & 1))
dst.write_text(s, encoding="utf-8")
print("  合成脚本锚点命中 dmg=1 uls=1")
PY
if command -v node >/dev/null 2>&1; then
  node --check "$B/zmxy_js_spliced.js" || FAIL "JS 拼接体语法关失败"
  PASS "node --check"
else
  echo "  WARN: 本机无 node，跳过 JS 语法关"
fi

if [[ -n "${ZMXY_HOT_JS:-}" ]]; then
  [[ -f "$ZMXY_HOT_JS" ]] || FAIL "ZMXY_HOT_JS 不存在: $ZMXY_HOT_JS"
  python3.11 "$NIXIANG/04_scripts/造梦西游/zmxy_splice_syntax_check.py" \
    --header "$JS_HDR" --js "$ZMXY_HOT_JS" --out "$B/zmxy_real_patched.js" \
    || FAIL "最新热更明文拼接语法关失败"
  PASS "最新热更明文 6 锚点各 1 次 + node --check"
fi

STEP "[1/9] 复制 starry 源到纯 ASCII 路径（Windows cmd 不能处理中文路径）"
if [[ "${ZMXY_REBUILD_STARRY:-0}" == "1" || ! -f "$STARRY_WORK/build.gradle" ]]; then
  rm -rf "$STARRY_WORK"
  mkdir -p "$STARRY_WORK"
  tar -C "$STARRY_SRC" --exclude=.gradle --exclude=app/build --exclude=build \
    --exclude=auth-server/.venv --exclude=auth-server/data --exclude=.idea \
    --exclude=local.properties --exclude="libs_*" --exclude="obj_*" \
    -cf - . | tar -C "$STARRY_WORK" -xf -
  PASS "copied → $STARRY_WORK"
else
  PASS "reuse $STARRY_WORK"
fi

STEP "[2/9] 重编 so（Android_zmxy.mk，SHELL=cmd）"
if [[ -x "$NDK_BUILD" ]]; then
  ( cd "$STARRY_WORK/app/src/main/jni" && "$NDK_BUILD" -C . \
      NDK_PROJECT_PATH=../.. APP_BUILD_SCRIPT=./Android_zmxy.mk \
      NDK_APPLICATION_MK=./Application.mk \
      NDK_OUT="$STARRY_WORK/obj_zmxy" NDK_LIBS_OUT="$STARRY_WORK/libs_zmxy" \
      SHELL=cmd -j8 ) >"$B/ndk.log" 2>&1 || { tail -30 "$B/ndk.log"; FAIL "ndk-build"; }
else
  ( cd "$STARRY_WORK/app/src/main/jni" && cmd //c "$(cygpath -w "$NDK_BUILD_CMD")" \
      NDK_PROJECT_PATH=../.. APP_BUILD_SCRIPT=./Android_zmxy.mk \
      NDK_APPLICATION_MK=./Application.mk \
      NDK_OUT="$(cygpath -w "$STARRY_WORK/obj_zmxy")" NDK_LIBS_OUT="$(cygpath -w "$STARRY_WORK/libs_zmxy")" \
      -j8 ) >"$B/ndk.log" 2>&1 || { tail -30 "$B/ndk.log"; FAIL "ndk-build.cmd"; }
fi
SO="$STARRY_WORK/libs_zmxy/arm64-v8a/libstarry_magic.so"
[[ -f "$SO" ]] || FAIL "no $SO"
for s in '[Zmxy]' starry_zmxy_dmg starry_zmxy_uls Toggle_无限技能 \
         _ZN2se12ScriptEngine10evalStringEPKclPNS_5ValueES2_; do
  LC_ALL=C grep -aq "$s" "$SO" || FAIL "so 缺 $s"
done
if LC_ALL=C grep -aq '\[Zmws\]' "$SO" || LC_ALL=C grep -aq 'starry_zmws_' "$SO"; then
  FAIL "so 残留上一款（造梦无双）标签"
fi
mkdir -p "$B/lib/arm64-v8a"
cp -f "$SO" "$B/lib/arm64-v8a/libstarry_magic.so"
cp -f "$NDK_CXX" "$B/lib/arm64-v8a/libc++_shared.so"
PASS "so md5=$(md5f "$SO") size=$(stat -c %s "$SO")"

STEP "[3/9] gradle assembleRelease（ASCII 路径 + ANDROID_HOME，无 local.properties）"
rm -f "$STARRY_WORK/local.properties"
( cd "$STARRY_WORK" && ./gradlew assembleRelease --console=plain --offline ) \
  >"$B/gradle.log" 2>&1 || { tail -40 "$B/gradle.log"; FAIL "gradle"; }
STARRY_APK="$STARRY_WORK/app/build/outputs/apk/release/app-release.apk"
[[ -f "$STARRY_APK" ]] || FAIL "missing starry apk"
PASS "starry apk $(stat -c %s "$STARRY_APK") B"

STEP "[4/9] 解 starry → classes7.dex"
rm -rf "$B/starry_dec" "$B/starry_smali"
java -jar "$APKTOOL_JAR" d -f -o "$B/starry_dec" "$STARRY_APK" >/dev/null
mkdir -p "$B/starry_smali/com"
for d in "$B/starry_dec"/smali "$B/starry_dec"/smali_classes*; do
  [[ -d "$d/com/starry" ]] || continue
  cp -a "$d/com/starry" "$B/starry_smali/com/"
done
[[ -f "$B/starry_smali/com/starry/magic/cocos/ZmxyHooks.smali" ]] || FAIL "R8 未 keep ZmxyHooks"
[[ -f "$B/starry_smali/com/starry/magic/menu/MenuService.smali" ]] || FAIL "MenuService.smali missing"
java -jar "$SMALI_JAR" assemble -o "$B/classes7.dex" "$B/starry_smali"
[[ -s "$B/classes7.dex" ]] || FAIL "classes7 empty"
PASS "classes7.dex $(stat -c %s "$B/classes7.dex") B"

STEP "[5/9] baksmali 原包 classes/3/4/5 + 注入/签名回灌"
for n in classes classes3 classes4 classes5; do
  unzip -p "$ORIG_APK" "$n.dex" > "$B/$n.dex"
  rm -rf "$B/smali_$n"
  java -jar "$BAKSMALI_JAR" d -o "$B/smali_$n" "$B/$n.dex"
done

python3.11 - "$B" "$CERT_SHA256" "$CERT_MD5" <<'PY'
import re, sys
from pathlib import Path

b = Path(sys.argv[1]); sha = sys.argv[2]; md5 = sys.argv[3]

def replace_method(text, prefix, block):
    pat = re.compile(r"^\." + re.escape(prefix) + r"[^\n]*\n.*?^\.end method\n?", re.S | re.M)
    out, n = pat.subn(block + "\n", text, count=1)
    if n != 1:
        raise SystemExit("method not found: " + prefix)
    return out

def patch(path, prefix, block):
    p = Path(path); t = p.read_text(encoding="utf-8")
    p.write_text(replace_method(t, prefix, block), encoding="utf-8")
    print("  patched", p.name)

patch(b/"smali_classes/cn/m4399/operate/support/AppInfo.smali",
      "method d()Ljava/lang/String;",
      '.method d()Ljava/lang/String;\n    .registers 1\n\n    const-string v0, "%s"\n\n    return-object v0\n.end method' % sha)
patch(b/"smali_classes5/com/ssjj/fnsdk/core/util/ApkUtil.smali",
      "method public static getSignMd5Str(Landroid/content/Context;)Ljava/lang/String;",
      '.method public static getSignMd5Str(Landroid/content/Context;)Ljava/lang/String;\n    .registers 1\n\n    const-string v0, "%s"\n\n    return-object v0\n.end method' % md5)
patch(b/"smali_classes3/com/ssjj/fnsdk/core/SsjjFNUtility.smali",
      "method public static getApkSign(Landroid/content/Context;)Ljava/lang/String;",
      '.method public static getApkSign(Landroid/content/Context;)Ljava/lang/String;\n    .registers 1\n\n    const-string v0, "%s"\n\n    return-object v0\n.end method' % md5)

app = b/"smali_classes4/com/ssjj/fnsdk/tool/privacy_policy/FNApplication.smali"
t = app.read_text(encoding="utf-8")
needle = "    invoke-super {p0, p1}, Lcom/ssjj/fnsdk/platform/FN4399HzApplication;->attachBaseContext(Landroid/content/Context;)V\n"
if needle not in t:
    raise SystemExit("FNApplication.attachBaseContext super missing")
if "starry_magic" not in t:
    t = t.replace(needle, needle + '\n    const-string v0, "starry_magic"\n\n    invoke-static {v0}, Ljava/lang/System;->loadLibrary(Ljava/lang/String;)V\n', 1)
    app.write_text(t, encoding="utf-8"); print("  patched FNApplication (loadLibrary only)")

act = b/"smali_classes5/com/xm4399/zm6/AppActivity.smali"
s = act.read_text(encoding="utf-8")
super_on = "    invoke-super {p0, p1}, Lorg/cocos2dx/lib/Cocos2dxActivity;->onCreate(Landroid/os/Bundle;)V\n"
if "MenuService;->start" not in s:
    if super_on not in s: raise SystemExit("AppActivity.onCreate super missing")
    s = s.replace(super_on, '    const-string v0, "starry_magic"\n\n    invoke-static {v0}, Ljava/lang/System;->loadLibrary(Ljava/lang/String;)V\n\n' + super_on, 1)
    marker = "    invoke-virtual {p1, v0}, Landroid/view/Window;->addFlags(I)V\n\n    return-void\n.end method"
    inject = "    invoke-virtual {p1, v0}, Landroid/view/Window;->addFlags(I)V\n\n    invoke-static {p0}, Lcom/starry/magic/menu/MenuService;->start(Landroid/content/Context;)V\n\n    return-void\n.end method"
    if marker not in s: raise SystemExit("onCreate tail missing")
    s = s.replace(marker, inject, 1); print("  patched onCreate")

def before_ret(text, sig, inject, tag):
    i = text.find(sig)
    if i < 0: raise SystemExit(tag + " missing")
    j = text.find(".end method", i)
    block = text[i:j]
    p = block.rfind("    return-void")
    if p < 0: raise SystemExit(tag + " no return")
    return text[:i] + block[:p] + inject + block[p:] + text[j:]

if "notifyHostResumed" not in s:
    s = before_ret(s, ".method protected onResume()V",
                   "    invoke-static {p0}, Lcom/starry/magic/menu/MenuService;->notifyHostResumed(Landroid/app/Activity;)V\n\n", "onResume")
if "notifyHostLeaving" not in s:
    s = before_ret(s, ".method protected onPause()V",
                   "    invoke-static {}, Lcom/starry/magic/menu/MenuService;->notifyHostLeaving()V\n\n", "onPause")
if "onUserLeaveHint" not in s:
    leave = "\n.method protected onUserLeaveHint()V\n    .locals 0\n\n    invoke-super {p0}, Landroid/app/Activity;->onUserLeaveHint()V\n\n    invoke-static {}, Lcom/starry/magic/menu/MenuService;->notifyHostLeaving()V\n\n    return-void\n.end method\n\n"
    s = s.replace(".method protected onPause()V", leave + ".method protected onPause()V", 1)
if "ZmxyHooks;->getRet" not in s:
    s += '''
.method public static get_ret(I)Z
    .locals 1
    .param p0, "index"    # I

    invoke-static {p0}, Lcom/starry/magic/cocos/ZmxyHooks;->getRet(I)Z

    move-result v0

    return v0
.end method

.method public static set_ret(IZ)V
    .locals 0
    .param p0, "index"    # I
    .param p1, "on"    # Z

    invoke-static {p0, p1}, Lcom/starry/magic/cocos/ZmxyHooks;->setRet(IZ)V

    return-void
.end method

.method public static get_val(I)I
    .locals 1
    .param p0, "index"    # I

    invoke-static {p0}, Lcom/starry/magic/cocos/ZmxyHooks;->getVal(I)I

    move-result v0

    return v0
.end method

.method public static set_val(II)V
    .locals 0
    .param p0, "index"    # I
    .param p1, "value"    # I

    invoke-static {p0, p1}, Lcom/starry/magic/cocos/ZmxyHooks;->setVal(II)V

    return-void
.end method
'''
act.write_text(s, encoding="utf-8"); print("  patched AppActivity (onCreate/onResume/onPause/onUserLeaveHint + get_ret/get_val)")
PY

for n in classes classes3 classes4 classes5; do
  java -jar "$SMALI_JAR" assemble -o "$B/out_$n.dex" "$B/smali_$n"
  [[ -s "$B/out_$n.dex" ]] || FAIL "out_$n.dex empty"
done
PASS "4 个 dex 已重组"

STEP "[6/9] Manifest：官方二进制 AXML + 权限/Service（不改 Application）"
rm -rf "$B/stub_src" "$B/stub_dec" "$B/stub.apk" "$B/stub_patched.apk"
# Git Bash 的 unzip 对 'res/*' 通配不生效 → 用 Python 建 stub（manifest+arsc+res）
python3.11 - "$ORIG_APK" "$B/stub.apk" <<'PY'
import sys, zipfile
src, dst = sys.argv[1], sys.argv[2]
zi = zipfile.ZipFile(src)
zo = zipfile.ZipFile(dst, "w", allowZip64=True)
n = 0
for it in zi.infolist():
    if it.filename in ("AndroidManifest.xml", "resources.arsc") or it.filename.startswith("res/"):
        zo.writestr(it, zi.read(it)); n += 1
zi.close(); zo.close()
print("  stub entries", n)
PY
java -jar "$APKTOOL_JAR" d -f -s -o "$B/stub_dec" "$B/stub.apk" >"$B/apktool.log" 2>&1
python3.11 - "$B/stub_dec/AndroidManifest.xml" <<'PY'
import re, sys
from pathlib import Path
p = Path(sys.argv[1]); t = p.read_text(encoding="utf-8")
if "com.ssjj.fnsdk.tool.privacy_policy.FNApplication" not in t:
    raise SystemExit("ERROR: 官方 Application（FNApplication）不在 Manifest")
if "com.starry.magic.StarryApp" in t:
    raise SystemExit("ERROR: 不得替换 Application 为 StarryApp")
if "SignSpoof" in t:
    raise SystemExit("ERROR: manifest 含已删除 SignSpoof")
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
# apktool 2.9.3 会把 FNGID 数字串解码/重编码成带空格字符串；强制字符串且不带空格
def fix_fngid(m):
    tag = m.group(0)
    tag = re.sub(r'(android:value=")[^"]*(")', lambda x: x.group(1) + chr(92) + "1742283263599450" + x.group(2), tag)
    return tag
t2 = re.sub(r'<meta-data[^>]*com\.ssjj\.fnsdk\.FNGID[^>]*>', fix_fngid, t, count=1)
if t2 == t:
    raise SystemExit("ERROR: FNGID meta-data 未找到")
p.write_text(t2, encoding="utf-8")
print("  Manifest: 权限 + MenuService + FNGID 强制字符串（Application 保持 FNApplication）")
PY
java -jar "$APKTOOL_JAR" b -f "$B/stub_dec" -o "$B/stub_patched.apk" >/dev/null 2>&1
python3.11 - "$B/stub_patched.apk" "$B/AndroidManifest.xml" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
open(sys.argv[2], "wb").write(z.read("AndroidManifest.xml"))
print("  manifest bin", len(z.read("AndroidManifest.xml")))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$ORIG_APK" > "$B/tree_orig.txt" 2>/dev/null
"$AAPT2" dump xmltree --file AndroidManifest.xml "$B/stub_patched.apk" > "$B/tree_new.txt" 2>/dev/null || FAIL "aapt2 解析新 manifest 失败"
for k in "com.starry.magic.menu.MenuService" "android.permission.FOREGROUND_SERVICE_SPECIAL_USE" \
         "android.permission.SYSTEM_ALERT_WINDOW" "com.ssjj.fnsdk.tool.privacy_policy.FNApplication" \
         "com.xm4399.zm6.AppActivity"; do
  grep -q "$k" "$B/tree_new.txt" || FAIL "新 manifest 缺 $k"
done
grep -q 'com.ssjj.fnsdk.FNGID' "$B/tree_new.txt" || FAIL "新 manifest 缺 FNGID"
grep -q '"1742283263599450"' "$B/tree_new.txt" || FAIL "FNGID 值被改写"
python3.11 - "$B/tree_orig.txt" "$B/tree_new.txt" <<'PY'
import re, sys
from collections import Counter
from pathlib import Path
o = Counter(re.sub(r"\(line=\d+\)", "", l) for l in Path(sys.argv[1]).read_text(encoding="utf-8", errors="replace").splitlines())
n = Counter(re.sub(r"\(line=\d+\)", "", l) for l in Path(sys.argv[2]).read_text(encoding="utf-8", errors="replace").splitlines())
missing = o - n
if missing:
    for line, c in list(missing.items())[:10]: print("  -%dx %s" % (c, line.strip()))
    raise SystemExit("manifest 丢失官方节点")
print("  manifest ok（官方节点 0 丢失）")
PY
for v in "minSdkVersion(0x0101020c)=16" "targetSdkVersion(0x01010270)=30"; do
  grep -q "$v" "$B/tree_new.txt" || FAIL "manifest $v"
done
if [[ -x "$AAPT2" ]]; then
  "$AAPT2" dump xmltree --file AndroidManifest.xml "$ORIG_APK" 2>/dev/null | grep -oE "@0x[0-9a-f]+" | sort -u > "$B/ref_orig.txt" || true
  "$AAPT2" dump xmltree --file AndroidManifest.xml "$B/stub_patched.apk" 2>/dev/null | grep -oE "@0x[0-9a-f]+" | sort -u > "$B/ref_new.txt" || true
  if [[ -s "$B/ref_orig.txt" && -s "$B/ref_new.txt" ]]; then
    diff -q "$B/ref_orig.txt" "$B/ref_new.txt" >/dev/null || { diff "$B/ref_orig.txt" "$B/ref_new.txt"; FAIL "重建 manifest 资源引用漂移"; }
    PASS "资源引用 $(wc -l < "$B/ref_orig.txt" | tr -d ' ') 项一致"
  fi
fi
PASS "manifest min16/target30 + MenuService + 权限 + FNGID"

STEP "[7/9] 外科 zip merge（未触碰条目逐字节）"
mkdir -p "$B/assets/certs"
if [[ -f "$B/starry_dec/assets/certs/starlight.crt" ]]; then
  cp -f "$B/starry_dec/assets/certs/starlight.crt" "$B/assets/certs/starlight.crt"
else
  FAIL "missing assets/certs/starlight.crt in starry apk"
fi
python3.11 - "$ORIG_APK" "$B" "$B/unsigned.apk" <<'PY'
import hashlib, sys, zipfile
from pathlib import Path
orig, b, dst = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
replace = {
    "AndroidManifest.xml": (b/"AndroidManifest.xml").read_bytes(),
    "classes.dex": (b/"out_classes.dex").read_bytes(),
    "classes3.dex": (b/"out_classes3.dex").read_bytes(),
    "classes4.dex": (b/"out_classes4.dex").read_bytes(),
    "classes5.dex": (b/"out_classes5.dex").read_bytes(),
}
extras = {
    "classes7.dex": (b/"classes7.dex").read_bytes(),
    "lib/arm64-v8a/libstarry_magic.so": (b/"lib/arm64-v8a/libstarry_magic.so").read_bytes(),
    "lib/arm64-v8a/libc++_shared.so": (b/"lib/arm64-v8a/libc++_shared.so").read_bytes(),
    "assets/certs/starlight.crt": (b/"assets/certs/starlight.crt").read_bytes(),
}
zin = zipfile.ZipFile(orig, "r"); names = set(zin.namelist())
for k in replace: assert k in names, k
for k in extras: assert k not in names, k
zout = zipfile.ZipFile(dst, "w", allowZip64=True); n = 0
for it in zin.infolist():
    name = it.filename
    if name.startswith("META-INF/"):
        continue
    if name in replace or name in extras:
        continue
    info = zipfile.ZipInfo(name, it.date_time)
    if name == "resources.arsc":
        info.compress_type = zipfile.ZIP_STORED
    else:
        info.compress_type = it.compress_type
    info.external_attr = it.external_attr; info.create_system = 3
    zout.writestr(info, zin.read(it)); n += 1
for name, data in list(replace.items()) + list(extras.items()):
    info = zipfile.ZipInfo(name); info.compress_type = zipfile.ZIP_STORED if name.endswith(".so") else zipfile.ZIP_DEFLATED
    info.create_system = 3
    zout.writestr(info, data); n += 1
zin.close(); zout.close()
print("  merged entries", n)
PY

STEP "[8/9] zipalign + sign"
"$ZIPALIGN" -f -p 4 "$B/unsigned.apk" "$B/aligned.apk"
apksigner_bat sign --v4-signing-enabled false \
  --ks "$KS" --ks-key-alias "$KS_ALIAS" --ks-pass "pass:$KS_PASS" \
  --key-pass "pass:$KS_PASS" --out "$SIGNED" "$B/aligned.apk"
apksigner_bat verify --print-certs "$SIGNED" 2>&1 | head -6 || true
PASS "signed → $SIGNED"

STEP "[9/9] 产物闭环"
IN_SO_MD5="$(unzip -p "$SIGNED" lib/arm64-v8a/libstarry_magic.so | md5sum | cut -d' ' -f1)"
[[ "$IN_SO_MD5" == "$(md5f "$SO")" ]] || FAIL "包内 so != 构建产物"
unzip -p "$SIGNED" classes7.dex > "$B/ck7.dex"
java -jar "$BAKSMALI_JAR" d -o "$B/ck7" "$B/ck7.dex" >/dev/null
[[ -f "$B/ck7/com/starry/magic/cocos/ZmxyHooks.smali" ]] || FAIL "classes7 缺 ZmxyHooks"
[[ -f "$B/ck7/com/starry/magic/menu/MenuService.smali" ]] || FAIL "classes7 缺 MenuService"
unzip -p "$SIGNED" classes5.dex > "$B/ck5.dex"
for sym in get_ret set_ret get_val set_val; do
  grep -aq "$sym" "$B/ck5.dex" || FAIL "classes5 缺 $sym"
done
grep -aq "ae5cd161e3fdee00fec086bfb2cc38cbeb832a4767212a649265b6c5f0244c42" "$B/out_classes.dex" || FAIL "classes.dex 缺官方 SHA-256 回灌"
grep -aq "c07390da1d165f6d004588f7d3847d77" "$B/out_classes5.dex" || FAIL "classes5 缺官方 MD5 回灌"
grep -aq "c07390da1d165f6d004588f7d3847d77" "$B/out_classes3.dex" || FAIL "classes3 缺官方 MD5 回灌"
"$AAPT2" dump badging "$SIGNED" 2>/dev/null | head -2 || true
python3.11 - "$ORIG_APK" "$SIGNED" <<'PY'
import hashlib, sys, zipfile
a = zipfile.ZipFile(sys.argv[1]); b = zipfile.ZipFile(sys.argv[2])
for n in ["resources.arsc", "lib/arm64-v8a/libcocos2djs.so",
          "assets/assets/main/index.jsc", "assets/project.manifest",
          "classes2.dex", "classes6.dex"]:
    if n not in a.namelist(): continue
    assert hashlib.sha256(a.read(n)).hexdigest() == hashlib.sha256(b.read(n)).hexdigest(), n
assert "classes7.dex" in b.namelist()
print("  untouched sha256 全等；classes7 present")
PY
PASS "so/dex/未触碰条目闭环"
echo
echo "DONE: $SIGNED"
echo "md5=$(md5f "$SIGNED") size=$(stat -c %s "$SIGNED")"
echo "NOTE: 只出包；异签名装机需用户确认后走 install_starry_apk.sh --clean"
