#!/usr/bin/env bash
# 元气骑士 8.9.0 — ACE 兼容星光版外科组装：官方字节保真 + 薄引导进 classes.dex + PPKD 载荷（pin 在 cargo）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
YQQS="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$YQQS/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="元气骑士"
VERSION="8.9.0"
PKG="com.ChillyRoom.DungeonShooter"
BASE="$NIXIANG/02_apks/$GAME/元气骑士_8.9.0_TapTap_原版_base.apk"
EXPECT_BASE_MD5="876c1823067d6ce76842e3386fe4ca8a"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_yqqs-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_yqqs-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_yqqs-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/yqqs_stage"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -x "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
BOOT="$YQQS/build/bootstrap/bootstrap.dex"
PAYLOAD="$YQQS/build/payload/menu.apk"
GUARD_SO="$YQQS/build/payload/libstarryguard.so"
CARGO="$YQQS/build/payload/cargo.bin"
PIN="$YQQS/build/payload/starry_guard_pin.json"
SMALI_DIR="$NIXIANG/01_tools/smali"
KILLER_SCRIPT="$NIXIANG/mod菜单/starry-mod-menu/scripts/endfield_killer_dex_1.7.2.sh"
KILLER_SMALI_SRC="$NIXIANG/04_scripts/嘟嘟脸恶作剧/assets/dudl_killer_smali"
OFFICIAL_CERT_MD5="ec8fa0daa69e8ffb4109b4fa6401f121"
for f in "$BASE" "$BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$AAPT2" "$KILLER_SCRIPT"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5 -q "$BASE" 2>/dev/null || md5sum "$BASE" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work"
mkdir -p "$WORK/work"

echo "[1/7] patch official classes.dex smali (BasePlayerApplication.onCreate thin call + merged bootstrap)"
"$PY" - "$BASE" "$WORK/work/classes.dex" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    open(sys.argv[2], "wb").write(z.read("classes.dex"))
PY
"$JAVA_BIN" -Xmx2g -jar "$SMALI_DIR/baksmali-fat.jar" d "$WORK/work/classes.dex" -o "$WORK/work/smali" -j 4 --debug-info false >/dev/null
"$JAVA_BIN" -Xmx2g -jar "$SMALI_DIR/baksmali-fat.jar" d "$BOOT" -o "$WORK/work/boot_smali" -j 4 --debug-info false >/dev/null
echo "  bake signature killer (KillerApplication193, pkg=$PKG, official cert $OFFICIAL_CERT_MD5)"
# killer 合进 boot_smali（= 签名块内 framework dex 的来源），不进官方 classes.dex。
# 注意：killer 由 pack_payload 阶段烘焙进 framework.dex；此处只对官方 dex 做薄调用注入。
if [ "${YQQS_KILLER_IN_ASSEMBLE:-0}" = "1" ]; then
  JAVA_HOME="$NIXIANG_JAVA17" PYTHON="$PY" bash "$KILLER_SCRIPT" --pkg "$PKG" --base-apk "$BASE" --expect-cert-md5 "$OFFICIAL_CERT_MD5" \
    --smali-src "$KILLER_SMALI_SRC" --merge-into "$WORK/work/boot_smali" --out "$WORK/work/killer.dex" > "$WORK/work/killer_bake.log" 2>&1 || { cat "$WORK/work/killer_bake.log"; exit 1; }
  tail -2 "$WORK/work/killer_bake.log"
fi
"$PY" - "$WORK/work/smali" "$WORK/work/boot_smali" <<'PY'
import os, shutil, sys
smali, boot_smali = sys.argv[1], sys.argv[2]
p = os.path.join(smali, 'com/chillyroomsdk/sdkbridge/BasePlayerApplication.smali')
t = open(p, encoding='utf-8').read()
if 'YqqsBoot' in t: raise SystemExit('BasePlayerApplication already patched')
anchor = '    invoke-super {p0}, Lcom/ace/gshell/AceApplication;->onCreate()V'
if t.count(anchor) != 1: raise SystemExit('BasePlayerApplication onCreate anchor count %d != 1' % t.count(anchor))
# 注入官方 dex 的只有 Cargo 加载器一个类（框架类全在签名块的独立 framework dex 内）
call = '    invoke-static {p0}, Lcom/starry/magic/yqqs/YqqsCargo;->bootstrap(Landroid/content/Context;)V\n\n'
t = t.replace(anchor, call + anchor, 1)

# attachBaseContext 早于 onCreate：ACE 在 invoke-super AceApplication.attachBaseContext 里
# 加载 libtprt 并做校验。签名 killer 必须在这里就装上，否则游戏在 onCreate 之前读到真实证书。
abc_anchor = '    invoke-super {p0, p1}, Lcom/ace/gshell/AceApplication;->attachBaseContext(Landroid/content/Context;)V'
if t.count(abc_anchor) != 1: raise SystemExit('attachBaseContext anchor count %d != 1' % t.count(abc_anchor))
# 注意：attachBaseContext 的 p0 在此刻尚未绑定 base（invoke-super 还没执行），
# 取 getApplicationInfo() 会 NPE；必须传入参 p1。
abc_call = '    invoke-static {p1}, Lcom/starry/magic/yqqs/YqqsCargo;->mountEarly(Landroid/content/Context;)V\n\n'
t = t.replace(abc_anchor, abc_call + abc_anchor, 1)
open(p, 'w', encoding='utf-8').write(t)
print('  BasePlayerApplication.onAttachBaseContext: YqqsCargo.mountEarly inserted')
print('  BasePlayerApplication.onCreate: YqqsCargo.bootstrap inserted')
# 只把 YqqsCargo 加载器合进官方 dex；其余框架类走签名块内的 framework dex（不合并）
copied = 0
for root, _, files in os.walk(boot_smali):
    for f in files:
        if not f.endswith('.smali'): continue
        if not f.startswith('YqqsCargo'): continue
        src = os.path.join(root, f)
        rel = os.path.relpath(src, boot_smali)
        dst = os.path.join(smali, rel)
        if os.path.exists(dst): raise SystemExit('cargo class collides with official: ' + rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(src, dst)
        copied += 1
print('  merged cargo smali classes=%d (framework stays in signing block)' % copied)
for root, _, files in os.walk(boot_smali):
    for f in files:
        if 'YqqsInitProvider' in f: raise SystemExit('YqqsInitProvider should not be in bootstrap')
PY
"$JAVA_BIN" -Xmx2g -jar "$SMALI_DIR/smali-fat.jar" a "$WORK/work/smali" -o "$WORK/work/classes_raw.dex" >/dev/null
"$PY" - "$WORK/work/classes_raw.dex" "$WORK/work/classes_inject.dex" "$WORK/work/classes_stream.deflate" <<'PY'
import sys, zlib, struct, hashlib
raw_path, inject_path, stream_path = sys.argv[1:4]
RAW_SIZE = 8630644
COMP_SIZE = 3471478
d = bytearray(open(raw_path, "rb").read())
# 合并进官方 dex 的只应有 Cargo 加载器；框架类必须**不在**官方 dex 里
if b'Lcom/starry/magic/yqqs/YqqsCargo;' not in d: raise SystemExit('merged dex missing YqqsCargo')
for bad in (b'Lcom/starry/magic/yqqs/YqqsBoot;', b'Lcom/starry/magic/yqqs/YqqsPayloadLoader;',
            b'Lcom/starry/magic/yqqs/UiBridge;', b'Lcom/starry/magic/guard/GuardBoot;',
            b'Lbin/mt/signature/KillerApplication193;'):
    if bad in d: raise SystemExit('framework class leaked into official dex: ' + bad.decode())
if b'YqqsInitProvider' in d: raise SystemExit('merged dex still contains YqqsInitProvider')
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
# 只删官方签名文件（CHILLYRO.SF/.RSA/MANIFEST.MF），保留其余 49 个 META-INF 条目
# （含 com.android.games.engine.build_fingerprint、services/、androidx.*.version）。
# 之前用 'META-INF/*' 整目录删除会让包内条目数与官方不符（6642 -> 6593），游戏侧判非法包体。
(cd "$OUT" && zip -dq "$(basename "$UNSIGNED")" \
  'META-INF/CHILLYRO.SF' 'META-INF/CHILLYRO.RSA' 'META-INF/MANIFEST.MF' \
  'META-INF/*.SF' 'META-INF/*.RSA' 'META-INF/*.DSA' 'META-INF/*.EC')
"$PY" "$YQQS/scripts/merge_apk_yqqs.py" --apk "$UNSIGNED" --classes-stream "$WORK/work/classes_stream.deflate" --classes-dex "$WORK/work/classes_inject.dex"

echo "[3/7] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
# 签名形态必须与官方底包一致：官方是 v1+v2（无 v3）、v1 signer name CHILLYRO。
# 实测（2026-12-27 三包对照）：只要包内带 v3 签名块，游戏即报「非法包体」；
# 证书是谁的无关（官方证书之外的 Starry 证书在 v1+v2 形态下同样不弹）。
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled false \
  --v1-signer-name CHILLYRO --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[4/7] insert PPKD"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id PPKD --value "$CARGO"

echo "[5/7] verify signature/container/guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n "1,14p"
XGYX_OUT="$("$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id PPKD --xor 0xA5)"
echo "$XGYX_OUT"
echo "$XGYX_OUT" | grep -q 'starry_guard_pin.json' || { echo "ERROR: PPKD cargo missing starry_guard_pin.json" >&2; exit 1; }
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$YQQS" --game-id yqqs --package "$PKG" --release --no-v3 --apksigner "$NIXIANG_APKSIGNER"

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
for forbidden in ('classes7.dex', 'lib/arm64-v8a/libstarryguard.so', 'assets/starry_guard_pin.json'):
    if forbidden in final_names: raise SystemExit('forbidden added entry present: ' + forbidden)
ib, iff = zb.getinfo('classes.dex'), zf.getinfo('classes.dex')
if (iff.compress_size, iff.file_size, iff.CRC) != (ib.compress_size, ib.file_size, ib.CRC):
    raise SystemExit('classes.dex ZIP header metadata changed')
c1 = raw_read(final, iff)
if len(c1) != ib.file_size: raise SystemExit('classes.dex inflated size mismatch')
# 最终包校验：官方 classes.dex 内只应有 Cargo；框架类必须在签名块的 framework dex 里
if b'Lcom/starry/magic/yqqs/YqqsCargo;' not in c1: raise SystemExit('classes.dex missing YqqsCargo')
for bad in (b'Lcom/starry/magic/yqqs/YqqsBoot;', b'Lcom/starry/magic/yqqs/YqqsPayloadLoader;',
            b'Lcom/starry/magic/yqqs/YqqsHooks;', b'Lcom/starry/magic/guard/GuardBoot;',
            b'com.starry.menu.host.YqqsOverlayHost', b'Lcom/starry/magic/yqqs/UiBridge;',
            b'Lbin/mt/signature/KillerApplication193;'):
    if bad in c1: raise SystemExit('framework class leaked into official dex: ' + bad.decode())
for bad in (b'YqqsInitProvider', b'SignSpoof', b'StarryInitProvider', b'libstarry_magic'):
    if bad in c1: raise SystemExit('classes.dex contains legacy marker ' + bad.decode())
if hashlib.sha256(zb.read('AndroidManifest.xml')).digest() != hashlib.sha256(zf.read('AndroidManifest.xml')).digest():
    raise SystemExit('official AndroidManifest.xml changed')
print('  classes.dex size=%d sha256=%s' % (len(c1), hashlib.sha256(c1).hexdigest()))
print('  classes.dex ZIP headers preserved: csize=%d usize=%d crc=0x%08x' % (iff.compress_size, iff.file_size, iff.CRC))
print('verify: entries=%d identical=%d replaced=[classes.dex] added=[] (META-INF only)' % (len(base_names), unchanged))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
if grep -q 'com.starry.magic.yqqs' "$WORK/work/final_manifest.txt"; then echo "ERROR: manifest must stay official (no starry component)" >&2; exit 1; fi
grep -q 'com.chillyroomsdk.sdkbridge.BasePlayerApplication' "$WORK/work/final_manifest.txt" || { echo "ERROR: official application class missing" >&2; exit 1; }
grep -q 'com.chillyroomsdk.sdkbridge.privacy.BasePrivacyActivity' "$WORK/work/final_manifest.txt" || { echo "ERROR: BasePrivacyActivity missing" >&2; exit 1; }

echo "[7/7] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5 -q "$FINAL" 2>/dev/null || md5sum "$FINAL" | awk '{print $1}')"
echo "sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}')"
echo "hook_so_md5=$(md5 -q "$YQQS/build/payload/libyqqs_hook.so" 2>/dev/null || md5sum "$YQQS/build/payload/libyqqs_hook.so" | awk '{print $1}')"
echo "menu_apk_md5=$(md5 -q "$PAYLOAD" 2>/dev/null || md5sum "$PAYLOAD" | awk '{print $1}')"
