#!/usr/bin/env bash
# ================================================================
#  二重螺旋 1.8.223.1（com.hero.dna.gf，TapTap 渠道）— 外科 zip 组装
#
#  输入：09_test/二重陀螺/orig_taptap/base.apk（sha256 9c88c230…）
#        mod菜单/starry-mod-menu/libs_ezlx/arm64-v8a/libstarry_magic.so
#        mod菜单/starry-mod-menu/app/build/outputs/apk/release/app-release.apk（R8 menu dex）
#  产物：08_output/二重陀螺/二重螺旋_1.8.223.1_starry-releaseSigned.apk
#
#  组装内容（单轨静态改包，不用 SignSpoof / killer / SPI）：
#    1) 新增 classes12.dex（星光框架 Java 类；底包 classes.dex..classes11.dex）
#    2) 替换 classes.dex   ← Utils.getAppSignMd5 回灌官方 MD5
#    3) 替换 classes6.dex  ← TapSignKit.getSign 回灌 + ClientLoginUtils.isClientLogin=false
#    4) 替换 AndroidManifest.xml ← 追加 StarryInitProvider / MenuService / 权限
#    5) 新增 lib/arm64-v8a/libstarry_magic.so
#    6) 去掉旧签名块（EM.SF/EM.RSA/MANIFEST.MF），apksigner 重新签 v2/v3
#
#  边界：不做 apktool 整包重建；不 install/uninstall；不写 jniLibs；不改公共 mk/Main*.cpp/GameConfig.h。
# ================================================================
set -euo pipefail

export PYTHONUTF8=1
export JAVA_HOME="${JAVA_HOME:-C:/Program Files/Microsoft/jdk-17.0.20.101-hotspot}"
export PATH="$JAVA_HOME/bin:$PATH"

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SELF_DIR/../.." && pwd)}"
GAME_DIR="二重陀螺"
ORIG="$NIXIANG/09_test/$GAME_DIR/orig_taptap/base.apk"
STAGE="$NIXIANG/13_scratch/ezlx_stage"
OUT_DIR="$NIXIANG/08_output/$GAME_DIR"
SO="$NIXIANG/mod菜单/starry-mod-menu/libs_ezlx/arm64-v8a/libstarry_magic.so"
MENU_APK="$NIXIANG/mod菜单/starry-mod-menu/app/build/outputs/apk/release/app-release.apk"
KS="$NIXIANG/01_tools/starry_release.jks"
BT="$NIXIANG/01_tools/android-sdk/build-tools/35.0.0"
SMALI="$NIXIANG/01_tools/smali/smali-fat.jar"
BAKSMALI="$NIXIANG/01_tools/smali/baksmali-fat.jar"
JAVA="${JAVA_HOME:-C:/Program Files/Microsoft/jdk-17.0.20.101-hotspot}/bin/java"
EXPECT_SHA="9c88c2304a35618e6b3a910fd15d806e0ec4125eca7716cf0cd668968ca733cf"
EXPECT_SIZE=1996928053
TAG="二重螺旋_1.8.223.1_starry"
if [ "${EZLX_LATE:-0}" = "1" ]; then TAG="${TAG}-late"; fi
if [ "${EZLX_NO_PROVIDER:-0}" = "1" ]; then TAG="${TAG}-noprov"; fi
UNSIGNED="$OUT_DIR/${TAG}-unsigned.apk"
ALIGNED="$OUT_DIR/${TAG}-aligned.apk"
SIGNED="$OUT_DIR/${TAG}-releaseSigned.apk"

say() { printf '%s\n' "$*"; }
die() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

[ -f "$ORIG" ] || die "缺底包 $ORIG"
[ -f "$SO" ] || die "缺 so ${SO}（先跑 04_scripts/Ezlx/ezlx_build_so.sh）"
[ -f "$MENU_APK" ] || die "缺菜单 APK ${MENU_APK}（先 gradlew assembleRelease）"
[ -x "$BT/zipalign.exe" ] && [ -f "$BT/apksigner.bat" ] || die "缺 build-tools 35.0.0"

say "[0/8] 底包身份核对"
ACT_SIZE="$(stat -c %s "$ORIG")"
ACT_SHA="$(sha256sum "$ORIG" | awk '{print $1}')"
[ "$ACT_SIZE" = "$EXPECT_SIZE" ] || die "底包 size 不符: $ACT_SIZE"
[ "$ACT_SHA" = "$EXPECT_SHA" ] || die "底包 sha256 不符: $ACT_SHA"
say "      ok size=$ACT_SIZE sha256=${ACT_SHA:0:16}…"

mkdir -p "$STAGE" "$OUT_DIR"
cd "$STAGE"

say "[1/8] AndroidManifest.xml 补丁"
python3 - "$ORIG" "$STAGE/AndroidManifest.xml.orig" <<'PY'
import sys, zipfile
apk, out = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(apk) as z, open(out, "wb") as f:
    f.write(z.read("AndroidManifest.xml"))
print("      extracted", out)
PY
if [ "${EZLX_NO_PROVIDER:-0}" = "1" ]; then
  cp "$STAGE/AndroidManifest.xml.orig" "$STAGE/AndroidManifest.xml"
  say "      对照模式：使用原版 Manifest（不挂 Provider）"
else
  if [ "${EZLX_LATE:-0}" = "1" ]; then
    say "      延迟模式：挂 LateInitProvider（20s 后加载 so），不早期 load"
  fi
  python3 "$NIXIANG/04_scripts/Ezlx/patch_ezlx_manifest.py" \
    "$STAGE/AndroidManifest.xml.orig" "$STAGE/AndroidManifest.xml"
  say "      manifest patched"
fi

say "[2/8] classes.dex / classes6.dex 反编译与静态补丁"
if [ ! -d "$STAGE/smali0" ]; then
  mkdir -p "$STAGE/smali0" "$STAGE/smali6"
  python3 - "$ORIG" "$STAGE" <<'PY'
import sys, zipfile
apk, stage = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(apk) as z:
    for name, out in (("classes.dex", stage+"/classes.orig.dex"),
                      ("classes6.dex", stage+"/classes6.orig.dex")):
        open(out, "wb").write(z.read(name))
        print("      extracted", name, "->", out)
PY
  "$JAVA" -jar "$BAKSMALI" d classes.orig.dex -o smali0 >/dev/null
  "$JAVA" -jar "$BAKSMALI" d classes6.orig.dex -o smali6 >/dev/null
fi
python3 "$NIXIANG/04_scripts/Ezlx/patch_ezlx_smali.py" "$STAGE/smali0" "$STAGE/smali6"
"$JAVA" -jar "$SMALI" a smali0 -o classes.patched.dex >/dev/null
"$JAVA" -jar "$SMALI" a smali6 -o classes6.patched.dex >/dev/null
python3 - "$STAGE/classes.patched.dex" "$STAGE/classes6.patched.dex" <<'PY'
import struct, sys
for p in sys.argv[1:]:
    b = open(p, "rb").read()
    mid = struct.unpack_from("<I", b, 0x58)[0]
    assert mid < 65536, (p, mid)
    assert b.count(b"9575b8d8c360daafdeb48bf3ffc3222b") >= 1, p
    print("      dex ok", p, "method_ids", mid)
PY

say "[3/8] 菜单 dex（R8 release）"
python3 - "$MENU_APK" "$STAGE/classes12.dex" <<'PY'
import sys, zipfile
apk, out = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(apk) as z:
    d = z.read("classes.dex")
open(out, "wb").write(d)
need = [b"com/starry/magic/StarryInitProvider", b"com/starry/magic/boot/LateInitProvider",
        b"com/starry/magic/menu/MenuService", b"com/starry/magic/bridge/ModBridge"]
for n in need:
    assert n in d, n
assert b"Lcom/starry/magic/sign/SignSpoof;" not in d, "menu dex contains deleted SignSpoof"
print("      menu dex ok", len(d), "B")
PY

say "[4/8] so 校验"
python3 - "$SO" <<'PY'
import sys
b = open(sys.argv[1], "rb").read()
for s in [b"[Ezlx]", b"Slider_\xe4\xbc\xa4\xe5\xae\xb3\xe5\x80\x8d\xe7\x8e\x87:1:100:1",
          b"Slider_\xe7\xa7\xbb\xe9\x80\x9f\xe5\x80\x8d\xe7\x8e\x87:1:5:1",
          b"Toggle_\xe6\x97\xa0\xe6\x95\x8c", b"libUE4.so", b"ezlx"]:
    assert s in b, s
print("      so ok", len(b), "B")
PY

say "[5/8] zip 外科组装（流式，不改未替换项）"
rm -f "$UNSIGNED"
python3 - "$ORIG" "$UNSIGNED" "$STAGE" <<'PY'
import os, shutil, sys, zipfile
src, out, stage = sys.argv[1], sys.argv[2], sys.argv[3]
repl = {
    "AndroidManifest.xml": stage + "/AndroidManifest.xml",
    "classes.dex": stage + "/classes.patched.dex",
    "classes6.dex": stage + "/classes6.patched.dex",
}
adds = {
    "classes12.dex": stage + "/classes12.dex",
    "lib/arm64-v8a/libstarry_magic.so":
        os.path.join(os.path.dirname(os.path.dirname(stage)), "mod菜单", "starry-mod-menu",
                     "libs_ezlx", "arm64-v8a", "libstarry_magic.so"),
}
drop = {"META-INF/EM.SF", "META-INF/EM.RSA", "META-INF/MANIFEST.MF"}
with zipfile.ZipFile(src) as zin, zipfile.ZipFile(out, "w", allowZip64=True) as zout:
    for info in zin.infolist():
        name = info.filename
        if name in drop:
            continue
        if name in repl:
            data = open(repl[name], "rb").read()
            zi = zipfile.ZipInfo(name, info.date_time)
            zi.compress_type = zipfile.ZIP_DEFLATED
            zout.writestr(zi, data)
            print("  replace", name, len(data))
            continue
        zi = zipfile.ZipInfo(name, info.date_time)
        zi.compress_type = info.compress_type
        zi.external_attr = info.external_attr
        with zin.open(info) as s, zout.open(zi, "w") as d:
            shutil.copyfileobj(s, d, 1024 * 1024)
    for name, path in adds.items():
        data = open(path, "rb").read()
        zi = zipfile.ZipInfo(name)
        zi.compress_type = zipfile.ZIP_DEFLATED
        zout.writestr(zi, data)
        print("  add", name, len(data))
print("  done", out)
PY

say "[6/8] zipalign"
rm -f "$ALIGNED"
"$BT/zipalign.exe" -f -p 4 "$UNSIGNED" "$ALIGNED"

say "[7/8] apksigner（v2/v3，minSdk 26 不需要 v1）"
rm -f "$SIGNED"
"$BT/apksigner.bat" sign --ks "$KS" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled false --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$ALIGNED"

say "[8/8] 成品复核"
if [ "${EZLX_NO_PROVIDER:-0}" != "1" ]; then
  if [ "${EZLX_LATE:-0}" = "1" ]; then
    "$BT/aapt2.exe" dump xmltree "$SIGNED" --file AndroidManifest.xml 2>/dev/null | grep -q "LateInitProvider" \
      || die "复读不到 LateInitProvider"
  else
    "$BT/aapt2.exe" dump xmltree "$SIGNED" --file AndroidManifest.xml 2>/dev/null | grep -q "StarryInitProvider" \
      || die "复读不到 StarryInitProvider"
  fi
  "$BT/aapt2.exe" dump xmltree "$SIGNED" --file AndroidManifest.xml 2>/dev/null | grep -q "MenuService" \
    || die "复读不到 MenuService"
fi
"$BT/apksigner.bat" verify --print-certs "$SIGNED" | grep -q "CN=StarryMagic" || die "签名不是 StarryMagic"
python3 - "$SIGNED" <<'PY'
import sys, zipfile, hashlib
apk = sys.argv[1]
with zipfile.ZipFile(apk) as z:
    names = set(z.namelist())
    for n in ["classes12.dex", "lib/arm64-v8a/libstarry_magic.so"]:
        assert n in names, n
    assert not any(n.startswith("META-INF/") and n.endswith((".SF", ".RSA", ".DSA", ".EC")) for n in names)
    print("      zip ok; classes12/so present; old signature removed")
PY
rm -f "$ALIGNED"
say "[surgical] size   = $(stat -c %s "$SIGNED") B"
say "[surgical] sha256 = $(sha256sum "$SIGNED" | awk '{print $1}')"
say "[surgical] DONE $SIGNED"
say "[surgical] 提醒：异签名包，覆盖安装必失败；装机需先卸载官方包（另行授权）。"
