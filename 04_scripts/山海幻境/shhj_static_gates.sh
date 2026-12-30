#!/usr/bin/env bash
# 山海幻境 4.6 新 mod-menu 正式包交付前静态门禁。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
PY="${NIXIANG_PYTHON:-python}"
FINAL="$NIXIANG/08_output/山海幻境/山海幻境_4.6_shhj-releaseSigned.apk"
GAME_DIR="$NIXIANG/mod-menu/mod-menu-games/shhj"
HOOK_ARM="$GAME_DIR/build/payload/libshhj_hook-arm64-v8a.so"
HOOK_X86="$GAME_DIR/build/payload/libshhj_hook-x86_64.so"
JAVA_BIN="$NIXIANG_JAVA17/bin/java.exe"
[ -f "$JAVA_BIN" ] || JAVA_BIN="$NIXIANG_JAVA17/bin/java"
for f in "$FINAL" "$HOOK_ARM" "$HOOK_X86" "$GAME_DIR/build/guard/state.json" "$GAME_DIR/host/src/main/cpp/guard_params.h"; do
  [ -f "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }
done
echo "[static] Guard release verify (private dual-ABI verifier)"
"$PY" "$GAME_DIR/scripts/verify_shhj_guard.py" --apk "$FINAL" --game-dir "$GAME_DIR" --game-id "shhj" --package "com.chx.shhj" --release --apksigner "$NIXIANG_APKSIGNER" >/dev/null
echo "[static] XGYX container verify"
"$PY" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$FINAL" --id XGYX >/dev/null
echo "[static] apksigner v1/v2/v3"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 21 --verbose "$FINAL" > "$NIXIANG/13_scratch/shhj_final_apksigner.txt"
grep -q 'Verified using v1 scheme (JAR signing): true' "$NIXIANG/13_scratch/shhj_final_apksigner.txt"
grep -q 'Verified using v2 scheme (APK Signature Scheme v2): true' "$NIXIANG/13_scratch/shhj_final_apksigner.txt"
grep -q 'Verified using v3 scheme (APK Signature Scheme v3): true' "$NIXIANG/13_scratch/shhj_final_apksigner.txt"
echo "[static] final dex patch methods"
"$PY" "$SCRIPT_DIR/check_shhj_final_dex.py" --apk "$FINAL" --java "$JAVA_BIN" --baksmali "$NIXIANG/01_tools/smali/baksmali-fat.jar" --out "$NIXIANG/13_scratch/shhj_final_dex_check"
echo "[static] release code clean"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$GAME_DIR/native/ShhjMod.cpp"
echo "[static] release native has all splice anchors and no diagnostic markers"
"$PY" - "$HOOK_ARM" "$HOOK_X86" <<'PY'
import sys
need = [b'[Shhj] hooked se::evalString', b'[Shhj] spliced GXR/GXD/GX5 preamble',
        b'[Shhj] spliced getHurt dmg5 (spaced)', b'[Shhj] spliced curHp (spaced)',
        b'[Shhj] spliced createNum (spaced)', b'[Shhj] spliced tHurt inv (spaced)']
for p in sys.argv[1:]:
    d = open(p, 'rb').read()
    for s in need:
        if s not in d: raise SystemExit('release hook missing marker %s: %s' % (s.decode(), p))
    for s in (b'StarryDiag', b'shhj_diag', b'_diagTick', b'STARRY_DIAG'):
        if s in d: raise SystemExit('diagnostic marker in release hook: ' + s.decode())
print('  clean')
PY
echo "[static] Guard v2 build-level random and 12-layer permutation"
"$PY" - "$GAME_DIR" "$NIXIANG" <<'PY'
import json, os, shutil, subprocess, sys, tempfile
game_dir, nixiang = sys.argv[1], sys.argv[2]
active = json.load(open(os.path.join(game_dir, 'build/guard/state.json'), encoding='utf-8'))
hdr = open(os.path.join(game_dir, 'host/src/main/cpp/guard_params.h'), encoding='utf-8').read()
assert sorted(active['layer_order']) == list(range(12)), 'active layer order not a permutation'
assert active['core_build_id'] in hdr and 'GUARD_LAYER_ORDER[12]' in hdr, 'active header mismatch'
probe = os.path.join(nixiang, '13_scratch', 'shhj_guard_probe')
shutil.rmtree(probe, ignore_errors=True); os.makedirs(probe)
subprocess.run([sys.executable, os.path.join(nixiang, 'mod-menu/tools/guard_build.py'), 'prepare',
    '--version', '1.0.0', '--games', 'shhj',
    '--host-cert-sha256', '83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d',
    '--header', os.path.join(probe, 'guard_params.h'), '--state', os.path.join(probe, 'state.json')],
    check=True, stdout=subprocess.DEVNULL)
other = json.load(open(os.path.join(probe, 'state.json'), encoding='utf-8'))
for k in ('seed', 'core_build_id', 'watermark', 'params_variant', 'layer_order'):
    assert active[k] != other[k], 'build-level random did not change ' + k
assert sorted(other['layer_order']) == list(range(12)), 'probe layer order not a permutation'
print('  active core=%s layer_order=%s' % (active['core_build_id'], active['layer_order']))
print('  probe  core=%s layer_order=%s' % (other['core_build_id'], other['layer_order']))
PY
echo "[static] shared template unchanged"
git -C "$NIXIANG" diff --quiet -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/bootstrap-shared mod-menu/tools mod-menu/guard mod-menu/README.md mod-menu/MENU_DEFENSE_PLAN.md || { echo "ERROR: shared template changed" >&2; exit 1; }
echo "[static] final apk md5=$(md5sum "$FINAL" | awk '{print $1}') sha256=$(sha256sum "$FINAL" | awk '{print $1}')"
echo "DONE static_gates"
