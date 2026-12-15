#!/usr/bin/env bash
# 元气骑士 8.8.1 (com.ChillyRoom.DungeonShooter) 星光版——APK Signing Block 载具出包
set -eo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
STARRY_SRC="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$STARRY_SRC/../.."
if [ -n "$NIXIANG_ROOT" ]; then NIXIANG="$NIXIANG_ROOT"; fi
source "$NIXIANG/04_scripts/_common/env.sh"

GAME="元气骑士"; VERSION="8.8.1"; PKG="com.ChillyRoom.DungeonShooter"
BASE_APK="$NIXIANG/02_apks/$GAME/"$GAME"_"$VERSION"_原版_base.apk"
BASE_SHA256="ce4b04a5c6eb38f61d2b4deec7459358579170c8f03b7f954cb1996f94850182"
BASE_MD5="751c2fe29242e74bf2cab24f081aa50b"
STARRY_APK="$STARRY_SRC/app/build/outputs/apk/release/app-release.apk"
OUT_DIR="$NIXIANG/08_output/$GAME"
FINAL="$OUT_DIR/"$GAME"_"$VERSION"_yqqs-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/yqqs_stage"
KS="$NIXIANG/01_tools/starry_release.jks"
KS_ALIAS="starry"; KS_PASS="starry2026"
CERT_SHA256="83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d"
OFFICIAL_CERT_MD5="ec8fa0daa69e8ffb4109b4fa6401f121"
JAVA17="/Users/aliang/Library/Java/JavaVirtualMachines/jdk-17.0.2.jdk/Contents/Home"
if [ -n "$NIXIANG_JAVA17" ]; then JAVA17="$NIXIANG_JAVA17"; fi
JAVA="$JAVA17/bin/java"; [ -x "$JAVA" ] || JAVA="java"
JAVAC="$JAVA17/bin/javac"; [ -x "$JAVAC" ] || JAVAC="javac"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
SMALI_BIN="$NIXIANG/01_tools/smali/smali"
BAKSMALI_BIN="$NIXIANG/01_tools/smali/baksmali"
KILLER_SCRIPT="$STARRY_SRC/scripts/endfield_killer_dex_1.7.2.sh"
KILLER_SMALI_SRC="$NIXIANG/04_scripts/嘟嘟脸恶作剧/assets/dudl_killer_smali"
CARGO_SRC="$NIXIANG/04_scripts/元气骑士/loader_src/com/starry/magic/ppkdc1/Cargo.java"
DEX_PAD="$NIXIANG/04_scripts/跑跑卡丁车/ppkdc_dex_pad.py"
DEX_OVERLAY="$NIXIANG/04_scripts/跑跑卡丁车/ppkdc_overlay_dex.py"
PAYLOAD_TOOL="$NIXIANG/04_scripts/跑跑卡丁车/ppkdc_payload.py"
SIGBLOCK_TOOL="$NIXIANG/04_scripts/蓝色星原/lsxyly_sigblock.py"
NDK="$ANDROID_NDK_HOME"
if [ -z "$NDK" ]; then NDK="$HOME/Library/Android/sdk/ndk/27.0.12077973"; fi
D8_JAR="$HOME/Library/Android/sdk/build-tools/36.0.0/lib/d8.jar"
ANDROID_JAR="$HOME/Library/Android/sdk/platforms/android-35/android.jar"
ZIPALIGN="$NIXIANG_ZIPALIGN"; APKSIGNER="$NIXIANG_APKSIGNER"
[ -x "$ZIPALIGN" ] || ZIPALIGN="$HOME/Library/Android/sdk/build-tools/36.0.0/zipalign"
[ -x "$APKSIGNER" ] || APKSIGNER="$HOME/Library/Android/sdk/build-tools/36.0.0/apksigner"
export JAVA_HOME="$JAVA17"

die() { echo "ERROR: $*" >&2; exit 1; }
md5f() { if command -v md5sum >/dev/null 2>&1; then md5sum "$1" | awk '{print $1}'; else md5 -q "$1"; fi; }
sha256f() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | awk '{print $1}'; else shasum -a 256 "$1" | awk '{print $1}'; fi; }
apktool() { "$JAVA" -jar "$APKTOOL_JAR" "$@"; }

echo "[0/8] input checks"
[ -f "$BASE_APK" ] || die "missing base: $BASE_APK"
[ -f "$STARRY_APK" ] || die "missing starry template apk: $STARRY_APK"
[ -f "$CARGO_SRC" ] || die "missing cargo source: $CARGO_SRC"
[ -f "$KILLER_SCRIPT" ] && [ -d "$KILLER_SMALI_SRC/mt/signature" ] || die "missing killer inputs"
[ -f "$DEX_PAD" ] && [ -f "$DEX_OVERLAY" ] && [ -f "$PAYLOAD_TOOL" ] && [ -f "$SIGBLOCK_TOOL" ] || die "missing helper scripts"
[ -x "$SMALI_BIN" ] && [ -x "$BAKSMALI_BIN" ] || die "missing smali tools"
[ -f "$D8_JAR" ] && [ -f "$ANDROID_JAR" ] || die "missing d8/android.jar"
[ "$(sha256f "$BASE_APK")" = "$BASE_SHA256" ] || die "base sha256 mismatch"
[ "$(md5f "$BASE_APK")" = "$BASE_MD5" ] || die "base md5 mismatch"
rm -rf "$WORK"; mkdir -p "$WORK" "$OUT_DIR"

echo "[1/8] build static-STL Yqqs so"
mkdir -p "$WORK/obj" "$WORK/libs"
( cd "$STARRY_SRC/app/src/main/jni" && \
  "$NDK/ndk-build" NDK_PROJECT_PATH=../.. APP_BUILD_SCRIPT=./Android_yqqs.mk \
    NDK_APPLICATION_MK=./Application_yqqs.mk NDK_OUT="$WORK/obj" NDK_LIBS_OUT="$WORK/libs" \
    APP_ABI=arm64-v8a -j8 >/dev/null )
SO="$WORK/libs/arm64-v8a/libstarry_magic.so"
[ -f "$SO" ] || die "so missing"
[ "$(strings "$SO" | grep -c '\[Yqqs\]' || true)" -gt 0 ] || die "so missing [Yqqs] tag"
[ "$(strings "$SO" | grep -c '^yqqs$' || true)" -gt 0 ] || die "so missing yqqs auth id"
[ "$(strings "$SO" | grep -c 'libc++_shared.so' || true)" -eq 0 ] || die "so must be static STL (no libc++_shared.so)"
echo "  so ok"

echo "[2/8] framework dex (com/starry + killer)"
apktool d -f -o "$WORK/starry_dec" "$STARRY_APK" >/dev/null
SMALI_ROOT="$WORK/smali_in"; mkdir -p "$SMALI_ROOT"
shopt -s nullglob
for d in "$WORK/starry_dec"/smali "$WORK/starry_dec"/smali_classes*; do
  [ -d "$d/com/starry" ] || continue
  rsync -a "$d/com/starry" "$SMALI_ROOT/com/"
done
shopt -u nullglob
bash "$KILLER_SCRIPT" --pkg "$PKG" --base-apk "$BASE_APK" --expect-cert-md5 "$OFFICIAL_CERT_MD5" \
  --smali-src "$KILLER_SMALI_SRC" --merge-into "$SMALI_ROOT" --out "$WORK/killer.dex" >/dev/null
[ -f "$SMALI_ROOT/bin/mt/signature/KillerApplication193.smali" ] || die "killer merge failed"
mkdir -p "$WORK/uibridge/classes" "$WORK/uibridge/dex" "$WORK/uibridge/smali"
"$JAVAC" -encoding UTF-8 -cp "$ANDROID_JAR" -d "$WORK/uibridge/classes" "$NIXIANG/04_scripts/元气骑士/loader_src/com/starry/magic/yqqs/UiBridge.java"
UCLASSES="$(find "$WORK/uibridge/classes" -name '*.class' | tr '\n' ' ')"
"$JAVA" -cp "$D8_JAR" com.android.tools.r8.D8 --lib "$ANDROID_JAR" --min-api 23 --output "$WORK/uibridge/dex" $UCLASSES
"$BAKSMALI_BIN" d "$WORK/uibridge/dex/classes.dex" --debug-info false -o "$WORK/uibridge/smali" >/dev/null
mkdir -p "$SMALI_ROOT/com/starry/magic/yqqs"
cp -R "$WORK/uibridge/smali/com/starry/magic/yqqs/." "$SMALI_ROOT/com/starry/magic/yqqs/"
"$SMALI_BIN" assemble -o "$WORK/framework.dex" "$SMALI_ROOT"
[ -s "$WORK/framework.dex" ] || die "framework dex empty"
echo "  framework dex ok"

echo "[3/8] compile Cargo loader -> smali"
mkdir -p "$WORK/cargo/classes" "$WORK/cargo/dex" "$WORK/cargo/smali"
"$JAVAC" -encoding UTF-8 -cp "$ANDROID_JAR" -d "$WORK/cargo/classes" "$CARGO_SRC"
CLASSES="$(find "$WORK/cargo/classes" -name '*.class' | tr '\n' ' ')"
"$JAVA" -cp "$D8_JAR" com.android.tools.r8.D8 --lib "$ANDROID_JAR" --min-api 23 --output "$WORK/cargo/dex" $CLASSES
"$BAKSMALI_BIN" d "$WORK/cargo/dex/classes.dex" --debug-info false -o "$WORK/cargo/smali" >/dev/null

echo "[4/8] classes.dex equal-length overlay (Cargo.bootstrap)"
unzip -p "$BASE_APK" classes.dex > "$WORK/orig_classes.dex"
USZ="$(python3.11 -c 'import zipfile,sys;print(zipfile.ZipFile(sys.argv[1]).getinfo("classes.dex").file_size)' "$BASE_APK")"
"$BAKSMALI_BIN" d "$WORK/orig_classes.dex" --debug-info false -o "$WORK/d0" >/dev/null
mkdir -p "$WORK/d0/com/starry/magic"
cp -R "$WORK/cargo/smali/com/starry/magic/ppkdc1" "$WORK/d0/com/starry/magic/"
python3.11 - "$WORK/d0/com/chillyroomsdk/sdkbridge/BasePlayerApplication.smali" <<'PY'
import sys
p = sys.argv[1]
lines = open(p, encoding='utf-8').read().splitlines()
out = []; in_create = False; patched = False
call = '    invoke-static {p0}, Lcom/starry/magic/ppkdc1/Cargo;->bootstrap(Landroid/content/Context;)V'
for ln in lines:
    out.append(ln)
    if ln.startswith('.method ') and ' onCreate()V' in ln:
        in_create = True; continue
    if in_create and not patched and (ln.strip().startswith('.locals ') or ln.strip().startswith('.registers ')):
        out.append(call); patched = True; in_create = False
if not patched:
    raise SystemExit('BasePlayerApplication.onCreate patch point not found')
open(p, 'w', encoding='utf-8', newline='\n').write('\n'.join(out) + '\n')
PY
export NIXIANG_JAVA="$JAVA"
python3.11 "$DEX_PAD" --tree "$WORK/d0" --target-size "$USZ" --pad-class com/starry/ppkdcpad/Pad0 --out "$WORK/p0.dex"
python3.11 "$DEX_OVERLAY" --base "$BASE_APK" --entry classes.dex="$WORK/p0.dex" --out "$WORK/overlay.apk"

echo "[5/8] sign overlay (v1 signer name CERT)"
"$APKSIGNER" sign --v1-signer-name CERT --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --ks "$KS" --ks-key-alias "$KS_ALIAS" --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" \
  --out "$WORK/signed.apk" "$WORK/overlay.apk"
"$APKSIGNER" verify --print-certs "$WORK/signed.apk" > "$WORK/cert.txt" 2>&1 || die "apksigner verify failed"
grep -qi "$CERT_SHA256" "$WORK/cert.txt" || { cat "$WORK/cert.txt"; die "starry cert mismatch"; }

echo "[6/8] cargo payload + signing block PPKD"
python3.11 "$PAYLOAD_TOOL" build --dex "$WORK/framework.dex" --so "$SO" --out "$WORK/cargo.bin"
python3.11 "$SIGBLOCK_TOOL" insert --in "$WORK/signed.apk" --out "$FINAL" --id PPKD --value "$WORK/cargo.bin"
"$APKSIGNER" verify --print-certs "$FINAL" > "$WORK/final.cert.txt" 2>&1 || die "final apksigner verify failed"
grep -qi "$CERT_SHA256" "$WORK/final.cert.txt" || die "final cert mismatch"

echo "[7/8] closed-loop checks"
python3.11 - "$BASE_APK" "$FINAL" "$WORK/framework.dex" "$SO" <<'PY'
import sys, zipfile, hashlib, struct, zlib
base_p, final_p, fw_p, so_p = sys.argv[1:5]
def entries(path):
    d = open(path, 'rb').read(); z = zipfile.ZipFile(path); out = []
    for i in z.infolist():
        lho = i.header_offset
        nl, el = struct.unpack_from('<HH', d, lho + 26)
        data = d[lho + 30 + nl + el: lho + 30 + nl + el + i.compress_size]
        out.append((i.filename, i.compress_type, i.CRC, i.compress_size, i.file_size, data))
    return z, out
za, ea = entries(base_p); zb, eb = entries(final_p)
assert len(ea) == len(eb), (len(ea), len(eb))
nonmeta_a = [x for x in ea if not x[0].startswith('META-INF/')]
nonmeta_b = [x for x in eb if not x[0].startswith('META-INF/')]
assert [x[0] for x in nonmeta_a] == [x[0] for x in nonmeta_b], 'non-META entries changed'
for x, y in zip(nonmeta_a, nonmeta_b):
    assert (x[1], x[2], x[3], x[4]) == (y[1], y[2], y[3], y[4]), ('metadata changed', x[0])
    assert x[5] == y[5] or x[0] == 'classes.dex', ('content changed', x[0])
assert [n for n in za.namelist() if n.startswith('META-INF/') and (n.endswith('.SF') or n.endswith('.RSA'))] == ['META-INF/CHILLYRO.SF', 'META-INF/CHILLYRO.RSA']
assert [n for n in zb.namelist() if n.startswith('META-INF/') and (n.endswith('.SF') or n.endswith('.RSA'))] == ['META-INF/CERT.SF', 'META-INF/CERT.RSA']
for n in ('AndroidManifest.xml', 'resources.arsc', 'lib/arm64-v8a/libil2cpp.so', 'lib/arm64-v8a/libunity.so', 'lib/arm64-v8a/libtersafe2.so', 'lib/arm64-v8a/libtprt.so'):
    assert hashlib.sha256(za.read(n)).hexdigest() == hashlib.sha256(zb.read(n)).hexdigest(), 'changed ' + n
ia = za.getinfo('classes.dex'); ib = zb.getinfo('classes.dex')
assert (ia.compress_size, ia.file_size, ia.CRC) == (ib.compress_size, ib.file_size, ib.CRC)
raw = zlib.decompress(dict((x[0], x[5]) for x in eb)['classes.dex'], -15)
assert len(raw) == ib.file_size and b'Lcom/starry/magic/ppkdc1/Cargo;' in raw
d = open(final_p, 'rb').read()
i = d.rfind(b'APK Sig Block 42'); size = struct.unpack('<Q', d[i-8:i])[0]; pos = i + 16 - size - 8 + 8; end = i
val = None
while pos < end:
    plen = struct.unpack('<Q', d[pos:pos+8])[0]; pid = struct.unpack('<I', d[pos+8:pos+12])[0]
    if pid == 0x444b5050: val = d[pos+12:pos+8+plen]
    pos += 8 + plen
assert val is not None, 'PPKD pair missing'
dec = bytes(b ^ 0xA5 for b in val)
assert dec[:4] == b'SXYL'
p = 8; items = {}
for _ in range(struct.unpack_from('<I', dec, 4)[0]):
    nl = struct.unpack_from('<H', dec, p)[0]; p += 2
    name = dec[p:p+nl].decode(); p += nl
    rawlen, deflen = struct.unpack_from('<QQ', dec, p); p += 16
    comp = dec[p:p+deflen]; p += deflen
    items[name] = zlib.decompress(comp, -15) if deflen != rawlen else comp
assert items['classes.dex'] == open(fw_p, 'rb').read(), 'cargo framework mismatch'
assert items['libstarry_magic.so'] == open(so_p, 'rb').read(), 'cargo so mismatch'
print('  PASS entries=%d (META-INF CERT replaced), manifest/libs intact, PPKD cargo match' % len(eb))
PY
echo "[8/8] done: $FINAL ($(sha256f "$FINAL"))"

if [ "$STARRY_INSTALL" = "1" ]; then
  SERIAL="f9a116a2"; if [ -n "$SERIAL_OVERRIDE" ]; then SERIAL="$SERIAL_OVERRIDE"; fi
  adb -s "$SERIAL" install -r -d "$FINAL"
fi
