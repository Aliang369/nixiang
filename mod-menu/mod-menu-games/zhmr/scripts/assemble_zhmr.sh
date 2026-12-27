#!/usr/bin/env bash
# 战魂铭人 3.9.0（vc20690 / hotfix 3.9.0.2）TapTap — 新 mod-menu 私有工程外科组装 + Guard v2 正式包
#
# 与 3.8.0 旧菜单包的差异：本包走新 mod-menu 形态
#   官方 dex/arsc 逐字节保留 → 新增 classes4.dex（薄引导 bootstrap）
#   → 新增 libstarryguard.so + assets/starry_guard_pin.json
#   → XGYX 签名块载荷（menu.apk + libzhmr_hook.so + meta.json）
#   → Manifest 只在 <application> 首子节点插入 ZhmrInitProvider
# 本版无 TapTap 登录 dex 补丁、无签名 killer dex（3.9.0 底包实测 com/taptap 只有
# openlog + update 两个模块，不含登录 SDK，无需 isClientLogin 改写）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ZHMR="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$ZHMR/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="战魂铭人"
VER_SHORT="3.9.0"
PKG="com.chillyroom.zhmr.yw"
BASE="$NIXIANG/02_apks/$GAME/zhmr_${VER_SHORT}_taptap_原版.apk"
EXPECT_BASE_MD5="17b4ecfc07c80fc415955d72c1b9de2e"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VER_SHORT}_zhmr-unsigned.apk"
SIGNED="$OUT/${GAME}_${VER_SHORT}_zhmr-signed.apk"
FINAL="$OUT/${GAME}_${VER_SHORT}_zhmr-xgyx-releaseSigned.apk"
WORK="$NIXIANG/13_scratch/zhmr_390/assemble"
APKTOOL_JAR="$NIXIANG/01_tools/apktool/apktool.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
PY="${NIXIANG_PYTHON:-python}"
D8_BOOT="$ZHMR/build/bootstrap/classes4.dex"
PAYLOAD="$ZHMR/build/payload/menu.apk"
GUARD_SO="$ZHMR/build/payload/libstarryguard.so"
CARGO="$ZHMR/build/payload/cargo.bin"
PIN="$ZHMR/build/payload/starry_guard_pin.json"
for f in "$BASE" "$D8_BOOT" "$PAYLOAD" "$GUARD_SO" "$CARGO" "$PIN" "$APKTOOL_JAR" "$AAPT2"; do [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
[ "$(md5sum "$BASE" | awk '{print $1}')" = "$EXPECT_BASE_MD5" ] || { echo "ERROR: base md5 mismatch" >&2; exit 1; }
mkdir -p "$OUT" "$WORK"
rm -rf "$WORK/work" "$WORK/mini_dec"
mkdir -p "$WORK/work"
echo "[1/6] manifest provider (first child; official Application/Factory kept)"
"$PY" - "$BASE" "$WORK/work/mini.apk" <<'PY'
import sys, zipfile
keep = ("AndroidManifest.xml", "resources.arsc", "classes.dex")
zin = zipfile.ZipFile(sys.argv[1]); zout = zipfile.ZipFile(sys.argv[2], "w")
for info in zin.infolist():
    name = info.filename
    if name not in keep and not name.startswith("res/"): continue
    data = zin.read(name)
    zi = zipfile.ZipInfo(name, date_time=info.date_time)
    zi.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else zipfile.ZIP_DEFLATED
    zi.external_attr = info.external_attr
    zout.writestr(zi, data)
zout.close(); zin.close()
PY
"$JAVA_BIN" -Xmx2g -jar "$APKTOOL_JAR" d -f -s -o "$WORK/mini_dec" "$WORK/work/mini.apk" >/dev/null
"$PY" - "$WORK/mini_dec/AndroidManifest.xml" "$PKG" <<'PY'
import sys, re
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
if "com.starry.magic.zhmr.ZhmrInitProvider" in t: raise SystemExit("provider unexpectedly already present")
m = re.search(r"<application\b[^>]*>", t, re.S)
if not m: raise SystemExit("application tag missing")
prov = ('\n        <provider\n'
        '            android:name="com.starry.magic.zhmr.ZhmrInitProvider"\n'
        '            android:authorities="%s.starryinit"\n'
        '            android:enabled="true"\n'
        '            android:exported="false"\n'
        '            android:initOrder="100" />\n') % pkg
t = t[:m.end()] + prov + t[m.end():]
p.write_text(t, encoding="utf-8")
PY
"$JAVA_BIN" -Xmx2g -jar "$APKTOOL_JAR" b -f "$WORK/mini_dec" -o "$WORK/work/mini_patched.apk" >/dev/null
"$PY" - "$WORK/work/mini_patched.apk" "$WORK/work/AndroidManifest.xml" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("AndroidManifest.xml"))
PY

echo "[2/6] merge APK (replace Manifest; add classes4 bootstrap, Guard so, pin)"
"$PY" "$ZHMR/scripts/merge_apk_zhmr.py" --base "$BASE" --manifest "$WORK/work/AndroidManifest.xml" \
  --bootstrap "$D8_BOOT" --guard-so "$GUARD_SO" --pin "$PIN" --out "$UNSIGNED" \
  --work "$WORK/merge"

echo "[3/6] zipalign + sign"
"$NIXIANG_ZIPALIGN" -f -p 4 "$UNSIGNED" "$WORK/work/aligned.apk"
rm -f "$SIGNED" "$FINAL" "$FINAL.idsig"
"$NIXIANG_APKSIGNER" sign --ks "$NIXIANG/01_tools/starry_release.jks" --ks-key-alias starry \
  --ks-pass pass:starry2026 --key-pass pass:starry2026 \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$SIGNED" "$WORK/work/aligned.apk"

echo "[4/6] insert XGYX"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" insert --in "$SIGNED" --out "$FINAL" --id XGYX --value "$CARGO"

echo "[5/6] verify signature/container/Guard"
"$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 30 "$FINAL" | sed -n "1,14p"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$FINAL" --game-dir "$ZHMR" --game-id zhmr --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
echo "[6/6] static structure assertions"
"$PY" - "$BASE" "$FINAL" <<'PY'
import sys, zipfile, hashlib
base, final = sys.argv[1], sys.argv[2]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
sig = lambda n: n.startswith("META-INF/")
replaced = {"AndroidManifest.xml"}
added_expected = {"classes4.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit("missing base entry: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest():
        raise SystemExit("untouched entry changed: " + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
if extra != added_expected: raise SystemExit("unexpected added entries: %r" % sorted(extra))
for critical in ("resources.arsc", "lib/arm64-v8a/libil2cpp.so",
                 "assets/bin/Data/Managed/Metadata/global-metadata.dat",
                 "lib/arm64-v8a/libunity.so", "classes.dex", "classes2.dex", "classes3.dex"):
    if critical in replaced or critical in extra:
        raise SystemExit("critical original entry changed: " + critical)
c5 = zf.read("classes4.dex")
for token in (b"ZhmrInitProvider", b"ZhmrPayloadLoader", b"ZhmrHooks", b"zhmr_app_name",
              b"GuardBoot", b"GuardEd25519"):
    if token not in c5: raise SystemExit("classes4 missing " + token.decode())
for n in ("classes.dex", "classes2.dex", "classes3.dex", "classes4.dex"):
    print("  %s size=%d sha256=%s" % (n, len(zf.read(n)), hashlib.sha256(zf.read(n)).hexdigest()))
print("verify: unchanged=%d replaced=%s added=%s" % (unchanged, sorted(replaced), sorted(extra)))
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$FINAL" > "$WORK/work/final_manifest.txt"
grep -q 'com.chillyroom.zhmr.yw.starryinit' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider authority missing" >&2; exit 1; }
grep -q 'com.starry.magic.zhmr.ZhmrInitProvider' "$WORK/work/final_manifest.txt" || { echo "ERROR: provider class missing" >&2; exit 1; }
"$PY" "$ZHMR/scripts/_check_structure.py" "$FINAL"

echo "[assemble] done -> $FINAL"
ls -l "$FINAL"
