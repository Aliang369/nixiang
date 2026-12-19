#!/usr/bin/env bash
# 流放地牢 1.0 XGYX 装配：classes4 薄引导 + Manifest Provider + TapTap 静态改点 + 签名 + 插签名块
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
LFDL="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$LFDL/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="流放地牢"
VERSION="1.0"
PKG="com.lfdl.tap"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_tap.apk"
EXPECT_BASE_MD5="d883f6080c6bf660e744476b7092c70b"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_xgyx-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_xgyx-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/lfdl_stage"
SMALI="$NIXIANG/01_tools/smali"
APKTOOL="$NIXIANG/01_tools/apktool/apktool"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$LFDL/build/bootstrap/classes4.dex"
PAYLOAD="$LFDL/build/payload/menu.apk"
GUARD_SO="$LFDL/build/payload/libstarryguard.so"
CARGO="$LFDL/build/payload/cargo.bin"
PIN="$LFDL/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work/dex" "$WORK/work/smali_c2"
echo "[1/7] extract classes2.dex"
"$PY" - "$BASE" "$WORK/work/dex" <<'PY'
import sys, zipfile, os
z = zipfile.ZipFile(sys.argv[1])
open(os.path.join(sys.argv[2], "classes2.dex"), "wb").write(z.read("classes2.dex"))
PY
echo "[2/7] baksmali + patch + assemble"
bash "$SMALI/baksmali" d -o "$WORK/work/smali_c2" "$WORK/work/dex/classes2.dex" >/dev/null
"$PY" "$LFDL/scripts/patch_smali_lfdl.py" "$WORK/work/smali_c2"
bash "$SMALI/smali" assemble -o "$WORK/work/classes2.patched.dex" "$WORK/work/smali_c2" >/dev/null
bash "$SMALI/baksmali" list classes "$WORK/work/dex/classes2.dex" | sort > "$WORK/work/c2_old.txt"
bash "$SMALI/baksmali" list classes "$WORK/work/classes2.patched.dex" | sort > "$WORK/work/c2_new.txt"
diff -q "$WORK/work/c2_old.txt" "$WORK/work/c2_new.txt" >/dev/null || { echo "ERROR: classes2 class set changed" >&2; exit 1; }
echo "[3/7] manifest provider"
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
bash "$APKTOOL" d -f -s -o "$WORK/mini_dec" "$WORK/work/mini.apk" >/dev/null
"$PY" - "$WORK/mini_dec/AndroidManifest.xml" "$PKG" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
if "com.starry.magic.lfdl.LfdlInitProvider" not in t:
    prov = '''
        <provider
            android:name="com.starry.magic.lfdl.LfdlInitProvider"
            android:authorities="%s.starryinit"
            android:enabled="true"
            android:exported="false"
            android:initOrder="100" />
''' % pkg
    t = t.replace("</application>", prov + "\n    </application>", 1)
p.write_text(t, encoding="utf-8")
PY
bash "$APKTOOL" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY
echo "[4/7] merge APK"
"$PY" "$LFDL/scripts/merge_apk_lfdl.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes2 "$WORK/work/classes2.patched.dex" --classes4 "$D8_BOOT" \
  --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"
echo "[5/7] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"
echo "[6/7] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"
echo "[7/7] verify"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$LFDL" --game-id lfdl --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
"$PY" - "$BASE" "$FINAL" "$PKG" <<'PY'
import sys, zipfile, hashlib
base, final, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
for n in ("classes.dex", "classes3.dex", "resources.arsc", "lib/arm64-v8a/libcocos.so", "assets/assets/main/index.js"):
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit("untouched entry changed: " + n)
c2 = zf.read("classes2.dex"); c4 = zf.read("classes4.dex")
need2 = [b"TapSignKit", b"adbc803ef6afd19016b8d0ca12c2b600", b"LoginTypes", b"DefaultTapLoginFragmentProvider"]
need4 = [b"LfdlInitProvider", b"LfdlPayloadLoader", b"LfdlHooks", b"LfdlJsBridge", b"XGYX"]
for label, blob, need in (("classes2", c2, need2), ("classes4", c4, need4)):
    for token in need:
        if token not in blob:
            raise SystemExit("%s missing %s" % (label, token.decode()))
if b"SignSpoof" in c4:
    raise SystemExit("SignSpoof must not be present")
print("verify: untouched ok, markers ok, classes2=%d classes4=%d" % (len(c2), len(c4)))
PY
echo "[assemble] done -> $FINAL"
echo "[assemble] md5=$(md5 -q "$FINAL") sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}') size=$(wc -c < "$FINAL")"
