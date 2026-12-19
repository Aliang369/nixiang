#!/usr/bin/env bash
# 光阴之外 1.0.5 XGYX 装配：引导 dex + Manifest Provider + 广告/登录门控 + 签名 + 插签名块
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GYZW="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$GYZW/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="光阴之外"
VERSION="1.0.5"
PKG="com.shbq.gyzw.ppyx"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_1.0.5_taptap_original.apk"
EXPECT_BASE_MD5="f9013af0ed1a51d624b30f94602968e4"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_xgyx-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_xgyx-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/gyzw_stage"
SMALI="$NIXIANG/01_tools/smali"
APKTOOL="$NIXIANG/01_tools/apktool/apktool"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$GYZW/build/bootstrap/classes5.dex"
PAYLOAD="$GYZW/build/payload/menu.apk"
GUARD_SO="$GYZW/build/payload/libstarryguard.so"
CARGO="$GYZW/build/payload/cargo.bin"
PIN="$GYZW/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work/dex" "$WORK/work/smali_c3" "$WORK/work/smali_c4"
echo "[1/7] extract dex"
"$PY" - "$BASE" "$WORK/work/dex" <<'PY'
import sys, zipfile, os
z = zipfile.ZipFile(sys.argv[1])
for n in ("classes3.dex", "classes4.dex"):
    open(os.path.join(sys.argv[2], n), "wb").write(z.read(n))
PY
echo "[2/7] baksmali + patch + assemble"
bash "$SMALI/baksmali" d -o "$WORK/work/smali_c3" "$WORK/work/dex/classes3.dex" >/dev/null
bash "$SMALI/baksmali" d -o "$WORK/work/smali_c4" "$WORK/work/dex/classes4.dex" >/dev/null
"$PY" "$GYZW/scripts/patch_smali_gyzw.py" "$WORK/work/smali_c3" "$WORK/work/smali_c4"
bash "$SMALI/smali" assemble -o "$WORK/work/classes3.patched.dex" "$WORK/work/smali_c3" >/dev/null
bash "$SMALI/smali" assemble -o "$WORK/work/classes4.patched.dex" "$WORK/work/smali_c4" >/dev/null
bash "$SMALI/baksmali" list classes "$WORK/work/dex/classes3.dex" | sort > "$WORK/work/c3_old.txt"
bash "$SMALI/baksmali" list classes "$WORK/work/classes3.patched.dex" | sort > "$WORK/work/c3_new.txt"
diff -q "$WORK/work/c3_old.txt" "$WORK/work/c3_new.txt" >/dev/null || { echo "ERROR: classes3 class set changed" >&2; exit 1; }
bash "$SMALI/baksmali" list classes "$WORK/work/dex/classes4.dex" | sort > "$WORK/work/c4_old.txt"
bash "$SMALI/baksmali" list classes "$WORK/work/classes4.patched.dex" | sort > "$WORK/work/c4_new.txt"
diff -q "$WORK/work/c4_old.txt" "$WORK/work/c4_new.txt" >/dev/null || { echo "ERROR: classes4 class set changed" >&2; exit 1; }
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
if "com.sp.sdk.core.GameApplication" not in t:
    raise SystemExit("official GameApplication missing in manifest")
if "com.starry.magic.gyzw.GyzwInitProvider" not in t:
    prov = """
        <provider
            android:name="com.starry.magic.gyzw.GyzwInitProvider"
            android:authorities="%s.starryinit"
            android:enabled="true"
            android:exported="false"
            android:initOrder="100" />
""" % pkg
    t = t.replace("</application>", prov + "\n    </application>", 1)
p.write_text(t, encoding="utf-8")
PY
bash "$APKTOOL" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY
echo "[4/7] merge APK"
"$PY" "$GYZW/scripts/merge_apk_gyzw.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes3 "$WORK/work/classes3.patched.dex" --classes4 "$WORK/work/classes4.patched.dex" \
  --classes5 "$D8_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"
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
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$GYZW" --game-id gyzw --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
"$PY" - "$BASE" "$FINAL" "$PKG" <<'PY'
import sys, zipfile, hashlib
base, final, pkg = sys.argv[1], sys.argv[2], sys.argv[3]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
for n in ("classes.dex", "classes2.dex", "resources.arsc", "lib/arm64-v8a/libcocos2djs.so"):
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit("untouched entry changed: " + n)
c3 = zf.read("classes3.dex"); c4 = zf.read("classes4.dex"); c5 = zf.read("classes5.dex")
need3 = [b"GyzwHooks", b"shouldSkipAd", b"TapSignKit", b"6b200b9d0cc957b39b6c0413c39b9a5b", b"LoginTypes"]
need4 = [b"GyzwHooks", b"shouldSkipAd"]
need5 = [b"GyzwInitProvider", b"GyzwPayloadLoader", b"GyzwHooks", b"GyzwJsBridge", b"XGYX"]
for label, blob, need in (("classes3", c3, need3), ("classes4", c4, need4), ("classes5", c5, need5)):
    for token in need:
        if token not in blob:
            raise SystemExit("%s missing %s" % (label, token.decode()))
if b"SignSpoof" in c5:
    raise SystemExit("SignSpoof must not be present")
print("verify: untouched ok, markers ok, classes3=%d classes4=%d classes5=%d" % (len(c3), len(c4), len(c5)))
PY
echo "[assemble] done → $FINAL"
echo "[assemble] md5=$(md5 -q "$FINAL") sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}') size=$(wc -c < "$FINAL")"
