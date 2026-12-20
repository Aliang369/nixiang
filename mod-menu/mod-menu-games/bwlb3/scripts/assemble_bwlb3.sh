#!/usr/bin/env bash
# 保卫萝卜3 6.4.1 — 星光版外科组装 + 签名 + XGYX 载荷
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BWLB3="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$BWLB3/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="保卫萝卜3"
VERSION="6.4.1"
PKG="com.feiyu.carrot3.m4399"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_official_4399.apk"
EXPECT_BASE_MD5="32e7521b94d76fe0dfafad59682fa81b"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_bwlb3-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_bwlb3-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/bwlb3_stage"
SMALI="$NIXIANG/01_tools/smali"
BAKSMALI_JAR="$SMALI/baksmali-fat.jar"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$BWLB3/build/bootstrap/classes8.dex"
PAYLOAD="$BWLB3/build/payload/menu.apk"
GUARD_SO="$BWLB3/build/payload/libstarryguard.so"
CARGO="$BWLB3/build/payload/cargo.bin"
PIN="$BWLB3/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$BAKSMALI_JAR" "$APKTOOL_JAR" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"

echo "[1/8] manifest provider"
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
if "com.feiyu.carrot3.CarrotApplication" not in t:
    raise SystemExit("official CarrotApplication missing in manifest")
if "com.feiyu.carrot3.CarrotFantasy" not in t:
    raise SystemExit("official CarrotFantasy activity missing in manifest")
if "com.starry.magic.bwlb3.Bwlb3InitProvider" not in t:
    prov = """
        <provider
            android:name="com.starry.magic.bwlb3.Bwlb3InitProvider"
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

echo "[2/8] merge APK"
"$PY" "$BWLB3/scripts/merge_apk_bwlb3.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes8 "$D8_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

echo "[3/8] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[4/8] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[5/8] verify signature/container"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$BWLB3" --game-id bwlb3 --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[6/8] static assertions"
"$PY" - "$BASE" "$FINAL" "$PKG" <<'PY'
import sys, zipfile, hashlib
base, final, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
zf_names = set(zf.namelist())
for info in zb.infolist():
    n = info.filename
    if n == "AndroidManifest.xml" or n.startswith("META-INF/"):
        continue
    if n not in zf_names:
        raise SystemExit("missing entry in final: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit("untouched entry changed: " + n)
for n in ("classes8.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"):
    if n not in zf_names:
        raise SystemExit("missing new entry: " + n)
c7 = zf.read("classes8.dex")
for token in (b"Bwlb3InitProvider", b"Bwlb3PayloadLoader", b"Bwlb3Hooks", b"bwlb3_app_name"):
    if token not in c7:
        raise SystemExit("classes8.dex missing " + token.decode())
if b"SignSpoof" in c7 or b"StarryInitProvider" in c7:
    raise SystemExit("classes8.dex contains legacy markers")
lib = zf.read("lib/arm64-v8a/libgame.so")
if hashlib.sha256(lib).hexdigest() != "a216380d9d146b5dac7ab0d4752fbb882cd3687d99b44cd9ac1a77dd89e31325":
    raise SystemExit("libgame.so sha256 mismatch")
print("verify: all untouched entries identical, markers ok, classes8=%d libgame_sha256=%s" % (len(c7), hashlib.sha256(lib).hexdigest()[:16]))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
grep -q 'com.feiyu.carrot3.m4399.starryinit' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.bwlb3.Bwlb3InitProvider' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'com.feiyu.carrot3.CarrotApplication' "$WORK/work/final_manifest.txt" || { echo "ERROR: official Application unexpectedly changed" >&2; exit 1; }
grep -q 'com.feiyu.carrot3.CarrotFantasy' "$WORK/work/final_manifest.txt" || { echo "ERROR: CarrotFantasy activity missing" >&2; exit 1; }
echo "manifest ok: provider + official application kept"

echo "[7/8] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5 -q "$FINAL")"
echo "sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}')"
echo "hook_so_md5=$(md5 -q "$BWLB3/build/payload/libbwlb3_hook.so")"
echo "menu_apk_md5=$(md5 -q "$PAYLOAD")"
