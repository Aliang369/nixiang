#!/usr/bin/env bash
# 植物大战僵尸2 4.3.42 TapTap（定制）— 星光版外科组装 + 签名 + XGYX 载荷
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ZWDZJS2DZ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$ZWDZJS2DZ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="植物大战僵尸2"
VERSION="4.3.42"
PKG="com.popcap.pvz2cthdbk"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_4.3.42_taptap_official_from_emulator.apk"
EXPECT_BASE_MD5="ac9a89fe1db5860153783ea257a5e8b9"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_zwdzjs2dz-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_zwdzjs2dz-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_zwdzjs2dz-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/zwdzjs2dz_stage"
SMALI="$NIXIANG/01_tools/smali"
BAKSMALI_JAR="$SMALI/baksmali-fat.jar"
SMALI_JAR="$SMALI/smali-fat.jar"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$ZWDZJS2DZ/build/bootstrap/classes10.dex"
PAYLOAD="$ZWDZJS2DZ/build/payload/menu.apk"
GUARD_SO="$ZWDZJS2DZ/build/payload/libstarryguard.so"
CARGO="$ZWDZJS2DZ/build/payload/cargo.bin"
PIN="$ZWDZJS2DZ/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$BAKSMALI_JAR" "$SMALI_JAR" "$APKTOOL_JAR" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work/dex" "$WORK/work/smali_c0" "$WORK/work/smali_c6" "$WORK/work/smali_c8"

echo "[1/9] extract dex"
"$PY" - "$BASE" "$WORK/work/dex" <<'PY'
import sys, zipfile, os
z = zipfile.ZipFile(sys.argv[1])
for n in ("classes.dex", "classes6.dex", "classes8.dex"):
    open(os.path.join(sys.argv[2], n), "wb").write(z.read(n))
PY

echo "[2/9] baksmali + patch + assemble"
"$JAVA_BIN" -jar "$BAKSMALI_JAR" d -o "$WORK/work/smali_c0" "$WORK/work/dex/classes.dex" >/dev/null
"$JAVA_BIN" -jar "$BAKSMALI_JAR" d -o "$WORK/work/smali_c6" "$WORK/work/dex/classes6.dex" >/dev/null
"$JAVA_BIN" -jar "$BAKSMALI_JAR" d -o "$WORK/work/smali_c8" "$WORK/work/dex/classes8.dex" >/dev/null
"$PY" "$ZWDZJS2DZ/scripts/patch_smali_zwdzjs2dz.py" "$WORK/work/smali_c0" "$WORK/work/smali_c6" "$WORK/work/smali_c8"
"$JAVA_BIN" -jar "$SMALI_JAR" a -a 34 -o "$WORK/work/classes.dex" "$WORK/work/smali_c0" >/dev/null
"$JAVA_BIN" -jar "$SMALI_JAR" a -a 34 -o "$WORK/work/classes6.dex" "$WORK/work/smali_c6" >/dev/null
"$JAVA_BIN" -jar "$SMALI_JAR" a -a 34 -o "$WORK/work/classes8.dex" "$WORK/work/smali_c8" >/dev/null
for k in c0:classes.dex c6:classes6.dex c8:classes8.dex; do
  d="${k%%:*}"; f="${k##*:}"
  "$JAVA_BIN" -jar "$BAKSMALI_JAR" list classes "$WORK/work/dex/$f" | sort > "$WORK/work/${d}_old.txt"
  "$JAVA_BIN" -jar "$BAKSMALI_JAR" list classes "$WORK/work/$f" | sort > "$WORK/work/${d}_new.txt"
  diff -q "$WORK/work/${d}_old.txt" "$WORK/work/${d}_new.txt" >/dev/null || { echo "ERROR: $f class set changed" >&2; exit 1; }
done

echo "[3/9] manifest provider"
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
"$JAVA_BIN" -jar "$APKTOOL_JAR" d -f -s -o "$WORK/mini_dec" "$WORK/work/mini.apk" >/dev/null
"$PY" - "$WORK/mini_dec/AndroidManifest.xml" "$PKG" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
if "com.talkweb.securitypay.TwApplication" not in t:
    raise SystemExit("official TwApplication missing in manifest")
if "com.popcap.pvz2cthddev.SexyAppActivity" not in t:
    raise SystemExit("official SexyAppActivity missing in manifest")
if "com.starry.magic.zwdzjs2dz.Zwdzjs2DzInitProvider" not in t:
    prov = """
        <provider
            android:name="com.starry.magic.zwdzjs2dz.Zwdzjs2DzInitProvider"
            android:authorities="%s.starryinit"
            android:enabled="true"
            android:exported="false"
            android:initOrder="100" />
""" % pkg
    t = t.replace("</application>", prov + "\n    </application>", 1)
p.write_text(t, encoding="utf-8")
PY
"$JAVA_BIN" -jar "$APKTOOL_JAR" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY

echo "[4/9] merge APK"
"$PY" "$ZWDZJS2DZ/scripts/merge_apk_zwdzjs2dz.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes0 "$WORK/work/classes.dex" --classes6 "$WORK/work/classes6.dex" --classes8 "$WORK/work/classes8.dex" \
  --classes10 "$D8_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

echo "[5/9] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[6/9] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[7/9] verify signature/container"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$ZWDZJS2DZ" --game-id zwdzjs2dz --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[8/9] static assertions"
"$PY" - "$BASE" "$FINAL" "$PKG" <<'PY'
import sys, zipfile, hashlib
base, final, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
for n in ("classes2.dex", "classes3.dex", "classes4.dex", "classes5.dex", "classes7.dex", "classes9.dex", "resources.arsc", "lib/arm64-v8a/libSrc.so"):
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit("untouched entry changed: " + n)
c0 = zf.read("classes.dex"); c6 = zf.read("classes6.dex"); c8 = zf.read("classes8.dex"); c10 = zf.read("classes10.dex")
need0 = [b"Device_ExitApp"]
need6 = [b"TapSignKit", b"490eb8f6e7d146a1763b455ebbcc0fd9"]
need8 = [b"LoginTypes", b"WEB"]
need10 = [b"Zwdzjs2DzInitProvider", b"Zwdzjs2DzPayloadLoader", b"Zwdzjs2DzHooks", b"XGYX"]
for label, blob, need in (("classes.dex", c0, need0), ("classes6.dex", c6, need6), ("classes8.dex", c8, need8), ("classes10.dex", c10, need10)):
    for token in need:
        if token not in blob:
            raise SystemExit("%s missing %s" % (label, token.decode(errors='replace')))
if b"SignSpoof" in c10 or b"StarryInitProvider" in c10 or b"libstarry_magic" in c10:
    raise SystemExit("classes10.dex contains legacy/spoof markers")
lib = zf.read("lib/arm64-v8a/libSrc.so")
if hashlib.sha256(lib).hexdigest() != "35d5d71f01c6e47aa1fb6487eefc31901334d56023fe7e599376bb9fd7aa23c5":
    raise SystemExit("libSrc.so sha256 mismatch")
print("verify: untouched ok, markers ok, classes10=%d libSrc_sha256=%s" % (len(c10), hashlib.sha256(lib).hexdigest()[:16]))
PY
"$PY" - "$FINAL" "$WORK/work/final_classes.dex" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("classes.dex"))
PY
mkdir -p "$WORK/verify_c0"
"$JAVA_BIN" -jar "$BAKSMALI_JAR" d "$WORK/work/final_classes.dex" \
  --classes 'Lcom/popcap/pvz2cthddev/AndroidGameApp;' -o "$WORK/verify_c0" >/dev/null
"$PY" - "$WORK/verify_c0/com/popcap/pvz2cthddev/AndroidGameApp.smali" <<'PY'
import sys
text = open(sys.argv[1], encoding="utf-8").read()
start = text.find(".method private Device_ExitApp()V")
if start < 0: raise SystemExit("Device_ExitApp missing")
end = text.find(".end method", start)
body = text[start:end]
if "return-void" not in body: raise SystemExit("Device_ExitApp guard missing")
if "killProcess" in body or "System;->exit" in body or "->exit(I)V" in body:
    raise SystemExit("Device_ExitApp still terminates process")
print("Device_ExitApp guard ok: return-void")
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
grep -q 'com.popcap.pvz2cthdbk.starryinit' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.zwdzjs2dz.Zwdzjs2DzInitProvider' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'com.talkweb.securitypay.TwApplication' "$WORK/work/final_manifest.txt" || { echo "ERROR: TwApplication unexpectedly changed" >&2; exit 1; }
echo "manifest ok: provider + official application kept"

echo "[9/9] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5 -q "$FINAL")"
echo "sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}')"
echo "hook_so_md5=$(md5 -q "$ZWDZJS2DZ/build/payload/libzwdzjs2dz_hook.so")"
echo "menu_apk_md5=$(md5 -q "$PAYLOAD")"
