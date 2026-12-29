#!/usr/bin/env bash
# 蛋壳战机 1.7.0 — dkzj 私有新菜单星光版外科组装 + 签名 + XGYX 载荷
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
DKZJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$DKZJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="蛋壳战机"
VERSION="1.7.0"
PKG="com.survivor.acecn"
BASE="$NIXIANG/02_apks/$GAME/蛋壳战机_1.7.0_official_vc77_from_emulator.apk"
EXPECT_BASE_SHA256="3e2b2a93c196647212667d92c9c35ef1389c220538dd0c657c4871b709ea0386"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_dkzj-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_dkzj-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/dkzj_stage"
SMALI="$NIXIANG/01_tools/smali"
BAKSMALI_JAR="$SMALI/baksmali-fat.jar"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
DEX_BOOT="$DKZJ/build/bootstrap/classes5.dex"
PATCHED_DEX="$DKZJ/build/taptap/classes3.dex"
PAYLOAD="$DKZJ/build/payload/menu.apk"
GUARD_SO="$DKZJ/build/payload/libstarryguard.so"
CARGO="$DKZJ/build/payload/cargo.bin"
PIN="$DKZJ/build/payload/starry_guard_pin.json"
for f in "$BASE" "$DEX_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$BAKSMALI_JAR" "$APKTOOL_JAR" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(sha256sum "$BASE" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_BASE_SHA256" ] || { echo "ERROR: base sha256=$GOT != $EXPECT_BASE_SHA256" >&2; exit 1; }
mkdir -p "$OUT" "$WORK" "$DKZJ/build/taptap"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"

echo "[1/7] manifest provider"
"$PY" - "$BASE" "$WORK/work/mini.apk" <<'PY'
import sys, zipfile
keep = ("AndroidManifest.xml", "resources.arsc", "classes.dex")
zin = zipfile.ZipFile(sys.argv[1]); zout = zipfile.ZipFile(sys.argv[2], "w")
for info in zin.infolist():
    name = info.filename
    if name not in keep and not name.startswith("res/"): continue
    data = zin.read(name)
    zi = zipfile.ZipInfo(name)
    zi.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else zipfile.ZIP_DEFLATED
    zout.writestr(zi, data)
zout.close(); zin.close()
PY
"$JAVA_BIN" -jar "$APKTOOL_JAR" d -f -s -o "$WORK/mini_dec" "$WORK/work/mini.apk" >/dev/null
"$PY" - "$WORK/mini_dec/AndroidManifest.xml" "$PKG" <<'PY'
import re, sys
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
for must in ("com.gorilla.privacystartup.PrivacyStartupActivity", "com.unity3d.player.DxxUnityActivity"):
    if must not in t: raise SystemExit("official manifest missing: " + must)
if "com.starry.magic.dkzj.DkzjInitProvider" in t: raise SystemExit("provider already present")
m = re.search(r"<application\b[^>]*>", t)
if not m: raise SystemExit("application start tag not found")
prov = ('\n        <provider\n'
        '            android:name="com.starry.magic.dkzj.DkzjInitProvider"\n'
        '            android:authorities="%s.starryinit"\n'
        '            android:enabled="true"\n'
        '            android:exported="false"\n'
        '            android:initOrder="100" />\n' % pkg)
t = t[:m.end()] + prov + t[m.end():]
p.write_text(t, encoding="utf-8")
first = t.find("<provider")
ours = t.find("DkzjInitProvider")
if first < 0 or ours < first or t.find("</provider>", first) < ours: raise SystemExit("provider is not first")
PY
"$JAVA_BIN" -jar "$APKTOOL_JAR" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY

echo "[2/7] patch TapTap signature/login compatibility"
"$PY" "$DKZJ/scripts/patch_dkzj_taptap.py" --base-apk "$BASE" --work-dir "$DKZJ/build/taptap" --out-dex "$PATCHED_DEX"
[ -s "$PATCHED_DEX" ] || { echo "ERROR: patched classes3.dex missing" >&2; exit 1; }

echo "[3/7] merge APK"
"$PY" "$DKZJ/scripts/merge_apk_dkzj.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes3 "$PATCHED_DEX" --classes5 "$DEX_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

echo "[4/7] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[5/7] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[6/7] verify signature/container"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$DKZJ" --game-id dkzj --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[7/7] static assertions"
"$PY" - "$BASE" "$FINAL" "$PKG" "$PATCHED_DEX" "$DEX_BOOT" "$WORK/mini_dec/AndroidManifest.xml" <<'PY'
import sys, zipfile, hashlib
base, final, pkg, patched_dex, dex_boot, manifest_txt = sys.argv[1:7]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
base_names = set(i.filename for i in zb.infolist() if not i.is_dir())
final_names = set(i.filename for i in zf.infolist() if not i.is_dir())
expected_added = {"classes5.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
removed = {n for n in base_names if n not in final_names and not n.startswith("META-INF/")}
if removed: raise SystemExit("base entries removed: " + repr(sorted(removed)))
added = {n for n in final_names if n not in base_names and not n.startswith("META-INF/")}
if added != expected_added: raise SystemExit("unexpected added entries: " + repr(sorted(added)))
for n in base_names:
    if n.startswith("META-INF/") or n in ("AndroidManifest.xml", "classes3.dex"): continue
    if n not in final_names: raise SystemExit("base entry missing: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit("untouched entry changed: " + n)
if zf.read("classes3.dex") != open(patched_dex, "rb").read(): raise SystemExit("classes3.dex differs from patched dex")
if zf.read("classes5.dex") != open(dex_boot, "rb").read(): raise SystemExit("classes5.dex differs from bootstrap")
if zf.read("classes3.dex").count(b"f9a9d9f9670a916e3a1426e3a04fd60f") < 1: raise SystemExit("TapSignKit fingerprint missing")
c5 = zf.read("classes5.dex")
for token in (b"DkzjInitProvider", b"DkzjPayloadLoader", b"DkzjHooks", b"DkzjResourceContext"):
    if token not in c5: raise SystemExit("classes5.dex missing " + token.decode())
for bad in (b"Xxyx2", b"xxyx2", b"HzsjInitProvider", b"StarryInitProvider"):
    if bad in c5: raise SystemExit("classes5.dex contains stale marker " + bad.decode())
lib = zf.read("lib/arm64-v8a/libil2cpp.so")
if hashlib.sha256(lib).hexdigest() != "5fe6c34372a5741a057a2c1bc0b462dbb30e4ec6993937915354c8fdc48e883f": raise SystemExit("libil2cpp.so sha256 mismatch")
meta = zf.read("assets/bin/Data/Managed/Metadata/global-metadata.dat")
if hashlib.sha256(meta).hexdigest() != "303e5882f4c1de6e3b82415857b70ca4c2743a355a934881d9090119ae1d5b41": raise SystemExit("global-metadata.dat sha256 mismatch")
for bad in ("lib/arm64-v8a/libstarry_magic.so", "lib/arm64-v8a/libxxyx2_hook.so"):
    if bad in final_names: raise SystemExit("old/helper native leaked: " + bad)
t = open(manifest_txt, encoding="utf-8").read()
for must in ("com.starry.magic.dkzj.DkzjInitProvider", "com.gorilla.privacystartup.PrivacyStartupActivity", "com.unity3d.player.DxxUnityActivity"):
    if must not in t: raise SystemExit("manifest missing " + must)
print("verify: original entries untouched; markers ok; classes3=%d classes5=%d libil2cpp_sha256=%s" % (len(zf.read("classes3.dex")), len(c5), hashlib.sha256(lib).hexdigest()[:16]))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
"$PY" - "$WORK/work/final_manifest.txt" <<'PY'
from pathlib import Path
import sys
t = Path(sys.argv[1]).read_text(encoding="utf-8", errors="replace")
for c in ("com.survivor.acecn.starryinit", "com.starry.magic.dkzj.DkzjInitProvider", "com.gorilla.privacystartup.PrivacyStartupActivity", "com.unity3d.player.DxxUnityActivity"):
    if c not in t: raise SystemExit("final manifest missing: " + c)
print("final manifest ok: provider + official activities kept")
PY

echo "[done] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "guard_so_sha256=$(sha256sum "$GUARD_SO" | awk '{print $1}')"
echo "menu_apk_sha256=$(sha256sum "$PAYLOAD" | awk '{print $1}')"
