#!/usr/bin/env bash
# 遇见 2.0.3.0 — 星光版 yujian 外科组装 + 签名 + XGYX 载荷
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YUJIAN="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YUJIAN/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="遇见"
VERSION="2.0.3.0"
PKG="com.kqengine.meet"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_official.apk"
EXPECT_BASE_MD5="dba899689efb169fcf6675558aafd9dd"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_yujian-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_yujian-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/yujian_stage"
SMALI="$NIXIANG/01_tools/smali"
BAKSMALI_JAR="$SMALI/baksmali-fat.jar"
SMALI_JAR="$SMALI/smali-fat.jar"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$YUJIAN/build/bootstrap/classes3.dex"
PAYLOAD="$YUJIAN/build/payload/menu.apk"
GUARD_SO="$YUJIAN/build/payload/libstarryguard.so"
CARGO="$YUJIAN/build/payload/cargo.bin"
PIN="$YUJIAN/build/payload/starry_guard_pin.json"
PATCHED_DEX="$WORK/work/classes.dex"
for f in "$BASE" "$D8_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$BAKSMALI_JAR" "$SMALI_JAR" "$APKTOOL_JAR" "$AAPT2"; do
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
keep = ("AndroidManifest.xml", "resources.arsc", "classes.dex", "classes2.dex")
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
if "com.kqengine.meet.MainActivity" not in t:
    raise SystemExit("official MainActivity missing in manifest")
if "OriginalSignatureApp" in t:
    raise SystemExit("official manifest unexpectedly contains Bing application")
if "com.starry.magic.yujian.YujianInitProvider" not in t:
    prov = """
        <provider
            android:name="com.starry.magic.yujian.YujianInitProvider"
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

echo "[2/9] patch official classes.dex: TapSignKit MD5 + TapTap web-login action"
"$PY" - "$BASE" "$WORK/work/classes_official.dex" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("classes.dex"))
PY
"$PY" "$YUJIAN/scripts/patch_taptap_yujian.py" --in-dex "$WORK/work/classes_official.dex" --out-dex "$PATCHED_DEX" \
  --work "$WORK/work/smali_tap" --java "$JAVA_BIN" --baksmali "$BAKSMALI_JAR" --smali "$SMALI_JAR"

echo "[3/9] merge APK"
"$PY" "$YUJIAN/scripts/merge_apk_yujian.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes-dex "$PATCHED_DEX" --classes3 "$D8_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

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
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$YUJIAN" --game-id yujian --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[6/8] static assertions"
"$PY" - "$BASE" "$FINAL" "$PKG" <<'PY'
import sys, zipfile, hashlib
base, final, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
zf_names = set(zf.namelist())
for info in zb.infolist():
    n = info.filename
    if n == "AndroidManifest.xml" or n == "classes.dex" or n.startswith("META-INF/"):
        continue
    if n not in zf_names:
        raise SystemExit("missing entry in final: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit("untouched entry changed: " + n)
for n in ("classes3.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"):
    if n not in zf_names:
        raise SystemExit("missing new entry: " + n)
c1 = zf.read("classes.dex")
if b"197abe332aa706d62ad70f6215cf1c4d" not in c1: raise SystemExit("TapSignKit official MD5 missing")
if b"com.BG.sdk.action" not in c1 or b"com.taptap.sdk.action" in c1: raise SystemExit("TapTap web-login action patch missing")
c3 = zf.read("classes3.dex")
for token in (b"YujianInitProvider", b"YujianPayloadLoader", b"YujianHooks", b"yujian_app_name"):
    if token not in c3:
        raise SystemExit("classes3.dex missing " + token.decode())
if b"OriginalSignatureApp" in c3 or b"libwbmod" in c3 or b"StarryInitProvider" in c3:
    raise SystemExit("classes3.dex contains forbidden shell markers")
lib = zf.read("lib/arm64-v8a/libClient.so")
if hashlib.sha256(lib).hexdigest() != "1114643ad5ad730ea37b886995a1ed00dc599e0096b492c7138babb5451666d1":
    raise SystemExit("libClient.so sha256 mismatch")
print("verify: all untouched entries identical, markers ok, classes3=%d libClient_sha256=%s" % (len(c3), hashlib.sha256(lib).hexdigest()[:16]))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
grep -q 'com.kqengine.meet.starryinit' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.yujian.YujianInitProvider' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'com.kqengine.meet.MainActivity' "$WORK/work/final_manifest.txt" || { echo "ERROR: MainActivity missing" >&2; exit 1; }
if grep -q 'OriginalSignatureApp' "$WORK/work/final_manifest.txt"; then echo "ERROR: Bing application leaked into final" >&2; exit 1; fi
echo "manifest ok: provider + official MainActivity kept, no Bing shell"

echo "[7/8] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5 -q "$FINAL")"
echo "sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}')"
echo "hook_so_md5=$(md5 -q "$YUJIAN/build/payload/libyujian_hook.so")"
echo "menu_apk_md5=$(md5 -q "$PAYLOAD")"
