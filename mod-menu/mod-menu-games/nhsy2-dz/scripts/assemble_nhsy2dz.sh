#!/usr/bin/env bash
# 霓虹深渊2（定制）nhsy2-dz — 新 mod-menu 私有工程外科组装 + Guard v2 正式包（nhsy2dz_meta.sh 同步 official_apk.json 并读取私有 nhsy2dz_meta.json）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NHSY2DZ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$NHSY2DZ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
source "$NHSY2DZ/scripts/nhsy2dz_meta.sh"
nhsy2dz_sync_version_meta "$NIXIANG/04_scripts/霓虹深渊2/official_apk.json"
GAME="霓虹深渊2"
VER_SHORT="$NHSY2DZ_VER_SHORT"
PKG="$NHSY2DZ_PKG"
BASE="$NHSY2DZ_BASE"
EXPECT_BASE_MD5="$NHSY2DZ_BASE_MD5"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VER_SHORT}_nhsy2dz-unsigned.apk"
SIGNED="$OUT/${GAME}_${VER_SHORT}_nhsy2dz-signed.apk"
FINAL="$NHSY2DZ_RELEASE_APK"
WORK="$NHSY2DZ_SCRATCH/assemble"
SMALI="$NIXIANG/01_tools/smali"
BAKSMALI_JAR="$SMALI/baksmali-fat.jar"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$NHSY2DZ/build/bootstrap/classes5.dex"
LOGIN_DEX="$NHSY2DZ/build/patched/classes3.dex"
KILLER="$NHSY2DZ/build/killer/classes6.dex"
PAYLOAD="$NHSY2DZ/build/payload/menu.apk"
GUARD_SO="$NHSY2DZ/build/payload/libstarryguard.so"
CARGO="$NHSY2DZ/build/payload/cargo.bin"
PIN="$NHSY2DZ/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$LOGIN_DEX" "$KILLER" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$BAKSMALI_JAR" "$APKTOOL_JAR" "$AAPT2"; do [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
[ "$(md5sum "$BASE" | awk '{print $1}')" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5 mismatch" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"

echo "[1/7] manifest provider (first child; official Application/Factory kept)"
"$PY" - "$BASE" "$WORK/work/mini.apk" <<'PY'
import sys, zipfile
keep = ("AndroidManifest.xml", "resources.arsc", "classes.dex")
zin = zipfile.ZipFile(sys.argv[1]); zout = zipfile.ZipFile(sys.argv[2], "w")
for info in zin.infolist():
    name = info.filename
    if name not in keep and not name.startswith("res/"): continue
    data = zin.read(name)
    zi = zipfile.ZipInfo(name, date_time=info.date_time)
    zi.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else zipfile.ZIP_DEFLATED
    zi.external_attr = info.external_attr
    zout.writestr(zi, data)
zout.close(); zin.close()
PY
"$JAVA_BIN" -Xmx2g -jar "$APKTOOL_JAR" d -f -s -o "$WORK/mini_dec" "$WORK/work/mini.apk" >/dev/null
"$PY" - "$WORK/mini_dec/AndroidManifest.xml" "$PKG" <<'PY'
import sys, re
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
if "androidx.core.app.CoreComponentFactory" not in t: raise SystemExit("official manifest baseline missing: CoreComponentFactory")
if "com.starry.magic.nhsy2dz.Nhsy2DzInitProvider" in t: raise SystemExit("provider unexpectedly already present")
m = re.search(r"<application\b[^>]*>", t, re.S)
if not m: raise SystemExit("application tag missing")
if re.search(r"android:name\s*=", m.group(0)): raise SystemExit("official application unexpectedly has android:name")
prov = ('\n        <provider\n'
        '            android:name="com.starry.magic.nhsy2dz.Nhsy2DzInitProvider"\n'
        '            android:authorities="%s.starryinit"\n'
        '            android:enabled="true"\n'
        '            android:exported="false"\n'
        '            android:initOrder="100" />\n') % pkg
t = t[:m.end()] + prov + t[m.end():]
p.write_text(t, encoding="utf-8")
PY
"$JAVA_BIN" -Xmx2g -jar "$APKTOOL_JAR" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY

echo "[2/7] merge APK (replace classes3/Manifest; add classes5 bootstrap, classes6 killer, Guard so, pin)"
"$PY" "$NHSY2DZ/scripts/merge_apk_nhsy2dz.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --login-dex "$LOGIN_DEX" --bootstrap "$D8_BOOT" --killer "$KILLER" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

echo "[3/7] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[4/7] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[5/7] verify signature/container/Guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 30 "$FINAL" | sed -n "1,14p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$NHSY2DZ" --game-id nhsy2-dz --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[6/7] static structure assertions"
"$PY" - "$BASE" "$FINAL" <<'PY'
import sys, zipfile, hashlib
base, final = sys.argv[1], sys.argv[2]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: n.startswith("META-INF/")
replaced = {"AndroidManifest.xml", "classes3.dex"}
added_expected = {"classes5.dex", "classes6.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit("missing base entry: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit("untouched entry changed: " + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
if extra != added_expected: raise SystemExit("unexpected added entries: %r" % sorted(extra))
for critical in ("resources.arsc", "lib/arm64-v8a/libil2cpp.so", "assets/bin/Data/Managed/Metadata/global-metadata.dat", "lib/arm64-v8a/libunity.so"):
    if critical in replaced or critical in extra: raise SystemExit("critical original entry changed: " + critical)
c5 = zf.read("classes5.dex")
for token in (b"Nhsy2DzInitProvider", b"Nhsy2DzPayloadLoader", b"Nhsy2DzHooks", b"nhsy2dz_app_name", b"GuardBoot", b"GuardEd25519"):
    if token not in c5: raise SystemExit("classes5 missing " + token.decode())
for bad in (b"SignSpoof", b"StarryInitProvider", b"libstarry_magic", b"Kyzt", b"kyzt"):
    if bad in c5: raise SystemExit("classes5 contains forbidden marker " + bad.decode())
c6 = zf.read("classes6.dex")
if b"KillerApplication193" not in c6: raise SystemExit("classes6 killer missing")
if b"@@" in c6: raise SystemExit("classes6 unresolved placeholder")
c3 = zf.read("classes3.dex")
if b"isClientLogin" not in c3: raise SystemExit("classes3 isClientLogin missing")
for n in ("classes.dex", "classes2.dex", "classes3.dex", "classes4.dex", "classes5.dex", "classes6.dex"):
    print("  %s size=%d sha256=%s" % (n, len(zf.read(n)), hashlib.sha256(zf.read(n)).hexdigest()))
print("verify: unchanged=%d replaced=%s added=%s" % (unchanged, sorted(replaced), sorted(extra)))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
grep -q 'com.veewo.neonabyss2.starryinit' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.nhsy2dz.Nhsy2DzInitProvider' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'androidx.core.app.CoreComponentFactory' "$WORK/work/final_manifest.txt" || { echo "ERROR: official factory unexpectedly changed" >&2; exit 1; }
if grep -q 'bin.mt.signature.SgKillerApp' "$WORK/work/final_manifest.txt"; then echo "ERROR: old Application replacement unexpectedly present" >&2; exit 1; fi
echo "manifest ok: provider + official Application/Factory kept"

echo "[7/7] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5sum "$FINAL" | awk '{print $1}')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "hook_so_md5=$(md5sum "$NHSY2DZ/build/payload/libnhsy2dz_hook.so" | awk '{print $1}')"
echo "menu_apk_md5=$(md5sum "$PAYLOAD" | awk '{print $1}')"
