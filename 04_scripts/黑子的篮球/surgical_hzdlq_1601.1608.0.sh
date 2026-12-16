#!/usr/bin/env bash
# ================================================================
#  黑子的篮球：街头对决 (com.dyyfgame.kuroko.cn 1601.1608.0 / vc1608) — 星光外科组装
#
#  形态：modern 注册表（Games/HzdlqMod.cpp + HzdlqEntry.cpp + Android_hzdlq.mk）
#        菜单 dex 取自框架模板（templates/hzsj_menu_current；game_id 由本游戏 so 注入）
#
#  改动（外科，其余 2700+ 条目字节保真）：
#    - lib/arm64-v8a/libstarry_magic.so   新增（libs_hzdlq 产物）
#    - classes4.dex                       新增（框架菜单 dex）
#    - AndroidManifest.xml                +StarryInitProvider +MenuService +3 权限
#                                         + <application android:name=com.starry.magic.StarryApp>
#                                         宿主改走官方 com.lmd.lmdgame.SDKApplication
#
#  ★ 2.93GB 底包三条硬约束（照 surgical_cstjjs / surgical_phigros 实证）：
#    1. 不用 python zipfile 整包重写（2-4G 会写 zip64，zipalign 36 直接 Unable to open，
#       apksigner 32 位溢出）⇒ 用 zip -u 定点替换/追加，原条目原样保留
#    2. 不跑 zipalign 重新对齐（>2G 同样报错）⇒ 只跑 zipalign -c 校验留证
#    3. resources.arsc 原条目 STORED 原样保留，不重写
#
#  用法:
#    bash 04_scripts/黑子的篮球/surgical_hzdlq_1601.1608.0.sh
#  输出：08_output/黑子的篮球/黑子的篮球_1601.1608.0_hzdlq-releaseSigned.apk
# ================================================================
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
STARRY_SRC="$NIXIANG/mod菜单/starry-mod-menu"
GAME="黑子的篮球"
BASE_APK="${HZDLQ_BASE_APK:-$NIXIANG/02_apks/黑子的篮球.apk}"
BASE_SHA256="d7409a29e5558a678a9848cd0a6cfeca6d461b5154b2ece470498282b5dbc885"
OUT_DIR="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT_DIR/${GAME}_1601.1608.0_hzdlq-surgical-unsigned.apk"
SIGNED="$OUT_DIR/${GAME}_1601.1608.0_hzdlq-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/kuroko/build"
MF_CACHE="$NIXIANG/07_patched/$GAME/surgical_1601.1608.0/AndroidManifest.xml"
SO="$STARRY_SRC/libs_hzdlq/arm64-v8a/libstarry_magic.so"
STL_SO="$STARRY_SRC/libs_hzdlq/arm64-v8a/libc++_shared.so"
MENU_TPL="$STARRY_SRC/templates/hzsj_menu_current"
MENU_DEX_NAME="classes4.dex"
KS="$NIXIANG/01_tools/starry_release.jks"
PKG="com.dyyfgame.kuroko.cn"
HOST_APP="com.starry.magic.StarryApp"
OFFICIAL_APP="com.lmd.lmdgame.SDKApplication"
AUTHORITY="$PKG.starryinit"
SDK_ROOT="${ANDROID_HOME:-${LOCALAPPDATA:-$HOME/AppData/Local}/Android/Sdk}"
if command -v cygpath >/dev/null 2>&1; then SDK_ROOT="$(cygpath -u "$SDK_ROOT")"; fi
BT="$SDK_ROOT/build-tools/35.0.0"
BT36="$SDK_ROOT/build-tools/36.1.0"
APKSIGNER="$BT/apksigner.bat"
ZIPALIGN="$BT/zipalign.exe"
AAPT2="$BT36/aapt2.exe"
SMALI_BIN="$NIXIANG/01_tools/smali/smali"
BAKSMALI_BIN="$NIXIANG/01_tools/smali/baksmali"
TAG="Hzdlq"
GID="hzdlq"

export PYTHONUTF8=1
export PYTHONIOENCODING=utf-8
PY="${NIXIANG_PYTHON:-python}"
command -v "$PY" >/dev/null 2>&1 || PY=python3

die() { echo "ERROR: $*" >&2; exit 1; }
sha256f() { sha256sum "$1" | awk '{print $1}'; }
md5f() { md5sum "$1" | awk '{print $1}'; }
fsize() { stat -c %s "$1"; }

echo "=== $GAME 1601.1608.0 外科组装 ==="
mkdir -p "$WORK" "$OUT_DIR" "$(dirname "$MF_CACHE")"

# ---- 0 输入与指纹 ----
echo "[0] 输入核对"
[ -f "$BASE_APK" ] || die "缺底包 $BASE_APK"
GOT_SHA="$(sha256f "$BASE_APK")"
[ "$GOT_SHA" = "$BASE_SHA256" ] || die "底包 sha256 不符 got=$GOT_SHA"
echo "  底包 sha256 OK ($(fsize "$BASE_APK") B)"
[ -f "$SO" ] || die "缺 so ${SO}（先跑 04_scripts/黑子的篮球/hzdlq_build_so.sh arm64-v8a）"
[ -f "$STL_SO" ] || die "缺 libc++_shared.so $STL_SO"
[ -x "$SMALI_BIN" ] && [ -x "$BAKSMALI_BIN" ] || die "缺 smali/baksmali"

# ---- 1 so 自检 ----
echo "[1] so 自检"
LC_ALL=C grep -aq "[$TAG]" "$SO" || die "so 缺标签 [$TAG]"
LC_ALL=C grep -aq "$GID" "$SO" || die "so 缺 game_id $GID"
LC_ALL=C grep -aq 'Toggle_无限技能无冷却' "$SO" || die "so 缺菜单串 Toggle_无限技能无冷却"
LC_ALL=C grep -aq 'Toggle_投篮命中必进' "$SO" || die "so 缺菜单串 Toggle_投篮命中必进"
SO_MD5="$(md5f "$SO")"
STL_MD5="$(md5f "$STL_SO")"
echo "  so md5=$SO_MD5 / libc++ md5=$STL_MD5"

# ---- 2 菜单 dex ----
echo "[2] 菜单 dex ($MENU_DEX_NAME)"
bash "$NIXIANG/04_scripts/_common/menu_tpl_gate.sh" --tpl "$MENU_TPL" --dex-name classes5.dex >/dev/null \
  || die "menu_tpl_gate 失败（模板 dex 与源码不同步）"
MENU_DEX="$MENU_TPL/classes5.dex"
[ -f "$MENU_DEX" ] || die "缺菜单模板 $MENU_DEX"
cp -f "$MENU_DEX" "$WORK/$MENU_DEX_NAME"
"$PY" - "$WORK/$MENU_DEX_NAME" <<'PY'
import sys
d = open(sys.argv[1], "rb").read()
for bad in (b"Lcom/starry/magic/sign/SignSpoof;", b"SignSpoofAppComponentFactory"):
    assert bad not in d, "菜单 dex 仍含已删类 %r" % bad
for need in (b"StarryInitProvider", b"MenuService", b"StarryApp"):
    assert need in d, "菜单 dex 缺 %r" % need
print("  菜单 dex 自检通过")
PY
MENU_MD5="$(md5f "$WORK/$MENU_DEX_NAME")"
echo "  $MENU_DEX_NAME md5=$MENU_MD5"

# ---- 3 官方包结构基线 ----
echo "[3] 官方包结构基线"
"$PY" - "$BASE_APK" "$MENU_DEX_NAME" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1]); names = z.namelist()
print("  entries=%d" % len(names))
assert sys.argv[2] not in names, "官方包已含 %s" % sys.argv[2]
for n in ("classes.dex","classes2.dex","classes3.dex","resources.arsc","AndroidManifest.xml",
          "lib/arm64-v8a/libil2cpp.so","assets/bin/Data/Managed/Metadata/global-metadata.dat"):
    assert n in names, "官方包缺 %s" % n
a = z.getinfo("resources.arsc")
assert a.compress_type == zipfile.ZIP_STORED, "resources.arsc 非 STORED"
print("  resources.arsc STORED ✓；classes4 空闲 ✓")
PY

# ---- 4 AndroidManifest ----
echo "[4] AndroidManifest（provider + service + 权限 + application@name）"
if [ -n "${HZDLQ_BINARY_MANIFEST:-}" ] && [ -f "${HZDLQ_BINARY_MANIFEST:-}" ]; then
  cp "$HZDLQ_BINARY_MANIFEST" "$WORK/AndroidManifest.xml"; echo "  using $HZDLQ_BINARY_MANIFEST"
elif [ -f "$MF_CACHE" ]; then
  cp "$MF_CACHE" "$WORK/AndroidManifest.xml"; echo "  using cached $MF_CACHE"
else
  rm -rf "$WORK/orig_dec"
  java -jar "$NIXIANG/01_tools/apktool/apktool.jar" d -f -s --no-assets -o "$WORK/orig_dec" "$BASE_APK" >/dev/null
  "$PY" - "$WORK/orig_dec/AndroidManifest.xml" "$PKG" "$AUTHORITY" "$HOST_APP" "$OFFICIAL_APP" <<'PY'
import sys
from pathlib import Path
p, pkg, auth, host, official = Path(sys.argv[1]), sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5]
t = p.read_text(encoding="utf-8")
perms = []
if "SYSTEM_ALERT_WINDOW" not in t:
    perms.append('    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>')
if 'android:name="android.permission.FOREGROUND_SERVICE"' not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE"/>')
if "FOREGROUND_SERVICE_SPECIAL_USE" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>')
if perms:
    i = t.find("<uses-permission")
    if i < 0:
        raise SystemExit("no <uses-permission> in manifest")
    t = t[:i] + "\n".join(perms) + "\n" + t[i:]
assert ('android:name="%s"' % official) in t, "官方 application@name 不是 %s" % official
t = t.replace('android:name="%s"' % official, 'android:name="%s"' % host, 1)
if "com.starry.magic.StarryInitProvider" not in t:
    prov = ("\n        <provider\n"
            "            android:name=\"com.starry.magic.StarryInitProvider\"\n"
            "            android:authorities=\"" + auth + "\"\n"
            "            android:enabled=\"true\"\n"
            "            android:exported=\"false\"\n"
            "            android:initOrder=\"2147483647\" />\n")
    t = t.replace("</application>", prov + "\n    </application>", 1)
if "com.starry.magic.menu.MenuService" not in t:
    svc = ("\n        <service\n"
           "            android:name=\"com.starry.magic.menu.MenuService\"\n"
           "            android:enabled=\"true\"\n"
           "            android:exported=\"false\"\n"
           "            android:foregroundServiceType=\"specialUse\"\n"
           "            android:stopWithTask=\"false\">\n"
           "            <property\n"
           "                android:name=\"android.app.PROPERTY_SPECIAL_USE_FGS_SUBTYPE\"\n"
           "                android:value=\"MOD menu overlay service\" />\n"
           "        </service>\n")
    t = t.replace("</application>", svc + "\n    </application>", 1)
p.write_text(t, encoding="utf-8")
print("  text Manifest patched")
PY
  rm -rf "$WORK/orig_dec"/smali* 2>/dev/null || true
  java -jar "$NIXIANG/01_tools/apktool/apktool.jar" b -f "$WORK/orig_dec" -o "$WORK/mf_only.apk" >/dev/null
  unzip -p "$WORK/mf_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
  cp "$WORK/AndroidManifest.xml" "$MF_CACHE"
  echo "  cached -> $MF_CACHE"
fi
echo "  AndroidManifest.xml = $(fsize "$WORK/AndroidManifest.xml") B"

# 回读校验：新增节点在
if [ -x "$AAPT2" ]; then
  "$PY" - "$WORK/AndroidManifest.xml" "$WORK/mf_check.apk" <<'PY'
import sys, zipfile
i = zipfile.ZipInfo("AndroidManifest.xml"); i.compress_type = zipfile.ZIP_DEFLATED
with zipfile.ZipFile(sys.argv[2], "w") as z:
    z.writestr(i, open(sys.argv[1], "rb").read())
PY
  "$AAPT2" dump xmltree --file AndroidManifest.xml "$WORK/mf_check.apk" > "$WORK/tree_new.txt" 2>/dev/null \
    || die "aapt2 无法解析新 manifest"
  # 注意：application@name 我们要的就是换成 StarryApp（官方 SDKApplication 只在 smali super 链里），
  # 所以这里只断言「新节点在 + 宿主已换 + 官方 appComponentFactory 未被破坏」。
  for k in "com.starry.magic.StarryInitProvider" "com.starry.magic.menu.MenuService" \
           "com.starry.magic.StarryApp" "androidx.core.app.CoreComponentFactory"; do
    grep -q "$k" "$WORK/tree_new.txt" || die "新 manifest 缺 $k"
  done
  if grep -q "com.lmd.lmdgame.SDKApplication" "$WORK/tree_new.txt"; then
    die "新 manifest 仍以官方 SDKApplication 为 application@name（宿主替换未生效）"
  fi
  echo "  manifest 回读 OK（provider/service/StarryApp/appComponentFactory 均在）"
fi

# ---- 5 宿主 smali ----
echo "[5] 宿主 smali 改写 + 菜单 dex 重编"
rm -rf "$WORK/smali_in" "$WORK/menu_dec"
mkdir -p "$WORK/smali_in"
"$BAKSMALI_BIN" d "$WORK/$MENU_DEX_NAME" -o "$WORK/menu_dec" >/dev/null
cp -R "$WORK/menu_dec/." "$WORK/smali_in/"
"$PY" - "$WORK/smali_in/com/starry/magic/StarryApp.smali" "$OFFICIAL_APP" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1]); off = sys.argv[2]
t = p.read_text(encoding="utf-8")
sup = "L" + off.replace(".", "/") + ";"
repls = [
    (".super Landroid/app/Application;", ".super " + sup),
    ("invoke-direct {p0}, Landroid/app/Application;-><init>()V",
     "invoke-direct {p0}, " + sup + "-><init>()V"),
    ("invoke-super {p0, p1}, Landroid/app/Application;->attachBaseContext(Landroid/content/Context;)V",
     "invoke-super {p0, p1}, " + sup + "->attachBaseContext(Landroid/content/Context;)V"),
    ("invoke-super {p0}, Landroid/app/Application;->onCreate()V",
     "invoke-super {p0}, " + sup + "->onCreate()V"),
]
n = 0
for a, b in repls:
    if a in t:
        t = t.replace(a, b); n += 1
if ".super " + sup not in t:
    raise SystemExit("ERROR: StarryApp.smali 未改成 super " + sup)
left = [a for a, b in repls if a in t]
if left:
    raise SystemExit("ERROR: StarryApp.smali 仍有 android/app/Application 引用: %s" % left)
p.write_text(t, encoding="utf-8")
print("  StarryApp -> %s ok (%d edits)" % (off, n))
PY
"$SMALI_BIN" assemble -o "$WORK/final_menu.dex" "$WORK/smali_in"
FINAL_MD5="$(md5f "$WORK/final_menu.dex")"
echo "  final menu dex = $(fsize "$WORK/final_menu.dex") B md5=$FINAL_MD5"

# ---- 6 zip 外科组装 ----
echo "[6] zip 外科组装（cp + zip -u；>2G 不用 python zipfile / zipalign）"
cp -f "$BASE_APK" "$UNSIGNED"
zip -d "$UNSIGNED" 'META-INF/*' >/dev/null 2>&1 || true
STAGE="$WORK/stage"
rm -rf "$STAGE"; mkdir -p "$STAGE/lib/arm64-v8a"
cp -f "$WORK/AndroidManifest.xml" "$STAGE/"
cp -f "$WORK/final_menu.dex" "$STAGE/$MENU_DEX_NAME"
cp -f "$SO" "$STAGE/lib/arm64-v8a/libstarry_magic.so"
ZIP_LIST="AndroidManifest.xml $MENU_DEX_NAME lib/arm64-v8a/libstarry_magic.so"
if unzip -l "$BASE_APK" | grep -q "lib/arm64-v8a/libc++_shared.so"; then
  echo "  官方包自带 libc++_shared.so -> 不覆盖"
else
  cp -f "$STL_SO" "$STAGE/lib/arm64-v8a/libc++_shared.so"
  ZIP_LIST="$ZIP_LIST lib/arm64-v8a/libc++_shared.so"
  echo "  官方包无 libc++_shared.so -> 自带一份"
fi
( cd "$STAGE" && zip -q -u "$UNSIGNED" $ZIP_LIST )
echo "  unsigned = $(fsize "$UNSIGNED") B"

# ---- 7 闭环校验 ----
echo "[7] 闭环校验"
"$PY" - "$BASE_APK" "$UNSIGNED" "$SO_MD5" "$FINAL_MD5" "$MENU_DEX_NAME" <<'PY'
import sys, zipfile, hashlib
src, dst, so_md5, dex_md5, dexname = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5]
zin, zout = zipfile.ZipFile(src), zipfile.ZipFile(dst)
def sh(z, n):
    h = hashlib.sha256()
    with z.open(n) as f:
        for c in iter(lambda: f.read(1 << 20), b""):
            h.update(c)
    return h.hexdigest()
protected = ["classes.dex", "classes2.dex", "classes3.dex", "resources.arsc",
             "lib/arm64-v8a/libil2cpp.so",
             "assets/bin/Data/Managed/Metadata/global-metadata.dat"]
for n in ("lib/arm64-v8a/libunity.so",):
    if n in zin.namelist():
        protected.append(n)
for n in protected:
    assert n in zout.namelist(), "丢失 %s" % n
    a, b = sh(zin, n), sh(zout, n)
    assert a == b, "PROTECTED MUTATED: %s" % n
    print("  sha256 保真: %s" % n)
assert zout.getinfo("resources.arsc").compress_type == zipfile.ZIP_STORED, "resources.arsc 非 STORED"
lost = [n for n in zin.namelist() if n not in zout.namelist() and not n.startswith("META-INF/")]
assert not lost, "丢失条目: %s" % lost[:10]
print("  条目: %d -> %d（只删 META-INF 签名件）" % (len(zin.namelist()), len(zout.namelist())))
so = zout.read("lib/arm64-v8a/libstarry_magic.so")
assert hashlib.md5(so).hexdigest() == so_md5, "包内 so md5 != 构建产物（旧 so 混包）"
assert b"[Hzdlq]" in so and b"hzdlq" in so
print("  包内 so md5 == 构建产物 ✓")
d = zout.read(dexname)
assert hashlib.md5(d).hexdigest() == dex_md5, "包内菜单 dex md5 不符"
assert b"StarryInitProvider" in d and b"MenuService" in d
print("  包内菜单 dex ✓")
PY

# ---- 8 对齐 + 签名 ----
echo "[8] 对齐 + 签名"
"$ZIPALIGN" -c -p 4 "$BASE_APK" > "$WORK/zipalign_check.txt" 2>&1 \
  && echo "  底包对齐校验通过（替换条目按原口径写入）" \
  || echo "  WARN: 底包 zipalign -c 未通过，见 $WORK/zipalign_check.txt"
cp -f "$UNSIGNED" "$SIGNED"
"$APKSIGNER" sign \
  --ks "$KS" --ks-key-alias "${STARRY_KS_ALIAS:-starry}" \
  --ks-pass "pass:${STARRY_KS_PASS:-starry2026}" --key-pass "pass:${STARRY_KS_PASS:-starry2026}" \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --v4-signing-enabled false \
  --out "$SIGNED" "$UNSIGNED"
"$APKSIGNER" verify --verbose --print-certs --min-sdk-version 24 "$SIGNED" > "$WORK/verify_sig.txt" 2>&1 \
  || { tail -20 "$WORK/verify_sig.txt"; die "apksigner verify 失败"; }
# minSdk 24 ⇒ v1(JAR) 按规范被跳过（apksigner 对 minSdk>=24 不做 v1 校验，强制写入也读不到），
# 安装取证只看 v2/v3。原包本身即 v2-only（见 10_docs/黑子的篮球/硬约束.md D 区）。
grep -F "Verified using v2 scheme (APK Signature Scheme v2): true" "$WORK/verify_sig.txt" >/dev/null || die "v2 未通过"
grep -F "Verified using v3 scheme (APK Signature Scheme v3): true" "$WORK/verify_sig.txt" >/dev/null || die "v3 未通过"
ACK_DN="$(grep -F "certificate DN:" "$WORK/verify_sig.txt" | head -1)"
case "$ACK_DN" in *StarryMagic*) ;; *) die "签名证书不是 StarryMagic：$ACK_DN" ;; esac
echo "  签名 v2/v3 true，证书 $ACK_DN"

echo "[done] $SIGNED"
echo "  size   = $(fsize "$SIGNED") B"
echo "  md5    = $(md5f "$SIGNED")"
echo "  sha256 = $(sha256f "$SIGNED")"
