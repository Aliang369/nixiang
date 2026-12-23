#!/usr/bin/env bash
# 白银之城 1.0.0.0 — 星光版组包：官方原版 + 私有 bootstrap/hook/menu + Guard v2 + XGYX cargo.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BYZC="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$BYZC/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="白银之城"
VERSION="1.0.0.0"
PKG="com.happyelements.silverpalace"
BASE="$NIXIANG/02_apks/$GAME/白银之城_1.0.0.0_vc52_官方原版.apk"
EXPECT_BASE_MD5="33cb053ca21379723be77389a7da6758"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_vc52_byzc-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_vc52_byzc-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_vc52_byzc-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/byzc_stage"
SMALI="$NIXIANG/01_tools/smali"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -x "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
BOOT="$BYZC/build/bootstrap/bootstrap.dex"
KILLER="$BYZC/build/killer/byzc_signature_killer.dex"
PAYLOAD="$BYZC/build/payload/menu.apk"
GUARD_SO="$BYZC/build/payload/libstarryguard.so"
CARGO="$BYZC/build/payload/cargo.bin"
PIN="$BYZC/build/payload/starry_guard_pin.json"
for f in "$BASE" "$BOOT" "$KILLER" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$APKTOOL_JAR" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5sum "$BASE" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"

echo "[1/7] patch official manifest: add ByzoInitProvider (keep GameApplication + CoreComponentFactory)"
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
if "androidx.core.app.CoreComponentFactory" not in t: raise SystemExit("official CoreComponentFactory missing")
if "com.epicgames.unreal.GameApplication" not in t: raise SystemExit("official GameApplication missing")
if "com.starry.magic.byzc.ByzcInitProvider" in t: raise SystemExit("provider unexpectedly already present")
m = re.search(r"<application\b[^>]*>", t, re.S)
if not m: raise SystemExit("application tag missing")
prov = ('\n        <provider\n'
        '            android:name="com.starry.magic.byzc.ByzcInitProvider"\n'
        '            android:authorities="%s.starryinit"\n'
        '            android:enabled="true"\n'
        '            android:exported="false"\n'
        '            android:initOrder="-1000" />\n') % pkg
t = t[:m.end()] + prov + t[m.end():]
p.write_text(t, encoding="utf-8")
PY
"$JAVA_BIN" -Xmx2g -jar "$APKTOOL_JAR" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY

echo "[1.5/7] patch TapTap web login: Actions\$CN.getAction -> com.taptap21.sdk.action (same as Bing)"
"$PY" - "$BASE" "$WORK/work/classes2_off.dex" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    open(sys.argv[2], "wb").write(z.read("classes2.dex"))
PY
"$JAVA_BIN" -Xmx2g -jar "$SMALI/baksmali-fat.jar" d -o "$WORK/work/c2_smali" "$WORK/work/classes2_off.dex" -j 4 --debug-info false >/dev/null
"$PY" - "$WORK/work/c2_smali/com/taptap/sdk/login/impl/data/model/Actions\$CN.smali" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1]); t = p.read_text(encoding="utf-8")
old = 'const-string v0, "com.taptap.sdk.action"'
new = 'const-string v0, "com.taptap21.sdk.action"'
if t.count(old) != 1: raise SystemExit("Actions$CN action string count %d != 1" % t.count(old))
p.write_text(t.replace(old, new), encoding="utf-8")
print("Actions$CN: com.taptap.sdk.action -> com.taptap21.sdk.action")
PY
"$JAVA_BIN" -Xmx2g -jar "$SMALI/smali-fat.jar" a "$WORK/work/c2_smali" -o "$WORK/work/classes2_patched.dex" >/dev/null
[ -s "$WORK/work/classes2_patched.dex" ] || { echo "ERROR: classes2 patch failed" >&2; exit 1; }

echo "[2/7] merge APK: keep official classes.dex/3 untouched; classes2 patched TapTap web; add classes4(killer), classes5(bootstrap), guard so, pin"
"$PY" "$BYZC/scripts/merge_apk_byzc.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes2 "$WORK/work/classes2_patched.dex" --killer "$KILLER" --bootstrap "$BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

echo "[3/7] zipalign + sign (StarryMagic release)"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[4/7] insert XGYX cargo"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[5/7] verify signature/container/Guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$BYZC" --game-id byzc --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[6/7] static assertions"
"$PY" - "$BASE" "$FINAL" "$PKG" <<'PY'
import sys, zipfile, hashlib
base, final, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: n.startswith("META-INF/")
replaced = {"AndroidManifest.xml", "classes2.dex"}
added_expected = {"classes4.dex", "classes5.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit("missing base entry: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit("untouched entry changed: " + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
if extra != added_expected: raise SystemExit("unexpected added entries: %r" % sorted(extra))
for critical in ("resources.arsc", "lib/arm64-v8a/libUnreal.so", "classes.dex", "classes3.dex"):
    if critical in replaced or critical in extra: raise SystemExit("critical original entry changed: " + critical)
c2 = zf.read("classes2.dex")
if b"com.taptap21.sdk.action" not in c2: raise SystemExit("classes2 missing com.taptap21.sdk.action")
if b"com.taptap.sdk.action" in c2: raise SystemExit("classes2 still contains com.taptap.sdk.action")
c4 = zf.read("classes4.dex"); c5 = zf.read("classes5.dex")
for token in (b"KillerApplication193", b"com.happyelements.silverpalace"):
    if token not in c4: raise SystemExit("classes4 missing " + token.decode())
for token in (b"ByzcInitProvider", b"ByzcPayloadLoader", b"ByzcHooks", b"byzc_app_name", b"GuardBoot", b"GuardEd25519"):
    if token not in c5: raise SystemExit("classes5 missing " + token.decode())
for n in ("classes.dex", "classes2.dex", "classes3.dex", "classes4.dex", "classes5.dex"):
    print("  %s size=%d sha256=%s" % (n, len(zf.read(n)), hashlib.sha256(zf.read(n)).hexdigest()))
print("verify: unchanged=%d replaced=%s added=%s" % (unchanged, sorted(replaced), sorted(extra)))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
grep -q 'com.happyelements.silverpalace.starryinit' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.byzc.ByzcInitProvider' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'androidx.core.app.CoreComponentFactory' "$WORK/work/final_manifest.txt" || { echo "ERROR: CoreComponentFactory missing" >&2; exit 1; }
grep -q 'com.epicgames.unreal.GameApplication' "$WORK/work/final_manifest.txt" || { echo "ERROR: GameApplication missing" >&2; exit 1; }
echo "manifest ok: provider added; official GameApplication/CoreComponentFactory kept"

echo "[7/7] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5sum "$FINAL" | awk '{print $1}')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "hook_so_md5=$(md5sum "$BYZC/build/payload/libbyzc_hook.so" | awk '{print $1}')"
echo "menu_apk_md5=$(md5sum "$PAYLOAD" | awk '{print $1}')"
