#!/usr/bin/env bash
# 月圆之夜星光版出包静态门禁：Guard v2 verify + Manifest 标记 + 1:1 条目核对 + pre_install_gate。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="月圆之夜"
APK="$NIXIANG/08_output/月圆之夜/月圆之夜_1.6.30.5_vc415_yyzy-releaseSigned.apk"
BASE="$NIXIANG/02_apks/月圆之夜/月圆之夜_1.6.30.5_vc415_official.apk"
[ -f "$APK" ] || { echo "ERROR: missing $APK" >&2; exit 1; }
[ -f "$BASE" ] || { echo "ERROR: missing $BASE" >&2; exit 1; }
python3 "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$NIXIANG/mod-menu/mod-menu-games/yyzy" --game-id yyzy --package com.ztgame.yyzy --release --apksigner "$NIXIANG_APKSIGNER"
XGYX_OUT="$(python3 "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$APK" --id XGYX)"
echo "$XGYX_OUT"
echo "$XGYX_OUT" | grep -q 'starry_guard_pin.json' || { echo "ERROR: XGYX cargo missing starry_guard_pin.json" >&2; exit 1; }
MAN="$NIXIANG/13_scratch/yyzy_stage/static_manifest.txt"
rm -f "$MAN"
"$NIXIANG_BUILD_TOOLS/aapt2" dump xmltree --file AndroidManifest.xml "$APK" > "$MAN" 2>/dev/null || "$NIXIANG_BUILD_TOOLS/aapt2.exe" dump xmltree --file AndroidManifest.xml "$APK" > "$MAN"
if grep -q "com.starry.magic.yyzy" "$MAN"; then echo "ERROR: manifest must stay official (no starry component)" >&2; exit 1; fi
grep -q "com.ztgame.ztgameframework.ZTApplication" "$MAN" || { echo "ERROR: official app missing" >&2; exit 1; }
grep -q "androidx.core.app.CoreComponentFactory" "$MAN" || { echo "ERROR: official factory missing" >&2; exit 1; }
python3 - "$APK" "$BASE" <<'PY'
import sys, zipfile, hashlib, struct, zlib
apk, base = zipfile.ZipFile(sys.argv[1]), zipfile.ZipFile(sys.argv[2])
def raw_read(path, info):
    with open(path, "rb") as f:
        f.seek(info.header_offset); h = f.read(30)
        nl, el = struct.unpack_from("<HH", h, 26)
        f.seek(info.header_offset + 30 + nl + el)
        comp = f.read(info.compress_size)
    return comp if info.compress_type == 0 else zlib.decompress(comp, -15)
sig = lambda n: n.startswith("META-INF/")
base_names = [i.filename for i in base.infolist()]
base_non_sig = [n for n in base_names if not sig(n)]
final_non_sig = [i.filename for i in apk.infolist() if not sig(i.filename)]
if final_non_sig != base_non_sig:
    raise SystemExit("ERROR: ZIP entry list/order differs from official")
if hashlib.sha256(apk.read("AndroidManifest.xml")).digest() != hashlib.sha256(base.read("AndroidManifest.xml")).digest():
    raise SystemExit("ERROR: AndroidManifest.xml differs from official")
for n in base_names:
    if sig(n) or n == "classes.dex": continue
    ia, ib = apk.getinfo(n), base.getinfo(n)
    if (ia.CRC, ia.file_size, ia.compress_size) != (ib.CRC, ib.file_size, ib.compress_size):
        raise SystemExit("ERROR: official entry ZIP metadata changed: " + n)
    if hashlib.sha256(apk.read(n)).digest() != hashlib.sha256(base.read(n)).digest():
        raise SystemExit("ERROR: untouched entry changed: " + n)
ia, ib = apk.getinfo("classes.dex"), base.getinfo("classes.dex")
if (ia.compress_size, ia.file_size, ia.CRC) != (ib.compress_size, ib.file_size, ib.CRC):
    raise SystemExit("ERROR: classes.dex ZIP header metadata differs from official")
c1 = raw_read(sys.argv[1], ia)
for token in (b"Lcom/starry/magic/yyzy/YyzyBoot;", b"Lcom/starry/magic/yyzy/YyzyPayloadLoader;", b"Lcom/starry/magic/yyzy/YyzyHooks;", b"Lcom/starry/magic/guard/GuardBoot;", b"com.starry.menu.host.YyzyOverlayHost"):
    if token not in c1: raise SystemExit("ERROR: classes.dex missing " + token.decode())
for bad in (b"YyzyInitProvider", b"classes3.dex", b"assets/starry_guard_pin.json"):
    if bad in c1: raise SystemExit("ERROR: legacy marker in classes.dex " + bad.decode())
print("manifest=official-identical entries=official-identical classes.dex=patched(YyzyBoot+GuardBoot) pin=in-XGYX")
PY
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE"
printf '%s\n' "$(md5sum "$APK" | awk '{print $1}')" > "$SCRIPT_DIR/.static_gates_ok"
echo "STATIC_GATES_OK $APK"
