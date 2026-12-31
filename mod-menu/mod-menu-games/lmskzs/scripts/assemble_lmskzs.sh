#!/usr/bin/env bash
# 绿梦 1.2.4 TapTap 官方原版 → 新 mod-menu 私有工程外科组装、签名、XGYX、Guard release verify。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
LMSKZS="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$LMSKZS/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="绿梦"
VERSION="1.2.4"
PKG="com.zhuziplay.lvmengnew.op"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_taptap_official.apk"
EXPECT_BASE_MD5="903193ae9a648f49beefce444e58205b"
EXPECT_BASE_SHA256="76c4dcbe7b597822f4310070bee25d75f088df6a503613788e514730b14f56eb"
OUT="$NIXIANG/08_output/$GAME"
FINAL="$OUT/${GAME}_${VERSION}_lmskzs-releaseSigned.apk"
UNSIGNED="$OUT/${GAME}_${VERSION}_lmskzs-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_lmskzs-signed.apk"
WORK="$NIXIANG/13_scratch/lmskzs124_stage"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$LMSKZS/build/bootstrap/classes4.dex"
DEX2="$LMSKZS/build/patched/out_classes2.dex"
PAYLOAD="$LMSKZS/build/payload/menu.apk"
GUARD_SO="$LMSKZS/build/payload/libstarryguard.so"
HOOK_SO="$LMSKZS/build/payload/liblmskzs_hook.so"
CARGO="$LMSKZS/build/payload/cargo.bin"
PIN="$LMSKZS/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$DEX2" "$PAYLOAD" "$GUARD_SO" "$HOOK_SO" "$CARGO" "$PIN" "$APKTOOL_JAR" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT_MD5="$(md5sum "$BASE" | awk '{print $1}')"
[ "$GOT_MD5" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT_MD5 != $EXPECT_BASE_MD5" >&2; exit 1; }
GOT_SHA="$(sha256sum "$BASE" | awk '{print $1}')"
[ "$GOT_SHA" = "$EXPECT_BASE_SHA256" ] || { echo "ERROR: base sha256=$GOT_SHA != $EXPECT_BASE_SHA256" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"

echo "[1/8] manifest provider (first child; official Application/Factory kept)"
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
if "com.bamboo.game.GameApplication" not in t: raise SystemExit("official Application baseline missing: com.bamboo.game.GameApplication")
if "androidx.core.app.CoreComponentFactory" not in t: raise SystemExit("official manifest baseline missing: CoreComponentFactory")
if "com.starry.magic.lmskzs.LmskzsInitProvider" in t: raise SystemExit("provider unexpectedly already present")
m = re.search(r"<application\b[^>]*>", t, re.S)
if not m: raise SystemExit("application tag missing")
if 'android:name="com.bamboo.game.GameApplication"' not in m.group(0): raise SystemExit("official application name missing on <application>")
prov = ('\n        <provider\n'
        '            android:name="com.starry.magic.lmskzs.LmskzsInitProvider"\n'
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

echo "[2/8] merge APK (replace Manifest + classes2.dex; add classes4 bootstrap + Guard so + pin + fg_orig.apk)"
"$PY" "$LMSKZS/scripts/merge_apk_lmskzs.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --dex2 "$DEX2" --bootstrap "$D8_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" \
  --fg-orig "$BASE" --out "$UNSIGNED"

echo "[3/8] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[4/8] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[5/8] verify signature/container/Guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$LMSKZS" --game-id lmskzs --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[6/8] static assertions"
"$PY" - "$BASE" "$FINAL" "$PIN" "$GUARD_SO" <<'PY'
import sys, zipfile, hashlib, re
base, final, pin_path, guard_path = sys.argv[1:5]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: bool(re.match(r'^META-INF/(?:MANIFEST\.MF|.*\.(?:SF|RSA|DSA|EC))$', n, re.I))
replaced = {'AndroidManifest.xml', 'classes2.dex'}
added_expected = {'classes4.dex', 'lib/arm64-v8a/libstarryguard.so', 'assets/starry_guard_pin.json', 'assets/lvmeng/fg_orig.apk'}
def esha(z, n):
    h = hashlib.sha256()
    with z.open(n) as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit('missing base entry: ' + n)
    if esha(zb, n) != esha(zf, n): raise SystemExit('untouched entry changed: ' + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
if extra != added_expected: raise SystemExit('unexpected added entries: %r' % sorted(extra))
for critical in ('resources.arsc', 'lib/arm64-v8a/libil2cpp.so', 'assets/bin/Data/Managed/Metadata/global-metadata.dat', 'lib/arm64-v8a/libunity.so', 'lib/arm64-v8a/libFairGuard.so'):
    if critical in replaced or critical in extra: raise SystemExit('critical original entry changed: ' + critical)
c4 = zf.read('classes4.dex')
for token in (b'LmskzsInitProvider', b'LmskzsPayloadLoader', b'LmskzsHooks', b'lmskzs_app_name', b'GuardBoot', b'GuardEd25519'):
    if token not in c4: raise SystemExit('classes4 missing ' + token.decode())
for bad in (b'SignSpoof', b'StarryInitProvider', b'libstarry_magic', b'Yimo', b'Kyzt'):
    if bad in c4: raise SystemExit('classes4 contains legacy/other-game marker ' + bad.decode())
c2 = zf.read('classes2.dex')
for token in (b'TapSignKit', b'GatekeeperRepository', b'dbcb6bbc8cfbef125cb598fb862e207a'):
    if token not in c2: raise SystemExit('classes2 missing ' + token.decode())
if zf.getinfo('assets/lvmeng/fg_orig.apk').compress_type != zipfile.ZIP_STORED: raise SystemExit('fg_orig.apk must be STORED')
if esha(zf, 'assets/lvmeng/fg_orig.apk') != hashlib.sha256(open(base, 'rb').read()).hexdigest(): raise SystemExit('fg_orig.apk != official base')
if zf.read('assets/starry_guard_pin.json') != open(pin_path, 'rb').read(): raise SystemExit('pin entry != pin file')
if zf.read('lib/arm64-v8a/libstarryguard.so') != open(guard_path, 'rb').read(): raise SystemExit('guard so != file')
if 'lib/arm64-v8a/liblmskzs_hook.so' in zf.namelist(): raise SystemExit('unexpected top-level hook so')
for n in ('classes2.dex', 'classes4.dex'):
    print('  %s size=%d sha256=%s' % (n, len(zf.read(n)), hashlib.sha256(zf.read(n)).hexdigest()))
print('verify: unchanged=%d replaced=%s added=%s' % (unchanged, sorted(replaced), sorted(extra)))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
grep -q 'com.zhuziplay.lvmengnew.op.starryinit' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.lmskzs.LmskzsInitProvider' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
grep -q 'androidx.core.app.CoreComponentFactory' "$WORK/work/final_manifest.txt" || { echo "ERROR: official factory unexpectedly changed" >&2; exit 1; }
grep -q 'com.bamboo.game.GameApplication' "$WORK/work/final_manifest.txt" || { echo "ERROR: official Application missing" >&2; exit 1; }
"$PY" - "$WORK/work/final_manifest.txt" <<'PY'
import sys
t = open(sys.argv[1], encoding='utf-8', errors='replace').read()
i = t.find('com.starry.magic.lmskzs.LmskzsInitProvider')
for other in ('com.taptap.sdk.kit.internal.TapTapKitInitProvider', 'com.taptap.sdk.themis.lite.ThemisProvider', 'androidx.startup.InitializationProvider'):
    j = t.find(other)
    if j >= 0 and i > j: raise SystemExit('LmskzsInitProvider is not before ' + other)
print('manifest order PASS: LmskzsInitProvider first')
PY
echo "manifest ok: provider + official Application + official appComponentFactory kept"

echo "[7/8] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5sum "$FINAL" | awk '{print $1}')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "hook_so_md5=$(md5sum "$HOOK_SO" | awk '{print $1}')"
echo "menu_apk_md5=$(md5sum "$PAYLOAD" | awk '{print $1}')"
