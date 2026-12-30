#!/usr/bin/env bash
set -euo pipefail
ROOT="${NIXIANG_ROOT:-/e/nixiang}"
APK="$ROOT/08_output/蛮荒大陆/蛮荒大陆_1.0_mhdl-dj-releaseSigned.apk"
BASE="$ROOT/02_apks/蛮荒大陆/蛮荒大陆_1.0_official_from_emulator-5558.apk"
[[ -f "$APK" ]] || { echo "missing signed APK" >&2; exit 1; }
python3 - "$APK" "$BASE" <<'PY'
import hashlib,sys,zipfile
apk,base=sys.argv[1:]
def h(b): return hashlib.sha256(b).hexdigest()
with zipfile.ZipFile(apk) as a,zipfile.ZipFile(base) as b:
    assert h(a.read("classes.dex"))==h(b.read("classes.dex"))
    assert h(a.read("resources.arsc"))==h(b.read("resources.arsc"))
    names=a.namelist()
    assert "classes2.dex" in names
    assert "lib/armeabi-v7a/libstarry_magic.so" in names
    assert "lib/armeabi-v7a/libc++_shared.so" in names
    mf=a.read("AndroidManifest.xml")
    assert b"com.starry.magic.StarryInitProvider" in mf
    assert b"com.starry.magic.menu.MenuService" in mf
print("static gate PASS sha256="+h(open(apk,'rb').read()))
PY
