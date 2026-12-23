#!/usr/bin/env bash
# 生存33天 1.0.26 XGYX 装配：classes13/14 + 嵌套 sq_plugin + Manifest Provider + classes18 薄引导 + Guard v2。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SC33="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$SC33/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="生存33天"
VERSION="1.0.26"
PKG="com.lgcb.scsst.sc33ttaptapwz37zgx3.dayssurvive"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_1.0.26_taptap_official_20261223.apk"
EXPECT_BASE_MD5="22f700509e355a6eaf66530dc8676c8e"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_xgyx-unsigned.apk"
SIGNED="$OUT/${GAME}_${VERSION}_xgyx-signed.apk"
FINAL="$OUT/${GAME}_${VERSION}_xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/sc33_stage"
SMALI="$NIXIANG/01_tools/smali"
APKTOOL="$NIXIANG/01_tools/apktool/apktool"
PY="$NIXIANG_PYTHON"
D8_BOOT="$SC33/build/bootstrap/classes18.dex"
PAYLOAD="$SC33/build/payload/menu.apk"
GUARD_SO="$SC33/build/payload/libstarryguard.so"
CARGO="$SC33/build/payload/cargo.bin"
PIN="$SC33/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5 -q "$BASE")"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work/dex" "$WORK/work/smali13" "$WORK/work/smali14" "$WORK/work/smali_plugin4"
echo "[1/8] extract classes13/classes14 and sq_plugin"
"$PY" - "$BASE" "$WORK/work" <<'PY'
import io, os, sys, zipfile
base, out = sys.argv[1], sys.argv[2]
z = zipfile.ZipFile(base)
for n in ("classes13.dex", "classes14.dex"):
    open(os.path.join(out, "dex", n), "wb").write(z.read(n))
name = next(n for n in z.namelist() if n.startswith("assets/sq_plugin_") and n.endswith(".apk"))
data = z.read(name)
open(os.path.join(out, "plugin_orig.apk"), "wb").write(data)
open(os.path.join(out, "plugin_name.txt"), "w", encoding="utf-8").write(name)
pz = zipfile.ZipFile(io.BytesIO(data))
open(os.path.join(out, "dex", "plugin_classes4.dex"), "wb").write(pz.read("classes4.dex"))
print("plugin=", name)
PY
PLUGIN_NAME="$(cat "$WORK/work/plugin_name.txt")"
echo "[2/8] patch classes13 SdkManager + classes14 TapSignKit"
bash "$SMALI/baksmali" d -o "$WORK/work/smali13" "$WORK/work/dex/classes13.dex" >/dev/null
bash "$SMALI/baksmali" d -o "$WORK/work/smali14" "$WORK/work/dex/classes14.dex" >/dev/null
"$PY" "$SC33/scripts/patch_smali_sc33.py" main "$WORK/work/smali13" "$WORK/work/smali14"
bash "$SMALI/smali" assemble -o "$WORK/work/classes13.patched.dex" "$WORK/work/smali13" >/dev/null
bash "$SMALI/smali" assemble -o "$WORK/work/classes14.patched.dex" "$WORK/work/smali14" >/dev/null
for n in 13 14; do
  bash "$SMALI/baksmali" list classes "$WORK/work/dex/classes$n.dex" | sort > "$WORK/work/c$n.old.txt"
  bash "$SMALI/baksmali" list classes "$WORK/work/classes$n.patched.dex" | sort > "$WORK/work/c$n.new.txt"
  diff -q "$WORK/work/c$n.old.txt" "$WORK/work/c$n.new.txt" >/dev/null || { echo "ERROR: classes$n class set changed" >&2; exit 1; }
done
echo "[3/8] patch embedded sq_plugin classes4 TapSignKit"
bash "$SMALI/baksmali" d -o "$WORK/work/smali_plugin4" "$WORK/work/dex/plugin_classes4.dex" >/dev/null
"$PY" "$SC33/scripts/patch_smali_sc33.py" plugin "$WORK/work/smali_plugin4"
bash "$SMALI/smali" assemble -o "$WORK/work/plugin_classes4.patched.dex" "$WORK/work/smali_plugin4" >/dev/null
bash "$SMALI/baksmali" list classes "$WORK/work/dex/plugin_classes4.dex" | sort > "$WORK/work/plugin.old.txt"
bash "$SMALI/baksmali" list classes "$WORK/work/plugin_classes4.patched.dex" | sort > "$WORK/work/plugin.new.txt"
diff -q "$WORK/work/plugin.old.txt" "$WORK/work/plugin.new.txt" >/dev/null || { echo "ERROR: plugin class set changed" >&2; exit 1; }
"$PY" "$SC33/scripts/rebuild_plugin_sc33.py" --orig "$WORK/work/plugin_orig.apk" \
  --dex "$WORK/work/plugin_classes4.patched.dex" --out "$WORK/work/plugin_patched.apk"
echo "[4/8] manifest provider"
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
    zout.writestr(zi, data)
zout.close(); zin.close()
PY
bash "$APKTOOL" d -f -s -o "$WORK/mini_dec" "$WORK/work/mini.apk" >/dev/null
"$PY" - "$WORK/mini_dec/AndroidManifest.xml" "$PKG" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
if "com.starry.magic.sc33.Sc33InitProvider" not in t:
    prov = """
        <provider
            android:name="com.starry.magic.sc33.Sc33InitProvider"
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
echo "[5/8] merge APK"
"$PY" "$SC33/scripts/merge_apk_sc33.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --classes13 "$WORK/work/classes13.patched.dex" --classes14 "$WORK/work/classes14.patched.dex" \
  --classes18 "$D8_BOOT" --plugin-name "$PLUGIN_NAME" --plugin "$WORK/work/plugin_patched.apk" \
  --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED"
echo "[6/8] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"
echo "[7/8] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"
echo "[8/8] verify"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs "$FINAL" | sed -n "1,12p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$SC33" --game-id sc33 --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
"$PY" - "$BASE" "$FINAL" "$PLUGIN_NAME" "$WORK/work/plugin_patched.apk" <<'PY'
import io, sys, zipfile, hashlib, re
base, final, plugin_name, plugin_patched = sys.argv[1:5]
SIG_RE = re.compile(r"^META-INF/(?:MANIFEST\.MF|.*\.(?:SF|RSA|DSA|EC))$", re.I)
def sha_zip_entry(z, n):
    h = hashlib.sha256()
    with z.open(n, "r") as f:
        while True:
            b = f.read(1 << 20)
            if not b: break
            h.update(b)
    return h.hexdigest()
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
nb, nf = set(zb.namelist()), set(zf.namelist())
changed = {"AndroidManifest.xml", "classes13.dex", "classes14.dex", plugin_name}
added = {"classes18.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
removed = {n for n in (nb - nf) if not SIG_RE.match(n)}
added_actual = {n for n in (nf - nb) if not SIG_RE.match(n)}
if removed: raise SystemExit("unexpected removed entries: %r" % sorted(removed))
if added_actual != added: raise SystemExit("added mismatch: %r" % sorted(added_actual))
for n in sorted((nb & nf) - changed):
    if SIG_RE.match(n): continue
    if sha_zip_entry(zb, n) != sha_zip_entry(zf, n):
        raise SystemExit("untouched entry changed: " + n)
for n in sorted(changed):
    if sha_zip_entry(zb, n) == sha_zip_entry(zf, n):
        raise SystemExit("expected changed entry unchanged: " + n)
for i in range(1, 19):
    name = "classes.dex" if i == 1 else "classes%d.dex" % i
    if name not in nf: raise SystemExit("dex sequence gap: " + name)
c13 = zf.read("classes13.dex"); c14 = zf.read("classes14.dex"); c18 = zf.read("classes18.dex")
plugin = zf.read(plugin_name)
if plugin != open(plugin_patched, "rb").read():
    raise SystemExit("embedded plugin differs from patched build")
pz = zipfile.ZipFile(io.BytesIO(plugin))
plugin_dex = pz.read("classes4.dex")
need13 = [b"Lcom/starry/magic/sc33/Sc33Hooks;", b"shouldSkipAd", b"SdkShowAdReward"]
need14 = [b"TapSignKit", b"8fa00ae1397609e5e09ff34cc43030e3"]
need18 = [b"Sc33InitProvider", b"Sc33PayloadLoader", b"Sc33Hooks", b"Sc33JsBridge", b"XGYX"]
for label, blob, need in (("classes13", c13, need13), ("classes14", c14, need14), ("classes18", c18, need18), ("sq_plugin/classes4", plugin_dex, need14)):
    for token in need:
        if token not in blob:
            raise SystemExit("%s missing %s" % (label, token.decode()))
if b"gyzw" in c18.lower() or b"gyzw" in c13.lower():
    raise SystemExit("reference-game marker leaked into dex")
print("verify: untouched=%d changed=%d added=%d; markers ok; classes18=%d plugin=%d" % (
    len(nb - changed), len(changed), len(added_actual), len(c18), len(plugin)))
PY
echo "[assemble] done -> $FINAL"
echo "[assemble] md5=$(md5 -q "$FINAL") sha256=$(shasum -a 256 "$FINAL" | awk '{print $1}') size=$(wc -c < "$FINAL")"
