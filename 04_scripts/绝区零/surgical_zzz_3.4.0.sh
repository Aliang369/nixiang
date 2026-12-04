#!/usr/bin/env bash
# ============================================================================
# 绝区零 3.4.0 (com.miHoYo.Nap, vc451) — 星光正式包外科组装
#
# 产物：08_output/绝区零/绝区零_3.4.0_starry-releaseSigned.apk
#       md5    14e9b90c6a0cc1397e337d646ced30f6
#       sha256 d48d9bec18648a84ea9c160be5045dd39af99b42354b7407019039bf2dd5309f
#       602,633,421 B / 证书 CN=StarryMagic
# 底包：02_apks/绝区零/3.4.0_base/base.apk  md5 155c0bb4748d9d214de88883c23e731a
#
# 注入四件（其余条目字节保真）：
#   1) classes6.dex                        → 菜单 Java 桥（javac+d8，源码构建）
#   2) lib/arm64-v8a/libstarry_magic.so    → 源码构建（NDK / arm64-v8a）
#   3) AndroidManifest.xml                 → 官方 Application/Factory 保留，只加
#                                            StarryInitProvider + MenuService + 两个权限
#   4) classes4.dex                        → TapTap 改包法 dex 补丁
#
# 铁律：不改 application@name / appComponentFactory；不注入/覆盖 libc++_shared.so；
#       证书不换（01_tools/starry_release.jks，CN=StarryMagic）。
#
# 输入全部由仓库脚本再生（删掉 13_scratch 也能一键复现）：
#   so    ← 04_scripts/绝区零/zzz_build_so.sh（源码 Games/ZzzMod.cpp）
#   dex6  ← 04_scripts/绝区零/zzz_build_dex.sh（Java 源码；缺失时自动跑）
#   dex4  ← 04_scripts/绝区零/zzz_tapsdk_dexpatch_3.4.0.py（底包；缺失时自动跑）
# 中间物（release_build/、tapsdk_patch/、release_params.txt）全落 SCRATCH，
#   SCRATCH 默认 13_scratch/zzz_340，可用 ZZZ_SCRATCH 覆盖。
#
# 复现边界（实测 2026-12-04）：so / classes6.dex 逐字节稳定（sha256 见 EXPECT_*）；
#   classes4.dex 由 smali 汇编器重新生成，**不保证逐字节相同**（连跑两次 md5 互异，
#   大小恒为 11095824 B）⇒ 产物 APK 尺寸恒为 602,633,421 B，但 md5 仅在同一次
#   classes4.dex 下才等于口径 14e9b90c…。交付以 08_output 内正式包为准，
#   重建产物按「只注入三件（so/dex6/manifest）逐字节一致 + 结构自检通过」判定。
#
# 用法：bash 04_scripts/绝区零/surgical_zzz_3.4.0.sh
#   跳过 so 重编（复用上次产物）：ZZZ_SKIP_SO=1 bash ...
#   换输出目录：ZZZ_OUT_DIR=/path bash ...（默认 08_output/绝区零）
# ============================================================================
set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=/dev/null
source "${SELF_DIR}/../_common/env.sh"
NIXIANG="${NIXIANG_ROOT}"
STARRY_SRC="${NIXIANG}/mod菜单/starry-mod-menu"

GAME="绝区零"
VERSION="3.4.0"
VC="451"
PKG="com.miHoYo.Nap"
AUTHORITY="${PKG}.starryinit"

SCRATCH="${ZZZ_SCRATCH:-${NIXIANG}/13_scratch/zzz_340}"   # 可再生中间物根目录（ZZZ_SCRATCH 覆盖）
BASE_DIR_DEFAULT="${NIXIANG}/02_apks/绝区零/3.4.0_base"
ORIG_APK="${ZZZ_BASE_APK:-${BASE_DIR_DEFAULT}/base.apk}"
ORIG_MD5="${ZZZ_BASE_MD5:-155c0bb4748d9d214de88883c23e731a}"   # 3.4.0 vc451 官方底包（真机只读拉取）

BUILD="${SCRATCH}/release_build"
LIBDIR="${ZZZ_OUT_LIBS:-${BUILD}/libs}"
OBJDIR="${BUILD}/obj"
DEX_SRC="${ZZZ_DEX6:-${STARRY_SRC}/templates/zzz_menu_current/classes6.dex}"
DEX_NAME="classes6.dex"
DEX4_SRC="${ZZZ_DEX4:-${SCRATCH}/tapsdk_patch/classes4.dex}"
SO_SRC="${LIBDIR}/arm64-v8a/libstarry_magic.so"

MF_CACHE="${BUILD}/manifest/AndroidManifest_3.4.0_release.xml"
BUILD_SO_SH="${NIXIANG}/04_scripts/绝区零/zzz_build_so.sh"
BUILD_DEX_SH="${ZZZ_DEX_BUILD_SH:-${NIXIANG}/04_scripts/绝区零/zzz_build_dex.sh}"
DEX4_PY="${ZZZ_DEX4_PY:-${NIXIANG}/04_scripts/绝区零/zzz_tapsdk_dexpatch_3.4.0.py}"

OUT_DIR="${ZZZ_OUT_DIR:-${NIXIANG}/08_output/绝区零}"      # 正式包落点（唯一正式包）
FINAL="${OUT_DIR}/${GAME}_${VERSION}_starry-releaseSigned.apk"
MERGED_FINAL="${SCRATCH}/out_release/${GAME}_${VERSION}_starry-merged-unsigned.apk"
PARAMS="${SCRATCH}/out_release/release_params.txt"
EXPECT_MD5="${ZZZ_EXPECT_MD5:-14e9b90c6a0cc1397e337d646ced30f6}"   # 正式包口径（复现自证）
EXPECT_SIZE=602633421
EXPECT_SO_SHA256="${ZZZ_EXPECT_SO_SHA256:-3ac124adcad909c6b0d964c4da616089e5461ada39729a6de782c23019d1c169}"
EXPECT_DEX6_SHA256="${ZZZ_EXPECT_DEX6_SHA256:-1a0c10d3be5b1dd2ea6a313e217d8a4af45c7db719736762e11ec0c17ee2a238}"

KS="${STARRY_KS:-${NIXIANG}/01_tools/starry_release.jks}"
KS_ALIAS="${STARRY_KS_ALIAS:-starry}"
KS_PASS="${STARRY_KS_PASS:-starry2026}"
CERT_SHA1="821c92e404ab5fdac8dbf157c2e467e71440917d"
CERT_SHA256="83c5cc0be218d046b3b7af0d2a9f8236297fe228171af2974b71bac130736f1d"
CERT_CN="StarryMagic"

PY="${NIXIANG_PYTHON:-python}"
ZIPALIGN="${NIXIANG_ZIPALIGN:-${NIXIANG_BUILD_TOOLS}/zipalign}"
APKSIGNER="${NIXIANG_APKSIGNER:-${NIXIANG_BUILD_TOOLS}/apksigner}"
AAPT2="${AAPT2:-${NIXIANG_BUILD_TOOLS}/aapt2.exe}"
[ -f "$AAPT2" ] || AAPT2="${NIXIANG_BUILD_TOOLS}/aapt2"
JAVA_BIN=""
[ -n "${NIXIANG_JAVA17:-}" ] && [ -x "${NIXIANG_JAVA17}/bin/java" ] && JAVA_BIN="${NIXIANG_JAVA17}/bin/java"
if [ -n "${NIXIANG_JAVA17:-}" ]; then
  export JAVA_HOME="${NIXIANG_JAVA17}"
  export PATH="${NIXIANG_JAVA17}/bin:${PATH}"
fi

# apktool：仓库只有 jar，没有可直接执行的 apktool 包装 → 本脚本内建包装
APKTOOL_JAR="${NIXIANG}/01_tools/apktool/apktool.jar"
apktool() { "${JAVA_BIN:-java}" -jar "${APKTOOL_JAR}" "$@"; }

die() { echo "ERROR: $*" >&2; exit 1; }
sha256f() { "${PY}" -c 'import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],"rb").read()).hexdigest())' "$1"; }
md5f()    { "${PY}" -c 'import hashlib,sys;print(hashlib.md5(open(sys.argv[1],"rb").read()).hexdigest())' "$1"; }

# 构建暂存一律走 ASCII 目录（apktool/aapt2 在中文路径下会 GBK 乱码）
ASCII_ROOT="${TEMP:-/tmp}"
if command -v cygpath >/dev/null 2>&1; then
  ASCII_ROOT="$(cygpath -u "${ASCII_ROOT}" 2>/dev/null || printf '%s' "${ASCII_ROOT}")"
fi
mkdir -p "${ASCII_ROOT}"

mkdir -p "${OUT_DIR}" "${BUILD}" "${LIBDIR}" "$(dirname "${MF_CACHE}")" "$(dirname "${PARAMS}")" "$(dirname "${MERGED_FINAL}")"

echo "=================================================================="
echo " 绝区零 ${VERSION} (vc${VC}) 星光正式包"
echo " 底包 : ${ORIG_APK}"
echo " 输出 : ${FINAL}"
echo " so   : 源码构建 ${BUILD_SO_SH} → ${SO_SRC}"
echo " dex  : 源码构建 ${BUILD_DEX_SH} → ${DEX_SRC}"
echo "=================================================================="

# ---------------------------------------------------------------- 0/8 构建 so
if [ "${ZZZ_SKIP_SO:-0}" != "1" ]; then
  echo "[0/8] build so from source（NDK / arm64-v8a / Games/ZzzMod.cpp）"
  ZZZ_OUT_LIBS="${LIBDIR}" ZZZ_OBJ="${OBJDIR}" ZZZ_TAG="zzzrel" \
    bash "${BUILD_SO_SH}"
else
  echo "[0/8] SKIP so build（ZZZ_SKIP_SO=1），复用 ${SO_SRC}"
fi
[ -f "${SO_SRC}" ] || die "missing ${SO_SRC}（先跑 04_scripts/绝区零/zzz_build_so.sh）"

# ------------------------------------------------------------- 0b/8 菜单 dex
if [ "${ZZZ_BUILD_DEX:-0}" = "1" ] || [ ! -f "${DEX_SRC}" ]; then
  echo "[0b/8] build menu dex from source（${BUILD_DEX_SH} → ${DEX_SRC}）"
  [ -f "${BUILD_DEX_SH}" ] || die "missing ${BUILD_DEX_SH}"
  bash "${BUILD_DEX_SH}"
fi
[ -f "${DEX_SRC}" ] || die "missing ${DEX_SRC}（跑 ${BUILD_DEX_SH} 生成）"
echo "  [dex] ${DEX_SRC} sha256=$(sha256f "${DEX_SRC}")"

# -------------------------------------------- 0c/8 TapTap dex 补丁（classes4.dex）
if [ ! -f "${DEX4_SRC}" ]; then
  echo "[0c/8] build classes4.dex（${DEX4_PY} ← ${ORIG_APK}）"
  [ -f "${DEX4_PY}" ] || die "missing ${DEX4_PY}"
  "${PY}" "${DEX4_PY}" --base-apk "${ORIG_APK}" \
    --work-dir "$(dirname "${DEX4_SRC}")" --out-dex "${DEX4_SRC}"
fi

# ------------------------------------------------------------- 硬前置
[ -f "${ORIG_APK}" ] || die "missing ${ORIG_APK}（用 ZZZ_BASE_APK=... 指定底包）"
[ -f "${DEX4_SRC}" ] || die "missing ${DEX4_SRC}（跑 ${DEX4_PY} 生成）"
[ -x "${ZIPALIGN}" ] || die "missing zipalign: ${ZIPALIGN}"
[ -f "${APKSIGNER}" ] || [ -x "${APKSIGNER}" ] || die "missing apksigner: ${APKSIGNER}"
[ -f "${APKTOOL_JAR}" ] || die "missing apktool jar: ${APKTOOL_JAR}"
[ -n "${PY}" ] || die "python not resolved (NIXIANG_PYTHON empty)"

LOCK_DIR="/tmp/zzz_surgical.lockdir"
if ! mkdir "${LOCK_DIR}" 2>/dev/null; then
  die "lock ${LOCK_DIR} held（另一个外科进程在跑；本阶段禁止并发）"
fi
echo $$ >"${LOCK_DIR}/pid"
WORK=""
cleanup() {
  if [ -n "${WORK}" ] && [ -d "${WORK}" ]; then rm -rf "${WORK}"; fi
  rm -rf "${LOCK_DIR}"
}
trap cleanup EXIT
WORK="$(mktemp -d "${ASCII_ROOT}/zzz_release.XXXXXX")"
MERGED="${WORK}/${GAME}_${VERSION}_starry-merged-unsigned.apk"
FINAL_BUILD="${WORK}/${GAME}_${VERSION}_starry-releaseSigned.apk"

# --------------------------------------------------------- 参数快照（可复现）
{
  echo "# 绝区零 ${VERSION} (vc${VC}) 正式包 —— 解析后参数快照"
  echo "built_at      : $(date '+%Y-%m-%d %H:%M:%S %Z')"
  echo "host          : ${NIXIANG_HOST} $(uname -s) $(uname -m)"
  echo "repo_head     : $(git -C "${NIXIANG}" rev-parse HEAD 2>/dev/null || echo n/a)"
  echo "game          : ${GAME}   pkg=${PKG}  versionName=${VERSION} versionCode=${VC}"
  echo "scratch       : ${SCRATCH}"
  echo "base_apk      : ${ORIG_APK}"
  echo "base_md5      : $(md5f "${ORIG_APK}")  (expect ${ORIG_MD5})"
  echo "so            : ${SO_SRC}"
  echo "so_sha256     : $(sha256f "${SO_SRC}")"
  echo "so_md5        : $(md5f "${SO_SRC}")"
  echo "so_size       : $(wc -c <"${SO_SRC}" | tr -d ' ')"
  echo "so_build      : ${BUILD_SO_SH}  ZZZ_OUT_LIBS=${LIBDIR}  ZZZ_OBJ=${OBJDIR}  ZZZ_TAG=zzzrel"
  echo "so_flags      : STARRY_TRACE=${STARRY_TRACE:-<unset>}  STARRY_DIAG=${STARRY_DIAG:-<unset>}  ANDROID_NDK_HOME=${ANDROID_NDK_HOME:-<auto>}"
  echo "zzzmod_sha256 : $(sha256f "${STARRY_SRC}/app/src/main/jni/Games/ZzzMod.cpp")"
  echo "zzzmod_commit : $(git -C "${NIXIANG}" log -1 --format=%H -- mod菜单/starry-mod-menu/app/src/main/jni/Games/ZzzMod.cpp 2>/dev/null || echo n/a)"
  echo "dex           : ${DEX_SRC}"
  echo "dex_sha256    : $(sha256f "${DEX_SRC}")"
  echo "dex_size      : $(wc -c <"${DEX_SRC}" | tr -d ' ')"
  echo "dex_build     : ${BUILD_DEX_SH}（缺失时自动跑）"
  echo "dex4          : ${DEX4_SRC}"
  echo "dex4_sha256   : $(sha256f "${DEX4_SRC}")"
  echo "dex4_size     : $(wc -c <"${DEX4_SRC}" | tr -d ' ')"
  echo "dex4_py       : ${DEX4_PY}"
  echo "manifest_cache: ${MF_CACHE}"
  echo "keystore      : ${KS}  alias=${KS_ALIAS}  cert_sha256=${CERT_SHA256}"
  echo "zipalign      : ${ZIPALIGN}  (-f -p 4)"
  echo "apksigner     : ${APKSIGNER}  (v1+v2+v3)"
  echo "apktool_jar   : ${APKTOOL_JAR}"
  echo "aapt2         : ${AAPT2}"
  echo "python        : ${PY}"
  echo "java          : ${JAVA_BIN:-java}"
  echo "out_apk       : ${FINAL}"
} > "${PARAMS}"
cat "${PARAMS}"

echo "[1/8] input checks"
osize="$(wc -c <"${ORIG_APK}" | tr -d ' ')"
omsg="$(md5f "${ORIG_APK}")"
[ "${omsg}" = "${ORIG_MD5}" ] || die "官方底包指纹不符 ${omsg}（期望 ${ORIG_MD5}）"
ssize="$(wc -c <"${SO_SRC}" | tr -d ' ')"
for s in 'Toggle_无限技能' 'Toggle_定怪'; do
  c="$(LC_ALL=C grep -ac "${s}" "${SO_SRC}" || true)"
  [ "${c}" = "1" ] || die "so 缺少菜单串 ${s}（grep -c=${c}）"
done
# 2026-12-04 用户令：无敌 / 伤害倍率 整项删除（含串），出现即失败
for s in 'Toggle_无敌' 'Slider_伤害倍率' 'Slider_移动速度'; do
  if LC_ALL=C grep -aq "${s}" "${SO_SRC}"; then
    die "so 仍含已删除的菜单串 ${s}"
  fi
done
LC_ALL=C grep -aq '\[jql\]' "${SO_SRC}" || die "so 缺少 [jql] 标签"
LC_ALL=C grep -aq 'libil2cpp.so' "${SO_SRC}" || die "so 缺少 libil2cpp.so 等待库名"
for s in '2b490effb62fc6e92332ebe3877f8935' 'com/taptap/sdk/login/internal/handlers/web/WebHandler'; do
  LC_ALL=C grep -aq "${s}" "${DEX4_SRC}" || die "classes4.dex 缺补丁标记 ${s}（先跑 zzz_tapsdk_dexpatch_3.4.0.py）"
done
echo "[check] 底包 ${osize} B (md5 ${omsg}) / so ${ssize} B / dex $(wc -c <"${DEX_SRC}" | tr -d ' ') B / 两条菜单串 ok（无敌·倍率·移速已删）"

echo "[2/8] binary AndroidManifest（保留官方 Application 与 ComponentFactory）"
if [ -n "${ZZZ_BINARY_MANIFEST:-}" ] && [ -f "${ZZZ_BINARY_MANIFEST:-}" ]; then
  cp "$ZZZ_BINARY_MANIFEST" "$WORK/AndroidManifest.xml"
  echo "  using $ZZZ_BINARY_MANIFEST"
elif [ -f "$MF_CACHE" ]; then
  cp "$MF_CACHE" "$WORK/AndroidManifest.xml"
  echo "  using cached $MF_CACHE"
else
  echo "  generate binary Manifest once（apktool d -s --no-assets → 文本补丁 → apktool b）"
  apktool d -f -s --no-assets -o "$WORK/orig_dec" "$ORIG_APK" >/dev/null
  "${PY}" - "$WORK/orig_dec/AndroidManifest.xml" "$AUTHORITY" <<'PY'
from pathlib import Path
import sys

p = Path(sys.argv[1])
authority = sys.argv[2]
t = p.read_text(encoding="utf-8")

# 官方 Application / ComponentFactory 必须原样保留（断言而不是替换）
for must in ('android:name="com.combosdk.openapi.ComboApplication"',
             'android:appComponentFactory="androidx.core.app.CoreComponentFactory"'):
    if must not in t:
        raise SystemExit("manifest assertion failed: missing %s" % must)

perms = []
if "SYSTEM_ALERT_WINDOW" not in t:
    perms.append('    <uses-permission android:name="android.permission.SYSTEM_ALERT_WINDOW"/>')
if "FOREGROUND_SERVICE_SPECIAL_USE" not in t:
    perms.append('    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE"/>')
if perms:
    i = t.find("<uses-permission")
    if i < 0:
        raise SystemExit("no <uses-permission> in manifest")
    t = t[:i] + "\n".join(perms) + "\n" + t[i:]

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
print("  text Manifest patched (Application/Factory preserved): +%d perms +provider +service" % len(perms))
PY
  rm -rf "$WORK/orig_dec"/smali* 2>/dev/null || true
  apktool b -f "$WORK/orig_dec" -o "$WORK/mf_only.apk" >/dev/null
  unzip -p "$WORK/mf_only.apk" AndroidManifest.xml > "$WORK/AndroidManifest.xml"
  cp "$WORK/AndroidManifest.xml" "$MF_CACHE"
  echo "  cached → $MF_CACHE"
fi
echo "  manifest $(wc -c <"$WORK/AndroidManifest.xml" | tr -d ' ') B"
"${PY}" - "$WORK/AndroidManifest.xml" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read(8)
assert b[:4] == b'\x03\x00\x08\x00', 'not binary AXML: %r' % b
print('  AXML header ok: %s' % b.hex())
PY

echo "[3/8] binary Manifest 回读校验（aapt2 + 官方节点不丢失）"
"$AAPT2" dump xmltree --file AndroidManifest.xml "$ORIG_APK" > "$WORK/tree_orig.txt"
"${PY}" - "$WORK/AndroidManifest.xml" "$WORK/mf_check.apk" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[2], "w")
i = zipfile.ZipInfo("AndroidManifest.xml")
i.compress_type = zipfile.ZIP_DEFLATED
z.writestr(i, open(sys.argv[1], "rb").read())
z.close()
PY
"$AAPT2" dump xmltree --file AndroidManifest.xml "$WORK/mf_check.apk" > "$WORK/tree_new.txt" 2>/dev/null \
  || die "aapt2 无法解析新 manifest"
for need in \
  "com.starry.magic.StarryInitProvider" \
  "com.starry.magic.menu.MenuService" \
  "com.combosdk.openapi.ComboApplication" \
  "androidx.core.app.CoreComponentFactory" \
  "android.permission.SYSTEM_ALERT_WINDOW" \
  "android.permission.FOREGROUND_SERVICE_SPECIAL_USE"; do
  grep -q "$need" "$WORK/tree_new.txt" || die "新 manifest 缺 $need"
done
sed -E 's/\(line=[0-9]+\)//' "$WORK/tree_orig.txt" > "$WORK/o.norm"
sed -E 's/\(line=[0-9]+\)//' "$WORK/tree_new.txt" > "$WORK/n.norm"
"${PY}" - "$WORK/o.norm" "$WORK/n.norm" <<'PY'
import sys
from collections import Counter
from pathlib import Path

def canon(path):
    stack, out = [], []
    for ln in Path(path).read_text(encoding='utf-8', errors='replace').splitlines():
        if not ln.strip():
            continue
        ind = len(ln) - len(ln.lstrip(' '))
        core = ln.strip()
        if core.startswith('N:'):
            continue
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
if dropped:
    for k, v in list(dropped.items())[:10]:
        print('  LOST x%d: %s' % (v, k[:160]), file=sys.stderr)
    raise SystemExit('manifest 重建丢失官方节点（%d 项）' % sum(dropped.values()))
print('  manifest ok（新增 %d 项 / 官方节点零丢失）' % added)
PY

echo "[4/8] surgical zip merge（原 dex/arsc/assets/lib 字节保真）"
cp -f "${DEX_SRC}" "$WORK/${DEX_NAME}"
cp -f "${DEX4_SRC}" "$WORK/classes4.dex"
"${PY}" - "$ORIG_APK" "$WORK" "$MERGED" "${SO_SRC}" "${DEX_NAME}" <<'PY'
import os, sys, zipfile

orig, work, out, so, dex_name = sys.argv[1:6]
REPL = {
    'AndroidManifest.xml': os.path.join(work, 'AndroidManifest.xml'),
    dex_name: os.path.join(work, dex_name),
    'lib/arm64-v8a/libstarry_magic.so': so,
}
if os.path.exists(os.path.join(work,'classes4.dex')):
    REPL['classes4.dex'] = os.path.join(work,'classes4.dex')
_ts = os.environ.get('TERSAFE_SO') or ''
if _ts and os.path.exists(_ts):
    REPL['lib/arm64-v8a/libtersafe2.so'] = _ts
    print('  [tersafe] replacing libtersafe2.so from %s' % _ts)

def is_sig(name):
    u = name.upper()
    if u == 'META-INF/MANIFEST.MF':
        return True
    return name.startswith('META-INF/') and u.endswith(('.SF', '.RSA', '.DSA', '.EC'))

zin = zipfile.ZipFile(orig, 'r')
names = set(zin.namelist())
for k in REPL:
    if k == dex_name or k.startswith('lib/'):
        continue
    if k not in names:
        sys.exit('unexpected replace key %s' % k)
# 严禁覆盖官方 libc++_shared.so
assert 'lib/arm64-v8a/libc++_shared.so' not in REPL

n_sig = copied = replaced = added = 0
added_names, replaced_names = [], []
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED, allowZip64=True) as zout:
    for item in zin.infolist():
        n = item.filename
        if is_sig(n):
            n_sig += 1
            continue
        zi = zipfile.ZipInfo(n, date_time=item.date_time)
        zi.external_attr = item.external_attr
        zi.internal_attr = item.internal_attr
        zi.create_system = item.create_system
        zi.comment = item.comment
        zi.compress_type = item.compress_type
        if n == 'lib/arm64-v8a/libstarry_magic.so':
            zi.compress_type = 0
        if n in REPL:
            zout.writestr(zi, open(REPL[n], 'rb').read())
            replaced += 1
            replaced_names.append(n)
            continue
        zout.writestr(zi, zin.read(n))
        copied += 1
    for n, p in sorted(REPL.items()):
        if n in names:
            continue
        zi = zipfile.ZipInfo(n, date_time=(2026, 10, 5, 0, 0, 0))
        zi.external_attr = 0o100644 << 16
        zi.create_system = 3
        zi.compress_type = 0 if n == 'lib/arm64-v8a/libstarry_magic.so' else zipfile.ZIP_DEFLATED
        zout.writestr(zi, open(p, 'rb').read())
        added += 1
        added_names.append(n)

z2 = zipfile.ZipFile(out, 'r')
bad = []
for n in names:
    if n in REPL or is_sig(n):
        continue
    a, b = zin.getinfo(n), z2.getinfo(n)
    if a.CRC != b.CRC or a.file_size != b.file_size:
        bad.append(n)
if bad:
    sys.exit('passthrough mismatch (%d entries), first=%s' % (len(bad), bad[0]))
print('  entries: orig=%d copied=%d replaced=%d added=%d dropped_sig=%d'
      % (len(names), copied, replaced, added, n_sig))
print('  replaced: %s' % ','.join(replaced_names))
print('  added   : %s' % ','.join(added_names))
print('  passthrough CRC verified: %d entries' % copied)
print('  out size = %d B' % os.path.getsize(out))
PY
cp -f "$MERGED" "${MERGED_FINAL}"

echo "[5/8] zipalign -f -p 4 + apksigner"
"$ZIPALIGN" -f -p 4 "$MERGED" "$WORK/aligned.apk"
[ -f "$WORK/aligned.apk" ] || die "zipalign failed"

if [ ! -f "$KS" ]; then
  echo "WARN: 未找到签名密钥 $KS → 只留未签名合并包" >&2
  exit 3
fi

rm -f "${FINAL}"
"$APKSIGNER" sign \
  --ks "$KS" --ks-key-alias "$KS_ALIAS" \
  --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" \
  --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
  --out "$FINAL_BUILD" "$WORK/aligned.apk"
[ -f "$FINAL_BUILD" ] || die "apksigner produced nothing"
cp -f "$FINAL_BUILD" "${FINAL}"
[ -f "${FINAL}" ] || die "copy to ${FINAL} failed"
rm -f "$MERGED"

echo "[6/8] verify signature"
CERTINFO="$("$APKSIGNER" verify --print-certs "${FINAL}" | head -6)"
echo "$CERTINFO"
echo "$CERTINFO" | LC_ALL=C grep -qi "${CERT_SHA256}" || die "签发证书 SHA-256 不符"
echo "$CERTINFO" | LC_ALL=C grep -qi "${CERT_SHA1}" || die "签发证书 SHA-1 不符"
echo "$CERTINFO" | LC_ALL=C grep -q "CN=${CERT_CN}" || die "签发证书 CN≠${CERT_CN}"

echo "[7/8] product self-check（badging / 关键条目 / so 未压缩且含菜单串）"
"$AAPT2" dump badging "${FINAL}" > "$WORK/badging.txt" 2>/dev/null || die "aapt2 dump badging 失败"
head -1 "$WORK/badging.txt"
grep -E "^package: |^sdkVersion:|^targetSdkVersion:" "$WORK/badging.txt" | head -3
grep -q "versionCode='${VC}'" "$WORK/badging.txt" || die "versionCode ≠ ${VC}"
grep -q "versionName='${VERSION}'" "$WORK/badging.txt" || die "versionName ≠ ${VERSION}"
grep -q "package: name='${PKG}'" "$WORK/badging.txt" || die "包名 ≠ ${PKG}"
"${PY}" - "${FINAL}" "${DEX_SRC}" "${DEX4_SRC}" "${SO_SRC}" <<'PY'
import sys, zipfile, hashlib

apk, dex_src, dex4_src, so_src = sys.argv[1:5]
def h(p): return hashlib.sha256(open(p,'rb').read()).hexdigest()
z = zipfile.ZipFile(apk)
names = z.namelist()
need = ['classes.dex','classes2.dex','classes3.dex','classes4.dex','classes5.dex','classes6.dex',
        'lib/arm64-v8a/libil2cpp.so','lib/arm64-v8a/libunity.so','lib/arm64-v8a/libtersafe2.so',
        'lib/arm64-v8a/libc++_shared.so','lib/arm64-v8a/libstarry_magic.so',
        'assets/bin/Data/Managed/Metadata/global-metadata.dat','resources.arsc','AndroidManifest.xml']
miss = [n for n in need if n not in names]
print('  entries total = %d' % len(names))
for n in need:
    i = z.getinfo(n) if n in names else None
    if i is None:
        print('  MISSING %s' % n); continue
    print('  %-52s %10d B  method=%d' % (n, i.file_size, i.compress_type))
if miss:
    sys.exit('缺关键条目: %s' % ','.join(miss))

so_i = z.getinfo('lib/arm64-v8a/libstarry_magic.so')
if so_i.compress_type != 0:
    sys.exit('libstarry_magic.so 不是 Stored（method=%d）' % so_i.compress_type)
blob = z.read('lib/arm64-v8a/libstarry_magic.so')
if hashlib.sha256(blob).hexdigest() != h(so_src):
    sys.exit('包内 libstarry_magic.so ≠ 构建产物')
for s in ('Toggle_无限技能','Toggle_定怪','[jql]','libil2cpp.so'):
    if s.encode() not in blob:
        sys.exit('包内 so 缺菜单串/标签: %s' % s)
for s in ('Toggle_无敌','Slider_伤害倍率','Slider_移动速度'):
    if s.encode() in blob:
        sys.exit('包内 so 仍含已删除菜单串: %s' % s)
print('  libstarry_magic.so: Stored, %d B, 两串+[jql]+libil2cpp 全在（无敌/倍率/移速 为零）' % len(blob))

if hashlib.sha256(z.read('classes6.dex')).hexdigest() != h(dex_src):
    sys.exit('包内 classes6.dex ≠ 源码构建产物')
if hashlib.sha256(z.read('classes4.dex')).hexdigest() != h(dex4_src):
    sys.exit('包内 classes4.dex ≠ TapTap 补丁产物')
print('  classes6.dex = 源码构建 dex；classes4.dex = TapTap 改包法补丁')
mf = z.read('AndroidManifest.xml')
if mf[:4] != b'\x03\x00\x08\x00':
    sys.exit('包内 Manifest 不是二进制 AXML')
print('  AndroidManifest.xml: AXML %s' % mf[:4].hex())
PY

echo "[8/8] fingerprints"
fsize="$(wc -c <"${FINAL}" | tr -d ' ')"
echo "[done] ${FINAL} (${fsize} B)"
actual_md5="$(md5f "${FINAL}")"
echo "md5    ${actual_md5}"
repro_fail=0
[ "${fsize}" = "${EXPECT_SIZE}" ] || { echo "[repro] FAIL size ${fsize} ≠ ${EXPECT_SIZE}" >&2; repro_fail=1; }
[ "$(sha256f "${SO_SRC}")" = "${EXPECT_SO_SHA256}" ] || { echo "[repro] FAIL so sha256 ≠ 口径" >&2; repro_fail=1; }
[ "$(sha256f "${DEX_SRC}")" = "${EXPECT_DEX6_SHA256}" ] || { echo "[repro] FAIL classes6.dex sha256 ≠ 口径" >&2; repro_fail=1; }
if [ "${actual_md5}" = "${EXPECT_MD5}" ]; then
  echo "[repro] 产物 md5 与正式包口径一致 ${EXPECT_MD5}"
else
  echo "[repro] 产物 md5=${actual_md5} ≠ 口径 ${EXPECT_MD5}：classes4.dex 由 smali 重新汇编，"
  echo "        不保证逐字节相同（实测连跑两次即互异）；size/so/dex6 三项已过 ⇒ 结构等价。"
fi
[ "${repro_fail}" = "0" ] || die "复现自检未过（见上）"

echo "sha256 $(sha256f "${FINAL}")"
echo "merged ${MERGED_FINAL} $(wc -c <"${MERGED_FINAL}" | tr -d ' ') B"
{
  echo "final_apk     : ${FINAL}"
  echo "final_size    : ${fsize}"
  echo "final_md5     : ${actual_md5}"
  echo "final_md5_exp : ${EXPECT_MD5}"
  echo "final_sha256  : $(sha256f "${FINAL}")"
  echo "merged_apk    : ${MERGED_FINAL}"
  echo "merged_md5    : $(md5f "${MERGED_FINAL}")"
  echo "merged_sha256 : $(sha256f "${MERGED_FINAL}")"
  echo "cert          : CN=${CERT_CN} sha256=${CERT_SHA256}"
} >> "${PARAMS}"
echo "[ok] 参数与指纹 → ${PARAMS}"
