#!/usr/bin/env bash
# 山海幻境 4.6 TapTap → 新 mod-menu 私有工程外科组装、签名、XGYX、Guard verify。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GAME_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$GAME_DIR/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="山海幻境"
VERSION="4.6"
PKG="com.chx.shhj"
GAME_ID="shhj"
BASE="$NIXIANG/02_apks/$GAME/山海幻境_${VERSION}_official_from_device.apk"
EXPECT_BASE_SHA256="71a4e02f69ca22846f5fcdfc4d78563a5ec0eb50ddd717b0c669436e5105e1a9"
OUT="$NIXIANG/08_output/$GAME"
WORK="$NIXIANG/13_scratch/shhj_stage"
APKSIGNER="$NIXIANG_APKSIGNER"
ZIPALIGN="$NIXIANG_ZIPALIGN"
PY="${NIXIANG_PYTHON:-python}"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"
[ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
BAKSMALI_JAR="$NIXIANG/01_tools/smali/baksmali-fat.jar"
SMALI_JAR="$NIXIANG/01_tools/smali/smali-fat.jar"
ORIG_MD5="86d1959875555021642fcf3b0d9c161d"
BOOT="$GAME_DIR/build/bootstrap/classes5.dex"
GUARD_SO="$GAME_DIR/build/payload/libstarryguard-arm64-v8a.so"
GUARD_SO_X86="$GAME_DIR/build/payload/libstarryguard-x86_64.so"
CARGO="$GAME_DIR/build/payload/cargo.bin"
PIN="$GAME_DIR/build/payload/starry_guard_pin.json"
UNSIGNED="$OUT/${GAME}_${VERSION}_${GAME_ID}-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_${GAME_ID}-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_${GAME_ID}-releaseSigned.apk"
for f in "$BASE" "$BOOT" "$GUARD_SO" "$GUARD_SO_X86" "$CARGO" "$PIN"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
for f in "$ZIPALIGN" "$APKSIGNER" "$APKTOOL_JAR" "$BAKSMALI_JAR" "$SMALI_JAR"; do
  [ -f "$f" ] || { echo "ERROR: missing tool $f" >&2; exit 1; }
done
[ -x "$JAVA_BIN" ] || [ -f "$JAVA_BIN" ] || { echo "ERROR: java missing: $JAVA_BIN" >&2; exit 1; }
GOT_SHA="$(sha256sum "$BASE" | awk '{print $1}')"
[ "$GOT_SHA" = "$EXPECT_BASE_SHA256" ] || { echo "ERROR: base sha256=$GOT_SHA != $EXPECT_BASE_SHA256" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -f "$UNSIGNED" "$SIGNED" "$FINAL" "$FINAL.idsig"

echo "[1/8] extract mini APK and patch AndroidManifest.xml"
"$PY" - "$BASE" "$WORK/mini_res.apk" <<'PYMINI'
import shutil, sys, zipfile
zin = zipfile.ZipFile(sys.argv[1]); zout = zipfile.ZipFile(sys.argv[2], "w")
for item in zin.infolist():
    name = item.filename
    if name not in ("AndroidManifest.xml", "resources.arsc", "classes.dex") and not name.startswith("res/"):
        continue
    data = zin.read(item)
    info = zipfile.ZipInfo(name, item.date_time)
    info.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else item.compress_type
    info.external_attr = item.external_attr
    info.create_system = 3
    zout.writestr(info, data)
zout.close(); zin.close()
PYMINI
rm -rf "$WORK/mini_res_dec"
"$JAVA_BIN" -jar "$APKTOOL_JAR" d -f -s -o "$WORK/mini_res_dec" "$WORK/mini_res.apk" >/dev/null
"$PY" - "$WORK/mini_res_dec/AndroidManifest.xml" "$PKG" <<'PYMF'
import sys
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
assert "com.chx.shhj.GameApplication" in t, "official Application changed"
assert "androidx.core.app.CoreComponentFactory" in t, "official appComponentFactory changed"
assert "com.starry.magic.shhj.ShhjInitProvider" not in t, "provider already present"
prov = """
        <provider
            android:name="com.starry.magic.shhj.ShhjInitProvider"
            android:authorities="%s.starryinit"
            android:enabled="true"
            android:exported="false"
            android:initOrder="100" />
""" % pkg
t = t.replace("</application>", prov + "\n    </application>", 1)
p.write_text(t, encoding="utf-8")
PYMF
"$JAVA_BIN" -jar "$APKTOOL_JAR" b -f "$WORK/mini_res_dec" -o "$WORK/mini_res_patched.apk" >/dev/null
"$PY" - "$WORK/mini_res_patched.apk" "$WORK/AndroidManifest.xml" <<'PYEXTRACT'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
print("manifest bytes", len(open(sys.argv[2], "rb").read()))
PYEXTRACT

echo "[1b/8] patch classes.dex and classes4.dex smali"
rm -rf "$WORK/c1smali" "$WORK/c4smali" "$WORK/classes_orig.dex" "$WORK/classes4_orig.dex" "$WORK/classes_patched.dex" "$WORK/classes4_patched.dex"
"$PY" - "$BASE" "$WORK" <<'PYDEX'
import os, sys, zipfile
base, work = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(base) as z:
    open(os.path.join(work, 'classes_orig.dex'), 'wb').write(z.read('classes.dex'))
    open(os.path.join(work, 'classes4_orig.dex'), 'wb').write(z.read('classes4.dex'))
PYDEX
"$JAVA_BIN" -jar "$BAKSMALI_JAR" d -o "$WORK/c1smali" "$WORK/classes_orig.dex" >/dev/null
"$JAVA_BIN" -jar "$BAKSMALI_JAR" d -o "$WORK/c4smali" "$WORK/classes4_orig.dex" >/dev/null
"$PY" "$GAME_DIR/scripts/patch_smali_shhj.py" --c1 "$WORK/c1smali" --c4 "$WORK/c4smali" --md5 "$ORIG_MD5"
"$JAVA_BIN" -jar "$SMALI_JAR" a -a 34 -o "$WORK/classes_patched.dex" "$WORK/c1smali" >/dev/null
"$JAVA_BIN" -jar "$SMALI_JAR" a -a 34 -o "$WORK/classes4_patched.dex" "$WORK/c4smali" >/dev/null
for f in "$WORK/classes_patched.dex" "$WORK/classes4_patched.dex"; do
  [ -s "$f" ] || { echo "ERROR: patched dex missing: $f" >&2; exit 1; }
done
echo "[2/8] merge APK (manifest + patched dex + classes5 + Guard so arm64/x86_64 + pin)"
"$PY" "$GAME_DIR/scripts/merge_apk_shhj.py" --base "$BASE" --manifest "$WORK/AndroidManifest.xml" \
  --classes "$WORK/classes_patched.dex" --classes4 "$WORK/classes4_patched.dex" \
  --bootstrap "$BOOT" --guard-so "$GUARD_SO" --guard-so-x86 "$GUARD_SO_X86" --pin "$PIN" --out "$UNSIGNED"

echo "[3/8] zipalign + sign (v1/v2/v3)"
"$ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/aligned.apk"
"$APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/aligned.apk"

echo "[4/8] insert XGYX payload"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[5/8] verify signature / container / Guard release"
"$APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n '1,12p'
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$GAME_DIR/scripts/verify_shhj_guard.py" --apk "$FINAL" --game-dir "$GAME_DIR" --game-id "$GAME_ID" --package "$PKG" --release --apksigner "$APKSIGNER"

echo "[6/8] static assertions (only manifest replaced; five entries added; untouched entries identical)"
"$PY" - "$BASE" "$FINAL" "$PKG" <<'PYVERIFY'
import hashlib, sys, zipfile
base, final, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
def sig(n):
    u = n.upper()
    return u == "META-INF/MANIFEST.MF" or (u.startswith("META-INF/") and "/" not in u[9:] and u.endswith((".SF", ".RSA", ".DSA", ".EC")))
def digest(z, name):
    h = hashlib.sha256()
    with z.open(name) as f:
        while True:
            b = f.read(4 << 20)
            if not b: break
            h.update(b)
    return h.digest()
replaced = {"AndroidManifest.xml", "classes.dex", "classes4.dex"}
added_expected = {"classes5.dex", "lib/arm64-v8a/libstarryguard.so", "lib/x86_64/libstarryguard.so", "assets/starry_guard_pin.json"}
zn = set(zf.namelist())
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced: continue
    if n not in zn: raise SystemExit("missing base entry: " + n)
    if digest(zb, n) != digest(zf, n): raise SystemExit("untouched entry changed: " + n)
    unchanged += 1
extra = {n for n in zn - set(zb.namelist()) if not sig(n)}
if extra != added_expected: raise SystemExit("unexpected added entries: %r" % sorted(extra))
c5 = zf.read("classes5.dex")
for token in (b"ShhjInitProvider", b"ShhjPayloadLoader", b"ShhjHooks", b"ShhjResourceContext", b"GuardBoot", b"GuardEd25519", b"shhj_app_name"):
    if token not in c5: raise SystemExit("classes5 missing " + token.decode())
for bad in (b"StarryInitProvider", b"libstarry_magic", b"MenuService", b"JjdmsfInitProvider", b"JjdmsfHooks"):
    if bad in c5: raise SystemExit("classes5 contains foreign marker " + bad.decode())
for name, token in (("classes.dex", b"Lcom/starry/magic/shhj/ShhjHooks;"), ("classes.dex", b"get_ret"), ("classes.dex", b"86d1959875555021642fcf3b0d9c161d"), ("classes4.dex", b"86d1959875555021642fcf3b0d9c161d")):
    if token not in zf.read(name): raise SystemExit("patched dex assertion failed: %s %r" % (name, token))
for critical in ("resources.arsc", "lib/x86_64/libcocos2djs.so", "lib/arm64-v8a/libcocos2djs.so", "assets/assets/main/index.jsc", "META-INF/services/org.acra.startup.StartupProcessor"):
    if critical in replaced or critical in extra: raise SystemExit("critical original entry changed: " + critical)
for n in sorted(added_expected):
    print("  added %s size=%d" % (n, len(zf.read(n))))
print("verify: untouched=%d replaced=%s added=%s" % (unchanged, sorted(replaced), sorted(extra)))
PYVERIFY

echo "[7/8] manifest readback"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"
[ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/final_manifest.txt"
grep -q 'com.chx.shhj.starryinit' "$WORK/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.shhj.ShhjInitProvider' "$WORK/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'com.chx.shhj.GameApplication' "$WORK/final_manifest.txt" || { echo "ERROR: official Application unexpectedly changed" >&2; exit 1; }
grep -q 'androidx.core.app.CoreComponentFactory' "$WORK/final_manifest.txt" || { echo "ERROR: official factory unexpectedly changed" >&2; exit 1; }

echo "[8/8] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5sum "$FINAL" | awk '{print $1}')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
