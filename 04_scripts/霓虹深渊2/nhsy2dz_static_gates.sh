#!/usr/bin/env bash
# 霓虹深渊2（定制）nhsy2-dz vc1128：新菜单定制正式包机器门禁（只校验，不改 APK）。
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
# 统一转为 E:/... 形式：调用方若 export MSYS_NO_PATHCONV=1，git.exe/python 等原生程序不认 /e/... 路径。
NIXIANG="$(cygpath -m "$NIXIANG" 2>/dev/null || printf '%s' "$NIXIANG")"
source "$NIXIANG/04_scripts/_common/env.sh"
NHSY2DZ="$NIXIANG/mod-menu/mod-menu-games/nhsy2-dz"
source "$NHSY2DZ/scripts/nhsy2dz_meta.sh"
nhsy2dz_sync_version_meta "$NIXIANG/04_scripts/霓虹深渊2/official_apk.json"
APK="$NHSY2DZ_RELEASE_APK"
BASE="$NHSY2DZ_BASE"
CPP="$NHSY2DZ/native/Nhsy2DzMod.cpp"
HOOK="$NHSY2DZ/build/payload/libnhsy2dz_hook.so"
for f in "$APK" "$BASE" "$CPP"; do [ -s "$f" ] || { echo "ERROR: missing $f" >&2; exit 1; }; done
echo "[base] 底包与私有 nhsy2dz_meta.json 一致性（size/md5/sha256）"
[ "$(wc -c < "$BASE" | tr -d ' ')" = "$NHSY2DZ_BASE_SIZE" ] || { echo "ERROR: base size mismatch" >&2; exit 1; }
[ "$(md5sum "$BASE" | awk '{print $1}')" = "$NHSY2DZ_BASE_MD5" ] || { echo "ERROR: base md5 mismatch" >&2; exit 1; }
[ "$(sha256sum "$BASE" | awk '{print $1}')" = "$NHSY2DZ_BASE_SHA256" ] || { echo "ERROR: base sha256 mismatch" >&2; exit 1; }
echo "  base OK: version=${NHSY2DZ_VER_NAME} vc=${NHSY2DZ_VER_CODE} md5=${NHSY2DZ_BASE_MD5} meta=$(basename "$NHSY2DZ_META_FILE")"
echo "[gate 1/8] release 包（禁用串、debuggable、版本一致性）"
bash "$NIXIANG/04_scripts/_common/check_release_apk.sh" --apk "$APK" --game 霓虹深渊2 --expect-vn "$NHSY2DZ_VER_NAME" --expect-vc "$NHSY2DZ_VER_CODE" --require-aapt2
echo "[gate 2/8] 正式包源码清洁"
bash "$NIXIANG/04_scripts/_common/check_release_code_clean.sh" --cpp "$CPP"
echo "[gate 3/8] 共享旧框架隔离 + 公共模板零改动"
git -C "$NIXIANG" diff --exit-code HEAD -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/tools mod-menu/bootstrap-shared mod-menu/guard
test -z "$(git -C "$NIXIANG" status --porcelain -- mod-menu/app mod-menu/menu-model mod-menu/menu-ui mod-menu/tools mod-menu/bootstrap-shared mod-menu/guard)" || { echo "ERROR: shared template dirs changed" >&2; exit 1; }
git -C "$NIXIANG" diff --exit-code HEAD -- mod-menu/mod-menu-games/nhsy2
test -z "$(git -C "$NIXIANG" status --porcelain -- mod-menu/mod-menu-games/nhsy2)" || { echo "ERROR: formal nhsy2 project changed" >&2; exit 1; }
OTHER_DIRTY="$( { git -C "$NIXIANG" diff --name-only HEAD -- mod-menu/mod-menu-games; git -C "$NIXIANG" ls-files --others --exclude-standard -- mod-menu/mod-menu-games; } | grep -v '^mod-menu/mod-menu-games/nhsy2-dz/' || true )"
if [ -n "$OTHER_DIRTY" ]; then
  echo "  note: other game dirs have pre-existing/concurrent uncommitted changes (untouched by nhsy2-dz): $(printf '%s\n' "$OTHER_DIRTY" | wc -l | tr -d ' ') files"
fi
echo "  isolation: shared template dirs and formal nhsy2 clean; nhsy2-dz changes confined to private dir"
echo "[gate 4/8] pre_install_gate"
bash "$NIXIANG/04_scripts/_common/pre_install_gate.sh" --apk "$APK" --base-apk "$BASE" --game 霓虹深渊2 --cpp "$CPP" --dex "$NHSY2DZ/build/bootstrap/classes5.dex" --dex "$NHSY2DZ/build/killer/classes6.dex"
echo "[gate 5/8] zipalign + apksigner"
"$NIXIANG_ZIPALIGN" -c -v 4 "$APK" >/dev/null
echo "  zipalign 4 PASS"
"$NIXIANG_APKSIGNER" verify --min-sdk-version 30 --max-sdk-version 34 --verbose --print-certs "$APK" | sed -n "1,14p"
echo "[gate 6/8] Guard schema2 release verify"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$NHSY2DZ" --game-id nhsy2-dz --package com.veewo.neonabyss2 --release --apksigner "$NIXIANG_APKSIGNER"
"$NIXIANG_PYTHON" "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$APK" --id XGYX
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
for t in (b"Nhsy2DzInitProvider", b"Nhsy2DzPayloadLoader", b"Nhsy2DzHooks", b"nhsy2dz_app_name", b"GuardBoot", b"GuardEd25519"):
    if t not in c5: raise SystemExit("classes5 missing " + t.decode())
for bad in (b"SignSpoof", b"StarryInitProvider", b"libstarry_magic", b"Kyzt", b"kyzt"):
    if bad in c5: raise SystemExit("classes5 contains forbidden " + bad.decode())
if b"KillerApplication193" not in zf.read("classes6.dex"): raise SystemExit("classes6 killer missing")
if b"@@" in zf.read("classes6.dex"): raise SystemExit("classes6 unresolved placeholder")
if b"isClientLogin" not in zf.read("classes3.dex"): raise SystemExit("classes3 isClientLogin missing")
print("structure PASS: unchanged=%d replaced=%s added=%s" % (unchanged, sorted(replaced), sorted(added)))
PY
echo "[gate 8/8] 私有 hook 标识/导出 + 本次底包 metadata 方法/字段全量复核"
META_BIN="$NIXIANG/13_scratch/nhsy2dz/metadata_${NHSY2DZ_VER_CODE}/global-metadata.dat"
mkdir -p "$(dirname "$META_BIN")"
"$NIXIANG_PYTHON" - "$BASE" "$META_BIN" <<'PY'
import sys, zipfile, hashlib
data = zipfile.ZipFile(sys.argv[1]).read("assets/bin/Data/Managed/Metadata/global-metadata.dat")
open(sys.argv[2], "wb").write(data)
print("metadata fresh from base: size=%d sha256=%s" % (len(data), hashlib.sha256(data).hexdigest()))
PY
"$NIXIANG_PYTHON" "$NIXIANG/04_scripts/霓虹深渊2/nhsy2dz_verify_anchors.py" "$META_BIN"
"$NIXIANG_PYTHON" - "$HOOK" <<'PY'
import sys
b=open(sys.argv[1],"rb").read()
assert b"[nhsy2dz]" in b and b"Nhsy2DzHooks_nativeSync" in b and b"JNI_OnLoad" in b
for bad in (b"[nhsy2]", b"[Kyzt]", b"[kyzt]", b"[KYZT]", b"[Jfqs]", b"[Bwlb4]"):
    assert bad not in b, bad
print("hook identity PASS: [nhsy2dz] + Nhsy2DzHooks_nativeSync + JNI_OnLoad")
PY
echo "[gate] ALL PASS"
