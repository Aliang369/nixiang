#!/usr/bin/env bash
# 霓虹深渊2 2026.12.23 vc1042：新菜单正式包机器门禁（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
NHSY2="$NIXIANG/mod-menu/mod-menu-games/nhsy2"
source "$NHSY2/scripts/base_meta.sh"
APK="$NHSY2_RELEASE_APK"
BASE="$NHSY2_BASE"
CPP="$NHSY2/native/Nhsy2Mod.cpp"
for f in "$APK" "$BASE" "$CPP"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[gate 1/8] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 霓虹深渊2 --expect-vn "$NHSY2_VER_NAME" --expect-vc "$NHSY2_VER_CODE" --require-aapt2
echo "[gate 2/8] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/8] 共享旧框架隔离"
bash "$NIXIANG/04_scripts/_common/check_framework_isolation.sh"
echo "[gate 4/8] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game 霓虹深渊2
echo "[gate 5/8] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 30 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n "1,14p"
echo "[gate 6/8] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$NHSY2" --game-id nhsy2 --package com.veewo.neonabyss2 --release --apksigner "$NIXIANG_APKSIGNER"
echo "[gate 7/8] 结构断言：官方未改条目 + 2 个替换 + 4 个新增"
"$NIXIANG_PYTHON" - "$BASE" "$APK" <<'PY'
import sys, zipfile, hashlib
zb, zf = zipfile.ZipFile(sys.argv[1]), zipfile.ZipFile(sys.argv[2])
sig = lambda n: n.startswith("META-INF/")
replaced = {"AndroidManifest.xml", "classes3.dex"}
added = {"classes5.dex", "classes6.dex", "lib/arm64-v8a/libstarryguard.so", "assets/starry_guard_pin.json"}
unchanged = 0
for info in zb.infolist():
    n = info.filename
    if sig(n) or n in replaced: continue
    if n not in zf.namelist(): raise SystemExit("missing entry: " + n)
    if hashlib.sha256(zb.read(n)).digest() != hashlib.sha256(zf.read(n)).digest(): raise SystemExit("changed: " + n)
    unchanged += 1
extra = {n for n in set(zf.namelist()) - set(zb.namelist()) if not sig(n)}
if extra != added: raise SystemExit("unexpected added entries: %r" % sorted(extra))
for n in ("lib/arm64-v8a/libil2cpp.so", "assets/bin/Data/Managed/Metadata/global-metadata.dat", "resources.arsc", "lib/arm64-v8a/libunity.so"):
    if n in replaced or n in extra: raise SystemExit("critical entry changed: " + n)
c5 = zf.read("classes5.dex")
for t in (b"Nhsy2InitProvider", b"Nhsy2PayloadLoader", b"Nhsy2Hooks", b"nhsy2_app_name", b"GuardBoot", b"GuardEd25519"):
    if t not in c5: raise SystemExit("classes5 missing " + t.decode())
for bad in (b"SignSpoof", b"StarryInitProvider", b"libstarry_magic", b"Kyzt", b"kyzt"):
    if bad in c5: raise SystemExit("classes5 contains forbidden " + bad.decode())
if b"KillerApplication193" not in zf.read("classes6.dex"): raise SystemExit("classes6 killer missing")
if b"isClientLogin" not in zf.read("classes3.dex"): raise SystemExit("classes3 isClientLogin missing")
print("structure PASS: unchanged=%d replaced=%s added=%s" % (unchanged, sorted(replaced), sorted(added)))
PY
echo "[gate 8/8] 私有 hook 标识/导出 + 新版 metadata 槽位复核 + 模板白名单与其他游戏隔离"
META_BIN="$NIXIANG/13_scratch/nhsy2/build_work/global-metadata.dat"
mkdir -p "$(dirname "$META_BIN")"
"$NIXIANG_PYTHON" - "$BASE" "$META_BIN" <<'PY'
import sys, zipfile
open(sys.argv[2], "wb").write(zipfile.ZipFile(sys.argv[1]).read("assets/bin/Data/Managed/Metadata/global-metadata.dat"))
PY
"$NIXIANG_PYTHON" "$NIXIANG/04_scripts/霓虹深渊2/nhsy2_verify_anchors.py" "$META_BIN" | tail -3
"$NIXIANG_PYTHON" - "$NHSY2/build/payload/libnhsy2_hook.so" <<'PY'
import sys
b=open(sys.argv[1],"rb").read()
assert b"[nhsy2]" in b and b"Nhsy2Hooks_nativeSync" in b and b"JNI_OnLoad" in b
for bad in (b"[Kyzt]", b"[kyzt]", b"[KYZT]", b"[Jfqs]", b"[Bwlb4]"):
    assert bad not in b, bad
print("hook identity PASS: [nhsy2] + Nhsy2Hooks_nativeSync + JNI_OnLoad")
PY
"$NIXIANG_PYTHON" - "$NIXIANG" <<'PY'
import subprocess, sys
root = sys.argv[1]
dirs = ["mod-menu/app", "mod-menu/menu-model", "mod-menu/menu-ui", "mod-menu/tools",
        "mod-menu/bootstrap-shared", "mod-menu/guard"]
allowed = {
    "mod-menu/menu-model/src/main/java/com/starry/menu/model/MenuSection.java",
    "mod-menu/menu-ui/src/main/java/com/starry/menu/ui/MenuWindowRender.java",
    "mod-menu/menu-ui/src/main/java/com/starry/menu/ui/MenuController.java",
}
out = subprocess.check_output(["git", "-C", root, "status", "--porcelain", "--"] + dirs, text=True)
lines = [l for l in out.splitlines() if l.strip()]
bad = []
for l in lines:
    p = l[3:].strip().strip('"')
    if " -> " in p or p not in allowed:
        bad.append(l)
if bad:
    raise SystemExit("ERROR: shared template changed beyond user-approved 3 rule files: %r" % bad)
print("template scope PASS: only user-approved MenuSection/MenuWindowRender/MenuController (%d files)" % len(lines))
PY
if git -C "$NIXIANG" diff --name-only HEAD -- mod-menu/mod-menu-games | grep -v '^mod-menu/mod-menu-games/nhsy2/' | grep -q .; then echo "ERROR: other game projects changed" >&2; exit 1; fi
echo "[gate] ALL PASS"
