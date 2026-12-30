#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
MHDL_DJ="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="$(cd "$MHDL_DJ/../../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
APK="$NIXIANG/08_output/蛮荒大陆/蛮荒大陆_1.0_mhdldj-releaseSigned.apk"
BASE="$NIXIANG/02_apks/蛮荒大陆/蛮荒大陆_1.0_official_from_emulator-5558.apk"
PY="${NIXIANG_PYTHON:-python}"
[ -f "$APK" ] || { echo "ERROR: signed APK missing: $APK" >&2; exit 1; }
[ -f "$BASE" ] || { echo "ERROR: base APK missing: $BASE" >&2; exit 1; }
$PY - "$APK" "$BASE" <<'PY'
import hashlib
import sys
import zipfile
apk, base = sys.argv[1:]
expected_assembly = "2837d2029819cf91e42039364411deedbb31cf07c1a07e93e5664ee3e2c9ec93"
def digest(data):
    return hashlib.sha256(data).hexdigest()
with zipfile.ZipFile(base) as zb, zipfile.ZipFile(apk) as za:
    base_names = set(zb.namelist())
    final_names = set(za.namelist())
    added = {n for n in final_names - base_names if not n.startswith("META-INF/")}
    expected_added = { "classes2.dex", "lib/armeabi-v7a/libstarryguard.so", "assets/starry_guard_pin.json" }
    if added != expected_added: raise SystemExit("unexpected added entries: %r" % sorted(added))
    for info in zb.infolist():
        name = info.filename
        if info.is_dir() or name.startswith("META-INF/") or name == "AndroidManifest.xml": continue
        if name not in final_names: raise SystemExit("base entry missing: " + name)
        if digest(zb.read(name)) != digest(za.read(name)): raise SystemExit("untouched entry changed: " + name)
    if digest(za.read("resources.arsc")) != digest(zb.read("resources.arsc")): raise SystemExit("resources.arsc changed")
    if digest(za.read("assets/bin/Data/Managed/Assembly-CSharp.dll")) != expected_assembly: raise SystemExit("Assembly-CSharp.dll hash mismatch")
    dex = za.read("classes2.dex")
    for token in (b"MhdlDjInitProvider", b"MhdlDjPayloadLoader", b"MhdlDjHooks", b"MhdlDjResourceContext", b"GuardBoot", b"GuardEd25519"):
        if token not in dex: raise SystemExit("classes2.dex missing " + token.decode())
    for token in (b"StarryInitProvider", b"MenuService", b"Xxyx2InitProvider", b"YimoPayloadLoader", b"libstarry_magic"):
        if token in dex: raise SystemExit("classes2.dex stale marker " + token.decode())
    manifest = za.read("AndroidManifest.xml")
    for token in ( "com.starry.magic.mhdldj.MhdlDjInitProvider", "com.hegu.dnf.test.starryinit", "com.etond.utility.so.SoApplication", "com.example.administrator.myapplication.BaseActivity" ):
        if token.encode("utf-16-le") not in manifest: raise SystemExit("manifest missing " + token)
    for token in ( "com.starry.magic.StarryInitProvider", "com.starry.magic.menu.MenuService" ):
        if token.encode("utf-16-le") in manifest: raise SystemExit("legacy manifest marker " + token)
print("static gates PASS sha256=" + digest(open(apk, "rb").read()))
PY
$PY "$NIXIANG/mod-menu/tools/xgyx_tool.py" verify "$APK" --id XGYX
$PY "$NIXIANG/mod-menu/tools/guard_build.py" verify --apk "$APK" --game-dir "$MHDL_DJ" --game-id mhdldj --package com.hegu.dnf.test --release --apksigner "$NIXIANG_APKSIGNER"
$NIXIANG_APKSIGNER verify --verbose --min-sdk-version 16 "$APK" | sed -n '1,10p'