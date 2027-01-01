#!/usr/bin/env bash
# 追迹迷城 1.0.20261231 — zjmc 新菜单正式包静态门禁
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="追迹迷城"
VERSION="1.0.20261231"
PKG="com.TeaMelo.DungeonChasers"
BASE="$NIXIANG/02_apks/${GAME}.apk"
APK="$NIXIANG/08_output/$GAME/${GAME}_${VERSION}_zjmc-releaseSigned.apk"
GAME_DIR="$NIXIANG/mod-menu/mod-menu-games/zjmc"
PY="${NIXIANG_PYTHON:-python}"
for f in "$BASE" "$APK" "$GAME_DIR/native/ZjmcMod.cpp"; do [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done

echo "[1/8] Guard v2 release pin verify"
"$PY" - "$APK" "$NIXIANG/04_scripts/追迹迷城/pipeline.json" <<'PY'
import base64, json, sys, zipfile
apk, pipeline = sys.argv[1:3]
with zipfile.ZipFile(apk) as z:
    pin = json.loads(z.read("assets/starry_guard_pin.json"))
    manifest = json.loads(base64.b64decode(pin["manifest_b64"]))
params = json.load(open(pipeline, encoding="utf-8"))["params"]
for key in ("game_id", "package", "guard_core_build_id", "guard_watermark", "guard_params_variant"):
    pin_key = {"guard_core_build_id": "core_build_id", "guard_watermark": "watermark", "guard_params_variant": "params_variant"}.get(key, key)
    if str(pin.get(pin_key, manifest.get(pin_key))) != str(params[key]): raise SystemExit("Guard pin mismatch: " + key)
if sorted(params["guard_layer_order"]) != list(range(12)): raise SystemExit("layer_order is not a permutation")
if manifest.get("core_build_id") != params["guard_core_build_id"]: raise SystemExit("manifest core mismatch")
print("guard pin=ok; core=%s; watermark=%s; layer_order=%s" % (params["guard_core_build_id"], params["guard_watermark"], params["guard_layer_order"]))
PY

echo "[2/8] XGYX verify"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$APK" --id XGYX

echo "[3/8] apksigner v1/v2/v3"
SIG_OUT="$("$NIXIANG_APKSIGNER" verify --verbose --print-certs --min-sdk-version 21 "$APK")"
printf '%s\n' "$SIG_OUT" | sed -n "1,12p"
printf '%s\n' "$SIG_OUT" | grep -q "Verified using v1 scheme (JAR signing): true" || { echo "ERROR: v1 signature not verified" >&2; exit 1; }
printf '%s\n' "$SIG_OUT" | grep -q "Verified using v2 scheme (APK Signature Scheme v2): true" || { echo "ERROR: v2 signature not verified" >&2; exit 1; }
printf '%s\n' "$SIG_OUT" | grep -q "Verified using v3 scheme (APK Signature Scheme v3): true" || { echo "ERROR: v3 signature not verified" >&2; exit 1; }

echo "[4/8] release code clean"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$GAME_DIR/native/ZjmcMod.cpp"

echo "[5/8] template and other-game isolation"
if ! git -C "$NIXIANG" diff --quiet -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/bootstrap-shared mod-menu/tools; then
  echo "ERROR: shared mod-menu template changed" >&2; exit 1
fi
OTHER="$(git -C "$NIXIANG" diff --name-only -- mod-menu/mod-menu-games | grep -v '^mod-menu/mod-menu-games/zjmc/' | grep -v '^mod-menu/mod-menu-games/hlsd/' || true)"
if [ -n "$OTHER" ]; then echo "ERROR: other game private project changed:" >&2; printf '%s\n' "$OTHER" >&2; exit 1; fi
echo "template=clean; other-game tracked diff (excluding zjmc private + preexisting hlsd)=none"

echo "[6/8] APK structure and fingerprints"
"$PY" - "$BASE" "$APK" "$NIXIANG/04_scripts/追迹迷城/pipeline.json" <<'PY'
import sys, zipfile, hashlib, json
base, final, pipeline = sys.argv[1:4]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
for info in zb.infolist():
    n = info.filename
    if info.is_dir() or n in ("AndroidManifest.xml", "classes4.dex") or n.startswith("META-INF/"): continue
    if n not in zf.namelist(): raise SystemExit("base entry removed: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit("untouched entry changed: " + n)
for n in ("classes6.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"):
    if n not in zf.namelist(): raise SystemExit("new entry missing: " + n)
if "lib/arm64-v8a/libstarry_magic.so" in zf.namelist(): raise SystemExit("old menu so present")
lib = zf.read("lib/arm64-v8a/libil2cpp.so")
if hashlib.sha256(lib).hexdigest() != "8ee65a8bd938183ab2912ec82c6b0c6aca8235f1ec7d60ab2304c0b8371c4e9f": raise SystemExit("libil2cpp sha256 mismatch")
meta = zf.read("assets/bin/Data/Managed/Metadata/global-metadata.dat")
if hashlib.sha256(meta).hexdigest() != "aa04731de9509bd2c865274ef69152d9d2681f811916bb2a61190164e1f4e61c": raise SystemExit("metadata sha256 mismatch")
c6 = zf.read("classes6.dex")
for token in (b"ZjmcInitProvider", b"ZjmcPayloadLoader", b"ZjmcHooks", b"ZjmcResourceContext", b"GuardBoot", b"GuardEd25519"):
    if token not in c6: raise SystemExit("classes6 missing " + token.decode())
c4 = zf.read("classes4.dex")
if b"TapSignKit" not in c4 or b"getSign" not in c4: raise SystemExit("classes4 TapSignKit marker missing")
params = json.load(open(pipeline, encoding="utf-8"))["params"]
order = params["guard_layer_order"]
core = params["guard_core_build_id"]
if sorted(order) != list(range(12)): raise SystemExit("layer_order is not a permutation")
if core not in zf.read("assets/starry_guard_pin.json").decode("utf-8", "ignore"): raise SystemExit("pin core mismatch")
print("structure=ok; layer_order=%s; core=%s" % (order, core))
PY

echo "[7/8] manifest provider and official components"
"$PY" - "$BASE" "$APK" "$NIXIANG_BUILD_TOOLS/aapt2.exe" <<'PY'
import subprocess, sys
base, final, aapt2 = sys.argv[1:4]
def tree(p): return subprocess.check_output([aapt2, "dump", "xmltree", p, "--file", "AndroidManifest.xml"], text=True, errors="replace")
bt, ft = tree(base), tree(final)
def count(t, s): return sum(1 for l in t.splitlines() if l.strip().startswith(s))
for s, want in (("E: provider", 1), ("E: service", 0), ("E: activity", 0), ("E: uses-permission", 0)):
    got = count(ft, s) - count(bt, s)
    if got != want: raise SystemExit("manifest delta %s=%d expected %d" % (s, got, want))
for must in ("com.starry.magic.zjmc.ZjmcInitProvider", "com.TeaMelo.DungeonChasers.starryinit", "com.unity3d.player.UnityPlayerActivity", "androidx.core.app.CoreComponentFactory"):
    if must not in ft: raise SystemExit("final manifest missing " + must)
if "StarryInitProvider" in ft or "com.starry.magic.menu.MenuService" in ft: raise SystemExit("old menu component present")
print("manifest=ok: provider +1, service/activity/permission delta 0")
PY

echo "[8/8] final classes4 TapSDK patch verify"
CHECK="$NIXIANG/13_scratch/zjmc_gate_check"
rm -rf "$CHECK"; mkdir -p "$CHECK"
"$PY" - "$APK" "$CHECK/classes4.dex" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("classes4.dex"))
PY
"$NIXIANG_JAVA17/bin/java" -Xmx4g -jar "$NIXIANG/01_tools/smali/baksmali-fat.jar" d "$CHECK/classes4.dex" -o "$CHECK/smali"
"$PY" "$NIXIANG/04_scripts/追迹迷城/patch_zjmc_tapsdk_static.py" --verify "$CHECK/smali"
rm -rf "$CHECK"
echo "[PASS] zjmc static gates"
