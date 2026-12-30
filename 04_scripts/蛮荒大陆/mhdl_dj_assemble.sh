#!/usr/bin/env bash
set -euo pipefail
ROOT="${NIXIANG_ROOT:-/e/nixiang}"
source "$ROOT/04_scripts/_common/env.sh"
BASE="$ROOT/02_apks/蛮荒大陆/蛮荒大陆_1.0_official_from_emulator-5558.apk"
MENU="$ROOT/13_scratch/mhdl_dj_menu.apk"
SO="$ROOT/mod菜单/starry-mod-menu/libs_mhdl_dj/armeabi-v7a/libstarry_magic.so"
LIBCXX="$ROOT/01_tools/android-sdk/ndk/android-ndk-r27c/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/arm-linux-androideabi/libc++_shared.so"
APKTOOL="${APKTOOL:-$ROOT/01_tools/apktool/apktool}"
[[ -n "$APKTOOL" ]] || { echo "ERROR: apktool not found" >&2; exit 1; }
[[ -f "$BASE" && -f "$MENU" && -f "$SO" && -f "$LIBCXX" ]] || { echo "ERROR: assemble input missing" >&2; exit 1; }
mkdir -p "$ROOT/13_scratch/mhdl_dj_stage" "$ROOT/08_output/蛮荒大陆"
UNSIGNED="$ROOT/13_scratch/mhdl_dj_stage/unsigned.apk"
python3 "$ROOT/04_scripts/蛮荒大陆/mhdl_dj_assemble.py" "$ROOT" "$BASE" "$MENU" "$SO" "$LIBCXX" "$APKTOOL" "$UNSIGNED"
ZIPALIGN="${NIXIANG_ZIPALIGN:-$(command -v zipalign || true)}"
APKSIGNER="${NIXIANG_APKSIGNER:-$(command -v apksigner || true)}"
[[ -n "$ZIPALIGN" && -n "$APKSIGNER" ]] || { echo "ERROR: zipalign/apksigner missing" >&2; exit 1; }
ALIGNED="$ROOT/13_scratch/mhdl_dj_stage/aligned.apk"
"$ZIPALIGN" -f -p 4 "$UNSIGNED" "$ALIGNED"
KS="$ROOT/01_tools/starry_release.jks"
[[ -f "$KS" ]] || { echo "ERROR: release keystore missing" >&2; exit 1; }
: "${STARRY_KS_PASS:?set STARRY_KS_PASS in environment before signing}"
OUT="$ROOT/08_output/蛮荒大陆/蛮荒大陆_1.0_mhdl-dj-releaseSigned.apk"
"$APKSIGNER" sign --ks "$KS" --ks-key-alias "${STARRY_KS_ALIAS:-starry}" --ks-pass "env:STARRY_KS_PASS" --key-pass "env:STARRY_KS_PASS" --out "$OUT" "$ALIGNED"
"$APKSIGNER" verify --print-certs "$OUT"
echo "release_apk=$OUT"
