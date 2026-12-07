#!/usr/bin/env bash
# ================================================================
#  嘟嘟脸恶作剧 1.7.0（com.bilibili.trickcalcn，vc17016，B站）— 外科组装
#
#  路线（2026-12-07 真机实测修正；复刻斌哥注入/过检，不二次摸索）：
#    实测：保留 ACE 时主线程卡在 AceApplication.attachBaseContextShell → libtprt.so
#    sem_timedwait，进程被系统按「未绘制」反复杀，Provider 永远不到 ⇒ 必须切断 ACE。
#    · classes7.dex 的 App.super：AceApplication → bin.mt.signature.KillerApplication193
#      （killer 在 App 类初始化时进 <clinit>，早于 OneSDK.attachBaseContext）
#    · libil2cpp/libunity/global-metadata 换成同版本斌哥明文（原版磁盘是 TSS 加密）
#    · 删 libtprt.so / assets/__tp* / tpginf.dat / lib/armeabi-v7a/**
#    · libtersafe2.so 用斌哥同版本钝化版（包名等 282 B 差异）
#    · 删 Manifest ACE 服务 GP6Service/GP7Service/GP7Worker 与 AnoStamp meta
#    · 新增 classes17.dex（Starry 框架 + killer）；StarryInitProvider 首个 provider
#    · 玩法由 libstarry_magic.so 按 RVA 挂 Unit::TakeDamage / Time::get_deltaTime
#
#  底包身份（10_docs/嘟嘟脸恶作剧/斌哥改包抓点.md §8）：
#    size 355,316,304 B
#    md5    95ec8a04b4fba5da086d7fcb1ae12db0
#    sha256 510ec853f27e588a724eec2e0adc6a02ab2fe2501d059ef7afb6dfa9f858f3ec
#    官方证书 DER md5 4502a02a00395dec05a4134ad593224d
#
#  用法：
#    bash mod菜单/starry-mod-menu/scripts/surgical_dudl_1.7.0.sh
#    DUDU_BASE_APK=/path/to/base.apk bash ...
#    DUDU_INSTALL=1 DUDU_CLEAN=1 SERIAL=f9a116a2 bash ...   # 异签名：先卸载再装（用户已授权，不备份）
#    STARRY_INSTALL_ONLY=1 bash ...                           # 只验证 + 安装现有正式包
#    STARRY_TRACE=1 bash ...                                  # 带 StarryTrace
# ================================================================
set -euo pipefail

BUILD_TYPE="${STARRY_BUILD_TYPE:-release}"
if [[ "$BUILD_TYPE" != "release" && "$BUILD_TYPE" != "debug" ]]; then
  echo "ERROR: STARRY_BUILD_TYPE must be release or debug"; exit 1
fi
if [[ "$BUILD_TYPE" == "release" ]]; then
  GRADLE_TASK="assembleRelease"; APK_NAME="app-release.apk"
else
  GRADLE_TASK="assembleDebug"; APK_NAME="app-debug.apk"
fi

VERSION="1.7.0"
VC="17016"
BASELINE_MD5="95ec8a04b4fba5da086d7fcb1ae12db0"
BASELINE_SHA256="510ec853f27e588a724eec2e0adc6a02ab2fe2501d059ef7afb6dfa9f858f3ec"
OFFICIAL_CERT_MD5="4502a02a00395dec05a4134ad593224d"
BINGE_SHA256="d34fa1cdc63e46393d6493dddf9494f48219c94f1267e8b3a33cd7c81b5fef54"
PLAIN_IL2CPP_SHA256="3c122e303106e8734928a4ed7c3a92f6ed3600c1f97d1cc9c6cd7157f82878d1"
PLAIN_UNITY_SHA256="5d3885b0485736736d03aaee83318278ce52aafc39bbdcbeea2e1cf7996f4a35"
PLAIN_METADATA_SHA256="6f713e2119670fe0868ec2ae87feabceb967183d3d242af2725381a946ccf18d"
BINGE_TERSAFE2_SHA256="1c57148424c0090b4b99ca298df04df5ee2e098b51c83362323ad5b9d5b9caef"

TAG_MK="Android_dudl.mk"
TAG_MK_TAG="dudl"
SO_LABEL="[Dudl]"
AUTH_ID="ddlezj"
PKG="com.bilibili.trickcalcn"

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
STARRY_SRC="$(cd "$SCRIPT_DIR/.." && pwd)"
NIXIANG="${NIXIANG:-$(cd "$SCRIPT_DIR/../../.." && pwd)}"
KILLER_SCRIPT="$SCRIPT_DIR/endfield_killer_dex_1.7.2.sh"
KILLER_SMALI_SRC="$NIXIANG/04_scripts/嘟嘟脸恶作剧/assets/dudl_killer_smali"

ORIG_APK="${DUDU_BASE_APK:-}"
if [[ -z "$ORIG_APK" ]]; then
  for _cand in "$NIXIANG/02_apks/嘟嘟脸恶作剧/原版/嘟嘟脸恶作剧_${VERSION}_bili.apk" \
               "$NIXIANG/02_apks/嘟嘟脸恶作剧/嘟嘟脸恶作剧_${VERSION}_bili.apk"; do
    if [[ -f "$_cand" ]]; then ORIG_APK="$_cand"; break; fi
  done
fi
if [[ -z "$ORIG_APK" ]]; then
  echo "ERROR: 找不到 B站原版底包。用 DUDU_BASE_APK=<绝对路径> 指定；已尝试：" >&2
  echo "       $NIXIANG/02_apks/嘟嘟脸恶作剧/原版/嘟嘟脸恶作剧_${VERSION}_bili.apk" >&2
  exit 1
fi

BINGE_APK="${DUDU_BINGE_APK:-$NIXIANG/02_apks/嘟嘟脸恶作剧/嘟嘟脸恶作剧_${VERSION}_binge.apk}"
if [[ ! -f "$BINGE_APK" ]]; then
  echo "ERROR: 找不到同版本斌哥明文包：${BINGE_APK}（用 DUDU_BINGE_APK=<绝对路径> 指定）" >&2
  exit 1
fi

md5_of() { if command -v md5 >/dev/null 2>&1; then md5 -q "$1"; else md5sum "$1" | awk '{print $1}'; fi; }
sha256_of() { if command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1" | awk '{print $1}'; else sha256sum "$1" | awk '{print $1}'; fi; }

OUT="${DUDU_OUT:-$NIXIANG/08_output/嘟嘟脸恶作剧}"
SIGNER="$NIXIANG/01_tools/uber-apk-signer.jar"
SMALI_BIN="$NIXIANG/01_tools/smali/smali"
BAKSMALI_BIN="$NIXIANG/01_tools/smali/baksmali"
NDK="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/27.0.12077973}"
NDK_CXX="$NDK/toolchains/llvm/prebuilt/darwin-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
KS="$NIXIANG/01_tools/starry_release.jks"
SIGNED="$OUT/嘟嘟脸恶作剧_${VERSION}_surgical-releaseSigned.apk"
[[ "$BUILD_TYPE" == "debug" ]] && SIGNED="$OUT/嘟嘟脸恶作剧_${VERSION}_surgical-debugSigned.apk"
[[ "${STARRY_TRACE:-0}" == "1" ]] && SIGNED="$OUT/嘟嘟脸恶作剧_${VERSION}_surgical-trace-releaseSigned.apk"
MF_CACHE="$NIXIANG/07_patched/嘟嘟脸恶作剧/surgical_${VERSION}/AndroidManifest.xml"

export JAVA_HOME="${JAVA_HOME:-$(/usr/libexec/java_home -v 17 2>/dev/null || true)}"
export PATH="${JAVA_HOME:+$JAVA_HOME/bin:}$PATH"

BT=""
for v in 36.0.0 35.0.0 34.0.0; do
  if [[ -x "$HOME/Library/Android/sdk/build-tools/$v/zipalign" ]]; then BT="$HOME/Library/Android/sdk/build-tools/$v"; break; fi
done
[[ -n "$BT" ]] || { echo "ERROR: no build-tools found"; exit 1; }

[[ -f "$ORIG_APK" ]] || { echo "ERROR: missing $ORIG_APK"; exit 1; }
[[ -x "$SMALI_BIN" && -x "$BAKSMALI_BIN" ]] || { echo "ERROR: missing smali tools"; exit 1; }
[[ -f "$KS" ]] || { echo "ERROR: missing keystore $KS"; exit 1; }
[[ -f "$KILLER_SCRIPT" ]] || { echo "ERROR: missing $KILLER_SCRIPT"; exit 1; }
[[ -d "$KILLER_SMALI_SRC/mt/signature" ]] || { echo "ERROR: missing killer smali $KILLER_SMALI_SRC"; exit 1; }

echo "[0/7] 底包：$ORIG_APK"
BASE_MD5="$(md5_of "$ORIG_APK")"
BASE_SHA="$(sha256_of "$ORIG_APK")"
BASE_SIZE="$(stat -f %z "$ORIG_APK" 2>/dev/null || stat -c %s "$ORIG_APK")"
echo "      size=$BASE_SIZE md5=$BASE_MD5 sha256=$BASE_SHA"
if [[ "$BASE_MD5" != "$BASELINE_MD5" || "$BASE_SHA" != "$BASELINE_SHA256" ]]; then
  if [[ "${DUDU_ALLOW_ANY_BASE:-0}" == "1" ]]; then
    echo "      [WARN] 底包与 1.7.0 B站基线不符（DUDU_ALLOW_ANY_BASE=1，按显式授权继续）"
  else
    echo "ERROR: 底包身份不符（版本/渠道不对？真要继续置 DUDU_ALLOW_ANY_BASE=1）" >&2
    exit 1
  fi
fi

BINGE_SHA="$(sha256_of "$BINGE_APK")"
echo "      斌哥明文包：$BINGE_APK"
echo "      sha256=$BINGE_SHA"
if [[ "$BINGE_SHA" != "$BINGE_SHA256" ]]; then
  if [[ "${DUDU_ALLOW_ANY_BASE:-0}" == "1" ]]; then
    echo "      [WARN] 斌哥包与 1.7.0 基线不符（DUDU_ALLOW_ANY_BASE=1，按显式授权继续）"
  else
    echo "ERROR: 斌哥包身份不符（同版本明文 so/metadata 才能替换）" >&2
    exit 1
  fi
fi

DEX_N="$(python3 "$NIXIANG/04_scripts/_common/next_free_dex.py" "$ORIG_APK")"
case "$DEX_N" in ''|*[!0-9]*) echo "ERROR: bad dex index '$DEX_N'"; exit 1;; esac
DEX_NAME="classes${DEX_N}.dex"

MK="$STARRY_SRC/app/src/main/jni/$TAG_MK"
[[ -f "$MK" ]] || { echo "ERROR: missing $MK"; exit 1; }
grep -E "Games/DudlMod\.cpp" "$MK" >/dev/null || { echo "ERROR: $TAG_MK missing DudlMod.cpp"; exit 1; }
grep -E "Games/DudlEntry\.cpp" "$MK" >/dev/null || { echo "ERROR: $TAG_MK missing DudlEntry.cpp"; exit 1; }
echo "[check] $TAG_MK dex=$DEX_NAME vc=$VC pkg=$PKG"

LOCK_DIR="/tmp/dudu_surgical.lockdir"
if ! mkdir "$LOCK_DIR" 2>/dev/null; then
  echo "ERROR: lock $LOCK_DIR held (pid=$(cat "$LOCK_DIR/pid" 2>/dev/null || echo ?))"; exit 1
fi
echo $$ >"$LOCK_DIR/pid"
WORK="$(mktemp -d /tmp/dudu_surgical.XXXXXX)"
trap 'if [[ "${DUDU_KEEP_WORK:-0}" == "1" ]]; then echo "KEEP WORK=$WORK"; else rm -rf "$WORK"; fi; rm -rf "$LOCK_DIR"' EXIT
mkdir -p "$OUT" "$WORK" "$(dirname "$MF_CACHE")"

dudu_install() {
  SERIAL_ARG=()
  [[ -n "${SERIAL:-}" ]] && SERIAL_ARG=(-s "$SERIAL")
  A=("${SERIAL_ARG[@]+"${SERIAL_ARG[@]}"}")
  if [[ "${DUDU_CLEAN:-0}" == "1" ]]; then
    echo "[install] 用户已授权异签名卸载重装（不做数据备份）"
    adb "${A[@]+"${A[@]}"}" shell am force-stop "$PKG" 2>/dev/null || true
    adb "${A[@]+"${A[@]}"}" shell "pm uninstall $PKG" 2>/dev/null \
      || adb "${A[@]+"${A[@]}"}" shell "su -c 'pm uninstall $PKG'" || true
  fi
  bash "$NIXIANG/04_scripts/_common/install_starry_apk.sh" \
    --apk "$SIGNED" --pkg "$PKG" --so-tag "$SO_LABEL" --game-id "$AUTH_ID" \
    ${SERIAL:+--serial "$SERIAL"} --no-seed
  bash "$NIXIANG/04_scripts/_common/ensure_starry_device_id_seed.sh" || true
  echo "log: adb logcat -s StarryApp:V StarryMagic:V StarryTrace:V Mod_Menu:V MenuService:V StarrySigKiller:V"
}

if [[ "${STARRY_INSTALL_ONLY:-0}" == "1" ]]; then
  [[ -f "$SIGNED" ]] || { echo "ERROR: 正式包不存在：$SIGNED"; exit 1; }
  echo "[install-only] 复用正式包（不重建）：$SIGNED"
  "$BT/apksigner" verify --print-certs "$SIGNED" > "$WORK/signer.txt" 2>&1 || true
  grep -q "CN=StarryMagic" "$WORK/signer.txt" || { echo "ERROR: 签名不是 StarryMagic"; cat "$WORK/signer.txt"; exit 1; }
  unzip -p "$SIGNED" lib/arm64-v8a/libstarry_magic.so > "$WORK/io.so"
  grep -a -F -q "$SO_LABEL" "$WORK/io.so" || { echo "ERROR: 包内 so 不是 Dudl"; exit 1; }
  grep -a -F -q "$AUTH_ID" "$WORK/io.so" || { echo "ERROR: 包内 so 缺 game_id"; exit 1; }
  echo "  so md5=$(md5_of "$WORK/io.so") apk md5=$(md5_of "$SIGNED")"
  dudu_install
  echo "DONE(install-only): $SIGNED"
  exit 0
fi

echo "[1/7] ndk-build ($TAG_MK) -> libs_${TAG_MK_TAG}"
NDK_BUILD="$NDK/ndk-build"
[[ -x "$NDK_BUILD" ]] || { echo "ERROR: missing $NDK_BUILD"; exit 1; }
NDK_EXTRA=()
[[ "${STARRY_TRACE:-0}" == "1" ]] && NDK_EXTRA+=(STARRY_TRACE=1)
OBJ_OUT="$STARRY_SRC/obj_${TAG_MK_TAG}"
LIBS_OUT="$STARRY_SRC/libs_${TAG_MK_TAG}"
(cd "$STARRY_SRC/app/src/main/jni" && \
  "$NDK_BUILD" NDK_PROJECT_PATH=../.. APP_BUILD_SCRIPT=./"$TAG_MK" NDK_APPLICATION_MK=./Application.mk \
  NDK_OUT="$OBJ_OUT" NDK_LIBS_OUT="$LIBS_OUT" \
  "${NDK_EXTRA[@]+"${NDK_EXTRA[@]}"}" -j"$(sysctl -n hw.ncpu 2>/dev/null || echo 4)")
SO_BUILT="$LIBS_OUT/arm64-v8a/libstarry_magic.so"
[[ -f "$SO_BUILT" ]] || { echo "ERROR: missing $SO_BUILT"; exit 1; }
if ! grep -a -F -q "$SO_LABEL" "$SO_BUILT" || ! grep -a -F -q "$AUTH_ID" "$SO_BUILT"; then
  echo "ERROR: so 不是 $SO_LABEL/$AUTH_ID"; exit 1
fi
for bad in '[Wggls]' '[Gjc2]' '[Dwct]' '[Cstjjs]' '[Hzsj]' '[Wxsj]' '[Endfield]'; do
  if grep -a -F -q -- "$bad" "$SO_BUILT"; then
    echo "ERROR: so 仍含上一款标签 $bad"; exit 1
  fi
done
for menu in '伤害倍率' '战斗加速' '无敌'; do
  LC_ALL=C grep -aq -- "$menu" "$SO_BUILT" || { echo "ERROR: so 缺菜单串 $menu"; exit 1; }
done
for dest in \
  "$STARRY_SRC/app/src/main/jniLibs/arm64-v8a" \
  "$STARRY_SRC/app/src/main/libs/arm64-v8a" \
  "$STARRY_SRC/app/libs/arm64-v8a"
do
  mkdir -p "$dest"
  cp -f "$SO_BUILT" "$dest/libstarry_magic.so"
done
echo "  so -> jniLibs ok md5=$(md5_of "$SO_BUILT")"

echo "[1b/7] gradle $GRADLE_TASK"
rsync -a --delete \
  --exclude '.gradle/' --exclude 'app/build/' --exclude 'build/' \
  --exclude 'auth-server/.venv/' --exclude 'auth-server/data/' --exclude '.idea/' \
  --exclude 'obj_*/' --exclude 'libs_*/' \
  "$STARRY_SRC/" "$WORK/starry/"
(cd "$WORK/starry" && ./gradlew "$GRADLE_TASK" --console=plain)
STARRY_APK="$WORK/starry/app/build/outputs/apk/$BUILD_TYPE/$APK_NAME"
[[ -f "$STARRY_APK" ]] || { echo "ERROR: missing $STARRY_APK"; exit 1; }
unzip -p "$STARRY_APK" lib/arm64-v8a/libstarry_magic.so > "$WORK/check.so"
grep -a -F -q "$SO_LABEL" "$WORK/check.so" || { echo "ERROR: gradle APK so 不是 Dudl"; exit 1; }

echo "[2/7] apktool d starry template"
apktool d -f -o "$WORK/starry_dec" "$STARRY_APK" >/dev/null

echo "[3/7] $DEX_NAME = com/starry + killer"
SMALI_ROOT="$WORK/smali_in"
mkdir -p "$SMALI_ROOT"
shopt -s nullglob
for d in "$WORK/starry_dec"/smali "$WORK/starry_dec"/smali_classes*; do
  [[ -d "$d/com/starry" ]] || continue
  rsync -a "$d/com/starry" "$SMALI_ROOT/com/"
done
shopt -u nullglob
[[ -f "$SMALI_ROOT/com/starry/magic/StarryInitProvider.smali" ]] \
  || { echo "ERROR: StarryInitProvider.smali missing"; exit 1; }
[[ -f "$SMALI_ROOT/com/starry/magic/menu/MenuService.smali" ]] \
  || { echo "ERROR: MenuService.smali missing"; exit 1; }

bash "$KILLER_SCRIPT" --pkg "$PKG" --base-apk "$ORIG_APK" \
  --expect-cert-md5 "$OFFICIAL_CERT_MD5" --smali-src "$KILLER_SMALI_SRC" \
  --merge-into "$SMALI_ROOT" --out "$WORK/dudl_signature_killer.dex"
"$SMALI_BIN" assemble -o "$WORK/$DEX_NAME" "$SMALI_ROOT"
ls -la "$WORK/$DEX_NAME"
python3 - "$WORK/$DEX_NAME" <<'PY'
import sys
d = open(sys.argv[1], "rb").read()
need = [b"Lcom/starry/magic/StarryInitProvider;", b"Lcom/starry/magic/menu/MenuService;",
        b"Lbin/mt/signature/KillerApplication193;"]
miss = [n.decode() for n in need if n not in d]
if miss:
    raise SystemExit("ERROR: dex 缺: " + ", ".join(miss))
print("  [ok] dex 类/ID 自检通过 (%d B)" % len(d))
PY

echo "[3d/7] classes7.dex：App.super AceApplication → KillerApplication193（切断 ACE）"
unzip -p "$ORIG_APK" classes7.dex > "$WORK/classes7_orig.dex"
DEX7_VER="$(python3 -c 'import sys;print(open(sys.argv[1],"rb").read(8)[4:7].decode())' "$WORK/classes7_orig.dex")"
case "$DEX7_VER" in 035) A7=23;; 037) A7=24;; 038) A7=26;; 039) A7=28;; *) A7=26;; esac
echo "  classes7.dex version=$DEX7_VER -> smali -a $A7"
rm -rf "$WORK/smali7" "$WORK/smali7_rt"
"$BAKSMALI_BIN" disassemble "$WORK/classes7_orig.dex" -o "$WORK/smali7" >/dev/null
cp -R "$WORK/smali7" "$WORK/smali7_before"
python3 - "$WORK/smali7/com/epidgames/trickcal/App.smali" <<'PY'
import sys
p = sys.argv[1]
t = open(p, encoding="utf-8").read()
repls = [
    (".super Lcom/ace/gshell/AceApplication;", ".super Lbin/mt/signature/KillerApplication193;"),
    ("Lcom/ace/gshell/AceApplication;-><init>()V", "Lbin/mt/signature/KillerApplication193;-><init>()V"),
    ("Lcom/ace/gshell/AceApplication;->attachBaseContext(Landroid/content/Context;)V",
     "Lbin/mt/signature/KillerApplication193;->attachBaseContext(Landroid/content/Context;)V"),
    ("Lcom/ace/gshell/AceApplication;->onCreate()V",
     "Lbin/mt/signature/KillerApplication193;->onCreate()V"),
]
n = 0
for a, b in repls:
    n += t.count(a)
    t = t.replace(a, b)
if n != 4:
    raise SystemExit("ERROR: App.smali 只替换了 %d 处，预期 4" % n)
if "com/ace/gshell" in t:
    raise SystemExit("ERROR: App.smali 仍残留 AceApplication 引用")
if "Lbin/mt/signature/KillerApplication193;" not in t:
    raise SystemExit("ERROR: App.smali 未指向 KillerApplication193")
open(p, "w", encoding="utf-8").write(t)
print("  App.smali 4 处替换完成")
PY
"$SMALI_BIN" assemble -a "$A7" -o "$WORK/classes7.dex" "$WORK/smali7"
"$BAKSMALI_BIN" disassemble "$WORK/classes7.dex" -o "$WORK/smali7_rt" >/dev/null
python3 - "$WORK/classes7_orig.dex" "$WORK/classes7.dex" "$WORK/smali7_before" "$WORK/smali7_rt" <<'PY'
import sys, os, struct, hashlib, zlib
orig, new, before, after = sys.argv[1:5]
a = open(orig, "rb").read(); b = open(new, "rb").read()
def hdr(d):
    if d[:4] != b"dex\n": raise SystemExit("ERROR: bad dex magic")
    ver = d[4:7].decode()
    if struct.unpack_from("<I", d, 32)[0] != len(d): raise SystemExit("ERROR: file_size mismatch")
    if hashlib.sha1(d[32:]).digest() != d[12:32]: raise SystemExit("ERROR: sha1 mismatch")
    if (zlib.adler32(d[12:]) & 0xFFFFFFFF) != struct.unpack_from("<I", d, 8)[0]:
        raise SystemExit("ERROR: adler32 mismatch")
    return ver, struct.unpack_from("<I", d, 96)[0]
va, ca = hdr(a); vb, cb = hdr(b)
if va != vb or ca != cb:
    raise SystemExit("ERROR: classes7 版本/类数变化 %s/%d -> %s/%d" % (va, ca, vb, cb))
allowed = os.path.join("com", "epidgames", "trickcal", "App.smali")
files = set()
for root, _, names in os.walk(before):
    for n in names:
        files.add(os.path.relpath(os.path.join(root, n), before))
changed = []
for rel in sorted(files):
    x = open(os.path.join(before, rel), "rb").read()
    yp = os.path.join(after, rel)
    if not os.path.isfile(yp):
        raise SystemExit("ERROR: 重组后缺 %s" % rel)
    y = open(yp, "rb").read()
    if x != y:
        changed.append(rel)
if changed != [allowed]:
    raise SystemExit("ERROR: classes7 重组变化不止 App.smali: %s" % changed)
print("  [ok] classes7 ver=%s classes=%d 仅 App.smali 变化" % (va, ca))
PY

echo "[4/7] 明文 so/metadata + 斌哥钝化 libtersafe2"
SO_SRC="$WORK/starry_dec/lib/arm64-v8a/libstarry_magic.so"
[[ -f "$SO_SRC" ]] || { echo "ERROR: missing libstarry_magic.so"; exit 1; }
mkdir -p "$WORK/lib/arm64-v8a" "$WORK/assets/bin/Data/Managed/Metadata"
cp "$SO_SRC" "$WORK/lib/arm64-v8a/libstarry_magic.so"
unzip -p "$BINGE_APK" lib/arm64-v8a/libil2cpp.so > "$WORK/lib/arm64-v8a/libil2cpp.so"
unzip -p "$BINGE_APK" lib/arm64-v8a/libunity.so > "$WORK/lib/arm64-v8a/libunity.so"
unzip -p "$BINGE_APK" lib/arm64-v8a/libtersafe2.so > "$WORK/lib/arm64-v8a/libtersafe2.so"
unzip -p "$BINGE_APK" assets/bin/Data/Managed/Metadata/global-metadata.dat \
  > "$WORK/assets/bin/Data/Managed/Metadata/global-metadata.dat"
for pair in \
  "$WORK/lib/arm64-v8a/libil2cpp.so:$PLAIN_IL2CPP_SHA256" \
  "$WORK/lib/arm64-v8a/libunity.so:$PLAIN_UNITY_SHA256" \
  "$WORK/assets/bin/Data/Managed/Metadata/global-metadata.dat:$PLAIN_METADATA_SHA256" \
  "$WORK/lib/arm64-v8a/libtersafe2.so:$BINGE_TERSAFE2_SHA256"; do
  f="${pair%:*}"; want="${pair##*:}"; got="$(sha256_of "$f")"
  if [[ "$got" != "$want" ]]; then
    echo "ERROR: 明文文件指纹不符 $f got=$got want=$want" >&2; exit 1
  fi
  echo "  ok $(basename "$f") $got"
done
# libc++_shared 保留官方原版：已核对本 so 的 24 个 C++ 未定义符号官方全部提供。
if [[ -d "$WORK/starry_dec/assets/certs" ]]; then
  mkdir -p "$WORK/assets/certs"
  cp -R "$WORK/starry_dec/assets/certs/." "$WORK/assets/certs/"
fi

echo "[5/7] binary AndroidManifest"
if [[ -n "${DUDU_BINARY_MANIFEST:-}" && -f "${DUDU_BINARY_MANIFEST:-}" ]]; then
  cp "${DUDU_BINARY_MANIFEST}" "$WORK/AndroidManifest.xml"
elif [[ -f "$MF_CACHE" ]]; then
  cp "$MF_CACHE" "$WORK/AndroidManifest.xml"
  echo "  using cached $MF_CACHE"
else
  echo "  generate binary Manifest once via mini zip"
  python3 - "$ORIG_APK" "$WORK/mini.apk" <<'PY'
import sys, zipfile
from pathlib import Path
src, dst = Path(sys.argv[1]), Path(sys.argv[2])
keep = ("AndroidManifest.xml", "resources.arsc", "classes.dex")
zin = zipfile.ZipFile(src)
zout = zipfile.ZipFile(dst, "w")
for name in keep:
    info = zin.getinfo(name)
    data = zin.read(name)
    zi = zipfile.ZipInfo(name)
    zi.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else zipfile.ZIP_DEFLATED
    zout.writestr(zi, data)
zin.close(); zout.close()
print("  mini apk %d bytes" % dst.stat().st_size)
PY
  apktool d -f -s -o "$WORK/orig_dec" "$WORK/mini.apk" >/dev/null
  python3 - "$WORK/orig_dec/AndroidManifest.xml" <<'PY'
from pathlib import Path
import re, sys
p = Path(sys.argv[1])
t = p.read_text(encoding="utf-8")
# 切断 ACE：删三个 ACE 服务与 AnoStamp meta（斌哥同款；App.super 已不再初始化 ACE）
t = re.sub(r'<service[^>]*android:name="com\.ace\.gshell\.(?:GP6Service|GP7Service|GP7Worker)"[^>]*>.*?</service>',
           '', t, flags=re.S)
t = re.sub(r'<meta-data[^>]*android:name="AnoStamp"[^>]*/>', '', t)
if "com.ace.gshell" in t:
    raise SystemExit("ERROR: Manifest 仍残留 com.ace.gshell（服务删除失败）")
if "AnoStamp" in t:
    raise SystemExit("ERROR: Manifest 仍残留 AnoStamp")
print("  ACE 组件已删除（GP6/GP7/GP7Worker + AnoStamp）")
perms = []
if "SYSTEM_ALERT_WINDOW" not in t:
    perms.append('    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>')
if "FOREGROUND_SERVICE_SPECIAL_USE" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>')
if perms:
    i = t.find("<uses-permission")
    if i < 0:
        i = t.find("<application")
    t = t[:i] + "\n".join(perms) + "\n" + t[i:]
if 'com.starry.magic.StarryInitProvider' not in t:
    prov = '''<provider
            android:name="com.starry.magic.StarryInitProvider"
            android:authorities="com.bilibili.trickcalcn.starryinit"
            android:exported="false" />
        '''
    idx = t.find("<provider")
    if idx > 0:
        t = t[:idx] + prov + t[idx:]
    else:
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
print("  text Manifest patched (ACE removed, StarryInitProvider first, Application 保留, +MenuService)")
PY
  apktool b -f "$WORK/orig_dec" -o "$WORK/mf_only.apk" >/dev/null
  unzip -p "$WORK/mf_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
  cp "$WORK/AndroidManifest.xml" "$MF_CACHE"
  echo "  cached -> $MF_CACHE"
fi
ls -la "$WORK/AndroidManifest.xml"

echo "[6/7] zip surgical merge（换明文 so/metadata + 去 ACE；其余官方条目逐字节保留）"
python3 - "$ORIG_APK" "$WORK" "$WORK/unsigned.apk" "$DEX_NAME" <<'PY'
import sys, os, zipfile, hashlib
from pathlib import Path

src, work, dst = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
dex_name = sys.argv[4]
mf = (work / "AndroidManifest.xml").read_bytes()
our_dex = (work / dex_name).read_bytes()

extras = {
    "AndroidManifest.xml": mf,
    "classes7.dex": (work / "classes7.dex").read_bytes(),
    dex_name: our_dex,
    "lib/arm64-v8a/libil2cpp.so": (work / "lib/arm64-v8a/libil2cpp.so").read_bytes(),
    "lib/arm64-v8a/libunity.so": (work / "lib/arm64-v8a/libunity.so").read_bytes(),
    "lib/arm64-v8a/libtersafe2.so": (work / "lib/arm64-v8a/libtersafe2.so").read_bytes(),
    "assets/bin/Data/Managed/Metadata/global-metadata.dat":
        (work / "assets/bin/Data/Managed/Metadata/global-metadata.dat").read_bytes(),
}
for p in (work / "lib").rglob("*"):
    if p.is_file():
        extras["lib/" + str(p.relative_to(work / "lib")).replace("\\", "/")] = p.read_bytes()
certs = work / "assets" / "certs"
if certs.is_dir():
    for p in certs.rglob("*"):
        if p.is_file():
            extras["assets/certs/" + str(p.relative_to(certs)).replace("\\", "/")] = p.read_bytes()

def is_sig(name):
    u = name.upper()
    return u.startswith("META-INF/") and (
        u == "META-INF/MANIFEST.MF" or u.endswith(".SF") or u.endswith(".RSA")
        or u.endswith(".DSA") or u.endswith(".EC"))

def is_removed(name):
    if name == "lib/arm64-v8a/libtprt.so" or name == "assets/tpginf.dat":
        return True
    if name.startswith("lib/armeabi-v7a/"):
        return True
    if name.startswith("assets/__tp"):
        return True
    return False

zin = zipfile.ZipFile(src, "r")
orig_names = set(zin.namelist())
if dex_name in orig_names:
    raise SystemExit("ERROR: 官方包已存在 %s，拒绝覆盖" % dex_name)

zout = zipfile.ZipFile(dst, "w")
n = 0
for item in zin.infolist():
    name = item.filename
    if is_sig(name):
        continue
    if is_removed(name):
        continue
    if name in extras:
        continue
    data = zin.read(item)
    info = zipfile.ZipInfo(name, item.date_time)
    info.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else item.compress_type
    info.external_attr = item.external_attr
    info.create_system = 3
    zout.writestr(info, data)
    n += 1

for name in sorted(extras):
    info = zipfile.ZipInfo(name)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.create_system = 3
    zout.writestr(info, extras[name])
    n += 1
zin.close(); zout.close()

# 保护面复读：除签名块/Manifest/新 dex/我方两个 so 外，官方条目必须 sha256 全同
zin2 = zipfile.ZipFile(src, "r")
zout2 = zipfile.ZipFile(dst, "r")
out_names = set(zout2.namelist())
changed_ok = set(extras)
protected = 0
for name in zin2.namelist():
    if is_sig(name):
        continue
    if is_removed(name):
        continue
    if name in changed_ok:
        continue
    if name not in out_names:
        raise SystemExit("PROTECTED MISSING: %s" % name)
    h1 = hashlib.sha256(zin2.read(name)).hexdigest()
    h2 = hashlib.sha256(zout2.read(name)).hexdigest()
    if h1 != h2:
        raise SystemExit("PROTECTED MUTATED: %s" % name)
    protected += 1

official_dex = sorted(x for x in orig_names if x == "classes.dex" or (x.startswith("classes") and x.endswith(".dex")))
print("  merged ok; entries=%d; %s=%d B; official_dex=%d; protected sha256 match=%d"
      % (n, dex_name, len(our_dex), len(official_dex), protected))
if len(official_dex) != 16:
    raise SystemExit("ERROR: 官方 dex 数=%d，预期 16" % len(official_dex))
for req in ("lib/arm64-v8a/libil2cpp.so", "assets/bin/Data/Managed/Metadata/global-metadata.dat",
            "lib/arm64-v8a/libunity.so", "lib/arm64-v8a/libtersafe2.so",
            "lib/arm64-v8a/libc++_shared.so", "classes7.dex", dex_name):
    if req not in out_names:
        raise SystemExit("ERROR: 成品缺条目 %s" % req)
if "lib/arm64-v8a/libtprt.so" in out_names or "assets/tpginf.dat" in out_names:
    raise SystemExit("ERROR: libtprt/tpginf 未删除")
if any(x.startswith("lib/armeabi-v7a/") for x in out_names):
    raise SystemExit("ERROR: armeabi-v7a 未删除")
if any(x.startswith("assets/__tp") for x in out_names):
    raise SystemExit("ERROR: assets/__tp* 未删除")
zin2.close(); zout2.close()
PY

"$BT/aapt2" dump xmltree --file AndroidManifest.xml "$WORK/unsigned.apk" > "$WORK/mf_dump.txt" 2>/dev/null || true
grep -q "com.starry.magic.StarryInitProvider" "$WORK/mf_dump.txt" \
  || { echo "ERROR: StarryInitProvider 未写进 Manifest"; exit 1; }
grep -q "com.starry.magic.menu.MenuService" "$WORK/mf_dump.txt" \
  || { echo "ERROR: MenuService 未写进 Manifest"; exit 1; }
grep -q 'com.epidgames.trickcal.App' "$WORK/mf_dump.txt" \
  || { echo "ERROR: 官方 Application 被改丢"; exit 1; }
if grep -q 'com.ace.gshell' "$WORK/mf_dump.txt" || grep -q 'AnoStamp' "$WORK/mf_dump.txt"; then
  echo "ERROR: Manifest 仍含 ACE 组件/AnoStamp"; exit 1
fi
echo "  Manifest 复读 ok: StarryInitProvider + MenuService + 官方 Application，ACE 组件已删"

echo "[7/7] zipalign + sign → $SIGNED"
ALIGNED="$WORK/aligned.apk"
"$BT/zipalign" -f -p 4 "$WORK/unsigned.apk" "$ALIGNED"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
"$BT/apksigner" sign \
  --ks "$KS" --ks-key-alias "$KS_ALIAS" \
  --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" \
  --out "$SIGNED" "$ALIGNED"
"$BT/apksigner" verify --print-certs "$SIGNED" 2>&1 | head -6 || true

echo "== 成品自检 =="
unzip -p "$SIGNED" lib/arm64-v8a/libstarry_magic.so > "$WORK/final.so"
grep -a -F -q "$SO_LABEL" "$WORK/final.so" || { echo "ERROR: final so 标签错"; exit 1; }
grep -a -F -q "$AUTH_ID" "$WORK/final.so" || { echo "ERROR: final so 缺 game_id"; exit 1; }
unzip -p "$SIGNED" "$DEX_NAME" > "$WORK/final.dex"
python3 - "$WORK/final.dex" <<'PY'
import sys
from pathlib import Path
d = Path(sys.argv[1]).read_bytes()
need = [b"Lcom/starry/magic/StarryInitProvider;", b"Lcom/starry/magic/menu/MenuService;",
        b"Lbin/mt/signature/KillerApplication193;"]
miss = [n.decode() for n in need if n not in d]
if miss:
    raise SystemExit("ERROR: final dex 缺类: " + ", ".join(miss))
print("  final dex 类自检 ok (StarryInitProvider / MenuService / Killer)")
PY
bash "$KILLER_SCRIPT" --pkg "$PKG" --expect-cert-md5 "$OFFICIAL_CERT_MD5" --verify "$WORK/final.dex"

# classes7 App.super 必须是 KillerApplication193（ACE 已切断）
unzip -p "$SIGNED" classes7.dex > "$WORK/final_classes7.dex"
"$BAKSMALI_BIN" disassemble "$WORK/final_classes7.dex" -o "$WORK/final_smali7" >/dev/null
python3 - "$WORK/final_smali7/com/epidgames/trickcal/App.smali" <<'PY'
import sys
t = open(sys.argv[1], encoding="utf-8").read()
if ".super Lbin/mt/signature/KillerApplication193;" not in t:
    raise SystemExit("ERROR: final classes7 App.super 未指向 KillerApplication193")
if "com/ace/gshell" in t:
    raise SystemExit("ERROR: final classes7 App 仍引用 AceApplication")
print("  [ok] final classes7 App.super=KillerApplication193")
PY

# 明文 so/metadata 与删除面复读（从成品包重新解出）
python3 - "$SIGNED" "$PLAIN_IL2CPP_SHA256" "$PLAIN_UNITY_SHA256" "$PLAIN_METADATA_SHA256" "$BINGE_TERSAFE2_SHA256" <<'PY'
import sys, zipfile, hashlib
apk, want_cpp, want_unity, want_meta, want_tp = sys.argv[1:6]
z = zipfile.ZipFile(apk)
checks = {
    "lib/arm64-v8a/libil2cpp.so": want_cpp,
    "lib/arm64-v8a/libunity.so": want_unity,
    "assets/bin/Data/Managed/Metadata/global-metadata.dat": want_meta,
    "lib/arm64-v8a/libtersafe2.so": want_tp,
}
for name, want in checks.items():
    got = hashlib.sha256(z.read(name)).hexdigest()
    if got != want:
        raise SystemExit("ERROR: 成品 %s sha256=%s want=%s" % (name, got, want))
    print("  [ok] %s sha256=%s" % (name, got[:16] + "…"))
names = set(z.namelist())
for bad in ("lib/arm64-v8a/libtprt.so", "assets/tpginf.dat"):
    if bad in names:
        raise SystemExit("ERROR: 成品仍含 %s" % bad)
if any(x.startswith("lib/armeabi-v7a/") for x in names):
    raise SystemExit("ERROR: 成品仍含 lib/armeabi-v7a")
if any(x.startswith("assets/__tp") for x in names):
    raise SystemExit("ERROR: 成品仍含 assets/__tp*")
print("  [ok] libtprt / tpginf / __tp* / armeabi-v7a 均已删除")
PY

"$BT/aapt2" dump badging "$SIGNED" > "$WORK/badging.txt" 2>/dev/null || true
grep -E "^package" "$WORK/badging.txt" || true
python3 - "$SIGNED" <<'PY'
import sys, zipfile, hashlib
z = zipfile.ZipFile(sys.argv[1])
for i in z.infolist():
    if i.filename.startswith("lib/arm64-v8a/") and i.filename.endswith(".so"):
        d = z.read(i)
        print("  %-46s %10d B md5=%s" % (i.filename, len(d), hashlib.md5(d).hexdigest()))
PY

"$BT/aapt2" dump xmltree --file AndroidManifest.xml "$SIGNED" > "$WORK/mf_final.txt" 2>/dev/null || true
python3 - "$WORK/mf_final.txt" <<'PY'
import sys
t = open(sys.argv[1], encoding="utf-8", errors="ignore").read()
i_starry = t.find("com.starry.magic.StarryInitProvider")
i_first = t.find("E: provider ")
i_gsc = t.find("com.base.socializelib.provider.GscFileProvider")
nprov = t.count("E: provider ")
print("  provider 总数=%d StarryInitProvider@%d 官方首 provider(Gsc)@%d" % (nprov, i_starry, i_gsc))
if i_starry < 0:
    raise SystemExit("ERROR: 成品 Manifest 没有 StarryInitProvider")
if i_gsc >= 0 and i_starry > i_gsc:
    raise SystemExit("ERROR: StarryInitProvider 不在首个 provider 之前")
if "com.ace.gshell" in t or "AnoStamp" in t:
    raise SystemExit("ERROR: 成品 Manifest 仍含 ACE 组件/AnoStamp")
print("  [ok] StarryInitProvider 位于首个 provider 之前")
PY

echo "  so md5=$(md5_of "$WORK/final.so") $DEX_NAME md5=$(md5_of "$WORK/final.dex")"
ls -lh "$SIGNED"
echo "APK md5=$(md5_of "$SIGNED") sha256=$(sha256_of "$SIGNED")"

if [[ "${DUDU_INSTALL:-0}" == "1" ]]; then
  dudu_install
fi

echo "DONE: $SIGNED"
