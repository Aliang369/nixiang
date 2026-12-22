#!/usr/bin/env bash
# 月圆之夜 1.6.30.5 — 星光版外科组装 + 签名 + XGYX 载荷（1:1 照斌哥包：除 META-INF 外 ZIP 条目与官方完全一致）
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
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -x "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
BOOT="$YYZY/build/bootstrap/bootstrap.dex"
PAYLOAD="$YYZY/build/payload/menu.apk"
GUARD_SO="$YYZY/build/payload/libstarryguard.so"
CARGO="$YYZY/build/payload/cargo.bin"
PIN="$YYZY/build/payload/starry_guard_pin.json"
PATCH_JSON="$YYZY/scripts/binge_sdk_string_patch.json"
SMALI_DIR="$NIXIANG/01_tools/smali"
for f in "$BASE" "$BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$PATCH_JSON" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5sum "$BASE" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"

echo "[1/7] patch official classes.dex smali (GiantSDKActivity 3-call entry + EasySafe/TapToast + SDK strings + merged bootstrap)"
"$PY" - "$BASE" "$WORK/work/classes.dex" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    open(sys.argv[2], "wb").write(z.read("classes.dex"))
PY
"$JAVA_BIN" -Xmx2g -jar "$SMALI_DIR/baksmali-fat.jar" d "$WORK/work/classes.dex" -o "$WORK/work/smali" -j 4 --debug-info false >/dev/null
"$JAVA_BIN" -Xmx2g -jar "$SMALI_DIR/baksmali-fat.jar" d "$BOOT" -o "$WORK/work/boot_smali" -j 4 --debug-info false >/dev/null
"$PY" - "$WORK/work/smali" "$WORK/work/boot_smali" "$PATCH_JSON" <<'PY'
import json, os, re, shutil, sys
smali, boot_smali, patch_json = sys.argv[1], sys.argv[2], sys.argv[3]

# --- 1) GiantSDKActivity.onCreate 开头三句（与斌哥 Cargo.bootstrap/enter/afterBg 同位置） ---
p = os.path.join(smali, 'com/giant/sdk/unity/GiantSDKActivity.smali')
t = open(p, encoding='utf-8').read()
if 'YyzyBoot' in t: raise SystemExit('GiantSDKActivity already patched')
anchor = '    invoke-direct {p0, p0}, Lcom/giant/sdk/unity/GiantSDKActivity;->getMetaDataInActivity(Landroid/content/Context;)Landroid/os/Bundle;'
if t.count(anchor) != 1: raise SystemExit('GiantSDKActivity onCreate anchor count %d != 1' % t.count(anchor))
calls = ('    invoke-static {p0}, Lcom/starry/magic/yyzy/YyzyBoot;->bootstrap(Landroid/content/Context;)V\n\n'
         '    invoke-static {p0}, Lcom/starry/magic/yyzy/YyzyBoot;->enter(Landroid/content/Context;)V\n\n'
         '    invoke-static {p0}, Lcom/starry/magic/yyzy/YyzyBoot;->afterBg(Landroid/content/Context;)V\n\n')
t = t.replace(anchor, calls + anchor, 1)
open(p, 'w', encoding='utf-8').write(t)
print('  GiantSDKActivity: YyzyBoot bootstrap/enter/afterBg inserted')

# --- 2) 中性化方法（EasySafe 7 + TapToast/TapToastManager 4），与斌哥完全一致 return-void ---
def neutralize(path, sigs):
    t = open(path, encoding='utf-8').read()
    for sig, regs in sigs.items():
        pat = re.compile(r'(\.method\s+' + re.escape(sig) + r'\s*\n)(.*?)(\.end method)', re.S)
        m = pat.search(t)
        if not m: raise SystemExit('missing method: %s %s' % (path, sig))
        t = t[:m.start(2)] + '    .registers %d\n\n    return-void\n' % regs + t[m.end(2):]
    open(path, 'w', encoding='utf-8').write(t)

neutralize(os.path.join(smali, 'com/ztgame/game_conforms/EasySafe.smali'), {
    'public static startAllAndKill(Ljava/lang/String;Landroid/content/Context;[Ljava/lang/String;)V': 4, 'public start()V': 2})
neutralize(os.path.join(smali, 'com/ztgame/game_conforms/EasySafe$1.smali'), {'public final run()V': 2})
neutralize(os.path.join(smali, 'com/ztgame/game_conforms/EasySafe$2.smali'), {'public final run()V': 2})
neutralize(os.path.join(smali, 'com/ztgame/game_conforms/EasySafe$3$1.smali'), {'public final run()V': 2})
neutralize(os.path.join(smali, 'com/ztgame/game_conforms/EasySafe$3.smali'),
    {'public final onFoundHackAction(Lcom/ztgame/game_conforms/EasySafe$a;Ljava/lang/String;)V': 4})
neutralize(os.path.join(smali, 'com/ztgame/game_conforms/EasySafe$5.smali'),
    {'public final onFoundHackAction(Lcom/ztgame/game_conforms/EasySafe$a;Ljava/lang/String;)V': 4})
print('  EasySafe: neutralized 7 methods (same as binge package)')
neutralize(os.path.join(smali, 'com/tds/common/widgets/toast/TapToast.smali'), {
    'public show(Landroid/app/Activity;Ljava/lang/String;)V': 4, 'private showInternal()V': 2})
neutralize(os.path.join(smali, 'com/tds/common/widgets/toast/TapToastManager.smali'), {
    'public show(Landroid/app/Activity;Ljava/lang/String;I)V': 5, 'public show(Landroid/app/Activity;Ljava/lang/String;III)V': 7, 'public showWithTapIcon(Landroid/app/Activity;Ljava/lang/String;)V': 4})
print('  TapToast/TapToastManager: neutralized 5 methods (same as binge package)')

# --- 3) SDK 包名/版本号字符串替换（从官方→斌哥 smali 差异生成的精确顺序替换表） ---
patch = json.load(open(patch_json, encoding='utf-8'))
for rel, pairs in sorted(patch.items()):
    fp = os.path.join(smali, rel)
    if not os.path.isfile(fp): raise SystemExit('patch target missing: ' + rel)
    lines = open(fp, encoding='utf-8').read().split('\n')
    used = [False] * len(lines)
    for old, new in pairs:
        for i, l in enumerate(lines):
            if not used[i] and l == old:
                lines[i] = new; used[i] = True; break
        else:
            raise SystemExit('patch line not found in %s: %s' % (rel, old))
    open(fp, 'w', encoding='utf-8').write('\n'.join(lines))
print('  SDK strings: patched files=%d pairs=%d (same as binge package)' % (len(patch), sum(len(v) for v in patch.values())))

# --- 4) 合并私有 bootstrap（YyzyBoot/YyzyPayloadLoader/YyzyHooks/GuardBoot/GuardEd25519/ResourceContext）到官方 classes.dex smali ---
copied = 0
for root, _, files in os.walk(boot_smali):
    for f in files:
        if not f.endswith('.smali'): continue
        src = os.path.join(root, f)
        rel = os.path.relpath(src, boot_smali)
        dst = os.path.join(smali, rel)
        if os.path.exists(dst): raise SystemExit('bootstrap class collides with official: ' + rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(src, dst)
        copied += 1
print('  merged bootstrap smali classes=%d' % copied)
# sanity: no init provider leftovers
for root, _, files in os.walk(boot_smali):
    for f in files:
        if 'YyzyInitProvider' in f: raise SystemExit('YyzyInitProvider should not be in bootstrap')
PY
"$JAVA_BIN" -Xmx2g -jar "$SMALI_DIR/smali-fat.jar" a "$WORK/work/smali" -o "$WORK/work/classes_raw.dex" >/dev/null
"$PY" - "$WORK/work/classes_raw.dex" "$WORK/work/classes_inject.dex" "$WORK/work/classes_stream.deflate" <<'PY'
import sys, zlib, struct, hashlib
raw_path, inject_path, stream_path = sys.argv[1:4]
RAW_SIZE = 8912508
COMP_SIZE = 3547471
d = bytearray(open(raw_path, "rb").read())
for token in (b'Lcom/starry/magic/yyzy/YyzyBoot;', b'Lcom/starry/magic/yyzy/YyzyPayloadLoader;', b'Lcom/starry/magic/yyzy/YyzyHooks;', b'Lcom/starry/magic/guard/GuardBoot;', b'com.starry.menu.host.YyzyOverlayHost'):
    if token not in d: raise SystemExit('merged dex missing token: ' + token.decode())
if b'YyzyInitProvider' in d: raise SystemExit('merged dex still contains YyzyInitProvider')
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
            if len(stream) != COMP_SIZE: raise SystemExit("stream length mismatch")
            if zlib.decompress(stream, -15) != base: raise SystemExit("stream inflate mismatch")
            open(stream_path, "wb").write(stream)
            print('  deflate level=%d stored_tail_zeros=%d base=%d empty_blocks=%d stream=%d' % (level, L, len(out) + len(stored), k, len(stream)))
            found = True
            break
    if found:
        break
if not found:
    raise SystemExit("cannot fit deflate stream to original compressed size")
PY

echo "[2/7] surgical APK repack (official Manifest/local ZIP metadata kept; NO added ZIP entries)"
cp -f "$BASE" "$UNSIGNED"
(cd "$OUT" && zip -dq "$(basename "$UNSIGNED")" 'META-INF/*')
"$PY" "$YYZY/scripts/merge_apk_yyzy.py" --apk "$UNSIGNED" --classes-stream "$WORK/work/classes_stream.deflate" --classes-dex "$WORK/work/classes_inject.dex"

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
XGYX_OUT="$("$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX)"
echo "$XGYX_OUT"
echo "$XGYX_OUT" | grep -q 'starry_guard_pin.json' || { echo "ERROR: XGYX cargo missing starry_guard_pin.json" >&2; exit 1; }
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$YYZY" --game-id yyzy --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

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
sig = lambda n: n.startswith("META-INF/")
base_names = [i.filename for i in zb.infolist()]
base_non_sig = [n for n in base_names if not sig(n)]
final_names = [i.filename for i in zf.infolist()]
final_non_sig = [n for n in final_names if not sig(n)]
if final_non_sig != base_non_sig:
    raise SystemExit("ZIP entry list/order differs from official: extra=%r missing=%r" % (sorted(set(final_non_sig)-set(base_non_sig)), sorted(set(base_non_sig)-set(final_non_sig))))
if any(n not in base_names for n in final_names if sig(n)): pass
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n == "classes.dex": continue
    fi = zf.getinfo(n)
    if (fi.CRC, fi.file_size, fi.compress_size) != (info.CRC, info.file_size, info.compress_size):
        raise SystemExit("official entry ZIP metadata changed: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit("untouched entry changed: " + n)
    unchanged += 1
for forbidden in ("classes3.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"):
    if forbidden in final_names: raise SystemExit("forbidden added entry present: " + forbidden)
ib, iff = zb.getinfo("classes.dex"), zf.getinfo("classes.dex")
if (iff.compress_size, iff.file_size, iff.CRC) != (ib.compress_size, ib.file_size, ib.CRC):
    raise SystemExit("classes.dex ZIP header metadata changed: %r vs %r" % ((iff.compress_size, iff.file_size, iff.CRC), (ib.compress_size, ib.file_size, ib.CRC)))
c1 = raw_read(final, iff)
if len(c1) != ib.file_size: raise SystemExit("classes.dex inflated size mismatch")
for token in (b"Lcom/starry/magic/yyzy/YyzyBoot;", b"Lcom/starry/magic/yyzy/YyzyPayloadLoader;", b"Lcom/starry/magic/yyzy/YyzyHooks;", b"Lcom/starry/magic/guard/GuardBoot;", b"com.starry.menu.host.YyzyOverlayHost"):
    if token not in c1: raise SystemExit("classes.dex missing token: " + token.decode())
for bad in (b"YyzyInitProvider", b"SignSpoof", b"StarryInitProvider", b"libstarry_magic"):
    if bad in c1: raise SystemExit("classes.dex contains legacy marker " + bad.decode())
if hashlib.sha256(zb.read("AndroidManifest.xml")).digest() != hashlib.sha256(zf.read("AndroidManifest.xml")).digest():
    raise SystemExit("official AndroidManifest.xml changed")
print("  classes.dex size=%d sha256=%s" % (len(c1), hashlib.sha256(c1).hexdigest()))
print("  classes.dex ZIP headers preserved: csize=%d usize=%d crc=0x%08x" % (iff.compress_size, iff.file_size, iff.CRC))
print("verify: entries=%d identical=%d replaced=['classes.dex'] added=[] (META-INF only)" % (len(base_names), unchanged))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
if grep -q 'com.starry.magic.yyzy' "$WORK/work/final_manifest.txt"; then echo "ERROR: manifest must stay official (no starry component)" >&2; exit 1; fi
grep -q 'com.ztgame.ztgameframework.ZTApplication' "$WORK/work/final_manifest.txt" || { echo "ERROR: official application class missing" >&2; exit 1; }
grep -q 'androidx.core.app.CoreComponentFactory' "$WORK/work/final_manifest.txt" || { echo "ERROR: official factory changed" >&2; exit 1; }

echo "[7/7] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5sum "$FINAL" | awk '{print $1}')"
echo "sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "hook_so_md5=$(md5sum "$YYZY/build/payload/libyyzy_hook.so" | awk '{print $1}')"
echo "menu_apk_md5=$(md5sum "$PAYLOAD" | awk '{print $1}')"
