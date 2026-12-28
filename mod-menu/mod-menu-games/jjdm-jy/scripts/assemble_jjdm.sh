#!/usr/bin/env bash
# 境界刀鸣九游 1.45.225098 九游官方原版 → 新 mod-menu 私有工程外科组装、签名、XGYX、Guard verify。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GAME_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$GAME_DIR/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="境界刀鸣九游"
VERSION="1.45.225098"
PKG="com.hermes.blade.aligames"
GAME_ID="jjdm-jy"
BASE="$NIXIANG/02_apks/$GAME/境界刀鸣_${VERSION}_九游_official_from_device.apk"
EXPECT_BASE_MD5="57e50d71ad25c9fc1fbaf0242385665f"
EXPECT_BASE_SHA256="15807762374340ca9676b6a24290105ef4038a3acf66a6ec3e51b371b30c5157"
OUT="$NIXIANG/08_output/$GAME"
WORK="$NIXIANG/13_scratch/jjdm9y_stage"
APKSIGNER="$NIXIANG_APKSIGNER"
ZIPALIGN="$NIXIANG_ZIPALIGN"
PY="${NIXIANG_PYTHON:-python}"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"
[ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
BOOT="$GAME_DIR/build/bootstrap/classes14.dex"
KILLER="$GAME_DIR/build/bootstrap/classes15.dex"
GUARD_SO="$GAME_DIR/build/payload/libstarryguard.so"
CARGO="$GAME_DIR/build/payload/cargo.bin"
PIN="$GAME_DIR/build/payload/starry_guard_pin.json"
UNSIGNED="$OUT/${GAME}_${VERSION}_${GAME_ID}-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_${GAME_ID}-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_${GAME_ID}-releaseSigned.apk"
for f in "$BASE" "$BOOT" "$KILLER" "$GUARD_SO" "$CARGO" "$PIN"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
for f in "$ZIPALIGN" "$APKSIGNER" "$APKTOOL_JAR"; do
  [ -f "$f" ] || { echo "ERROR: missing tool $f" >&2; exit 1; }
done
[ -x "$JAVA_BIN" ] || [ -f "$JAVA_BIN" ] || { echo "ERROR: java missing: $JAVA_BIN" >&2; exit 1; }
GOT_MD5="$(md5sum "$BASE" | awk '{print $1}')"
[ "$GOT_MD5" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT_MD5 != $EXPECT_BASE_MD5" >&2; exit 1; }
GOT_SHA="$(sha256sum "$BASE" | awk '{print $1}')"
[ "$GOT_SHA" = "$EXPECT_BASE_SHA256" ] || { echo "ERROR: base sha256 mismatch" >&2; exit 1; }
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
assert "com.bytedance.thanos.ThanosApplication" in t, "official Application changed"
assert "androidx.core.app.CoreComponentFactory" in t, "official appComponentFactory changed"
assert "com.starry.magic.jjdm.JjdmInitProvider" not in t, "provider already present"
prov = """
        <provider
            android:name="com.starry.magic.jjdm.JjdmInitProvider"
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

echo "[2/8] merge APK (manifest + classes14 + classes15 + Guard so + pin + hhld NOP)"
"$PY" "$GAME_DIR/scripts/merge_apk_jjdm.py" --base "$BASE" --manifest "$WORK/AndroidManifest.xml" \
  --bootstrap "$BOOT" --killer "$KILLER" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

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
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$GAME_DIR" --game-id "$GAME_ID" --package "$PKG" --release --apksigner "$APKSIGNER"

echo "[6/8] static assertions (only manifest/hhld replaced; four entries added; untouched entries identical)"
"$PY" - "$BASE" "$FINAL" "$PKG" <<'PYVERIFY'
import hashlib, sys, zipfile
base, final, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
def sig(n): return n.startswith("META-INF/")
def digest(z, name):
    h = hashlib.sha256()
    with z.open(name) as f:
        while True:
            b = f.read(4 << 20)
            if not b: break
            h.update(b)
    return h.digest()
replaced = {"AndroidManifest.xml", "lib/arm64-v8a/libhhld-rt.so"}
added_expected = {"classes14.dex", "classes15.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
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
hh = zf.read("lib/arm64-v8a/libhhld-rt.so")
if hh[0x5c270:0x5c274] != b"\x1f\x20\x03\xd5": raise SystemExit("hhld NOP missing")
c14, c15 = zf.read("classes14.dex"), zf.read("classes15.dex")
for token in (b"JjdmInitProvider", b"JjdmPayloadLoader", b"JjdmHooks", b"JjdmResourceContext", b"GuardBoot", b"GuardEd25519", b"jjdm_app_name"):
    if token not in c14: raise SystemExit("classes14 missing " + token.decode())
for token in (b"KillerApplication193", b"com.hermes.blade.aligames"):
    if token not in c15: raise SystemExit("classes15 missing " + token.decode())
for bad in (b"StarryInitProvider", b"libstarry_magic", b"MenuService"):
    if bad in c14: raise SystemExit("classes14 contains legacy marker " + bad.decode())
for critical in ("resources.arsc", "lib/arm64-v8a/libil2cpp.so", "lib/arm64-v8a/libunity.so", "lib/arm64-v8a/libgame.so", "assets/bin/Data/Managed/Metadata/global-metadata.dat", "lib/arm64-v8a/libc++_shared.so", "assets/main.xpk"):
    if critical in replaced or critical in extra: raise SystemExit("critical original entry changed: " + critical)
for n in sorted(added_expected):
    print("  added %s size=%d" % (n, len(zf.read(n))))
print("verify: untouched=%d replaced=%s added=%s hhld_nop=ok" % (unchanged, sorted(replaced), sorted(extra)))
PYVERIFY

echo "[7/8] manifest readback"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"
[ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/final_manifest.txt"
grep -q 'com.hermes.blade.aligames.starryinit' "$WORK/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.jjdm.JjdmInitProvider' "$WORK/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'com.bytedance.thanos.ThanosApplication' "$WORK/final_manifest.txt" || { echo "ERROR: official Application unexpectedly changed" >&2; exit 1; }
grep -q 'androidx.core.app.CoreComponentFactory' "$WORK/final_manifest.txt" || { echo "ERROR: official factory unexpectedly changed" >&2; exit 1; }

echo "[8/8] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5sum "$FINAL" | awk '{print $1}')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
