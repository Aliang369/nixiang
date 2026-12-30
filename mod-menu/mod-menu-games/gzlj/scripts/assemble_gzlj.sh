#!/usr/bin/env bash
# 公主连结 12.6.1 bilibili — ACE 兼容星光版外科组装：官方字节保真 + 薄引导进 classes.dex + XGYX 载荷（pin 在 cargo）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GZLJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$GZLJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="公主连结"
VERSION="12.6.1"
PKG="com.bilibili.priconne"
BASE="$NIXIANG/02_apks/$GAME/公主连结_12.6.1_bilibili_official.apk"
EXPECT_BASE_SHA256="8733bd5bec93a73cc825f71b5763148cb01b3ad5bf5e126b849c7c6e59df06a1"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_gzlj-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_gzlj-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_gzlj-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/gzlj_stage"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -x "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
BOOT="$GZLJ/build/bootstrap/bootstrap.dex"
PAYLOAD="$GZLJ/build/payload/menu.apk"
CARGO="$GZLJ/build/payload/cargo.bin"
PIN="$GZLJ/build/payload/starry_guard_pin.json"
SMALI_DIR="$NIXIANG/01_tools/smali"
for f in "$BASE" "$BOOT" "$PAYLOAD" "$CARGO" "$PIN" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(sha256sum "$BASE" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_BASE_SHA256" ] || { echo "ERROR: base sha256=$GOT != $EXPECT_BASE_SHA256" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work"
mkdir -p "$WORK/work"

echo "[1/7] patch official classes.dex smali (App.onCreate thin call + merged Cargo)"
"$PY" - "$BASE" "$WORK/work/classes.dex" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    open(sys.argv[2], "wb").write(z.read("classes.dex"))
PY
"$JAVA_BIN" -Xmx2g -jar "$SMALI_DIR/baksmali-fat.jar" d "$WORK/work/classes.dex" -o "$WORK/work/smali" -j 4 --debug-info false >/dev/null
"$JAVA_BIN" -Xmx2g -jar "$SMALI_DIR/baksmali-fat.jar" d "$BOOT" -o "$WORK/work/boot_smali" -j 4 --debug-info false >/dev/null
"$PY" - "$WORK/work/smali" "$WORK/work/boot_smali" <<'PY'
import os, shutil, sys
smali, boot_smali = sys.argv[1], sys.argv[2]
p = os.path.join(smali, 'com/bilibili/priconne/App.smali')
t = open(p, encoding='utf-8').read()
if 'GzljCargo' in t: raise SystemExit('App already patched')
anchor = '    invoke-super {p0}, Lcom/ace/gshell/AceApplication;->onCreate()V'
if t.count(anchor) != 1: raise SystemExit('App.onCreate anchor count %d != 1' % t.count(anchor))
call = '    invoke-static {p0}, Lcom/starry/magic/gzlj/GzljCargo;->bootstrap(Landroid/content/Context;)V\n\n'
t = t.replace(anchor, call + anchor, 1)
open(p, 'w', encoding='utf-8').write(t)
print('  App.onCreate: GzljCargo.bootstrap inserted')
copied = 0
for root, _, files in os.walk(boot_smali):
    for f in files:
        if not f.endswith('.smali'): continue
        if not f.startswith('GzljCargo'): continue
        src = os.path.join(root, f)
        rel = os.path.relpath(src, boot_smali)
        dst = os.path.join(smali, rel)
        if os.path.exists(dst): raise SystemExit('cargo class collides with official: ' + rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(src, dst)
        copied += 1
print('  merged cargo smali classes=%d (framework stays in signing block)' % copied)
PY
"$JAVA_BIN" -Xmx2g -jar "$SMALI_DIR/smali-fat.jar" a "$WORK/work/smali" -o "$WORK/work/classes_raw.dex" >/dev/null
"$PY" - "$WORK/work/classes_raw.dex" "$WORK/work/classes_inject.dex" "$WORK/work/classes_stream.deflate" <<'PY'
import sys, zlib, struct, hashlib
raw_path, inject_path, stream_path = sys.argv[1:4]
RAW_SIZE = 12929688
COMP_SIZE = 3701589
d = bytearray(open(raw_path, "rb").read())
if b'Lcom/starry/magic/gzlj/GzljCargo;' not in d: raise SystemExit('merged dex missing GzljCargo')
for bad in (b'Lcom/starry/magic/gzlj/GzljBoot;', b'Lcom/starry/magic/gzlj/GzljPayloadLoader;',
            b'Lcom/starry/magic/gzlj/GzljHooks;', b'Lcom/starry/magic/guard/GuardBoot;',
            b'com.starry.menu.host.GzljOverlayHost;'):
    if bad in d: raise SystemExit('framework class leaked into official dex: ' + bad.decode())
if len(d) > RAW_SIZE: raise SystemExit('smali dex too large: %d > %d' % (len(d), RAW_SIZE))
print('  smali dex=%d pad_zeros=%d' % (len(d), RAW_SIZE - len(d)))
d += b"\0" * (RAW_SIZE - len(d))
struct.pack_into("<I", d, 0x20, RAW_SIZE)
d[12:32] = hashlib.sha1(d[32:]).digest()
struct.pack_into("<I", d, 8, zlib.adler32(d[12:]) & 0xffffffff)
base = bytes(d)
open(inject_path, "wb").write(base)
pad = 0
while pad < RAW_SIZE and base[RAW_SIZE - 1 - pad] == 0: pad += 1
found = False
for level in (5, 6, 8, 9, 4, 3, 2, 1):
    for L in range(0, min(pad, 2000) + 1):
        head = base[:RAW_SIZE - L] if L > 0 else base
        co = zlib.compressobj(level, zlib.DEFLATED, -15)
        out = co.compress(head) + co.flush(zlib.Z_SYNC_FLUSH)
        stored = b"" if L == 0 else (b"\x00" + struct.pack("<HH", L, 0xffff ^ L) + b"\0" * L)
        need = COMP_SIZE - len(out) - len(stored)
        if need >= 5 and need % 5 == 0:
            k = need // 5
            stream = out + stored + b"\x00\x00\x00\xff\xff" * (k - 1) + b"\x01\x00\x00\xff\xff"
            if len(stream) != COMP_SIZE: raise SystemExit('stream length mismatch')
            if zlib.decompress(stream, -15) != base: raise SystemExit('stream inflate mismatch')
            open(stream_path, "wb").write(stream)
            print('  deflate level=%d stored_tail_zeros=%d base=%d empty_blocks=%d stream=%d' % (level, L, len(out) + len(stored), k, len(stream)))
            found = True
            break
    if found: break
if not found: raise SystemExit('cannot fit deflate stream to original compressed size')
PY

echo "[2/7] surgical APK repack (official Manifest/local ZIP metadata kept; NO added ZIP entries)"
cp -f "$BASE" "$UNSIGNED"
(cd "$OUT" && zip -dq "$(basename "$UNSIGNED")" \
  'META-INF/BILIGAME.SF' 'META-INF/BILIGAME.RSA' 'META-INF/MANIFEST.MF' \
  'META-INF/*.SF' 'META-INF/*.RSA' 'META-INF/*.DSA' 'META-INF/*.EC')
"$PY" "$GZLJ/scripts/merge_apk_gzlj.py" --apk "$UNSIGNED" --classes-stream "$WORK/work/classes_stream.deflate" --classes-dex "$WORK/work/classes_inject.dex"

echo "[3/7] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled false \
  --v1-signer-name BILIGAME --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[4/7] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[5/7] verify signature/container/guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n "1,14p"
XGYX_OUT="$("$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX --xor 0xA5)"
echo "$XGYX_OUT"
echo "$XGYX_OUT" | grep -q 'starry_guard_pin.json' || { echo "ERROR: XGYX cargo missing starry_guard_pin.json" >&2; exit 1; }
"$PY" "$GZLJ/scripts/verify_gzlj_guard.py" --apk "$FINAL" --game-dir "$GZLJ" --game-id gzlj --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[6/7] static assertions"
"$PY" - "$BASE" "$FINAL" <<'PY'
import sys, zipfile, hashlib, struct, zlib
base, final = sys.argv[1], sys.argv[2]
def raw_read(path, info):
    with open(path, "rb") as f:
        f.seek(info.header_offset)
        h = f.read(30)
        nl, el = struct.unpack_from("<HH", h, 26)
        f.seek(info.header_offset + 30 + nl + el)
        comp = f.read(info.compress_size)
    return comp if info.compress_type == 0 else zlib.decompress(comp, -15)
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: n.startswith('META-INF/')
base_names = [i.filename for i in zb.infolist()]
final_names = [i.filename for i in zf.infolist()]
base_non_sig = [n for n in base_names if not sig(n)]
final_non_sig = [n for n in final_names if not sig(n)]
if final_non_sig != base_non_sig:
    raise SystemExit('ZIP entry list/order differs from official: extra=%r missing=%r' % (sorted(set(final_non_sig)-set(base_non_sig)), sorted(set(base_non_sig)-set(final_non_sig))))
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n == 'classes.dex': continue
    fi = zf.getinfo(n)
    if (fi.CRC, fi.file_size, fi.compress_size) != (info.CRC, info.file_size, info.compress_size):
        raise SystemExit('official entry ZIP metadata changed: ' + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit('untouched entry changed: ' + n)
    unchanged += 1
for forbidden in ('classes5.dex', 'lib/arm64-v8a/libstarryguard.so', 'lib/x86_64/libstarryguard.so', 'assets/starry_guard_pin.json'):
    if forbidden in final_names: raise SystemExit('forbidden added entry present: ' + forbidden)
ib, iff = zb.getinfo('classes.dex'), zf.getinfo('classes.dex')
if (iff.compress_size, iff.file_size, iff.CRC) != (ib.compress_size, ib.file_size, ib.CRC):
    raise SystemExit('classes.dex ZIP header metadata changed')
c1 = raw_read(final, iff)
if len(c1) != ib.file_size: raise SystemExit('classes.dex inflated size mismatch')
if b'Lcom/starry/magic/gzlj/GzljCargo;' not in c1: raise SystemExit('classes.dex missing GzljCargo')
for bad in (b'Lcom/starry/magic/gzlj/GzljBoot;', b'Lcom/starry/magic/gzlj/GzljPayloadLoader;',
            b'Lcom/starry/magic/gzlj/GzljHooks;', b'Lcom/starry/magic/guard/GuardBoot;',
            b'com.starry.menu.host.GzljOverlayHost;', b'Lcom/starry/magic/yqqs/YqqsCargo;'):
    if bad in c1: raise SystemExit('framework class leaked into official dex: ' + bad.decode())
for bad in (b'GzljInitProvider', b'StarryInitProvider', b'libstarry_magic'):
    if bad in c1: raise SystemExit('classes.dex contains legacy marker ' + bad.decode())
if hashlib.sha256(zb.read('AndroidManifest.xml')).digest() != hashlib.sha256(zf.read('AndroidManifest.xml')).digest():
    raise SystemExit('official AndroidManifest.xml changed')
print('  classes.dex size=%d sha256=%s' % (len(c1), hashlib.sha256(c1).hexdigest()))
print('  classes.dex ZIP headers preserved: csize=%d usize=%d crc=0x%08x' % (iff.compress_size, iff.file_size, iff.CRC))
print('verify: entries=%d identical=%d replaced=[classes.dex] added=[] (META-INF only)' % (len(base_names), unchanged))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
if grep -q 'com.starry.magic.gzlj' "$WORK/work/final_manifest.txt"; then echo "ERROR: manifest must stay official (no starry component)" >&2; exit 1; fi
grep -q 'com.bilibili.priconne.App' "$WORK/work/final_manifest.txt" || { echo "ERROR: official application class missing" >&2; exit 1; }
grep -q 'androidx.core.app.CoreComponentFactory' "$WORK/work/final_manifest.txt" || { echo "ERROR: official factory missing" >&2; exit 1; }

echo "[7/7] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5 -q "$FINAL" 2>/dev/null || md5sum "$FINAL" | awk '{print $1}')"
echo "sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}')"
