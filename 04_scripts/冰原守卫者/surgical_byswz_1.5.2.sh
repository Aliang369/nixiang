#!/usr/bin/env bash
# 冰原守卫者 1.5.2（TapTap）— 星光外科组装（直装版，禁 apktool b 整包）
#
# 用法:
#   bash 04_scripts/冰原守卫者/surgical_byswz_1.5.2.sh
#   STARRY_INSTALL=1 SERIAL=emulator-5554 bash 04_scripts/冰原守卫者/surgical_byswz_1.5.2.sh
#
# 产物:
#   13_scratch/byswz_stage/byswz_1.5.2_signed.apk
#
# 只改四项:
#   1. AndroidManifest: 新增 StarryInitProvider + MenuService + 两条 FGS 权限；
#   2. 新增 classes2.dex（星光 Java 菜单）；
#   3. 新增 lib/arm64-v8a/libstarry_magic.so + libc++_shared.so；
#   4. 新增 assets/certs/starlight.crt；删除官方签名条目后重签。
# 官方 classes.dex / resources.arsc / lib/**.so / global-metadata.dat 字节不变。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=../_common/env.sh
source "$SCRIPT_DIR/../_common/env.sh"

ROOT="$NIXIANG_ROOT"
GAME="冰原守卫者"
VERSION="1.5.2"
PKG="com.yunshi.leitingwinter"
ORIG="$ROOT/02_apks/冰原守卫者/冰原守卫者_1.5.2_taptap_official.apk"
ORIG_MD5="906491f2c72ad56b19d0d0d45063355d"
STAGE="$ROOT/13_scratch/byswz_stage"
OUT="$ROOT/08_output/$GAME"
STARRY="$ROOT/mod菜单/starry-mod-menu"
APKTOOL="$ROOT/01_tools/apktool/apktool"
SMALI="$ROOT/01_tools/smali/smali"
JKS="$ROOT/01_tools/starry_release.jks"
KS_PASS="starry2026"
KS_ALIAS="starry"

[[ -f "$ORIG" ]] || { echo "ERROR: missing $ORIG" >&2; exit 1; }
[[ -x "$APKTOOL" ]] || { echo "ERROR: missing apktool" >&2; exit 1; }
[[ -x "$SMALI" ]] || { echo "ERROR: missing smali" >&2; exit 1; }
[[ -f "$JKS" ]] || { echo "ERROR: missing $JKS" >&2; exit 1; }
[[ -n "${NIXIANG_ZIPALIGN:-}" && -f "${NIXIANG_ZIPALIGN:-}" ]] || { echo "ERROR: zipalign not found" >&2; exit 1; }
[[ -n "${NIXIANG_APKSIGNER:-}" && -f "${NIXIANG_APKSIGNER:-}" ]] || { echo "ERROR: apksigner not found" >&2; exit 1; }

GOT_MD5="$(md5sum "$ORIG" | awk '{print $1}')"
[[ "$GOT_MD5" == "$ORIG_MD5" ]] || { echo "ERROR: 官方底包 md5 不符: $GOT_MD5" >&2; exit 1; }

mkdir -p "$STAGE" "$OUT"

echo "[1/7] 构建 arm64 so"
bash "$SCRIPT_DIR/byswz_build_so.sh"
SO="$ROOT/13_scratch/byswz_ndk/libs/arm64-v8a/libstarry_magic.so"

echo "[2/7] gradle assembleRelease（星光自身 APK）"
SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-${LOCALAPPDATA:-$HOME/AppData/Local}/Android/Sdk}}"
[[ -d "$SDK/platforms" ]] || { echo "ERROR: Android SDK 无 platforms: $SDK" >&2; exit 1; }
LP="$STARRY/local.properties"
LP_BAK="$STARRY/local.properties.byswz_bak"
restore_lp() {
  if [ -f "$LP_BAK" ]; then mv -f "$LP_BAK" "$LP"; fi
}
trap restore_lp EXIT
if [ -f "$LP" ]; then mv -f "$LP" "$LP_BAK"; fi
( cd "$STARRY" && ANDROID_HOME="$SDK" ./gradlew assembleRelease --console=plain )
restore_lp
trap - EXIT
STARRY_APK="$STARRY/app/build/outputs/apk/release/app-release.apk"
[[ -f "$STARRY_APK" ]] || { echo "ERROR: missing $STARRY_APK" >&2; exit 1; }

echo "[3/7] 生成 classes2.dex"
"$APKTOOL" d -f -o "$STAGE/starry_dec" "$STARRY_APK" >/dev/null
"$NIXIANG_PYTHON" - "$STAGE/starry_dec/smali/com/starry" "$STAGE/smali_in/com/starry" <<'PY'
import os, shutil, sys
src, dst = sys.argv[1], sys.argv[2]
if not os.path.isdir(src):
    raise SystemExit("missing " + src)
shutil.copytree(src, dst, dirs_exist_ok=True)
PY
"$SMALI" assemble -o "$STAGE/classes2.dex" "$STAGE/smali_in"
[[ -s "$STAGE/classes2.dex" ]] || { echo "ERROR: classes2.dex 为空" >&2; exit 1; }

echo "[4/7] 生成新 AndroidManifest.xml"
"$APKTOOL" d -f -s --no-assets -o "$STAGE/orig_manifest" "$ORIG" >/dev/null
"$NIXIANG_PYTHON" - "$STAGE/orig_manifest/AndroidManifest.xml" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1])
t = p.read_text(encoding="utf-8")
perms = []
for perm in ("FOREGROUND_SERVICE", "FOREGROUND_SERVICE_SPECIAL_USE"):
    if perm not in t:
        perms.append('    <uses-permission android:name="android.permission.%s"/>' % perm)
if perms:
    i = t.find("<uses-permission")
    if i < 0:
        raise SystemExit("no <uses-permission>")
    t = t[:i] + "\n".join(perms) + "\n" + t[i:]
if "com.starry.magic.StarryInitProvider" not in t:
    t = t.replace("</application>", '''
        <provider
            android:name="com.starry.magic.StarryInitProvider"
            android:authorities="com.yunshi.leitingwinter.starryinit"
            android:enabled="true"
            android:exported="false"
            android:initOrder="100" />
''' + "\n    </application>", 1)
if "com.starry.magic.menu.MenuService" not in t:
    t = t.replace("</application>", '''
        <service
            android:name="com.starry.magic.menu.MenuService"
            android:enabled="true"
            android:exported="false"
            android:foregroundServiceType="specialUse"
            android:stopWithTask="false">
            <property
                android:name="android.app.PROPERTY_SPECIAL_USE_FGS_SUBTYPE"
                android:value="MOD menu overlay" />
        </service>
''' + "\n    </application>", 1)
p.write_text(t, encoding="utf-8")
print("manifest patched")
PY
"$APKTOOL" b -f "$STAGE/orig_manifest" -o "$STAGE/mf_only.apk" >/dev/null
"$NIXIANG_PYTHON" - "$STAGE/mf_only.apk" "$STAGE/AndroidManifest.xml" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
open(sys.argv[2], "wb").write(z.read("AndroidManifest.xml"))
PY

echo "[5/7] 外科 zip 注入"
"$NIXIANG_PYTHON" "$SCRIPT_DIR/inject_byswz_zip.py" \
  --official "$ORIG" \
  --manifest "$STAGE/AndroidManifest.xml" \
  --classes2 "$STAGE/classes2.dex" \
  --so "$SO" \
  --libcpp "$STARRY/app/src/main/jniLibs/arm64-v8a/libc++_shared.so" \
  --crt "$STARRY/app/src/main/assets/certs/starlight.crt" \
  --out "$STAGE/byswz_1.5.2_unsigned.apk"

echo "[6/7] zipalign + 签名"
"$NIXIANG_ZIPALIGN" -p -f 4 "$STAGE/byswz_1.5.2_unsigned.apk" "$STAGE/byswz_1.5.2_aligned.apk"
"$NIXIANG_APKSIGNER" sign --ks "$JKS" --ks-key-alias "$KS_ALIAS" \
  --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" --min-sdk-version 21 \
  --out "$STAGE/byswz_1.5.2_signed.apk" "$STAGE/byswz_1.5.2_aligned.apk"

echo "[7/7] 自检"
"$NIXIANG_APKSIGNER" verify --print-certs "$STAGE/byswz_1.5.2_signed.apk" | sed -n '1,4p'
SO_IN="$(unzip -p "$STAGE/byswz_1.5.2_signed.apk" lib/arm64-v8a/libstarry_magic.so | md5sum | awk '{print $1}')"
SO_MD5="$(md5sum "$SO" | awk '{print $1}')"
[[ "$SO_IN" == "$SO_MD5" ]] || { echo "ERROR: so md5 mismatch" >&2; exit 1; }
DEX_IN="$(unzip -p "$STAGE/byswz_1.5.2_signed.apk" classes2.dex | md5sum | awk '{print $1}')"
DEX_MD5="$(md5sum "$STAGE/classes2.dex" | awk '{print $1}')"
[[ "$DEX_IN" == "$DEX_MD5" ]] || { echo "ERROR: classes2.dex md5 mismatch" >&2; exit 1; }
echo "signed=$STAGE/byswz_1.5.2_signed.apk"
echo "size=$(wc -c < "$STAGE/byswz_1.5.2_signed.apk" | tr -d ' ')"

if [ "${STARRY_INSTALL:-0}" = "1" ]; then
  SERIAL="${SERIAL:-emulator-5554}"
  echo "[install] adb install -r -d"
  adb -s "$SERIAL" install -r -d "$STAGE/byswz_1.5.2_signed.apk"
  bash "$ROOT/04_scripts/_common/verify_installed_apk.sh" "$SERIAL" "$PKG" "$STAGE/byswz_1.5.2_signed.apk" --su
fi
