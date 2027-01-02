#!/usr/bin/env bash
# 现代战舰 — xdzj 新菜单星光版 L1 静态门禁（Guard v2 / 随机12层 / XGYX / 模板隔离 / 官方字节保真 / 功能边界）
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PKG="com.Shooter.ModernWarships"
BASE="$NIXIANG/02_apks/Modern Warships(官方原版).apk"
STAGE_FINAL="$NIXIANG/13_scratch/xdzj_stage/work/final.apk"
OUT_DIR="$NIXIANG/08_output/现代战舰"
GAME_DIR="$NIXIANG/mod-menu/mod-menu-games/xdzj"
PIPELINE="$SCRIPT_DIR/pipeline.json"
PY="${NIXIANG_PYTHON:-python}"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"; [ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
APKSIGNER_JAR="$NIXIANG_BUILD_TOOLS/lib/apksigner.jar"
AAPT2="$NIXIANG_BUILD_TOOLS/aapt2.exe"; [ -f "$AAPT2" ] || AAPT2="$NIXIANG_BUILD_TOOLS/aapt2"

[ -s "$STAGE_FINAL" ] || { echo "ERROR: missing staged final APK $STAGE_FINAL" >&2; exit 1; }
FINAL="$STAGE_FINAL"
for f in "$BASE" "$GAME_DIR/native/XdzjMod.cpp" "$NIXIANG/10_docs/现代战舰/xdzj_menu_template.json"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
if ls "$OUT_DIR"/*_xdzj-releaseSigned.apk >/dev/null 2>&1; then
  for f in "$OUT_DIR"/*_xdzj-releaseSigned.apk; do
    [ "$(sha256sum "$f" | awk '{print $1}')" = "$(sha256sum "$FINAL" | awk '{print $1}')" ] || { echo "ERROR: 08_output APK differs staged FINAL: $f" >&2; exit 1; }
  done
fi

echo "[1/9] Guard v2 release verify"
"$PY" "$NIXIANG/mod-menu/tools/guard_build.py" verify \
  --apk "$FINAL" --game-dir "$GAME_DIR" --game-id xdzj --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"

echo "[2/9] Guard v2 12层随机与 pin/state/pipeline 一致性"
"$PY" - "$FINAL" "$GAME_DIR/build/guard/state.json" "$PIPELINE" <<'PY'
import sys, json, zipfile, base64
apk, st_path, pipe_path = sys.argv[1:4]
st = json.load(open(st_path, encoding="utf-8"))
with zipfile.ZipFile(apk) as z:
    pin = json.loads(z.read("assets/starry_guard_pin.json"))
    manifest = json.loads(base64.b64decode(pin["manifest_b64"]))
lo = st.get("layer_order")
if sorted(lo or []) != list(range(12)):
    raise SystemExit("state layer_order is not a permutation of 0..11")
if st.get("schema") != 2 or manifest.get("schema") != 2 or pin.get("schema") != 2:
    raise SystemExit("Guard v2 schema != 2")
if pin.get("core_build_id") != st.get("core_build_id") or manifest.get("core_build_id") != st.get("core_build_id"):
    raise SystemExit("core_build_id mismatch between state/pin/manifest")
if pin.get("watermark") != st.get("watermark") or manifest.get("watermark") != st.get("watermark"):
    raise SystemExit("mismatch field: watermark")
if manifest.get("params_variant") != st.get("params_variant"):
    raise SystemExit("mismatch field: params_variant")
import os
if os.path.exists(pipe_path):
    p = json.load(open(pipe_path, encoding="utf-8")).get("params") or {}
    if p.get("guard_core_build_id") and p["guard_core_build_id"] != st["core_build_id"]:
        raise SystemExit("pipeline guard_core_build_id stale vs state")
    if p.get("guard_layer_order") and p["guard_layer_order"] != lo:
        raise SystemExit("pipeline guard_layer_order differs state layer_order")
    if p.get("guard_params_variant") is not None and p["guard_params_variant"] != st["params_variant"]:
        raise SystemExit("pipeline guard_params_variant differs state")
print("guard v2 schema2 + 12-layer order ok: core=%s variant=%s layer_order=%s" % (st["core_build_id"], st["params_variant"], lo))
PY

echo "[3/9] XGYX container verify"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX

echo "[4/9] apksigner v1/v2/v3 and StarryMagic cert pin"
SIG_OUT="$("$JAVA_BIN" -jar "$APKSIGNER_JAR" verify --verbose --print-certs --min-sdk-version 21 "$FINAL")"
printf '%s\n' "$SIG_OUT" | sed -n "1,8p"
printf '%s\n' "$SIG_OUT" | grep -q "Verified using v1 scheme (JAR signing): true" || { echo "ERROR: v1 false" >&2; exit 1; }
printf '%s\n' "$SIG_OUT" | grep -q "Verified using v2 scheme (APK Signature Scheme v2): true" || { echo "ERROR: v2 false" >&2; exit 1; }
printf '%s\n' "$SIG_OUT" | grep -q "Verified using v3 scheme (APK Signature Scheme v3): true" || { echo "ERROR: v3 false" >&2; exit 1; }
printf '%s\n' "$SIG_OUT" | grep -i "certificate SHA-256 digest:" | grep -qi "83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d" || { echo "ERROR: signer cert sha256 not starry release cert" >&2; exit 1; }

echo "[5/9] release code clean"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" \
  --cpp "$GAME_DIR/native/XdzjMod.cpp" \
  --cpp "$GAME_DIR/native/FastReload.cpp"

echo "[6/9] template and other-game isolation"
if ! git -C "$NIXIANG" diff --quiet -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/bootstrap-shared mod-menu/tools mod-menu/guard; then
  echo "ERROR: shared mod-menu template tracked diff non-empty" >&2; exit 1
fi
UNTRACKED_SHARED="$(git -C "$NIXIANG" status --porcelain -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/bootstrap-shared mod-menu/tools mod-menu/guard || true)"
if [ -n "$UNTRACKED_SHARED" ]; then echo "ERROR: untracked files in shared template dirs:" >&2; printf '%s\n' "$UNTRACKED_SHARED" >&2; exit 1; fi
OTHER="$(git -C "$NIXIANG" diff --name-only -- mod-menu/mod-menu-games || true)"
if [ -n "$OTHER" ]; then echo "ERROR: other game tracked files changed:" >&2; printf '%s\n' "$OTHER" >&2; exit 1; fi
echo "shared template tracked diff/untracked clean; other-game tracked diff clean"

echo "[7/9] APK structure, byte-fidelity and official fingerprints"
"$PY" - "$BASE" "$FINAL" "$GAME_DIR/build/bootstrap/classes5.dex" "$GAME_DIR/build/killer/killer.dex" <<'PY'
import sys, zipfile, hashlib
base, final, dex5, kdex = sys.argv[1:5]
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
new_entries = {"classes5.dex", "classes6.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
bn = set(n for n in zb.namelist() if not n.startswith("META-INF/"))
fn = set(n for n in zf.namelist() if not n.startswith("META-INF/"))
if fn - bn != new_entries: raise SystemExit("new entries mismatch: %r" % sorted(fn - bn))
if bn - fn: raise SystemExit("missing base entries: %r" % sorted(bn - fn))
if len(zf.namelist()) != len(set(zf.namelist())): raise SystemExit("duplicate zip entries")
import re
sig_re = re.compile(r'^META-INF/(?:MANIFEST\.MF|.*\.(?:SF|RSA|DSA|EC))$', re.I)
for n in (x for x in zb.namelist() if x.startswith("META-INF/")):
    if not sig_re.match(n) and n not in zf.namelist():
        raise SystemExit("non-signature META-INF removed: " + n)

def sh(z, info):
    h = hashlib.sha256()
    with z.open(info) as f:
        while True:
            b = f.read(4 << 20)
            if not b: break
            h.update(b)
    return h.hexdigest()

cnt = 0
for info in zb.infolist():
    n = info.filename
    if sig_re.match(n) or n == "AndroidManifest.xml" or info.is_dir(): continue
    if sh(zb, info) != sh(zf, zf.getinfo(n)): raise SystemExit("base entry changed: " + n)
    cnt += 1
c5 = zf.read("classes5.dex")
if c5 != open(dex5, "rb").read(): raise SystemExit("classes5.dex mismatch")
if zf.read("classes6.dex") != open(kdex, "rb").read(): raise SystemExit("classes6 killer dex mismatch")
c6 = zf.read("classes6.dex")
if b"KillerApplication193" not in c6 or b"com.Shooter.ModernWarships" not in c6 or b"@@" in c6:
    raise SystemExit("classes6 killer tokens invalid")
for t in (b"XdzjInitProvider", b"XdzjPayloadLoader", b"GuardBoot", b"GuardEd25519"):
    if t not in c5: raise SystemExit("classes5 missing " + t.decode())
if b"libstarry_magic.so" in "\n".join(zf.namelist()).encode():
    raise SystemExit("old starry_magic leaked")
print("byte-identical base entries:", cnt, "; only Manifest replaced and classes5/guard/pin added")
PY

echo "[8/9] Manifest delta assertions"
"$PY" - "$BASE" "$FINAL" "$AAPT2" <<'PY'
import subprocess, sys
base, final, aapt2 = sys.argv[1:4]
def tree(p):
    return subprocess.check_output([aapt2, "dump", "xmltree", p, "--file", "AndroidManifest.xml"], text=True, errors="replace")
bt, ft = tree(base), tree(final)
def cnt(t, s): return sum(1 for l in t.splitlines() if l.strip().startswith(s))
for tag, want in (("E: provider", 1), ("E: service", 0), ("E: activity", 0), ("E: uses-permission", 0), ("E: meta-data", 0), ("E: activity-alias", 0)):
    got = cnt(ft, tag) - cnt(bt, tag)
    if got != want: raise SystemExit("manifest delta %s=%d expected %d" % (tag, got, want))
for must in ("com.starry.magic.xdzj.XdzjInitProvider", "com.Shooter.ModernWarships.xdzjinit",
             "com.Shooter.ModernWarships.VkQualityActivity", "androidx.core.app.CoreComponentFactory",
             'versionName(0x0101021c)="0.112.0.120516670"', 'versionCode(0x0101021b)=120516670'):
    if must not in ft: raise SystemExit("final manifest missing: " + must)
for bad in ("StarryApp", "StarryInitProvider", "KillerApplication", "com.starry.magic.zjmc"):
    if bad in ft: raise SystemExit("manifest contains forbidden marker: " + bad)
if "extractNativeLibs(0x010104ea)=true" not in ft: raise SystemExit("extractNativeLibs changed")
print("manifest delta ok: provider +1, activity/service/permission/meta-data delta 0")
PY

echo "[9/9] menu template scope (only 快速装填 + 5 template tabs)"
"$PY" - "$NIXIANG/10_docs/现代战舰/xdzj_menu_template.json" "$GAME_DIR/host/src/main/java/com/starry/menu/host/StarlightCatalog.java" <<'PY'
import sys, json
j = json.load(open(sys.argv[1], encoding="utf-8"))
src = open(sys.argv[2], encoding="utf-8").read()
if j.get("template_id") != "xdzj" or j.get("package") != "com.Shooter.ModernWarships":
    raise SystemExit("template json game_id/package mismatch")
feats = j.get("features") or []
if len(feats) != 1 or feats[0].get("name") != "快速装填" or feats[0].get("id") != "combat.fastReload":
    raise SystemExit("menu template features != [快速装填]: %r" % feats)
if src.count("MenuItem.builder(") != 1 or "MenuSection.single(" not in src:
    raise SystemExit("StarlightCatalog must have exactly 1 MenuItem via MenuSection.single")
if '"combat.fastReload"' not in src or "combat.seckill" in src:
    raise SystemExit("StarlightCatalog item id mismatch")
for t in ("MenuTabIds.GAMEPLAY", "MenuTabIds.WORKSHOP", "MenuTabIds.ACCOUNT", "MenuTabIds.PREFERENCES", "MenuTabIds.TERMS"):
    if t not in src: raise SystemExit("template tab missing: " + t)
print("menu scope ok: only combat.fastReload, all 5 template tabs preserved")
PY

echo "[PASS] xdzj static gates 9/9"
