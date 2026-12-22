#!/usr/bin/env bash
# 月圆之夜 1.6.30.5 — 星光版外科组装 + 签名 + XGYX 载荷（新 mod-menu 私有工程 yyzy）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YYZY="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YYZY/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="月圆之夜"
VERSION="1.6.30.5"
PKG="com.ztgame.yyzy"
BASE="$NIXIANG/02_apks/$GAME/月圆之夜_${VERSION}_vc415_official.apk"
EXPECT_BASE_MD5="c4b056c67da85576d03a1958319c11f0"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_vc415_yyzy-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_vc415_yyzy-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_vc415_yyzy-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/yyzy_stage"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -x "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
DEX3="$YYZY/build/bootstrap/classes3.dex"
PAYLOAD="$YYZY/build/payload/menu.apk"
GUARD_SO="$YYZY/build/payload/libstarryguard.so"
CARGO="$YYZY/build/payload/cargo.bin"
PIN="$YYZY/build/payload/starry_guard_pin.json"
for f in "$BASE" "$DEX3" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$APKTOOL_JAR" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5sum "$BASE" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"

echo "[1/7] manifest provider injection"
"$PY" - "$BASE" "$WORK/work/mini.apk" <<'PY'
import sys, zipfile
keep = ("AndroidManifest.xml", "resources.arsc", "classes.dex")
zin = zipfile.ZipFile(sys.argv[1]); zout = zipfile.ZipFile(sys.argv[2], "w")
for info in zin.infolist():
    name = info.filename
    if name not in keep and not name.startswith("res/"):
        continue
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
if "androidx.core.app.CoreComponentFactory" not in t: raise SystemExit("official CoreComponentFactory missing")
if "com.ztgame.ztgameframework.ZTApplication" not in t: raise SystemExit("official ZTApplication missing")
if "com.starry.magic.yyzy.YyzyInitProvider" in t: raise SystemExit("provider already present")
m = re.search(r"<application\b[^>]*>", t, re.S)
if not m: raise SystemExit("application tag missing")
prov = ('\n        <provider\n'
        '            android:name="com.starry.magic.yyzy.YyzyInitProvider"\n'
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

echo "[2/7] merge APK (official classes.dex/classes2.dex kept + classes3 bootstrap + Guard + pin)"
"$PY" "$YYZY/scripts/merge_apk_yyzy.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --bootstrap "$DEX3" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

echo "[3/7] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[4/7] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[5/7] verify signature/container/guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n "1,14p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$YYZY" --game-id yyzy --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[6/7] static assertions"
"$PY" - "$BASE" "$FINAL" <<'PY'
import sys, zipfile, hashlib
base, final = sys.argv[1], sys.argv[2]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: n.startswith("META-INF/")
replaced = {"AndroidManifest.xml"}
added_expected = {"classes3.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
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
c3 = zf.read("classes3.dex")
for token in (b"YyzyInitProvider", b"YyzyPayloadLoader", b"YyzyHooks", b"yyzy_app_name", b"GuardBoot", b"GuardEd25519"):
    if token not in c3: raise SystemExit("classes3 missing " + token.decode())
for bad in (b"SignSpoof", b"StarryInitProvider", b"libstarry_magic"):
    if bad in c3: raise SystemExit("classes3 contains legacy marker " + bad.decode())
for n in ("classes.dex", "classes2.dex", "classes3.dex"):
    print("  %s size=%d sha256=%s" % (n, len(zf.read(n)), hashlib.sha256(zf.read(n)).hexdigest()))
print("verify: unchanged=%d replaced=%s added=%s" % (unchanged, sorted(replaced), sorted(extra)))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
grep -q 'com.ztgame.yyzy.starryinit' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.yyzy.YyzyInitProvider' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'com.ztgame.ztgameframework.ZTApplication' "$WORK/work/final_manifest.txt" || { echo "ERROR: official application class missing" >&2; exit 1; }
grep -q 'androidx.core.app.CoreComponentFactory' "$WORK/work/final_manifest.txt" || { echo "ERROR: official factory changed" >&2; exit 1; }

echo "[7/7] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5sum "$FINAL" | awk '{print $1}')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "hook_so_md5=$(md5sum "$YYZY/build/payload/libyyzy_hook.so" | awk '{print $1}')"
echo "menu_apk_md5=$(md5sum "$PAYLOAD" | awk '{print $1}')"
