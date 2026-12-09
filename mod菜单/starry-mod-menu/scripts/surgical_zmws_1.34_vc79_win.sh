#!/usr/bin/env bash
# script-policy: {"purpose": "造梦无双 1.34 vc79（4399 渠道，雷电 pull）外科组装：classes2/3 注入 + 4399/FN 签名静态回灌（classes/4/5）+ 新增 classes26（星光）+ 私有 mk 重编 so + 最小 Manifest，产出 releaseSigned APK", "inputs": "02_apks/造梦无双/造梦无双_1.34_4399_official_vc79.apk、mod菜单/starry-mod-menu（源码）、01_tools/starry_release.jks", "outputs": "08_output/造梦无双/造梦无双_1.34_vc79_4399_surgical-releaseSigned.apk", "boundary": "只做 zip 外科组装；禁止 apktool b 整包、禁止改 Main.cpp/MainModern.cpp/GameConfig.h/公共 Android.mk、禁止复活 SignSpoof、禁止注入 bin/mt killer、脚本内不卸载不安装", "prior_art": "mod菜单/starry-mod-menu/scripts/surgical_zmws_1.34.sh（mac vc77）；surgical_dzqs_1.1.768_win.sh（Windows 平台适配蓝本）", "evidence": "10_docs/造梦无双/版本适配_1.34_vc79_20261209.md"}
# 造梦无双 1.34 / vc79 / 4399 渠道（雷电模拟器 pull）— Windows / Git Bash 版
#
# 与 vc77（TapTap）的差异（2026-12-09 静态分析）：
#   1) 官方 dex = classes.dex … classes25.dex（26 个）；FN4399HzApplication 在 classes2.dex，
#      AppActivity 在 classes3.dex（vc77 都在 classes5.dex）⇒ 补丁落点改为 c2/c3。
#   2) starry dex 顺延为 classes26.dex。
#   3) attachBaseContext super = Lcom/ssjj/fnsdk/core/FNSDKLIbApplication;（vc77 是 android/app/Application）。
#   4) 框架已删除 SignSpoof：改为静态回灌 4399/FN 的签名读取函数（官方证书值）：
#        classes.dex  cn.m4399.operate.support.AppInfo.d()            -> SHA-256(cert DER)
#        classes4.dex com.ssjj.fnsdk.core.util.ApkUtil.getSignMd5Str  -> MD5(cert DER)
#        classes5.dex com.ssjj.fnsdk.core.SsjjFNUtility.getApkSign    -> MD5(cert DER)
#   5) ZmwsHooks 需在 app/proguard-rules.pro 全名 keep（R8 会改名成 com.starry.magic.o.O0）。
#
# 用法：
#   bash scripts/surgical_zmws_1.34_vc79_win.sh
#   本脚本只出包，不装机；装机走 04_scripts/_common/install_starry_apk.sh --clean（需用户确认卸载）。
set -euo pipefail

if [[ "${STARRY_INSTALL:-0}" != "0" ]]; then
  echo "ERROR: 本脚本只出包不装机（异签名卸载需用户当轮确认）" >&2
  exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
STARRY_SRC="$(cd "$SCRIPT_DIR/.." && pwd)"
source "$STARRY_SRC/../../04_scripts/_common/env.sh"
NIXIANG="$NIXIANG_ROOT"

GAME="造梦无双"
VER="1.34"
VC="79"
PKG="com.xm4399.zmws.m4399"
ORIG_APK="$NIXIANG/02_apks/$GAME/${GAME}_1.34_4399_official_vc79.apk"
ORIG_MD5="4edd18dc7a2763f9153312b10940b21a"
CERT_SHA256="373d0e052bd45ac008018dd2421391344e328415b3218ae5d698bc5b83943572"
CERT_MD5="754bac8c43815441196926bb56f38518"

OUT="$NIXIANG/08_output/$GAME"
SIGNED="$OUT/${GAME}_${VER}_vc79_4399_surgical-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/zmws_vc79_build"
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
[[ -x "$NDK_BUILD" || -f "$NDK/ndk-build.cmd" ]] || FAIL "missing ndk-build"
[[ -f "$NDK_CXX" ]] || FAIL "missing libc++_shared.so"
PASS "底包 md5、工具链、NDK、keystore"

mkdir -p "$OUT" "$B" "$WORK"
LOCK_DIR="$WORK/.lock"
mkdir "$LOCK_DIR" 2>/dev/null || FAIL "lock $LOCK_DIR held"
echo $$ >"$LOCK_DIR/pid"
trap 'rm -rf "$LOCK_DIR"' EXIT

STEP "[1/9] 复制 starry 源到纯 ASCII 路径（Windows cmd 不能处理中文路径）"
if [[ "${ZMWS_REBUILD_STARRY:-0}" == "1" || ! -f "$STARRY_WORK/build.gradle" ]]; then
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

STEP "[2/9] 重编 so（Android_zmws.mk，SHELL=cmd）"
SO="$STARRY_WORK/libs_zmws/arm64-v8a/libstarry_magic.so"
( cd "$STARRY_WORK/app/src/main/jni" && "$NDK_BUILD" -C . \
    NDK_PROJECT_PATH=../.. APP_BUILD_SCRIPT=./Android_zmws.mk \
    NDK_APPLICATION_MK=./Application.mk \
    NDK_OUT="$STARRY_WORK/obj_zmws" NDK_LIBS_OUT="$STARRY_WORK/libs_zmws" \
    SHELL=cmd -j8 ) >"$B/ndk.log" 2>&1 || { tail -30 "$B/ndk.log"; FAIL "ndk-build"; }
[[ -f "$SO" ]] || FAIL "no $SO"
for s in starry_zmws_uls starry_zmws_inv "Toggle_无限技能"; do
  LC_ALL=C grep -aq "$s" "$SO" || FAIL "so 缺 $s"
done
mkdir -p "$B/lib/arm64-v8a"
cp -f "$SO" "$B/lib/arm64-v8a/libstarry_magic.so"
cp -f "$NDK_CXX" "$B/lib/arm64-v8a/libc++_shared.so"
PASS "so md5=$(md5f "$SO")"

STEP "[3/9] gradle assembleRelease（ASCII 路径 + ANDROID_HOME，无 local.properties）"
rm -f "$STARRY_WORK/local.properties"
( cd "$STARRY_WORK" && ./gradlew assembleRelease --console=plain --offline ) \
  >"$B/gradle.log" 2>&1 || { tail -40 "$B/gradle.log"; FAIL "gradle"; }
STARRY_APK="$STARRY_WORK/app/build/outputs/apk/release/app-release.apk"
[[ -f "$STARRY_APK" ]] || FAIL "missing starry apk"
PASS "starry apk $(stat -c %s "$STARRY_APK") B"

STEP "[4/9] 解 starry → classes26.dex"
rm -rf "$B/starry_dec" "$B/starry_smali"
java -jar "$APKTOOL_JAR" d -f -o "$B/starry_dec" "$STARRY_APK" >/dev/null
mkdir -p "$B/starry_smali/com"
cp -a "$B/starry_dec/smali/com/starry" "$B/starry_smali/com/"
[[ -f "$B/starry_smali/com/starry/magic/cocos/ZmwsHooks.smali" ]] || FAIL "R8 未 keep ZmwsHooks"
java -jar "$SMALI_JAR" assemble -o "$B/classes26.dex" "$B/starry_smali"
[[ -s "$B/classes26.dex" ]] || FAIL "classes26 empty"
PASS "classes26.dex $(stat -c %s "$B/classes26.dex") B"

STEP "[5/9] baksmali 原包 classes/2/3/4/5 + 注入/签名回灌"
for n in classes classes2 classes3 classes4 classes5; do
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
patch(b/"smali_classes4/com/ssjj/fnsdk/core/util/ApkUtil.smali",
      "method public static getSignMd5Str(Landroid/content/Context;)Ljava/lang/String;",
      '.method public static getSignMd5Str(Landroid/content/Context;)Ljava/lang/String;\n    .registers 1\n\n    const-string v0, "%s"\n\n    return-object v0\n.end method' % md5)
patch(b/"smali_classes5/com/ssjj/fnsdk/core/SsjjFNUtility.smali",
      "method public static getApkSign(Landroid/content/Context;)Ljava/lang/String;",
      '.method public static getApkSign(Landroid/content/Context;)Ljava/lang/String;\n    .registers 1\n\n    const-string v0, "%s"\n\n    return-object v0\n.end method' % md5)

app = b/"smali_classes2/com/ssjj/fnsdk/platform/FN4399HzApplication.smali"
t = app.read_text(encoding="utf-8")
needle = "    invoke-super {p0, p1}, Lcom/ssjj/fnsdk/core/FNSDKLIbApplication;->attachBaseContext(Landroid/content/Context;)V\n"
if needle not in t:
    raise SystemExit("attachBaseContext super missing")
if "starry_magic" not in t:
    t = t.replace(needle, needle + '\n    const-string v0, "starry_magic"\n\n    invoke-static {v0}, Ljava/lang/System;->loadLibrary(Ljava/lang/String;)V\n', 1)
    app.write_text(t, encoding="utf-8"); print("  patched Application")

act = b/"smali_classes3/com/xm4399/zmws/AppActivity.smali"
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
if "ZmwsHooks;->getRet" not in s:
    s += '\n.method public static get_ret(I)Z\n    .locals 1\n    .param p0, "index"    # I\n\n    invoke-static {p0}, Lcom/starry/magic/cocos/ZmwsHooks;->getRet(I)Z\n\n    move-result v0\n\n    return v0\n.end method\n\n.method public static set_ret(IZ)V\n    .locals 0\n    .param p0, "index"    # I\n    .param p1, "on"    # Z\n\n    invoke-static {p0, p1}, Lcom/starry/magic/cocos/ZmwsHooks;->setRet(IZ)V\n\n    return-void\n.end method\n'
act.write_text(s, encoding="utf-8"); print("  patched AppActivity")
PY

for n in classes classes2 classes3 classes4 classes5; do
  java -jar "$SMALI_JAR" assemble -o "$B/out_$n.dex" "$B/smali_$n"
  [[ -s "$B/out_$n.dex" ]] || FAIL "out_$n.dex empty"
done
PASS "5 个 dex 已重组"

STEP "[6/9] Manifest：官方二进制 AXML + 权限/Service（不改 Application/Factory）"
rm -rf "$B/orig_dec"
java -jar "$APKTOOL_JAR" d -f -s --no-assets -o "$B/orig_dec" "$ORIG_APK" >"$B/apktool.log" 2>&1
python3.11 - "$B/orig_dec/AndroidManifest.xml" <<'PY'
import sys, re
from pathlib import Path
p = Path(sys.argv[1]); t = p.read_text(encoding="utf-8")
if "SignSpoof" in t: raise SystemExit("manifest 含已删除 SignSpoof")
perms = []
if "SYSTEM_ALERT_WINDOW" not in t:
    perms.append('    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>')
if 'name="android.permission.FOREGROUND_SERVICE"' not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE"/>')
if "FOREGROUND_SERVICE_SPECIAL_USE" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>')
if perms:
    i = t.find("<uses-permission")
    t = t[:i] + "\n".join(perms) + "\n" + t[i:]
if "com.starry.magic.menu.MenuService" not in t:
    svc = '\n        <service\n            android:name="com.starry.magic.menu.MenuService"\n            android:enabled="true"\n            android:exported="false"\n            android:foregroundServiceType="specialUse"\n            android:stopWithTask="false">\n            <property\n                android:name="android.app.PROPERTY_SPECIAL_USE_FGS_SUBTYPE"\n                android:value="MOD menu overlay" />\n        </service>\n'
    t = t.replace("</application>", svc + "\n    </application>", 1)
# apktool 2.9.3 会把 FNGID 数字串解码成 "\ 123" 并重新编码为带空格字符串；强制字符串且不带空格
t = re.sub(r'(android:name="com\.ssjj\.fnsdk\.FNGID"[^>]*android:value=")[^"]*(")',
           lambda m: m.group(1) + chr(92) + "1576745448215600" + m.group(2), t)
p.write_text(t, encoding="utf-8")
print("  manifest text patched")
PY
java -jar "$APKTOOL_JAR" b -f "$B/orig_dec" -o "$B/mf_only.apk" >/dev/null 2>&1
python3.11 - "$B/mf_only.apk" "$B/AndroidManifest.bin" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
open(sys.argv[2], "wb").write(z.read("AndroidManifest.xml"))
print("  manifest bin", len(z.read("AndroidManifest.xml")))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$ORIG_APK" > "$B/tree_orig.txt"
"$AAPT2" dump xmltree --file AndroidManifest.xml "$B/mf_only.apk" > "$B/tree_new.txt" 2>/dev/null || FAIL "aapt2 解析新 manifest 失败"
for k in "com.starry.magic.menu.MenuService" "android.permission.FOREGROUND_SERVICE_SPECIAL_USE" \
         "android.permission.SYSTEM_ALERT_WINDOW" "com.ssjj.fnsdk.platform.FN4399HzApplication" \
         "com.xm4399.zmws.AppActivity" "android.support.v4.app.CoreComponentFactory"; do
  grep -q "$k" "$B/tree_new.txt" || FAIL "新 manifest 缺 $k"
done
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
PASS "manifest min16/target30 + MenuService + 权限"

STEP "[7/9] 外科 zip merge（保留业务 META-INF、去旧签名、未触碰条目逐字节）"
python3.11 - "$ORIG_APK" "$B" "$B/unsigned.apk" <<'PY'
import hashlib, sys, zipfile
from pathlib import Path
orig, b, dst = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
replace = {
    "AndroidManifest.xml": (b/"AndroidManifest.bin").read_bytes(),
    "classes.dex": (b/"out_classes.dex").read_bytes(),
    "classes2.dex": (b/"out_classes2.dex").read_bytes(),
    "classes3.dex": (b/"out_classes3.dex").read_bytes(),
    "classes4.dex": (b/"out_classes4.dex").read_bytes(),
    "classes5.dex": (b/"out_classes5.dex").read_bytes(),
}
extras = {
    "classes26.dex": (b/"classes26.dex").read_bytes(),
    "lib/arm64-v8a/libstarry_magic.so": (b/"lib/arm64-v8a/libstarry_magic.so").read_bytes(),
    "lib/arm64-v8a/libc++_shared.so": (b/"lib/arm64-v8a/libc++_shared.so").read_bytes(),
    "assets/certs/starlight.crt": (b/"starry_dec/assets/certs/starlight.crt").read_bytes(),
}
zin = zipfile.ZipFile(orig, "r"); names = set(zin.namelist())
assert "classes26.dex" not in names
for k in replace: assert k in names, k
for k in extras: assert k not in names, k
zout = zipfile.ZipFile(dst, "w", allowZip64=True); n = 0
for it in zin.infolist():
    name = it.filename; base = name.rsplit("/", 1)[-1]
    if name.startswith("META-INF/") and (base.upper().endswith((".RSA", ".SF", ".DSA", ".EC")) or base.upper() == "MANIFEST.MF"):
        continue
    if name in replace or name in extras: continue
    info = zipfile.ZipInfo(name, it.date_time)
    info.compress_type = it.compress_type; info.external_attr = it.external_attr; info.create_system = 3
    zout.writestr(info, zin.read(it)); n += 1
for name, data in list(replace.items()) + list(extras.items()):
    info = zipfile.ZipInfo(name); info.compress_type = zipfile.ZIP_DEFLATED; info.create_system = 3
    zout.writestr(info, data); n += 1
zin.close(); zout.close()
print("  merged entries", n)
PY

STEP "[8/9] zipalign + sign"
"$ZIPALIGN" -f -p 4 "$B/unsigned.apk" "$B/aligned.apk"
apksigner_bat sign --ks "$KS" --ks-key-alias "$KS_ALIAS" --ks-pass "pass:$KS_PASS" \
  --key-pass "pass:$KS_PASS" --out "$SIGNED" "$B/aligned.apk"
apksigner_bat verify --print-certs "$SIGNED" 2>&1 | head -6 || true
PASS "signed → $SIGNED"

STEP "[9/9] 产物闭环"
IN_SO_MD5="$(unzip -p "$SIGNED" lib/arm64-v8a/libstarry_magic.so | md5sum | cut -d' ' -f1)"
[[ "$IN_SO_MD5" == "$(md5f "$SO")" ]] || FAIL "包内 so != 构建产物"
unzip -p "$SIGNED" classes26.dex > "$B/ck26.dex"
java -jar "$BAKSMALI_JAR" d -o "$B/ck26" "$B/ck26.dex" >/dev/null
[[ -f "$B/ck26/com/starry/magic/cocos/ZmwsHooks.smali" ]] || FAIL "classes26 缺 ZmwsHooks"
[[ -f "$B/ck26/com/starry/magic/menu/MenuService.smali" ]] || FAIL "classes26 缺 MenuService"
python3.11 - "$ORIG_APK" "$SIGNED" <<'PY'
import hashlib, sys, zipfile
a = zipfile.ZipFile(sys.argv[1]); b = zipfile.ZipFile(sys.argv[2])
for n in ["resources.arsc", "lib/arm64-v8a/libcocos2djs.so",
          "assets/assets/main/index.jsc", "assets/project.manifest"] + ["classes%d.dex" % i for i in range(6, 26)]:
    if n not in a.namelist(): continue
    assert hashlib.sha256(a.read(n)).hexdigest() == hashlib.sha256(b.read(n)).hexdigest(), n
assert "classes26.dex" in b.namelist()
print("  untouched sha256 全等；classes26 present")
PY
PASS "so/dex/未触碰条目闭环"
echo
echo "DONE: $SIGNED"
echo "md5=$(md5f "$SIGNED") size=$(stat -c %s "$SIGNED")"
echo "NOTE: 只出包；异签名装机需用户确认后走 install_starry_apk.sh --clean"
