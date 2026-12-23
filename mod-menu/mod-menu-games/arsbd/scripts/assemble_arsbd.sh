#!/usr/bin/env bash
# 阿瑞斯病毒 2.0.0 — 星光版外科组装 + 签名 + XGYX 载荷
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ARSBD="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$ARSBD/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="阿瑞斯病毒"
VERSION="2.0.0"
PKG="com.zzonegame.aresvirus"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_official.apk"
EXPECT_BASE_MD5="35e5e3ca409d9a3673ef4f2d7123827b"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_arsbd-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_arsbd-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/arsbd_stage"
SMALI="$NIXIANG/01_tools/smali"
BAKSMALI_JAR="$SMALI/baksmali-fat.jar"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$ARSBD/build/bootstrap/classes5.dex"
TAP_DEX="$ARSBD/build/tapdex/classes3.dex"
PAYLOAD="$ARSBD/build/payload/menu.apk"
GUARD_SO="$ARSBD/build/payload/libstarryguard.so"
CARGO="$ARSBD/build/payload/cargo.bin"
PIN="$ARSBD/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$TAP_DEX" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$BAKSMALI_JAR" "$APKTOOL_JAR" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"

echo "[1/8] manifest provider"
"$PY" - "$BASE" "$WORK/work/mini.apk" <<'PY'
import sys, zipfile
keep = ("AndroidManifest.xml", "resources.arsc", "classes.dex")
zin = zipfile.ZipFile(sys.argv[1]); zout = zipfile.ZipFile(sys.argv[2], "w")
for info in zin.infolist():
    name = info.filename
    if name not in keep and not name.startswith("res/"):
        continue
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
if "com.zzonegame.aresvirus.MainApplication" not in t:
    raise SystemExit("official MainApplication missing in manifest")
if "com.zzonegame.aresvirus.MainActivity" not in t:
    raise SystemExit("official MainActivity missing in manifest")
if "com.starry.magic.arsbd.ArsbdInitProvider" not in t:
    m = re.search(r"<application\b[^>]*>", t)
    if not m:
        raise SystemExit("application start tag not found")
    prov = ("\n        <provider\n"
            "            android:name=\"com.starry.magic.arsbd.ArsbdInitProvider\"\n"
            "            android:authorities=\"%s.starryinit\"\n"
            "            android:enabled=\"true\"\n"
            "            android:exported=\"false\"\n"
            "            android:initOrder=\"100\" />\n" % pkg)
    t = t[:m.end()] + prov + t[m.end():]
p.write_text(t, encoding="utf-8")
PY
"$JAVA_BIN" -jar "$APKTOOL_JAR" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY

echo "[2/8] merge APK"
"$PY" "$ARSBD/scripts/merge_apk_arsbd.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes3 "$TAP_DEX" --classes5 "$D8_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"

echo "[3/8] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[4/8] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[5/8] verify signature/container"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$ARSBD" --game-id arsbd --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[6/8] static assertions"
"$PY" - "$BASE" "$FINAL" "$PKG" "$TAP_DEX" <<'PY'
import sys, zipfile, hashlib
base, final, pkg, tap_dex = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
for info in zb.infolist():
    n = info.filename
    if info.is_dir() or n in ("AndroidManifest.xml", "classes3.dex") or n.startswith("META-INF/"):
        continue
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit("untouched entry changed: " + n)
for n in ("classes5.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"):
    if n not in zf.namelist():
        raise SystemExit("new entry missing: " + n)
tap = zf.read("classes3.dex")
if tap != open(tap_dex, "rb").read():
    raise SystemExit("classes3.dex differs from patched tapdex")
if b"e85e45f3f5c4798963e0cbf66392246f" not in tap:
    raise SystemExit("classes3.dex missing official TapTap cert MD5")
for marker in (b"Lcom/taptap/sdk/kit/internal/utils/TapSignKit;", b"Lcom/taptap/sdk/login/impl/utils/ClientLoginUtils;", b"Lcom/taptap/sdk/initializer/repository/GatekeeperRepository;"):
    if marker not in tap:
        raise SystemExit("classes3.dex missing TapTap class " + marker.decode())
c5 = zf.read("classes5.dex")
for token in (b"ArsbdInitProvider", b"ArsbdPayloadLoader", b"ArsbdHooks", b"ArsbdResourceContext"):
    if token not in c5:
        raise SystemExit("classes5.dex missing " + token.decode())
for bad in (b"BwlbInitProvider", b"BwlbPayloadLoader", b"BwlbHooks", b"StarryInitProvider"):
    if bad in c5:
        raise SystemExit("classes5.dex contains stale marker " + bad.decode())
lib = zf.read("lib/arm64-v8a/libil2cpp.so")
if hashlib.sha256(lib).hexdigest() != "b98dbf825a9c1015e532e43dbf8463f0a8951e661d5fcac304c420bd32c04ec8":
    raise SystemExit("libil2cpp.so sha256 mismatch")
meta = zf.read("assets/bin/Data/Managed/Metadata/global-metadata.dat")
if hashlib.sha256(meta).hexdigest() != "628ba57138187a4515d70fd61bf441f9e105c1b0bdf117815a5e6729ce86d9a9":
    raise SystemExit("global-metadata.dat sha256 mismatch")
print("verify: all original entries untouched; markers ok; classes5=%d libil2cpp_sha256=%s" % (len(c5), hashlib.sha256(lib).hexdigest()[:16]))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
"$PY" - "$WORK/work/final_manifest.txt" <<'PY'
from pathlib import Path
import sys
t = Path(sys.argv[1]).read_text(encoding="utf-8", errors="replace")
checks = ["com.zzonegame.aresvirus.starryinit", "com.starry.magic.arsbd.ArsbdInitProvider", "com.zzonegame.aresvirus.MainApplication", "com.zzonegame.aresvirus.MainActivity", "androidx.core.app.CoreComponentFactory"]
for c in checks:
    if c not in t:
        raise SystemExit("final manifest missing: " + c)
ours = t.index("com.starry.magic.arsbd.ArsbdInitProvider")
first_existing = t.index("com.sigmob.sdk.SigmobXFileProvider")
if not ours < first_existing:
    raise SystemExit("ArsbdInitProvider is not before existing providers")
print("manifest ok: first provider + official application/activity/componentFactory kept")
PY

echo "[7/8] summary"
echo "out=$FINAL"
echo "size=$(wc -c < "$FINAL" | tr -d ' ')"
echo "md5=$(md5 -q "$FINAL")"
echo "sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}')"
echo "hook_so_md5=$(md5 -q "$ARSBD/build/payload/libarsbd_hook.so")"
echo "menu_apk_md5=$(md5 -q "$PAYLOAD")"
