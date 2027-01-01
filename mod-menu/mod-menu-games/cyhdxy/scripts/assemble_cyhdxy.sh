#!/usr/bin/env bash
# 苍翼：混沌效应 1.1.8 — 星光版 cyhdxy 外科组装 + 签名 + XGYX 载荷
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
CYHDXY="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$CYHDXY/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="苍翼：混沌效应"
VERSION="1.1.8"
PKG="com.actgames.bbee"
BASE="$NIXIANG/02_apks/苍翼：混沌效应_1.1.8（官方原版包）.apk"
EXPECT_BASE_MD5="4798f84b9d22c1c9379495ca7b198999"
OUT="$NIXIANG/08_output/$GAME"
VARIANT="$(cat "$CYHDXY/build/payload/variant.txt" 2>/dev/null || echo release)"
if [ "$VARIANT" = "diag" ]; then
  UNSIGNED="$OUT/${GAME}_${VERSION}_cyhdxy-diag-unsigned.apk"
  SIGNED="$OUT/${GAME}_${VERSION}_cyhdxy-diag-signed.apk"
  FINAL="$OUT/${GAME}_${VERSION}_cyhdxy-diag.apk"
else
  UNSIGNED="$OUT/${GAME}_${VERSION}_cyhdxy-unsigned.apk"
  SIGNED="$OUT/${GAME}_${VERSION}_cyhdxy-signed.apk"
  FINAL="$OUT/${GAME}_${VERSION}_cyhdxy-releaseSigned.apk"
fi
WORK="$NIXIANG/13_scratch/cyhdxy/stage"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
BAKSMALI_JAR="$NIXIANG/01_tools/smali/baksmali-fat.jar"
SMALI_JAR="$NIXIANG/01_tools/smali/smali-fat.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$CYHDXY/build/bootstrap/classes4.dex"
PAYLOAD="$CYHDXY/build/payload/menu.apk"
GUARD_SO="$CYHDXY/build/payload/libstarryguard.so"
CARGO="$CYHDXY/build/payload/cargo.bin"
PIN="$CYHDXY/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$APKTOOL_JAR" "$BAKSMALI_JAR" "$SMALI_JAR" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5sum "$BASE" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"

echo "[1/7] manifest provider"
"$PY" - "$BASE" "$WORK/work/mini.apk" <<'PY'
import sys, zipfile
keep = ("AndroidManifest.xml", "resources.arsc", "classes.dex", "classes2.dex", "classes3.dex")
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
if "com.actgames.noah.MainActivity" not in t:
    raise SystemExit("official MainActivity missing in manifest")
if "androidx.core.app.CoreComponentFactory" not in t:
    raise SystemExit("official CoreComponentFactory missing in manifest")
if "OriginalSignatureApp" in t:
    raise SystemExit("official manifest unexpectedly contains Bing application")
if "com.starry.magic.cyhdxy.CyhdxyInitProvider" not in t:
    prov = """
        <provider
            android:name="com.starry.magic.cyhdxy.CyhdxyInitProvider"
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

echo "[2/8] patch TapTap classes3.dex"
"$PY" - "$BASE" "$WORK/work/classes3_official.dex" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("classes3.dex"))
PY
"$PY" "$CYHDXY/scripts/patch_tap_cyhdxy.py" --in-dex "$WORK/work/classes3_official.dex" \
  --out-dex "$WORK/work/classes3.dex" --work "$WORK/work/smali_tap" \
  --java "$JAVA_BIN" --baksmali "$BAKSMALI_JAR" --smali "$SMALI_JAR"

echo "[3/8] merge APK"
"$PY" "$CYHDXY/scripts/merge_apk_cyhdxy.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes3 "$WORK/work/classes3.dex" --classes4 "$D8_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

echo "[4/8] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[5/8] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[6/8] verify signature/container"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 26 "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
if [ "$VARIANT" = "diag" ]; then
  "$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$CYHDXY" --game-id cyhdxy --package "$PKG" --apksigner "$NIXIANG_APKSIGNER"
else
  "$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$CYHDXY" --game-id cyhdxy --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
fi

echo "[7/8] static assertions"
"$PY" - "$BASE" "$FINAL" "$PKG" <<'PY'
import sys, zipfile, hashlib
base, final, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
zf_names = set(zf.namelist())
for info in zb.infolist():
    n = info.filename
    if n == "AndroidManifest.xml" or n == "classes3.dex" or n.startswith("META-INF/"):
        continue
    if n not in zf_names:
        raise SystemExit("missing entry in final: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit("untouched entry changed: " + n)
for n in ("classes4.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"):
    if n not in zf_names:
        raise SystemExit("missing new entry: " + n)
c4 = zf.read("classes4.dex")
c3 = zf.read("classes3.dex")
if c3 == zb.read("classes3.dex"):
    raise SystemExit("classes3.dex was not patched")
if b"40dfccc896a02ab8c5a8446a0ad82843" not in c3:
    raise SystemExit("classes3.dex missing official TapTap MD5")
if b"TapSignKit" not in c3 or b"LoginActivityImpl" not in c3:
    raise SystemExit("classes3.dex missing TapTap patch anchors")
for token in (b"CyhdxyInitProvider", b"CyhdxyPayloadLoader", b"CyhdxyHooks", b"cyhdxy_app_name"):
    if token not in c4:
        raise SystemExit("classes4.dex missing " + token.decode())
if b"OriginalSignatureApp" in c4 or b"libwbmod" in c4 or b"StarryInitProvider" in c4:
    raise SystemExit("classes4.dex contains forbidden shell markers")
expect = {
    "lib/arm64-v8a/libil2cpp.so": "ba52d12c76e6087fa70f1d8da29de6e7f45ff1b1025b9e4377e592ba5d8544c3",
    "lib/arm64-v8a/libunity.so": "8ee0b3b8faa4a0f11ac8daa2590ab6b8c6d4852c3ec35554f22c7163470c4221",
    "lib/arm64-v8a/libpuerts.so": "092958192d503bd684af02665063eacdd4432eb20214b9e997c3f4663ec99807",
    "assets/bin/Data/Managed/Metadata/global-metadata.dat": "7897023693669a63b5fe06eae96404ae46fa89f5543a18a42d6e4370963703c3",
}
for n, want in expect.items():
    got = hashlib.sha256(zf.read(n)).hexdigest()
    if got != want:
        raise SystemExit("official core hash mismatch %s: %s" % (n, got))
print("verify: untouched entries identical (except classes3 TapTap patch), markers ok, classes3=%d classes4=%d" % (len(c3), len(c4)))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
grep -q 'com.actgames.bbee.starryinit' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.cyhdxy.CyhdxyInitProvider' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'com.actgames.noah.MainActivity' "$WORK/work/final_manifest.txt" || { echo "ERROR: MainActivity missing" >&2; exit 1; }
grep -q 'androidx.core.app.CoreComponentFactory' "$WORK/work/final_manifest.txt" || { echo "ERROR: CoreComponentFactory missing" >&2; exit 1; }
if grep -q 'OriginalSignatureApp' "$WORK/work/final_manifest.txt"; then echo "ERROR: Bing application leaked into final" >&2; exit 1; fi
echo "manifest ok: provider + official MainActivity/CoreComponentFactory kept, no Bing shell"

echo "[8/8] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5sum "$FINAL" | awk '{print $1}')"
echo "sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}')"
echo "hook_so_md5=$(md5sum "$CYHDXY/build/payload/libcyhdxy_hook.so" | awk '{print $1}')"
echo "menu_apk_md5=$(md5sum "$PAYLOAD" | awk '{print $1}')"
echo "variant=$VARIANT"
