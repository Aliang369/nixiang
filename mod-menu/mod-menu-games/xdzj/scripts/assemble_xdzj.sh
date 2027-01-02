#!/usr/bin/env bash
# 现代战舰 0.112.0.120516670 — xdzj 私有新菜单星光版外科组装 + 签名 + XGYX 载荷
# 所有 zipalign/apksigner/xgyx 中间与验证在纯 ASCII 暂存目录执行，通过后将最终产物字节原样复制到 08_output。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
XDZJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$XDZJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="现代战舰"
VERSION="0.112.0.120516670"
PKG="com.Shooter.ModernWarships"
BASE="$NIXIANG/02_apks/Modern Warships(官方原版).apk"
EXPECT_BASE_SHA256="3687218e2427d4a9aad133bce8a7ec7ac0ca70380fdad1cc57ee5824fbfae3bb"
OUT="$NIXIANG/08_output/$GAME"
STAGE="$NIXIANG/13_scratch/xdzj_stage"
WORK="$STAGE/work"
FINAL_OUT="$OUT/${GAME}_${VERSION}_xdzj-releaseSigned.apk"
FINAL_ASCII="$WORK/final.apk"
UNSIGNED="$WORK/unsigned.apk"
SIGNED="$WORK/signed.apk"
ALIGNED="$WORK/aligned.apk"
SMALI_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
APKSIGNER_JAR="$NIXIANG_BUILD_TOOLS/lib/apksigner.jar"
ZIPALIGN="$NIXIANG_ZIPALIGN"
PY="${NIXIANG_PYTHON:-python}"

DEX_BOOT="$XDZJ/build/bootstrap/classes5.dex"
KILLER_DEX="$XDZJ/build/killer/killer.dex"
PAYLOAD="$XDZJ/build/payload/menu.apk"
GUARD_SO="$XDZJ/build/payload/libstarryguard.so"
CARGO="$XDZJ/build/payload/cargo.bin"
PIN="$XDZJ/build/payload/starry_guard_pin.json"
for f in "$BASE" "$DEX_BOOT" "$KILLER_DEX" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$APKTOOL_JAR" "$AAPT2" "$APKSIGNER_JAR"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(sha256sum "$BASE" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_BASE_SHA256" ] || { echo "ERROR: base sha256=$GOT != $EXPECT_BASE_SHA256" >&2; exit 1; }

mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/mini_dec" "$WORK/work"
mkdir -p "$WORK/work"
rm -f "$FINAL_ASCII" "$UNSIGNED" "$SIGNED" "$ALIGNED"

echo "[1/6] manifest provider (mini-apk apktool AXML only)"
"$PY" - "$BASE" "$WORK/work/mini.apk" <<'PY'
import sys, zipfile
keep = ("AndroidManifest.xml", "resources.arsc", "classes.dex")
zin = zipfile.ZipFile(sys.argv[1]); zout = zipfile.ZipFile(sys.argv[2], "w")
for info in zin.infolist():
    name = info.filename
    if name not in keep and not name.startswith("res/"): continue
    zi = zipfile.ZipInfo(name, date_time=info.date_time)
    zi.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else info.compress_type
    zout.writestr(zi, zin.read(name))
zout.close(); zin.close()
PY
"$JAVA_BIN" -jar "$APKTOOL_JAR" d -f -s -o "$WORK/mini_dec" "$WORK/work/mini.apk"
"$PY" - "$WORK/mini_dec/AndroidManifest.xml" "$PKG" <<'PY'
import re, sys
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
for must in ("com.Shooter.ModernWarships.VkQualityActivity", "androidx.core.app.CoreComponentFactory"):
    if must not in t: raise SystemExit("official manifest missing: " + must)
if "com.starry.magic.xdzj.XdzjInitProvider" in t: raise SystemExit("provider already present")
m = re.search(r"<application\b[^>]*>", t)
if not m: raise SystemExit("application start tag not found")
app_tag = m.group(0)
if 'android:name=' in app_tag:
    raise SystemExit("unexpected custom application android:name present: " + app_tag)
prov = ('\n        <provider\n'
        '            android:name="com.starry.magic.xdzj.XdzjInitProvider"\n'
        '            android:authorities="%s.xdzjinit"\n'
        '            android:enabled="true"\n'
        '            android:exported="false"\n'
        '            android:initOrder="100" />\n' % pkg)
t = t[:m.end()] + prov + t[m.end():]
p.write_text(t, encoding="utf-8")
first = t.find("<provider")
ours = t.find("XdzjInitProvider")
if first < 0 or ours < first or t.find("</provider>", first) < ours: raise SystemExit("provider is not first")
PY
"$JAVA_BIN" -jar "$APKTOOL_JAR" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk"
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY

echo "[2/6] surgical merge"
"$PY" "$XDZJ/scripts/merge_apk_xdzj.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes5 "$DEX_BOOT" --killer "$KILLER_DEX" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

echo "[3/6] zipalign + sign (ASCII stage)"
"$ZIPALIGN" -f -p 4 "$UNSIGNED" "$ALIGNED"
"$JAVA_BIN" -jar "$APKSIGNER_JAR" sign \
  --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$ALIGNED"

echo "[4/6] insert XGYX + verify guard/xgyx"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL_ASCII" --id XGYX --value "$CARGO"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL_ASCII" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL_ASCII" --game-dir "$XDZJ" --game-id xdzj --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

cp -f "$FINAL_ASCII" "$FINAL_OUT"
rm -f "$FINAL_OUT.idsig"
[ "$(sha256sum "$FINAL_OUT" | awk '{print $1}')" = "$(sha256sum "$FINAL_ASCII" | awk '{print $1}')" ] || { echo "ERROR: final copy hash mismatch" >&2; exit 1; }

echo "[5/6] official byte-fidelity assertions (streaming sha256)"
"$PY" - "$BASE" "$FINAL_OUT" "$DEX_BOOT" "$KILLER_DEX" "$GUARD_SO" "$PIN" <<'PY'
import sys, zipfile, hashlib
base, final, dex5, kdex, gso, pin = sys.argv[1:7]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
new_entries = {"classes5.dex", "classes6.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}

def stream_sha(z, info):
    h = hashlib.sha256()
    with z.open(info) as f:
        while True:
            b = f.read(4 << 20)
            if not b: break
            h.update(b)
    return h.hexdigest()

bn = set(n for n in zb.namelist() if not n.startswith("META-INF/"))
fn = set(n for n in zf.namelist() if not n.startswith("META-INF/"))
for n in bn:
    if n not in fn: raise SystemExit("base entry removed: " + n)
if len(zf.namelist()) != len(fn) + sum(1 for n in zf.namelist() if n.startswith("META-INF/")):
    raise SystemExit("duplicate zip entries in final")
extra = fn - bn
if extra != new_entries:
    raise SystemExit("unexpected new zip entries: %r" % sorted(extra))
# 官方原有非签名 META-INF 条目也必须原样保留
sig_re = __import__('re').compile(r'^META-INF/(?:MANIFEST\.MF|.*\.(?:SF|RSA|DSA|EC))$', __import__('re').I)
for info in zb.infolist():
    n = info.filename
    if not n.startswith("META-INF/") or sig_re.match(n):
        continue
    if n not in zf.namelist():
        raise SystemExit("non-signature META-INF removed: " + n)
checked = 0
for info in zb.infolist():
    n = info.filename
    if sig_re.match(n) or n == "AndroidManifest.xml" or info.is_dir():
        continue
    if stream_sha(zb, info) != stream_sha(zf, zf.getinfo(n)):
        raise SystemExit("untouched base entry changed: " + n)
    checked += 1
print("byte-identical untouched entries verified:", checked)

assert zf.read("classes5.dex") == open(dex5, "rb").read(), "classes5 differs"
assert zf.read("classes6.dex") == open(kdex, "rb").read(), "classes6(killer) differs"
c6 = zf.read("classes6.dex")
for token in (b"KillerApplication193", b"com.Shooter.ModernWarships"):
    if token not in c6: raise SystemExit("classes6 killer missing " + token.decode())
for bad in (b"@@", b"mxyzt", b"muyegame"):
    if bad in c6: raise SystemExit("classes6 killer contains forbidden marker " + bad.decode())
assert zf.read("lib/arm64-v8a/libstarryguard.so") == open(gso, "rb").read(), "top guard.so differs"
assert zf.read("assets/starry_guard_pin.json") == open(pin, "rb").read(), "pin differs"
lib = zf.read("lib/arm64-v8a/libil2cpp.so")
if hashlib.sha256(lib).hexdigest() != "8e72bb4aecc55da98268629ba49ffc6e61ba1648883e25152fda1dbc2be702a1":
    raise SystemExit("libil2cpp.so sha256 mismatch")
meta = zf.read("assets/bin/Data/Managed/Metadata/global-metadata.dat")
if hashlib.sha256(meta).hexdigest() != "92aa96876e00d8c008235984b7d9109023499c399397036920f1806d7b4201ae":
    raise SystemExit("global-metadata.dat sha256 mismatch")
c5 = zf.read("classes5.dex")
for token in (b"XdzjInitProvider", b"XdzjPayloadLoader", b"XdzjHooks", b"XdzjResourceContext", b"GuardBoot", b"GuardEd25519"):
    if token not in c5: raise SystemExit("classes5.dex missing " + token.decode())
for bad in (b"ZjmcInitProvider", b"CyhdxyInitProvider", b"Xxyx2InitProvider", b"MxyztInitProvider", b"StarryInitProvider", b"com.starry.magic.zjmc"):
    if bad in c5: raise SystemExit("classes5.dex contains stale marker " + bad.decode())
if "lib/arm64-v8a/libstarry_magic.so" in zf.namelist():
    raise SystemExit("old starry_magic.so leaked")
PY

echo "[6/6] done: $FINAL_OUT"
sha256sum "$FINAL_OUT"
