#!/usr/bin/env bash
# 山海幻境 4.5 TapTap — 外科组装（新框架形态）
#   · 入口：StarryInitProvider（ContentProvider，不改宿主 Application）
#   · 改包法：TapSignKit.getSign 回灌官方签名 MD5；ClientLoginUtils/ClientLoginHandler 强制网页登录；RSSDK.getMD5 回灌
#   · 战斗面：包内预构建 SHHJ legacy so（[Shhj] splice），AppActivity 注入 get_ret/set_ret 桥接
#   · dex 落位：classes.dex(patch) / classes2.dex(patch RSSDK) / classes3.dex(官方原样) / classes4.dex(星光)
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SCRIPT_DIR/../.." && pwd)}"
STARRY_SRC="$NIXIANG/mod菜单/starry-mod-menu"
VERSION="${SHHJ_VERSION:-4.5}"
ORIG_APK="${SHHJ_ORIG_APK:-$NIXIANG/02_apks/山海幻境/山海幻境_4.5_official_from_device.apk}"
PREBUILT_SO="${SHHJ_PREBUILT_SO:-$NIXIANG/07_patched/山海幻境/build_4.5/libstarry_magic.so}"
OUT="$NIXIANG/08_output/山海幻境"
SMALI_BIN="$NIXIANG/01_tools/smali/smali"
BAKSMALI_BIN="$NIXIANG/01_tools/smali/baksmali"
NDK="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/27.0.12077973}"
NDK_CXX="$NDK/toolchains/llvm/prebuilt/darwin-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
KS="$NIXIANG/01_tools/starry_release.jks"
PKG="com.chx.shhj"
SIGNED="$OUT/山海幻境_${VERSION}_starry-releaseSigned.apk"
ALIAS_APK="$OUT/山海幻境_${VERSION}_starry.apk"
MF_CACHE="$NIXIANG/07_patched/山海幻境/surgical_${VERSION}/AndroidManifest.xml"
ORIG_MD5="86d1959875555021642fcf3b0d9c161d"

export JAVA_HOME="${JAVA_HOME:-$(/usr/libexec/java_home -v 17 2>/dev/null || true)}"
export PATH="${JAVA_HOME:+$JAVA_HOME/bin:}$PATH"

BT=""
for v in 36.0.0 35.0.0 34.0.0; do
  if [[ -x "$HOME/Library/Android/sdk/build-tools/$v/zipalign" ]]; then BT="$HOME/Library/Android/sdk/build-tools/$v"; break; fi
done
[[ -n "$BT" ]] || { echo "ERROR: build-tools 未找到"; exit 1; }

[[ -f "$ORIG_APK" ]] || { echo "ERROR: missing $ORIG_APK"; exit 1; }
[[ -f "$PREBUILT_SO" ]] || { echo "ERROR: missing $PREBUILT_SO"; exit 1; }
[[ -x "$SMALI_BIN" ]] || { echo "ERROR: missing $SMALI_BIN"; exit 1; }
[[ -x "$BAKSMALI_BIN" ]] || { echo "ERROR: missing $BAKSMALI_BIN"; exit 1; }

echo "[0/7] 底包/so 预检"
python3 - "$ORIG_APK" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1]); n = z.namelist()
assert "classes.dex" in n and "classes2.dex" in n and "classes3.dex" in n, "dex 布局变化"
assert "classes4.dex" not in n, "底包已含 classes4.dex，dex 落位需重算"
print("  official: entries=%d classes=3 (classes4 free)" % len(n))
PY
grep -a -q '\[Shhj\]' "$PREBUILT_SO" || { echo "ERROR: so 缺 [Shhj]"; exit 1; }
grep -a -q 'shhj' "$PREBUILT_SO" || { echo "ERROR: so 缺 shhj"; exit 1; }
if grep -a -Eq '\[Gyws\]|\[Dwct\]|\[Zmxy\]|\[Zxr\]' "$PREBUILT_SO"; then echo "ERROR: so 混入其他游戏标签"; exit 1; fi
echo "  so ok: $(md5 -q "$PREBUILT_SO")"

LOCK_DIR="/tmp/shhj_surgical45.lockdir"
mkdir "$LOCK_DIR" 2>/dev/null || { echo "ERROR: lock held"; exit 1; }
WORK="$(mktemp -d /tmp/shhj_surgical45.XXXXXX)"
trap 'rm -rf "$WORK"; rm -rf "$LOCK_DIR"' EXIT
mkdir -p "$OUT" "$WORK" "$(dirname "$MF_CACHE")"

echo "[1/7] gradle assembleRelease（HEAD 菜单源码 → dex）"
rsync -a --delete --exclude '.gradle/' --exclude 'app/build/' --exclude 'build/' \
  --exclude 'auth-server/.venv/' --exclude 'auth-server/data/' --exclude '.idea/' \
  "$STARRY_SRC/" "$WORK/starry/"
mkdir -p "$WORK/starry/app/src/main/jniLibs/arm64-v8a"
cp -f "$PREBUILT_SO" "$WORK/starry/app/src/main/jniLibs/arm64-v8a/libstarry_magic.so"
(cd "$WORK/starry" && ./gradlew assembleRelease --console=plain -q)
STARRY_APK="$WORK/starry/app/build/outputs/apk/release/app-release.apk"
[[ -f "$STARRY_APK" ]] || { echo "ERROR: missing starry apk"; exit 1; }

echo "[2/7] 收集 com/starry smali → classes4.dex"
apktool d -f -o "$WORK/starry_dec" "$STARRY_APK" >/dev/null
SMALI_ROOT="$WORK/smali_in"; mkdir -p "$SMALI_ROOT"
shopt -s nullglob
for d in "$WORK/starry_dec"/smali "$WORK/starry_dec"/smali_classes*; do
  [[ -d "$d/com/starry" ]] || continue
  rsync -a "$d/com/starry" "$SMALI_ROOT/com/"
done
shopt -u nullglob
[[ -f "$SMALI_ROOT/com/starry/magic/StarryInitProvider.smali" ]] || { echo "ERROR: StarryInitProvider.smali missing"; exit 1; }
"$SMALI_BIN" assemble -o "$WORK/classes4.dex" "$SMALI_ROOT"
ls -la "$WORK/classes4.dex"

echo "[3/7] patch classes.dex（TapSign / 强制网登 / AppActivity 桥接）"
unzip -p "$ORIG_APK" classes.dex > "$WORK/classes_orig.dex"
"$BAKSMALI_BIN" d -o "$WORK/c1smali" "$WORK/classes_orig.dex"
python3.11 - "$WORK/c1smali" "$ORIG_MD5" <<'PY'
from pathlib import Path
import re, sys
root = Path(sys.argv[1]); md5 = sys.argv[2]

tap = root / "com/taptap/sdk/kit/internal/utils/TapSignKit.smali"
if not tap.is_file(): raise SystemExit("missing " + str(tap))
TAP_GETSIGN = """.method public final getSign(Landroid/content/Context;)Ljava/lang/String;
    .locals 1
    .param p1    # Landroid/content/Context;
        .annotation build Lorg/jetbrains/annotations/NotNull;
        .end annotation
    .end param

    # starry_sign_bypass
    const-string v0, "MD5VALUE"

    return-object v0
.end method""".replace("MD5VALUE", md5)
ts = tap.read_text(encoding="utf-8")
ts2, n = re.subn(r"\.method public final getSign\(Landroid/content/Context;\)Ljava/lang/String;[\s\S]*?\.end method", TAP_GETSIGN, ts, count=1)
if n != 1: raise SystemExit("TapSignKit.getSign patch failed")
tap.write_text(ts2, encoding="utf-8"); print("  TapSignKit.getSign -> " + md5)

clu = root / "com/taptap/sdk/login/internal/util/ClientLoginUtils.smali"
if not clu.is_file(): raise SystemExit("missing " + str(clu))
s = clu.read_text(encoding="utf-8")
if "force WebLogin" not in s:
    new_icl = """.method public final isClientLogin(Landroid/app/Activity;)Z
    .locals 1

    # starry: force WebLogin
    const/4 v0, 0x0

    return v0
.end method"""
    s2, n = re.subn(r"\.method public final isClientLogin\(Landroid/app/Activity;\)Z[\s\S]*?\.end method", new_icl, s, count=1)
    if n != 1: raise SystemExit("ClientLoginUtils.isClientLogin patch failed")
    clu.write_text(s2, encoding="utf-8"); print("  ClientLoginUtils.isClientLogin -> false")

ch = root / "com/taptap/sdk/login/internal/handlers/client/ClientLoginHandler.smali"
if ch.is_file():
    s = ch.read_text(encoding="utf-8")
    if "force WebLogin" not in s:
        new_ch = """.method public canHandle(Landroid/app/Activity;Lcom/taptap/sdk/login/internal/bean/LoginRequest;)Z
    .locals 1

    # starry: force WebLogin
    const/4 v0, 0x0

    return v0
.end method"""
        s2, n = re.subn(r"\.method public canHandle\(Landroid/app/Activity;Lcom/taptap/sdk/login/internal/bean/LoginRequest;\)Z[\s\S]*?\.end method", new_ch, s, count=1)
        if n == 1:
            ch.write_text(s2, encoding="utf-8"); print("  ClientLoginHandler.canHandle -> false")
        else:
            print("  WARN: ClientLoginHandler.canHandle pattern miss")

act = root / "com/chx/shhj/AppActivity.smali"
if not act.is_file(): raise SystemExit("missing " + str(act))
s = act.read_text(encoding="utf-8")
if "MenuService;->notifyHostResumed" not in s:
    s2, n = re.subn(r"(\.method protected onResume\(\)V[\s\S]*?)(    return-void\n\.end method)",
        r"\1    invoke-static {p0}, Lcom/starry/magic/menu/MenuService;->notifyHostResumed(Landroid/app/Activity;)V\n\n\2", s, count=1)
    if n != 1: raise SystemExit("AppActivity.onResume patch failed")
    s = s2; print("  onResume -> notifyHostResumed")
if "MenuService;->notifyHostLeaving" not in s:
    s2, n = re.subn(r"(\.method protected onPause\(\)V[\s\S]*?)(    return-void\n\.end method)",
        r"\1    invoke-static {}, Lcom/starry/magic/menu/MenuService;->notifyHostLeaving()V\n\n\2", s, count=1)
    if n != 1: raise SystemExit("AppActivity.onPause patch failed")
    s = s2; print("  onPause -> notifyHostLeaving")
if "onUserLeaveHint" not in s:
    leave = """
.method protected onUserLeaveHint()V
    .locals 0

    invoke-super {p0}, Lorg/cocos2dx/lib/Cocos2dxActivity;->onUserLeaveHint()V

    invoke-static {}, Lcom/starry/magic/menu/MenuService;->notifyHostLeaving()V

    return-void
.end method

"""
    marker = ".method protected onPause()V"
    if marker not in s: raise SystemExit("onPause marker missing")
    s = s.replace(marker, leave + marker, 1); print("  +onUserLeaveHint")
if "ShhjHooks;->getRet" not in s:
    s += """
.method public static get_ret(I)Z
    .locals 1
    .param p0, "index"    # I

    invoke-static {p0}, Lcom/starry/magic/cocos/ShhjHooks;->getRet(I)Z

    move-result v0

    return v0
.end method

.method public static set_ret(IZ)V
    .locals 0
    .param p0, "index"    # I
    .param p1, "on"    # Z

    invoke-static {p0, p1}, Lcom/starry/magic/cocos/ShhjHooks;->setRet(IZ)V

    return-void
.end method
"""
    print("  +get_ret/set_ret -> ShhjHooks")
act.write_text(s, encoding="utf-8")
PY
"$SMALI_BIN" assemble -o "$WORK/classes.dex" "$WORK/c1smali"
ls -la "$WORK/classes.dex"

echo "[4/7] patch classes2.dex（RSSDK.getMD5 回灌官方签名）"
unzip -p "$ORIG_APK" classes2.dex > "$WORK/classes2_orig.dex"
"$BAKSMALI_BIN" d -o "$WORK/c2smali" "$WORK/classes2_orig.dex"
python3.11 - "$WORK/c2smali" "$ORIG_MD5" <<'PY'
from pathlib import Path
import re, sys
root = Path(sys.argv[1]); md5 = sys.argv[2]
rssdk = root / "org/cocos2dx/javascript/service/RSSDK.smali"
if not rssdk.is_file(): raise SystemExit("missing " + str(rssdk))
method = """.method public static getMD5()Ljava/lang/String;
    .registers 1

    # starry_package_sign_spoof
    const-string v0, "MD5VALUE"

    return-object v0
.end method""".replace("MD5VALUE", md5)
text = rssdk.read_text(encoding="utf-8")
patched, count = re.subn(r"\.method public static getMD5\(\)Ljava/lang/String;[\s\S]*?\.end method", method, text, count=1)
if count != 1: raise SystemExit("RSSDK.getMD5 patch failed")
rssdk.write_text(patched, encoding="utf-8"); print("  RSSDK.getMD5 -> " + md5)
PY
"$SMALI_BIN" assemble -o "$WORK/classes2.dex" "$WORK/c2smali"
ls -la "$WORK/classes2.dex"

echo "[5/7] binary AndroidManifest（Provider 入口 + MenuService + 权限）"
assert_binary_axml() {
  local f="$1" src="$2" head
  head="$(head -c 4 "$f" | od -An -tx1 | tr -d ' \n')"
  if [[ "$head" != "03000800" ]]; then echo "ERROR: $src 不是二进制 AXML（头=${head}）: $f" >&2; exit 1; fi
}
if [[ -n "${SHHJ_BINARY_MANIFEST:-}" && -f "${SHHJ_BINARY_MANIFEST}" ]]; then
  assert_binary_axml "$SHHJ_BINARY_MANIFEST" "SHHJ_BINARY_MANIFEST"
  cp "$SHHJ_BINARY_MANIFEST" "$WORK/AndroidManifest.xml"
elif [[ -f "$MF_CACHE" ]]; then
  assert_binary_axml "$MF_CACHE" "MF_CACHE"
  cp "$MF_CACHE" "$WORK/AndroidManifest.xml"; echo "  using cached $MF_CACHE"
else
  apktool d -f -s -o "$WORK/orig_dec" "$ORIG_APK" >/dev/null
  python3.11 - "$WORK/orig_dec/AndroidManifest.xml" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1]); t = p.read_text(encoding="utf-8")
perms = []
if "SYSTEM_ALERT_WINDOW" not in t:
    perms.append('    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>')
if 'name="android.permission.FOREGROUND_SERVICE"' not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE"/>')
if "FOREGROUND_SERVICE_SPECIAL_USE" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>')
if perms:
    i = t.find("<uses-permission")
    if i < 0: raise SystemExit("no uses-permission anchor")
    t = t[:i] + "\n".join(perms) + "\n" + t[i:]
if 'android:name="com.chx.shhj.GameApplication"' not in t:
    raise SystemExit("host application name changed")
if "com.starry.magic.StarryInitProvider" not in t:
    provider = '''        <provider
            android:name="com.starry.magic.StarryInitProvider"
            android:authorities="com.chx.shhj.starryinit"
            android:exported="false"/>
'''
    j = t.find(">", t.find("<application"))
    if j < 0: raise SystemExit("application tag broken")
    t = t[:j+1] + "\n" + provider + t[j+1:]
    print("  +StarryInitProvider")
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
    print("  +MenuService")
p.write_text(t, encoding="utf-8")
PY
  rm -rf "$WORK/orig_dec"/smali* 2>/dev/null || true
  apktool b -f "$WORK/orig_dec" -o "$WORK/mf_only.apk" >/dev/null
  unzip -p "$WORK/mf_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
  assert_binary_axml "$WORK/AndroidManifest.xml" "generated"
  cp "$WORK/AndroidManifest.xml" "$MF_CACHE"; echo "  cached -> $MF_CACHE"
fi
ls -la "$WORK/AndroidManifest.xml"

echo "[6/7] zip surgical merge"
mkdir -p "$WORK/lib/arm64-v8a"
cp -f "$STARRY_SRC/app/src/libs/arm64-v8a/libstarry_magic.so" /dev/null 2>/dev/null || true
cp -f "$(dirname "$PREBUILT_SO")/libstarry_magic.so" "$WORK/lib/arm64-v8a/libstarry_magic.so"
[[ -f "$NDK_CXX" ]] && cp "$NDK_CXX" "$WORK/lib/arm64-v8a/libc++_shared.so"
python3.11 - "$ORIG_APK" "$WORK" "$WORK/unsigned.apk" <<'PY'
import sys, zipfile, hashlib
from pathlib import Path
src, work, dst = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
mf = (work / "AndroidManifest.xml").read_bytes()
c1 = (work / "classes.dex").read_bytes()
c2 = (work / "classes2.dex").read_bytes()
c4 = (work / "classes4.dex").read_bytes()
extras = {}
for p in (work / "lib").rglob("*"):
    if p.is_file():
        extras["lib/" + str(p.relative_to(work / "lib")).replace("\\", "/")] = p.read_bytes()
assert "lib/arm64-v8a/libstarry_magic.so" in extras
replace = {"AndroidManifest.xml": mf, "classes.dex": c1, "classes2.dex": c2}
zin = zipfile.ZipFile(src, "r"); zout = zipfile.ZipFile(dst, "w"); n = 0
for item in zin.infolist():
    name = item.filename
    if name.startswith("META-INF/") and (name.endswith(".SF") or name.endswith(".RSA")
            or name.endswith(".DSA") or name.endswith(".EC") or name == "META-INF/MANIFEST.MF"):
        continue
    if name in extras or name == "classes4.dex": continue
    data = replace[name] if name in replace else zin.read(item)
    info = zipfile.ZipInfo(name, item.date_time)
    if name == "resources.arsc": info.compress_type = zipfile.ZIP_STORED
    elif name == "AndroidManifest.xml": info.compress_type = zipfile.ZIP_DEFLATED
    else: info.compress_type = item.compress_type
    info.external_attr = item.external_attr; info.create_system = 3
    zout.writestr(info, data); n += 1
for name, data in [("classes4.dex", c4)] + sorted(extras.items()):
    info = zipfile.ZipInfo(name); info.compress_type = zipfile.ZIP_DEFLATED; info.create_system = 3
    zout.writestr(info, data); n += 1
zin.close(); zout.close()
zin2 = zipfile.ZipFile(src, "r"); zout2 = zipfile.ZipFile(dst, "r")
keep = [x for x in zin2.namelist() if x not in replace and not (x.startswith("META-INF/") and
        (x.endswith(".SF") or x.endswith(".RSA") or x.endswith(".DSA") or x.endswith(".EC") or x == "META-INF/MANIFEST.MF"))]
changed = [x for x in keep if hashlib.sha256(zin2.read(x)).hexdigest() != hashlib.sha256(zout2.read(x)).hexdigest()]
if changed: raise SystemExit("官方条目被改动: " + str(changed[:5]))
assert "classes4.dex" in zout2.namelist()
assert "lib/arm64-v8a/libstarry_magic.so" in zout2.namelist()
assert hashlib.sha256(zin2.read("classes3.dex")).hexdigest() == hashlib.sha256(zout2.read("classes3.dex")).hexdigest()
print("  merged ok; entries=%d preserved=%d" % (n, len(keep)))
zin2.close(); zout2.close()
PY

echo "[7/7] zipalign + sign + verify"
"$BT/zipalign" -f -p 4 "$WORK/unsigned.apk" "$WORK/aligned.apk"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"; KS_PASS="${STARRY_KS_PASS:-starry2026}"
mkdir -p "$OUT"
"$BT/apksigner" sign --ks "$KS" --ks-key-alias "$KS_ALIAS" \
  --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" --out "$SIGNED" "$WORK/aligned.apk"
"$BT/apksigner" verify --print-certs "$SIGNED" | head -6
cp -f "$SIGNED" "$ALIAS_APK"
ls -lh "$SIGNED"
echo "  md5=$(md5 -q "$SIGNED")"
echo "  sha256=$(shasum -a 256 "$SIGNED" | awk '{print $1}')"

if [[ "${STARRY_INSTALL:-0}" == "1" ]]; then
  SER="${SERIAL:-f9a116a2}"
  REMOTE="/data/local/tmp/shhj_surgical45.apk"
  adb -s "$SER" push "$SIGNED" "$REMOTE"
  adb -s "$SER" shell am force-stop "$PKG" 2>/dev/null || true
  if adb -s "$SER" shell "su -c 'pm install -r -d --user 0 \"$REMOTE\"'" 2>/dev/null; then
    echo "[install] cover ok"
  else
    if [[ "${STARRY_ALLOW_UNINSTALL:-0}" == "1" ]]; then
      adb -s "$SER" shell "pm uninstall $PKG" 2>/dev/null || true
      adb -s "$SER" install -r "$SIGNED"
    else
      echo "ERROR: 跨签，需卸载官方包。确认后设 STARRY_ALLOW_UNINSTALL=1"; exit 2
    fi
  fi
  adb -s "$SER" shell "rm -f $REMOTE" 2>/dev/null || true
fi
echo "DONE: $SIGNED"
