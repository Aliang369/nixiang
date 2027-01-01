#!/usr/bin/env bash
# 爆裂防线 1.03.02 — 新菜单 blfx 星光版外科装配 + Guard v2 pin/XGYX + release verify
# 蓝本口径：最小侵入（保留官方 Application/CoreComponentFactory/classes2.dex/libil2cpp/metadata），单正式包。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BLFX="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$BLFX/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python3}"
GAME="爆裂防线"
VERSION="1.03.02"
PKG="com.muyegame.blfx"
BASE="${BLFX_BASE_APK:-$NIXIANG/02_apks/爆裂防线.apk}"
EXPECT_BASE_MD5="${BLFX_BASE_MD5:-9cd21a20fe7273a2f15c6ff0643d198e}"
OUT_DIR="$NIXIANG/08_output/$GAME"
FINAL="$OUT_DIR/${GAME}_${VERSION}_blfx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/blfx/stage"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
BOOT="$BLFX/build/bootstrap/bootstrap.dex"
KILLER="$BLFX/build/killer/killer.dex"
PATCHED_CLASSES="$BLFX/build/patched/classes.dex"
GUARD_SO="$BLFX/build/payload/libstarryguard.so"
CARGO="$BLFX/build/payload/cargo.bin"
PIN="$BLFX/build/payload/starry_guard_pin.json"
for f in "$BASE" "$BOOT" "$KILLER" "$PATCHED_CLASSES" "$GUARD_SO" "$CARGO" "$PIN" "$APKTOOL_JAR" "$AAPT2"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
GOT="$(md5sum "$BASE" | awk '{print $1}')"
[ "$GOT" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5=$GOT != $EXPECT_BASE_MD5" >&2; exit 1; }
mkdir -p "$OUT_DIR"
rm -rf "$WORK"
mkdir -p "$WORK/work"
w() { cygpath -m "$1"; }

echo "[1/6] patch binary manifest: add BlfxInitProvider (keep official Application / CoreComponentFactory / MainActivity)"
"$PY" - "$(w "$BASE")" "$(w "$WORK/work/mini.apk")" <<'PY'
import sys, zipfile
keep = ("AndroidManifest.xml", "resources.arsc")
zin = zipfile.ZipFile(sys.argv[1]); zout = zipfile.ZipFile(sys.argv[2], "w")
for info in zin.infolist():
    name = info.filename
    if name not in keep and not name.startswith("res/"):
        continue
    data = zin.read(name)
    zi = zipfile.ZipInfo(name, date_time=info.date_time)
    zi.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else zipfile.ZIP_DEFLATED
    zi.external_attr = info.external_attr
    zout.writestr(zi, data)
zout.close(); zin.close()
PY
"$JAVA_BIN" -Xmx2g -jar "$(w "$APKTOOL_JAR")" d -f -s -o "$(w "$WORK/mini_dec")" "$(w "$WORK/work/mini.apk")" >/dev/null
"$PY" - "$(w "$WORK/mini_dec/AndroidManifest.xml")" "$PKG" <<'PY'
import sys, re
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
if "com.unity3d.player.MyMainActivity" not in t:
    raise SystemExit("official MyMainActivity missing in manifest")
if "androidx.core.app.CoreComponentFactory" not in t:
    raise SystemExit("official CoreComponentFactory missing in manifest")
if "com.starry.magic.blfx.BlfxInitProvider" in t:
    raise SystemExit("BlfxInitProvider unexpectedly already in manifest")
m = re.search(r"<application\b[^>]*>", t, re.S)
if not m:
    raise SystemExit("application tag missing")
prov = ('\n        <provider\n'
        '            android:name="com.starry.magic.blfx.BlfxInitProvider"\n'
        '            android:authorities="%s.starryinit"\n'
        '            android:enabled="true"\n'
        '            android:exported="false"\n'
        '            android:initOrder="2147483647" />\n') % pkg
t = t[:m.end()] + prov + t[m.end():]
p.write_text(t, encoding="utf-8")
print("manifest text patched: BlfxInitProvider inserted as first child of <application>, initOrder=max")
PY
"$JAVA_BIN" -Xmx2g -jar "$(w "$APKTOOL_JAR")" b -f -s -o "$(w "$WORK/work/mini_patched.apk")" "$(w "$WORK/mini_dec")" >/dev/null
"$PY" - "$(w "$WORK/work/mini_patched.apk")" "$(w "$WORK/work/AndroidManifest.xml")" <<'PY'
import sys, zipfile
data = zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml")
assert data[:4] == b"\x03\x00\x08\x00", "rebuilt AndroidManifest is not binary AXML"
open(sys.argv[2], "wb").write(data)
PY

echo "[2/6] surgical merge"
"$PY" "$(w "$SCRIPT_DIR/merge_apk_blfx.py")" --base "$(w "$BASE")" \
  --manifest "$(w "$WORK/work/AndroidManifest.xml")" \
  --patched-classes "$(w "$PATCHED_CLASSES")" \
  --bootstrap "$(w "$BOOT")" --killer "$(w "$KILLER")" \
  --guard-so "$(w "$GUARD_SO")" --pin "$(w "$PIN")" \
  --out "$(w "$WORK/work/merged-unsigned.apk")"

echo "[3/6] zipalign + sign (StarryMagic v1/v2/v3)"
"$NIXIANG_ZIPALIGN" -f -p 4 "$(w "$WORK/work/merged-unsigned.apk")" "$(w "$WORK/work/aligned.apk")"
"$NIXIANG_APKSIGNER" sign --ks "$(w "$NIXIANG/01_tools/starry_release.jks")" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$(w "$WORK/work/signed.apk")" "$(w "$WORK/work/aligned.apk")"

echo "[4/6] insert XGYX cargo into signing block"
"$PY" "$(w "$NIXIANG/mod-menu/tools/xgyx_tool.py")" insert \
  --in "$(w "$WORK/work/signed.apk")" --out "$(w "$FINAL")" --id XGYX --value "$(w "$CARGO")"

echo "[5/6] signature / XGYX / Guard release verify"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 23 "$(w "$FINAL")" | sed -n "1,12p"
"$PY" "$(w "$NIXIANG/mod-menu/tools/xgyx_tool.py")" verify "$(w "$FINAL")" --id XGYX
"$PY" "$(w "$NIXIANG/mod-menu/tools/guard_build.py")" verify \
  --apk "$(w "$FINAL")" --game-dir "$(w "$BLFX")" --game-id blfx --package "$PKG" \
  --release --apksigner "$(w "$NIXIANG_APKSIGNER")"

echo "[6/6] static entry & marker assertions"
RESULT_JSON="$BLFX/build/payload/assemble_result.json"
"$PY" - "$(w "$BASE")" "$(w "$FINAL")" "$(w "$RESULT_JSON")" <<'PY'
import sys, zipfile, hashlib, json
base, final, outj = sys.argv[1], sys.argv[2], sys.argv[3]
base, final = sys.argv[1], sys.argv[2]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: n.startswith("META-INF/")
repl = {"AndroidManifest.xml", "classes.dex"}
added_expected = {"lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
changed, unchanged = [], 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in repl:
        continue
    if n not in zf.namelist():
        raise SystemExit("missing base entry in final: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit("untouched base entry changed: " + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
dex_added = {n for n in extra if n.startswith("classes") and n.endswith(".dex")}
if len(dex_added) != 2:
    raise SystemExit("expected exactly 2 added dex entries, got: %r" % sorted(extra))
if (extra - dex_added) != added_expected:
    raise SystemExit("unexpected non-dex added entries: %r" % sorted(extra))
if zf.read("classes.dex") == zb.read("classes.dex"):
    raise SystemExit("classes.dex was not patched")
if zf.read("classes2.dex") != zb.read("classes2.dex"):
    raise SystemExit("classes2.dex changed")
dex_names = sorted(n for n in zf.namelist() if n.startswith("classes") and n.endswith(".dex"))
idxs = sorted(int(n[len("classes"):-len(".dex")] or "1") for n in dex_names)
if idxs != list(range(1, len(idxs) + 1)):
    raise SystemExit("dex indices not contiguous from 1: %r" % idxs)
boot_hits = [n for n in sorted(dex_added) if b"BlfxInitProvider" in zf.read(n)]
killer_hits = [n for n in sorted(dex_added) if b"Lbin/mt/signature/KillerApplication193;" in zf.read(n)]
if len(boot_hits) != 1 or len(killer_hits) != 1 or boot_hits[0] == killer_hits[0]:
    raise SystemExit("boot/killer dex selector not unique: boot=%r killer=%r" % (boot_hits, killer_hits))
boot_name, killer_name = boot_hits[0], killer_hits[0]
c1 = zf.read("classes.dex")
cb = zf.read(boot_name)
ck = zf.read(killer_name)
for tok in (b"36dd267f3795083800ebc2f28a90a530", b"TapSignKit", b"GatekeeperRepository", b"DefaultTapLoginFragmentProvider", b"ClientLoginUtils"):
    if tok not in c1: raise SystemExit("patched classes.dex missing marker %r" % tok)
for tok in (b"BlfxInitProvider", b"BlfxPayloadLoader", b"BlfxHooks", b"BlfxResourceContext", b"GuardBoot", b"GuardEd25519"):
    if tok not in cb: raise SystemExit("bootstrap dex missing marker %r" % tok)
for bad in (b"StarryInitProvider", b"SignSpoof", b"libstarry_magic", b"MenuService"):
    if bad in cb: raise SystemExit("bootstrap dex has forbidden marker %r" % bad)
for tok in (b"KillerApplication193", b"com.muyegame.blfx", b"bin/mt/signature"):
    if tok not in ck: raise SystemExit("killer dex missing marker %r" % tok)
summary = {
    "boot_dex": boot_name, "killer_dex": killer_name,
    "unchanged_entries": unchanged,
    "added_entries": sorted(extra), "replaced_entries": sorted(repl),
    "apk_sha256": hashlib.sha256(open(final, "rb").read()).hexdigest(),
    "apk_md5": hashlib.md5(open(final, "rb").read()).hexdigest(),
}
open(outj, "w", encoding="utf-8").write(json.dumps(summary, ensure_ascii=False, indent=2))
print("entry audit PASS:", json.dumps(summary, ensure_ascii=False))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$(w "$FINAL")" > "$WORK/final_manifest.txt"
grep -q "com.starry.magic.blfx.BlfxInitProvider" "$WORK/final_manifest.txt" || { echo "ERROR: BlfxInitProvider missing in final manifest" >&2; exit 1; }
grep -q "androidx.core.app.CoreComponentFactory" "$WORK/final_manifest.txt" || { echo "ERROR: CoreComponentFactory missing in final manifest" >&2; exit 1; }
grep -q "com.unity3d.player.MyMainActivity" "$WORK/final_manifest.txt" || { echo "ERROR: MyMainActivity missing in final manifest" >&2; exit 1; }
echo "[assemble] done -> $FINAL"
