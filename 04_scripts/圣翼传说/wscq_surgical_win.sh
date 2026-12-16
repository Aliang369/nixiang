#!/usr/bin/env bash
# 圣翼传说 7.8.16 (com.aiyue.wscq) TapTap — Windows/Git Bash 外科组装
# 蓝本：04_scripts/圣翼传说/surgical_wscq_7.5.10.sh（mac）；本文件只做平台适配，
# 原脚本的官包字节校验、Manifest 回读、未改条目 sha256 审计、so 一致性门一条不减少。
# 产出：08_output/圣翼传说/圣翼传说_7.8.16_surgical-unsigned.apk（再由 wscq_sign_win.sh 签名）
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
NIXIANG="$(cd "$SCRIPT_DIR/../.." && pwd)"
source "$NIXIANG/04_scripts/_common/env.sh"
GAME="圣翼传说"
VERSION="${WSCQ_VERSION:-7.8.16}"
PKG="com.aiyue.wscq"
ORIG_APK="${WSCQ_BASE_APK:-$NIXIANG/02_apks/$GAME/${VERSION}_base/base.apk}"
ORIG_MD5="${WSCQ_BASE_MD5:-0feee4da735a3535d12f447f9c1947ca}"
STARRY_SRC="$NIXIANG/mod菜单/starry-mod-menu"
WORK="$NIXIANG/13_scratch/wscq_stage"
STARRY_WORK="$WORK/starry"
OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_surgical-unsigned.apk"
SO_PREBUILT="${WSCQ_SO:-$STARRY_SRC/libs_wscq/arm64-v8a/libstarry_magic.so}"
DEX_STAGE="${WSCQ_STAGE_DIR:-$NIXIANG/07_patched/$GAME/surgical_$VERSION}"
BT="${NIXIANG_BUILD_TOOLS:-}"
AAPT2="$BT/aapt2.exe"; [ -x "$AAPT2" ] || AAPT2="$BT/aapt2"
SMALI_BIN="$NIXIANG/01_tools/smali/smali"
APKTOOL_BIN="$NIXIANG/01_tools/apktool/apktool"
YNTT_SMALI="$STARRY_SRC/yntt_smali"
AUTHORITY="$PKG.starryinit"
export PATH="$NIXIANG/01_tools/apktool:$NIXIANG/01_tools/smali:${JAVA_HOME:+$JAVA_HOME/bin:}$PATH"

die() { echo "ERROR: $*" >&2; exit 1; }
md5f() { if command -v md5 >/dev/null 2>&1; then md5 -q "$1"; else md5sum "$1" | awk '{print $1}'; fi; }
filesize() { if stat -f %z "$1" >/dev/null 2>&1; then stat -f %z "$1"; else stat -c %s "$1"; fi; }
winpath() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s\n' "$1"; fi; }

if [ -n "${JAVA_HOME:-}" ]; then JAVA_HOME="$(winpath "$JAVA_HOME")"; JAVA_HOME="${JAVA_HOME%/}"; export JAVA_HOME; fi
[ -n "${JAVA_HOME:-}" ] || die "JAVA_HOME 未解析"
SDK_POSIX="$(cd "$(dirname "$BT")/.." && pwd)"
export ANDROID_HOME="$(winpath "$SDK_POSIX")"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
NDK_DIR=""
for cand in "${ANDROID_NDK_HOME:-}" "${ANDROID_NDK_ROOT:-}" "$SDK_POSIX/ndk/27.0.12077973"; do
  if [ -n "$cand" ] && [ -d "$cand" ]; then NDK_DIR="$cand"; break; fi
done
[ -n "$NDK_DIR" ] || die "找不到 NDK"
NDK_CXX="$NDK_DIR/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
[ -f "$NDK_CXX" ] || die "missing libc++_shared.so at $NDK_CXX"

[ -f "$ORIG_APK" ] || die "missing $ORIG_APK"
[ "$(md5f "$ORIG_APK")" = "$ORIG_MD5" ] || die "官包 md5 不符 $(md5f "$ORIG_APK")（期望 ${ORIG_MD5}）"
[ -x "$SMALI_BIN" ] || die "missing $SMALI_BIN"
[ -x "$APKTOOL_BIN" ] || die "missing $APKTOOL_BIN"
[ -d "$YNTT_SMALI/com/starry/magic/sign" ] || die "missing yntt_smali"
[ -f "$SO_PREBUILT" ] || die "missing modern so ${SO_PREBUILT}（先跑 wscq_build_so_win.sh）"
echo "[check] modern so = $SO_PREBUILT ($(md5f "$SO_PREBUILT"))"
echo "[check] 官包 = $ORIG_APK ($(md5f "$ORIG_APK"))"

DEX_NAME="$(python3 - "$ORIG_APK" <<'PY'
import re, sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    used = set()
    for n in z.namelist():
        m = re.fullmatch(r'classes(\d*)\.dex', n)
        if m:
            used.add(int(m.group(1)) if m.group(1) else 1)
i = 2
while i in used:
    i += 1
print('classes%d.dex' % i)
PY
)"
echo "[check] 星光 dex 落位 = $DEX_NAME"

LOCK_DIR="$NIXIANG/13_scratch/wscq_surgical.lockdir"
if ! mkdir "$LOCK_DIR" 2>/dev/null; then die "lock $LOCK_DIR held"; fi
echo $$ > "$LOCK_DIR/pid"
rm -rf "$WORK"
trap 'rm -rf "$WORK"; rm -rf "$LOCK_DIR"' EXIT
mkdir -p "$OUT" "$WORK" "$DEX_STAGE" "$STARRY_WORK"

echo "[1/6] gradle assembleRelease (starry → smali + certs)"
rsync -a --delete --exclude '.gradle/' --exclude 'app/build/' --exclude 'build/' \
  --exclude 'auth-server/.venv/' --exclude 'auth-server/data/' --exclude '.idea/' \
  --exclude 'obj_*/' --exclude 'libs_*/' "$STARRY_SRC/" "$STARRY_WORK/"
rm -f "$STARRY_WORK/local.properties" "$STARRY_WORK/local.properties.bak"
mkdir -p "$STARRY_WORK/app/src/main/jniLibs/arm64-v8a"
cp -f "$SO_PREBUILT" "$STARRY_WORK/app/src/main/jniLibs/arm64-v8a/libstarry_magic.so"
( cd "$STARRY_WORK" && ./gradlew assembleRelease --offline --console=plain )
STARRY_APK="$STARRY_WORK/app/build/outputs/apk/release/app-release.apk"
[ -f "$STARRY_APK" ] || die "missing $STARRY_APK"
unzip -p "$STARRY_APK" lib/arm64-v8a/libstarry_magic.so > "$WORK/check.so"
[ "$(md5f "$WORK/check.so")" = "$(md5f "$SO_PREBUILT")" ] || die "gradle APK so != build so"

echo "[2/6] apktool d starry → com/starry smali + yntt_smali → $DEX_NAME"
"$APKTOOL_BIN" d -f -o "$WORK/starry_dec" "$STARRY_APK" >/dev/null
SMALI_ROOT="$WORK/smali_in"
mkdir -p "$SMALI_ROOT/com"
shopt -s nullglob
for d in "$WORK/starry_dec"/smali "$WORK/starry_dec"/smali_classes*; do
  [ -d "$d/com/starry" ] || continue
  mkdir -p "$SMALI_ROOT/com/starry"
  rsync -a "$d/com/starry/" "$SMALI_ROOT/com/starry/"
done
shopt -u nullglob
rsync -a "$YNTT_SMALI/com/" "$SMALI_ROOT/com/"
for need in \
  "com/starry/magic/StarryInitProvider.smali" \
  "com/starry/magic/menu/MenuService.smali" \
  "com/starry/magic/sign/StarryAppComponentFactory.smali" \
  "com/starry/magic/sign/TapLoginForceWeb.smali" \
  "com/starry/magic/sign/YnttLoginRequest.smali" \
  "com/starry/magic/sign/YnttLoginRequest\$1.smali"; do
  [ -f "$SMALI_ROOT/$need" ] || die "$need missing（Java 桥没编进 starry app？）"
done
"$SMALI_BIN" assemble -o "$WORK/$DEX_NAME" "$SMALI_ROOT"
ls -la "$WORK/$DEX_NAME"
LC_ALL=C grep -aqF "com/taptap/sdk/LoginRequest" "$WORK/$DEX_NAME" || die "$DEX_NAME 未含 YnttLoginRequest"

MB_JAVA="$STARRY_SRC/app/src/main/java/com/starry/magic/bridge/ModBridge.java"
[ -f "$MB_JAVA" ] || die "missing $MB_JAVA"
NATIVE_TOTAL=0
NATIVE_MISS=0
for m in $(LC_ALL=C grep -vE '^[[:space:]]*//' "$MB_JAVA" | LC_ALL=C grep -oE '\bnative[A-Za-z0-9_]+' | sort -u); do
  NATIVE_TOTAL=$((NATIVE_TOTAL + 1))
  LC_ALL=C grep -aqF "$m" "$WORK/$DEX_NAME" || { echo "ERROR: $DEX_NAME 缺 native 声明 $m" >&2; NATIVE_MISS=$((NATIVE_MISS + 1)); }
done
[ "$NATIVE_MISS" -eq 0 ] || die "$DEX_NAME 与 ModBridge.java 声明不一致（$NATIVE_MISS/$NATIVE_TOTAL 缺失）"
echo "  dex↔ModBridge native 声明校验通过（$NATIVE_TOTAL 项）"

cp -f "$WORK/$DEX_NAME" "$DEX_STAGE/$DEX_NAME"
echo "  $DEX_NAME → $DEX_STAGE/$DEX_NAME ($(md5f "$DEX_STAGE/$DEX_NAME"))"

echo "[3/6] binary AndroidManifest（默认 Application；换 appComponentFactory + provider/service/权限）"
if [ -n "${WSCQ_BINARY_MANIFEST:-}" ] && [ -f "${WSCQ_BINARY_MANIFEST:-}" ]; then
  cp "$WSCQ_BINARY_MANIFEST" "$WORK/AndroidManifest.xml"
  echo "  using $WSCQ_BINARY_MANIFEST"
else
  "$APKTOOL_BIN" d -f -s --no-assets -o "$WORK/orig_dec" "$ORIG_APK" >/dev/null
  python3 - "$WORK/orig_dec/AndroidManifest.xml" "$PKG" "$AUTHORITY" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1])
pkg = sys.argv[2]
authority = sys.argv[3]
t = p.read_text(encoding="utf-8")
perms = []
if "SYSTEM_ALERT_WINDOW" not in t:
    perms.append('    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>')
if 'android.permission.FOREGROUND_SERVICE"' not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE"/>')
if "FOREGROUND_SERVICE_SPECIAL_USE" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>')
if perms:
    i = t.find("<uses-permission")
    if i < 0:
        raise SystemExit("no <uses-permission> in manifest")
    t = t[:i] + "\n".join(perms) + "\n" + t[i:]
old_factory = 'android:appComponentFactory="androidx.core.app.CoreComponentFactory"'
new_factory = 'android:appComponentFactory="com.starry.magic.sign.StarryAppComponentFactory"'
if new_factory not in t:
    if old_factory not in t:
        raise SystemExit("expected CoreComponentFactory not found")
    t = t.replace(old_factory, new_factory, 1)
if "com.starry.magic.StarryInitProvider" not in t:
    prov = '''
        <provider
            android:name="com.starry.magic.StarryInitProvider"
            android:authorities="%s"
            android:enabled="true"
            android:exported="false"
            android:initOrder="100" />
''' % authority
    t = t.replace("</application>", prov + "\n    </application>", 1)
if "com.starry.magic.menu.MenuService" not in t:
    svc = '''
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
'''
    t = t.replace("</application>", svc + "\n    </application>", 1)
p.write_text(t, encoding="utf-8")
print("  text Manifest patched（原 <application> 无 android:name，保持默认 Application）")
PY
  rm -rf "$WORK/orig_dec"/smali* 2>/dev/null || true
  "$APKTOOL_BIN" b -f "$WORK/orig_dec" -o "$WORK/mf_only.apk" >/dev/null
  unzip -p "$WORK/mf_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
fi
ls -la "$WORK/AndroidManifest.xml"

echo "[4/6] binary Manifest 回读校验（provider/service/权限/factory + 官方节点不变）"
if [ -x "$AAPT2" ]; then
  "$AAPT2" dump xmltree --file AndroidManifest.xml "$ORIG_APK" > "$WORK/tree_orig.txt"
  python3 - "$WORK/AndroidManifest.xml" "$WORK/mf_check.apk" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[2], "w")
i = zipfile.ZipInfo("AndroidManifest.xml")
i.compress_type = zipfile.ZIP_DEFLATED
z.writestr(i, open(sys.argv[1], "rb").read())
z.close()
PY
  "$AAPT2" dump xmltree --file AndroidManifest.xml "$WORK/mf_check.apk" > "$WORK/tree_new.txt" 2>/dev/null \
    || die "aapt2 无法解析新 manifest"
  grep -q "com.starry.magic.StarryInitProvider" "$WORK/tree_new.txt" || die "新 manifest 缺 StarryInitProvider"
  grep -q "com.starry.magic.menu.MenuService" "$WORK/tree_new.txt" || die "新 manifest 缺 MenuService"
  grep -q "android.permission.FOREGROUND_SERVICE_SPECIAL_USE" "$WORK/tree_new.txt" || die "新 manifest 缺 FOREGROUND_SERVICE_SPECIAL_USE"
  grep -q "com.starry.magic.sign.StarryAppComponentFactory" "$WORK/tree_new.txt" || die "新 manifest 未替换 appComponentFactory"
  grep -q "com.unity3d.player.PrivacyActivity" "$WORK/tree_new.txt" || die "新 manifest 丢了官方 launcher activity"
  sed -E 's/\(line=[0-9]+\)//' "$WORK/tree_orig.txt" > "$WORK/o.norm"
  sed -E 's/\(line=[0-9]+\)//' "$WORK/tree_new.txt" > "$WORK/n.norm"
  python3 - "$WORK/o.norm" "$WORK/n.norm" <<'PY'
import sys
from collections import Counter
from pathlib import Path
def canon(path):
    stack, out = [], []
    for ln in Path(path).read_text(encoding='utf-8').splitlines():
        if not ln.strip(): continue
        ind = len(ln) - len(ln.lstrip(' '))
        core = ln.strip()
        if core.startswith('N:'): continue
        if core.startswith('E:'):
            lv = (ind + 2) // 4
            stack = stack[:lv - 1]
            stack.append(core[2:].strip().split(' ')[0])
            out.append('/'.join(stack))
        elif core.startswith('A:') and stack:
            out.append('/'.join(stack[:ind // 4]) + '|' + core)
    return Counter(out)
o, n = canon(sys.argv[1]), canon(sys.argv[2])
dropped = o - n
added = sum((n - o).values())
unexpected = {k: v for k, v in dropped.items() if not ('appComponentFactory' in k and 'androidx.core.app.CoreComponentFactory' in k)}
if unexpected:
    for k, v in list(unexpected.items())[:10]:
        print(f'  LOST x{v}: {k}', file=sys.stderr)
    raise SystemExit(f'manifest 重建丢失官方节点（{sum(unexpected.values())} 项）')
if not (15 <= added <= 40):
    raise SystemExit(f'manifest 新增节点数异常（{added} 项）')
print(f'  manifest ok (新增 {added} 项 / 丢弃 {sum(dropped.values())} 项=旧 factory，顺序无关)')
PY
else
  echo "  WARN: aapt2 不在 ${AAPT2}，跳过 manifest 回读校验" >&2
fi

echo "[5/6] surgical zip merge（原 dex/arsc/assets/lib 字节不变）"
python3 - "$ORIG_APK" "$WORK" "$UNSIGNED" "$SO_PREBUILT" "$NDK_CXX" "$DEX_NAME" <<'PY'
import hashlib, sys, zipfile
from pathlib import Path
src = Path(sys.argv[1])
work = Path(sys.argv[2])
dst = Path(sys.argv[3])
so = Path(sys.argv[4]).read_bytes()
cxx = Path(sys.argv[5]).read_bytes()
manifest = (work / 'AndroidManifest.xml').read_bytes()
dex_name = sys.argv[6]
dex_new = (work / dex_name).read_bytes()
replace = {'AndroidManifest.xml': manifest}
extras = {dex_name: dex_new, 'lib/arm64-v8a/libstarry_magic.so': so, 'lib/arm64-v8a/libc++_shared.so': cxx}
with zipfile.ZipFile(src, 'r') as zin, zipfile.ZipFile(dst, 'w') as zout:
    original_names = zin.namelist()
    for item in zin.infolist():
        name = item.filename
        if name == 'META-INF/MANIFEST.MF' or (name.startswith('META-INF/') and name.endswith(('.SF', '.RSA', '.DSA', '.EC'))):
            continue
        if name in extras:
            continue
        data = replace.get(name)
        if data is None:
            data = zin.read(item)
        info = zipfile.ZipInfo(name, item.date_time)
        info.compress_type = zipfile.ZIP_STORED if name == 'resources.arsc' else item.compress_type
        info.external_attr = item.external_attr
        info.create_system = 3
        zout.writestr(info, data)
    for name, data in extras.items():
        info = zipfile.ZipInfo(name)
        info.compress_type = zipfile.ZIP_STORED if name.startswith('lib/') and name.endswith('.so') else zipfile.ZIP_DEFLATED
        info.create_system = 3
        zout.writestr(info, data)
with zipfile.ZipFile(src, 'r') as zin, zipfile.ZipFile(dst, 'r') as zout:
    out_names = set(zout.namelist())
    changed = 0
    for n in original_names:
        if n == 'META-INF/MANIFEST.MF' or (n.startswith('META-INF/') and n.endswith(('.SF', '.RSA', '.DSA', '.EC'))) or n in replace or n in extras:
            continue
        if hashlib.sha256(zin.read(n)).digest() != hashlib.sha256(zout.read(n)).digest():
            raise SystemExit(f'unchanged entry changed: {n}')
        changed += 1
    for n in ('classes.dex', 'resources.arsc', 'lib/arm64-v8a/libil2cpp.so', 'lib/arm64-v8a/libunity.so', 'assets/bin/Data/Managed/Metadata/global-metadata.dat'):
        if n not in out_names:
            raise SystemExit(f'{n} missing from output')
    if dex_name not in out_names:
        raise SystemExit(f'{dex_name} missing')
    pkg_so = zout.read('lib/arm64-v8a/libstarry_magic.so')
    if hashlib.sha256(pkg_so).digest() != hashlib.sha256(so).digest():
        raise SystemExit('packaged libstarry_magic.so != build output')
print(f'surgical zip verified: {changed} 个原始条目字节不变 + {dex_name} + starry so')
PY

echo "[6/6] unsigned output → $UNSIGNED"
echo "unsigned_md5=$(md5f "$UNSIGNED")"
echo "unsigned_size=$(filesize "$UNSIGNED")"
