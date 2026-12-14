#!/usr/bin/env bash
# ============================================================================
# 消消英雄2 1.2.29 (vc195, com.blina.match2.tt, TapTap) — Windows 复刻出包
#
# 输入（只读）：
#   02_apks/消消英雄2/消消英雄2_1.2.29_taptap_official.apk
#   md5    C180DA3BE320D63FF1E1DE9BC7926878
#   sha256 7C44517263F8847CF9841053160D6260CE90D091EC11FF24209650974FA4F126
#   官方证书 MD5 55d94651f0dc17f082a530f98582d78e（CN=Ranhao Kang）
#
# 产物：
#   08_output/消消英雄2/消消英雄2_1.2.29_starry-releaseSigned.apk
#   签名 CN=StarryMagic（cert MD5 161fca32a36d3df274458682a44cb774）
#
# 改动面：
#   1) classes.dex 两处静态改包（TapTap 改包法，现行口径）：
#      - TapSignKit.getSign(Context)String -> 官方证书 MD5 常量
#      - ClientLoginUtils.isClientLogin(Activity,Actions)Z -> false（强制 Web 登录）
#   2) 新增 classes3.dex（星光框架）
#   3) 新增 lib/arm64-v8a/{libstarry_magic.so,libc++_shared.so}
#   4) 新增 assets/certs/starlight.crt
#   5) AndroidManifest：保留官方 cn.fly.FlyApplication，仅加
#      StarryInitProvider + MenuService + 3 条权限
#   官方 classes2.dex / resources.arsc / 全部官方 so / global-metadata.dat 字节不变。
#
# 构建纪律：
#   - 私有 Android_xxh2.mk（零接触公共 Android.mk）
#   - 全部中间物在 13_scratch/xxh2_129（纯 ASCII、工作区内）
#   - 不改 Main.cpp / MainModern.cpp / GameConfig.h / 公共 Android.mk
#
# 用法：
#   bash 04_scripts/消消英雄2/xxh2_build_1.2.29_win.sh
#   STARRY_LUA_DUMP_TRACE=1 bash 04_scripts/消消英雄2/xxh2_build_1.2.29_win.sh
#     （诊断 so：MATCH2_LUA_DUMP_TRACE=1，产物名带 _diag）
# ============================================================================
set -euo pipefail

NIXIANG="${NIXIANG:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)}"
case "$NIXIANG" in
  [A-Za-z]:*) NIXIANG="$(cygpath -u "$NIXIANG")" ;;
esac
NIXIANG="$(cd "$NIXIANG" && pwd -P)"
GAME="消消英雄2"
VERSION="1.2.29"
VC="195"
PKG="com.blina.match2.tt"
ORIG_APK="${XXH2_BASE_APK:-$NIXIANG/02_apks/$GAME/${GAME}_1.2.29_taptap_official.apk}"
ORIG_MD5="c180da3be320d63ff1e1de9bc7926878"
ORIG_SHA256="7c44517263f8847cf9841053160d6260ce90d091ec11ff24209650974fa4f126"
OFFICIAL_CERT_MD5="55d94651f0dc17f082a530f98582d78e"
OUT="$NIXIANG/08_output/$GAME"
WORK="$NIXIANG/13_scratch/xxh2_129"
STARRY_SRC="$NIXIANG/mod菜单/starry-mod-menu"
NDK="${ANDROID_NDK_HOME:-${LOCALAPPDATA:-$HOME/AppData/Local}/Android/Sdk/ndk/27.0.12077973}"
SDK="${ANDROID_HOME:-${LOCALAPPDATA:-$HOME/AppData/Local}/Android/Sdk}"
BT="${BT:-$SDK/build-tools/35.0.0}"
KS="${STARRY_KS:-$NIXIANG/01_tools/starry_release.jks}"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
PY="${PYTHON:-python}"
DIAG="${STARRY_LUA_DUMP_TRACE:-0}"

if [[ "$DIAG" == "1" ]]; then
  SUFFIX="_diag"
  EXTRA_CFLAGS="-DMATCH2_LUA_DUMP_TRACE=1"
else
  SUFFIX=""
  EXTRA_CFLAGS=""
fi
UNSIGNED="$WORK/xxh2_${VERSION}${SUFFIX}_unsigned.apk"
ALIGNED="$WORK/xxh2_${VERSION}${SUFFIX}_aligned.apk"
SIGNED="$OUT/${GAME}_${VERSION}${SUFFIX}_starry-releaseSigned.apk"

md5q() { md5sum "$1" | awk '{print $1}'; }
shaq() { sha256sum "$1" | awk '{print $1}'; }
winpath() { cygpath -w "$1"; }

# 递归清理只允许固定 ASCII 工作目录
case "$WORK" in
  "$NIXIANG"/13_scratch/xxh2_129) ;;
  *) echo "ERROR: 非法 WORK=$WORK" >&2; exit 1 ;;
esac

echo "=== 消消英雄2 ${VERSION}/vc${VC} 星光复刻（Windows） ==="

# ---------------------------------------------------------------- 0/9 输入
echo "[0/9] 输入核对"
[[ -f "$ORIG_APK" ]] || { echo "ERROR: 缺底包 $ORIG_APK" >&2; exit 1; }
[[ -f "$KS" ]] || { echo "ERROR: 缺 keystore $KS" >&2; exit 1; }
[[ -d "$NDK" ]] || { echo "ERROR: 缺 NDK $NDK" >&2; exit 1; }
[[ -f "$BT/zipalign.exe" && -f "$BT/lib/apksigner.jar" ]] \
  || { echo "ERROR: 缺 build-tools 35.0.0（${BT}）" >&2; exit 1; }
GOT_MD5="$(md5q "$ORIG_APK")"
GOT_SHA="$(shaq "$ORIG_APK")"
[[ "$GOT_MD5" == "$ORIG_MD5" ]] || { echo "ERROR: 底包 md5 不符 got=$GOT_MD5" >&2; exit 1; }
[[ "$GOT_SHA" == "$ORIG_SHA256" ]] || { echo "ERROR: 底包 sha256 不符 got=$GOT_SHA" >&2; exit 1; }
CERT_MD5="$(java -jar "$BT/lib/apksigner.jar" verify --print-certs "$ORIG_APK" 2>/dev/null \
  | awk -F': ' '/MD5 digest/ {print $2}' | tr -d ' ' || true)"
[[ "$CERT_MD5" == "$OFFICIAL_CERT_MD5" ]] \
  || { echo "ERROR: 官方证书 MD5 不符 got=$CERT_MD5 want=$OFFICIAL_CERT_MD5" >&2; exit 1; }
echo "  ok md5=$GOT_MD5 cert_md5=$CERT_MD5"

rm -rf "$WORK"
mkdir -p "$WORK" "$OUT"

# ---------------------------------------------------------------- 1/9 源码
echo "[1/9] 复制源码到 ASCII 工作目录"
mkdir -p "$WORK/starry"
tar -C "$STARRY_SRC" \
  --exclude='./.gradle' --exclude='./app/build' --exclude='./build' \
  --exclude='./auth-server/.venv' --exclude='./auth-server/data' --exclude='./.idea' \
  --exclude='./obj_*' --exclude='./libs_*' \
  -cf - . | tar -C "$WORK/starry" -xf -
[[ -f "$WORK/starry/app/src/main/jni/Android_xxh2.mk" ]] \
  || { echo "ERROR: 缺私有 Android_xxh2.mk" >&2; exit 1; }
mv -f "$WORK/starry/local.properties" "$WORK/starry/local.properties.mac" 2>/dev/null || true

# ---------------------------------------------------------------- 2/9 so
echo "[2/9] ndk-build（STARRY_GAME_MATCH2，私有 mk）"
cat > "$WORK/build_so.bat" <<EOF
@echo off
cd /d "$(winpath "$WORK/starry/app/src/main/jni")"
"$(winpath "$NDK/ndk-build.cmd")" NDK_PROJECT_PATH=../.. APP_BUILD_SCRIPT=./Android_xxh2.mk NDK_APPLICATION_MK=./Application.mk NDK_OUT=$(winpath "$WORK/obj_xxh2") NDK_LIBS_OUT=$(winpath "$WORK/libs_xxh2") APP_ABI=arm64-v8a APP_CFLAGS="$EXTRA_CFLAGS" -j8
EOF
cmd.exe //c "$(winpath "$WORK/build_so.bat")" >/dev/null
SO="$WORK/libs_xxh2/arm64-v8a/libstarry_magic.so"
[[ -f "$SO" ]] || { echo "ERROR: ndk-build 未产出 so" >&2; exit 1; }
grep -aq '\[Match2\]' "$SO" || { echo "ERROR: so 缺 [Match2]" >&2; exit 1; }
grep -aq 'xxyx2' "$SO" || { echo "ERROR: so 缺 xxyx2" >&2; exit 1; }
if grep -aq '__starry_ac_ok' "$SO"; then echo "ERROR: so 仍含 __starry_ac_ok" >&2; exit 1; fi
for t in Neon Dzqs Cstjjs Gjc2 Whrhx Sc33 Wggls Pcr Hzsj Zxr Cwjh Shhj Fsald; do
  if grep -aq "\[$t\]" "$SO" 2>/dev/null; then echo "ERROR: so 含其它游戏标签 [$t]" >&2; exit 1; fi
done
echo "  so=$(stat -c '%s' "$SO") B md5=$(md5q "$SO")"

# ---------------------------------------------------------------- 3/9 菜单 dex
echo "[3/9] gradle assembleRelease → classes3.dex"
cp -f "$SO" "$WORK/starry/app/src/main/jniLibs/arm64-v8a/libstarry_magic.so"
cat > "$WORK/build_dex.bat" <<EOF
@echo off
cd /d "$(winpath "$WORK/starry")"
set ANDROID_HOME=$(winpath "$SDK")
set ANDROID_SDK_ROOT=$(winpath "$SDK")
set "JAVA_HOME=$(winpath "${JAVA_HOME:-C:/Program Files/Microsoft/jdk-17.0.20.101-hotspot}")"
call gradlew.bat assembleRelease --console=plain --offline
EOF
cmd.exe //c "$(winpath "$WORK/build_dex.bat")" >/dev/null
STARRY_APK="$WORK/starry/app/build/outputs/apk/release/app-release.apk"
[[ -f "$STARRY_APK" ]] || { echo "ERROR: 缺 starry APK" >&2; exit 1; }
"$PY" - "$STARRY_APK" "$WORK/classes3.dex" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
open(sys.argv[2], "wb").write(z.read("classes.dex"))
PY
[[ -s "$WORK/classes3.dex" ]] || { echo "ERROR: classes3.dex 为空" >&2; exit 1; }
echo "  classes3.dex=$(stat -c '%s' "$WORK/classes3.dex") B"

# ---------------------------------------------------------------- 4/9 游戏 dex 改包
echo "[4/9] classes.dex 两处 TapTap 静态改包"
"$PY" - "$ORIG_APK" "$WORK/classes.dex" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
open(sys.argv[2], "wb").write(z.read("classes.dex"))
PY
java -Xmx4g -jar "$NIXIANG/01_tools/smali/baksmali-fat.jar" d "$WORK/classes.dex" -o "$WORK/smali" >/dev/null
"$PY" - "$WORK/smali" <<'PY'
from pathlib import Path
import re, sys
root = Path(sys.argv[1])
p = root / "com/taptap/sdk/kit/internal/utils/TapSignKit.smali"
t = p.read_text(encoding="utf-8")
pat = re.compile(r"(\.method public final getSign\(Landroid/content/Context;\)Ljava/lang/String;\n).*?(\.end method)", re.S)
body = '    .registers 2\n\n    const-string v0, "55d94651f0dc17f082a530f98582d78e"\n\n    return-object v0\n'
t2, n = pat.subn(lambda m: m.group(1) + body + m.group(2), t)
assert n == 1, ("TapSignKit", n)
p.write_text(t2, encoding="utf-8")
p = root / "com/taptap/sdk/login/impl/utils/ClientLoginUtils.smali"
t = p.read_text(encoding="utf-8")
pat = re.compile(r"(\.method public final isClientLogin\(Landroid/app/Activity;Lcom/taptap/sdk/login/impl/data/model/Actions;\)Z\n).*?(\.end method)", re.S)
body = '    .registers 3\n\n    const/4 v0, 0x0\n\n    return v0\n'
t2, n = pat.subn(lambda m: m.group(1) + body + m.group(2), t)
assert n == 1, ("ClientLoginUtils", n)
p.write_text(t2, encoding="utf-8")
print("  patched TapSignKit + ClientLoginUtils")
PY
java -Xmx4g -jar "$NIXIANG/01_tools/smali/smali-fat.jar" assemble -a 24 "$WORK/smali" -o "$WORK/classes_patched.dex" >/dev/null
"$PY" - "$WORK/classes_patched.dex" <<'PY'
import sys
b = open(sys.argv[1], "rb").read()
assert b[:8] in (b"dex\n037\x00", b"dex\n035\x00"), b[:8]
assert b"55d94651f0dc17f082a530f98582d78e" in b
print("  classes.dex patched", len(b), "B")
PY

# ---------------------------------------------------------------- 5/9 Manifest
echo "[5/9] Manifest（保留 cn.fly.FlyApplication）"
java -Xmx4g -jar "$NIXIANG/01_tools/apktool/apktool.jar" d -f -s --no-assets -o "$WORK/orig_dec" "$ORIG_APK" >/dev/null
"$PY" - "$WORK/orig_dec/AndroidManifest.xml" "$PKG" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
perms = []
if "android.permission.SYSTEM_ALERT_WINDOW" not in t:
    perms.append('    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>')
if "FOREGROUND_SERVICE_SPECIAL_USE" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>')
if 'android.permission.FOREGROUND_SERVICE"' not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE"/>')
if perms:
    i = t.find("<uses-permission")
    assert i >= 0
    t = t[:i] + "\n".join(perms) + "\n" + t[i:]
if "com.starry.magic.StarryInitProvider" not in t:
    prov = f'''
        <provider
            android:name="com.starry.magic.StarryInitProvider"
            android:authorities="{pkg}.starryinit"
            android:enabled="true"
            android:exported="false"
            android:initOrder="100" />
'''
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
assert "cn.fly.FlyApplication" in t
print("  manifest patched")
PY
java -Xmx4g -jar "$NIXIANG/01_tools/apktool/apktool.jar" b -f "$WORK/orig_dec" -o "$WORK/mf_only.apk" >/dev/null
"$PY" - "$WORK/mf_only.apk" "$WORK/AndroidManifest.xml" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
open(sys.argv[2], "wb").write(z.read("AndroidManifest.xml"))
PY
"$BT/aapt2.exe" dump xmltree "$ORIG_APK" --file AndroidManifest.xml > "$WORK/tree_orig.txt"
"$BT/aapt2.exe" dump xmltree "$WORK/mf_only.apk" --file AndroidManifest.xml > "$WORK/tree_new.txt"
"$PY" - "$WORK/tree_orig.txt" "$WORK/tree_new.txt" <<'PY'
import re, sys
o = re.sub(r"\(line=\d+\)", "", open(sys.argv[1], errors="replace").read())
n = re.sub(r"\(line=\d+\)", "", open(sys.argv[2], errors="replace").read())
nl = set(n.splitlines())
missing = [x for x in o.splitlines() if x not in nl]
assert not missing, missing[:5]
for s in ("cn.fly.FlyApplication", "com.starry.magic.StarryInitProvider",
          "com.starry.magic.menu.MenuService", "SYSTEM_ALERT_WINDOW",
          "FOREGROUND_SERVICE_SPECIAL_USE"):
    assert s in n, s
print("  aapt2 核对通过：官方节点 0 丢失")
PY

# ---------------------------------------------------------------- 6/9 组装
echo "[6/9] 外科 zip 组装"
"$PY" - "$ORIG_APK" "$WORK" "$UNSIGNED" "$NDK/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so" <<'PY'
import sys, zipfile, hashlib
from pathlib import Path
src, work, dst = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
mf = (work / "AndroidManifest.xml").read_bytes()
c1 = (work / "classes_patched.dex").read_bytes()
c3 = (work / "classes3.dex").read_bytes()
so = (work / "libs_xxh2/arm64-v8a/libstarry_magic.so").read_bytes()
cxx = Path(sys.argv[4]).read_bytes()
crt = (work / "starry/app/src/main/assets/certs/starlight.crt").read_bytes()
extras = {
    "classes3.dex": c3,
    "lib/arm64-v8a/libstarry_magic.so": so,
    "lib/arm64-v8a/libc++_shared.so": cxx,
    "assets/certs/starlight.crt": crt,
}
untouched = ["classes2.dex", "resources.arsc", "lib/arm64-v8a/libil2cpp.so",
             "lib/arm64-v8a/libunity.so", "lib/arm64-v8a/libmain.so",
             "lib/arm64-v8a/libxlua.so", "lib/arm64-v8a/libtapsdkcore.so",
             "lib/arm64-v8a/libthemis.so", "lib/arm64-v8a/libBugly_Native.so",
             "lib/arm64-v8a/libCtaApiLib.so", "lib/arm64-v8a/libfntvcrash.so",
             "assets/bin/Data/Managed/Metadata/global-metadata.dat"]
zin = zipfile.ZipFile(src, "r")
names = set(zin.namelist())
for n in untouched:
    assert n in names, n
for n in extras:
    assert n not in names, n
def is_sig(name):
    if name == "META-INF/MANIFEST.MF":
        return True
    if not name.startswith("META-INF/"):
        return False
    return name.upper().endswith((".SF", ".RSA", ".DSA", ".EC"))
kept_meta = [n for n in names if n.startswith("META-INF/") and not is_sig(n)]
zout = zipfile.ZipFile(dst, "w")
for item in zin.infolist():
    name = item.filename
    if is_sig(name) or name in extras:
        continue
    data = c1 if name == "classes.dex" else (mf if name == "AndroidManifest.xml" else zin.read(item))
    info = zipfile.ZipInfo(name, item.date_time)
    info.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else (
        zipfile.ZIP_DEFLATED if name in ("AndroidManifest.xml", "classes.dex") else item.compress_type)
    info.external_attr = item.external_attr
    info.create_system = 3
    zout.writestr(info, data)
for name, data in sorted(extras.items()):
    info = zipfile.ZipInfo(name)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.create_system = 3
    zout.writestr(info, data)
zin.close(); zout.close()
zin2 = zipfile.ZipFile(src); zout2 = zipfile.ZipFile(dst)
for name in untouched:
    assert hashlib.sha256(zin2.read(name)).digest() == hashlib.sha256(zout2.read(name)).digest(), name
out_names = set(zout2.namelist())
for name in kept_meta:
    assert name in out_names, name
assert "classes3.dex" in out_names
assert not any(x.upper().endswith((".SF", ".RSA", ".DSA", ".EC")) for x in out_names)
print("  assembled", len(out_names), "entries")
zin2.close(); zout2.close()
PY

# ---------------------------------------------------------------- 7/9 对齐签名
echo "[7/9] zipalign + apksigner"
"$BT/zipalign.exe" -f -p 4 "$UNSIGNED" "$ALIGNED"
java -jar "$BT/lib/apksigner.jar" sign \
  --ks "$KS" --ks-key-alias "$KS_ALIAS" \
  --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" \
  --out "$SIGNED" "$ALIGNED"

# ---------------------------------------------------------------- 8/9 复核
echo "[8/9] 产物复核"
java -jar "$BT/lib/apksigner.jar" verify --print-certs "$SIGNED" 2>&1 | sed -n '1,6p'
"$PY" - "$SIGNED" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
n = set(z.namelist())
for x in ("classes.dex", "classes2.dex", "classes3.dex",
          "lib/arm64-v8a/libstarry_magic.so", "lib/arm64-v8a/libc++_shared.so",
          "assets/certs/starlight.crt"):
    assert x in n, x
assert b"55d94651f0dc17f082a530f98582d78e" in z.read("classes.dex")
print("  structure ok:", len(n), "entries")
PY
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$SIGNED" --game "$GAME" \
  --expect-vc "$VC" --expect-vn "$VERSION" 2>&1 | tail -8

# ---------------------------------------------------------------- 9/9 输出
echo "[9/9] 完成"
echo "APK    : $SIGNED"
echo "SIZE   : $(stat -c '%s' "$SIGNED") B"
echo "MD5    : $(md5q "$SIGNED")"
echo "SHA256 : $(shaq "$SIGNED")"
echo "NOTE   : 官方包与星光包异签；替换装机需先卸载官方包（见 04_scripts/消消英雄2/xxh2_install_1.2.29_win.sh）"
