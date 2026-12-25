#!/usr/bin/env bash
# 消消英雄2 xxyx2：新菜单私有构建装机前/交付前机器门禁（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="消消英雄2"
PKG="com.blina.match2.tt"
APK="$NIXIANG/08_output/$GAME/${GAME}_1.2.29_xgyx-releaseSigned.apk"
BASE="$NIXIANG/02_apks/$GAME/${GAME}_1.2.29_taptap_official.apk"
PRIV="$NIXIANG/mod-menu/mod-menu-games/xxyx2"
CPP="$PRIV/native/Xxyx2Mod.cpp"
HOOK="$PRIV/build/payload/libxxyx2_hook.so"
for f in "$APK" "$BASE" "$CPP" "$HOOK"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/8] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game "$GAME" --expect-vn 1.2.29 --expect-vc 195 --require-aapt2
echo "[gate 2/8] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/8] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/8] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game "$GAME"
echo "[gate 5/8] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 23 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n '1,12p'
echo "[gate 6/8] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$PRIV" --game-id xxyx2 --package "$PKG" --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 7/8] 私有工程/模板隔离"
"$NIXIANG_PYTHON" - "$NIXIANG" "$PRIV" <<'PY'
import subprocess, sys
from pathlib import Path
root, priv = map(Path, sys.argv[1:3])
for p in priv.rglob("*"):
    if not p.is_file(): continue
    rel = p.relative_to(priv).as_posix()
    if not (rel.startswith("bootstrap/") or rel.startswith("host/src/") or rel.startswith("native/")): continue
    if p.suffix.lower() in (".jar", ".png", ".webp", ".so", ".dex", ".apk"): continue
    t = p.read_text(encoding="utf-8", errors="ignore")
    for bad in ("Dfgyl", "dfgyl", "DFGYL", "东方归言录", "com.gg.touhoulw"):
        if bad in t: raise SystemExit("private project stale marker %s in %s" % (bad, p))
out = subprocess.check_output(["git", "-C", str(root), "status", "--porcelain", "--", "mod-menu"], text=True, encoding="utf-8")
for line in out.splitlines():
    if not line.strip(): continue
    path = line[3:].strip().strip('"')
    if not path.startswith("mod-menu/mod-menu-games/xxyx2/"):
        raise SystemExit("shared menu template/other game modified: " + line)
print("isolation PASS: only mod-menu/mod-menu-games/xxyx2 is new; shared template untouched")
PY
echo "[gate 8/8] 结构、菜单项、滑条与 Guard 状态断言"
"$NIXIANG_PYTHON" - "$BASE" "$APK" "$HOOK" "$PRIV" <<'PY'
import sys, zipfile, hashlib, json
from pathlib import Path
base, final, hook, priv = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4])
zb, zf = zipfile.ZipFile(base), zipfile.ZipFile(final)
for info in zb.infolist():
    n = info.filename
    if info.is_dir() or n in ("AndroidManifest.xml", "classes.dex") or n.startswith("META-INF/"): continue
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit("changed original entry: " + n)
for n in ("classes2.dex",):
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit("official classes2 changed")
c3 = zf.read("classes3.dex"); c1 = zf.read("classes.dex"); h = hook.read_bytes()
if c3 != (priv/"build/bootstrap/classes3.dex").read_bytes(): raise SystemExit("classes3 differs from bootstrap")
if c1 != (priv/"build/taptap/classes.dex").read_bytes(): raise SystemExit("classes.dex differs from patched")
if b"55d94651f0dc17f082a530f98582d78e" not in c1: raise SystemExit("official MD5 missing")
for t in (b"Xxyx2InitProvider", b"Xxyx2PayloadLoader", b"Xxyx2Hooks", b"Xxyx2ResourceContext"):
    if t not in c3: raise SystemExit("classes3 missing " + t.decode())
for t in (b"[Xxyx2]", b"Java_com_starry_magic_xxyx2_Xxyx2Hooks_nativeSync", b"[StarryACG]"):
    if t not in h: raise SystemExit("hook missing " + t.decode())
for bad in (b"DfgylInitProvider", b"DfgylPayloadLoader", b"DfgylHooks", b"StarryInitProvider", b"libwbmod.so", b"libmsy-sdk.so", b"libtoolChecker.so", b"libstarry_magic.so"):
    if bad in c3 or bad in h or bad in zf.namelist(): raise SystemExit("stale marker " + bad.decode())
lib = zf.read("lib/arm64-v8a/libil2cpp.so")
if hashlib.sha256(lib).hexdigest() != "42f9d8cd6a65977a7de1cdcb7ed51e292faaab0dc6bb87c28dba6f4573313e06": raise SystemExit("libil2cpp changed")
xl = zf.read("lib/arm64-v8a/libxlua.so")
if hashlib.sha256(xl).hexdigest() != "fe2c76120dcf11bd8fa3dbdc96ef1a478397ea1d9e3fb54a6686764219e17870": raise SystemExit("libxlua changed")
meta = zf.read("assets/bin/Data/Managed/Metadata/global-metadata.dat")
if hashlib.sha256(meta).hexdigest() != "b16711b918ffc70b66b733992a7a821dcf1455b03f705e5a293858b386b0cb0e": raise SystemExit("global-metadata changed")
# 菜单清单源码与编译产物只含三项；伤害是 1-10 默认1的滑块。
cat = (priv/"host/src/main/java/com/starry/menu/host/StarlightCatalog.java").read_text(encoding="utf-8")
for s in ('"combat.invincible"', '"combat.damageMultiplier"', '"combat.autoBattleUnlock"', "ItemType.SLIDER", ".range(1d, 10d, 1d)", ".defaultValue(1d)"):
    if s not in cat: raise SystemExit("catalog missing " + s)
for bad in ("battleSpeed", "1d, 100d", "1d, 3d", "百倍伤害", "战斗加速"):
    if bad in cat: raise SystemExit("catalog stale " + bad)
with zipfile.ZipFile(priv/"build/payload/menu.apk") as zm:
    md = zm.read("classes.dex")
for s in (b"combat.invincible", b"combat.damageMultiplier", b"combat.autoBattleUnlock"):
    if s not in md: raise SystemExit("compiled menu missing " + s.decode())
for bad in (b"battleSpeed", b"combat.battleSpeed"):
    if bad in md: raise SystemExit("compiled menu stale " + bad.decode())
# 脚本/Lua 载荷：倍率变量必须是 1-10 的数值乘法，不再固定乘 10。
src = (priv/"native/Xxyx2Mod.cpp").read_text(encoding="utf-8")
for s in ("AN_1 = tonumber(AN_1) or 1", "if AN_1 > 10 then AN_1 = 10 end", "local dmgMul = tonumber(AN_1) or 1", "points = points * dmgMul"):
    if s not in src: raise SystemExit("native source missing numeric multiplier: " + s)
if "points = points * 10" in src: raise SystemExit("native still has fixed x10")
st = json.loads((priv/"build/guard/state.json").read_text(encoding="utf-8"))
order = st.get("layer_order")
if st.get("schema") != 2 or sorted(order or []) != list(range(12)): raise SystemExit("Guard v2 12-layer permutation invalid")
core = json.loads((priv/"build/guard/core_manifest.json").read_text(encoding="utf-8"))
if core.get("core_build_id") != st.get("core_build_id") or core.get("params_variant") != st.get("params_variant"): raise SystemExit("Guard manifest mismatch")
print("structure PASS; hook_sha256=" + hashlib.sha256(h).hexdigest()[:16])
print("Guard core=%s watermark=%s variant=%s layer_order=%s" % (st["core_build_id"], st["watermark"], st["params_variant"], order))
PY
echo "[gate] ALL PASS"
