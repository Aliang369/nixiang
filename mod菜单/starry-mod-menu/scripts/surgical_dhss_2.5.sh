#!/usr/bin/env bash
# 大话蜀山 (com.cylj.rogue.tp479) TapTap — 外科组装（双机通用：mac / win Git Bash）
#
# 官包零改动：classes.dex / classes3/4.dex / resources.arsc / lib/**.so 字节不变。
# 改动：
#   - 改 AndroidManifest（保留原 application 与 appComponentFactory；只 +StarryInitProvider + MenuService + 权限三条）
#   - 新增 classes5.dex（星光 smali：StarryInitProvider / MenuService / OTA）
#   - 替换 classes2.dex（TapTap A 轨改包法产物）
#   - 新增 lib/arm64-v8a/libstarry_magic.so + libc++_shared.so
#   - 保留官方 META-INF 非签名条目
#
# Windows 专有三条：
#   W1 仓库路径含中文（mod菜单）→ gradle 在 13_scratch/dhss_surgical 的 ASCII 暂存目录里跑
#   W2 暂存副本里删掉 local.properties（mac 的 sdk.dir）+ 显式 ANDROID_HOME（不手写 sdk.dir）
#   W3 gradle 必须 </dev/null，否则 daemon 持管道把调用方挂死
#
# 产物：08_output/大话蜀山/大话蜀山_<ver>_surgical-unsigned.apk（未签名，签名见 dhss_sign.sh）
# 用法: bash mod菜单/starry-mod-menu/scripts/surgical_dhss_2.5.sh
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
STARRY_SRC="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SCRIPT_DIR/../../.." && pwd)}"

# shellcheck source=../../../04_scripts/_common/env.sh
source "$NIXIANG/04_scripts/_common/env.sh"

GAME="大话蜀山"
VERSION="${DHSS_VERSION:-2.8}"
PKG="com.cylj.rogue.tp479"
ORIG_APK="${DHSS_ORIG_APK:-$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_taptap_official.apk}"
ORIG_MD5_FILE="$NIXIANG/02_apks/$GAME/${GAME}_${VERSION}_taptap_official.md5"

md5f() { if command -v md5sum >/dev/null 2>&1; then md5sum "$1" | awk '{print $1}'; else md5 -q "$1"; fi; }
md5stdin() { if command -v md5sum >/dev/null 2>&1; then md5sum | awk '{print $1}'; else md5 -q -; fi; }
winpath() { if command -v cygpath >/dev/null 2>&1; then cygpath -m -- "$1"; else echo "$1"; fi; }

PY="${NIXIANG_PYTHON:-python3}"
APKTOOL="${NIXIANG_APKTOOL_BIN:-}"
if [[ -z "$APKTOOL" ]]; then
  if [[ -x "$NIXIANG/01_tools/apktool/apktool" ]]; then APKTOOL="$NIXIANG/01_tools/apktool/apktool"; else APKTOOL="apktool"; fi
fi
AAPT2="${NIXIANG_BUILD_TOOLS:+$NIXIANG_BUILD_TOOLS/aapt2}"
if [ -n "${AAPT2:-}" ] && [ ! -f "$AAPT2" ] && [ -f "$AAPT2.exe" ]; then AAPT2="$AAPT2.exe"; fi

if [[ -n "${DHSS_ORIG_MD5:-}" ]]; then
  ORIG_MD5="$DHSS_ORIG_MD5"
elif [[ -f "$ORIG_MD5_FILE" ]]; then
  ORIG_MD5="$(tr -d '[:space:]' < "$ORIG_MD5_FILE")"
else
  ORIG_MD5="$(md5f "$ORIG_APK")"
  printf '%s\n' "$ORIG_MD5" > "$ORIG_MD5_FILE"
fi

OUT="$NIXIANG/08_output/$GAME"
UNSIGNED="$OUT/${GAME}_${VERSION}_surgical-unsigned.apk"
MF_CACHE="$NIXIANG/07_patched/$GAME/surgical/AndroidManifest_${VERSION}.xml"
SMALI_BIN="$NIXIANG/01_tools/smali/smali"
BAKSMALI_BIN="$NIXIANG/01_tools/smali/baksmali"
NEW_DEX="classes5.dex"
PATCHED_DEX2="${DHSS_PATCHED_DEX2:-$NIXIANG/07_patched/$GAME/surgical/classes2.dex}"

[[ -f "$ORIG_APK" ]] || { echo "ERROR: missing $ORIG_APK" >&2; exit 1; }
[[ -f "$SMALI_BIN" ]] || { echo "ERROR: missing $SMALI_BIN" >&2; exit 1; }
SO_PREBUILT="${DHSS_SO:-$STARRY_SRC/libs_dhss/arm64-v8a/libstarry_magic.so}"
[[ -f "$PATCHED_DEX2" ]] \
  || { echo "ERROR: 缺 A 轨 classes2.dex ${PATCHED_DEX2}（先跑 dhss_patch_tapsdk_dex.py）" >&2; exit 1; }
[[ -f "$SO_PREBUILT" ]] \
  || { echo "ERROR: missing modern so ${SO_PREBUILT}（先跑 dhss_build_so.sh）" >&2; exit 1; }
echo "[check] modern so = $SO_PREBUILT"
ACTUAL_MD5=$(md5f "$ORIG_APK")
[[ "$ACTUAL_MD5" == "$ORIG_MD5" ]] || { echo "ERROR: 官包指纹不符 $ACTUAL_MD5 != $ORIG_MD5" >&2; exit 1; }

# ---- 工作区（ASCII、在工作区内，收尾可清）----
WORK_ROOT="$NIXIANG/13_scratch/dhss_surgical"
LOCK_DIR="$WORK_ROOT/.lock"
mkdir -p "$WORK_ROOT"
if ! mkdir "$LOCK_DIR" 2>/dev/null; then
  echo "ERROR: lock $LOCK_DIR held" >&2; exit 1
fi
echo $$ >"$LOCK_DIR/pid"
WORK="$WORK_ROOT/work"
rm -rf "$WORK"
mkdir -p "$WORK" "$OUT" "$(dirname "$MF_CACHE")"
trap 'rm -rf "$WORK"; rm -rf "$LOCK_DIR"' EXIT

# ============================================================
echo "[1/6] gradle assembleRelease (starry → smali + certs)"
STAGE="$WORK_ROOT/starry"
rm -rf "$STAGE"
mkdir -p "$STAGE"
rsync -a \
  --exclude '.gradle/' --exclude 'app/build/' --exclude 'build/' \
  --exclude 'auth-server/.venv/' --exclude 'auth-server/data/' --exclude '.idea/' \
  --exclude 'obj_*/' --exclude 'libs_*/' \
  "$STARRY_SRC/" "$STAGE/"
rm -f "$STAGE/local.properties"   # W2：mac 的 sdk.dir，不能带进 Windows 构建

SDK=""
for cand in "${ANDROID_HOME:-}" \
            "$(cygpath -u "${LOCALAPPDATA:-$HOME/AppData/Local}" 2>/dev/null)/Android/Sdk" \
            "$HOME/AppData/Local/Android/Sdk" \
            "$NIXIANG/01_tools/android-sdk"; do
  [ -n "$cand" ] && [ -d "$cand/platforms" ] && { SDK="$cand"; break; }
done
[[ -n "$SDK" ]] || { echo "ERROR: 找不到带 platforms/ 的 Android SDK" >&2; exit 1; }
export ANDROID_HOME; ANDROID_HOME="$(winpath "$SDK")"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
if [[ -n "${NIXIANG_JAVA17:-}" ]]; then export JAVA_HOME="$NIXIANG_JAVA17"; export PATH="$JAVA_HOME/bin:$PATH"; fi
echo "  ANDROID_HOME=$ANDROID_HOME JAVA_HOME=${JAVA_HOME:-<default>}"

( cd "$STAGE" && sh gradlew assembleRelease --offline --no-daemon --console=plain </dev/null \
    > "$WORK_ROOT/gradle.log" 2>&1 ) \
  || { echo "ERROR: gradle 失败，日志 $WORK_ROOT/gradle.log" >&2; tail -25 "$WORK_ROOT/gradle.log" >&2; exit 1; }
STARRY_APK="$STAGE/app/build/outputs/apk/release/app-release.apk"
[[ -f "$STARRY_APK" ]] || { echo "ERROR: missing $STARRY_APK" >&2; exit 1; }
echo "  starry apk = $STARRY_APK ($(wc -c <"$STARRY_APK" | tr -d ' ') B)"

# ============================================================
echo "[2/6] apktool d starry → com/starry smali → $NEW_DEX"
"$APKTOOL" d -f -o "$WORK/starry_dec" "$STARRY_APK" >/dev/null
SMALI_ROOT="$WORK/smali_in"
mkdir -p "$SMALI_ROOT"
shopt -s nullglob
for d in "$WORK/starry_dec"/smali "$WORK/starry_dec"/smali_classes*; do
  [[ -d "$d/com/starry" ]] || continue
  mkdir -p "$SMALI_ROOT/com"
  cp -a "$d/com/starry" "$SMALI_ROOT/com/"
done
shopt -u nullglob
[[ -f "$SMALI_ROOT/com/starry/magic/StarryInitProvider.smali" ]] \
  || { echo "ERROR: StarryInitProvider.smali missing（Java 桥没编进 starry app）" >&2; exit 1; }
[[ -f "$SMALI_ROOT/com/starry/magic/menu/MenuService.smali" ]] \
  || { echo "ERROR: MenuService.smali missing" >&2; exit 1; }

# TapTap 双轨制：登录只走 A 轨改包法（classes2.dex）。
# 框架侧 TapLoginForceWeb 的白名单已于 2026-11-11 整体删除（类还在，但没有包名列表；本包也没有
# games/dhss/GameHookImpl ⇒ 框架根本不会对本包调用它）。这里只做「若仍残留裸包名就剔除」的兜底，
# 找不到包名不算失败。
TLFW_SMALI="$SMALI_ROOT/com/starry/magic/sign/TapLoginForceWeb.smali"
if [[ -f "$TLFW_SMALI" ]]; then
  if grep -q "$PKG" "$TLFW_SMALI"; then
    "$PY" - "$TLFW_SMALI" "$PKG" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
old = chr(34) + pkg + chr(34)
if old not in t:
    raise SystemExit("ERROR: 命中包名但不是裸串常量: " + old)
p.write_text(t.replace(old, chr(34) + pkg + ".disabled" + chr(34)), encoding="utf-8")
print("  TapLoginForceWeb 白名单残留已剔除（登录只走 A 轨 classes2.dex）")
PY
    if grep -q "\"$PKG\"" "$TLFW_SMALI"; then echo "ERROR: 白名单剔除失败（仍含裸包名）" >&2; exit 1; fi
  else
    echo "  TapLoginForceWeb 无白名单（框架 2026-11-11 已删；本包无 GameHookImpl）⇒ 仅 A 轨生效"
  fi
fi
bash "$SMALI_BIN" assemble -o "$WORK/$NEW_DEX" "$SMALI_ROOT"
ls -la "$WORK/$NEW_DEX"

mkdir -p "$WORK/lib/arm64-v8a"
cp "$SO_PREBUILT" "$WORK/lib/arm64-v8a/"
NDK_CXX=""
for ndk in "${NIXIANG_NDK_HOME:-}" "${ANDROID_NDK_HOME:-}" \
           "$(cygpath -u "${LOCALAPPDATA:-$HOME/AppData/Local}" 2>/dev/null)/Android/Sdk/ndk/27.0.12077973" \
           "$HOME/AppData/Local/Android/Sdk/ndk/27.0.12077973" \
           "$NIXIANG/01_tools/android-sdk/ndk/android-ndk-r27c"; do
  [[ -n "$ndk" ]] || continue
  for pre in "$ndk"/toolchains/llvm/prebuilt/*; do   # 宿主目录名随平台变，不写死
    c="$pre/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
    [[ -f "$c" ]] && { NDK_CXX="$c"; break 2; }
  done
done
if [[ -n "$NDK_CXX" ]]; then cp "$NDK_CXX" "$WORK/lib/arm64-v8a/libc++_shared.so"; else echo "  WARN: 未找到 libc++_shared.so"; fi
if [[ -d "$WORK/starry_dec/assets/certs" ]]; then
  mkdir -p "$WORK/assets/certs"
  cp -R "$WORK/starry_dec/assets/certs/." "$WORK/assets/certs/"
fi

# ============================================================
echo "[3/6] binary AndroidManifest（保留原 application / appComponentFactory）"
if [[ -n "${DHSS_BINARY_MANIFEST:-}" && -f "$DHSS_BINARY_MANIFEST" ]]; then
  cp "$DHSS_BINARY_MANIFEST" "$WORK/AndroidManifest.xml"
  echo "  using $DHSS_BINARY_MANIFEST"
elif [[ -f "$MF_CACHE" ]]; then
  cp "$MF_CACHE" "$WORK/AndroidManifest.xml"
  echo "  using cached $MF_CACHE"
else
  echo "  generate binary Manifest once (apktool d -s --no-assets + b extract)"
  "$APKTOOL" d -f -s --no-assets -o "$WORK/orig_dec" "$ORIG_APK" >/dev/null
  "$PY" - "$WORK/orig_dec/AndroidManifest.xml" "$PKG" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1]); pkg = sys.argv[2]
t = p.read_text(encoding="utf-8")
perms = []
if "SYSTEM_ALERT_WINDOW" not in t:
    perms.append('    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>')
if 'name="android.permission.FOREGROUND_SERVICE"' not in t and "android.permission.FOREGROUND_SERVICE/" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE"/>')
if "FOREGROUND_SERVICE_SPECIAL_USE" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>')
if perms:
    i = t.find("<uses-permission")
    if i < 0:
        raise SystemExit("no <uses-permission> in manifest")
    t = t[:i] + "\n".join(perms) + "\n" + t[i:]
# 本游戏 <application android:name="com.cylj.rogue.CWApplication">：
# 不替换 Application，走 StarryInitProvider（ContentProvider.onCreate 早于 Activity.onCreate）。
if "com.starry.magic.StarryInitProvider" not in t:
    prov = '''
        <provider
            android:name="com.starry.magic.StarryInitProvider"
            android:authorities="%s.starryinit"
            android:enabled="true"
            android:exported="false"
            android:initOrder="100" />
''' % pkg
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
print("  text Manifest patched (provider 注入, 保留原 Application)")
PY
  rm -rf "$WORK/orig_dec"/smali* 2>/dev/null || true
  "$APKTOOL" b -f "$WORK/orig_dec" -o "$WORK/mf_only.apk" >/dev/null
  unzip -p "$WORK/mf_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
  cp "$WORK/AndroidManifest.xml" "$MF_CACHE"
  echo "  cached → $MF_CACHE"
fi
ls -la "$WORK/AndroidManifest.xml"

# ============================================================
echo "[4/6] binary Manifest 回读校验（provider/service/权限 + 官方节点零删除）"
if [[ -n "${AAPT2:-}" && -f "$AAPT2" ]]; then
  "$AAPT2" dump xmltree --file AndroidManifest.xml "$ORIG_APK" > "$WORK/tree_orig.txt"
  "$PY" - "$WORK/AndroidManifest.xml" "$WORK/mf_check.apk" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[2], "w")
i = zipfile.ZipInfo("AndroidManifest.xml")
i.compress_type = zipfile.ZIP_DEFLATED
z.writestr(i, open(sys.argv[1], "rb").read())
z.close()
PY
  "$AAPT2" dump xmltree --file AndroidManifest.xml "$WORK/mf_check.apk" > "$WORK/tree_new.txt" 2>/dev/null \
    || { echo "ERROR: aapt2 无法解析新 manifest" >&2; exit 1; }
  grep -q "com.starry.magic.StarryInitProvider" "$WORK/tree_new.txt" \
    || { echo "ERROR: 新 manifest 缺 StarryInitProvider" >&2; exit 1; }
  grep -q "com.starry.magic.menu.MenuService" "$WORK/tree_new.txt" \
    || { echo "ERROR: 新 manifest 缺 MenuService" >&2; exit 1; }
  grep -q "android.permission.FOREGROUND_SERVICE_SPECIAL_USE" "$WORK/tree_new.txt" \
    || { echo "ERROR: 新 manifest 缺 FOREGROUND_SERVICE_SPECIAL_USE" >&2; exit 1; }
  grep -q "com.cylj.rogue.CWApplication" "$WORK/tree_new.txt" \
    || { echo "ERROR: 新 manifest 丢了官方 Application 类" >&2; exit 1; }
  sed -E 's/\(line=[0-9]+\)//' "$WORK/tree_orig.txt" > "$WORK/o.norm"
  sed -E 's/\(line=[0-9]+\)//' "$WORK/tree_new.txt" > "$WORK/n.norm"
  DIFF_N="$(diff "$WORK/o.norm" "$WORK/n.norm" | grep -c '^>' || true)"
  DIFF_D="$(diff "$WORK/o.norm" "$WORK/n.norm" | grep -c '^<' || true)"
  [[ "$DIFF_D" == "0" ]] || { echo "ERROR: manifest 重建丢失了官方节点（$DIFF_D 行）" >&2; exit 1; }
  [[ "$DIFF_N" -ge 15 && "$DIFF_N" -le 25 ]] \
    || { echo "ERROR: manifest 新增节点数异常（$DIFF_N 行，期望 15~25）" >&2; exit 1; }
  echo "  manifest ok (新增 $DIFF_N 行，无删除)"
else
  echo "  WARN: aapt2 不可用，跳过 manifest 回读校验"
fi

# ============================================================
echo "[5/6] zip surgical merge → $UNSIGNED"
"$PY" - "$ORIG_APK" "$WORK" "$UNSIGNED" "$NEW_DEX" "$PATCHED_DEX2" <<'PY'
import sys, zipfile, hashlib
from pathlib import Path

src, work, dst, new_dex = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]), sys.argv[4]
mf = (work / "AndroidManifest.xml").read_bytes()
cnew = (work / new_dex).read_bytes()
extras = {}
extras["classes2.dex"] = Path(sys.argv[5]).read_bytes()   # A 轨改包法
for p in (work / "lib").rglob("*"):
    if p.is_file():
        extras["lib/" + str(p.relative_to(work / "lib")).replace("\\", "/")] = p.read_bytes()
certs = work / "assets" / "certs"
if certs.is_dir():
    for p in certs.rglob("*"):
        if p.is_file():
            extras["assets/certs/" + str(p.relative_to(certs)).replace("\\", "/")] = p.read_bytes()

SIG_NAMES = {"META-INF/MANIFEST.MF"}
untouched = ["classes.dex", "classes3.dex", "classes4.dex",
             "resources.arsc",
             "lib/arm64-v8a/libil2cpp.so", "lib/arm64-v8a/libunity.so",
             "lib/arm64-v8a/libmain.so", "lib/arm64-v8a/libtapsdkcore.so",
             "lib/arm64-v8a/libthemis.so",
             "assets/bin/Data/Managed/Metadata/global-metadata.dat"]

zin = zipfile.ZipFile(src, "r")
names = set(zin.namelist())
assert "AndroidManifest.xml" in names, "orig apk missing AndroidManifest.xml"
assert new_dex not in names, "orig apk already has " + new_dex + " — 需换 DEX 编号"
for n in untouched:
    assert n in names, "orig apk missing " + n

def is_sig(name):
    if name in SIG_NAMES:
        return True
    if not name.startswith("META-INF/"):
        return False
    return name.upper().endswith((".SF", ".RSA", ".DSA", ".EC"))

kept_meta = [n for n in names if n.startswith("META-INF/") and not is_sig(n)]

zout = zipfile.ZipFile(dst, "w")
n = 0
for item in zin.infolist():
    name = item.filename
    if is_sig(name):
        continue
    if name in extras:
        continue
    data = mf if name == "AndroidManifest.xml" else zin.read(item)
    info = zipfile.ZipInfo(name, item.date_time)
    if name == "resources.arsc":
        info.compress_type = zipfile.ZIP_STORED
    elif name == "AndroidManifest.xml":
        info.compress_type = zipfile.ZIP_DEFLATED
    else:
        info.compress_type = item.compress_type
    info.external_attr = item.external_attr
    info.create_system = 3
    zout.writestr(info, data)
    n += 1

info = zipfile.ZipInfo(new_dex)
info.compress_type = zipfile.ZIP_DEFLATED
info.create_system = 3
zout.writestr(info, cnew)
n += 1

for name, data in sorted(extras.items()):
    info = zipfile.ZipInfo(name)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.create_system = 3
    zout.writestr(info, data)
    n += 1
zin.close(); zout.close()

zin2 = zipfile.ZipFile(src, "r")
zout2 = zipfile.ZipFile(dst, "r")
for name in untouched:
    a = hashlib.sha256(zin2.read(name)).hexdigest()
    b = hashlib.sha256(zout2.read(name)).hexdigest()
    assert a == b, "changed: " + name
out_names = set(zout2.namelist())
for name in kept_meta:
    assert name in out_names, "lost " + name
assert new_dex in out_names
assert "lib/arm64-v8a/libstarry_magic.so" in out_names
assert not any(x.upper().endswith((".SF", ".RSA", ".DSA", ".EC")) for x in out_names), "signature leftovers"
assert "META-INF/MANIFEST.MF" not in out_names
print("  merged ok; entries=%d; %s=%d; untouched %d/%d verified; META-INF kept %d" % (n, new_dex, len(cnew), len(untouched), len(untouched), len(kept_meta)))
zin2.close(); zout2.close()
PY

# ============================================================
echo "[6/6] 闭环校验（包内 so == 构建产物；$NEW_DEX 含 StarryInitProvider）"
IN_DEX2_MD5="$(unzip -p "$UNSIGNED" classes2.dex | md5stdin)"
SRC_DEX2_MD5="$(md5f "$PATCHED_DEX2")"
if [[ "$IN_DEX2_MD5" != "$SRC_DEX2_MD5" ]]; then
  echo "ERROR: 包内 classes2.dex ($IN_DEX2_MD5) != A 轨补丁产物 ($SRC_DEX2_MD5)" >&2
  exit 1
fi
echo "[dex2-verify] 包内 classes2.dex == 补丁产物 ($IN_DEX2_MD5) ok"
IN_SO_MD5="$(unzip -p "$UNSIGNED" lib/arm64-v8a/libstarry_magic.so | md5stdin)"
SRC_SO_MD5="$(md5f "$SO_PREBUILT")"
if [[ "$IN_SO_MD5" != "$SRC_SO_MD5" ]]; then
  echo "ERROR: 包内 so ($IN_SO_MD5) != 构建产物 ($SRC_SO_MD5)——旧 so 混包，禁止交付" >&2
  exit 1
fi
echo "[so-verify] 包内 so md5 == 构建产物 ($IN_SO_MD5) ✓"
IN_SO_TAG="$(unzip -p "$UNSIGNED" lib/arm64-v8a/libstarry_magic.so | LC_ALL=C grep -ac 'dhss' || true)"
[[ "${IN_SO_TAG:-0}" -ge 1 ]] || { echo "ERROR: 包内 so 无 dhss 标签（旧游戏 so 混入）" >&2; exit 1; }
echo "[so-verify] 包内 so 含 dhss 标签 ✓"

rm -rf "$WORK/c5_check"
unzip -p "$UNSIGNED" "$NEW_DEX" > "$WORK/${NEW_DEX%.dex}_check.dex"
bash "$BAKSMALI_BIN" d -o "$WORK/c5_check" "$WORK/${NEW_DEX%.dex}_check.dex" >/dev/null
for f in com/starry/magic/StarryInitProvider.smali com/starry/magic/menu/MenuService.smali; do
  [[ -f "$WORK/c5_check/$f" ]] || { echo "ERROR: $NEW_DEX 缺 ${f}（smali 未打进包）" >&2; exit 1; }
done
echo "[dex-verify] $NEW_DEX 含 StarryInitProvider / MenuService ✓"

ls -lh "$UNSIGNED"
echo "DONE(unsigned): $UNSIGNED"
echo "NOTE: 未签名；由 04_scripts/大话蜀山/dhss_sign.sh 签名。"
