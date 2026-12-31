#!/usr/bin/env bash
# 蔚蓝档案 3.0.2 — ACE 兼容星光版外科组装：官方字节保真 + classes2.dex 等长原位薄引导 + XGYX 载荷（pin 在 cargo）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WLDA="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$WLDA/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
export PYTHONUTF8=1
GAME="蔚蓝档案"
VERSION="3.0.2"
PKG="com.RoamingStar.BlueArchive"
BASE="$NIXIANG/02_apks/$GAME/official_3.0.2/base.apk"
EXPECT_BASE_SHA256="75dc698b42a6476b609c2779a6eecddeba1f3dc688b5e6e6258843ef963c13f3"
OUT="$NIXIANG/08_output/$GAME"
WORK="$NIXIANG/13_scratch/wlda_stage"
UNSIGNED="$WORK/work/wlda-unsigned.apk"
SIGNED="$WORK/work/wlda-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_wlda-releaseSigned.apk"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
BOOT="$WLDA/build/bootstrap/bootstrap.dex"
PAYLOAD="$WLDA/build/payload/menu.apk"
CARGO="$WLDA/build/payload/cargo.bin"
PIN="$WLDA/build/payload/starry_guard_pin.json"
SMALI_DIR="$NIXIANG/01_tools/smali"
for f in "$BASE" "$BOOT" "$PAYLOAD" "$CARGO" "$PIN" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(sha256sum "$BASE" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_BASE_SHA256" ] || { echo "ERROR: base sha256=$GOT != $EXPECT_BASE_SHA256" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work"
mkdir -p "$WORK/work"

echo "[1/7] patch official classes2.dex smali (TechApplication.onCreate thin call + merged WldaCargo)"
"$PY" - "$BASE" "$WORK/work/classes2.dex" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    open(sys.argv[2], "wb").write(z.read("classes2.dex"))
PY
"$JAVA_BIN" -Xmx2g -jar "$SMALI_DIR/baksmali-fat.jar" d "$WORK/work/classes2.dex" -o "$WORK/work/smali" -j 4 --debug-info false >/dev/null
"$JAVA_BIN" -Xmx2g -jar "$SMALI_DIR/baksmali-fat.jar" d "$BOOT" -o "$WORK/work/boot_smali" -j 4 --debug-info false >/dev/null
"$PY" - "$WORK/work/smali" "$WORK/work/boot_smali" <<'PY'
import os, shutil, sys
smali, boot_smali = sys.argv[1], sys.argv[2]
p = os.path.join(smali, 'com/tech/core/TechApplication.smali')
t = open(p, encoding='utf-8').read()
if 'WldaCargo' in t: raise SystemExit('TechApplication already patched')
anchor = '    invoke-super {p0}, Lcom/ace/gshell/AceApplication;->onCreate()V'
if t.count(anchor) != 1: raise SystemExit('TechApplication.onCreate anchor count %d != 1' % t.count(anchor))
call = '    invoke-static {p0}, Lcom/starry/magic/wlda/WldaCargo;->bootstrap(Landroid/content/Context;)V\n\n'
t = t.replace(anchor, call + anchor, 1)
open(p, 'w', encoding='utf-8', newline='\n').write(t)
print('  TechApplication.onCreate: WldaCargo.bootstrap inserted')
copied = 0
for root, _, files in os.walk(boot_smali):
    for f in files:
        if not f.endswith('.smali'): continue
        if not f.startswith('WldaCargo'): continue
        src = os.path.join(root, f)
        rel = os.path.relpath(src, boot_smali)
        if not rel.replace('\\', '/').startswith('com/starry/magic/wlda/WldaCargo'):
            raise SystemExit('unexpected boot class selected: ' + rel)
        dst = os.path.join(smali, rel)
        if os.path.exists(dst): raise SystemExit('cargo class collides with official: ' + rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(src, dst)
        copied += 1
if copied < 1: raise SystemExit('no WldaCargo smali copied')
print('  merged cargo smali classes=%d (framework stays in signing block)' % copied)
PY
"$JAVA_BIN" -Xmx2g -jar "$SMALI_DIR/smali-fat.jar" a "$WORK/work/smali" -o "$WORK/work/classes_raw.dex" >/dev/null
"$PY" - "$WORK/work/classes_raw.dex" "$WORK/work/classes_inject.dex" "$WORK/work/classes_stream.deflate" <<'PY'
import sys, zlib, struct, hashlib
raw_path, inject_path, stream_path = sys.argv[1:4]
RAW_SIZE = 10158904
COMP_SIZE = 3814974
d = bytearray(open(raw_path, "rb").read())
if b'Lcom/starry/magic/wlda/WldaCargo;' not in d: raise SystemExit('merged dex missing WldaCargo')
for bad in (b'Lcom/starry/magic/wlda/WldaBoot;', b'Lcom/starry/magic/wlda/WldaPayloadLoader;',
            b'Lcom/starry/magic/wlda/WldaHooks;', b'Lcom/starry/magic/guard/GuardBoot;',
            b'com.starry.menu.host.WldaOverlayHost;'):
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
(cd "$WORK/work" && zip -dq "$(basename "$UNSIGNED")" \
  'META-INF/BACN.SF' 'META-INF/BACN.RSA' 'META-INF/MANIFEST.MF')
"$PY" "$WLDA/scripts/merge_apk_wlda.py" --apk "$UNSIGNED" --classes-stream "$WORK/work/classes_stream.deflate" --classes-dex "$WORK/work/classes_inject.dex"

echo "[3/7] zipalign + sign (v1+v2, v3 disabled; signer alias stem BACN)"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled false \
  --v1-signer-name BACN --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[4/7] insert XGYX cargo (XOR 0xA5)"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[5/7] verify signature/container/guard (public guard_build.py verify --release --no-v3)"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX --xor 0xA5 > "$WORK/work/xgyx_verify.txt"
cat "$WORK/work/xgyx_verify.txt"
grep -q 'starry_guard_pin.json' "$WORK/work/xgyx_verify.txt" || { echo "ERROR: XGYX cargo missing pin" >&2; exit 1; }
grep -q 'framework.dex' "$WORK/work/xgyx_verify.txt" || { echo "ERROR: XGYX cargo missing framework.dex" >&2; exit 1; }
grep -q 'libwlda_hook-arm64-v8a.so' "$WORK/work/xgyx_verify.txt" || { echo "ERROR: XGYX cargo missing hook" >&2; exit 1; }
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify \
  --apk "$FINAL" --game-dir "$WLDA" --game-id wlda --package "$PKG" \
  --release --apksigner "$NIXIANG_APKSIGNER" --no-v3 | tee "$WORK/work/guard_verify.json"

echo "[6/7] static byte-fidelity & forbidden-string assertions"
"$PY" - "$BASE" "$FINAL" "$WORK/work/classes_stream.deflate" "$WORK/work/classes_inject.dex" "$PAYLOAD" <<'PY'
import sys, zipfile, hashlib, struct, zlib
base, final, stream_path, dex_path, menu_apk = sys.argv[1:6]
raw_stream = open(stream_path, 'rb').read()
raw_dex = open(dex_path, 'rb').read()
SIG3 = {'META-INF/BACN.SF', 'META-INF/BACN.RSA', 'META-INF/MANIFEST.MF'}

def comp_bytes(path, info):
    with open(path, 'rb') as f:
        f.seek(info.header_offset)
        h = f.read(30)
        nl, el = struct.unpack_from('<HH', h, 26)
        # local header crc/csize/usize must match central values
        lcrc, lcsize, lusize = struct.unpack_from('<III', h, 14)
        if (lcrc, lcsize, lusize) != (info.CRC, info.compress_size, info.file_size):
            raise SystemExit('local header fields differ from central for ' + info.filename)
        f.seek(info.header_offset + 30 + nl + el)
        return f.read(info.compress_size)

zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
base_non_sig = [i.filename for i in zb.infolist() if i.filename not in SIG3]
final_non_sig = [i.filename for i in zf.infolist() if i.filename not in SIG3]
if base_non_sig != final_non_sig:
    raise SystemExit('non-signature ZIP entry list/order changed: base=%d final=%d' % (len(base_non_sig), len(final_non_sig)))

unchanged = 0
for n in base_non_sig:
    if n == 'classes2.dex': continue
    ib, iff = zb.getinfo(n), zf.getinfo(n)
    if (ib.CRC, ib.file_size, ib.compress_size, ib.compress_type) != (iff.CRC, iff.file_size, iff.compress_size, iff.compress_type):
        raise SystemExit('ZIP metadata changed for untouched entry: ' + n)
    if comp_bytes(base, ib) != comp_bytes(final, iff):
        raise SystemExit('compressed stream changed for untouched entry: ' + n)
    unchanged += 1

# Also META-INF non-signature files (version files, app-metadata.properties, etc.) unchanged
for i in zb.infolist():
    n = i.filename
    if n in SIG3 or not n.startswith('META-INF/'): continue
    if n not in zf.namelist(): raise SystemExit('META-INF non-sig entry missing: ' + n)
    if comp_bytes(base, i) != comp_bytes(final, zf.getinfo(n)):
        raise SystemExit('META-INF non-sig entry changed: ' + n)

# classes2.dex exact stream identity + inflated content
ic2_b, ic2_f = zb.getinfo('classes2.dex'), zf.getinfo('classes2.dex')
if (ic2_b.compress_size, ic2_b.file_size, ic2_b.CRC) != (ic2_f.compress_size, ic2_f.file_size, ic2_f.CRC):
    raise SystemExit('classes2.dex ZIP header metadata changed')
if comp_bytes(final, ic2_f) != raw_stream:
    raise SystemExit('classes2.dex raw deflate stream in final != generated stream')
if zlib.decompress(raw_stream, -15) != raw_dex:
    raise SystemExit('classes2.dex stream inflate != padded dex')
if hashlib.sha256(zlib.decompress(comp_bytes(final, ic2_f), -15)).digest() != hashlib.sha256(raw_dex).digest():
    raise SystemExit('classes2 inflated mismatch')
c2 = raw_dex
if b'Lcom/starry/magic/wlda/WldaCargo;' not in c2: raise SystemExit('classes2 missing WldaCargo')
for bad in (b'Lcom/starry/magic/wlda/WldaBoot;', b'Lcom/starry/magic/wlda/WldaPayloadLoader;',
            b'Lcom/starry/magic/wlda/WldaHooks;', b'Lcom/starry/magic/wlda/WldaResourceContext;',
            b'Lcom/starry/magic/guard/GuardBoot;', b'com.starry.menu.host.WldaOverlayHost;',
            b'WldaInitProvider', b'StarryInitProvider', b'libstarry_magic'):
    if bad in c2: raise SystemExit('forbidden class/marker in classes2: ' + bad.decode())

for forbidden in ('classes3.dex', 'lib/arm64-v8a/libstarryguard.so', 'lib/x86_64/libstarryguard.so',
                  'lib/arm64-v8a/libwlda_hook.so', 'lib/x86_64/libwlda_hook.so', 'assets/starry_guard_pin.json'):
    if forbidden in zf.namelist(): raise SystemExit('forbidden added ZIP entry present: ' + forbidden)

# Forbidden release strings across raw-decompressed dex in APK (not relying on unzip CRC check)
forbidden_needles = [b'DIAG_ONLY', b'--ez starry', b'MOD_DIAG', b'starry_debug', b'starry_diag', b'starry_selftest', b'TEMP_DEBUG']
scanned_dex = 0
for i in zf.infolist():
    if i.filename.startswith('classes') and i.filename.endswith('.dex'):
        raw = zlib.decompress(comp_bytes(final, i), -15) if i.compress_type == 8 else comp_bytes(final, i)
        for nd in forbidden_needles:
            if nd in raw: raise SystemExit('forbidden string %r in %s' % (nd, i.filename))
        scanned_dex += 1
assert scanned_dex == 2, 'expected 2 dex in final, got %d' % scanned_dex
# Also scan payload menu.apk classes.dex
with zipfile.ZipFile(menu_apk) as mz:
    for n in mz.namelist():
        if n.endswith('.dex'):
            b = mz.read(n)
            for nd in forbidden_needles:
                if nd in b: raise SystemExit('forbidden string %r in payload menu.apk %s' % (nd, n))
print('verify: non-META-INF-non-classes2 byte-identical=%d, classes.dex unchanged, Manifest/resources.arsc/lib all unchanged, replaced=[classes2.dex], added=[]' % unchanged)
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
if grep -q 'com.starry' "$WORK/work/final_manifest.txt"; then echo "ERROR: manifest contains starry component" >&2; exit 1; fi
grep -q 'com.tech.core.TechApplication' "$WORK/work/final_manifest.txt" || { echo "ERROR: official application class missing" >&2; exit 1; }
grep -q 'androidx.core.app.CoreComponentFactory' "$WORK/work/final_manifest.txt" || { echo "ERROR: official factory missing" >&2; exit 1; }

echo "[7/7] summary"
"$PY" - "$FINAL" <<'PY'
import sys, hashlib, os
p = sys.argv[1]
d = open(p, 'rb').read()
print('out=' + p)
print('size=%d' % len(d))
print('md5=' + hashlib.md5(d).hexdigest())
print('sha256=' + hashlib.sha256(d).hexdigest())
PY
