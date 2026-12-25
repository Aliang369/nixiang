#!/usr/bin/env bash
# 贪吃蛇无尽大作战 3.56.5 XGYX 装配：薄引导 dex + Manifest Provider + 签名 + 签名块
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
TCSW="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$TCSW/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="贪吃蛇无尽大作战"
VERSION="3.56.5"
PKG="com.lark.snake.official"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_3.56.5_taptap_原版.apk"
EXPECT_BASE_MD5="94c2f0e897d20cb254101bc48dd2ccb4"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_xgyx-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_xgyx-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/tcswjdzz_stage"
APKTOOL="$NIXIANG/01_tools/apktool/apktool"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$TCSW/build/bootstrap/classes4.dex"
CLASSES3_PATCHED="$WORK/work/classes3_weblogin.dex"
PAYLOAD="$TCSW/build/payload/menu.apk"
GUARD_SO="$TCSW/build/payload/libstarryguard.so"
CARGO="$TCSW/build/payload/cargo.bin"
PIN="$TCSW/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"
echo "[1/6] mini apk + decode manifest"
"$PY" - "$BASE" "$WORK/work/mini.apk" <<'PY'
import sys, zipfile
keep = ("AndroidManifest.xml", "resources.arsc", "classes.dex")
zin = zipfile.ZipFile(sys.argv[1]); zout = zipfile.ZipFile(sys.argv[2], "w")
for info in zin.infolist():
    name = info.filename
    if name not in keep and not name.startswith("res/"):
        continue
    data = zin.read(name)
    zi = zipfile.ZipInfo(name)
    zi.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else zipfile.ZIP_DEFLATED
    zout.writestr(zi, data)
zout.close(); zin.close()
PY
bash "$APKTOOL" d -f -s -o "$WORK/mini_dec" "$WORK/work/mini.apk" >/dev/null
"$PY" - "$WORK/mini_dec/AndroidManifest.xml" "$PKG" <<'PY'
import re, sys
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
if 'android:name="org.cocos2dx.javascript.Application"' not in t:
    raise SystemExit("official Application missing in manifest")
if "com.starry.magic.tcswjdzz.TcswjdzzInitProvider" not in t:
    m = re.search(r"<application\b[^>]*>", t)
    if not m:
        raise SystemExit("application tag missing")
    prov = ("\n        <provider\n"
            "            android:name=\"com.starry.magic.tcswjdzz.TcswjdzzInitProvider\"\n"
            "            android:authorities=\"%s.starryinit\"\n"
            "            android:enabled=\"true\"\n"
            "            android:exported=\"false\"\n"
            "            android:initOrder=\"100\" />\n" % pkg)
    t = t[:m.end()] + prov + t[m.end():]
p.write_text(t, encoding="utf-8")
PY
bash "$APKTOOL" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY
echo "[1b/6] TapTap web-login smali patch"
"$PY" "$TCSW/scripts/patch_tap_web.py" --base-apk "$BASE" --dex-out "$CLASSES3_PATCHED" --work "$WORK/work/tap_web" \
  --baksmali "$NIXIANG/01_tools/smali/baksmali-fat.jar" --smali "$NIXIANG/01_tools/smali/smali-fat.jar"
echo "[2/6] merge APK"
"$PY" "$TCSW/scripts/merge_apk_tcswjdzz.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes3 "$CLASSES3_PATCHED" --classes4 "$D8_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"
echo "[3/6] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"
echo "[4/6] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"
echo "[5/6] verify apk/guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$TCSW" --game-id tcswjdzz --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
echo "[6/6] static checks"
"$PY" - "$BASE" "$FINAL" "$PKG" "$CLASSES3_PATCHED" <<'PY'
import sys, zipfile, hashlib
base, final, pkg, patched3 = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
for n in ("classes.dex", "classes2.dex", "resources.arsc", "lib/arm64-v8a/libcocos2djs.so"):
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit("untouched entry changed: " + n)
if hashlib.sha256(zf.read("classes3.dex")).digest() != hashlib.sha256(open(patched3, "rb").read()).digest():
    raise SystemExit("classes3.dex is not the TapTap web-login patched dex")
if hashlib.sha256(zb.read("classes3.dex")).digest() == hashlib.sha256(zf.read("classes3.dex")).digest():
    raise SystemExit("classes3.dex did not change")
c4 = zf.read("classes4.dex")
need = [b"TcswjdzzInitProvider", b"TcswjdzzPayloadLoader", b"TcswjdzzHooks", b"TcswjdzzJsBridge", b"XGYX"]
for token in need:
    if token not in c4:
        raise SystemExit("classes4 missing %s" % token.decode())
if b"GyzwHooks" in c4 or b"SignSpoof" in c4:
    raise SystemExit("stale or forbidden marker in classes4")
for n in ("classes4.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"):
    if n not in zf.namelist(): raise SystemExit("missing " + n)
print("verify: untouched ok, classes3=weblogin-patched, classes4=%d markers ok" % len(c4))
PY
echo "[assemble] done -> $FINAL"
echo "[assemble] md5=$(md5 -q "$FINAL") sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}') size=$(wc -c < "$FINAL")"